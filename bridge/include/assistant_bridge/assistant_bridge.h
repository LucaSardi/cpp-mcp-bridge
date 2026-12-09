#pragma once

// Native entry points of the C++/CLI bridge (AssistantBridge.dll).
//
// The application only sees these plain C++ functions. Behind them the bridge
// loads the .NET Framework runtime, wraps the tool port in a managed object and
// starts the C# assistant. No .NET types appear in this header.

#include <toolport/port_interface.hpp>

#if defined(ASSISTANT_BRIDGE_EXPORTS)
#  define ASSISTANT_BRIDGE_API __declspec(dllexport)
#else
#  define ASSISTANT_BRIDGE_API __declspec(dllimport)
#endif

namespace assistant_bridge {

/// Hands the tool port to the C# assistant and registers all tools with its (mocked)
/// MCP server. `port` must stay alive until stop() returned.
ASSISTANT_BRIDGE_API void start(toolport::IToolPort& port);

/// Plays a scripted chat session: the mocked MCP client lists the tools and calls
/// some of them. Every call goes C# -> C++/CLI -> C++ and back; every tool change goes
/// C++ -> C++/CLI -> C#.
ASSISTANT_BRIDGE_API void run_demo();

/// Stops the assistant and detaches it from the port.
ASSISTANT_BRIDGE_API void stop();

}  // namespace assistant_bridge
