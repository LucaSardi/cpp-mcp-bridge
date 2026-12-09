// BuildingApp: the main application.
//
// All application logic lives here, in C++. The application registers its tools on
// one ToolPort; the C# assistant (chat UI + MCP server) reaches the tools only
// through that port, via the C++/CLI bridge.

#include <exception>
#include <iostream>
#include <memory>

#include <assistant_bridge/assistant_bridge.h>
#include <toolport/tool_port.hpp>

#include "app/app.hpp"
#include "app/building_model.hpp"
#include "app/room_tools.hpp"
#include "app/wall_tools.hpp"

int main() {
  // Unbuffered, so native and managed (Console) output appear in the right order.
  std::cout << std::unitbuf;

  app::App app;
  toolport::ToolPort port;

  // The tool set is registered once and stays the same for the lifetime of the process.
  app::register_wall_tools(port, app);
  app::RoomTools(app).register_on(port);

  app.open_model(app::BuildingModel::sample());

  try {
    assistant_bridge::start(port);  // C# reads the tools from the port and registers them
    assistant_bridge::run_demo();   // mocked MCP client calls tools: C# -> C++/CLI -> C++

    // The application moves on while the assistant keeps running. The same tools now
    // work on whatever model is open at the time of the call.
    std::cout << "\n[app] the user opens another, empty model\n";
    app.open_model(std::make_shared<app::BuildingModel>());
    assistant_bridge::call_tool("get_walls", R"({"storeys":[]})");
    assistant_bridge::call_tool(
        "add_wall", R"({"storey":"EG","material":"Timber","length_mm":2500,"height_mm":2600,"openings":[]})");
    assistant_bridge::call_tool("count_walls_by_material", "{}");

    std::cout << "\n[app] the user closes the model\n";
    app.close_model();
    assistant_bridge::call_tool("get_walls", R"({"storeys":[]})");

    assistant_bridge::stop();
  } catch (const std::exception& e) {
    std::cerr << "[app] assistant failed: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
