#pragma once

// C++/CLI wrapper that makes the native tool port usable from C#.
//
//   C#  -> ManagedToolPort::ListTools/Invoke -> toolport::IToolPort (C++)
//
// Compiled with /clr. Only includes the lightweight native interface header.

#include <toolport/port_interface.hpp>

namespace AssistantBridge {

public ref class ManagedToolPort sealed : Assistant::Contracts::IToolPort
{
public:
    /// `nativePort` is not owned and must outlive this object.
    explicit ManagedToolPort(toolport::IToolPort* nativePort);

    // Assistant::Contracts::IToolPort
    virtual System::Collections::Generic::IReadOnlyList<Assistant::Contracts::ToolDescriptor^>^ ListTools();
    virtual Assistant::Contracts::ToolCallResult^ Invoke(System::String^ toolName, System::String^ argumentsJson);

private:
    toolport::IToolPort* _port;
};

}  // namespace AssistantBridge
