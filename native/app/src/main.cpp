// BuildingApp: the main application.
//
// All application logic lives here, in C++. The application registers its tools on
// one ToolPort; the C# assistant (chat UI + MCP server) reaches the tools only
// through that port, via the C++/CLI bridge.

#include <exception>
#include <iostream>

#include <toolport/tool_port.hpp>

#include "app/building_model.hpp"
#include "app/wall_tools.hpp"

#if defined(APP_WITH_ASSISTANT_BRIDGE)
#include <assistant_bridge/assistant_bridge.h>
#endif

namespace {

#if !defined(APP_WITH_ASSISTANT_BRIDGE)
// Without the bridge (e.g. on Linux) the same port is exercised directly.
void run_native_demo(toolport::ToolPort& port) {
  std::cout << "[app] Bridge not built (it needs MSVC + C++/CLI). Calling the port directly.\n";
  for (const auto& tool : port.list_tools()) {
    std::cout << "[app] tool " << tool.info.name << ": " << tool.info.description << "\n";
  }
  auto print = [&](const char* name, const char* args) {
    auto result = port.invoke(name, args);
    std::cout << "[app] " << name << " " << args << "\n      -> ";
    if (result.ok()) {
      std::cout << result.json << "\n";
    } else {
      std::cout << "failed [" << result.error.code << "] " << result.error.message << "\n";
    }
  };
  print("get_walls", R"({"storeys":["EG"]})");
  print("set_edit_mode", R"({"enabled":true})");
  print("add_wall", R"({"storey":"OG1","material":"Brick","length_mm":3000,"height_mm":2600,"openings":[]})");
  print("add_wall", R"({"storey":"OG1","material":"Brick","length_mm":-5,"height_mm":2600,"openings":[]})");
  print("delete_wall", R"({"id":"W-999"})");
  print("count_walls_by_material", R"({})");
}
#endif

}  // namespace

int main() {
  // Unbuffered, so native and managed (Console) output appear in the right order.
  std::cout << std::unitbuf;

  app::BuildingModel model;
  toolport::ToolPort port;

  // The application UI can observe tool changes the same way the assistant does.
  port.subscribe([&port] {
    std::cout << "[app] tool set changed (revision " << port.revision() << ")\n";
  });

  app::register_wall_tools(port, model);

#if defined(APP_WITH_ASSISTANT_BRIDGE)
  try {
    assistant_bridge::start(port);  // C# reads the tools from the port and registers them
    assistant_bridge::run_demo();   // mocked MCP client calls tools: C# -> C++/CLI -> C++
    assistant_bridge::stop();
  } catch (const std::exception& e) {
    std::cerr << "[app] assistant failed: " << e.what() << "\n";
    return 1;
  }
#else
  run_native_demo(port);
#endif
  return 0;
}
