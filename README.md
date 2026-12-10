# C++ application tools as MCP tools (C++20 · C++/CLI · C# 7.3)

A native C++ application owns all logic and registers its tools on **one port**.
A C++/CLI bridge hands that port to a C# assistant, which turns every tool into an
MCP tool. The MCP server is **mocked** (it speaks real MCP JSON-RPC for `tools/list`
and `tools/call`); the code for the real
[MCP C# SDK](https://github.com/modelcontextprotocol/csharp-sdk) is shown next to every mock.

```
 BuildingApp.exe (native C++20)                AssistantBridge.dll (C++/CLI, /clr)     Assistant.dll (C# 7.3, .NET Framework 4.8)
┌───────────────────────────────┐            ┌──────────────────────────────┐        ┌──────────────────────────────────────────┐
│ App ── current BuildingModel  │            │ assistant_bridge::start()    │        │ AssistantHost                            │
│ register_wall_tools(port,app) │            │                              │        │  NativeToolRegistration (once, at start) │
│                               │  IToolPort │ ManagedToolPort : IToolPort  │ IToolPort  NativeMcpTool (per tool)             │
│ toolport::ToolPort  ◄─────────┼────────────┤  ListTools()  ──────────────►├───────►│  SchemaNormalizer, McpToolDefinition     │
│  add<In,Out>(info, fn)        │            │  Invoke()     ◄──────────────┤◄───────│  Mock MCP server + client (JSON-RPC)     │
│  add_dynamic(info, schema, h) │            │                              │        │                                          │
│  invoke / list_tools          │            │                              │        │                                          │
└───────────────────────────────┘            └──────────────────────────────┘        └──────────────────────────────────────────┘
```

Everything stays in one process; schemas and metadata are passed in memory, never via files.

The tool set is fixed: the application registers every tool at startup, and the assistant
reads the list once. What the tools work on is not fixed; see
[Tools and the running application](#tools-and-the-running-application).

## Repository layout

| Path | What |
|---|---|
| `native/toolport/` | The port. `port_interface.h` (std-only, what the bridge sees), `tool_port.h/.cpp` (typed + dynamic registration via [reflect-cpp](https://github.com/getml/reflect-cpp)) |
| `native/plainport/` | A second port without any third-party library: own JSON reader and writer (`json.h`), arguments declared by hand (`schema.h`), `port.h`. See [The plain port](#the-plain-port-no-third-party-library) |
| `native/plain_app/` | `PlainApp.exe`: the wall tools on the plain port, run through the same bridge |
| `native/app/` | The application: `App` (holds the current model), domain model, two tool sets (`wall_tools.h`: free function with lambdas; `room_tools.h`: class with member functions and larger nested types), `main.cpp` |
| `native/tests/` | Catch2 tests for port and tools |
| `bridge/` | C++/CLI: `assistant_bridge.h` (native API for the app), `ManagedToolPort` (implements the C# `IToolPort`), UTF-8 marshaling |
| `dotnet/Assistant/Contracts/` | `IToolPort`, `ToolDescriptor`, … — the contract between bridge and C# (namespace `Assistant.Contracts`, part of `Assistant.dll`) |
| `dotnet/Assistant/` | MCP side: `NativeMcpTool`, `NativeToolRegistration`, `SchemaNormalizer`, `McpToolDefinition`, `Mcp/Mock/*` |
| `dotnet/Assistant/RealSdk/` | The same C# side with the real MCP SDK — reference file, excluded from the build |
| `dotnet/Assistant.Tests/` | NUnit tests; the port is mocked with Moq |
| `.claude/skills/wrap-native-tool/` | How to add a tool that wraps existing application code: `PLAYBOOK.md` for developers, `SKILL.md` for coding agents, copyable `templates/` |

## Registering a tool (C++)

Adding a tool of your own? Follow the
[playbook](.claude/skills/wrap-native-tool/PLAYBOOK.md); the sections below explain the
pieces it uses.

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
                     .idempotentHint = false, .openWorldHint = false}},
    [&app](const AddWallArgs& args) -> toolport::ToolResult<AddWallResult> {
      const auto model = current_model(app);          // the model that is open right now
      if (/* ... */) return toolport::failure("An opening is wider than the wall", "opening_too_wide");
      return AddWallResult{.id = model->add_wall(/* ... */)};
    });
```

A tool definition carries `name`, `title`, `description`, `inputSchema`, `outputSchema`
and `annotations` (`title`, `readOnlyHint`, `destructiveHint`, `idempotentHint`,
`openWorldHint`). A name can be registered only once.

### What an argument type can say

The argument structs are the whole contract: what the model reads and what the port
checks. Every property of an argument type has a description; a test
(`native/tests/contract_tests.cpp`) fails with the property's name if one is missing.
Result types need none.

| In the struct | In the schema | Checked on parse |
|---|---|---|
| `rfl::Description<"...", T>` | `description` | |
| `std::optional<T>` | not in `required` | |
| `rfl::DefaultVal<T> field{value}` | not in `required`, `default` | missing → the default |
| `enum class` | `enum: [...]` | yes |
| `rfl::config::enum_descriptions<E>` | `oneOf: [{const, description}, ...]` | yes |
| `rfl::Validator<double, rfl::ExclusiveMinimum<0>>` | `exclusiveMinimum` | yes |
| `rfl::Validator<double, rfl::Minimum<a>, rfl::Maximum<b>>` | `minimum`, `maximum` | yes |
| `rfl::Validator<std::vector<T>, rfl::Size<rfl::Minimum<n>>>` | `minItems` | yes |
| `rfl::Validator<std::string, rfl::Size<rfl::Minimum<n>>>` | `minLength` | yes |
| `rfl::Pattern<R"(^W-[0-9]{3}$)", "WallId">` | `pattern` | yes |

```cpp
// A description per enum value, where the names alone leave room for doubt.
template <>
struct rfl::config::enum_descriptions<app::RoomUsage> {
  static constexpr bool has_descriptions = true;
  static constexpr std::string_view get(app::RoomUsage value) { /* switch */ }
};

using WallId = rfl::Pattern<R"(^W-[0-9]{3}$)", "WallId">;
using CeilingHeightMm = rfl::Validator<double, rfl::Minimum<1800>, rfl::Maximum<6000>>;

struct ScheduleDetail {
  // optional with a default; DefaultVal is the outermost wrapper
  rfl::DefaultVal<rfl::Description<"Include the fixtures of each room", bool>> fixtures{true};
};
```

What a validator catches never reaches the tool function: the call fails with
`invalid_arguments` and a message that names the field. Keep checks that need the model
(does this wall exist?) in the tool and report them with a code of your own.

### A tool set as a class

`RoomTools` (`native/app/include/app/room_tools.h`) is the second tool set. Its tools
are member functions, registered with `std::bind_front`; the port keeps a copy of the
object:

```cpp
class RoomTools {
 public:
  explicit RoomTools(App& app);
  void register_on(toolport::ToolPort& port) const;

  toolport::ToolResult<AddRoomsResult> add_rooms(const AddRoomsArgs& args) const;
  GetRoomScheduleResult get_room_schedule(const GetRoomScheduleArgs& args) const;
};

// in register_on:
port.add<AddRoomsArgs, AddRoomsResult>({.name = "add_rooms", /* ... */},
                                       std::bind_front(&RoomTools::add_rooms, *this));

// at startup:
app::RoomTools(app).register_on(port);
```

Its contract types show what the port handles beyond flat structs: several levels of
nesting (`AddRoomsArgs` → `RoomSpec` → `Fixture` → `Point`), several lists per struct,
optional groups (`defaults`, `detail`), enums inside lists, and validators deep inside
the nesting. `get_room_schedule` returns rooms grouped by storey with totals per usage.

### Tools and the running application

Tools are registered once, but the data they work on changes while the application runs:
a model is opened, replaced or closed. A tool therefore never keeps a reference to a
model. It keeps a reference to the `App` object, which lives as long as the process, and
asks it for the current model on every call:

```cpp
std::shared_ptr<BuildingModel> current_model(const App& app) {
  auto model = app.model();                 // whatever is open at this moment
  if (!model) throw toolport::ToolError("No model is open", "no_model");
  return model;                             // keeps the model alive during the call
}
```

- **Model replaced:** the next call works on the new model; nothing is registered again.
- **No model open:** the call fails with code `no_model` and a message the model can read.
- **Model replaced during a call:** the call finishes on the model it started with,
  because it holds a `shared_ptr` to it.

In your application, `App` is whatever object owns the documents. Pass ids in the tool
arguments (a wall id, a storey name), never pointers, and resolve them inside the call.
To run tools on a specific thread (e.g. the UI thread that owns the model), install
`port.set_dispatcher(...)`.

### Success and failure

A tool reports failure with a message (what the model reads) and an optional code
(`toolport::ToolFailure { message, code }`). Three equivalent ways, pick what fits the code
you are wrapping:

```cpp
// 1. Return the output or a failure (tools that cannot fail just return Out)
[](const In& args) -> toolport::ToolResult<Out> { return toolport::failure("An opening is wider than the wall", "opening_too_wide"); }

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

Tools whose shape is not known at compile time (plugins, scripts) use
`port.add_dynamic(info, inputSchemaJson, outputSchemaJson, handler)` with raw JSON; the
handler returns `ToolResult<std::string>` (result JSON or failure) or throws `ToolError`.
They are registered at startup like every other tool.

## The plain port: no third-party library

`plainport::Port` (`native/plainport/`) does the same job as `toolport::ToolPort` and
attaches to the assistant the same way: both implement `toolport::IToolPort`, which is
all the bridge sees. It uses the standard library only. JSON is read and written by
its own code, and nothing is generated: you declare the arguments by hand.

```cpp
port.add(
    {.name = "add_wall",
     .title = "Add wall",
     .description = "Adds a straight wall to a storey and returns its id.",
     .annotations = {.readOnlyHint = false, .destructiveHint = false,
                     .idempotentHint = false, .openWorldHint = false}},
    Schema::object()
        .required("storey", "Storey to place the wall on, e.g. EG", Schema::string().min_length(1))
        .required("material", "Material of the load-bearing layer", Schema::one_of({"Concrete", "Brick", "Timber"}))
        .required("length_mm", "Wall length in millimetres", Schema::number().exclusive_min(0))
        .required("openings", "Openings (doors/windows); may be empty", Schema::array(opening_schema()))
        .optional("layer", "CAD layer to put the wall on", Schema::string()),
    [&app](const json::Value& args) -> toolport::ToolResult<std::string> {
      const auto model = app::current_model(app);
      app::WallData wall{.storey = args["storey"].as_string(),
                         .length_mm = args["length_mm"].as_number()};
      if (args.has("layer")) wall.layer = args["layer"].as_string();
      for (const json::Value& opening : args["openings"].items()) {
        if (opening["width_mm"].as_number() >= wall.length_mm)
          return toolport::failure("An opening is wider than the wall", "opening_too_wide");
      }
      json::Writer out;
      out.begin_object().member("id", model->add_wall(std::move(wall))).end_object();
      return out.str();
    });
```

The `Schema` is used twice: it is written out as the JSON Schema the model reads, and
every call is checked against it before the tool runs (types, required and unknown
fields, enum values, ranges, lengths, patterns, nested objects and lists). A member
cannot be declared without a description. The tool function therefore reads the
arguments without checking them again.

| | `toolport::ToolPort` | `plainport::Port` |
|---|---|---|
| Dependencies | reflect-cpp | standard library |
| Arguments | a C++ struct | a `Schema`, read from `json::Value` |
| Result | a C++ struct | JSON text written with `json::Writer` |
| Input schema | generated | written from the `Schema` |
| Output schema | generated | none; the result goes to the model as text |
| Enum ↔ text | automatic | by hand |
| Schema and code disagree | cannot happen, one struct is both | possible; it shows at run time as an `internal_error` |
| Result is valid JSON | by construction | the port parses what the tool returned and rejects anything but a JSON object |

Failure reporting (`toolport::failure`, `toolport::ToolError`, the codes), the
dispatcher and the per-call model lookup are the same on both ports; they share
`toolport/tool_common.h`.

`PlainApp.exe` (`native/plain_app/`) registers `get_walls`, `add_wall` and
`delete_wall` on the plain port and drives the mocked MCP client through the bridge.
It links nothing that was built with reflect-cpp. A test calls both versions of the
wall tools with the same arguments and expects the same outcome.

What the own JSON code does not do: it does not check that string bytes are valid
UTF-8 (they pass through unchanged), numbers are IEEE doubles (integers are exact up
to 2^53), and nesting is limited to 64 levels.

## Data flow of one call

```
client  tools/call {"name":"add_wall","arguments":{...}}
C#      NativeMcpTool.InvokeAsync        arguments -> JSON text
C++/CLI ManagedToolPort::Invoke          UTF-16 -> UTF-8
C++     ToolPort::invoke                 rfl::json::read<AddWallArgs>  (validates)
        your function                    looks up the current model, AddWallArgs -> AddWallResult
        rfl::json::write                 -> {"id":"W-004"}
C++/CLI                                  UTF-8 -> UTF-16, status
C#      CallToolResult                   content[text] + structuredContent,
                                         or isError + message, code in _meta
```

## Build

The project builds on Windows only, with Visual Studio.

Requirements: Visual Studio 2022 17.6+ or 2026 with *Desktop development with C++*, the
*C++/CLI support* component and *.NET desktop development*; Git on `PATH`.

Open `BuildingApp.sln` and press F5. The solution builds the C# assistant, the C++/CLI
bridge and the native app in the right order and starts `BuildingApp`.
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
`.vcxproj`.

reflect-cpp is used as downloaded, without patches. It is pinned to a commit on its
main branch (`vs/fetch_deps.ps1`), not to a release: the newest release, v0.27.1, does
not compile with MSVC 14.5x (Visual Studio 2026, error C3539), and the fix is on main
but not released yet. Switch the pin to the release tag once one contains it. With the
Visual Studio 2022 toolset (MSVC 14.4x) v0.27.1 compiles as it is.

The bridge references `Assistant.dll` from `dotnet/Assistant/bin/<Configuration>/net48`.
After the build, the `BuildingApp` project copies the managed assemblies next to
`BuildingApp.exe` and turns `Assistant.dll.config` into `BuildingApp.exe.config`,
because the CLR reads binding redirects (needed for the System.Text.Json dependencies
on .NET Framework) from the config of the *process* exe.

## What the demo prints (excerpt)

```
=== 5. Invalid arguments are rejected by the C++ side (validator, unknown field)
[C# chat]  tool error [invalid_arguments] -> Invalid arguments: Failed to parse field 'length_mm': Value expected to be greater than 0, but got -5.
[C# chat]  tool error [invalid_arguments] -> Invalid arguments: Value named 'floor' not used.

=== 6. Failures reported by the application: message for the model, code in _meta
[C# chat]  tool error [opening_too_wide] -> An opening is wider than the wall
[C# chat]  tool error [not_found] -> No wall with id 'W-999'
[C# chat]  tool error [invalid_storey] -> 'storey' must be a string

=== 7. Dynamic tool (schema and handler defined at runtime in C++)
[C# chat]  ok -> {"counts":{"Brick":2,"Concrete":1,"Timber":1}}

[app] the user opens another, empty model
[C# chat]  ok -> {"walls":[]}
[C# chat]  ok -> {"id":"W-001"}
[C# chat]  ok -> {"counts":{"Timber":1}}

[app] the user closes the model
[C# chat]  tool error [no_model] -> No model is open
```

## Switching from the mock to the real MCP SDK

`dotnet/Assistant/RealSdk/SdkNativeMcpTools.cs` contains the complete production version
(`SdkNativeMcpTool : McpServerTool`, `SdkToolFactory`, `SdkNativeToolRegistration` with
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

- Built with Visual Studio 2026 (MSVC 14.52), Debug and Release, x64: native port, app,
  C++/CLI bridge and the C# projects (`LangVersion 7.3`, warnings as errors, net48 and
  net8.0).
- `BuildingApp.exe` runs end to end (C++ → C++/CLI → C# and back); the native Catch2
  tests and the NUnit tests pass.
- `.github/workflows/ci.yml` does the same build and runs on GitHub. It only runs when
  started by hand (GitHub → Actions → CI → *Run workflow*) and has not been run since it
  was switched to MSBuild.

## License

MIT, see [LICENSE](LICENSE). Third-party components and their licenses:
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and [`licenses/`](licenses/).
