#pragma once

// The wall tools once more, this time on plainport::Port: no reflect-cpp, no contract
// structs. The arguments are declared as a Schema, read from a json::Value and the
// result is written with json::Writer. Compare with native/app/src/wall_tools.cpp,
// which registers the same three tools on toolport::ToolPort.

#include <plainport/port.h>

#include "app/app.h"

namespace plain_app {

/// Registers get_walls, add_wall and delete_wall. Call once at startup.
/// The tools keep a reference to `app` and work on the model that is open at the time
/// of each call. `app` must outlive `port`.
void register_wall_tools(plainport::Port& port, app::App& app);

}  // namespace plain_app
