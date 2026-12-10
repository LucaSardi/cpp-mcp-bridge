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

            // The native tool set is fixed, so it is read once, here.
            _tools = new MockToolCollection();
            int registered = NativeToolRegistration.RegisterAll(_port, _tools, _log);
            _server = new MockMcpServer(_tools);
            _client = new MockMcpClient(_server, _log);

            _log.WriteLine("[C# host] MCP server started with " + registered + " native tools");

            /*
             * With the real SDK (full version: SdkAssistantHost in RealSdk/SdkNativeMcpTools.cs):
             *
             *   var toolCollection = new McpServerPrimitiveCollection<McpServerTool>();
             *   foreach (var descriptor in _port.ListTools())
             *       toolCollection.TryAdd(new SdkNativeMcpTool(_port, descriptor));
             *
             *   // In-memory transport between the chat assistant (client) and the server.
             *   var clientToServer = new Pipe();
             *   var serverToClient = new Pipe();
             *   _server = McpServer.Create(
             *       new StreamServerTransport(clientToServer.Reader.AsStream(), serverToClient.Writer.AsStream()),
             *       new McpServerOptions
             *       {
             *           ServerInfo = new Implementation { Name = "BuildingApp", Version = "1.0.0" },
             *           ToolCollection = toolCollection,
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

            Section("4. A tool that changes the model");
            await CallAsync("add_wall", "{\"storey\":\"OG1\",\"material\":\"Brick\",\"length_mm\":3000,\"height_mm\":2600,\"openings\":[{\"width_mm\":900,\"height_mm\":2100}]}").ConfigureAwait(false);

            Section("5. Invalid arguments are rejected by the C++ side (validator, unknown field)");
            await CallAsync("add_wall", "{\"storey\":\"OG1\",\"material\":\"Brick\",\"length_mm\":-5,\"height_mm\":2600,\"openings\":[]}").ConfigureAwait(false);
            await CallAsync("add_wall", "{\"storey\":\"OG1\",\"material\":\"Brick\",\"length_mm\":3000,\"height_mm\":2600,\"openings\":[],\"floor\":\"EG\"}").ConfigureAwait(false);

            Section("6. Failures reported by the application: message for the model, code in _meta");
            // returned as ToolResult<Out>:
            await CallAsync("add_wall", "{\"storey\":\"OG1\",\"material\":\"Brick\",\"length_mm\":500,\"height_mm\":2600,\"openings\":[{\"width_mm\":900,\"height_mm\":2100}]}").ConfigureAwait(false);
            // success flag + out-parameters:
            await CallAsync("delete_wall", "{\"id\":\"W-999\"}").ConfigureAwait(false);
            // thrown toolport::ToolError:
            await CallAsync("count_walls_by_material", "{\"storey\":5}").ConfigureAwait(false);

            Section("7. Dynamic tool (schema and handler defined at runtime in C++)");
            await CallAsync("count_walls_by_material", "{}").ConfigureAwait(false);

            Section("8. Second tool set (C++ class RoomTools): nested input with several lists");
            await CallAsync("add_rooms",
                "{\"storey\":\"OG1\"," +
                "\"defaults\":{\"ceiling_height_mm\":2600,\"finishes\":[{\"surface\":\"Ceiling\",\"material\":\"Gypsum plaster\",\"thickness_mm\":12.5}]}," +
                "\"rooms\":[" +
                "{\"name\":\"Bedroom\",\"usage\":\"Living\"," +
                "\"outline\":[{\"x_mm\":0,\"y_mm\":0},{\"x_mm\":4000,\"y_mm\":0},{\"x_mm\":4000,\"y_mm\":3500},{\"x_mm\":0,\"y_mm\":3500}]," +
                "\"wall_ids\":[\"W-003\"]," +
                "\"finishes\":[{\"surface\":\"Floor\",\"material\":\"Oak parquet\",\"thickness_mm\":15}]," +
                "\"fixtures\":[{\"type\":\"radiator\",\"position\":{\"x_mm\":200,\"y_mm\":1750}},{\"type\":\"socket\",\"position\":{\"x_mm\":3900,\"y_mm\":300},\"note\":\"double\"}]}," +
                "{\"name\":\"Shower\",\"usage\":\"Bath\"," +
                "\"outline\":[{\"x_mm\":4000,\"y_mm\":0},{\"x_mm\":6000,\"y_mm\":0},{\"x_mm\":4000,\"y_mm\":3000}]," +
                "\"wall_ids\":[],\"finishes\":[],\"fixtures\":[],\"ceiling_height_mm\":2400}]}").ConfigureAwait(false);
            // a validator three levels down:
            await CallAsync("add_rooms",
                "{\"storey\":\"EG\",\"rooms\":[{\"name\":\"Hall\",\"usage\":\"Corridor\"," +
                "\"outline\":[{\"x_mm\":0,\"y_mm\":0},{\"x_mm\":1000,\"y_mm\":0},{\"x_mm\":1000,\"y_mm\":1000}]," +
                "\"wall_ids\":[],\"finishes\":[{\"surface\":\"Floor\",\"material\":\"Screed\",\"thickness_mm\":0}],\"fixtures\":[]}]}").ConfigureAwait(false);
            // a failure reported by the tool; nothing is created:
            await CallAsync("add_rooms",
                "{\"storey\":\"EG\",\"rooms\":[{\"name\":\"Store\",\"usage\":\"Storage\"," +
                "\"outline\":[{\"x_mm\":0,\"y_mm\":0},{\"x_mm\":1000,\"y_mm\":0},{\"x_mm\":1000,\"y_mm\":1000}]," +
                "\"wall_ids\":[\"W-999\"],\"finishes\":[],\"fixtures\":[]}]}").ConfigureAwait(false);

            Section("9. Nested output: rooms grouped by storey, with totals per usage");
            await CallAsync("get_room_schedule", "{\"storeys\":[\"OG1\"],\"usages\":[],\"detail\":{\"fixtures\":false}}").ConfigureAwait(false);
        }

        /// <summary>
        /// Lets the client list the tools and logs the full MCP definition of one of them.
        /// Blocking wrapper for the C++/CLI bridge.
        /// </summary>
        public void ShowTool(string name)
        {
            if (!IsRunning) throw new InvalidOperationException("Call Start() first.");
            JsonArray tools = _client.ListToolsAsync().GetAwaiter().GetResult();
            JsonObject tool = tools.OfType<JsonObject>().FirstOrDefault(t => (string)t["name"] == name);
            _log.WriteLine(tool == null ? "[C# chat]  no tool named '" + name + "'" : tool.ToJsonString(McpJson.Indented));
        }

        /// <summary>
        /// Lets the client call one tool and logs the outcome. Blocking wrapper for the
        /// C++/CLI bridge, so the native demo can call tools between its own steps.
        /// </summary>
        public void CallTool(string name, string argumentsJson)
        {
            if (!IsRunning) throw new InvalidOperationException("Call Start() first.");
            CallAsync(name, argumentsJson).GetAwaiter().GetResult();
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
            if (!IsRunning) return;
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
