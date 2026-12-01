#include <doctest/doctest.h>

#include "runtime/game.hpp"
#include "runtime/play.hpp"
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

    // from the start to `hour` of `day`, both as the log tells them
    void until(int day, int hour) { run((day - 1) * 24 + hour + 1); }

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
        for (const runtime::EmittedEvent &event : realm.game.emitted()) {
            fmt::memory_buffer line;
            if (realm.game.describe(event, line) && line.size() > 0) {
                CHECK_FALSE(
                    std::ranges::any_of(doing, [&](const runtime::Doing &one) {
                        return one.entity.index == event.entity.index;
                    }));
                told.insert(event.entity.index);
            }
        }
        // everyone and everything that stays says what it is doing
        for (const auto &[name, entity] : realm.people) {
            CAPTURE(std::string(name));
            CAPTURE(std::string(realm.game.state(entity).value_or("-")));
            CHECK(told.contains(entity.index));
        }
    }
    for (const char *name :
         {"red_granary", "red_soldiers_green", "red_green_envoys"}) {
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
    CHECK(realm.value("red_soldiers_green", "base:host", "attack") >= attack);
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

TEST_CASE("the fields are tended while another farmer can tend them") {
    Realm realm;
    // red_0004 is gone and the fields were left; red_0026 is well
    REQUIRE(realm.game.world().destroy(realm.people.at("red_0004")));
    realm.tell("red_granary", "base:red_fields_idle");
    CHECK(realm.state("red_granary") == "stalled");
    // a delivery moves the granary on, but only a farmer ends the neglect
    const std::set<std::string_view> tended = {
        "farming", "filling", "rich", "rich_again", "hungry", "burning"};
    for (int tick = 0;
         tick < 1500 && !tended.contains(realm.state("red_granary")); ++tick) {
        realm.game.tick();
    }
    CHECK(tended.contains(realm.state("red_granary")));
}

TEST_CASE("a meal or a drink does not make someone deaf to a call") {
    for (const char *pause : {"drinking", "eating"}) {
        CAPTURE(std::string(pause));
        const auto at_table = [&](Realm &realm, const char *id,
                                  const std::string &office) {
            const bool drink = std::string(pause) == "drinking";
            realm.value(id, "base:needs", drink ? "thirst" : "hunger") = 90;
            realm.value(id, "base:purse", "money") = 40;
            realm.game.tick();
            REQUIRE(realm.state(id) == office + "_" + pause);
        };
        Realm healer;
        at_table(healer, "red_0009", "healer");
        healer.tell("red_0009", "base:red_someone_sick");
        CHECK(healer.state("red_0009") == "healer_treating");

        Realm farmer; // asked whether the office would be left empty
        at_table(farmer, "red_0026", "farmer");
        farmer.tell("red_0026", "base:red_who_is_farmer");
        CHECK(farmer.state("red_0026") == "farmer_answering");
    }
}

TEST_CASE("a soldier who gets both orders sends both armies") {
    Realm realm;
    realm.tell("red_0007", "base:red_march_on_green");
    realm.tell("red_0007", "base:red_march_on_blue");
    realm.run(10);
    CHECK(realm.state("red_soldiers_green") == "marching");
    CHECK(realm.state("red_soldiers_blue") == "marching");
}

TEST_CASE("the walls know which of their armies are away") {
    for (const auto &[away, expected] :
         {std::pair{false, "struck_by_green"},
          std::pair{true, "falling_to_green_out_blue"}}) {
        Realm fresh; // between the militia and a soldier's guard
        fresh.value("red_gate", "base:walls", "guard") = 18.0f;
        if (away) {
            fresh.tell("red_gate", "base:red_army_blue_left");
        }
        fresh.value("red_gate", "base:walls", "foe") = 15.0f;
        fresh.tell("red_gate", "base:green_attacks_red"); // carries nothing
        CHECK(fresh.state("red_gate") == expected);
    }

    Realm realm;
    const auto after = [&](const char *event) {
        realm.tell("red_gate", event);
        return std::string(realm.state("red_gate"));
    };
    CHECK(after("base:red_army_green_left") == "away_green");
    CHECK(after("base:red_army_blue_left") == "unguarded");
    CHECK(after("base:red_army_green_home") == "away_blue");
    // news of an army while the walls are being struck is not lost
    realm.value("red_gate", "base:walls", "militia") = 99.0f;
    CHECK(after("base:green_attacks_red") == "struck_by_green_out_blue");
    realm.tell("red_gate", "base:red_army_blue_home");
    realm.run(5);
    CHECK(realm.state("red_gate") == "guarded");
}

TEST_CASE("old age takes someone and the child takes over") {
    Realm realm;
    realm.value("red_0004", "base:person", "age") =
        realm.value("red_0004", "base:person", "lifespan");
    realm.run(200);
    CHECK_FALSE(realm.alive("red_0004"));
    CHECK_FALSE(realm.state("red_0005").starts_with("heir"));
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

TEST_CASE("the sun marks the hours of the day and a fair every seventh day") {
    Realm realm;
    const std::map<int, std::string> usual = {
        {4, "base:first_light"}, {6, "base:dawn"},       {7, "base:work_time"},
        {12, "base:noon"},       {13, "base:afternoon"}, {18, "base:dusk"},
        {20, "base:evening"},    {22, "base:bedtime"}};
    std::set<std::string> marks{"base:fair_time"};
    for (const auto &[hour, name] : usual) {
        marks.insert(name);
    }
    for (int tick = 0; tick < 24 * 30; ++tick) {
        realm.game.tick();
        const int hour = tick % 24;
        const bool fair = tick / 24 % 7 == 6;
        std::string expected;
        if (const auto found = usual.find(hour); found != usual.end()) {
            expected = fair && (hour == 7 || hour == 13) ? "base:fair_time"
                                                         : found->second;
        }
        std::string told;
        for (const runtime::EmittedEvent &event : realm.game.emitted()) {
            const std::string &name = realm.game.content().events[event.event];
            if (marks.contains(name)) {
                told += name;
            }
        }
        CAPTURE(tick);
        REQUIRE(told == expected);
    }
}

TEST_CASE("someone free goes through the day, from place to place") {
    // a farmer, in the quiet first week
    const char *farmer = "red_0004";
    const auto at = [&](int day, int hour) {
        Realm realm;
        const float home = realm.value(farmer, "engine:position", "z");
        // thirst would interrupt whatever hour it fell in
        realm.value(farmer, "base:needs", "thirst_rate") = 0.0f;
        realm.until(day, hour);
        return std::pair{std::string(realm.state(farmer)),
                         realm.value(farmer, "engine:position", "z") - home};
    };
    CHECK(at(2, 2).first == "farmer_sleeping");
    CHECK(at(2, 6).first == "farmer_breakfast");
    const auto [working, field] = at(2, 10);
    CHECK(working == "farmer_work");
    CHECK(field > 1.0f);
    CHECK(at(2, 12).first == "farmer_lunch");
    CHECK(at(2, 15).first == "farmer_second");
    CHECK(at(2, 19).first == "farmer_dinner");
    const auto [asleep, home] = at(2, 23);
    CHECK(asleep == "farmer_sleeping");
    CHECK(home == doctest::Approx(0.0f));
    CHECK(at(7, 10).first == "farmer_fair");
}

TEST_CASE("thirst waits for the meal to be over") {
    Realm realm;
    const char *farmer = "red_0004";
    realm.value(farmer, "base:needs", "thirst_rate") = 0.0f;
    realm.until(2, 18); // on the way home
    realm.value(farmer, "base:needs", "thirst") = 90.0f;
    realm.value(farmer, "base:needs", "hunger") = 50.0f;
    realm.run(1);
    CHECK(realm.state(farmer) == "farmer_dinner");
    realm.run(1);
    CHECK(realm.state(farmer) != "farmer_dinner");
    // eaten, but for what an hour brings back
    CHECK(realm.value(farmer, "base:needs", "hunger") < 5.0f);
    realm.run(3); // seen to on the way to the next thing
    CHECK(realm.value(farmer, "base:needs", "thirst") < 10.0f);
}

TEST_CASE("each person has a habit that is theirs alone") {
    Realm realm;
    std::set<std::string> habits;
    std::vector<runtime::Doing> doing;
    // thirst would interrupt a habit as it begins
    for (const auto &[id, entity] : realm.people) {
        realm.value(id.c_str(), "base:needs", "thirst_rate") = 0.0f;
    }
    for (int tick = 0; tick < 48; ++tick) {
        realm.game.tick();
        doing.reserve(realm.game.world().capacity());
        realm.game.doing(doing);
        for (const runtime::Doing &one : doing) {
            const auto state = realm.game.state(one.entity);
            // "<office>_habit", not the walk there nor a drink during it
            if (state && state->ends_with("_habit") &&
                std::ranges::count(*state, '_') == 1) {
                fmt::memory_buffer line;
                realm.game.describe(one, line);
                habits.insert(fmt::to_string(line));
            }
        }
    }
    // every holder of an office, each saying something no one else says
    std::set<std::string> deeds;
    for (const std::string &line : habits) {
        const std::size_t name = line.find(' ');
        const std::size_t surname = line.find(' ', name + 1);
        deeds.insert(line.substr(surname));
    }
    CHECK(deeds.size() == habits.size());
    CHECK(habits.size() == 21); // 31 people, of whom 10 are still heirs
}

TEST_CASE("an heir has a day of their own, with lessons by age and practice") {
    const char *child = "red_0006"; // three years old
    const auto lesson = [&](float age, float level) {
        Realm realm;
        realm.value(child, "base:person", "age") = age;
        realm.value(child, "base:craft", "level") = level;
        realm.until(2, 10);
        return std::pair{std::string(realm.state(child)),
                         realm.value(child, "base:craft", "level") - level};
    };
    // too young to learn by doing
    CHECK(lesson(3, 0).first == "heir_lesson");
    CHECK(lesson(3, 0).second == 0.0f);
    CHECK(lesson(8, 0).first == "heir_lesson_helping");
    CHECK(lesson(8, 0).second > 0.0f);
    CHECK(lesson(12, 0.5f).first == "heir_lesson_practicing");
    CHECK(lesson(15, 0.8f).first == "heir_lesson_solo");
    CHECK(lesson(20, 1.0f).first == "heir_lesson_master");

    Realm realm;
    realm.until(2, 2);
    CHECK(realm.state(child) == "heir_sleeping");
    realm.run(13); // 15h
    CHECK(realm.state(child) == "heir_play");
}

TEST_CASE("an heir is told once to have mastered the craft") {
    Realm realm;
    const char *heir = "red_0005";
    realm.value(heir, "base:craft", "level") = 0.9999f;
    int told = 0;
    for (int tick = 0; tick < 24 * 5; ++tick) {
        realm.game.tick();
        for (const runtime::EmittedEvent &event : realm.game.emitted()) {
            told += realm.game.content().events[event.event] ==
                    "base:red_0005_masters";
        }
    }
    CHECK(told == 1);
}

TEST_CASE("whoever takes a post too soon is a novice until they master it") {
    Realm realm;
    const char *heir = "red_0005"; // twenty-two, almost there
    const auto value = [&](const char *type, const char *field) {
        return realm.value(heir, type, field);
    };
    const float attack = value("base:power", "attack");
    const float guard = value("base:power", "guard");
    REQUIRE(value("base:craft", "level") < 1.0f);
    REQUIRE(realm.game.world().destroy(realm.people.at("red_0004"))); // parent
    realm.tell(heir, "base:red_0005_succeeds_farmer");
    realm.run(90);
    REQUIRE(realm.state(heir).starts_with("farmer"));
    CHECK(value("base:purse", "wage") == value("base:pay_farmer", "novice"));
    CHECK(value("base:power", "attack") == attack - 3);
    CHECK(value("base:power", "guard") == guard - 3);

    // learning goes on at the post
    realm.value(heir, "base:craft", "level") = 0.999f;
    realm.run(24 * 4);
    CHECK(value("base:craft", "level") == 1.0f);
    CHECK(value("base:purse", "wage") == value("base:pay_farmer", "wage"));
    CHECK(value("base:power", "attack") == attack);
    CHECK(value("base:power", "guard") == guard);
}

namespace {

// The realm as played by whoever rules the red village.
content::Content ruled_realm() {
    content::Content content =
        script::load_packages("tests/fixtures/realm/packages");
    runtime::take_role(
        content, content::find_named(content.roles, "base:rule_red").value());
    return content;
}

} // namespace

TEST_CASE("each village can be played, and only a player is asked") {
    const content::Content content =
        script::load_packages("tests/fixtures/realm/packages");
    CHECK(content.roles.size() == 3);

    Realm realm; // nobody plays
    for (int tick = 0; tick < 24 * 400; ++tick) {
        realm.game.tick();
        for (const runtime::EmittedEvent &event : realm.game.emitted()) {
            const std::string &name = realm.game.content().events[event.event];
            REQUIRE(name.find("_asks_") == std::string::npos);
        }
    }
}

TEST_CASE("a ruler is asked about war, food, family and the people") {
    content::Content content = ruled_realm();
    const content::Role role = content.roles.front();
    runtime::Game game(std::move(content), 64);
    game.load(0);
    std::set<std::string> asked;
    for (int tick = 0; tick < 24 * 365 * 8; ++tick) {
        game.tick();
        for (const content::Choice &choice : role.choices) {
            const auto found = std::ranges::find(game.emitted(), choice.on,
                                                 &runtime::EmittedEvent::event);
            if (found == game.emitted().end()) {
                continue;
            }
            asked.insert(game.content().events[choice.on]);
            // the first option, as someone eager would
            game.send(choice.options.front().send);
        }
    }
    const auto any = [&](const char *part) {
        return std::ranges::any_of(asked, [&](const std::string &name) {
            return name.find(part) != std::string::npos;
        });
    };
    CHECK(any("red_asks_council"));
    CHECK(any("red_asks_hunger"));
    CHECK(any("red_asks_surplus"));
    CHECK(any("red_asks_revenge"));
    CHECK(any("_asks_study"));
    CHECK(any("red_asks_healer"));
}

TEST_CASE("what the ruler orders happens") {
    const auto play = [&](int ticks, const std::string &order) {
        runtime::Game game(ruled_realm(), 64);
        game.load(0);
        std::set<std::string> told;
        bool ordered = false;
        for (int tick = 0; tick < ticks; ++tick) {
            game.tick();
            for (const runtime::EmittedEvent &event : game.emitted()) {
                const std::string &name = game.content().events[event.event];
                told.insert(name);
                if (name == "base:red_asks_council" && !ordered) {
                    ordered = true;
                    const auto sent =
                        std::ranges::find(game.content().events, order);
                    REQUIRE(sent != game.content().events.end());
                    game.send(static_cast<content::EventId>(
                        sent - game.content().events.begin()));
                }
            }
        }
        CHECK(ordered);
        return told;
    };
    CHECK(play(400, "base:red_order_war_blue")
              .contains("base:red_army_blue_left"));
    CHECK_FALSE(play(400, "base:red_order_war_blue")
                    .contains("base:red_army_green_left"));
    CHECK(
        play(400, "base:red_order_peace_blue").contains("base:red_blue_truce"));
    CHECK(play(400, "base:red_order_tax").contains("base:red_levies"));
    CHECK(play(400, "base:red_order_toil").contains("base:red_harvest_in"));
}

TEST_CASE("a ruler who orders nothing does not leave the sick untreated") {
    runtime::Game game(ruled_realm(), 64);
    game.load(0);
    const ecs::ComponentId body =
        content::find_named(game.content().components, "base:body").value();
    ecs::Entity soldier{};
    for (const ecs::Entity entity : game.spawned()) {
        if (game.name(entity) == "red_0007") {
            soldier = entity;
        }
    }
    const auto health =
        content::find_named(game.content().components[body].fields, "health")
            .value();
    const auto event = [&](const char *name) {
        const auto found = std::ranges::find(game.content().events, name);
        REQUIRE(found != game.content().events.end());
        return static_cast<content::EventId>(found -
                                             game.content().events.begin());
    };
    game.send(event("base:red_frostbite"), soldier);
    // no question is answered
    for (int tick = 0; tick < 24 * 60; ++tick) {
        game.tick();
    }
    REQUIRE(game.world().alive(soldier));
    CHECK(game.world().value(soldier, body, health) == 100.0f);
}

TEST_CASE("hunger weakens the soldiers of a ruled village until it is fed") {
    runtime::Game game(ruled_realm(), 64);
    game.load(0);
    const ecs::ComponentId power =
        content::find_named(game.content().components, "base:power").value();
    ecs::Entity soldier{};
    ecs::Entity granary{};
    for (const ecs::Entity entity : game.spawned()) {
        if (game.name(entity) == "red_0007") {
            soldier = entity;
        } else if (game.name(entity) == "red_granary") {
            granary = entity;
        }
    }
    const auto guard =
        content::find_named(game.content().components[power].fields, "guard")
            .value();
    const float strong = game.world().value(soldier, power, guard);
    // ticks until the guard is `wanted`, which may wait for a wound to heal
    const auto guard_becomes = [&](float wanted) {
        for (int tick = 0; tick < 24 * 90; ++tick) {
            game.tick();
            if (game.world().value(soldier, power, guard) == wanted) {
                return true;
            }
        }
        return false;
    };
    REQUIRE(game.world().alive(granary));
    CHECK(guard_becomes(strong - 3));
    CHECK(guard_becomes(strong));
}
