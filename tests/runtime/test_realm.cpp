#include <doctest/doctest.h>

#include "runtime/game.hpp"
#include "script/script.hpp"

#include <map>
#include <set>
#include <string>
#include <vector>

using namespace forgeexten;

TEST_CASE("the villages keep making history on their own") {
    runtime::Game game(script::load_packages("tests/fixtures/realm/packages"),
                       16);
    REQUIRE(game.content().scenes.size() == 2); // the realm and winter
    const content::Scene scene = game.content().scenes.front();
    CHECK(scene.events.empty());
    game.load(0);

    // ten minutes, looked at in windows of two
    std::vector<std::set<std::string>> windows(5);
    int born = 0;
    int gone = 0;
    for (std::set<std::string> &seen : windows) {
        for (int tick = 0; tick < 7200; ++tick) {
            game.tick();
            born += static_cast<int>(game.spawned().size());
            gone += static_cast<int>(game.destroyed().size());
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
        CHECK(any(seen, "_caravan_reaches_"));
        CHECK(any(seen, "base:blizzard"));
        all.insert(seen.begin(), seen.end());
    }
    // caravans and winters come and go, so the world does not just pile up
    CHECK(gone > 100);
    CHECK(born - gone < 16);

    // no village is only a victim or only an aggressor
    for (const std::string village : {"red", "green", "blue"}) {
        CAPTURE(village);
        CHECK(any(all, ("base:" + village + "_loots_").c_str()));
        CHECK(any(all, ("_loots_" + village).c_str()));
    }
}

namespace {

// The realm, with its people found by their codes.
struct Realm {
    runtime::Game game{script::load_packages("tests/fixtures/realm/packages"),
                       64};
    std::map<std::string, ecs::Entity, std::less<>> people;

    Realm() {
        game.load(0);
        const auto identity = component("base:identity");
        for (const ecs::Entity entity : game.spawned()) {
            if (game.world().has(entity, identity)) {
                people.emplace(game.name(entity), entity);
            }
        }
    }

    ecs::ComponentId component(const char *name) {
        return content::find_named(game.content().components, name).value();
    }

    float &value(const char *person, const char *type, const char *field) {
        const ecs::ComponentId id = component(type);
        const auto index =
            content::find_named(game.content().components[id].fields, field);
        return game.world().value(people.at(person), id, index.value());
    }

    void tell(const char *person, const std::string &name) {
        for (content::EventId i = 0; i < game.content().events.size(); ++i) {
            if (game.content().events[i] == name) {
                game.send(i, people.at(person));
                return;
            }
        }
        FAIL("unknown event ", name);
    }

    std::string_view state(const char *person) {
        return game.state(people.at(person)).value();
    }

    bool alive(const char *person) {
        return game.world().has(people.at(person), component("base:identity"));
    }
};

} // namespace

TEST_CASE("everyone has a code of their own") {
    Realm realm;
    std::set<float> codes;
    for (const auto &[name, entity] : realm.people) {
        codes.insert(realm.value(name.c_str(), "base:identity", "code"));
    }
    CHECK(realm.people.size() == 21); // fifteen offices and six children
    CHECK(codes.size() == realm.people.size());
}

TEST_CASE("thirst, hunger and the purse decide what someone does") {
    Realm realm;
    const char *farmer = "red_0003";
    const auto after_a_tick = [&](float thirst, float hunger, float money) {
        Realm fresh;
        fresh.value(farmer, "base:needs", "thirst") = thirst;
        fresh.value(farmer, "base:needs", "hunger") = hunger;
        fresh.value(farmer, "base:purse", "money") = money;
        fresh.game.tick();
        return std::string(fresh.state(farmer));
    };
    CHECK(after_a_tick(0, 0, 50) == "idle");
    CHECK(after_a_tick(90, 90, 0) == "drinking");
    CHECK(after_a_tick(0, 90, 50) == "eating");
    CHECK(after_a_tick(0, 90, 0) == "working"); // cannot eat yet
    CHECK(after_a_tick(0, 0, 10) == "working");
}

TEST_CASE("a noble buys grain, or goes to war when the purse is short") {
    for (const auto &[money, expected] :
         {std::pair{90.0f, "buying"}, std::pair{30.0f, "weighing"}}) {
        Realm realm;
        const char *noble = "red_0001";
        realm.value(noble, "base:purse", "money") = money;
        realm.tell(noble, "base:red_hungry");
        realm.game.tick();
        realm.game.tick();
        CHECK(realm.state(noble) == expected);
    }
}

TEST_CASE("an office passes to a child, and without one it stays empty") {
    Realm realm;
    REQUIRE(realm.game.world().destroy(realm.people.at("red_0007"))); // healer
    CHECK(realm.state("red_0004") == "heir");
    realm.tell("red_0003", "base:red_sacked"); // farmer, with a child
    realm.tell("red_0005", "base:red_sacked"); // soldier, without one
    // stops soon after both are gone: with no healer, the child could follow
    for (int tick = 0;
         tick < 3600 && (realm.alive("red_0003") || realm.alive("red_0005"));
         ++tick) {
        realm.game.tick();
    }
    realm.game.tick(); // the rule reaches the child
    realm.game.tick();
    CHECK_FALSE(realm.alive("red_0003"));
    CHECK_FALSE(realm.alive("red_0005"));
    REQUIRE(realm.alive("red_0004"));
    CHECK(realm.state("red_0004") != "heir");
}
