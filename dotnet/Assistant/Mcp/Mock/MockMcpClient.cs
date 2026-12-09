using System;
using System.IO;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;

namespace Assistant.Mcp.Mock
{
    /// <summary>
    /// Stand-in for the MCP client inside the chat assistant (ModelContextProtocol.Client.McpClient).
    /// Builds JSON-RPC requests, logs both directions and reacts to list_changed.
    /// </summary>
    public sealed class MockMcpClient : IDisposable
    {
        private readonly MockMcpServer _server;
        private readonly TextWriter _log;
        private int _nextId = 1;

        public MockMcpClient(MockMcpServer server, TextWriter log)
        {
            if (server == null) throw new ArgumentNullException(nameof(server));
            _server = server;
            _log = log ?? TextWriter.Null;
            _server.NotificationSent += OnNotification;
        }

        /// <summary>Set when the server reported a changed tool list; cleared by <see cref="ListToolsAsync"/>.</summary>
        public bool ToolListIsStale { get; private set; }

        public async Task<JsonArray> ListToolsAsync(CancellationToken cancellationToken = default(CancellationToken))
        {
            JsonObject response = await SendAsync("tools/list", new JsonObject(), cancellationToken).ConfigureAwait(false);
            ToolListIsStale = false;
            return (JsonArray)response["result"]["tools"];
        }

        /// <summary>Returns the full JSON-RPC response: either "result" (a CallToolResult) or "error".</summary>
        public Task<JsonObject> CallToolAsync(string name, JsonObject arguments, CancellationToken cancellationToken = default(CancellationToken))
        {
            var parameters = new JsonObject();
            parameters["name"] = name;
            parameters["arguments"] = arguments ?? new JsonObject();
            return SendAsync("tools/call", parameters, cancellationToken);
        }

        private async Task<JsonObject> SendAsync(string method, JsonObject parameters, CancellationToken cancellationToken)
        {
            var request = new JsonObject();
            request["jsonrpc"] = "2.0";
            request["id"] = Interlocked.Increment(ref _nextId) - 1;
            request["method"] = method;
            request["params"] = parameters;

            string requestJson = request.ToJsonString(McpJson.Wire);
            _log.WriteLine("[C# client] -> " + requestJson);
            string responseJson = await _server.HandleRequestAsync(requestJson, cancellationToken).ConfigureAwait(false);
            _log.WriteLine("[C# client] <- " + Shorten(responseJson));
            return (JsonObject)JsonNode.Parse(responseJson);
        }

        private void OnNotification(string notificationJson)
        {
            var notification = JsonNode.Parse(notificationJson) as JsonObject;
            if (notification != null && (string)notification["method"] == "notifications/tools/list_changed")
            {
                // A real client would call tools/list again and update the model's tool list.
                ToolListIsStale = true;
            }
        }

        private static string Shorten(string json)
        {
            const int max = 400;
            return json.Length <= max ? json : json.Substring(0, max) + " ...(" + json.Length + " chars)";
        }

        public void Dispose()
        {
            _server.NotificationSent -= OnNotification;
        }
    }
}
