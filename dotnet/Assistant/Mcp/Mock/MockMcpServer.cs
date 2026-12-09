using System;
using System.IO;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;

namespace Assistant.Mcp.Mock
{
    /// <summary>
    /// Minimal stand-in for an MCP server (ModelContextProtocol.Server.McpServer).
    /// Speaks real MCP JSON-RPC messages for tools/list and tools/call and sends
    /// notifications/tools/list_changed when the tool collection changes — enough to see
    /// the complete flow without the SDK. It does not implement the rest of the protocol
    /// (initialization, capabilities negotiation, paging, resources, prompts, ...).
    /// </summary>
    public sealed class MockMcpServer : IDisposable
    {
        private readonly MockToolCollection _tools;
        private readonly TextWriter _log;

        public MockMcpServer(MockToolCollection tools, TextWriter log)
        {
            if (tools == null) throw new ArgumentNullException(nameof(tools));
            _tools = tools;
            _log = log ?? TextWriter.Null;
            _tools.Changed += OnToolsChanged;
        }

        /// <summary>Fired with the serialized JSON-RPC notification (server -> client).</summary>
        public event Action<string> NotificationSent;

        /// <summary>Handles one JSON-RPC request and returns the serialized response.</summary>
        public async Task<string> HandleRequestAsync(string requestJson, CancellationToken cancellationToken)
        {
            JsonObject request;
            try
            {
                request = JsonNode.Parse(requestJson) as JsonObject;
            }
            catch (JsonException e)
            {
                return Error(null, -32700, "Parse error: " + e.Message);
            }
            if (request == null) return Error(null, -32600, "Invalid request");

            JsonNode id = request["id"] == null ? null : request["id"].DeepClone();
            var methodValue = request["method"] as JsonValue;
            string method;
            if (methodValue == null || !methodValue.TryGetValue(out method)) return Error(id, -32600, "Invalid request: missing method");
            var parameters = request["params"] as JsonObject;

            switch (method)
            {
                case "tools/list":
                    return Result(id, ListTools());

                case "tools/call":
                    return await CallToolAsync(id, parameters, cancellationToken).ConfigureAwait(false);

                default:
                    return Error(id, -32601, "Method not found: " + method);
            }
        }

        private JsonObject ListTools()
        {
            var tools = new JsonArray();
            foreach (var tool in _tools.ToArray())
            {
                tools.Add(tool.ProtocolTool);
            }
            var result = new JsonObject();
            result["tools"] = tools;
            return result;
        }

        private async Task<string> CallToolAsync(JsonNode id, JsonObject parameters, CancellationToken cancellationToken)
        {
            var nameValue = parameters == null ? null : parameters["name"] as JsonValue;
            string name;
            if (nameValue == null || !nameValue.TryGetValue(out name) || string.IsNullOrEmpty(name)) return Error(id, -32602, "Missing tool name");

            MockMcpServerTool tool;
            if (!_tools.TryGetPrimitive(name, out tool))
            {
                // Unknown tools are a protocol error in MCP (not a tool result with isError).
                return Error(id, -32602, "Unknown tool: " + name);
            }

            JsonNode argumentsNode = parameters["arguments"];
            if (argumentsNode != null && !(argumentsNode is JsonObject))
            {
                return Error(id, -32602, "'arguments' must be an object");
            }

            var arguments = argumentsNode == null ? new JsonObject() : (JsonObject)argumentsNode.DeepClone();
            JsonObject result;
            try
            {
                result = await tool.InvokeAsync(arguments, cancellationToken).ConfigureAwait(false);
            }
            catch (OperationCanceledException)
            {
                throw;
            }
            catch (Exception e)
            {
                // Like the SDK: an exception in a tool becomes a tool result with isError.
                result = new JsonObject();
                var content = new JsonArray();
                var text = new JsonObject();
                text["type"] = "text";
                text["text"] = "An error occurred invoking '" + name + "': " + e.Message;
                content.Add(text);
                result["content"] = content;
                result["isError"] = true;
            }
            return Result(id, result);
        }

        private void OnToolsChanged(object sender, EventArgs e)
        {
            var notification = new JsonObject();
            notification["jsonrpc"] = "2.0";
            notification["method"] = "notifications/tools/list_changed";
            string json = notification.ToJsonString(McpJson.Wire);
            _log.WriteLine("[C# server] " + json);

            var handler = NotificationSent;
            if (handler != null) handler(json);
        }

        private static string Result(JsonNode id, JsonObject result)
        {
            var response = new JsonObject();
            response["jsonrpc"] = "2.0";
            response["id"] = id;
            response["result"] = result;
            return response.ToJsonString(McpJson.Wire);
        }

        private static string Error(JsonNode id, int code, string message)
        {
            var error = new JsonObject();
            error["code"] = code;
            error["message"] = message;
            var response = new JsonObject();
            response["jsonrpc"] = "2.0";
            response["id"] = id;
            response["error"] = error;
            return response.ToJsonString(McpJson.Wire);
        }

        public void Dispose()
        {
            _tools.Changed -= OnToolsChanged;
        }
    }
}
