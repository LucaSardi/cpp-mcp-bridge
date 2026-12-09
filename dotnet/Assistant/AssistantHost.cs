using System;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using Assistant.Contracts;
using Assistant.Mcp;
using Assistant.Mcp.Mock;

namespace Assistant
{
    /// <summary>
    /// Entry point of the C# side. The C++/CLI bridge creates it with the managed tool port,
    /// calls Start(), and later Stop(). In the real application this is where the chat UI
    /// and the MCP server live; here the MCP server and client are mocked.
    /// </summary>
    public sealed class AssistantHost : IDisposable
    {
        private readonly IToolPort _port;
        private readonly TextWriter _log;

        private MockToolCollection _tools;
        private MockMcpServer _server;
        private MockMcpClient _client;
        private NativeToolSynchronizer _synchronizer;

        public AssistantHost(IToolPort port) : this(port, Console.Out)
        {
        }

        public AssistantHost(IToolPort port, TextWriter log)
        {
            if (port == null) throw new ArgumentNullException(nameof(port));
            _port = port;
            _log = log ?? TextWriter.Null;
        }

        public bool IsRunning => _server != null;

        internal MockMcpClient Client => _client;

        /// <summary>Creates the MCP server and registers all native tools.</summary>
        public void Start()
        {
            if (IsRunning) return;

            _tools = new MockToolCollection();
            _server = new MockMcpServer(_tools, _log);
            _client = new MockMcpClient(_server, _log);
            _synchronizer = new NativeToolSynchronizer(_port, _tools, _log);
            _synchronizer.Start();

            _log.WriteLine("[C# host] MCP server started with " + _tools.Count + " native tools");

            /*
             * With the real SDK (full version: SdkAssistantHost in RealSdk/SdkNativeMcpTools.cs):
             *
             *   var toolCollection = new McpServerPrimitiveCollection<McpServerTool>();
             *   _synchronizer = new NativeToolSynchronizer(_port, toolCollection, _log);  // same class, SDK types
             *   _synchronizer.Start();
             *
             *   // In-memory transport between the chat assistant (client) and the server.
             *   var clientToServer = new Pipe();
             *   var serverToClient = new Pipe();
             *   _server = McpServer.Create(
             *       new StreamServerTransport(clientToServer.Reader.AsStream(), serverToClient.Writer.AsStream()),
             *       new McpServerOptions
             *       {
             *           ServerInfo = new Implementation { Name = "BuildingApp", Version = "1.0.0" },
             *           ToolCollection = toolCollection,   // changes => notifications/tools/list_changed
             *       });
             *   _serverTask = _server.RunAsync();
             *
             *   _client = await McpClient.CreateAsync(
             *       new StreamClientTransport(clientToServer.Writer.AsStream(), serverToClient.Reader.AsStream()));
             *
             * To expose the same tools to external clients (Claude Desktop, VS Code, ...),
             * use an HTTP transport (package ModelContextProtocol.AspNetCore) instead of the pipes.
             * C# 7.3 has no 'await using': dispose with try/finally and DisposeAsync().
             */
        }

        /// <summary>Blocking wrapper for the C++/CLI bridge.</summary>
        public void RunDemo()
        {
            RunDemoAsync().GetAwaiter().GetResult();
        }

        /// <summary>
        /// A scripted chat session: what an LLM-driven client would do with the tools.
        /// </summary>
        public async Task RunDemoAsync()
        {
            if (!IsRunning) throw new InvalidOperationException("Call Start() first.");

            Section("1. The client lists the tools");
            JsonArray tools = await _client.ListToolsAsync().ConfigureAwait(false);
            foreach (JsonObject tool in tools.OfType<JsonObject>())
            {
                _log.WriteLine(string.Format("[C# chat]  {0,-24} {1,-24} {2}",
                    (string)tool["name"], (string)tool["title"], AnnotationSummary(tool["annotations"] as JsonObject)));
            }

            Section("2. Full MCP definition of get_walls (schema generated in C++, normalized in C#)");
            var getWalls = tools.OfType<JsonObject>().First(t => (string)t["name"] == "get_walls");
            _log.WriteLine(getWalls.ToJsonString(McpJson.Indented));

            Section("3. Call a tool: C# -> C++/CLI -> C++ -> back");
            await CallAsync("get_walls", "{\"storeys\":[\"OG1\"]}").ConfigureAwait(false);

            Section("4. Editing tools are not registered yet");
            await CallAsync("add_wall", "{\"storey\":\"OG1\",\"material\":\"Brick\",\"length_mm\":3000,\"height_mm\":2600,\"openings\":[]}").ConfigureAwait(false);

            Section("5. A tool changes the tool set: C++ -> C++/CLI -> C# (list_changed)");
            await CallAsync("set_edit_mode", "{\"enabled\":true}").ConfigureAwait(false);
            if (_client.ToolListIsStale)
            {
                JsonArray refreshed = await _client.ListToolsAsync().ConfigureAwait(false);
                _log.WriteLine("[C# chat]  tools now: " + string.Join(", ", refreshed.OfType<JsonObject>().Select(t => (string)t["name"])));
            }

            Section("6. Valid call of a new tool");
            await CallAsync("add_wall", "{\"storey\":\"OG1\",\"material\":\"Brick\",\"length_mm\":3000,\"height_mm\":2600,\"openings\":[{\"width_mm\":900,\"height_mm\":2100}]}").ConfigureAwait(false);

            Section("7. Invalid arguments are rejected by the C++ side (validator, unknown field)");
            await CallAsync("add_wall", "{\"storey\":\"OG1\",\"material\":\"Brick\",\"length_mm\":-5,\"height_mm\":2600,\"openings\":[]}").ConfigureAwait(false);
            await CallAsync("add_wall", "{\"storey\":\"OG1\",\"material\":\"Brick\",\"length_mm\":3000,\"height_mm\":2600,\"openings\":[],\"floor\":\"EG\"}").ConfigureAwait(false);

            Section("8. Failures reported by the application: message for the model, code in _meta");
            // returned as ToolResult<Out>:
            await CallAsync("add_wall", "{\"storey\":\"OG1\",\"material\":\"Brick\",\"length_mm\":500,\"height_mm\":2600,\"openings\":[{\"width_mm\":900,\"height_mm\":2100}]}").ConfigureAwait(false);
            // success flag + out-parameters:
            await CallAsync("delete_wall", "{\"id\":\"W-999\"}").ConfigureAwait(false);
            // thrown toolport::ToolError:
            await CallAsync("count_walls_by_material", "{\"storey\":5}").ConfigureAwait(false);

            Section("9. Dynamic tool (schema and handler defined at runtime in C++)");
            await CallAsync("count_walls_by_material", "{}").ConfigureAwait(false);

            Section("10. Edit mode off again");
            await CallAsync("set_edit_mode", "{\"enabled\":false}").ConfigureAwait(false);
        }

        private async Task CallAsync(string name, string argumentsJson)
        {
            var arguments = (JsonObject)JsonNode.Parse(argumentsJson);
            JsonObject response = await _client.CallToolAsync(name, arguments).ConfigureAwait(false);

            var error = response["error"] as JsonObject;
            if (error != null)
            {
                _log.WriteLine("[C# chat]  protocol error: " + (string)error["message"]);
                return;
            }

            var result = (JsonObject)response["result"];
            bool isError = result["isError"] != null && (bool)result["isError"];
            string text = (string)result["content"][0]["text"];
            if (isError)
            {
                string code = (string)result["_meta"][McpMeta.ErrorCodeKey];
                _log.WriteLine("[C# chat]  tool error [" + code + "] -> " + text);
            }
            else
            {
                _log.WriteLine("[C# chat]  ok -> " + text);
            }
        }

        private static string AnnotationSummary(JsonObject annotations)
        {
            if (annotations == null) return string.Empty;
            return string.Join(" ", annotations
                .Where(p => p.Value is JsonValue && p.Key.EndsWith("Hint", StringComparison.Ordinal))
                .Select(p => p.Key.Replace("Hint", string.Empty) + "=" + p.Value.ToJsonString()));
        }

        private void Section(string title)
        {
            _log.WriteLine();
            _log.WriteLine("=== " + title);
        }

        public void Stop()
        {
            if (_synchronizer != null) _synchronizer.Dispose();
            if (_client != null) _client.Dispose();
            if (_server != null) _server.Dispose();
            _synchronizer = null;
            _client = null;
            _server = null;
            _tools = null;
            _log.WriteLine("[C# host] stopped");
        }

        public void Dispose()
        {
            Stop();
        }
    }
}
