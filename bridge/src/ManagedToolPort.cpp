// Compiled with /clr (.NET Framework 4.8).

#include "ManagedToolPort.h"

#include <exception>
#include <string>
#include <vector>

#include "Utf8.h"

using namespace System;
using namespace System::Collections::Generic;
using namespace Assistant::Contracts;

namespace AssistantBridge {

namespace {

String^ ToManaged(const std::optional<std::string>& s)
{
    return s.has_value() ? FromUtf8(*s) : nullptr;
}

Nullable<bool> ToManaged(const std::optional<bool>& b)
{
    return b.has_value() ? Nullable<bool>(*b) : Nullable<bool>();
}

ToolDescriptor^ ToManaged(const toolport::ToolDescriptor& d)
{
    const toolport::ToolInfo& info = d.info;

    auto annotations = gcnew ToolAnnotationsInfo(
        ToManaged(info.annotations.title),
        ToManaged(info.annotations.readOnlyHint),
        ToManaged(info.annotations.destructiveHint),
        ToManaged(info.annotations.idempotentHint),
        ToManaged(info.annotations.openWorldHint));


    // The schemas travel as JSON text in memory: no files, no extra serialization step.
    return gcnew ToolDescriptor(
        FromUtf8(info.name),
        ToManaged(info.title),
        FromUtf8(info.description),
        annotations,
        FromUtf8(d.inputSchemaJson),
        ToManaged(d.outputSchemaJson));
}

}  // namespace

ManagedToolPort::ManagedToolPort(toolport::IToolPort* nativePort)
    : _port(nativePort)
{
    if (nativePort == nullptr)
    {
        throw gcnew ArgumentNullException("nativePort");
    }
}

IReadOnlyList<ToolDescriptor^>^ ManagedToolPort::ListTools()
{
    std::vector<toolport::ToolDescriptor> tools;
    try
    {
        tools = _port->list_tools();
    }
    catch (const std::exception& e)
    {
        throw gcnew InvalidOperationException(FromUtf8(e.what()));
    }

    auto result = gcnew List<ToolDescriptor^>(static_cast<int>(tools.size()));
    for (const toolport::ToolDescriptor& tool : tools)
    {
        result->Add(ToManaged(tool));
    }
    return result;
}

ToolCallResult^ ManagedToolPort::Invoke(String^ toolName, String^ argumentsJson)
{
    if (toolName == nullptr)
    {
        throw gcnew ArgumentNullException("toolName");
    }

    // C# -> C++: UTF-16 -> UTF-8, call the port, UTF-8 -> UTF-16.
    const std::string name = ToUtf8(toolName);
    const std::string args = argumentsJson == nullptr ? std::string("{}") : ToUtf8(argumentsJson);
    try
    {
        toolport::InvokeResult result = _port->invoke(name, args);
        if (result.ok())
        {
            return ToolCallResult::Success(FromUtf8(result.json));
        }
        return ToolCallResult::Failure(static_cast<ToolCallStatus>(static_cast<int>(result.status)),
                                       FromUtf8(result.error.message), FromUtf8(result.error.code));
    }
    catch (const std::exception& e)
    {
        // invoke() does not throw by contract; this only guards against e.g. std::bad_alloc.
        String^ message = FromUtf8(e.what());
        if (String::IsNullOrEmpty(message))
        {
            message = "Native exception";
        }
        return ToolCallResult::Failure(ToolCallStatus::InternalError, message, ToolErrorCodes::InternalError);
    }
}


}  // namespace AssistantBridge
