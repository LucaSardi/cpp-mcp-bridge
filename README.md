# C++ application tools as MCP tools (C++20 · C++/CLI · C# 7.3)

A native C++ application owns all logic and registers its tools on **one port**.
A C++/CLI bridge hands that port to a C# assistant, which turns every tool into an
MCP tool. The MCP server is **mocked** (it speaks real MCP JSON-RPC for `tools/list`,
`tools/call` and `notifications/tools/list_changed`); the code for the real
[MCP C# SDK](https://github.com/modelcontextprotocol/csharp-sdk) is shown next to every mock.

```
 BuildingApp.exe (native C++20)                AssistantBridge.dll (C++/CLI, /clr)     Assistant.dll (C# 7.3, .NET Framework 4.8)
┌───────────────────────────────┐            ┌──────────────────────────────┐        ┌──────────────────────────────────────────┐
│ app logic (BuildingModel)     │            │ assistant_bridge::start()    │        │ AssistantHost                            │
│ register_wall_tools(port)     │            │                              │        │  NativeToolSynchronizer ── ToolsChanged  │
│                               │  IToolPort │ ManagedToolPort : IToolPort  │ IToolPort  NativeMcpTool (per tool)             │
│ toolport::ToolPort  ◄─────────┼────────────┤  ListTools()  ──────────────►├───────►│  SchemaNormalizer, McpToolDefinition     │
│  add<In,Out>(info, fn)        │            │  Invoke()     ◄──────────────┤◄───────│  Mock MCP server + client (JSON-RPC)     │
│  add_dynamic(info, schema, h) │  listener  │  ToolsChanged event ────────►├───────►│                                          │
│  invoke / list_tools          ├───────────►│                              │        │                                          │
└───────────────────────────────┘            └──────────────────────────────┘        └──────────────────────────────────────────┘
```

Everything stays in one process; schemas and metadata are passed in memory, never via files.

## Repository layout

| Path | What |
|---|---|
| `native/toolport/` | The port. `port_interface.hpp` (std-only, what the bridge sees), `tool_port.hpp/.cpp` (typed + dynamic registration via [reflect-cpp](https://github.com/getml/reflect-cpp)) |
| `native/app/` | The application: domain model, tool contracts (`wall_tools.hpp`), `main.cpp` |
| `native/tests/` | Catch2 tests for port and tools |
| `bridge/` | C++/CLI: `assistant_bridge.h` (native API for the app), `ManagedToolPort` (implements the C# `IToolPort`), UTF-8 marshaling |
| `dotnet/Assistant/Contracts/` | `IToolPort`, `ToolDescriptor`, … — the contract between bridge and C# (namespace `Assistant.Contracts`, part of `Assistant.dll`) |
| `dotnet/Assistant/` | MCP side: `NativeMcpTool`, `NativeToolSynchronizer`, `SchemaNormalizer`, `McpToolDefinition`, `Mcp/Mock/*` |
| `dotnet/Assistant/RealSdk/` | The same C# side with the real MCP SDK — reference file, excluded from the build |
| `dotnet/Assistant.Tests/` | NUnit tests with a fake port |

## Registering a tool (C++)

Input and output are plain structs. Field names become JSON keys; `rfl::Description`
becomes `description`, `rfl::Validator` becomes `minimum`/`exclusiveMinimum`/… in the
schema **and** is enforced when the arguments are parsed. Unknown fields are rejected.

```cpp
struct AddWallArgs {
  rfl::Description<"Storey to place the wall on, e.g. EG", std::string> storey;
  Material material;                                                    // enum -> "enum": [...]
  rfl::Description<"Wall length in millimetres", PositiveMm> length_mm; // > 0, checked on parse
  rfl::Description<"Openings (doors/windows)", std::vector<Opening>> openings;
  std::optional<std::string> layer;                                     // not in "required"
};
struct AddWallResult { std::string id; };

port.add<AddWallArgs, AddWallResult>(
    {.name = "add_wall",
     .title = "Add wall",
     .description = "Adds a straight wall to a storey and returns its id.",
     .annotations = {.readOnlyHint = false, .destructiveHint = false,
                     .idempotentHint = false, .openWorldHint = false},
     .icons = {},                                    // optional MCP icons
     .metaJson = std::nullopt},                      // optional "_meta" object
    [&model](const AddWallArgs& args) -> toolport::ToolResult<AddWallResult> {
      if (/* ... */) return toolport::failure("An opening is wider than the wall", "opening_too_wide");
      return AddWallResult{.id = model.add_wall(/* ... */)};
    });
```

All MCP tool fields are covered: `name`, `title`, `description`, `inputSchema`,
`outputSchema`, `annotations` (`title`, `readOnlyHint`, `destructiveHint`,
`idempotentHint`, `openWorldHint`), `icons`, `_meta`.

### Success and failure

A tool reports failure with a message (what the model reads) and an optional code
(`toolport::ToolFailure { message, code }`). Three equivalent ways, pick what fits the code
you are wrapping:

```cpp
// 1. Return the output or a failure (tools that cannot fail just return Out)
[](const In& args) -> toolport::ToolResult<Out> { return toolport::failure("No model is open", "model_closed"); }

// 2. Success flag with output and error as out-parameters
[](const In& args, Out& out, toolport::ToolFailure& error) -> bool { error = {"No wall with id 'W-9'", "not_found"}; return false; }

// 3. Throw from any depth of the call stack
throw toolport::ToolError("'storey' must be a string", "invalid_storey");
```

Any other exception becomes an `internal_error`. The port sets its own codes for
`invalid_arguments`, `unknown_tool` and `internal_error`, and `tool_failed` when a tool
gives no code. A failure never carries output, and its message is never empty.

On the way out the error stays structured: `InvokeResult { status, json, error }` in C++,
`ToolCallResult { Status, Json, ErrorMessage, ErrorCode }` in C#. The MCP result gets
`isError: true`, the message as text for the model, and the code in
`_meta["com.example/errorCode"]` (key in `McpMeta`; use your organization's domain).

### Dynamic tools

Tools whose shape only exists at runtime (plugins, scripts) use
`port.add_dynamic(info, inputSchemaJson, outputSchemaJson, handler)` with raw JSON; the
handler returns `ToolResult<std::string>` (result JSON or failure) or throws `ToolError`.

Tools can be added and removed at any time, also from inside a tool. Wrap several
changes in `auto batch = port.batch_changes();` to send one notification. To run tools
on a specific thread (e.g. the document thread), install `port.set_dispatcher(...)`.

## Data flow of one call

```
client  tools/call {"name":"add_wall","arguments":{...}}
C#      NativeMcpTool.InvokeAsync        arguments -> JSON text
C++/CLI ManagedToolPort::Invoke          UTF-16 -> UTF-8
C++     ToolPort::invoke                 rfl::json::read<AddWallArgs>  (validates)
        your function                    AddWallArgs -> AddWallResult
        rfl::json::write                 -> {"id":"W-004"}
C++/CLI                                  UTF-8 -> UTF-16, status
C#      CallToolResult                   content[text] + structuredContent,
                                         or isError + message, code in _meta
```

Tool-set changes go the other way: `ToolPort` listener → `ManagedToolPort.ToolsChanged`
→ `NativeToolSynchronizer.Sync()` → tool collection → `notifications/tools/list_changed`.

## Build

### Windows (everything)

Requirements: Visual Studio 2022 17.6+ or 2026 with *Desktop development with C++*, the
*C++/CLI support* component and *.NET desktop development*; Git on `PATH`.

Open `BuildingApp.sln` and press F5. The solution builds the C# assistant, the C++/CLI
bridge and the native app in the right order and starts `BuildingApp`; no CMake step.
The first build downloads reflect-cpp and Catch2 into `build\deps` (`vs\fetch_deps.ps1`).
Output goes to `build\vs\<Configuration>\`; run `native_tests.exe` there for the native
tests, and use Test Explorer for the NUnit tests.

From a Developer PowerShell:

```bat
msbuild BuildingApp.sln -restore -m -p:Configuration=Release -p:Platform=x64
build\vs\Release\native_tests.exe
build\vs\Release\BuildingApp.exe
```

The project files live in `vs/`. When you add a source file, add it to the matching
`.vcxproj` and to `CMakeLists.txt`.

### Windows (CMake)

The CMake build used on Linux/macOS also works on Windows and needs CMake 3.24+.

```bat
dotnet build dotnet\Assistant.sln -c Release
dotnet test  dotnet\Assistant.sln -c Release
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release
build\Release\BuildingApp.exe
```

reflect-cpp v0.27.1 is patched while it is downloaded (`cmake/patch_reflectcpp.cmake`,
and the same edit in `vs/fetch_deps.ps1`):
MSVC 14.5x (Visual Studio 2026) rejects one of its type aliases with error C3539. The
patch is equivalent for every compiler; drop it once reflect-cpp ships a fix.

The C# build must come first: the bridge references `Assistant.dll`
from `dotnet/Assistant/bin/Release/net48`
(override with `-DASSISTANT_DOTNET_OUTPUT=...`). The post-build step copies the
managed assemblies next to `BuildingApp.exe` and turns `Assistant.dll.config` into
`BuildingApp.exe.config`, because the CLR reads binding redirects (needed for the
System.Text.Json dependencies on .NET Framework) from the config of the *process* exe.

### Linux / macOS (without the bridge)

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
ctest --test-dir build && ./build/BuildingApp      # calls the port directly
dotnet test dotnet/Assistant.sln -f net8.0
```

## What the demo prints (excerpt)

```
=== 5. A tool changes the tool set: C++ -> C++/CLI -> C# (list_changed)
[C# client] -> {"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"set_edit_mode","arguments":{"enabled":true}}}
[C# sync] ToolsChanged received from C++
[C# server] {"jsonrpc":"2.0","method":"notifications/tools/list_changed"}
[C# sync] native revision 5: 5 tools (2 added, 0 replaced, 0 removed)
[C# chat]  ok -> {"editing_enabled":true,"available_tools":["add_wall","count_walls_by_material","delete_wall","get_walls","set_edit_mode"]}

=== 7. Invalid arguments are rejected by the C++ side (validator, unknown field)
[C# chat]  tool error [invalid_arguments] -> Invalid arguments: Failed to parse field 'length_mm': Value expected to be greater than 0, but got -5.
[C# chat]  tool error [invalid_arguments] -> Invalid arguments: Value named 'floor' not used.

=== 8. Failures reported by the application: message for the model, code in _meta
[C# chat]  tool error [opening_too_wide] -> An opening is wider than the wall
[C# chat]  tool error [not_found] -> No wall with id 'W-999'
[C# chat]  tool error [invalid_storey] -> 'storey' must be a string
```

## Switching from the mock to the real MCP SDK

`dotnet/Assistant/RealSdk/SdkNativeMcpTools.cs` contains the complete production version
(`SdkNativeMcpTool : McpServerTool`, `SdkToolFactory`, `SdkNativeToolSynchronizer` with
`McpServerPrimitiveCollection<McpServerTool>`, `SdkAssistantHost` with an in-process server
and client over pipes). It is excluded from the build so the repository needs no SDK.

1. Add `<PackageReference Include="ModelContextProtocol" Version="2.2.0" />` to
   `Assistant.csproj` and delete `<Compile Remove="RealSdk\**" />`
   (the SDK targets netstandard2.0, so it runs on .NET Framework 4.8).
2. Let the bridge create `SdkAssistantHost` instead of `AssistantHost`, and delete the
   mock classes once nothing uses them.

C# 7.3 notes for the SDK: types with `required` members (e.g. `Tool.Name`) work when
compiled with the VS 2022 / .NET SDK compiler, even at `LangVersion 7.3`; there is no
`await using`, so dispose with `try/finally` + `DisposeAsync()`.

## Verification status

- Native port, app and tests: built and run with GCC 13 (C++20).
- C# projects and tests: built with `LangVersion 7.3` (warnings as errors) for net8.0;
  the C# assistant was run end to end against the real C++ port through a temporary
  P/Invoke stand-in for the bridge.
- **The C++/CLI bridge and the net48 targets have not been compiled yet.** They need
  MSVC on Windows; the `windows` job in `.github/workflows/ci.yml` builds them and runs
  `BuildingApp.exe` end to end. The workflow only runs when started by hand
  (GitHub → Actions → CI → *Run workflow*).

## License

MIT, see [LICENSE](LICENSE). Third-party components and their licenses:
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and [`licenses/`](licenses/).
