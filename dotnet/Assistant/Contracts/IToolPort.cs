using System.Collections.Generic;

namespace Assistant.Contracts
{
    /// <summary>
    /// The application's tool port as seen from C#. Implemented by the C++/CLI bridge
    /// (ManagedToolPort), which forwards every call to the native toolport::IToolPort.
    /// </summary>
    public interface IToolPort
    {
        /// <summary>
        /// All tools of the application, sorted by name. The native side registers them at
        /// startup; the set does not change afterwards, so the assistant reads it once.
        /// </summary>
        IReadOnlyList<ToolDescriptor> ListTools();

        /// <summary>
        /// Calls a tool. <paramref name="argumentsJson"/> is the MCP "arguments" object as JSON text.
        /// The C++ side parses and validates it, runs the tool and serializes the result.
        /// </summary>
        ToolCallResult Invoke(string toolName, string argumentsJson);
    }
}
