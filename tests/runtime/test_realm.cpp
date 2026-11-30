#include <doctest/doctest.h>

#include "runtime/game.hpp"
#include "script/script.hpp"

#include <algorithm>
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
    std::map<std::string, ecs::Entity, std::less<>> people, everything;

    Realm() {
        game.load(0);
        const auto person = component("base:person");
        for (const ecs::Entity entity : game.spawned()) {
            everything.emplace(game.name(entity), entity);
            if (game.world().has(entity, person)) {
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
        return game.world().value(everything.at(person), id, index.value());
    }

    void tell(const char *person, const std::string &name) {
        for (content::EventId i = 0; i < game.content().events.size(); ++i) {
            if (game.content().events[i] == name) {
                game.send(i, everything.at(person));
                return;
            }
        }
        FAIL("unknown event ", name);
    }

    std::string text(const char *person, const char *field) {
        const float index = value(person, "base:person", field);
        return game.content().texts[static_cast<std::size_t>(index)];
    }

    std::string_view state(const char *person) {
        return game.state(everything.at(person)).value();
    }

    void run(int ticks) {
        for (int tick = 0; tick < ticks; ++tick) {
            game.tick();
        }
    }

    bool alive(const char *person) {
        return game.world().has(people.at(person), component("base:person"));
    }
};

} // namespace

TEST_CASE("the realm has something to tell on every tick") {
    Realm realm;
    std::vector<runtime::Doing> doing;
    for (int tick = 0; tick < 1200; ++tick) {
        realm.game.tick();
        doing.reserve(realm.game.world().capacity());
        realm.game.doing(doing);
        std::set<std::uint32_t> told;
        for (const runtime::Doing &one : doing) {
            told.insert(one.entity.index);
        }
        // everyone and everything that stays says what it is doing
        for (const auto &[name, entity] : realm.people) {
            CAPTURE(std::string(name));
            CAPTURE(std::string(realm.game.state(entity).value_or("-")));
            CHECK(told.contains(entity.index));
        }
    }
    for (const char *name :
         {"red_granary", "red_soldiers", "red_green_envoys"}) {
        const ecs::Entity entity = realm.everything.at(name);
        CHECK(std::ranges::any_of(doing, [&](const runtime::Doing &one) {
            return one.entity.index == entity.index;
        }));
    }
}

TEST_CASE("everyone has a code and a sheet of their own") {
    Realm realm;
    std::set<float> codes;
    std::set<std::string> names;
    for (const auto &[id, entity] : realm.people) {
        codes.insert(realm.value(id.c_str(), "base:person", "code"));
        names.insert(realm.text(id.c_str(), "name") + " " +
                     realm.text(id.c_str(), "surname"));
    }
    CHECK(realm.people.size() == 31); // 15 offices, 10 descendants, 6 reserves
    CHECK(codes.size() == realm.people.size());
    CHECK(names.size() == realm.people.size());

    // three generations of one family
    CHECK(realm.text("red_0004", "name") == "Bento");
    for (const char *id : {"red_0004", "red_0005", "red_0006"}) {
        CHECK(realm.text(id, "surname") == "Moleiro");
    }
    CHECK(realm.value("red_0005", "base:person", "father") == 4.0f);
    CHECK(realm.value("red_0006", "base:person", "father") == 5.0f);
    CHECK(realm.value("red_0002", "base:person", "mother") == 1.0f);
}

TEST_CASE("thirst, hunger and the purse decide what someone does") {
    const char *farmer = "red_0004";
    const auto after_a_tick = [&](float thirst, float hunger, float money) {
        Realm fresh;
        fresh.value(farmer, "base:needs", "thirst") = thirst;
        fresh.value(farmer, "base:needs", "hunger") = hunger;
        fresh.value(farmer, "base:purse", "money") = money;
        fresh.game.tick();
        return std::string(fresh.state(farmer));
    };
    CHECK(after_a_tick(0, 0, 50) == "farmer_idle");
    CHECK(after_a_tick(90, 90, 0) == "farmer_drinking");
    CHECK(after_a_tick(0, 90, 50) == "farmer_eating");
    CHECK(after_a_tick(0, 90, 0) == "farmer_working"); // cannot eat yet
    CHECK(after_a_tick(0, 0, 10) == "farmer_working");
}

TEST_CASE("a noble buys grain, or goes to war when the purse is short") {
    for (const auto &[money, expected] : {std::pair{90.0f, "noble_buying"},
                                          std::pair{30.0f, "noble_weighing"}}) {
        Realm realm;
        const char *noble = "red_0001";
        realm.value(noble, "base:purse", "money") = money;
        realm.tell(noble, "base:red_hungry");
        realm.game.tick();
        realm.game.tick();
        CHECK(realm.state(noble) == expected);
    }
}

TEST_CASE("a child takes the office that the times and the family call for") {
    const struct {
        const char *child, *parent, *parent_office;
        std::vector<std::string> heard;
        const char *office;
        float rank;
    } cases[] = {
        // nothing happened: the parent's trade
        {"red_0005", "red_0004", "farmer", {}, "farmer", 0},
        {"red_0005", "red_0004", "farmer", {"base:red_surplus"}, "merchant", 1},
        // a sacking drowns out what comes after it
        {"red_0005",
         "red_0004",
         "farmer",
         {"base:red_sacked", "base:red_surplus"},
         "soldier",
         0},
        // a soldier's child with a fortune is a noble, whatever happened
        {"green_0015",
         "green_0014",
         "soldier",
         {"base:green_sacked"},
         "noble",
         2},
    };
    for (const auto &test : cases) {
        CAPTURE(std::string(test.child));
        CAPTURE(std::string(test.office));
        Realm realm; // a second farmer or soldier is alive to answer
        CHECK(realm.state(test.child) == "heir");
        REQUIRE(realm.game.world().destroy(realm.people.at(test.parent)));
        for (const std::string &event : test.heard) {
            realm.tell(test.child, event);
        }
        realm.tell(test.child, "base:" + std::string(test.child) +
                                   "_succeeds_" + test.parent_office);
        realm.run(90);
        CHECK(realm.state(test.child).starts_with(test.office));
        CHECK(realm.value(test.child, "base:social", "rank") == test.rank);
    }
}

TEST_CASE("a child takes the parent's office when no one else holds it") {
    Realm realm;
    // the second farmer of the red village
    REQUIRE(realm.game.world().destroy(realm.people.at("red_0026")));
    REQUIRE(realm.game.world().destroy(realm.people.at("red_0004"))); // parent
    realm.tell("red_0005", "base:red_surplus");
    realm.tell("red_0005", "base:red_0005_succeeds_farmer");
    realm.run(90);
    CHECK(realm.state("red_0005").starts_with("farmer"));
}

TEST_CASE("a sacking is forgotten after a while") {
    Realm realm;
    realm.tell("red_0005", "base:red_sacked");
    realm.game.tick();
    CHECK(realm.state("red_0005") == "heir_war_fading");
    realm.value("red_0005", "base:memory", "since") = 1.0f;
    realm.game.tick();
    CHECK(realm.state("red_0005") == "heir");
}

TEST_CASE("a delivery fills an empty granary before it is called full") {
    Realm realm;
    realm.value("red_granary", "base:store", "food") = 0.0f;
    realm.tell("red_granary", "base:red_gets_loot");
    std::set<std::string> told;
    for (int tick = 0; tick < 5; ++tick) {
        realm.game.tick();
        for (const runtime::EmittedEvent &event : realm.game.emitted()) {
            told.insert(realm.game.content().events[event.event]);
        }
    }
    CHECK(told.contains("base:red_surplus"));
    CHECK_FALSE(told.contains("base:red_hungry"));
    CHECK(realm.value("red_granary", "base:store", "food") > 0.9f);
}

TEST_CASE("walls hold or fall by the blow against their guard") {
    for (const auto &[blow, expected] :
         {std::pair{14.0f, "repelling_green"},
          std::pair{15.0f, "falling_to_green"}}) {
        Realm realm;
        realm.value("red_gate", "base:walls", "foe") = blow;
        realm.value("red_gate", "base:walls", "guard") = 15.0f;
        realm.tell("red_gate", "base:green_attacks_red"); // carries nothing
        // the gate decides as it is struck
        CHECK(realm.state("red_gate") ==
              (blow < 15.0f ? "struck_by_green" : "falling_to_green"));
        realm.run(1);
        CHECK(realm.state("red_gate") == (blow < 15.0f ? expected : "guarded"));
    }
}

TEST_CASE("the attack of the soldier reaches the walls of the other side") {
    Realm realm;
    const char *soldier = "red_0007";
    const float attack = realm.value(soldier, "base:power", "attack");
    CHECK(attack == realm.value(soldier, "base:attributes", "strength") +
                        realm.value(soldier, "base:attributes", "dexterity"));
    realm.tell(soldier, "base:red_march_on_green");
    realm.run(20);
    CHECK(realm.value("red_soldiers", "base:host", "attack") >= attack);
    for (int tick = 0;
         tick < 600 && realm.value("green_gate", "base:walls", "foe") == 0.0f;
         ++tick) {
        realm.game.tick();
    }
    CHECK(realm.value("green_gate", "base:walls", "foe") >= attack);
}

TEST_CASE("a blow wounds only whoever's guard it gets past") {
    Realm realm;
    const char *farmer = "red_0004";
    const float guard = realm.value(farmer, "base:power", "guard");
    for (const auto &[blow, expected] :
         {std::pair{guard - 1, "farmer_resisted"},
          std::pair{guard, "farmer_wounded"}}) {
        Realm fresh;
        fresh.value(farmer, "base:foe", "blow") = blow;
        fresh.tell(farmer, "base:red_sacked"); // carries nothing
        if (blow < guard) {
            fresh.game.tick(); // resisting is what is left to do
        }
        CHECK(fresh.state(farmer) == expected);
    }
}

TEST_CASE("a charming noble talks the other side round, once") {
    for (const auto &[charm, expected] :
         {std::pair{8.0f, "red_charms"}, std::pair{7.0f, "red_raids"}}) {
        Realm realm;
        const char *envoys = "red_green_envoys";
        realm.value(envoys, "base:pact", "charm") = charm;
        realm.tell(envoys, "base:red_declares_war"); // carries nothing
        if (charm < 8.0f) {
            realm.game.tick(); // no charm: the raid is what is left
        }
        CHECK(realm.state(envoys).starts_with(expected));
        if (charm >= 8.0f) {
            realm.run(2);
            realm.tell(envoys, "base:red_declares_war");
            CHECK(realm.state(envoys).starts_with("red_raids"));
        }
    }
}

TEST_CASE("an office passes to a child, and without one it stays empty") {
    Realm realm;
    REQUIRE(realm.game.world().destroy(realm.people.at("red_0009"))); // healer
    CHECK(realm.state("red_0005") == "heir");
    for (const char *person : {"red_0004", "red_0007"}) { // with and without
        realm.value(person, "base:foe", "blow") = 100;
        realm.tell(person, "base:red_sacked");
    }
    // stops soon after both are gone: with no healer, the child could follow
    for (int tick = 0;
         tick < 3600 && (realm.alive("red_0004") || realm.alive("red_0007"));
         ++tick) {
        realm.game.tick();
    }
    realm.run(90);
    CHECK_FALSE(realm.alive("red_0004"));
    CHECK_FALSE(realm.alive("red_0007"));
    REQUIRE(realm.alive("red_0005"));
    CHECK_FALSE(realm.state("red_0005").starts_with("heir"));
    CHECK(realm.state("red_0006").starts_with("heir")); // the grandchild waits
}
