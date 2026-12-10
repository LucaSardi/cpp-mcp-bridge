#include "plainport/port.h"

#include <exception>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>

namespace plainport {

using toolport::InvokeResult;
using toolport::InvokeStatus;
using toolport::ToolFailure;
namespace error_codes = toolport::error_codes;

void Port::add(toolport::ToolInfo info, Schema arguments, Handler handler) {
  if (info.name.empty()) throw std::invalid_argument("Tool name must not be empty");
  if (!handler) throw std::invalid_argument("Tool '" + info.name + "': handler must not be empty");
  if (!arguments.is_object()) {
    throw std::invalid_argument("Tool '" + info.name + "': the arguments must be Schema::object()");
  }

  std::string name = info.name;
  std::string schema_json = arguments.to_json();
  auto entry = std::make_shared<Entry>(Entry{
      toolport::ToolDescriptor{std::move(info), std::move(schema_json), std::nullopt},
      std::move(arguments), std::move(handler)});

  std::unique_lock lock(mutex_);
  if (!tools_.emplace(name, std::move(entry)).second) {
    throw std::invalid_argument("Tool '" + name + "' is already registered");
  }
}

bool Port::contains(std::string_view name) const {
  std::shared_lock lock(mutex_);
  return tools_.find(name) != tools_.end();
}

std::vector<std::string> Port::names() const {
  std::shared_lock lock(mutex_);
  std::vector<std::string> result;
  result.reserve(tools_.size());
  for (const auto& [name, entry] : tools_) {
    result.push_back(name);
  }
  return result;
}

void Port::set_dispatcher(toolport::Dispatcher dispatcher) {
  std::unique_lock lock(mutex_);
  dispatcher_ = std::move(dispatcher);
}

std::vector<toolport::ToolDescriptor> Port::list_tools() const {
  std::shared_lock lock(mutex_);
  std::vector<toolport::ToolDescriptor> result;
  result.reserve(tools_.size());
  for (const auto& [name, entry] : tools_) {
    result.push_back(entry->descriptor);  // std::map keeps them sorted by name
  }
  return result;
}

InvokeResult Port::invoke(std::string_view tool_name, std::string_view args_json) const {
  std::shared_ptr<const Entry> entry;
  toolport::Dispatcher dispatcher;
  {
    std::shared_lock lock(mutex_);
    auto it = tools_.find(tool_name);
    if (it == tools_.end()) {
      return {InvokeStatus::UnknownTool, {},
              ToolFailure{"Unknown tool '" + std::string(tool_name) + "'", error_codes::kUnknownTool}};
    }
    entry = it->second;
    dispatcher = dispatcher_;
  }
  // No lock is held while the tool runs, so a slow tool does not block other calls.

  // The message says what is wrong; whoever shows it adds that the arguments were invalid.
  const auto invalid = [](std::string message) {
    return InvokeResult{InvokeStatus::InvalidArguments, {},
                        ToolFailure{std::move(message), error_codes::kInvalidArguments}};
  };
  const auto internal_error = [](std::string message) {
    return InvokeResult{InvokeStatus::InternalError, {},
                        ToolFailure{std::move(message), error_codes::kInternalError}};
  };
  const auto tool_failed = [&](ToolFailure error) {
    if (error.message.empty()) {
      error.message = "Tool '" + std::string(tool_name) + "' failed without an error message";
    }
    if (error.code.empty()) error.code = error_codes::kToolFailed;
    return InvokeResult{InvokeStatus::ToolFailed, {}, std::move(error)};
  };

  try {
    // TEXT -> VALUE, then check it against the declared arguments.
    std::string parse_error;
    const std::optional<json::Value> args = json::parse(args_json.empty() ? "{}" : args_json, parse_error);
    if (!args) return invalid(parse_error);
    if (auto problem = entry->arguments.check(*args)) return invalid(std::move(*problem));

    // Run the tool, on the dispatcher's thread if there is one.
    std::optional<toolport::ToolResult<std::string>> result;
    const auto work = [&] { result = entry->handler(*args); };
    if (dispatcher) {
      dispatcher(work);
      if (!result) throw std::logic_error("Dispatcher did not run the tool");
    } else {
      work();
    }
    if (!*result) return tool_failed(result->failure());

    // The result is written by hand, so make sure it is what was promised.
    std::string output = std::move(*result).value();
    const std::optional<json::Value> parsed = json::parse(output, parse_error);
    if (!parsed || !parsed->is_object()) {
      return internal_error("Tool '" + std::string(tool_name) + "' did not return a JSON object" +
                            (parsed ? std::string() : ": " + parse_error));
    }
    return {InvokeStatus::Ok, std::move(output), {}};
  } catch (const toolport::ToolError& e) {
    return tool_failed(ToolFailure{e.what(), e.code()});
  } catch (const std::exception& e) {
    return internal_error(e.what());
  } catch (...) {
    return internal_error("Unknown exception");
  }
}

}  // namespace plainport
