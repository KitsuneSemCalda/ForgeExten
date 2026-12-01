#include <doctest/doctest.h>

#include "runtime/play.hpp"
#include "script/script.hpp"

#include <algorithm>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace forgeexten;

namespace {

// A lord who asks what to do and does it, in a village of one.
const std::string lord = R"(
register.component("t:seat", { ruled = 0, one = 1, gold = 7 })
register.machine("t:lord", {
    with = { seat = "t:seat" },
    initial = "idle",
    states = {
        idle = { when = { { value = "seat.ruled", at_least = "seat.one", to = "asking" } } },
        asking = {
            emit = "t:asks",
            on = { ["t:give"] = "giving", ["t:keep"] = "keeping" },
        },
        giving = { emit = "t:gave" },
        keeping = { emit = "t:kept" },
    },
})
register.entity("t:ana", { components = { ["t:seat"] = {} }, machine = "t:lord" })
register.scene("t:s", { entities = { { name = "ana", type = "t:ana" } } })
register.message("t:gave", "Ana gives.")
register.message("t:kept", "Ana keeps.")
register.activity("t:lord", "asking", "Ana waits, with {gold} coins.")
register.role("t:ruler", {
    title = "The lord",
    set = { ["t:ana"] = { ["t:seat"] = { ruled = 1 } } },
    news = { "t:gave" },
    watch = { "t:ana" },
    choices = {
        {
            on = "t:asks",
            text = "What of your {gold} coins?",
            options = {
                { text = "Give them", send = "t:give" },
                { text = "Keep all {gold}", send = "t:keep" },
            },
        },
    },
})
)";

struct Played {
    std::string state;
    std::vector<std::string> lines;

    bool told(const std::string &part) const {
        return std::ranges::any_of(lines, [&](const std::string &line) {
            return line.find(part) != std::string::npos;
        });
    }
};

Played play(const std::string &script, const std::string &input,
            std::uint64_t ticks = 10) {
    content::Content content = script::load_script(script);
    runtime::take_role(content, 0);
    runtime::Game game(std::move(content), 4);
    game.load(0);
    const ecs::Entity ana = game.spawned().front();
    std::istringstream in(input);
    Played result;
    runtime::play_role(
        game, game.content().roles.front(), in,
        [&](std::string_view line) { result.lines.emplace_back(line); }, ticks);
    result.state = game.state(ana).value();
    return result;
}

std::string error_of(const std::string &script) {
    try {
        script::load_script(script);
    } catch (const std::exception &error) {
        return error.what();
    }
    return "";
}

} // namespace

TEST_CASE("the player is asked, and the answer is sent back") {
    const Played given = play(lord, "1\n");
    CHECK(given.state == "giving");
    CHECK(given.told("The lord"));
    CHECK(given.told("Ana waits, with 7 coins."));
    CHECK(given.told("What of your 7 coins?"));
    CHECK(given.told("1) Give them"));
    CHECK(given.told("2) Keep all 7"));
    CHECK(given.told(">")); // waiting for an answer
    CHECK(given.told("Ana gives."));

    const Played kept = play(lord, "2\n");
    CHECK(kept.state == "keeping");
    CHECK_FALSE(kept.told("Ana keeps.")); // not news for this role
}

TEST_CASE("an answer that is no option is asked again") {
    const Played played = play(lord, "9\nmaybe\n\n1\n");
    CHECK(played.state == "giving");
}

TEST_CASE("the player can leave, and so does the end of the input") {
    for (const char *input : {"q\n", ""}) {
        const Played played = play(lord, input);
        CHECK(played.state == "asking");
    }
}

TEST_CASE("a quiet world still stops now and then") {
    // no role set, so nobody asks: a year of 4 ticks goes by at a time
    std::string script = lord;
    script.replace(script.find("ruled = 1 }"), 11, "ruled = 0 }");
    script += "register.calendar('t:c', { ticks_per_day = 2, "
              "days_per_year = 2 })";
    const Played played = play(script, "\n\nq\n", 1000);
    CHECK(std::ranges::count_if(played.lines, [](const std::string &line) {
              return line.find("q) sair") != std::string::npos;
          }) == 3);
}

TEST_CASE("a role changes only the run of whoever plays it") {
    content::Content content = script::load_script(lord);
    runtime::Game game(std::move(content), 4);
    game.load(0);
    const ecs::Entity ana = game.spawned().front();
    game.tick();
    CHECK(game.state(ana).value() == "idle");
}

TEST_CASE("a role that could never be played stops the boot") {
    const auto broken = [](const std::string &from, const std::string &to) {
        std::string script = lord;
        script.replace(script.find(from), from.size(), to);
        return error_of(script);
    };
    const auto has = [](const std::string &error, const char *part) {
        CAPTURE(error);
        CHECK(error.find(part) != std::string::npos);
    };
    has(broken("on = \"t:asks\"", "on = \"t:never\""), "no state emits");
    has(broken("news = { \"t:gave\" }", "news = { \"t:never\" }"),
        "no state emits");
    has(broken("send = \"t:give\"", "send = \"t:never\""), "nothing hears");
    has(broken("watch = { \"t:ana\" }", "watch = { \"t:who\" }"),
        "unknown entity");
    has(broken("ruled = 1 }", "who = 1 }"), "unknown key");
    has(broken("What of your {gold}", "What of your {silver}"),
        "has no field 'silver'");
    has(broken("options = {", "options = {}, more = {"), "more");
}
