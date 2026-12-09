cmake_minimum_required(VERSION 3.24)
project(BuildingApp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BUILDINGAPP_BUILD_TESTS "Build the native tests" ON)

# The C++/CLI bridge needs MSVC with the "C++/CLI support" component and a
# Visual Studio generator. Elsewhere the app is built without it.
set(_bridge_possible OFF)
if(MSVC AND CMAKE_GENERATOR MATCHES "Visual Studio")
  set(_bridge_possible ON)
endif()
option(BUILDINGAPP_WITH_BRIDGE "Build the C++/CLI bridge to the C# assistant" ${_bridge_possible})

include(FetchContent)

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------
set(REFLECTCPP_JSON ON CACHE BOOL "" FORCE)
set(REFLECTCPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  reflectcpp
  GIT_REPOSITORY https://github.com/getml/reflect-cpp.git
  GIT_TAG v0.27.1
  GIT_SHALLOW TRUE
  # MSVC 14.5x workaround, see cmake/patch_reflectcpp.cmake
  PATCH_COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/patch_reflectcpp.cmake
  # no automatic update of the patched checkout; change GIT_TAG and reconfigure to upgrade
  UPDATE_DISCONNECTED TRUE)
FetchContent_MakeAvailable(reflectcpp)

# ---------------------------------------------------------------------------
# toolport: the one port where all tools are registered
# ---------------------------------------------------------------------------
add_library(toolport STATIC native/toolport/src/tool_port.cpp)
target_include_directories(toolport PUBLIC native/toolport/include)
target_link_libraries(toolport PUBLIC reflectcpp::reflectcpp)
target_compile_features(toolport PUBLIC cxx_std_20)

# Header-only view of the port for consumers that must not see reflect-cpp (the bridge).
add_library(toolport_interface INTERFACE)
target_include_directories(toolport_interface INTERFACE native/toolport/include)

# ---------------------------------------------------------------------------
# app_core: the application logic
# ---------------------------------------------------------------------------
add_library(app_core STATIC
  native/app/src/building_model.cpp
  native/app/src/wall_tools.cpp)
target_include_directories(app_core PUBLIC native/app/include)
target_link_libraries(app_core PUBLIC toolport)

if(MSVC)
  # /utf-8: source and execution character set UTF-8; /Zc:__cplusplus for reflect-cpp.
  target_compile_options(toolport PUBLIC /utf-8 /Zc:__cplusplus /bigobj)
endif()

# ---------------------------------------------------------------------------
# AssistantBridge: C++/CLI (.NET Framework 4.8)
# ---------------------------------------------------------------------------
if(BUILDINGAPP_WITH_BRIDGE)
  # Build the C# side first:  dotnet build dotnet/Assistant -c Release
  set(ASSISTANT_DOTNET_OUTPUT "${CMAKE_SOURCE_DIR}/dotnet/Assistant/bin/Release/net48"
      CACHE PATH "Folder containing Assistant.dll and Assistant.Contracts.dll (net48)")
  if(NOT EXISTS "${ASSISTANT_DOTNET_OUTPUT}/Assistant.dll")
    message(FATAL_ERROR
      "Assistant.dll not found in ${ASSISTANT_DOTNET_OUTPUT}. "
      "Run 'dotnet build dotnet/Assistant -c Release' first, or set ASSISTANT_DOTNET_OUTPUT.")
  endif()

  add_library(AssistantBridge SHARED
    bridge/src/ManagedToolPort.cpp
    bridge/src/AssistantBridge.cpp)
  target_include_directories(AssistantBridge PUBLIC bridge/include)
  # Only the lightweight interface header; reflect-cpp is never compiled under /clr.
  target_link_libraries(AssistantBridge PUBLIC toolport_interface)
  target_compile_definitions(AssistantBridge PRIVATE ASSISTANT_BRIDGE_EXPORTS)
  target_compile_options(AssistantBridge PRIVATE /utf-8 /Zc:__cplusplus)
  set_target_properties(AssistantBridge PROPERTIES
    COMMON_LANGUAGE_RUNTIME ""                 # /clr (.NET Framework); CMake also sets /EHa and drops /RTC1
    DOTNET_TARGET_FRAMEWORK_VERSION "v4.8"
    VS_DOTNET_REFERENCES "System;System.Core"
    VS_DOTNET_REFERENCE_Assistant "${ASSISTANT_DOTNET_OUTPUT}/Assistant.dll"
    VS_DOTNET_REFERENCE_Assistant.Contracts "${ASSISTANT_DOTNET_OUTPUT}/Assistant.Contracts.dll")
endif()

# ---------------------------------------------------------------------------
# BuildingApp: the main application (native executable)
# ---------------------------------------------------------------------------
add_executable(BuildingApp native/app/src/main.cpp)
target_link_libraries(BuildingApp PRIVATE app_core)

if(BUILDINGAPP_WITH_BRIDGE)
  target_link_libraries(BuildingApp PRIVATE AssistantBridge)
  target_compile_definitions(BuildingApp PRIVATE APP_WITH_ASSISTANT_BRIDGE)
  # Put the managed assemblies (and their NuGet dependencies) next to the exe.
  # Assistant.dll.config carries the binding redirects; the CLR reads them from
  # <exe>.config, so it becomes BuildingApp.exe.config.
  # (AssistantBridge.dll already lands in the same folder: both targets are defined here.)
  add_custom_command(TARGET BuildingApp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${ASSISTANT_DOTNET_OUTPUT}" "$<TARGET_FILE_DIR:BuildingApp>"
    VERBATIM)
  # Only generated when a dependency needs a binding redirect.
  if(EXISTS "${ASSISTANT_DOTNET_OUTPUT}/Assistant.dll.config")
    add_custom_command(TARGET BuildingApp POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ASSISTANT_DOTNET_OUTPUT}/Assistant.dll.config"
              "$<TARGET_FILE_DIR:BuildingApp>/BuildingApp.exe.config"
      VERBATIM)
  endif()
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(BUILDINGAPP_BUILD_TESTS)
  FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.9.1
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(Catch2)

  enable_testing()
  add_executable(native_tests
    native/tests/tool_port_tests.cpp
    native/tests/wall_tools_tests.cpp)
  target_link_libraries(native_tests PRIVATE app_core Catch2::Catch2WithMain)
  include(Catch)
  catch_discover_tests(native_tests)
endif()
