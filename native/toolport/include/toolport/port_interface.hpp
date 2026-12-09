#pragma once

// The tool port as seen from outside the application.
//
// This header is deliberately lightweight (standard library only, no reflect-cpp):
// it is the only native header the C++/CLI bridge includes, so the bridge never has
// to compile the template-heavy serialization code under /clr.

#include <cstdint>
#include <functional>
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

/// MCP tool icon.
struct ToolIcon {
  std::string src;                       ///< URI, e.g. https://... or data:image/png;base64,...
  std::optional<std::string> mimeType;   ///< e.g. image/png
  std::vector<std::string> sizes;        ///< e.g. {"48x48"}
  std::optional<std::string> theme;      ///< "light" or "dark"
};

/// Everything about a tool except its schemas; provided when the tool is registered.
struct ToolInfo {
  std::string name;                      ///< unique, e.g. get_walls
  std::optional<std::string> title;      ///< display name, e.g. "Get walls"
  std::string description;               ///< what the model reads to decide when to call it
  ToolAnnotations annotations;
  std::vector<ToolIcon> icons;
  std::optional<std::string> metaJson;   ///< optional "_meta" object as JSON text
};

/// A registered tool as handed to the MCP side: metadata plus JSON Schemas (as text).
struct ToolDescriptor {
  ToolInfo info;
  std::string inputSchemaJson;               ///< JSON Schema of the arguments object
  std::optional<std::string> outputSchemaJson; ///< JSON Schema of the result object
};

enum class InvokeStatus : int {
  Ok = 0,               ///< json = serialized result
  InvalidArguments = 1, ///< json = {"error": "..."}; arguments did not match the input type
  ToolError = 2,        ///< json = {"error": "..."}; the tool reported an error (toolport::ToolError)
  UnknownTool = 3,      ///< json = {"error": "..."}
  InternalError = 4,    ///< json = {"error": "..."}; any other exception
};

struct InvokeResult {
  InvokeStatus status = InvokeStatus::Ok;
  std::string json;
};

using SubscriptionId = std::uint64_t;

/// The one port through which everything outside the application reaches the tools.
/// All functions are thread-safe.
class IToolPort {
 public:
  virtual ~IToolPort() = default;

  /// Current tools, sorted by name.
  virtual std::vector<ToolDescriptor> list_tools() const = 0;

  /// Parses the arguments, runs the tool, serializes the result. Never throws.
  virtual InvokeResult invoke(std::string_view tool_name, std::string_view args_json) const = 0;

  /// Incremented on every change of the tool set.
  virtual std::uint64_t revision() const = 0;

  /// `listener` is called after every change of the tool set, on the thread that made
  /// the change, outside of any port lock. Returns an id for unsubscribe().
  virtual SubscriptionId subscribe(std::function<void()> listener) = 0;
  virtual void unsubscribe(SubscriptionId id) = 0;
};

}  // namespace toolport
