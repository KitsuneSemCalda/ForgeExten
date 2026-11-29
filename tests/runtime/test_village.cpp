#include <doctest/doctest.h>

#include "runtime/game.hpp"
#include "script/script.hpp"

#include <map>
#include <string>
#include <vector>

using namespace forgeexten;

TEST_CASE("the village keeps living with no event from outside") {
    runtime::Game game(script::load_packages("tests/fixtures/village/packages"),
                       8);
    REQUIRE(game.content().scenes.size() == 1);
    const content::Scene scene = game.content().scenes.front();
    CHECK(scene.events.empty());
    for (const content::SceneEntity &entity : scene.entities) {
        game.spawn(entity.type);
    }

    // what happened between one sunrise and the next
    std::vector<std::map<std::string, int>> days;
    bool night = true;
    int dough_at_night = 0;
    for (int tick = 0; tick < 12000; ++tick) {
        game.tick();
        for (const runtime::EmittedEvent &event : game.emitted()) {
            const std::string &name = game.content().events[event.event];
            if (name == "base:sunrise") {
                days.emplace_back();
                night = false;
            }
            if (name == "base:sunset") {
                night = true;
            }
            dough_at_night += night && name == "base:dough";
            if (!days.empty()) {
                ++days.back()[name];
            }
        }
    }

    CHECK(dough_at_night == 0);
    REQUIRE(days.size() >= 20);
    days.pop_back(); // cut short by the end of the run
    for (std::size_t day = 0; day < days.size(); ++day) {
        CAPTURE(day);
        CHECK(days[day] == days.front());
    }
    CHECK(days.front()["base:crow"] == 1);
    CHECK(days.front()["base:bread"] == 2);
    CHECK(days.front()["base:lamp_out"] == 2);
    CHECK(days.front()["base:lamp_lit"] == 2);
}
