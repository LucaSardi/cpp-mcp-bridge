#pragma once

// C++/CLI wrapper that makes the native tool port usable from C#.
//
//   C#  -> ManagedToolPort::ListTools/Invoke -> toolport::IToolPort (C++)
//   C++ -> listener registered via IToolPort::subscribe -> ToolsChanged event (C#)
//
// Compiled with /clr. Only includes the lightweight native interface header.

#include <toolport/port_interface.hpp>

namespace AssistantBridge {

public ref class ManagedToolPort sealed : Assistant::Contracts::IToolPort
{
public:
    /// `nativePort` is not owned and must outlive this object (until Dispose).
    explicit ManagedToolPort(toolport::IToolPort* nativePort);

    /// Dispose: detaches from the native port (stops change notifications).
    ~ManagedToolPort();

    // Assistant::Contracts::IToolPort
    virtual System::Collections::Generic::IReadOnlyList<Assistant::Contracts::ToolDescriptor^>^ ListTools();
    virtual Assistant::Contracts::ToolCallResult^ Invoke(System::String^ toolName, System::String^ argumentsJson);
    property System::UInt64 Revision { virtual System::UInt64 get(); }
    virtual event System::EventHandler^ ToolsChanged;

internal:
    /// Called by the native listener (any thread) after the tool set changed.
    void RaiseToolsChanged();

private:
    toolport::IToolPort* _port;
    toolport::SubscriptionId _subscription;
    bool _subscribed;
};

}  // namespace AssistantBridge
