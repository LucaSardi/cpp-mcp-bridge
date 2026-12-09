using System.Text.Encodings.Web;
using System.Text.Json;

namespace Assistant.Mcp
{
    /// <summary>Serializer settings for MCP messages.</summary>
    internal static class McpJson
    {
        /// <summary>
        /// Compact output; quotes and non-ASCII characters inside strings are written as-is
        /// instead of " / ä (both are valid JSON, this one is readable in logs).
        /// </summary>
        public static readonly JsonSerializerOptions Wire = new JsonSerializerOptions
        {
            Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
        };

        public static readonly JsonSerializerOptions Indented = new JsonSerializerOptions
        {
            Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
            WriteIndented = true,
        };
    }
}
