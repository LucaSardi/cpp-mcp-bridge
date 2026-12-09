using System;
using System.Collections.Generic;
using System.Linq;

namespace Assistant.Mcp.Mock
{
    /// <summary>
    /// Stand-in for ModelContextProtocol.Server.McpServerPrimitiveCollection&lt;McpServerTool&gt;
    /// (McpServerOptions.ToolCollection). Same members that the assistant uses:
    /// TryAdd, Remove, TryGetPrimitive, Changed, DeferChangedEvents.
    /// In the SDK, a stateful server sends notifications/tools/list_changed whenever Changed fires.
    /// </summary>
    public sealed class MockToolCollection
    {
        private readonly object _gate = new object();
        private readonly Dictionary<string, MockMcpServerTool> _tools = new Dictionary<string, MockMcpServerTool>(StringComparer.Ordinal);
        private int _deferrals;
        private bool _changedWhileDeferred;

        public event EventHandler Changed;

        public int Count
        {
            get { lock (_gate) return _tools.Count; }
        }

        public bool TryAdd(MockMcpServerTool tool)
        {
            lock (_gate)
            {
                if (_tools.ContainsKey(tool.Name)) return false;
                _tools.Add(tool.Name, tool);
            }
            RaiseChanged();
            return true;
        }

        public bool Remove(MockMcpServerTool tool)
        {
            lock (_gate)
            {
                MockMcpServerTool existing;
                if (!_tools.TryGetValue(tool.Name, out existing) || !ReferenceEquals(existing, tool)) return false;
                _tools.Remove(tool.Name);
            }
            RaiseChanged();
            return true;
        }

        public bool TryGetPrimitive(string name, out MockMcpServerTool tool)
        {
            lock (_gate) return _tools.TryGetValue(name, out tool);
        }

        public MockMcpServerTool[] ToArray()
        {
            lock (_gate) return _tools.Values.OrderBy(t => t.Name, StringComparer.Ordinal).ToArray();
        }

        /// <summary>Batches all changes until the returned object is disposed into one Changed event.</summary>
        public IDisposable DeferChangedEvents()
        {
            lock (_gate) _deferrals++;
            return new Deferral(this);
        }

        private void RaiseChanged()
        {
            lock (_gate)
            {
                if (_deferrals > 0)
                {
                    _changedWhileDeferred = true;
                    return;
                }
            }
            var handler = Changed;
            if (handler != null) handler(this, EventArgs.Empty);
        }

        private void EndDeferral()
        {
            bool raise;
            lock (_gate)
            {
                _deferrals--;
                raise = _deferrals == 0 && _changedWhileDeferred;
                if (raise) _changedWhileDeferred = false;
            }
            if (raise)
            {
                var handler = Changed;
                if (handler != null) handler(this, EventArgs.Empty);
            }
        }

        private sealed class Deferral : IDisposable
        {
            private MockToolCollection _owner;

            public Deferral(MockToolCollection owner)
            {
                _owner = owner;
            }

            public void Dispose()
            {
                var owner = _owner;
                _owner = null;
                if (owner != null) owner.EndDeferral();
            }
        }
    }
}
