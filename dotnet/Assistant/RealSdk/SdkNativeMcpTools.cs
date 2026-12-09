// =====================================================================================
//  REFERENCE ONLY - NOT COMPILED
//
//  This file shows the production version of the C# side with the real MCP C# SDK
//  (https://github.com/modelcontextprotocol/csharp-sdk, package "ModelContextProtocol").
//  It is excluded from the build (see <Compile Remove="RealSdk\**" /> in Assistant.csproj),
//  so the repository builds without the SDK.
//
//  Written against ModelContextProtocol 2.2.0, C# 7.3, .NET Framework 4.8 (the SDK targets
//  netstandard2.0). API names were taken from the SDK sources.
//
//  To switch from the mock to this implementation:
//    1. Assistant.csproj: add
//         <PackageReference Include="ModelContextProtocol" Version="2.2.0" />
//       and delete the line <Compile Remove="RealSdk\**" />.
//    2. Delete Mcp/Mock/*, Mcp/NativeMcpTool.cs, Mcp/NativeToolSynchronizer.cs and
//       AssistantHost.cs (they are replaced by the classes below), or keep both and
//       let the C++/CLI bridge create SdkAssistantHost instead of AssistantHost.
//    3. SchemaNormalizer and the contracts (IToolPort, ToolDescriptor) stay unchanged.
// =====================================================================================

using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Pipelines;
using System.Linq;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using Assistant.Contracts;
using Assistant.Mcp;
using ModelContextProtocol;
using ModelContextProtocol.Client;
using ModelContextProtocol.Protocol;
using ModelContextProtocol.Server;

namespace Assistant.RealSdk
{
    /// <summary>Native tool descriptor -> SDK <see cref="Tool"/> (what tools/list returns).</summary>
    public static class SdkToolFactory
    {
        public static Tool ToSdkTool(ToolDescriptor d)
        {
            // 'Name' is a C# 11 'required' member. With the VS 2022 / .NET SDK compiler this
            // compiles at LangVersion 7.3 as long as it is set in the object initializer.
            return new Tool
            {
                Name = d.Name,
                Title = d.Title,
                Description = d.Description,
                InputSchema = ToElement(SchemaNormalizer.Normalize(d.InputSchemaJson)),
                OutputSchema = d.OutputSchemaJson == null
                    ? (JsonElement?)null
                    : ToElement(SchemaNormalizer.Normalize(d.OutputSchemaJson)),
                Annotations = d.Annotations.IsEmpty ? null : new ToolAnnotations
                {
                    Title = d.Annotations.Title,
                    ReadOnlyHint = d.Annotations.ReadOnlyHint,
                    DestructiveHint = d.Annotations.DestructiveHint,
                    IdempotentHint = d.Annotations.IdempotentHint,
                    OpenWorldHint = d.Annotations.OpenWorldHint,
                },
                Icons = d.Icons.Count == 0 ? null : d.Icons.Select(i => new Icon
                {
                    Source = i.Src,
                    MimeType = i.MimeType,
                    Sizes = i.Sizes.Count == 0 ? null : i.Sizes.ToList(),
                    Theme = i.Theme,
                }).ToList(),
                Meta = d.MetaJson == null ? null : (JsonObject)JsonNode.Parse(d.MetaJson),
            };
        }

        private static JsonElement ToElement(JsonObject schema)
        {
            using (var document = JsonDocument.Parse(schema.ToJsonString()))
            {
                return document.RootElement.Clone();
            }
        }
    }

    /// <summary>
    /// One native tool as an SDK tool. The SDK calls <see cref="InvokeAsync"/> for every
    /// tools/call with this name; the call goes C# -> C++/CLI -> C++ and back.
    /// </summary>
    public sealed class SdkNativeMcpTool : McpServerTool
    {
        private readonly IToolPort _port;
        private readonly Tool _tool;
        private readonly bool _hasOutputSchema;

        public SdkNativeMcpTool(IToolPort port, ToolDescriptor descriptor)
        {
            if (port == null) throw new ArgumentNullException(nameof(port));
            if (descriptor == null) throw new ArgumentNullException(nameof(descriptor));

            _port = port;
            _tool = SdkToolFactory.ToSdkTool(descriptor);
            _hasOutputSchema = descriptor.OutputSchemaJson != null;
            Fingerprint = JsonSerializer.Serialize(_tool, McpJsonUtilities.DefaultOptions);
        }

        /// <summary>Serialized definition; used to detect changed tools when re-syncing.</summary>
        public string Fingerprint { get; }

        public override Tool ProtocolTool => _tool;

        /// <summary>Attributes of a reflected method; native tools have none.</summary>
        public override IReadOnlyList<object> Metadata => Array.Empty<object>();

        public override ValueTask<CallToolResult> InvokeAsync(
            RequestContext<CallToolRequestParams> request,
            CancellationToken cancellationToken = default(CancellationToken))
        {
            if (request == null) throw new ArgumentNullException(nameof(request));
            cancellationToken.ThrowIfCancellationRequested();

            // Arguments arrive as IDictionary<string, JsonElement>; the C++ side wants JSON text.
            string argumentsJson = request.Params == null || request.Params.Arguments == null
                ? "{}"
                : JsonSerializer.Serialize(request.Params.Arguments, McpJsonUtilities.DefaultOptions);

            // Optional: validate against _tool.InputSchema first (e.g. JsonSchema.Net) to report
            // all errors at once. The C++ side validates in any case.

            ToolCallResult result = _port.Invoke(_tool.Name, argumentsJson);

            var callResult = new CallToolResult();
            if (result.IsSuccess)
            {
                // Text for clients that ignore structuredContent, plus the structured value.
                callResult.Content.Add(new TextContentBlock { Text = result.Json });
                if (_hasOutputSchema)
                {
                    using (var document = JsonDocument.Parse(result.Json))
                    {
                        callResult.StructuredContent = document.RootElement.Clone();
                    }
                }
            }
            else
            {
                // Tool execution error: goes back to the model so it can correct the call.
                callResult.IsError = true;
                callResult.Content.Add(new TextContentBlock { Text = ErrorText(result) });
            }

            return new ValueTask<CallToolResult>(callResult);
        }

        private static string ErrorText(ToolCallResult result)
        {
            string message = result.Json;
            try
            {
                var body = JsonNode.Parse(result.Json) as JsonObject;
                JsonNode error;
                if (body != null && body.TryGetPropertyValue("error", out error) && error is JsonValue)
                {
                    message = error.GetValue<string>();
                }
            }
            catch (JsonException)
            {
            }

            switch (result.Status)
            {
                case ToolCallStatus.InvalidArguments: return "Invalid arguments: " + message;
                case ToolCallStatus.UnknownTool: return "Unknown tool: " + message;
                case ToolCallStatus.InternalError: return "Internal error: " + message;
                default: return message;
            }
        }
    }

    /// <summary>
    /// Keeps the SDK tool collection in sync with the native port. Every change of the
    /// collection makes the SDK send notifications/tools/list_changed (stateful transports);
    /// DeferChangedEvents batches one sync into a single notification.
    /// </summary>
    public sealed class SdkNativeToolSynchronizer : IDisposable
    {
        private readonly IToolPort _port;
        private readonly McpServerPrimitiveCollection<McpServerTool> _tools;
        private readonly TextWriter _log;
        private readonly object _syncGate = new object();
        private bool _started;

        public SdkNativeToolSynchronizer(IToolPort port, McpServerPrimitiveCollection<McpServerTool> tools, TextWriter log)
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
            _port.ToolsChanged += OnToolsChanged;   // C++ -> C++/CLI -> C#
            Sync();
        }

        public void Sync()
        {
            lock (_syncGate)
            {
                IReadOnlyList<ToolDescriptor> descriptors = _port.ListTools();
                var existing = _tools.ToArray().OfType<SdkNativeMcpTool>()
                    .ToDictionary(t => t.ProtocolTool.Name, StringComparer.Ordinal);
                var seen = new HashSet<string>(StringComparer.Ordinal);

                using (_tools.DeferChangedEvents())
                {
                    foreach (var descriptor in descriptors)
                    {
                        seen.Add(descriptor.Name);

                        SdkNativeMcpTool tool;
                        try
                        {
                            tool = new SdkNativeMcpTool(_port, descriptor);
                        }
                        catch (Exception e)
                        {
                            _log.WriteLine("skipping tool '" + descriptor.Name + "': " + e.Message);
                            continue;
                        }

                        SdkNativeMcpTool current;
                        if (existing.TryGetValue(descriptor.Name, out current))
                        {
                            if (current.Fingerprint == tool.Fingerprint) continue;
                            _tools.Remove(current);
                        }
                        _tools.TryAdd(tool);
                    }

                    foreach (var stale in existing.Values.Where(t => !seen.Contains(t.ProtocolTool.Name)))
                    {
                        _tools.Remove(stale);
                    }
                }
            }
        }

        private void OnToolsChanged(object sender, EventArgs e)
        {
            Sync();
        }

        public void Dispose()
        {
            if (!_started) return;
            _port.ToolsChanged -= OnToolsChanged;
            _started = false;
        }
    }

    /// <summary>
    /// In-process MCP server plus the client used by the chat assistant, connected by
    /// in-memory pipes. Created by the C++/CLI bridge with the ManagedToolPort.
    /// For external clients (Claude Desktop, VS Code, ...) use an HTTP transport
    /// (package ModelContextProtocol.AspNetCore) instead of the pipes.
    /// </summary>
    public sealed class SdkAssistantHost : IDisposable
    {
        private readonly IToolPort _port;
        private readonly TextWriter _log;
        private readonly CancellationTokenSource _shutdown = new CancellationTokenSource();

        private McpServerPrimitiveCollection<McpServerTool> _tools;
        private SdkNativeToolSynchronizer _synchronizer;
        private McpServer _server;
        private Task _serverTask;
        private McpClient _client;
        private IAsyncDisposable _listChangedRegistration;

        public SdkAssistantHost(IToolPort port, TextWriter log)
        {
            if (port == null) throw new ArgumentNullException(nameof(port));
            _port = port;
            _log = log ?? TextWriter.Null;
        }

        /// <summary>The MCP client the chat UI / LLM loop uses.</summary>
        public McpClient Client => _client;

        /// <summary>Blocking wrapper for the C++/CLI bridge.</summary>
        public void Start()
        {
            StartAsync(CancellationToken.None).GetAwaiter().GetResult();
        }

        public async Task StartAsync(CancellationToken cancellationToken)
        {
            // 1. Tool collection, filled from the native port and kept in sync.
            _tools = new McpServerPrimitiveCollection<McpServerTool>();
            _synchronizer = new SdkNativeToolSynchronizer(_port, _tools, _log);
            _synchronizer.Start();

            // 2. Server on one end of two in-memory pipes.
            var clientToServer = new Pipe();
            var serverToClient = new Pipe();
            _server = McpServer.Create(
                new StreamServerTransport(clientToServer.Reader.AsStream(), serverToClient.Writer.AsStream()),
                new McpServerOptions
                {
                    ServerInfo = new Implementation { Name = "BuildingApp", Version = "1.0.0" },
                    ToolCollection = _tools,   // non-null => tools capability with listChanged
                });
            _serverTask = _server.RunAsync(_shutdown.Token);

            // 3. Client on the other end.
            _client = await McpClient.CreateAsync(
                new StreamClientTransport(clientToServer.Writer.AsStream(), serverToClient.Reader.AsStream()),
                null, null, cancellationToken).ConfigureAwait(false);

            _listChangedRegistration = _client.RegisterNotificationHandler(
                NotificationMethods.ToolListChangedNotification,
                (notification, ct) =>
                {
                    // Re-read the tools and hand them to the LLM on its next turn.
                    _log.WriteLine("tool list changed");
                    return default(ValueTask);
                });
        }

        /// <summary>Example of what the chat loop does when the model wants a tool.</summary>
        public async Task<string> CallToolAsync(string name, IReadOnlyDictionary<string, object> arguments, CancellationToken cancellationToken)
        {
            CallToolResult result = await _client.CallToolAsync(name, arguments, null, null, cancellationToken).ConfigureAwait(false);
            var text = result.Content.OfType<TextContentBlock>().FirstOrDefault();
            return (result.IsError == true ? "error: " : string.Empty) + (text == null ? string.Empty : text.Text);
        }

        /// <summary>Lists the tools as the model will see them.</summary>
        public async Task<IList<McpClientTool>> ListToolsAsync(CancellationToken cancellationToken)
        {
            return await _client.ListToolsAsync(null, cancellationToken).ConfigureAwait(false);
        }

        public void Stop()
        {
            // C# 7.3 has no 'await using': dispose asynchronously by hand.
            try
            {
                if (_listChangedRegistration != null) _listChangedRegistration.DisposeAsync().AsTask().GetAwaiter().GetResult();
                if (_client != null) _client.DisposeAsync().AsTask().GetAwaiter().GetResult();
                _shutdown.Cancel();
                if (_server != null) _server.DisposeAsync().AsTask().GetAwaiter().GetResult();
                if (_serverTask != null) _serverTask.ContinueWith(t => { }).GetAwaiter().GetResult();
            }
            finally
            {
                if (_synchronizer != null) _synchronizer.Dispose();
                _listChangedRegistration = null;
                _client = null;
                _server = null;
                _serverTask = null;
                _synchronizer = null;
            }
        }

        public void Dispose()
        {
            Stop();
            _shutdown.Dispose();
        }
    }
}
