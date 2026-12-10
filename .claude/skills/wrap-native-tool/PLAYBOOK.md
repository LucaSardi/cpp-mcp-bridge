# Playbook: wrapping existing application code as a tool

This is for the developer (or agent) who adds a tool to the native application. The
plumbing is done and stays untouched: the port (`native/toolport`), the C++/CLI bridge
and the C# side pick up every registered tool on their own. You write three things:

1. an **argument struct** and a **result struct** (the contract the model sees),
2. a **tool function** that maps the arguments onto code the application already has,
3. a **registration** with name, description and annotations.

Working examples: `native/app/include/app/wall_tools.hpp` (free function with lambdas)
and `room_tools.hpp` (class with member functions, larger nested types).
Copyable skeletons: `templates/` next to this file.

## The one rule about scope

A tool is a thin adapter. It converts, checks what only it can check, calls existing
code, converts back. If you find yourself writing business logic in a tool function,
that logic belongs in the application, where the UI can use it too. Then wrap it.

## Step 1: Decide what the tool is

- **One tool = one thing a user would ask for.** "Add rooms", not "set field 7".
  A model picks tools by name and description, so a tool that needs three other calls
  first is a tool it will use wrongly.
- **Name:** `verb_noun`, snake_case, unique in the application (`get_walls`,
  `add_rooms`). Registering a name twice throws at startup.
- **Read or write?** Keep them apart. A tool that reads and sometimes writes cannot
  be annotated honestly.
- **Batch where the user thinks in batches.** `add_rooms` takes a list and creates all
  or none; ten single calls would leave a half-done state when the fourth fails.
- **Find the existing code first.** Name the function or command the tool will call.
  If there is none, stop: this playbook does not cover writing new application logic.

## Step 2: Write the argument struct

The struct *is* the schema. Field names become JSON keys; wrappers add the rest.

| You want | Write | Schema | Checked on parse |
|---|---|---|---|
| a description (always) | `rfl::Description<"...", T>` | `description` | |
| an optional argument | `std::optional<T>` | not in `required` | |
| optional with a default | `rfl::DefaultVal<rfl::Description<"...", T>> f{value}` | `default` | missing → default |
| a fixed set of values | `enum class` | `enum` | yes |
| ... with a meaning per value | `rfl::config::enum_descriptions<E>` | `oneOf` of `const` + `description` | yes |
| a positive number | `rfl::Validator<double, rfl::ExclusiveMinimum<0>>` | `exclusiveMinimum` | yes |
| a range | `rfl::Validator<double, rfl::Minimum<a>, rfl::Maximum<b>>` | `minimum`, `maximum` | yes |
| a non-empty list | `rfl::Validator<std::vector<T>, rfl::Size<rfl::Minimum<1>>>` | `minItems` | yes |
| a non-empty string | `rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>` | `minLength` | yes |
| an id of a known form | `rfl::Pattern<R"(^W-[0-9]{3}$)", "WallId">` | `pattern` | yes |
| a nested object | another struct | `$ref` | yes |

Rules:

- **Every property has a description.** `native/tests/contract_tests.cpp` fails with
  the property's name otherwise. Say what the value is, its unit, and give an example
  where the form is not obvious: `"Storey to place the wall on, e.g. EG"`.
- **Put the unit in the name:** `length_mm`, `area_m2`. Models get units wrong when
  only the description mentions them.
- **Pass ids, never pointers or indices.** Ids the model got from an earlier result
  (`W-001`) are the only handles that survive between calls.
- **Lists are required.** A `std::vector` field must be present; describe what empty
  means: `"Storey ids to query; empty array = all storeys"`.
- **Use validators for what the value alone can show** (positive, in range, right
  form). They run before your function, and the model gets a message that names the
  field. Leave checks that need application data (does this wall exist?) to the tool.
- **Keep contract types apart from domain types.** Do not expose an internal class
  directly, even if reflect-cpp could serialize it. The contract must stay stable when
  internals change, and internals contain fields a model should not set.
- **Unknown fields are rejected.** So is a missing required field. You do not check.
- **Enum value descriptions change the schema form** from `enum` to `oneOf`. Use them
  where names leave room for doubt; for obvious enums keep the plain form.

## Step 3: Write the result struct

- Field names that explain themselves; no descriptions needed.
- Return the **ids** of what was created or changed, so the model can chain calls.
- Return what the model needs to answer the user, not everything the application
  knows. Large results cost context on every call. Offer a switch (see `ScheduleDetail`
  in `room_tools.hpp`) when parts are only sometimes needed.
- For a tool that changes several things, return per-item results and totals, plus a
  `warnings` list for things that worked but deserve a second look.

## Step 4: Write the tool function

```cpp
toolport::ToolResult<AddThingResult> add_thing(const AddThingArgs& args) const {
  const auto model = current_model(*app_);          // 1. what is open NOW
  // 2. check what needs application data, before changing anything
  // 3. contract -> domain types
  // 4. call the existing application code
  // 5. domain -> contract types
}
```

- **Look up the context on every call.** Tools are registered once; documents come
  and go. Keep a reference to the object that lives as long as the process (`App`) and
  ask it for the current document at the start of each call (`current_model`, in
  `app/current_model.hpp`). Hold the returned `shared_ptr` for the whole call. Never
  capture a document, a view or a selection in the lambda or the class.
- **Check first, then change.** If the third of five items is invalid, nothing should
  have been written. Where the application has an undo transaction, open one.
- **Reading wrapper values:** `args.name.value()` unwraps a `Description`; a validated
  or defaulted field needs a second `.value()`: `args.length_mm.value().value()`.
- **Threading:** tool calls arrive on the assistant's thread. If the existing code must
  run on a particular thread (UI thread, document thread), do not marshal inside each
  tool: install `port.set_dispatcher(...)` once at startup and every tool runs there.

### Reporting failure

Three equivalent forms; pick the one that fits the code you wrap.

```cpp
return toolport::failure("No wall with id 'W-042'", "not_found");      // ToolResult<Out> fn(const In&)
error = {"No wall with id 'W-042'", "not_found"}; return false;        // bool fn(const In&, Out&, ToolFailure&)
throw toolport::ToolError("No wall with id 'W-042'", "not_found");     // from any depth
```

- **The message is for the model.** Say what was wrong and with which value, so it can
  correct the call or tell the user: `"Room 'Store' refers to unknown wall 'W-999'"`.
  Not `"Invalid input"`, not an error number, not a stack trace.
- **The code is for programs:** short, stable, snake_case (`not_found`,
  `opening_too_wide`). Reserved by the port: `invalid_arguments`, `unknown_tool`,
  `internal_error`, `tool_failed`. `no_model` comes from `current_model`.
- **Translate the errors you expect** from the existing code (its error enum, its
  exception types) into a failure with a message. Anything you let escape becomes
  `internal_error` with the exception text: acceptable for bugs, not for "file is
  read-only".
- A tool that cannot fail just returns `Out`.

## Step 5: Register it

```cpp
port.add<AddThingArgs, AddThingResult>(
    {.name = "add_thing",
     .title = "Add thing",                                   // shown to the user
     .description = "Adds a thing to a storey and returns its id.",  // read by the model
     .annotations = {.readOnlyHint = false, .destructiveHint = false,
                     .idempotentHint = false, .openWorldHint = false}},
    std::bind_front(&ThingTools::add_thing, *this));         // or a lambda capturing &app
```

- **Description:** what the tool does and what it returns, in one or two sentences.
  Mention what cannot be undone and what "all or nothing" means here.
- **Annotations, honestly:**
  - `readOnlyHint` — changes nothing in the application.
  - `destructiveHint` — deletes or overwrites; clients may ask the user first.
  - `idempotentHint` — calling twice with the same arguments leaves the same state.
    `delete` is, `add` is not.
  - `openWorldHint` — reaches outside the application (network, other programs).
- **Title:** if the application is translated, resolve the title from your resources
  at registration time and pass it as UTF-8. The name stays English and fixed.
- **Where:** in the tool set's register function, called once at startup before the
  port is handed to the assistant. The tool set is fixed afterwards.
- **Shape unknown at compile time** (plugins, scripts): `port.add_dynamic` with JSON
  schemas written by hand. Describe every property there too.

## Step 6: Test it

Test through the port with JSON text, the way the model calls it
(`native/tests/room_tools_tests.cpp` is the pattern):

- [ ] the normal case, checking the JSON that comes back
- [ ] every failure code the tool can return, and that nothing changed afterwards
- [ ] one value each validator rejects → `InvokeStatus::InvalidArguments`
- [ ] no document open → `no_model`
- [ ] another document opened after registration → the tool works on the new one
- [ ] the new tool set is registered in `native/tests/contract_tests.cpp`, so its
      descriptions are checked

## Step 7: Wire up and run

1. Add the `.hpp` / `.cpp` to `vs/app_core.vcxproj`, the test file to
   `vs/native_tests.vcxproj`.
2. Call the register function in `native/app/src/main.cpp` next to the others.
3. Build and run:

```powershell
& "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" BuildingApp.sln -restore -m -nologo -v:m -p:Configuration=Debug -p:Platform=x64
```

```powershell
build\vs\Debug\native_tests.exe
```

```powershell
build\vs\Debug\BuildingApp.exe
```

The build must stay at 0 warnings. Nothing changes in `bridge/` or `dotnet/`: if you
are editing there for a new tool, something is off.

## Pitfalls that cost time

- **`DefaultVal` must be the outermost wrapper.** `Description<"...", DefaultVal<T>>`
  compiles, but a missing field is then rejected.
- **Contract types need linkage.** Not in an anonymous namespace; put helpers that are
  not part of the header in `namespace detail`.
- **Contract types must be aggregates:** no constructors, no private members, no base
  classes.
- **`enum_descriptions` must be visible wherever the schema is generated.** Keep the
  specialization in the header of the contract types, at global scope.
- **Do not iterate over a temporary:** `for (auto& x : result.value().to_object().value())`
  loops over an object that is already gone. Name it first.
- **`CHECK_THROWS_AS(port.add<A, B>(...), ...)`** breaks on the comma; wrap the call in
  a lambda.
- **A check that moved into a validator changes the error code** to
  `invalid_arguments`. Update tests and anything that matched the old code.

## Review checklist

- [ ] The tool calls existing application code; it adds no logic of its own.
- [ ] Name is `verb_noun`; description says what it does and returns.
- [ ] Every argument property is described; units are in the names.
- [ ] Ids in, ids out. No pointers, no indices.
- [ ] The function looks up the current document itself and holds it for the call.
- [ ] Nothing is changed before all checks have passed.
- [ ] Every failure has a message a model can act on, and a stable code.
- [ ] Annotations match what the tool does.
- [ ] Tests cover the normal case, each failure, a validator, no document, a new document.
- [ ] 0 warnings; nothing touched outside `native/app`, `native/tests`, `vs/`.
