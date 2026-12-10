// Native entry points of AssistantBridge.dll. Compiled with /clr.
//
// The native application calls these like ordinary C++ functions. The first call loads
// the .NET Framework runtime (mixed-mode assembly), then the C# assistant runs in the same
// process. Managed exceptions are converted to std::runtime_error, so they never escape
// into native code as SEH exceptions.

#include <assistant_bridge/assistant_bridge.h>

#include <stdexcept>
#include <string>

#include "ManagedToolPort.h"
#include "Utf8.h"

using namespace System;

namespace AssistantBridge {

/// Keeps the managed objects alive between the native calls.
private ref class BridgeState abstract sealed
{
public:
    static ManagedToolPort^ Port;         // nullptr until start()
    static Assistant::AssistantHost^ Host;
};

[[noreturn]] static void RethrowAsNative(Exception^ e)
{
    throw std::runtime_error("[C#] " + ToUtf8(e->GetType()->FullName) + ": " + ToUtf8(e->Message));
}

}  // namespace AssistantBridge

namespace assistant_bridge {

using AssistantBridge::BridgeState;

void start(toolport::IToolPort& port)
{
    try
    {
        if (BridgeState::Host != nullptr)
        {
            return;
        }
        auto managedPort = gcnew AssistantBridge::ManagedToolPort(&port);
        auto host = gcnew Assistant::AssistantHost(managedPort);
        host->Start();  // C# reads the tools (ListTools) and registers them with the MCP server
        BridgeState::Port = managedPort;
        BridgeState::Host = host;
    }
    catch (Exception^ e)
    {
        AssistantBridge::RethrowAsNative(e);
    }
}

void run_demo()
{
    try
    {
        if (BridgeState::Host == nullptr)
        {
            throw gcnew InvalidOperationException("assistant_bridge::start() was not called");
        }
        BridgeState::Host->RunDemo();
    }
    catch (Exception^ e)
    {
        AssistantBridge::RethrowAsNative(e);
    }
}

void show_tool(const std::string& name)
{
    try
    {
        if (BridgeState::Host == nullptr)
        {
            throw gcnew InvalidOperationException("assistant_bridge::start() was not called");
        }
        BridgeState::Host->ShowTool(AssistantBridge::FromUtf8(name));
    }
    catch (Exception^ e)
    {
        AssistantBridge::RethrowAsNative(e);
    }
}

void call_tool(const std::string& name, const std::string& args_json)
{
    try
    {
        if (BridgeState::Host == nullptr)
        {
            throw gcnew InvalidOperationException("assistant_bridge::start() was not called");
        }
        BridgeState::Host->CallTool(AssistantBridge::FromUtf8(name), AssistantBridge::FromUtf8(args_json));
    }
    catch (Exception^ e)
    {
        AssistantBridge::RethrowAsNative(e);
    }
}

void stop()
{
    try
    {
        if (BridgeState::Host != nullptr)
        {
            BridgeState::Host->Stop();
            BridgeState::Host = nullptr;
        }
        BridgeState::Port = nullptr;
    }
    catch (Exception^ e)
    {
        AssistantBridge::RethrowAsNative(e);
    }
}

}  // namespace assistant_bridge
