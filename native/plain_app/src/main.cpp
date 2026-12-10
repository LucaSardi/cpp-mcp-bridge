// PlainApp: the same chain as BuildingApp (native tools -> C++/CLI bridge -> C#
// assistant with a mocked MCP server), but the native side uses plainport::Port.
// Nothing in this executable is third-party code: no reflect-cpp, no JSON library.
//
// There is no scripted session on the C# side for this app; it drives the mocked MCP
// client step by step through the bridge.

#include <exception>
#include <iostream>
#include <memory>

#include <assistant_bridge/assistant_bridge.h>
#include <plainport/port.h>

#include "app/app.h"
#include "app/building_model.h"
#include "plain_app/wall_tools.h"

namespace {

void section(const char* title) {
  std::cout << "\n=== " << title << "\n";
}

}  // namespace

int main() {
  // Unbuffered, so native and managed (Console) output appear in the right order.
  std::cout << std::unitbuf;

  app::App app;
  plainport::Port port;

  plain_app::register_wall_tools(port, app);
  app.open_model(app::BuildingModel::sample());

  try {
    assistant_bridge::start(port);  // the bridge only sees toolport::IToolPort

    section("1. A tool definition as the client sees it (schema written by hand in C++)");
    assistant_bridge::show_tool("add_wall");

    section("2. Calls: C# -> C++/CLI -> C++ -> back");
    assistant_bridge::call_tool("get_walls", R"({"storeys":["OG1"]})");
    assistant_bridge::call_tool(
        "add_wall",
        R"({"storey":"OG1","material":"Brick","length_mm":3000,"height_mm":2600,"openings":[{"width_mm":900,"height_mm":2100}],"layer":"Wände \"neu\""})");
    assistant_bridge::call_tool("get_walls", R"({"storeys":[],"material":"Brick"})");

    section("3. Invalid arguments are rejected before the tool runs");
    assistant_bridge::call_tool(
        "add_wall", R"({"storey":"OG1","material":"Brick","length_mm":-5,"height_mm":2600,"openings":[]})");
    assistant_bridge::call_tool(
        "add_wall", R"({"storey":"OG1","material":"Steel","length_mm":3000,"height_mm":2600,"openings":[]})");
    assistant_bridge::call_tool(
        "add_wall",
        R"({"storey":"OG1","material":"Brick","length_mm":3000,"height_mm":2600,"openings":[{"width_mm":900}]})");
    assistant_bridge::call_tool(
        "add_wall",
        R"({"storey":"OG1","material":"Brick","length_mm":3000,"height_mm":2600,"openings":[],"floor":"EG"})");
    assistant_bridge::call_tool("delete_wall", R"({"id":"wall 1"})");

    section("4. Failures reported by the tool: message for the model, code in _meta");
    assistant_bridge::call_tool(
        "add_wall",
        R"({"storey":"OG1","material":"Brick","length_mm":500,"height_mm":2600,"openings":[{"width_mm":900,"height_mm":2100}]})");
    assistant_bridge::call_tool("delete_wall", R"({"id":"W-999"})");

    section("5. The application opens another model, then closes it");
    app.open_model(std::make_shared<app::BuildingModel>());
    assistant_bridge::call_tool("get_walls", R"({"storeys":[]})");
    app.close_model();
    assistant_bridge::call_tool("get_walls", R"({"storeys":[]})");

    assistant_bridge::stop();
  } catch (const std::exception& e) {
    std::cerr << "Assistant bridge failed: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
