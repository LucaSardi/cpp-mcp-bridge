---
name: wrap-native-tool
description: Add a tool (or a tool set) to the native C++ application by wrapping code the application already has, so the assistant can call it over the tool port. Use when asked to expose a feature, command or query of the application as a tool / MCP tool, to add an argument to an existing tool, or to review such a tool. Covers only the tool itself (argument and result structs, tool function, registration, tests); the port, the C++/CLI bridge and the C# side are not changed.
---

# Wrap existing application code as a tool

Read `PLAYBOOK.md` in this folder before writing code. It holds the rules, the schema
feature table, the pitfalls and the review checklist. This file is the order of work.

## Scope

You write, in `native/app` and `native/tests` only:

- an argument struct and a result struct,
- a tool function that maps the arguments onto existing application code,
- the registration (name, title, description, annotations),
- tests.

You do not change `native/toolport`, `bridge/` or `dotnet/`. If the task seems to need
that, stop and say why. You do not write new application logic inside a tool; if the
code to wrap does not exist, say so and ask.

## Order of work

1. **Find the code to wrap.** Name the existing function, command or query, the types
   it takes and returns, how it reports errors, and which thread it must run on. Read
   it; do not guess its behaviour from its name.
2. **Settle the tool with the user if it is not given:** name (`verb_noun`), read or
   write, single or batch, what it returns. One short question, then go on.
3. **Pick the home.** An existing tool set of the same topic, or a new one copied from
   `templates/thing_tools.hpp` and `templates/thing_tools.cpp` (replace `Thing` /
   `thing`). A class when the tools share state or helpers; a free register function
   with lambdas when they do not.
4. **Write the argument struct** (PLAYBOOK step 2). Every property gets an
   `rfl::Description`. Use validators for what the value alone can show.
5. **Write the result struct** (step 3): ids, what the model needs to answer, no more.
6. **Write the tool function** (step 4): `current_model(app)` first, check, convert,
   call the existing code, convert back. Map expected errors to
   `toolport::failure(message, code)`.
7. **Register** (step 5) with honest annotations.
8. **Write tests** from `templates/thing_tools_tests.cpp` (step 6), and register a new
   tool set in `native/tests/contract_tests.cpp`.
9. **Wire up:** `.hpp`/`.cpp` into `vs/app_core.vcxproj`, tests into
   `vs/native_tests.vcxproj`, the register call into `native/app/src/main.cpp`.
10. **Build and run** Debug: the solution, `native_tests.exe`, `BuildingApp.exe`. 0 warnings.
11. **Go through the review checklist** at the end of the playbook and report against it.

## Rules that are easy to break

- Tools never keep a document, view or selection. They keep `App&` and ask per call.
- Check everything before changing anything.
- Failure messages are read by a model: name the value that was wrong.
- `rfl::DefaultVal` outermost, `rfl::Description` inside.
- Contract types: aggregates, with linkage, separate from domain types.

## In another codebase

The playbook and templates assume this repository's names. When using them elsewhere,
map these three things first and keep the rest:

| Here | There |
|---|---|
| `app::App` | the object that lives as long as the process and knows the open documents |
| `current_model(app)` | a function returning the current document as `shared_ptr`, or failing with `no_model` |
| `BuildingModel` and its methods | the existing internal code to wrap |
