// Compiled with /clr (.NET Framework 4.8).

#include "ManagedToolPort.h"

#include <exception>
#include <string>
#include <vcclr.h>  // gcroot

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

    auto icons = gcnew List<ToolIconInfo^>();
    for (const toolport::ToolIcon& icon : info.icons)
    {
        auto sizes = gcnew List<String^>();
        for (const std::string& size : icon.sizes)
        {
            sizes->Add(FromUtf8(size));
        }
        icons->Add(gcnew ToolIconInfo(FromUtf8(icon.src), ToManaged(icon.mimeType), sizes, ToManaged(icon.theme)));
    }

    // The schemas travel as JSON text in memory: no files, no extra serialization step.
    return gcnew ToolDescriptor(
        FromUtf8(info.name),
        ToManaged(info.title),
        FromUtf8(info.description),
        annotations,
        icons,
        ToManaged(info.metaJson),
        FromUtf8(d.inputSchemaJson),
        ToManaged(d.outputSchemaJson));
}

/// Native listener that forwards "tools changed" to the managed object.
/// A named functor instead of a lambda: C++/CLI does not allow local classes
/// (and therefore lambdas) inside member functions of ref classes.
struct ToolsChangedForwarder
{
    gcroot<ManagedToolPort^> target;  // GC handle: keeps the managed object reachable

    void operator()() const
    {
        target->RaiseToolsChanged();
    }
};

}  // namespace

ManagedToolPort::ManagedToolPort(toolport::IToolPort* nativePort)
    : _port(nativePort), _subscription(0), _subscribed(false)
{
    if (nativePort == nullptr)
    {
        throw gcnew ArgumentNullException("nativePort");
    }

    // C++ -> C#: the native listener holds a GC handle to this object and raises the event.
    ToolsChangedForwarder forwarder;
    forwarder.target = this;
    _subscription = _port->subscribe(forwarder);
    _subscribed = true;
}

ManagedToolPort::~ManagedToolPort()
{
    if (_subscribed)
    {
        _port->unsubscribe(_subscription);
        _subscribed = false;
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
        return ToolCallResult::Failure(ToolCallStatus::InternalError,
                                       String::IsNullOrEmpty(message) ? "Native exception" : message,
                                       ToolErrorCodes::InternalError);
    }
}

UInt64 ManagedToolPort::Revision::get()
{
    return _port->revision();
}

void ManagedToolPort::RaiseToolsChanged()
{
    ToolsChanged(this, EventArgs::Empty);
}

}  // namespace AssistantBridge
