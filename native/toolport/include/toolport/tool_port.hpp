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

#include <rfl.hpp>
#include <rfl/json.hpp>

#include <map>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#include "toolport/port_interface.hpp"

namespace toolport {

/// Result of a tool: the output, or a failure the model should read.
///
///   toolport::ToolResult<AddWallResult> add_wall(const AddWallArgs& args) {
///     if (!model_open) return toolport::failure("No model is open", "model_closed");
///     return AddWallResult{...};
///   }
template <class T>
class ToolResult {
 public:
  ToolResult(T value) : data_(std::in_place_index<0>, std::move(value)) {}
  ToolResult(ToolFailure failure) : data_(std::in_place_index<1>, std::move(failure)) {}

  bool ok() const { return data_.index() == 0; }
  explicit operator bool() const { return ok(); }

  const T& value() const& { return std::get<0>(data_); }
  T&& value() && { return std::get<0>(std::move(data_)); }
  const ToolFailure& failure() const { return std::get<1>(data_); }

 private:
  std::variant<T, ToolFailure> data_;
};

/// Creates a failure for ToolResult: return toolport::failure("No wall with id 'W-042'", "not_found");
inline ToolFailure failure(std::string message, std::string code = {}) {
  return ToolFailure{std::move(message), std::move(code)};
}

/// Throw from anywhere inside a tool to report a failure the model should read.
/// Same effect as returning toolport::failure(...). Any other exception becomes an
/// internal_error with the exception text.
class ToolError : public std::runtime_error {
 public:
  explicit ToolError(const std::string& message, std::string code = {})
      : std::runtime_error(message), code_(std::move(code)) {}

  const std::string& code() const noexcept { return code_; }

 private:
  std::string code_;
};

/// Handler of a dynamic tool: arguments object as JSON text in, result JSON text or failure out.
using DynamicHandler = std::function<ToolResult<std::string>(std::string_view args_json)>;

/// Runs a tool function. Install one to move execution to a specific thread, e.g. the
/// thread that owns the document. It must call `work` exactly once before returning and
/// let exceptions from `work` propagate.
using Dispatcher = std::function<void(const std::function<void()>& work)>;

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

  /// Registers (or replaces) a typed tool.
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

  /// Registers (or replaces) a tool whose schema and handler only exist at runtime.
  /// `input_schema_json` must be a JSON Schema object with "type": "object" at the root.
  /// The handler returns the result JSON or toolport::failure(...), or throws ToolError.
  void add_dynamic(ToolInfo info, std::string input_schema_json,
                   std::optional<std::string> output_schema_json, DynamicHandler handler);

  /// Removes a tool; returns false if it did not exist.
  bool remove(std::string_view name);

  bool contains(std::string_view name) const;
  std::vector<std::string> names() const;

  /// See Dispatcher. An empty function restores direct execution on the calling thread.
  void set_dispatcher(Dispatcher dispatcher);

  /// Groups several changes into one notification (one tools/list_changed on the MCP side).
  /// Listeners are notified once when the last active batch ends, if anything changed.
  ///
  ///   { auto batch = port.batch_changes(); port.add<...>(...); port.add<...>(...); }
  class [[nodiscard]] ChangeBatch {
   public:
    ChangeBatch(ChangeBatch&& other) noexcept : port_(std::exchange(other.port_, nullptr)) {}
    ChangeBatch& operator=(ChangeBatch&&) = delete;
    ChangeBatch(const ChangeBatch&) = delete;
    ChangeBatch& operator=(const ChangeBatch&) = delete;
    ~ChangeBatch() {
      if (port_ != nullptr) port_->end_batch();
    }

   private:
    friend class ToolPort;
    explicit ChangeBatch(ToolPort* port) : port_(port) {}
    ToolPort* port_;
  };
  ChangeBatch batch_changes();

  // IToolPort
  std::vector<ToolDescriptor> list_tools() const override;
  InvokeResult invoke(std::string_view tool_name, std::string_view args_json) const override;
  std::uint64_t revision() const override;
  SubscriptionId subscribe(std::function<void()> listener) override;
  void unsubscribe(SubscriptionId id) override;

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
  void notify_changed();
  void end_batch();

  mutable std::shared_mutex mutex_;
  std::map<std::string, std::shared_ptr<const Entry>, std::less<>> tools_;
  std::uint64_t revision_ = 0;
  Dispatcher dispatcher_;

  mutable std::mutex listeners_mutex_;
  std::map<SubscriptionId, std::function<void()>> listeners_;
  SubscriptionId next_subscription_ = 1;
  int open_batches_ = 0;
  bool changed_in_batch_ = false;
};

}  // namespace toolport
