using System;
using Assistant.Contracts;

namespace Assistant.Mcp
{
    /// <summary>The text the model reads when a tool call failed.</summary>
    public static class ToolErrorText
    {
        public static string For(ToolCallResult result)
        {
            if (result == null) throw new ArgumentNullException(nameof(result));
            switch (result.Status)
            {
                case ToolCallStatus.Ok: throw new ArgumentException("The call succeeded.", nameof(result));
                case ToolCallStatus.InvalidArguments: return "Invalid arguments: " + result.ErrorMessage;
                case ToolCallStatus.UnknownTool: return "Unknown tool: " + result.ErrorMessage;
                case ToolCallStatus.InternalError: return "Internal error: " + result.ErrorMessage;
                default: return result.ErrorMessage;
            }
        }
    }
}
