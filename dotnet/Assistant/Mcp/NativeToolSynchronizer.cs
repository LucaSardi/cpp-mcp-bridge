using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using Assistant.Contracts;
using Assistant.Mcp.Mock;

namespace Assistant.Mcp
{
    /// <summary>
    /// Keeps the MCP tool collection in sync with the native port.
    ///
    /// Start() registers every native tool. Afterwards every IToolPort.ToolsChanged
    /// (C++ -> C++/CLI -> C#) triggers a re-sync: new tools are added, removed tools are
    /// removed, changed tools are replaced. All changes of one sync are batched, so the
    /// client receives a single notifications/tools/list_changed.
    /// </summary>
    public sealed class NativeToolSynchronizer : IDisposable
    {
        private readonly IToolPort _port;
        private readonly MockToolCollection _tools; // SDK: McpServerPrimitiveCollection<McpServerTool>
        private readonly TextWriter _log;
        private readonly object _syncGate = new object();
        private bool _started;

        public NativeToolSynchronizer(IToolPort port, MockToolCollection tools, TextWriter log)
        {
            if (port == null) throw new ArgumentNullException(nameof(port));
            if (tools == null) throw new ArgumentNullException(nameof(tools));
            _port = port;
            _tools = tools;
            _log = log ?? TextWriter.Null;
        }

        public void Start()
        {
            if (_started) return;
            _started = true;
            _port.ToolsChanged += OnToolsChanged;
            Sync();
        }

        /// <summary>Brings the collection in line with the port. Safe to call at any time.</summary>
        public void Sync()
        {
            lock (_syncGate)
            {
                IReadOnlyList<ToolDescriptor> descriptors = _port.ListTools();
                var existing = _tools.ToArray().OfType<NativeMcpTool>().ToDictionary(t => t.Name, StringComparer.Ordinal);
                var seen = new HashSet<string>(StringComparer.Ordinal);
                int added = 0, replaced = 0, removed = 0;

                using (_tools.DeferChangedEvents())
                {
                    foreach (var descriptor in descriptors)
                    {
                        seen.Add(descriptor.Name);

                        NativeMcpTool tool;
                        try
                        {
                            tool = new NativeMcpTool(_port, descriptor);
                        }
                        catch (Exception e)
                        {
                            // A broken schema must not take down all other tools.
                            _log.WriteLine("[C# sync] skipping tool '" + descriptor.Name + "': " + e.Message);
                            continue;
                        }

                        NativeMcpTool current;
                        if (existing.TryGetValue(descriptor.Name, out current))
                        {
                            if (current.Fingerprint == tool.Fingerprint) continue;
                            _tools.Remove(current);
                            replaced++;
                        }
                        else
                        {
                            added++;
                        }
                        _tools.TryAdd(tool);
                    }

                    foreach (var stale in existing.Values.Where(t => !seen.Contains(t.Name)))
                    {
                        _tools.Remove(stale);
                        removed++;
                    }
                }

                _log.WriteLine(string.Format(
                    "[C# sync] native revision {0}: {1} tools ({2} added, {3} replaced, {4} removed)",
                    _port.Revision, _tools.Count, added, replaced, removed));
            }
        }

        private void OnToolsChanged(object sender, EventArgs e)
        {
            _log.WriteLine("[C# sync] ToolsChanged received from C++");
            Sync();
        }

        public void Dispose()
        {
            if (_started)
            {
                _port.ToolsChanged -= OnToolsChanged;
                _started = false;
            }
        }
    }
}
