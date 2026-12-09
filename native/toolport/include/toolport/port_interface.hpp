#pragma once

// The tool port as seen from outside the application.
//
// This header is deliberately lightweight (standard library only, no reflect-cpp):
// it is the only native header the C++/CLI bridge includes, so the bridge never has
// to compile the template-heavy serialization code under /clr.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace toolport {

/// MCP tool annotations. They are hints for the client and the model, not guarantees.
/// Leave a field empty to not send it (MCP clients then assume their defaults).
struct ToolAnnotations {
  std::optional<std::string> title;   ///< human-readable title (annotation variant)
  std::optional<bool> readOnlyHint;    ///< does not modify its environment
  std::optional<bool> destructiveHint; ///< may perform destructive updates
  std::optional<bool> idempotentHint;  ///< repeated calls with same args have no extra effect
  std::optional<bool> openWorldHint;   ///< interacts with an "open world" (e.g. the internet)
};


/// Everything about a tool except its schemas; provided when the tool is registered.
struct ToolInfo {
  std::string name;                      ///< unique, e.g. get_walls
  std::optional<std::string> title;      ///< display name, e.g. "Get walls"
  std::string description;               ///< what the model reads to decide when to call it
  ToolAnnotations annotations;
};

/// A registered tool as handed to the MCP side: metadata plus JSON Schemas (as text).
struct ToolDescriptor {
  ToolInfo info;
  std::string inputSchemaJson;               ///< JSON Schema of the arguments object
  std::optional<std::string> outputSchemaJson; ///< JSON Schema of the result object
};

/// Why a tool call failed.
struct ToolFailure {
  std::string message;  ///< what the model reads, e.g. "No wall with id 'W-042'"
  std::string code;     ///< optional machine-readable code, e.g. "not_found"; empty if not set
};

/// Error codes set by the port itself.
namespace error_codes {
inline constexpr const char* kInvalidArguments = "invalid_arguments";
inline constexpr const char* kUnknownTool = "unknown_tool";
inline constexpr const char* kInternalError = "internal_error";
inline constexpr const char* kToolFailed = "tool_failed";  ///< used when a tool gives no code
}  // namespace error_codes

enum class InvokeStatus : int {
  Ok = 0,               ///< `json` holds the result
  InvalidArguments = 1, ///< arguments did not match the input type
  ToolFailed = 2,       ///< the tool reported a failure
  UnknownTool = 3,      ///< no tool with that name
  InternalError = 4,    ///< an exception escaped the tool
};

struct InvokeResult {
  InvokeStatus status = InvokeStatus::Ok;
  std::string json;     ///< serialized result; only set when status == Ok
  ToolFailure error;    ///< only set when status != Ok; message is never empty

  bool ok() const { return status == InvokeStatus::Ok; }
};

/// The one port through which everything outside the application reaches the tools.
/// The application registers all its tools before it hands the port out; the tool set
/// does not change afterwards. All functions are thread-safe.
class IToolPort {
 public:
  virtual ~IToolPort() = default;

  /// All tools, sorted by name.
  virtual std::vector<ToolDescriptor> list_tools() const = 0;

  /// Parses the arguments, runs the tool, serializes the result. Never throws.
  virtual InvokeResult invoke(std::string_view tool_name, std::string_view args_json) const = 0;
};

}  // namespace toolport
