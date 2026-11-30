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

    void message(const sol::object &event, const sol::object &text);
    // Changes the message of an event of a dependency.
    void override_message(const sol::object &event, const sol::object &text);

    // Checks and links that need every registration to be in.
    void finish();

  private:
    NameIndex components_, entities_, systems_, machines_, rules_, scenes_,
        events_, models_, texts_, messages_;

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

    // Splits the text of a message into literals and {field}s.
    content::Message read_message(content::EventId event,
                                  const sol::object &text,
                                  const std::string &what) const;
    // Finds, for each entity type that emits it, where each field is.
    void link_message(content::Message &message) const;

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
