#pragma once

// Native entry points of the C++/CLI bridge (AssistantBridge.dll).
//
// The application only sees these plain C++ functions. Behind them the bridge
// loads the .NET Framework runtime, wraps the tool port in a managed object and
// starts the C# assistant. No .NET types appear in this header.

#include <string>

#include <toolport/port_interface.h>

#if defined(ASSISTANT_BRIDGE_EXPORTS)
#  define ASSISTANT_BRIDGE_API __declspec(dllexport)
#else
#  define ASSISTANT_BRIDGE_API __declspec(dllimport)
#endif

namespace assistant_bridge {

/// Hands the tool port to the C# assistant, which reads the tools once and registers
/// them with its (mocked) MCP server. Register every tool on `port` before this call.
/// `port` must stay alive until stop() returned.
ASSISTANT_BRIDGE_API void start(toolport::IToolPort& port);

/// Plays a scripted chat session: the mocked MCP client lists the tools and calls
/// some of them. Every call goes C# -> C++/CLI -> C++ and back.
ASSISTANT_BRIDGE_API void run_demo();

/// Lets the mocked MCP client list the tools and print the full definition of one of
/// them (name, description, annotations, input schema) as the client received it.
ASSISTANT_BRIDGE_API void show_tool(const std::string& name);

/// Lets the mocked MCP client call one tool and print the outcome, like a single step
/// of run_demo(). `args_json` is the arguments object as UTF-8 JSON text.
ASSISTANT_BRIDGE_API void call_tool(const std::string& name, const std::string& args_json);

/// Stops the assistant and detaches it from the port.
ASSISTANT_BRIDGE_API void stop();

}  // namespace assistant_bridge
