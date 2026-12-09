using System;
using System.Collections.Generic;
using System.Linq;

namespace Assistant.Mcp.Mock
{
    /// <summary>
    /// Stand-in for ModelContextProtocol.Server.McpServerPrimitiveCollection&lt;McpServerTool&gt;
    /// (McpServerOptions.ToolCollection). Same members that the assistant uses:
    /// TryAdd and TryGetPrimitive.
    /// </summary>
    public sealed class MockToolCollection
    {
        private readonly object _gate = new object();
        private readonly Dictionary<string, MockMcpServerTool> _tools = new Dictionary<string, MockMcpServerTool>(StringComparer.Ordinal);

        public int Count
        {
            get { lock (_gate) return _tools.Count; }
        }

        public bool TryAdd(MockMcpServerTool tool)
        {
            if (tool == null) throw new ArgumentNullException(nameof(tool));
            lock (_gate)
            {
                if (_tools.ContainsKey(tool.Name)) return false;
                _tools.Add(tool.Name, tool);
                return true;
            }
        }

        public bool TryGetPrimitive(string name, out MockMcpServerTool tool)
        {
            lock (_gate) return _tools.TryGetValue(name, out tool);
        }

        public MockMcpServerTool[] ToArray()
        {
            lock (_gate) return _tools.Values.OrderBy(t => t.Name, StringComparer.Ordinal).ToArray();
        }
    }
}
