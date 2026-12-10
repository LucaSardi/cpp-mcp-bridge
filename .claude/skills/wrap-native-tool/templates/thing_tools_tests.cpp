// TEMPLATE: copy to native/tests/<topic>_tools_tests.cpp. See ../PLAYBOOK.md, step 6.
// Also register the tool set in native/tests/contract_tests.cpp.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <memory>

#include "app/app.hpp"
#include "app/building_model.hpp"
#include "app/thing_tools.hpp"

using Catch::Matchers::ContainsSubstring;
using toolport::InvokeStatus;

namespace {

/// An application with the sample model open and the tools registered.
struct ThingFixture {
  app::App app;
  toolport::ToolPort port;

  ThingFixture() {
    app::ThingTools(app).register_on(port);
    app.open_model(app::BuildingModel::sample());
  }
};

}  // namespace

TEST_CASE("thing tools: registration") {
  ThingFixture f;
  CHECK(f.port.names() == std::vector<std::string>{"find_things", "remove_things"});
  CHECK(f.port.list_tools()[1].info.annotations.destructiveHint == true);
}

TEST_CASE("find_things: normal case, filter, default") {
  ThingFixture f;

  auto all = f.port.invoke("find_things", R"({"storeys":[]})");  // limit takes its default
  REQUIRE(all.status == InvokeStatus::Ok);
  CHECK_THAT(all.json, ContainsSubstring(R"({"id":"W-001","storey":"EG","length_mm":5000.0})"));
  CHECK_THAT(all.json, ContainsSubstring(R"("truncated":false)"));

  auto one = f.port.invoke("find_things", R"({"storeys":["EG"],"min_length_mm":6000,"limit":1})");
  CHECK_THAT(one.json, ContainsSubstring("W-002"));
  CHECK_THAT(one.json, !ContainsSubstring("W-001"));
}

TEST_CASE("remove_things: all or nothing") {
  ThingFixture f;

  auto failed = f.port.invoke("remove_things", R"({"ids":["W-001","W-999"]})");
  CHECK(failed.status == InvokeStatus::ToolFailed);
  CHECK(failed.error.code == "not_found");
  CHECK(failed.error.message == "No thing with id 'W-999'");
  CHECK(f.app.model()->walls().size() == 3);  // nothing was removed

  auto ok = f.port.invoke("remove_things", R"({"ids":["W-001","W-003"]})");
  CHECK(ok.json == R"({"removed_ids":["W-001","W-003"]})");
  CHECK(f.app.model()->walls().size() == 1);
}

TEST_CASE("thing tools: validators reject before the tool runs") {
  ThingFixture f;
  CHECK(f.port.invoke("remove_things", R"({"ids":[]})").status == InvokeStatus::InvalidArguments);
  CHECK(f.port.invoke("remove_things", R"({"ids":["wall 1"]})").status == InvokeStatus::InvalidArguments);
  CHECK(f.port.invoke("find_things", R"({"storeys":[],"limit":0})").status == InvokeStatus::InvalidArguments);
  CHECK(f.port.invoke("find_things", R"({"storeys":[],"colour":"red"})").status == InvokeStatus::InvalidArguments);
}

TEST_CASE("thing tools: work on the model that is open at the time of the call") {
  ThingFixture f;

  f.app.open_model(std::make_shared<app::BuildingModel>());
  CHECK(f.port.invoke("find_things", R"({"storeys":[]})").json == R"({"things":[],"truncated":false})");

  f.app.close_model();
  CHECK(f.port.invoke("find_things", R"({"storeys":[]})").error.code == "no_model");
}
