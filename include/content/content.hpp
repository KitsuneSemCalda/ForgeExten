#pragma once

#include "content/keys.hpp"
#include "ecs/world.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace forgeexten::content {

// What scripts register, resident in C++ memory. Holds no Lua values.

// The one component the engine defines: where an entity is, in meters.
constexpr std::string_view position_component = "engine:position";

// The other one: an entity's own id, one field, set by the engine when the
// entity is created, and the generation of its index, which tells it from an
// older entity that had the same index. An event carries both to reach that
// entity and no other.
constexpr std::string_view self_component = "engine:self";

// A round body on the ground, in the x and z of engine:position: its radius, 1
// in `solid` if it pushes others apart and 1 in `fixed` if nothing pushes it.
// An entity with a body needs engine:position.
constexpr std::string_view body_component = "engine:body";

using EventId = std::uint32_t;

// A text field holds an index into Content::texts: it is there to be shown, and
// no behavior or condition reads it.
enum class FieldType { number, boolean, text };

constexpr std::size_t max_text_bytes = 64;

struct Field {
    std::string name;
    FieldType type;
    float initial;
};

struct ComponentType {
    std::string name;
    std::vector<Field> fields; // sorted by name
};

struct FieldRef {
    ecs::ComponentId component;
    std::uint32_t field;
};

using StateId = std::uint32_t;

// Behaviors are the C++ callbacks a state or a system can call.

// Takes `value` toward `to` by `speed` per second. Done when it gets there.
struct MoveBehavior {
    FieldRef value, to, speed;
};

// Copies `to` into `value`. Done at once, so a state that runs it needs `done`.
struct SetBehavior {
    FieldRef value, to;
};

// Adds `by`, which may be negative, to `value`. Done at once, like set.
struct AddBehavior {
    FieldRef value, by;
};

// Adds `by` times `speed` per second to `value`, for as long as the state or
// system runs. Never done, so a key held down can keep an entity walking.
struct StepBehavior {
    FieldRef value, by, speed;
};

using Behavior =
    std::variant<MoveBehavior, SetBehavior, AddBehavior, StepBehavior>;

// Runs every tick.
struct System {
    std::string name;
    std::vector<ecs::ComponentId> with, without;
    Behavior behavior;
};

struct Transition {
    EventId on;
    StateId target;
    // where the number the event carries is kept, if it carries one
    std::optional<FieldRef> store = std::nullopt;
    // and the second number, which goes with the first
    std::optional<FieldRef> store2 = std::nullopt;
};

// Holds while `value` is at least, or at most, `bound`.
struct Condition {
    FieldRef value, bound;
    bool at_least; // otherwise at most
    StateId target;
};

struct State {
    std::string name;
    std::vector<Transition> transitions;
    std::optional<Behavior> run; // every tick while in this state
    std::optional<StateId> done; // entered when `run` is done
    std::optional<EventId> emit; // emitted when a transition enters it
    bool destroy = false;        // the entity ceases to exist after this tick
    // checked every tick, before `run`; the first that holds is taken
    std::vector<Condition> when = {};
    // the field whose value goes with `emit`, read when the state is entered
    std::optional<FieldRef> carry = std::nullopt;
    // a second number with it, for rules that reach one entity by id: the
    // generation of the entity the first one names
    std::optional<FieldRef> carry2 = std::nullopt;
    // with destroy: an entity that came from scenery goes back to it
    bool settle = false;
};

// How the entities of a type react: one state at a time.
struct Machine {
    std::string name;
    std::vector<ecs::ComponentId> with; // an entity of the machine has them all
    std::vector<State> states;
    StateId initial;
};

struct ComponentValues {
    ecs::ComponentId component;
    std::vector<float> values;
};

// A model file of a package. C++ reads it; scripts only name it.
struct Model {
    std::string name; // "package:name"
    std::string path;
};

struct EntityType {
    std::string name;
    std::vector<ComponentValues> components;
    std::optional<std::uint32_t> machine; // index into Content::machines
    std::optional<std::uint32_t> look;    // index into Content::models
};

// What the world can do about an event.

// Who a rule's event reaches.
enum class Reach : std::uint8_t {
    type,    // every entity of the type `to`
    emitter, // the entity that emitted the event
    carried, // the entity whose id the event carries
};

// Sends `event` to entities. For `emitter` and `carried` the rule acts once for
// each entity that emits the event, and `to` is not used. `carried` reaches the
// entity only if the event's two numbers are its id and its generation.
struct SendAction {
    EventId event;
    std::size_t to; // index into Content::entities
    Reach reach = Reach::type;
};
// Creates one entity, at the position of the entity that emitted the event if
// `at_emitter`. Then the rule acts once for each entity that emits it.
struct SpawnAction {
    std::size_t type; // index into Content::entities
    bool at_emitter = false;
};
// Adds a scene to the world, which keeps what it already has.
struct SceneAction {
    std::size_t scene; // index into Content::scenes
};

using Action = std::variant<SendAction, SpawnAction, SceneAction>;

// The world's answer, on the next tick, to an event that an entity emits or
// that comes from outside.
struct Rule {
    std::string name;
    EventId on;
    Action action;
};

// A value that an entity of a scene has instead of the one of its type.
struct FieldValue {
    FieldRef field;
    float value;
};

struct SceneEntity {
    std::string name; // unique in the scene
    std::size_t type; // index into Content::entities
    std::vector<FieldValue> values = {};
};

// Things that stand still and are alike, kept as one bit a cell (ADR 0043): no
// machine, no fields, no events. At most one in each cell of a layer.
struct SceneryType {
    std::string name;
    std::optional<std::uint32_t> look; // index into Content::models
    float radius = 0.5f;
    float cell = 1.0f; // meters, at least twice the radius
    bool solid = false;
    // the entity type a piece turns into when a type of `touched_by` touches it
    std::optional<std::size_t> becomes;
    std::vector<std::size_t> touched_by; // indices into Content::entities
};

// A rectangle of a scene filled with a type of scenery: from x and z, of width
// along x and depth along z. `density` is the part of the cells with a piece,
// and `seed` says which.
struct SceneryLayer {
    std::uint32_t type = 0; // index into Content::scenery
    float x = 0, y = 0, z = 0;
    float width = 0, depth = 0;
    float density = 0;
    std::uint32_t seed = 0;
};

// The most cells of one layer: 128 MiB of bits.
constexpr std::uint64_t max_scenery_cells = std::uint64_t{1} << 30;

// A layer is also cut in chunks of 32 by 32 cells, which is what a server tells
// its clients: one bit a cell, by rows.
constexpr std::uint32_t chunk_side = 32;
using ChunkBits = std::array<std::uint64_t, chunk_side * chunk_side / 64>;
// The last changes of a chunk that can be told one by one. A change is the cell
// in the chunk, by rows, and this bit when the cell has a piece.
constexpr std::uint32_t chunk_changes = 8;
using ChunkChanges = std::array<std::uint16_t, chunk_changes>;
constexpr std::uint16_t change_has_piece = 0x8000;

// How many cells of `cell` meters cover `length` meters.
inline std::uint32_t cells_along(float length, float cell) {
    return static_cast<std::uint32_t>(
        std::ceil(static_cast<double>(length) / static_cast<double>(cell)));
}

struct SceneEvent {
    std::uint32_t tick; // counted from the tick the scene enters the world
    EventId event;
    std::optional<std::uint32_t> target; // index into Scene::entities
};

struct Scene {
    std::string name;
    std::vector<SceneEntity> entities;
    std::vector<SceneEvent> events;
    std::vector<SceneryLayer> scenery = {};
};

constexpr std::size_t max_message_bytes = 160;
constexpr std::size_t max_message_fields = 8;

// A line for the log, about one entity. It is
// texts[0] fields[0] texts[1] ... fields[n-1] texts[n].
struct Sentence {
    std::vector<std::string> texts;
    std::vector<std::string> fields;
    std::vector<std::uint8_t> percent; // per field: shown times 100
    // per entity type, where each field is; empty for types it is not about
    std::vector<std::vector<FieldRef>> refs;
};

// The line the log shows for an event, instead of its name, about the entity
// that emitted it. An empty line hides the event.
struct Message : Sentence {
    EventId event = 0;
};

// What the log says on every tick about each entity in a state of a machine.
struct Activity : Sentence {
    std::uint32_t machine = 0; // index into machines
    StateId state = 0;
};

// How ticks are told as dates. The text is texts[0] parts[0] texts[1] ...
struct Calendar {
    enum class Part : std::uint8_t { year, day, hour };
    std::uint32_t ticks_per_day = 1;
    std::uint32_t days_per_year = 1;
    std::vector<std::string> texts;
    std::vector<Part> parts;
};

// What a key does to the entity a player controls: the events sent when it goes
// down and when it comes up. A key may have only one of them.
struct KeyEvents {
    std::optional<EventId> down, up;
};

// Which entity a player controls and what the keys say to it. The player's
// entity is the first of the type, by index.
struct Controls {
    std::string name;
    std::size_t entity; // index into Content::entities
    std::vector<std::pair<Key, KeyEvents>> keys;
};

// When a body of type `a` touches a body of type `b`, each gets `event`, which
// carries the id of the other and its generation.
struct Contact {
    std::string name;
    std::size_t a, b; // index into Content::entities
    EventId event;
};

// The window's camera follows the first entity of a type, by index, and shows
// `range` meters around it. Without a camera it shows everything that has been
// drawn.
struct Camera {
    std::string name;
    std::size_t follow; // index into Content::entities
    float range;
};

// A part of the world that one process runs: the scene it starts with, the
// zones a player can go to from it, and what takes it there. A player whose
// entity emits an event of `exits` goes to that zone; there it is sent
// `arrive`, if there is one, so that the content can say where it stands.
struct Zone {
    std::string name;
    std::size_t scene;                  // index into Content::scenes
    std::vector<std::size_t> neighbors; // indices into Content::zones
    std::vector<std::pair<EventId, std::size_t>> exits; // event, zone
    std::optional<EventId> arrive;
};

constexpr std::size_t max_hud_lines = 8;
// The most fields a hud can show, in all its lines.
constexpr std::size_t max_hud_values = max_hud_lines * max_message_fields;

// Lines of text in a corner of the window about the first entity, by index, of
// a type, with the values it has now. A line is written like a message.
struct Hud {
    std::string name;
    std::size_t entity; // index into Content::entities
    std::vector<Sentence> lines;
};

constexpr std::size_t max_choice_options = 9;

// What a player can answer: `send` goes to every entity, as from outside.
struct Option {
    Sentence text;
    EventId send = 0;
};

// Asked when an entity emits `on`. The texts are about that entity.
struct Choice {
    EventId on = 0;
    Sentence text;
    std::vector<Option> options;
};

// A value an entity type starts with for whoever plays a role.
struct RoleValue {
    std::size_t type; // index into Content::entities
    FieldRef field;
    float value;
};

// Who a player can be: what is theirs to see and to decide.
struct Role {
    std::string name;
    std::string title;
    std::vector<RoleValue> set;
    std::vector<EventId> news;      // whose lines the player is told
    std::vector<std::size_t> watch; // entity types shown before a choice
    std::vector<Choice> choices;
};

struct Content {
    std::vector<ComponentType> components; // indexed by ecs::ComponentId
    std::vector<std::string> events;       // indexed by EventId
    std::vector<std::string> texts{""};    // of text fields, without repeats
    std::vector<EntityType> entities;
    std::vector<System> systems; // in registration order, which is run order
    std::vector<Machine> machines;
    std::vector<Rule> rules; // in registration order, which is delivery order
    std::vector<Scene> scenes;
    std::vector<Model> models; // those that some entity looks like
    std::vector<Message> messages;
    std::vector<Activity> activities;
    std::optional<Calendar> calendar;
    std::optional<Controls> controls;
    std::optional<Camera> camera;
    std::optional<Hud> hud;
    std::vector<Zone> zones;
    std::vector<Contact> contacts;
    std::vector<Role> roles;
    std::vector<SceneryType> scenery;
};

// Position of the item called `name`, if any.
template <class T>
std::optional<std::uint32_t> find_named(const std::vector<T> &items,
                                        std::string_view name) {
    for (std::uint32_t i = 0; i < items.size(); ++i) {
        if (items[i].name == name) {
            return i;
        }
    }
    return std::nullopt;
}

} // namespace forgeexten::content
