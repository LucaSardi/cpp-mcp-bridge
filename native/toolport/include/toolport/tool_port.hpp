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

#include "toolport/port_interface.hpp"

namespace toolport {

/// Throw from a tool function to report an error the model should read,
/// e.g. "No wall with id 'W-042'". Other exceptions are reported as internal errors.
class ToolError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Handler of a dynamic tool: arguments object as JSON text in, result as JSON text out.
using DynamicHandler = std::function<std::string(std::string_view args_json)>;

/// Runs a tool function. Install one to move execution to a specific thread, e.g. the
/// thread that owns the document. It must call `work` exactly once, return its result,
/// and let exceptions from `work` propagate.
using Dispatcher = std::function<std::string(const std::function<std::string()>& work)>;

namespace detail {
std::string error_json(std::string_view message);
/// Checks that `schema_json` is a JSON object; throws std::invalid_argument otherwise.
void require_json_object(const std::string& schema_json, const std::string& what);
}  // namespace detail

class ToolPort final : public IToolPort {
 public:
  ToolPort() = default;
  ToolPort(const ToolPort&) = delete;
  ToolPort& operator=(const ToolPort&) = delete;

  /// Registers (or replaces) a typed tool.
  ///   In  - aggregate describing the arguments object
  ///   Out - aggregate describing the result object
  ///   fn  - callable as Out(const In&)
  /// Unknown argument fields are rejected; the schema says so ("additionalProperties": false).
  template <class In, class Out, class F>
  void add(ToolInfo info, F fn) {
    static_assert(std::is_aggregate_v<In> && std::is_aggregate_v<Out>,
                  "In and Out must be aggregate structs");
    static_assert(std::is_invocable_r_v<Out, F, const In&>,
                  "the tool function must be callable as Out(const In&)");

    auto entry = std::make_shared<Entry>();
    entry->descriptor.info = std::move(info);
    entry->descriptor.inputSchemaJson = rfl::json::to_schema<In, rfl::NoExtraFields>();
    entry->descriptor.outputSchemaJson = rfl::json::to_schema<Out, rfl::NoExtraFields>();
    entry->run = [fn = std::move(fn)](std::string_view args_json,
                                      const Dispatcher& dispatch) -> InvokeResult {
      // TEXT -> STRUCT (parses and validates: types, required fields, validators, no extra fields)
      auto args = rfl::json::read<In, rfl::NoExtraFields>(args_json);
      if (!args) {
        return {InvokeStatus::InvalidArguments, detail::error_json(args.error().what())};
      }
      // STRUCT -> STRUCT -> TEXT, on the dispatcher's thread
      std::string result = dispatch([&]() -> std::string {
        const Out out = fn(args.value());
        return rfl::json::write(out);
      });
      return {InvokeStatus::Ok, std::move(result)};
    };
    put(std::move(entry));
  }

  /// Registers (or replaces) a tool whose schema and handler only exist at runtime.
  /// `input_schema_json` must be a JSON Schema object with "type": "object" at the root.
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
