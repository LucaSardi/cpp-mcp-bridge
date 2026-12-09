using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;

namespace Assistant.Mcp.Mock
{
    /// <summary>
    /// Stand-in for ModelContextProtocol.Server.McpServerTool.
    /// The SDK uses typed objects (Tool, CallToolResult); the mock uses their JSON form,
    /// which is exactly what travels over the wire.
    /// </summary>
    public abstract class MockMcpServerTool
    {
        /// <summary>SDK: ProtocolTool.Name</summary>
        public abstract string Name { get; }

        /// <summary>SDK: Tool ProtocolTool { get; } — the object tools/list returns.</summary>
        public abstract JsonObject ProtocolTool { get; }

        /// <summary>
        /// SDK: ValueTask&lt;CallToolResult&gt; InvokeAsync(RequestContext&lt;CallToolRequestParams&gt;, CancellationToken)
        /// </summary>
        public abstract Task<JsonObject> InvokeAsync(JsonObject arguments, CancellationToken cancellationToken);
    }
}
