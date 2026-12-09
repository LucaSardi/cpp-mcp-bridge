using System;
using System.IO;
using Assistant.Contracts;
using Assistant.Mcp.Mock;

namespace Assistant.Mcp
{
    /// <summary>
    /// Fills the MCP tool collection from the native port. The native tool set is fixed, so
    /// this runs once when the assistant starts.
    /// </summary>
    public static class NativeToolRegistration
    {
        /// <summary>Registers every native tool and returns how many were registered.</summary>
        public static int RegisterAll(IToolPort port, MockToolCollection tools, TextWriter log) // SDK: McpServerPrimitiveCollection<McpServerTool>
        {
            if (port == null) throw new ArgumentNullException(nameof(port));
            if (tools == null) throw new ArgumentNullException(nameof(tools));
            log = log ?? TextWriter.Null;

            int registered = 0;
            foreach (ToolDescriptor descriptor in port.ListTools())
            {
                NativeMcpTool tool;
                try
                {
                    tool = new NativeMcpTool(port, descriptor);
                }
                catch (Exception e)
                {
                    // A broken schema must not take down all other tools.
                    log.WriteLine("[C# host] skipping tool '" + descriptor.Name + "': " + e.Message);
                    continue;
                }

                if (tools.TryAdd(tool)) registered++;
            }
            return registered;
        }
    }
}
