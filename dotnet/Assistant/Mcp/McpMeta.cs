namespace Assistant.Mcp
{
    /// <summary>Keys this assistant uses in MCP "_meta" objects.</summary>
    public static class McpMeta
    {
        /// <summary>
        /// Error code of a failed tool call (CallToolResult._meta). Reverse-DNS prefix as the MCP
        /// specification recommends; replace "com.example" with your organization's domain.
        /// </summary>
        public const string ErrorCodeKey = "com.example/errorCode";
    }
}
