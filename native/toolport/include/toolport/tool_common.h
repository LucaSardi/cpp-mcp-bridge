#pragma once

// What a tool function uses to report its outcome, whichever port it is registered on.
// Standard library only, like port_interface.h.

#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

#include "toolport/port_interface.h"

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

/// Runs a tool function. Install one to move execution to a specific thread, e.g. the
/// thread that owns the document. It must call `work` exactly once before returning and
/// let exceptions from `work` propagate.
using Dispatcher = std::function<void(const std::function<void()>& work)>;

}  // namespace toolport
