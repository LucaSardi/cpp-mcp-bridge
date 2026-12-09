using System;
using System.Collections.Generic;

namespace Assistant.Contracts
{
    /// <summary>
    /// The application's tool port as seen from C#. Implemented by the C++/CLI bridge
    /// (ManagedToolPort), which forwards every call to the native toolport::IToolPort.
    /// </summary>
    public interface IToolPort
    {
        /// <summary>All currently registered tools, sorted by name.</summary>
        IReadOnlyList<ToolDescriptor> ListTools();

        /// <summary>
        /// Calls a tool. <paramref name="argumentsJson"/> is the MCP "arguments" object as JSON text.
        /// The C++ side parses and validates it, runs the tool and serializes the result.
        /// </summary>
        ToolCallResult Invoke(string toolName, string argumentsJson);

        /// <summary>Incremented on every change of the tool set.</summary>
        ulong Revision { get; }

        /// <summary>
        /// Raised after the tool set changed (tool added, replaced or removed). May be raised
        /// on any thread, including synchronously inside <see cref="Invoke"/> when a tool
        /// changes the tool set.
        /// </summary>
        event EventHandler ToolsChanged;
    }
}
