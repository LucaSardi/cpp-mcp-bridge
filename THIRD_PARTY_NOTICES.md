# Third-party notices

This repository does not vendor third-party source code. The components below are
downloaded at build time (`vs/fetch_deps.ps1`, NuGet). Their full license texts are in
[`licenses/`](licenses/). When you distribute binaries built from this repository, ship
the notices of every component that ends up in them (marked "shipped" below).

## Linked into the native application (shipped)

| Component | Version | Used by | License | Text |
|---|---|---|---|---|
| [reflect-cpp](https://github.com/getml/reflect-cpp) | main branch at commit `aaa991b` (2026-11-29, after v0.27.1), unmodified; pinned in `vs/fetch_deps.ps1` | `toolport` (JSON, JSON Schema, reflection) | MIT | [licenses/reflect-cpp.txt](licenses/reflect-cpp.txt) |
| [yyjson](https://github.com/ibireme/yyjson) | bundled with reflect-cpp | JSON parser inside reflect-cpp | MIT | [licenses/yyjson.txt](licenses/yyjson.txt) |
| [enchantum](https://github.com/ZXShady/enchantum) | bundled with reflect-cpp | enum <-> string inside reflect-cpp | MIT | [licenses/enchantum.txt](licenses/enchantum.txt) |
| [compile-time-regular-expressions (CTRE)](https://github.com/hanickadot/compile-time-regular-expressions) | bundled with reflect-cpp | regex validators inside reflect-cpp (only compiled in when `rfl::PatternValidator` is used) | Apache-2.0 WITH LLVM-exception | [licenses/ctre.txt](licenses/ctre.txt) |

## Shipped with the C# assistant (.NET Framework 4.8)

| Component | Version | Used by | License | Text |
|---|---|---|---|---|
| [System.Text.Json](https://github.com/dotnet/runtime) and its .NET Framework dependency packages (e.g. System.Text.Encodings.Web, System.Memory, Microsoft.Bcl.AsyncInterfaces) | 8.0.5 | `Assistant` (net48 only; part of .NET on net8.0) | MIT, .NET Foundation | [licenses/dotnet-runtime.txt](licenses/dotnet-runtime.txt) |

## Only when switching to the real MCP SDK

| Component | Version | Used by | License | Text |
|---|---|---|---|---|
| [ModelContextProtocol C# SDK](https://github.com/modelcontextprotocol/csharp-sdk) | 2.2.0 | `dotnet/Assistant/RealSdk/` (reference file, not compiled) | Apache-2.0; older contributions MIT (licensing transition, see text) | [licenses/mcp-csharp-sdk.txt](licenses/mcp-csharp-sdk.txt) |

The SDK brings further packages (e.g. Microsoft.Extensions.AI.Abstractions,
Microsoft.Extensions.Logging.Abstractions, System.IO.Pipelines), all MIT, .NET Foundation.
Check the generated `obj/project.assets.json` for the exact list before distributing.

## Build and test only (not shipped)

| Component | Version | Used by | License | Text |
|---|---|---|---|---|
| [Catch2](https://github.com/catchorg/Catch2) | v3.9.1 | `native_tests` | BSL-1.0 | [licenses/Catch2.txt](licenses/Catch2.txt) |
| [NUnit](https://github.com/nunit/nunit) | 4.6.1 | `Assistant.Tests` | MIT | [licenses/NUnit.txt](licenses/NUnit.txt) |
| [Moq](https://github.com/moq/moq) | 4.21.0 | `Assistant.Tests` (mocked tool port) | BSD-3-Clause | [upstream](https://github.com/moq/moq/blob/v4.21.0/License.txt) |
| [Castle.Core](https://github.com/castleproject/Core) | 5.2.1 | `Assistant.Tests` (dependency of Moq) | Apache-2.0 | [licenses/Castle.Core.txt](licenses/Castle.Core.txt) |
| [NUnit3TestAdapter](https://github.com/nunit/nunit3-vs-adapter) | 5.1.0 | `Assistant.Tests` (test runner integration) | MIT | [licenses/NUnit3TestAdapter.txt](licenses/NUnit3TestAdapter.txt) |
| [NUnit.Analyzers](https://github.com/nunit/nunit.analyzers) | 4.15.0 | `Assistant.Tests` (compile-time checks) | MIT | [licenses/NUnit.Analyzers.txt](licenses/NUnit.Analyzers.txt) |
| [Microsoft.NET.Test.Sdk](https://github.com/microsoft/vstest) | 17.11.1 | `Assistant.Tests` | MIT | [licenses/vstest.txt](licenses/vstest.txt) |
| [Microsoft.NETFramework.ReferenceAssemblies](https://github.com/microsoft/dotnet) | 1.0.3 | net48 builds without the targeting pack | MIT | [licenses/Microsoft.NETFramework.ReferenceAssemblies.txt](licenses/Microsoft.NETFramework.ReferenceAssemblies.txt) |

The license texts were copied from each project's repository (default branch, or the
fetched release for reflect-cpp and Catch2) in December 2026.
