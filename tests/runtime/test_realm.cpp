#include <doctest/doctest.h>

#include "runtime/game.hpp"
#include "script/script.hpp"

#include <set>
#include <string>
#include <vector>

using namespace forgeexten;

TEST_CASE("the villages keep making history on their own") {
    runtime::Game game(script::load_packages("tests/fixtures/realm/packages"),
                       16);
    REQUIRE(game.content().scenes.size() == 1);
    const content::Scene scene = game.content().scenes.front();
    CHECK(scene.events.empty());
    for (const content::SceneEntity &entity : scene.entities) {
        game.spawn(entity.type);
    }

    // ten minutes, looked at in windows of two
    std::vector<std::set<std::string>> windows(5);
    for (std::set<std::string> &seen : windows) {
        for (int tick = 0; tick < 7200; ++tick) {
            game.tick();
            for (const runtime::EmittedEvent &event : game.emitted()) {
                seen.insert(game.content().events[event.event]);
            }
        }
    }

    const auto any = [](const std::set<std::string> &seen, const char *part) {
        for (const std::string &name : seen) {
            if (name.find(part) != std::string::npos) {
                return true;
            }
        }
        return false;
    };
    std::set<std::string> all;
    for (const std::set<std::string> &seen : windows) {
        CHECK(any(seen, "_attacks_"));
        CHECK(any(seen, "_repels_"));
        CHECK(any(seen, "_loots_"));
        CHECK(any(seen, "_truce"));
        CHECK(any(seen, "_swears_revenge_on_"));
        all.insert(seen.begin(), seen.end());
    }
    // no village is only a victim or only an aggressor
    for (const std::string village : {"red", "green", "blue"}) {
        CAPTURE(village);
        CHECK(any(all, ("base:" + village + "_loots_").c_str()));
        CHECK(any(all, ("_loots_" + village).c_str()));
    }
}
