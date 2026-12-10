#pragma once

// plainport::Port: a tool port without any third-party library.
//
// It does the same job as toolport::ToolPort and attaches to the assistant the same way
// (both implement toolport::IToolPort, which is all the bridge sees). The difference is
// how a tool is written:
//
//   toolport::ToolPort   arguments and result are C++ structs; reflect-cpp generates
//                        the schema and converts between JSON and the structs.
//   plainport::Port      the arguments are declared by hand as a Schema; the tool
//                        function reads them from a parsed json::Value and writes the
//                        result as JSON text with json::Writer.
//
// What stays the same: every argument has a description, the arguments are checked
// before the tool runs (types, required and unknown fields, ranges), failures carry a
// message and a code, tools run through an optional dispatcher. There is no output
// schema: the result goes to the model as text.
//
// Uses the standard library and the std-only headers of toolport, nothing else.

#include <functional>
#include <map>
#include <memory>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <vector>

#include <toolport/port_interface.h>
#include <toolport/tool_common.h>

#include "plainport/json.h"
#include "plainport/schema.h"

namespace plainport {

/// A tool function: the validated arguments in, the result as JSON text of an object
/// (or toolport::failure(message, code)) out. May also throw toolport::ToolError.
using Handler = std::function<toolport::ToolResult<std::string>(const json::Value& args)>;

class Port final : public toolport::IToolPort {
 public:
  Port() = default;
  Port(const Port&) = delete;
  Port& operator=(const Port&) = delete;

  /// Registers a tool. `arguments` must be Schema::object(). Throws
  /// std::invalid_argument if the name is empty or taken, or the handler is empty.
  /// Register every tool at startup, before the port is handed to the assistant.
  void add(toolport::ToolInfo info, Schema arguments, Handler handler);

  bool contains(std::string_view name) const;
  std::vector<std::string> names() const;

  /// See toolport::Dispatcher. An empty function restores direct execution.
  void set_dispatcher(toolport::Dispatcher dispatcher);

  // IToolPort
  std::vector<toolport::ToolDescriptor> list_tools() const override;
  toolport::InvokeResult invoke(std::string_view tool_name, std::string_view args_json) const override;

 private:
  struct Entry {
    toolport::ToolDescriptor descriptor;
    Schema arguments;
    Handler handler;
  };

  mutable std::shared_mutex mutex_;
  std::map<std::string, std::shared_ptr<const Entry>, std::less<>> tools_;
  toolport::Dispatcher dispatcher_;
};

}  // namespace plainport
