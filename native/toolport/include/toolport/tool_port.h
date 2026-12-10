#pragma once

// ToolPort: the single place where the application registers its tools.
//
// A tool is either
//   - typed:   input and output are plain C++ structs; JSON Schema generation and
//              (de)serialization come from reflect-cpp, or
//   - dynamic: schema and handler only exist at runtime as JSON text
//              (plugins, scripts, configuration).
//
// This is the only place where JSON text and C++ structs meet. Tool functions only
// ever see structs.
//
// Register every tool at startup, before the port is handed to the assistant. The tool
// set is fixed from then on. What a tool works on may still change while the
// application runs: a tool function looks up the objects it needs on every call
// (see app/app.h) instead of keeping references to them.

// reflect-cpp is third-party code: switch off compiler and code-analysis warnings while
// its headers are read. Doing it here, and not only in the project settings, also covers
// Visual Studio's background analysis of open files, which ignores those settings.
#if defined(_MSC_VER)
#  include <codeanalysis/warnings.h>
#  pragma warning(push, 0)
#  pragma warning(disable : ALL_CODE_ANALYSIS_WARNINGS)
#endif
#include <rfl.hpp>
#include <rfl/json.hpp>
#if defined(_MSC_VER)
#  pragma warning(pop)
#endif

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#include "toolport/port_interface.h"
#include "toolport/tool_common.h"

namespace toolport {

// ToolResult, failure(), ToolError and Dispatcher live in tool_common.h.

/// Handler of a dynamic tool: arguments object as JSON text in, result JSON text or failure out.
using DynamicHandler = std::function<ToolResult<std::string>(std::string_view args_json)>;

namespace detail {
/// Checks that `json` is a JSON object; throws std::invalid_argument otherwise.
void require_json_object(const std::string& json, const std::string& what);

/// Turns a tool's outcome into an InvokeResult (fills in a message if the tool gave none).
InvokeResult to_invoke_result(ToolResult<std::string> result, const std::string& tool_name);

template <class>
inline constexpr bool always_false = false;
}  // namespace detail

class ToolPort final : public IToolPort {
 public:
  ToolPort() = default;
  ToolPort(const ToolPort&) = delete;
  ToolPort& operator=(const ToolPort&) = delete;

  /// Registers a typed tool. Throws std::invalid_argument if the name is empty or taken.
  ///   In  - aggregate describing the arguments object
  ///   Out - aggregate describing the result object
  ///   fn  - one of:
  ///           ToolResult<Out> fn(const In&)                       return the output or toolport::failure(...)
  ///           Out fn(const In&)                                    for tools that cannot fail
  ///           bool fn(const In&, Out& out, ToolFailure& error)     success flag, output and error as out-parameters
  ///         Any of them may also throw toolport::ToolError.
  /// Unknown argument fields are rejected; the schema says so ("additionalProperties": false).
  template <class In, class Out, class F>
  void add(ToolInfo info, F fn) {
    static_assert(std::is_aggregate_v<In> && std::is_aggregate_v<Out>,
                  "In and Out must be aggregate structs");

    auto entry = std::make_shared<Entry>();
    entry->descriptor.info = std::move(info);
    entry->descriptor.inputSchemaJson = rfl::json::to_schema<In, rfl::NoExtraFields>();
    entry->descriptor.outputSchemaJson = rfl::json::to_schema<Out, rfl::NoExtraFields>();
    entry->run = [fn = std::move(fn), name = entry->descriptor.info.name](
                     std::string_view args_json, const Dispatcher& dispatch) -> InvokeResult {
      // TEXT -> STRUCT (parses and validates: types, required fields, validators, no extra fields)
      auto args = rfl::json::read<In, rfl::NoExtraFields>(args_json);
      if (!args) {
        return {InvokeStatus::InvalidArguments, {},
                ToolFailure{args.error().what(), error_codes::kInvalidArguments}};
      }

      // STRUCT -> STRUCT -> TEXT, on the dispatcher's thread
      std::optional<InvokeResult> result;
      dispatch([&] { result = detail::to_invoke_result(call<In, Out>(fn, args.value()), name); });
      if (!result) {
        throw std::logic_error("Dispatcher did not run the tool");
      }
      return std::move(*result);
    };
    put(std::move(entry));
  }

  /// Registers a tool whose schema and handler only exist at runtime.
  /// `input_schema_json` must be a JSON Schema object with "type": "object" at the root.
  /// The handler returns the result JSON or toolport::failure(...), or throws ToolError.
  void add_dynamic(ToolInfo info, std::string input_schema_json,
                   std::optional<std::string> output_schema_json, DynamicHandler handler);

  bool contains(std::string_view name) const;
  std::vector<std::string> names() const;

  /// See Dispatcher. An empty function restores direct execution on the calling thread.
  void set_dispatcher(Dispatcher dispatcher);

  // IToolPort
  std::vector<ToolDescriptor> list_tools() const override;
  InvokeResult invoke(std::string_view tool_name, std::string_view args_json) const override;

 private:
  struct Entry {
    ToolDescriptor descriptor;
    std::function<InvokeResult(std::string_view, const Dispatcher&)> run;
  };

  /// Calls a tool function of any supported signature; returns the serialized output or failure.
  template <class In, class Out, class F>
  static ToolResult<std::string> call(const F& fn, const In& args) {
    if constexpr (std::is_invocable_r_v<bool, const F&, const In&, Out&, ToolFailure&>) {
      static_assert(std::is_default_constructible_v<Out>,
                    "Out must be default-constructible for the bool(const In&, Out&, ToolFailure&) form");
      Out out{};
      ToolFailure error;
      if (!fn(args, out, error)) {
        return error;
      }
      return rfl::json::write(out);
    } else if constexpr (std::is_invocable_r_v<ToolResult<Out>, const F&, const In&>) {
      ToolResult<Out> result = fn(args);
      if (!result) {
        return result.failure();
      }
      return rfl::json::write(result.value());
    } else {
      static_assert(detail::always_false<F>,
                    "tool function must be ToolResult<Out>(const In&), Out(const In&) "
                    "or bool(const In&, Out&, ToolFailure&)");
    }
  }

  void put(std::shared_ptr<Entry> entry);

  mutable std::shared_mutex mutex_;
  std::map<std::string, std::shared_ptr<const Entry>, std::less<>> tools_;
  Dispatcher dispatcher_;
};

}  // namespace toolport
