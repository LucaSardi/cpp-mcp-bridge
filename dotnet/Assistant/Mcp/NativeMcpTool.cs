using System;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using Assistant.Contracts;
using Assistant.Mcp.Mock;

namespace Assistant.Mcp
{
    /// <summary>
    /// One native tool as an MCP tool. Mirrors ModelContextProtocol.Server.McpServerTool:
    /// ProtocolTool = what tools/list shows, InvokeAsync = what tools/call runs.
    /// The real SDK version of this class is SdkNativeMcpTool in RealSdk/SdkNativeMcpTools.cs.
    /// </summary>
    public sealed class NativeMcpTool : MockMcpServerTool
    {
        private readonly IToolPort _port;
        private readonly JsonObject _protocolTool;
        private readonly bool _hasOutputSchema;

        public NativeMcpTool(IToolPort port, ToolDescriptor descriptor)
        {
            if (port == null) throw new ArgumentNullException(nameof(port));
            if (descriptor == null) throw new ArgumentNullException(nameof(descriptor));

            _port = port;
            Descriptor = descriptor;
            _protocolTool = McpToolDefinition.FromDescriptor(descriptor);
            _hasOutputSchema = descriptor.OutputSchemaJson != null;
            Fingerprint = _protocolTool.ToJsonString();
        }

        public ToolDescriptor Descriptor { get; }

        /// <summary>Serialized definition; used to detect changed tools when re-syncing.</summary>
        public string Fingerprint { get; }

        public override string Name => Descriptor.Name;

        public override JsonObject ProtocolTool => (JsonObject)_protocolTool.DeepClone();

        public override Task<JsonObject> InvokeAsync(JsonObject arguments, CancellationToken cancellationToken)
        {
            cancellationToken.ThrowIfCancellationRequested();

            // Optional: validate against ProtocolTool["inputSchema"] here (e.g. with JsonSchema.Net)
            // to report all errors at once. The C++ side validates in any case.
            string argumentsJson = arguments == null ? "{}" : arguments.ToJsonString(McpJson.Wire);

            // C# -> C++/CLI -> C++ (parse, validate, run, serialize) -> C++/CLI -> C#
            ToolCallResult result = _port.Invoke(Descriptor.Name, argumentsJson);

            return Task.FromResult(ToCallToolResult(result, _hasOutputSchema));
        }

        /// <summary>Builds an MCP CallToolResult from the native result.</summary>
        internal static JsonObject ToCallToolResult(ToolCallResult result, bool hasOutputSchema)
        {
            var callResult = new JsonObject();
            var content = new JsonArray();
            callResult["content"] = content;

            if (result.IsSuccess)
            {
                // Text block for clients that ignore structuredContent, plus the structured value.
                content.Add(TextBlock(result.Json));
                if (hasOutputSchema) callResult["structuredContent"] = JsonNode.Parse(result.Json);
                callResult["isError"] = false;
            }
            else
            {
                // Tool execution errors go back to the model (isError), so it can correct itself.
                // The code is for software (client, logs), so it travels in _meta, not in the text.
                content.Add(TextBlock(ToolErrorText.For(result)));
                callResult["isError"] = true;
                var meta = new JsonObject();
                meta[McpMeta.ErrorCodeKey] = result.ErrorCode;
                callResult["_meta"] = meta;
            }
            return callResult;
        }

        private static JsonObject TextBlock(string text)
        {
            var block = new JsonObject();
            block["type"] = "text";
            block["text"] = text;
            return block;
        }
    }

    // The same tool with the real SDK (McpServerTool): see RealSdk/SdkNativeMcpTools.cs, class SdkNativeMcpTool.
}
