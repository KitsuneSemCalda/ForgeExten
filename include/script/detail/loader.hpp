#pragma once

// Turns register.* calls into content.

#include "AK/red_black_tree.hpp"
#include "content/content.hpp"
#include "script/detail/behaviors.hpp"
#include "script/detail/values.hpp"

#include <optional>
#include <vector>

namespace forgeexten::script {

struct Package;

using Aliases = std::map<std::string, ecs::ComponentId, std::less<>>;

// Registered name -> position in the matching Content vector, which keeps the
// registration order.
using NameIndex = AK::RedBlackTree<std::string, std::uint32_t>;

class Loader {
  public:
    content::Content content;
    const Package *package = nullptr; // the one being loaded, if any
    const std::vector<Package> *packages = nullptr; // all of them

    void component(const sol::object &name_value, const sol::object &fields);

    void entity(const sol::object &name_value, const sol::object &definition);

    // Changes fields of, or adds components to, an entity of a dependency.
    void override_entity(const sol::object &name_value,
                         const sol::object &definition);

    void system(const sol::object &name_value, const sol::object &definition);

    void machine(const sol::object &name_value, const sol::object &definition);

    void rule(const sol::object &name_value, const sol::object &definition);

    void scene(const sol::object &name_value, const sol::object &definition);

    // Things kept as a bit a cell until something touches them.
    void scenery(const sol::object &name_value, const sol::object &definition);

    void message(const sol::object &event, const sol::object &text);
    // Changes the message of an event of a dependency.
    void override_message(const sol::object &event, const sol::object &text);

    void activity(const sol::object &machine, const sol::object &state,
                  const sol::object &text);
    // Changes the activity of a machine of a dependency.
    void override_activity(const sol::object &machine, const sol::object &state,
                           const sol::object &text);

    void calendar(const sol::object &name_value, const sol::object &definition);

    // A part of the world that one process runs.
    void zone(const sol::object &name_value, const sol::object &definition);

    // The lines of text about an entity that the window shows.
    void hud(const sol::object &name_value, const sol::object &definition);

    // Which entity the window's camera follows.
    void camera(const sol::object &name_value, const sol::object &definition);

    // What happens when bodies of two types touch.
    void contact(const sol::object &name_value, const sol::object &definition);

    // Which entity the keys of a player reach, and with what events.
    void controls(const sol::object &name_value, const sol::object &definition);

    void role(const sol::object &name_value, const sol::object &definition);

    // Checks and links that need every registration to be in.
    void finish();

  private:
    NameIndex components_, entities_, systems_, machines_, rules_, scenes_,
        events_, models_, texts_, messages_, activities_, roles_, contacts_,
        zones_, scenery_;
    // the neighbors and exits of each zone, by name until all are registered
    struct ZoneLinks {
        std::vector<std::string> neighbors;
        std::vector<std::pair<std::string, std::string>> exits; // event, zone
    };
    std::vector<ZoneLinks> zone_links_;
    // The names of zones have been given a place, and are checked.
    void check_zones();

    template <class T>
    static void append(NameIndex &index, std::vector<T> &items, T item) {
        const auto position = static_cast<std::uint32_t>(items.size());
        VERIFY(index.insert(item.name, position)); // new_name() checked it
        items.push_back(std::move(item));
    }

    std::string new_name(NameIndex &existing, const sol::object &value,
                         const std::string &what) const;

    // `components` is the value of that key in the definition of `name`.
    void apply_components(content::EntityType &type,
                          const sol::object &components,
                          const std::string &name);

    // The aliases of a 'with' table, and its components in `with`.
    Aliases read_with(const sol::object &value, const std::string &what,
                      std::vector<ecs::ComponentId> &with);

    content::Behavior read_behavior(const sol::object &value,
                                    const Aliases &aliases,
                                    const std::string &what);

    ecs::ComponentId component_id(const std::string &name,
                                  const std::string &what);

    // The model "package:name", found at models/name.glb of that package.
    std::uint32_t model_id(const sol::object &value, const std::string &what);

    content::EventId event_id(const std::string &name);

    // Splits a text into literals, {field}s and {field%}s.
    content::Sentence read_sentence(const sol::object &text,
                                    const std::string &what) const;
    // Finds, for each entity type it is `about`, where each field is.
    template <class About>
    void link_sentence(content::Sentence &sentence, const std::string &what,
                       About about) const;
    content::Choice read_choice(const sol::object &value,
                                const std::string &what);
    // The layers of the `scenery` key of a scene.
    std::vector<content::SceneryLayer> read_layers(const sol::object &value,
                                                   const std::string &what);
    // Bodies need a position, and contacts need bodies that hear them.
    void check_bodies();
    // The entity of the controls must hear the events of its keys.
    void check_controls();
    // The checks of rules that act once for each entity that emits an event.
    void check_reach();
    // The checks of a role that need every machine and rule to be in.
    void finish_role(content::Role &role);

    // Fails unless the current package depends on the one that owns `name`.
    void check_may_override(const std::string &name) const;
    // The machine and state of an activity, and its key in activities_.
    content::Activity read_activity(const std::string &machine,
                                    const sol::object &state,
                                    const sol::object &text,
                                    std::string &key) const;

    // The value of a field as the engine stores it. A text is kept once.
    float field_value(const sol::object &value, content::FieldType type,
                      const std::string &what);

    content::FieldRef field_ref(const BehaviorCall &call,
                                const std::string &argument,
                                content::FieldType type, const Aliases &aliases,
                                const std::string &what) const;

    content::Behavior resolve(const BehaviorCall &call, const Aliases &aliases,
                              const std::string &what) const;
};

} // namespace forgeexten::script
