#include "toolport/tool_port.hpp"

#include <exception>
#include <vector>

namespace toolport {

namespace detail {

void require_json_object(const std::string& json, const std::string& what) {
  auto parsed = rfl::json::read<rfl::Generic>(json);
  if (!parsed) {
    throw std::invalid_argument(what + " is not valid JSON: " + parsed.error().what());
  }
  if (!parsed.value().to_object()) {
    throw std::invalid_argument(what + " must be a JSON object");
  }
}

InvokeResult to_invoke_result(ToolResult<std::string> result, const std::string& tool_name) {
  if (result) {
    return {InvokeStatus::Ok, std::move(result).value(), {}};
  }
  ToolFailure error = result.failure();
  if (error.message.empty()) {
    error.message = "Tool '" + tool_name + "' failed without an error message";
  }
  if (error.code.empty()) {
    error.code = error_codes::kToolFailed;
  }
  return {InvokeStatus::ToolFailed, {}, std::move(error)};
}

}  // namespace detail

void ToolPort::add_dynamic(ToolInfo info, std::string input_schema_json,
                           std::optional<std::string> output_schema_json,
                           DynamicHandler handler) {
  if (!handler) {
    throw std::invalid_argument("Tool '" + info.name + "': handler must not be empty");
  }
  detail::require_json_object(input_schema_json, "Tool '" + info.name + "': input schema");
  if (output_schema_json) {
    detail::require_json_object(*output_schema_json, "Tool '" + info.name + "': output schema");
  }

  auto entry = std::make_shared<Entry>();
  entry->descriptor.info = std::move(info);
  entry->descriptor.inputSchemaJson = std::move(input_schema_json);
  entry->descriptor.outputSchemaJson = std::move(output_schema_json);
  entry->run = [handler = std::move(handler), name = entry->descriptor.info.name](
                   std::string_view args_json, const Dispatcher& dispatch) -> InvokeResult {
    // Dynamic tools get raw JSON; at least guarantee it is an object.
    auto parsed = rfl::json::read<rfl::Generic>(args_json);
    if (!parsed || !parsed.value().to_object()) {
      return {InvokeStatus::InvalidArguments, {},
              ToolFailure{"Arguments must be a JSON object", error_codes::kInvalidArguments}};
    }
    std::optional<InvokeResult> result;
    dispatch([&] { result = detail::to_invoke_result(handler(args_json), name); });
    if (!result) {
      throw std::logic_error("Dispatcher did not run the tool");
    }
    return std::move(*result);
  };
  put(std::move(entry));
}

void ToolPort::put(std::shared_ptr<Entry> entry) {
  if (entry->descriptor.info.name.empty()) {
    throw std::invalid_argument("Tool name must not be empty");
  }
  if (entry->descriptor.info.metaJson) {
    detail::require_json_object(*entry->descriptor.info.metaJson,
                                "Tool '" + entry->descriptor.info.name + "': metaJson");
  }
  {
    std::unique_lock lock(mutex_);
    std::string name = entry->descriptor.info.name;
    tools_[std::move(name)] = std::move(entry);
    ++revision_;
  }
  notify_changed();
}

bool ToolPort::remove(std::string_view name) {
  {
    std::unique_lock lock(mutex_);
    auto it = tools_.find(name);
    if (it == tools_.end()) {
      return false;
    }
    tools_.erase(it);
    ++revision_;
  }
  notify_changed();
  return true;
}

bool ToolPort::contains(std::string_view name) const {
  std::shared_lock lock(mutex_);
  return tools_.find(name) != tools_.end();
}

std::vector<std::string> ToolPort::names() const {
  std::shared_lock lock(mutex_);
  std::vector<std::string> result;
  result.reserve(tools_.size());
  for (const auto& [name, entry] : tools_) {
    result.push_back(name);
  }
  return result;
}

void ToolPort::set_dispatcher(Dispatcher dispatcher) {
  std::unique_lock lock(mutex_);
  dispatcher_ = std::move(dispatcher);
}

std::vector<ToolDescriptor> ToolPort::list_tools() const {
  std::shared_lock lock(mutex_);
  std::vector<ToolDescriptor> result;
  result.reserve(tools_.size());
  for (const auto& [name, entry] : tools_) {
    result.push_back(entry->descriptor);  // std::map keeps them sorted by name
  }
  return result;
}

InvokeResult ToolPort::invoke(std::string_view tool_name, std::string_view args_json) const {
  std::shared_ptr<const Entry> entry;
  Dispatcher dispatcher;
  {
    std::shared_lock lock(mutex_);
    auto it = tools_.find(tool_name);
    if (it == tools_.end()) {
      return {InvokeStatus::UnknownTool, {},
              ToolFailure{"Unknown tool '" + std::string(tool_name) + "'", error_codes::kUnknownTool}};
    }
    entry = it->second;  // keeps the tool alive even if it is removed meanwhile
    dispatcher = dispatcher_;
  }
  // No lock is held from here on, so tools may add or remove tools.
  if (!dispatcher) {
    dispatcher = [](const std::function<void()>& work) { work(); };
  }

  try {
    return entry->run(args_json.empty() ? std::string_view("{}") : args_json, dispatcher);
  } catch (const ToolError& e) {
    return detail::to_invoke_result(ToolFailure{e.what(), e.code()}, std::string(tool_name));
  } catch (const std::exception& e) {
    return {InvokeStatus::InternalError, {}, ToolFailure{e.what(), error_codes::kInternalError}};
  } catch (...) {
    return {InvokeStatus::InternalError, {},
            ToolFailure{"Unknown exception", error_codes::kInternalError}};
  }
}

std::uint64_t ToolPort::revision() const {
  std::shared_lock lock(mutex_);
  return revision_;
}

SubscriptionId ToolPort::subscribe(std::function<void()> listener) {
  std::lock_guard lock(listeners_mutex_);
  SubscriptionId id = next_subscription_++;
  listeners_.emplace(id, std::move(listener));
  return id;
}

void ToolPort::unsubscribe(SubscriptionId id) {
  std::lock_guard lock(listeners_mutex_);
  listeners_.erase(id);
}

ToolPort::ChangeBatch ToolPort::batch_changes() {
  std::lock_guard lock(listeners_mutex_);
  ++open_batches_;
  return ChangeBatch(this);
}

void ToolPort::end_batch() {
  {
    std::lock_guard lock(listeners_mutex_);
    if (--open_batches_ > 0 || !changed_in_batch_) {
      return;
    }
    changed_in_batch_ = false;
  }
  notify_changed();
}

void ToolPort::notify_changed() {
  std::vector<std::function<void()>> listeners;
  {
    std::lock_guard lock(listeners_mutex_);
    if (open_batches_ > 0) {
      changed_in_batch_ = true;
      return;
    }
    for (const auto& [id, listener] : listeners_) {
      listeners.push_back(listener);
    }
  }
  for (const auto& listener : listeners) {
    try {
      listener();
    } catch (...) {
      // A failing listener must not break registration.
    }
  }
}

}  // namespace toolport
