#include "content/fingerprint.hpp"
#include "runtime/game.hpp"

#include "flags.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace forgeexten::runtime {

namespace {

constexpr char magic[4] = {'F', 'X', 'S', 'V'};
constexpr char end_mark[4] = {'E', 'N', 'D', '!'};
constexpr std::uint8_t format_version = 1;
// What a file may claim, so that a damaged one cannot ask for the earth.
constexpr std::uint32_t max_capacity = 1u << 26;
constexpr std::uint32_t max_listed = 1u << 26;

void put(std::vector<std::uint8_t> &out, std::uint64_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) {
        out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }
}

void put_float(std::vector<std::uint8_t> &out, float value) {
    put(out, std::bit_cast<std::uint32_t>(value), 4);
}

void put_optional(std::vector<std::uint8_t> &out,
                  const std::optional<float> &value) {
    put(out, value ? 1 : 0, 1);
    if (value) {
        put_float(out, *value);
    }
}

// Reads without ever going past the end: the first read that would sets `bad`
// and everything after gives zeros.
class Reader {
  public:
    explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}
    std::uint64_t get(int count) {
        if (bytes_.size() - at_ < static_cast<std::size_t>(count)) {
            bad = true;
            at_ = bytes_.size();
            return 0;
        }
        std::uint64_t value = 0;
        for (int i = 0; i < count; ++i) {
            value |= static_cast<std::uint64_t>(bytes_[at_++]) << (8 * i);
        }
        return value;
    }
    float get_float() {
        return std::bit_cast<float>(static_cast<std::uint32_t>(get(4)));
    }
    std::optional<float> get_optional() {
        const auto present = get(1);
        if (present > 1) {
            bad = true;
        }
        if (present == 1) {
            return get_float();
        }
        return std::nullopt;
    }
    std::string get_text(std::size_t count) {
        if (bytes_.size() - at_ < count) {
            bad = true;
            at_ = bytes_.size();
            return {};
        }
        std::string text(reinterpret_cast<const char *>(bytes_.data() + at_),
                         count);
        at_ += count;
        return text;
    }
    bool done() const { return at_ == bytes_.size(); }
    bool bad = false;

  private:
    std::span<const std::uint8_t> bytes_;
    std::size_t at_ = 0;
};

} // namespace

std::vector<std::uint8_t> Game::save() {
    std::vector<std::uint8_t> out;
    out.insert(out.end(), std::begin(magic), std::end(magic));
    put(out, format_version, 1);
    put(out, content::fingerprint(content_), 4);
    put(out, now_, 8);
    const std::uint32_t capacity = world_.capacity();
    put(out, capacity, 4);

    // the world: the generation of every index, the order of the free ones
    std::vector<std::uint32_t> live;
    for (std::uint32_t i = 0; i < capacity; ++i) {
        put(out, world_.generation(i), 4);
        if (world_.find(i)) {
            live.push_back(i);
        }
    }
    const std::vector<std::uint32_t> &free_order = world_.free_order();
    put(out, free_order.size(), 4);
    for (const std::uint32_t index : free_order) {
        put(out, index, 4);
    }

    // the entities, by index
    put(out, live.size(), 4);
    for (const std::uint32_t index : live) {
        const ecs::Entity entity = *world_.find(index);
        const Name &name = names_[index];
        const content::EntityType &type = content_.entities[name.type];
        put(out, index, 4);
        put(out, name.type, 4);
        put(out, name.from_scene ? 1 : 0, 1);
        put(out, name.text.size(), 2);
        out.insert(out.end(), name.text.begin(), name.text.end());
        for (const content::ComponentValues &entry : type.components) {
            const std::size_t fields =
                content_.components[entry.component].fields.size();
            for (std::size_t f = 0; f < fields; ++f) {
                put_float(out, world_.value(entity, entry.component, f));
            }
        }
        if (type.machine) {
            put_float(out,
                      world_.value(entity, state_component(*type.machine), 0));
        }
    }

    // what waits for the next tick
    put(out, loaded_.size(), 4);
    for (const char loaded : loaded_) {
        put(out, loaded != 0 ? 1 : 0, 1);
    }
    put(out, due_.size(), 4);
    for (const Due &due : due_) {
        put(out, due.tick, 8);
        put(out, due.event.event, 4);
        put(out, due.event.target ? 1 : 0, 1);
        if (due.event.target) {
            put(out, due.event.target->index, 4);
            put(out, due.event.target->generation, 4);
        }
    }
    put(out, pending_.size(), 4);
    for (const content::EventId event : pending_) {
        put(out, event, 4);
        put_optional(out, carried_[event]);
        put_optional(out, carried2_[event]);
    }
    put(out, instanced_.size(), 4);
    for (const Emission &emission : instanced_) {
        put(out, emission.event, 4);
        put(out, emission.entity.index, 4);
        put(out, emission.entity.generation, 4);
        put_optional(out, emission.value);
        put_optional(out, emission.value2);
    }
    // the scenery: only the cells that are not as their seed makes them, and
    // which entities came from a cell. Content without scenery has no part.
    if (!content_.scenery.empty()) {
        put(out, scenery_.size(), 4);
        for (const Scenery &layer : scenery_) {
            put(out, layer.scene(), 4);
            put(out, layer.index(), 4);
            const std::size_t count_at = out.size();
            put(out, 0, 4);
            std::uint32_t count = 0;
            for (std::uint32_t cell = 0; cell < layer.cells(); ++cell) {
                if (layer.has(cell) != layer.generated(cell)) {
                    put(out, cell, 4);
                    ++count;
                }
            }
            for (int i = 0; i < 4; ++i) {
                out[count_at + static_cast<std::size_t>(i)] =
                    static_cast<std::uint8_t>(count >> (8 * i));
            }
        }
        std::vector<std::uint32_t> came;
        for (const std::uint32_t index : live) {
            const Origin &origin = origin_[index];
            if (origin.piece.layer != no_layer &&
                origin.generation == world_.generation(index)) {
                came.push_back(index);
            }
        }
        put(out, came.size(), 4);
        for (const std::uint32_t index : came) {
            put(out, index, 4);
            put(out, origin_[index].piece.layer, 4);
            put(out, origin_[index].piece.cell, 4);
        }
    }
    out.insert(out.end(), std::begin(end_mark), std::end(end_mark));
    return out;
}

std::vector<std::uint8_t> Game::export_entity(ecs::Entity entity) {
    VERIFY(world_.alive(entity));
    const std::uint32_t type_index = names_[entity.index].type;
    const content::EntityType &type = content_.entities[type_index];
    std::vector<std::uint8_t> out;
    out.push_back('E');
    put(out, format_version, 1);
    put(out, type_index, 4);
    for (const content::ComponentValues &entry : type.components) {
        const std::size_t fields =
            content_.components[entry.component].fields.size();
        for (std::size_t f = 0; f < fields; ++f) {
            put_float(out, world_.value(entity, entry.component, f));
        }
    }
    if (type.machine) {
        put_float(out, world_.value(entity, state_component(*type.machine), 0));
    }
    return out;
}

std::expected<ecs::Entity, std::string>
Game::import_entity(std::span<const std::uint8_t> bytes) {
    const auto fail = [](const char *why) {
        return std::unexpected(std::string(why));
    };
    Reader in(bytes);
    if (in.get(1) != 'E' || in.get(1) != format_version) {
        return fail("not an entity of this version");
    }
    const std::uint64_t type_index = in.get(4);
    if (in.bad || type_index >= content_.entities.size()) {
        return fail("an entity of a type that does not exist");
    }
    const content::EntityType &type = content_.entities[type_index];
    std::vector<float> values;
    for (const content::ComponentValues &entry : type.components) {
        const std::size_t fields =
            content_.components[entry.component].fields.size();
        for (std::size_t f = 0; f < fields; ++f) {
            values.push_back(in.get_float());
        }
    }
    float state = 0.0f;
    if (type.machine) {
        state = in.get_float();
        const std::size_t states =
            content_.machines[*type.machine].states.size();
        if (!(state >= 0.0f) || state >= static_cast<float>(states) ||
            state != std::floor(state)) {
            return fail("an entity in a state that does not exist");
        }
    }
    if (in.bad || !in.done()) {
        return fail("an entity that is cut short or has more than it should");
    }
    const ecs::Entity entity = spawn(type_index);
    std::size_t at = 0;
    for (const content::ComponentValues &entry : type.components) {
        const std::size_t fields =
            content_.components[entry.component].fields.size();
        // the new entity has its own id and generation
        const bool own = self_ && entry.component == *self_;
        for (std::size_t f = 0; f < fields; ++f, ++at) {
            if (!own) {
                world_.value(entity, entry.component, f) = values[at];
            }
        }
    }
    if (type.machine) {
        world_.value(entity, state_component(*type.machine), 0) = state;
    }
    return entity;
}

std::expected<void, std::string>
Game::restore(std::span<const std::uint8_t> bytes) {
    const auto fail = [](const char *why) -> std::expected<void, std::string> {
        return std::unexpected(std::string(why));
    };
    // a game that has run, or has entities, has something to lose
    if (now_ != 0 || world_.find_first().has_value() || !pending_.empty() ||
        !due_.empty()) {
        return fail("the game is not new");
    }

    Reader in(bytes);
    char head[4];
    for (char &c : head) {
        c = static_cast<char>(in.get(1));
    }
    if (in.bad || std::memcmp(head, magic, 4) != 0) {
        return fail("not a saved game");
    }
    if (in.get(1) != format_version) {
        return fail("a saved game of another version");
    }
    if (in.get(4) != content::fingerprint(content_)) {
        return fail("a saved game of another game");
    }
    const std::uint64_t tick = in.get(8);
    const std::uint32_t capacity = static_cast<std::uint32_t>(in.get(4));
    if (in.bad || capacity == 0 || capacity > max_capacity) {
        return fail("a saved game that is damaged");
    }
    // the bytes needed must be there before a vector of that size is made
    if (bytes.size() < std::size_t{capacity} * 4) {
        return fail("a saved game that is cut short");
    }

    std::vector<std::uint32_t> generations(capacity);
    for (std::uint32_t &generation : generations) {
        generation = static_cast<std::uint32_t>(in.get(4));
    }
    const std::uint64_t free_count = in.get(4);
    if (in.bad || free_count > capacity) {
        return fail("a saved game that is damaged");
    }
    std::vector<std::uint32_t> free_order(free_count);
    std::vector<char> seen(capacity, 0);
    for (std::uint32_t &index : free_order) {
        index = static_cast<std::uint32_t>(in.get(4));
        if (in.bad || index >= capacity || seen[index] != 0) {
            return fail("a saved game that is damaged");
        }
        seen[index] = 1;
    }

    struct Saved {
        std::uint32_t index;
        std::uint32_t type;
        bool from_scene;
        std::string name;
        std::vector<float>
            values; // components in the order of the type, then the state
    };
    const std::uint64_t live_count = in.get(4);
    if (in.bad || live_count + free_count != capacity) {
        return fail("a saved game that is damaged");
    }
    std::vector<Saved> entities;
    entities.reserve(live_count);
    std::uint32_t last = 0;
    for (std::uint64_t n = 0; n < live_count; ++n) {
        Saved saved;
        saved.index = static_cast<std::uint32_t>(in.get(4));
        saved.type = static_cast<std::uint32_t>(in.get(4));
        saved.from_scene = in.get(1) == 1;
        saved.name = in.get_text(in.get(2));
        if (in.bad || saved.index >= capacity || seen[saved.index] != 0 ||
            (n > 0 && saved.index <= last) ||
            saved.type >= content_.entities.size()) {
            return fail("a saved game that is damaged");
        }
        seen[saved.index] = 1;
        last = saved.index;
        const content::EntityType &type = content_.entities[saved.type];
        for (const content::ComponentValues &entry : type.components) {
            const std::size_t fields =
                content_.components[entry.component].fields.size();
            for (std::size_t f = 0; f < fields; ++f) {
                saved.values.push_back(in.get_float());
            }
        }
        if (type.machine) {
            const float state = in.get_float();
            const auto &states = content_.machines[*type.machine].states;
            if (!(state >= 0.0f) ||
                state >= static_cast<float>(states.size()) ||
                state != std::floor(state)) {
                return fail("a saved game with a state that does not exist");
            }
            saved.values.push_back(state);
        }
        if (in.bad) {
            return fail("a saved game that is cut short");
        }
        entities.push_back(std::move(saved));
    }

    // an event may wait for an entity that is gone by now: the game ignores a
    // dead target, so only the place has to be possible
    const auto possible_entity = [&](std::uint32_t index, std::uint32_t) {
        return index < capacity;
    };

    const std::uint64_t scenes = in.get(4);
    if (in.bad || scenes != content_.scenes.size()) {
        return fail("a saved game that is damaged");
    }
    std::vector<char> loaded(scenes);
    for (char &flag : loaded) {
        const auto value = in.get(1);
        flag = value == 1;
        if (value > 1) {
            in.bad = true;
        }
    }
    const std::uint64_t due_count = in.get(4);
    if (in.bad || due_count > max_listed || due_count * 9 > bytes.size()) {
        return fail("a saved game that is damaged");
    }
    std::vector<Due> due;
    for (std::uint64_t n = 0; n < due_count; ++n) {
        Due entry;
        entry.tick = in.get(8);
        entry.event.event = static_cast<content::EventId>(in.get(4));
        if (in.get(1) == 1) {
            const auto index = static_cast<std::uint32_t>(in.get(4));
            const auto generation = static_cast<std::uint32_t>(in.get(4));
            if (!possible_entity(index, generation)) {
                return fail("a saved game that is damaged");
            }
            entry.event.target = ecs::Entity{index, generation};
        }
        if (in.bad || entry.event.event >= content_.events.size()) {
            return fail("a saved game that is damaged");
        }
        due.push_back(entry);
    }
    struct Waiting {
        content::EventId event;
        std::optional<float> value, value2;
    };
    const std::uint64_t pending_count = in.get(4);
    if (in.bad || pending_count > content_.events.size()) {
        return fail("a saved game that is damaged");
    }
    std::vector<Waiting> waiting;
    std::vector<char> once(content_.events.size(), 0);
    for (std::uint64_t n = 0; n < pending_count; ++n) {
        Waiting entry;
        entry.event = static_cast<content::EventId>(in.get(4));
        entry.value = in.get_optional();
        entry.value2 = in.get_optional();
        if (in.bad || entry.event >= content_.events.size() ||
            once[entry.event] != 0) {
            return fail("a saved game that is damaged");
        }
        once[entry.event] = 1;
        waiting.push_back(entry);
    }
    const std::uint64_t instanced_count = in.get(4);
    if (in.bad || instanced_count > max_listed ||
        instanced_count * 13 > bytes.size()) {
        return fail("a saved game that is damaged");
    }
    std::vector<Emission> instanced;
    for (std::uint64_t n = 0; n < instanced_count; ++n) {
        Emission emission{};
        emission.event = static_cast<content::EventId>(in.get(4));
        const auto index = static_cast<std::uint32_t>(in.get(4));
        const auto generation = static_cast<std::uint32_t>(in.get(4));
        emission.value = in.get_optional();
        emission.value2 = in.get_optional();
        if (in.bad || emission.event >= content_.events.size() ||
            !possible_entity(index, generation)) {
            return fail("a saved game that is damaged");
        }
        emission.entity = ecs::Entity{index, generation};
        instanced.push_back(emission);
    }
    struct SavedLayer {
        std::uint32_t scene, index, cells;
        std::vector<std::uint32_t> changed;
    };
    struct SavedOrigin {
        std::uint32_t entity;
        Piece piece;
    };
    std::vector<SavedLayer> layers;
    std::vector<SavedOrigin> came;
    if (!content_.scenery.empty()) {
        // every layer of every scene that was loaded, once
        std::size_t expected = 0;
        for (std::size_t scene = 0; scene < scenes; ++scene) {
            if (loaded[scene] != 0) {
                expected += content_.scenes[scene].scenery.size();
            }
        }
        if (in.get(4) != expected || in.bad) {
            return fail("a saved game that is damaged");
        }
        for (std::size_t n = 0; n < expected; ++n) {
            SavedLayer layer;
            layer.scene = static_cast<std::uint32_t>(in.get(4));
            layer.index = static_cast<std::uint32_t>(in.get(4));
            if (in.bad || layer.scene >= scenes || loaded[layer.scene] == 0 ||
                layer.index >= content_.scenes[layer.scene].scenery.size() ||
                std::ranges::any_of(layers, [&](const SavedLayer &other) {
                    return other.scene == layer.scene &&
                           other.index == layer.index;
                })) {
                return fail("a saved game that is damaged");
            }
            const content::SceneryLayer &made =
                content_.scenes[layer.scene].scenery[layer.index];
            const float size = content_.scenery[made.type].cell;
            layer.cells = content::cells_along(made.width, size) *
                          content::cells_along(made.depth, size);
            const std::uint64_t count = in.get(4);
            if (in.bad || count > layer.cells || count * 4 > bytes.size()) {
                return fail("a saved game that is damaged");
            }
            for (std::uint64_t i = 0; i < count; ++i) {
                const auto cell = static_cast<std::uint32_t>(in.get(4));
                if (in.bad || cell >= layer.cells) {
                    return fail("a saved game that is damaged");
                }
                layer.changed.push_back(cell);
            }
            layers.push_back(std::move(layer));
        }
        const std::uint64_t count = in.get(4);
        if (in.bad || count > live_count) {
            return fail("a saved game that is damaged");
        }
        for (std::uint64_t n = 0; n < count; ++n) {
            SavedOrigin origin;
            origin.entity = static_cast<std::uint32_t>(in.get(4));
            origin.piece.layer = static_cast<std::uint32_t>(in.get(4));
            origin.piece.cell = static_cast<std::uint32_t>(in.get(4));
            if (in.bad || origin.entity >= capacity ||
                origin.piece.layer >= layers.size() ||
                origin.piece.cell >= layers[origin.piece.layer].cells) {
                return fail("a saved game that is damaged");
            }
            came.push_back(origin);
        }
    }
    char end[4];
    for (char &c : end) {
        c = static_cast<char>(in.get(1));
    }
    if (in.bad || std::memcmp(end, end_mark, 4) != 0 || !in.done()) {
        return fail("a saved game that is damaged");
    }
    // every index is live or free, once
    if (!std::ranges::all_of(seen, [](char c) { return c != 0; })) {
        return fail("a saved game that is damaged");
    }

    // all of it is good: now it is put in
    std::vector<std::uint32_t> live;
    for (const Saved &saved : entities) {
        live.push_back(saved.index);
    }
    world_.restore(generations, live, free_order);
    reserve_buffers(); // the world may have grown
    for (const Saved &saved : entities) {
        const ecs::Entity entity = *world_.find(saved.index);
        const content::EntityType &type = content_.entities[saved.type];
        std::size_t at = 0;
        for (const content::ComponentValues &entry : type.components) {
            const std::size_t fields =
                content_.components[entry.component].fields.size();
            VERIFY(world_.add(entity, entry.component,
                              {saved.values.data() + at, fields}));
            at += fields;
        }
        VERIFY(world_.add(entity, type_component(saved.type), {}));
        if (type.machine) {
            VERIFY(world_.add(entity, state_component(*type.machine),
                              {saved.values.data() + at, 1}));
        }
        // a name is the one the content has, found again
        std::string_view text = type.name;
        if (saved.from_scene) {
            for (const content::Scene &scene : content_.scenes) {
                for (const content::SceneEntity &entry : scene.entities) {
                    if (entry.name == saved.name) {
                        text = entry.name;
                    }
                }
            }
        }
        names_[saved.index] = {text, saved.from_scene, saved.type};
    }
    for (const SavedLayer &saved : layers) {
        const content::SceneryLayer &made =
            content_.scenes[saved.scene].scenery[saved.index];
        Scenery &layer = scenery_.emplace_back(content_.scenery[made.type],
                                               made, saved.scene, saved.index);
        for (const std::uint32_t cell : saved.changed) {
            layer.set(cell, !layer.generated(cell));
        }
    }
    for (const SavedOrigin &saved : came) {
        origin_[saved.entity] = {generations[saved.entity], saved.piece};
    }
    now_ = tick;
    loaded_ = std::move(loaded);
    due_ = std::move(due);
    due_.reserve(due_.size() + 1);
    for (const Waiting &entry : waiting) {
        pending_.push_back(entry.event);
        queued_[entry.event] = is_pending;
        carried_[entry.event] = entry.value;
        carried2_[entry.event] = entry.value2;
    }
    instanced_ = std::move(instanced);
    instanced_.reserve(instanced_kinds_ * world_.capacity());
    for (const Emission &emission : instanced_) {
        reached_[emission.entity.index * content_.events.size() +
                 emission.event] = reached_now;
    }
    return {};
}

} // namespace forgeexten::runtime
