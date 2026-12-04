#pragma once

#include "content/content.hpp"
#include "ecs/world.hpp"
#include "runtime/scenery.hpp"

#include <spdlog/fmt/fmt.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace forgeexten::runtime {

constexpr unsigned ticks_per_second = 60;
constexpr float fixed_step_seconds =
    1.0f / static_cast<float>(ticks_per_second);

// How long the world had run when a tick started, for people to read.
struct WorldTime {
    std::uint64_t minutes;
    unsigned seconds;
};

constexpr WorldTime world_time(std::uint64_t tick) {
    const std::uint64_t seconds = tick / ticks_per_second;
    return {seconds / 60, static_cast<unsigned>(seconds % 60)};
}

// The most steps a late world runs back to back before giving up on the rest.
constexpr int max_late_steps = 15;

// When the next step is due, given when the last one was and the time now.
std::chrono::steady_clock::time_point
next_step(std::chrono::steady_clock::time_point last,
          std::chrono::steady_clock::time_point now);

struct SentEvent {
    std::optional<ecs::Entity> target; // none: every entity
    content::EventId event;
};

// What something that shows the world needs to know about an entity.
struct EntityView {
    ecs::Entity entity;
    std::uint32_t type;  // index into content().entities
    std::uint32_t state; // of its machine; 0 without one
    std::optional<std::array<float, 3>> position; // its engine:position
};

struct EmittedEvent {
    ecs::Entity entity;
    content::EventId event;
    std::uint32_t type = 0; // index into content().entities
    // the fields of the event's message, read before the entity could go
    std::array<float, content::max_message_fields> fields = {};
};

// An entity in a state that has something to say about itself.
struct Doing {
    ecs::Entity entity;
    std::uint32_t activity; // index into content().activities
    std::uint32_t type;     // index into content().entities
};

// Appends to `out` the date of a tick: years and days counted from 1, and the
// hour as a 24th of a day.
void write_date(const content::Calendar &calendar, std::uint64_t tick,
                fmt::memory_buffer &out);

// A running game. Knows nothing about any particular kind of game.
//
// Entities act through their machines and tell the world by emitting events.
// The world answers through its rules within the same tick, and each event
// reaches them once a tick: a repeat waits for the next. The world has no end:
// it only counts its steps.
class Game {
  public:
    Game(content::Content content, std::uint32_t capacity);

    // Creates an entity from content().entities[type], in the initial state of
    // its machine.
    ecs::Entity spawn(std::size_t type);

    // Adds content().scenes[scene] to the world: its entities now, and its
    // events at their ticks, counted from now().
    void load(std::size_t scene);

    // How many ticks have run.
    std::uint64_t now() const { return now_; }

    // An event from outside the game. The target, or every entity when there is
    // none, reacts at once; rules for the event act on the next tick() call.
    void send(content::EventId event,
              std::optional<ecs::Entity> target = std::nullopt);

    // The entity a player controls: the first, by index, of the type that the
    // game's controls name. None without controls or without such an entity.
    std::optional<ecs::Entity> controlled();

    // The entity the hud is about: the first, by index, of its type.
    std::optional<ecs::Entity> hud_entity();

    // Where the window's camera looks: the position of the first entity, by
    // index, of the type that the camera follows. None without a camera or
    // without such an entity.
    std::optional<std::array<float, 3>> camera_target();

    // A key went down or up: sends the event that the controls give it to the
    // controlled entity, as send() does. False when nothing was sent.
    bool press(content::Key key, bool down);
    // The same for an entity that is not the first of its type, as a server has
    // one for each player. The entity must be of the type of the controls.
    bool press(content::Key key, bool down, ecs::Entity target);

    // The game as bytes, to be put back by restore() on a game made from the
    // same content: the world, the tick, and what waits for the next tick.
    // Between ticks only. What the last tick told (emitted, doing) is not kept.
    std::vector<std::uint8_t> save();

    // Puts a saved game in this one, which must be new: no entity made, no tick
    // run. The text says what is wrong with `bytes` (another game, damaged,
    // cut), and then the game must be thrown away, since it may be half done.
    // Entities are as they were, with the same ids and generations. Messages
    // that were being told are not.
    std::expected<void, std::string>
    restore(std::span<const std::uint8_t> bytes);

    // One entity as bytes, to be made again, in this game or in another one of
    // the same content, by import_entity(): its type, the values of its
    // components and its state. Its id is not kept, and neither are the events
    // it was waiting for.
    std::vector<std::uint8_t> export_entity(ecs::Entity entity);

    // Makes an entity from export_entity() bytes, as spawn() would, with a new
    // id and generation (engine:self is set again) and the state and values it
    // had. Nothing is emitted for the state it is put in. The text says what is
    // wrong with `bytes`, and then nothing was made.
    std::expected<ecs::Entity, std::string>
    import_entity(std::span<const std::uint8_t> bytes);

    // Advances one fixed step: sends the scene events that are due, answers the
    // events that wait, runs the current states, answers what they emitted,
    // runs the systems, and last creates and destroys entities.
    void tick();

    // Appends to `out` the message of an emitted event. False when the event
    // has none, and then `out` is left alone.
    bool describe(const EmittedEvent &event, fmt::memory_buffer &out) const;

    // Replaces `out` with what the entities are doing now, machine by machine,
    // leaving out those whose event the last tick already told, unless `all`.
    // Allocates only if `out` lacks room for world().capacity() entities.
    void doing(std::vector<Doing> &out, bool all = false);

    // Appends to `out` the sentence of an activity, with the values of now.
    void describe(const Doing &doing, fmt::memory_buffer &out);

    // Appends to `out` a sentence about a living entity of the given type,
    // which the sentence must have been linked for, with the values of now.
    void describe(const content::Sentence &sentence, ecs::Entity entity,
                  std::uint32_t type, fmt::memory_buffer &out);

    // The name of the entity's current state, if it has a machine.
    std::optional<std::string_view> state(ecs::Entity entity);

    // Replaces `out` with every entity. Allocates only if `out` lacks room for
    // world().capacity() entities.
    void snapshot(std::vector<EntityView> &out);

    // What happened during the last tick.
    const std::vector<SentEvent> &sent() const { return sent_; } // by scenes
    const std::vector<ecs::Entity> &spawned() const { return spawned_; }
    const std::vector<ecs::Entity> &destroyed() const { return destroyed_; }

    // The name a scene gave the entity, or its type's. Still valid for the
    // entities in destroyed() until the next tick.
    std::string_view name(ecs::Entity entity) const;
    // Whether name() came from a scene, and so tells this entity apart.
    bool named(ecs::Entity entity) const;

    ecs::World &world() { return world_; }
    const content::Content &content() const { return content_; }

    // Two bodies that touched in the last tick, for a contact of the content.
    struct Touch {
        content::EventId event;
        ecs::Entity a, b; // a has the type that the contact names first
    };
    const std::vector<Touch> &touches() const { return touches_; }

    // The layers of scenery of the scenes that entered the world (ADR 0043).
    const std::vector<Scenery> &scenery() const { return scenery_; }

    // What entities emitted during the last tick, including in reaction to
    // events sent before it. Each entity lists an event once.
    const std::vector<EmittedEvent> &emitted() const { return emitted_; }

  private:
    // Hidden components, numbered after those of the content: one holding the
    // state of each machine, then one tag per entity type.
    ecs::ComponentId state_component(std::size_t machine) const;
    ecs::ComponentId type_component(std::size_t type) const;

    void deliver(std::size_t machine, ecs::Entity entity,
                 content::EventId event, std::optional<float> value,
                 std::optional<float> value2 = std::nullopt);
    // Puts the entity in the state, and on through the conditions that hold.
    void enter(std::size_t machine, ecs::Entity entity, content::StateId state);
    // Emits the event of a state just entered.
    void announce(ecs::Entity entity, const content::State &state);
    // Calls deliver on every entity that has all of `required`.
    void broadcast(std::size_t machine, content::EventId event,
                   std::span<const ecs::ComponentId> required,
                   std::optional<float> value,
                   std::optional<float> value2 = std::nullopt);
    // Of the values an event carries in one tick, the largest stays, with the
    // second number of the entity that carried it.
    void queue(content::EventId event, std::optional<float> value,
               std::optional<float> value2 = std::nullopt);
    const content::Message *message(content::EventId event) const;
    void apply_rules(content::EventId event);
    // Applies the rules to every pending event, and to those that come of it.
    void answer_events();
    void reserve_buffers();

    // An event that an entity emitted, for the rules that reach that entity or
    // the one it names. Each entity emits an event once a tick to them: a
    // repeat waits for the next tick, and a third is lost.
    struct Emission {
        content::EventId event;
        ecs::Entity entity;
        std::optional<float> value;
        std::optional<float> value2; // the generation that goes with an id
    };
    // A creation asked for by a rule, at the position of `at` if there is one.
    struct Spawn {
        std::size_t type;
        std::optional<ecs::Entity> at;
    };
    // Delivers the event to the entity, as Game::send does to a target.
    void reach(ecs::Entity entity, content::EventId event,
               std::optional<float> value,
               std::optional<float> value2 = std::nullopt);
    // Applies the rules that act once for each entity that emits the event.
    void apply_instanced(Emission emission);
    // Pushes solid bodies apart and tells the content which bodies touch.
    void resolve_bodies();
    // The parts of resolve_bodies(): see ADR 0044.
    struct Body;
    using Ranges = std::array<std::pair<std::uint32_t, std::uint32_t>, 9>;
    float collect_bodies(bool &fixed_changed);
    void fill_grid(const std::vector<Body> &bodies, float cell,
                   std::vector<std::uint32_t> &start,
                   std::vector<std::uint32_t> &items) const;
    std::size_t cells_around(const Body &body, float cell,
                             const std::vector<std::uint32_t> &start,
                             Ranges &ranges) const;
    void tell_touch(const Body &one, const Body &other,
                    std::vector<Touch> &out) const;
    void find_fixed_touches(float cell);
    // Pushes the moving bodies out of the scenery, and picks the pieces that
    // turn into entities because of what touched them.
    void meet_scenery();
    // Adds the layers of a scene.
    void lay(std::size_t scene);

    content::Content content_;
    ecs::World world_;
    // per machine: its state component, then its `with`
    std::vector<std::vector<ecs::ComponentId>> required_;
    // events for the rules, without repeats: those of this tick, answered up to
    // answered_, and those that repeated and wait for the next
    std::vector<content::EventId> pending_, deferred_;
    std::size_t answered_ = 0;
    std::vector<std::uint8_t> queued_; // per event: where it is, as flags
    // per event: whether a rule acts once for each entity that emits it
    std::vector<char> instanced_rule_;
    std::size_t instanced_kinds_ = 0;
    std::vector<Emission> instanced_, instanced_next_;
    std::size_t instanced_answered_ = 0;
    std::vector<char> reached_; // per entity and event: where it is, as flags
    std::optional<ecs::ComponentId> self_; // engine:self, if used
    // per event: what it carries to the rules, in pending_ and in deferred_
    std::vector<std::optional<float>> carried_, carrying_;
    // the second number, of the entity that carried the first
    std::vector<std::optional<float>> carried2_, carrying2_;
    std::vector<std::optional<std::uint32_t>> message_of_; // per event
    // per machine, per state
    std::vector<std::vector<std::optional<std::uint32_t>>> activity_of_;
    std::vector<char> told_; // per entity index, used by doing()
    // Appends `sentence`, with its fields read through `value(i, ref)`.
    template <class Value>
    void write(const content::Sentence &sentence, std::uint32_t type,
               Value value, fmt::memory_buffer &out) const;
    std::vector<EmittedEvent> emitted_, emitting_;
    std::vector<char> logged_; // per entity and event: already in emitting_
    std::size_t emit_kinds_ = 0;

    struct Name {
        std::string_view text; // into content_
        bool from_scene;
        std::uint32_t type = 0;
    };
    struct Due {
        std::uint64_t tick;
        SentEvent event;
    };

    std::optional<ecs::ComponentId> position_; // engine:position, if used
    std::optional<ecs::ComponentId> body_;     // engine:body, if used
    struct Body {
        ecs::Entity entity;
        float x, z, radius;
        bool solid, fixed;
        std::uint32_t type;
    };
    // those that move, made again each tick, and the fixed ones, which keep
    // their grid until one of them changes
    std::vector<Body> bodies_, fixed_;
    // the bucket of the cell of each body, sorted: where each bucket starts in
    // cell_items_, which holds positions in bodies_
    std::vector<std::uint32_t> cell_start_, cell_items_;
    // the same for fixed_, with cells of fixed_cell_ meters: 0 to make it again
    std::vector<std::uint32_t> fixed_start_, fixed_items_;
    float fixed_cell_ = 0.0f;
    std::uint32_t cell_mask_ = 0;
    std::vector<Touch> touches_;
    std::vector<Touch> fixed_touches_; // of two fixed bodies, told each tick
    std::vector<char> in_contact_;     // per type: some contact names it
    std::vector<Scenery> scenery_;
    // a piece that turns into an entity at the end of the tick
    struct Piece {
        std::uint32_t layer, cell; // layer: index into scenery_
    };
    std::vector<Piece> sprouting_;
    // per entity index: the piece it came from, while the generation matches
    struct Origin {
        std::uint32_t generation = 0;
        Piece piece{no_layer, 0};
    };
    static constexpr std::uint32_t no_layer = 0xffffffffu;
    std::vector<Origin> origin_;
    // per type of scenery, per type of entity: touching turns the piece
    std::vector<std::vector<char>> turns_;
    std::uint64_t now_ = 0;
    std::vector<Name> names_;  // per entity index
    std::vector<char> loaded_; // per scene: has entered the world before
    std::vector<Due> due_;     // scene events still to be sent
    std::vector<SentEvent> sent_;
    // what rules and states asked for, applied at the end of the tick
    std::vector<Spawn> spawns_;
    std::vector<std::size_t> scenes_;
    std::vector<ecs::Entity> doomed_, spawned_, destroyed_;
};

} // namespace forgeexten::runtime
