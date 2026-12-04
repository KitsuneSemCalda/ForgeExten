#include "content/fingerprint.hpp"

namespace forgeexten::content {

std::uint32_t fingerprint(const content::Content &content) {
    // FNV-1a over what makes two games the same game for a client
    std::uint32_t hash = 2166136261u;
    const auto add = [&](std::string_view text) {
        for (const char c : text) {
            hash = (hash ^ static_cast<std::uint8_t>(c)) * 16777619u;
        }
        hash = (hash ^ 0xffu) * 16777619u; // where a name ends
    };
    for (const content::ComponentType &component : content.components) {
        add(component.name);
        for (const content::Field &field : component.fields) {
            add(field.name);
        }
    }
    for (const content::EntityType &entity : content.entities) {
        add(entity.name);
    }
    for (const content::Machine &machine : content.machines) {
        add(machine.name);
        for (const content::State &state : machine.states) {
            add(state.name);
        }
    }
    for (const std::string &event : content.events) {
        add(event);
    }
    for (const content::Zone &zone : content.zones) {
        add(zone.name);
        add(content.scenes[zone.scene].name);
    }
    if (content.controls) {
        add(content.controls->name);
        for (const auto &[key, events] : content.controls->keys) {
            add(content::key_names[static_cast<std::size_t>(key)]);
            add(events.down ? content.events[*events.down] : "");
            add(events.up ? content.events[*events.up] : "");
        }
    }
    // the cells of a saved game mean something only in the same layers
    for (const content::SceneryType &scenery : content.scenery) {
        add(scenery.name);
        add(std::to_string(scenery.cell));
        add(std::to_string(scenery.radius));
    }
    for (const content::Scene &scene : content.scenes) {
        for (const content::SceneryLayer &layer : scene.scenery) {
            add(scene.name);
            add(content.scenery[layer.type].name);
            for (const float number :
                 {layer.x, layer.z, layer.width, layer.depth, layer.density}) {
                add(std::to_string(number));
            }
            add(std::to_string(layer.seed));
        }
    }
    return hash;
}

} // namespace forgeexten::content
