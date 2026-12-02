#include "runtime/game.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace forgeexten::runtime {

namespace {

// where an event is in a tick
constexpr std::uint8_t is_pending = 1;  // in pending_, not answered yet
constexpr std::uint8_t is_answered = 2; // the rules have had it
constexpr std::uint8_t is_deferred = 4; // in deferred_

// A generation as engine:self holds it: exact in a float.
constexpr std::uint32_t generation_mask = 0xffffff;

// What the loops over bodies may do in one tick, for each body that exists.
constexpr std::size_t max_touches_per_body = 8;
constexpr std::uint64_t max_checks_per_body = 64;

// where an entity's emission of an event is, in reached_
constexpr char reached_now = 1;  // in instanced_
constexpr char reached_next = 2; // in instanced_next_

std::vector<std::size_t> field_counts(const content::Content &content) {
    std::vector<std::size_t> counts;
    for (const content::ComponentType &type : content.components) {
        counts.push_back(type.fields.size());
    }
    counts.insert(counts.end(), content.machines.size(), 1); // states
    counts.insert(counts.end(), content.entities.size(), 0); // type tags
    return counts;
}

float &at(ecs::World &world, ecs::Entity entity, content::FieldRef ref) {
    return world.value(entity, ref.component, ref.field);
}

// True once `value` has reached `to`.
bool apply(ecs::World &world, ecs::Entity entity,
           const content::MoveBehavior &move) {
    const float target = at(world, entity, move.to);
    float &value = at(world, entity, move.value);
    const float remaining = target - value;
    const float step =
        std::max(at(world, entity, move.speed), 0.0f) * fixed_step_seconds;
    if (std::abs(remaining) > step) {
        value += std::copysign(step, remaining);
        return false;
    }
    value = target;
    return true;
}

// Set and add are finished the moment they are applied.
bool apply(ecs::World &world, ecs::Entity entity,
           const content::SetBehavior &set) {
    at(world, entity, set.value) = at(world, entity, set.to);
    return true;
}

bool apply(ecs::World &world, ecs::Entity entity,
           const content::AddBehavior &add) {
    at(world, entity, add.value) += at(world, entity, add.by);
    return true;
}

// Step goes on for as long as it runs: it is never done.
bool apply(ecs::World &world, ecs::Entity entity,
           const content::StepBehavior &step) {
    at(world, entity, step.value) += at(world, entity, step.by) *
                                     at(world, entity, step.speed) *
                                     fixed_step_seconds;
    return false;
}

bool holds(ecs::World &world, ecs::Entity entity,
           const content::Condition &condition) {
    const float value = at(world, entity, condition.value);
    const float bound = at(world, entity, condition.bound);
    return condition.at_least ? value >= bound : value <= bound;
}

} // namespace

std::chrono::steady_clock::time_point
next_step(std::chrono::steady_clock::time_point last,
          std::chrono::steady_clock::time_point now) {
    const auto step =
        std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<float>(fixed_step_seconds));
    const auto next = last + step;
    return now - next > step * max_late_steps ? now : next;
}

void write_date(const content::Calendar &calendar, std::uint64_t tick,
                fmt::memory_buffer &out) {
    const std::uint64_t days = tick / calendar.ticks_per_day;
    const std::uint64_t year = days / calendar.days_per_year + 1;
    const std::uint64_t day = days % calendar.days_per_year + 1;
    const std::uint64_t hour =
        tick % calendar.ticks_per_day * 24 / calendar.ticks_per_day;
    const auto text = [&](std::string_view part) {
        out.append(part.data(), part.data() + part.size());
    };
    for (std::size_t i = 0; i < calendar.parts.size(); ++i) {
        text(calendar.texts[i]);
        switch (calendar.parts[i]) {
        case content::Calendar::Part::year:
            fmt::format_to(std::back_inserter(out), "{}", year);
            break;
        case content::Calendar::Part::day:
            fmt::format_to(std::back_inserter(out), "{}", day);
            break;
        case content::Calendar::Part::hour:
            fmt::format_to(std::back_inserter(out), "{:02}", hour);
            break;
        }
    }
    text(calendar.texts.back());
}

Game::Game(content::Content content, std::uint32_t capacity)
    : content_(std::move(content)), world_(field_counts(content_), capacity),
      queued_(content_.events.size()), carried_(content_.events.size()),
      carrying_(content_.events.size()), carried2_(content_.events.size()),
      carrying2_(content_.events.size()), message_of_(content_.events.size()) {
    for (std::uint32_t i = 0; i < content_.messages.size(); ++i) {
        message_of_[content_.messages[i].event] = i;
    }
    for (const content::Machine &machine : content_.machines) {
        activity_of_.emplace_back(machine.states.size());
    }
    for (std::uint32_t i = 0; i < content_.activities.size(); ++i) {
        const content::Activity &activity = content_.activities[i];
        activity_of_[activity.machine][activity.state] = i;
    }
    std::vector<char> emits(content_.events.size());
    for (std::size_t m = 0; m < content_.machines.size(); ++m) {
        const content::Machine &machine = content_.machines[m];
        std::vector<ecs::ComponentId> &required = required_.emplace_back();
        required.push_back(state_component(m));
        required.insert(required.end(), machine.with.begin(),
                        machine.with.end());
        for (const content::State &state : machine.states) {
            if (state.emit) {
                emits[*state.emit] = 1;
            }
        }
    }
    emit_kinds_ = static_cast<std::size_t>(std::ranges::count(emits, 1));
    position_ =
        content::find_named(content_.components, content::position_component);
    self_ = content::find_named(content_.components, content::self_component);
    body_ = content::find_named(content_.components, content::body_component);
    instanced_rule_.assign(content_.events.size(), 0);
    for (const content::Rule &rule : content_.rules) {
        const auto *send = std::get_if<content::SendAction>(&rule.action);
        const auto *spawn = std::get_if<content::SpawnAction>(&rule.action);
        if ((send != nullptr && send->reach != content::Reach::type) ||
            (spawn != nullptr && spawn->at_emitter)) {
            instanced_rule_[rule.on] = 1;
        }
    }
    instanced_kinds_ =
        static_cast<std::size_t>(std::ranges::count(instanced_rule_, 1));
    std::size_t scene_events = 0;
    for (const content::Scene &scene : content_.scenes) {
        scene_events += scene.events.size();
    }
    due_.reserve(scene_events);
    sent_.reserve(scene_events);
    loaded_.resize(content_.scenes.size());
    scenes_.reserve(content_.rules.size());
    pending_.reserve(content_.events.size());
    deferred_.reserve(content_.events.size());
    reserve_buffers();
}

// An entity lists each event it emits once.
void Game::reserve_buffers() {
    emitted_.reserve(emit_kinds_ * world_.capacity());
    emitting_.reserve(emit_kinds_ * world_.capacity());
    logged_.resize(content_.events.size() * world_.capacity());
    reached_.resize(content_.events.size() * world_.capacity());
    instanced_.reserve(instanced_kinds_ * world_.capacity());
    instanced_next_.reserve(instanced_kinds_ * world_.capacity());
    spawns_.reserve(content_.rules.size() +
                    instanced_kinds_ * world_.capacity());
    if (body_) {
        const std::uint32_t capacity = world_.capacity();
        bodies_.reserve(capacity);
        cell_items_.resize(capacity);
        std::uint32_t table = 1;
        while (table < 2 * capacity) {
            table *= 2;
        }
        cell_start_.resize(std::size_t{table} + 1);
        cell_mask_ = table - 1;
        touches_.reserve(std::size_t{max_touches_per_body} * capacity);
    }
    names_.resize(world_.capacity());
    told_.resize(world_.capacity());
    doomed_.reserve(world_.capacity());
    destroyed_.reserve(world_.capacity());
    spawned_.reserve(world_.capacity());
}

ecs::ComponentId Game::state_component(std::size_t machine) const {
    return static_cast<ecs::ComponentId>(content_.components.size() + machine);
}

ecs::ComponentId Game::type_component(std::size_t type) const {
    return state_component(content_.machines.size() + type);
}

ecs::Entity Game::spawn(std::size_t type) {
    VERIFY(type < content_.entities.size());
    const content::EntityType &entity_type = content_.entities[type];
    const ecs::Entity entity = world_.create();
    reserve_buffers(); // the world may have grown
    names_[entity.index] = {entity_type.name, false,
                            static_cast<std::uint32_t>(type)};
    for (const content::ComponentValues &entry : entity_type.components) {
        VERIFY(world_.add(entity, entry.component, entry.values));
    }
    VERIFY(world_.add(entity, type_component(type), {}));
    if (self_ && world_.has(entity, *self_)) {
        world_.value(entity, *self_, 0) = static_cast<float>(entity.index);
        world_.value(entity, *self_, 1) =
            static_cast<float>(entity.generation & generation_mask);
    }
    if (entity_type.machine) {
        const float initial =
            static_cast<float>(content_.machines[*entity_type.machine].initial);
        VERIFY(world_.add(entity, state_component(*entity_type.machine),
                          {&initial, 1}));
    }
    return entity;
}

// Scene content counts as entity creation: it may grow the buffers.
void Game::load(std::size_t scene) {
    VERIFY(scene < content_.scenes.size());
    const content::Scene &source = content_.scenes[scene];
    // a scene that enters again would repeat its names
    const bool first = loaded_[scene] == 0;
    loaded_[scene] = 1;
    std::vector<ecs::Entity> entities;
    entities.reserve(source.entities.size());
    for (const content::SceneEntity &entry : source.entities) {
        entities.push_back(spawn(entry.type));
        for (const content::FieldValue &value : entry.values) {
            at(world_, entities.back(), value.field) = value.value;
        }
        if (first) {
            Name &name = names_[entities.back().index];
            name.text = entry.name;
            name.from_scene = true;
        }
        spawned_.push_back(entities.back());
    }
    for (const content::SceneEvent &event : source.events) {
        std::optional<ecs::Entity> target;
        if (event.target) {
            target = entities[*event.target];
        }
        due_.push_back({now_ + event.tick, {target, event.event}});
    }
    sent_.reserve(due_.size());
}

std::string_view Game::name(ecs::Entity entity) const {
    VERIFY(entity.index < names_.size());
    return names_[entity.index].text;
}

bool Game::named(ecs::Entity entity) const {
    VERIFY(entity.index < names_.size());
    return names_[entity.index].from_scene;
}

std::optional<std::string_view> Game::state(ecs::Entity entity) {
    for (std::size_t m = 0; m < content_.machines.size(); ++m) {
        if (world_.has(entity, state_component(m))) {
            const auto id = static_cast<content::StateId>(
                world_.value(entity, state_component(m), 0));
            return content_.machines[m].states[id].name;
        }
    }
    return std::nullopt;
}

void Game::snapshot(std::vector<EntityView> &out) {
    out.clear();
    for (std::size_t type = 0; type < content_.entities.size(); ++type) {
        const ecs::ComponentId required[] = {type_component(type)};
        const auto machine = content_.entities[type].machine;
        world_.each(required, {}, [&](ecs::Entity entity) {
            std::uint32_t state = 0;
            if (machine && world_.has(entity, state_component(*machine))) {
                state = static_cast<std::uint32_t>(
                    world_.value(entity, state_component(*machine), 0));
            }
            std::optional<std::array<float, 3>> position;
            if (position_ && world_.has(entity, *position_)) {
                // fields are x, y, z
                position = {world_.value(entity, *position_, 0),
                            world_.value(entity, *position_, 1),
                            world_.value(entity, *position_, 2)};
            }
            out.push_back(
                {entity, static_cast<std::uint32_t>(type), state, position});
        });
    }
}

const content::Message *Game::message(content::EventId event) const {
    const auto index = message_of_[event];
    return index ? &content_.messages[*index] : nullptr;
}

template <class Value>
void Game::write(const content::Sentence &sentence, std::uint32_t type,
                 Value value_of, fmt::memory_buffer &out) const {
    const auto text = [&](std::string_view part) {
        out.append(part.data(), part.data() + part.size());
    };
    const std::vector<content::FieldRef> &refs = sentence.refs[type];
    for (std::size_t i = 0; i < refs.size(); ++i) {
        text(sentence.texts[i]);
        const content::Field &field =
            content_.components[refs[i].component].fields[refs[i].field];
        const float value = value_of(i, refs[i]);
        if (field.type == content::FieldType::text) {
            text(content_.texts[static_cast<std::size_t>(value)]);
        } else if (field.type == content::FieldType::boolean) {
            text(value != 0.0f ? "true" : "false");
        } else {
            // whole numbers: an age of 47.9 is 47
            const float shown =
                sentence.percent[i] != 0 ? value * 100.0f : value;
            fmt::format_to(std::back_inserter(out), "{:.0f}",
                           std::trunc(shown));
        }
    }
    text(sentence.texts.back());
}

bool Game::describe(const EmittedEvent &event, fmt::memory_buffer &out) const {
    const content::Message *found = message(event.event);
    if (found == nullptr) {
        return false;
    }
    // read when it was emitted
    write(
        *found, event.type,
        [&](std::size_t i, content::FieldRef) { return event.fields[i]; }, out);
    return true;
}

void Game::describe(const Doing &doing, fmt::memory_buffer &out) {
    VERIFY(doing.activity < content_.activities.size());
    describe(content_.activities[doing.activity], doing.entity, doing.type,
             out);
}

void Game::describe(const content::Sentence &sentence, ecs::Entity entity,
                    std::uint32_t type, fmt::memory_buffer &out) {
    write(
        sentence, type,
        [&](std::size_t, content::FieldRef ref) {
            return at(world_, entity, ref);
        },
        out);
}

void Game::doing(std::vector<Doing> &out, bool all) {
    out.clear();
    std::ranges::fill(told_, 0);
    for (const EmittedEvent &event : emitted_) {
        const content::Message *found = message(event.event);
        // an empty line hides the event, so it tells nothing
        if (found != nullptr &&
            (!found->fields.empty() || !found->texts.front().empty())) {
            told_[event.entity.index] = 1;
        }
    }
    for (std::size_t m = 0; m < content_.machines.size(); ++m) {
        world_.each(required_[m], {}, [&](ecs::Entity entity) {
            const auto state = static_cast<std::size_t>(
                world_.value(entity, state_component(m), 0));
            const auto activity = activity_of_[m][state];
            if (activity && (all || told_[entity.index] == 0)) {
                out.push_back({entity, *activity, names_[entity.index].type});
            }
        });
    }
}

void Game::queue(content::EventId event, std::optional<float> value,
                 std::optional<float> value2) {
    const bool repeated = (queued_[event] & is_answered) != 0;
    std::optional<float> &carried =
        repeated ? carrying_[event] : carried_[event];
    if (value && (!carried || *value > *carried)) {
        carried = value;
        (repeated ? carrying2_[event] : carried2_[event]) = value2;
    }
    const std::uint8_t flag = repeated ? is_deferred : is_pending;
    if ((queued_[event] & flag) == 0) {
        queued_[event] |= flag;
        (repeated ? deferred_ : pending_).push_back(event);
    }
}

void Game::enter(std::size_t machine, ecs::Entity entity,
                 content::StateId state) {
    const std::vector<content::State> &states =
        content_.machines[machine].states;
    // conditions that already hold are followed at once, through at most as
    // many states as the machine has
    for (std::size_t visited = 0; visited < states.size(); ++visited) {
        world_.value(entity, state_component(machine), 0) =
            static_cast<float>(state);
        const content::State &entered = states[state];
        if (entered.destroy) {
            doomed_.push_back(entity); // has no conditions
        }
        if (entered.emit) {
            announce(entity, entered);
        }
        const content::Condition *met = first_met(entity, entered);
        if (met == nullptr) {
            return;
        }
        state = met->target;
    }
}

const content::Condition *Game::first_met(ecs::Entity entity,
                                          const content::State &state) {
    for (const content::Condition &condition : state.when) {
        if (holds(world_, entity, condition)) {
            return &condition;
        }
    }
    return nullptr;
}

void Game::announce(ecs::Entity entity, const content::State &state) {
    const content::EventId emit = *state.emit;
    std::optional<float> value;
    std::optional<float> value2;
    if (state.carry) {
        value = at(world_, entity, *state.carry);
    }
    if (state.carry2) {
        value2 = at(world_, entity, *state.carry2);
    }
    queue(emit, value, value2);
    if (instanced_rule_[emit] != 0) {
        char &flags =
            reached_[entity.index * content_.events.size() + std::size_t{emit}];
        if ((flags & reached_now) == 0) {
            flags = static_cast<char>(flags | reached_now);
            instanced_.push_back({emit, entity, value, value2});
        } else if ((flags & reached_next) == 0) {
            flags = static_cast<char>(flags | reached_next);
            instanced_next_.push_back({emit, entity, value, value2});
        }
    }
    char &logged =
        logged_[entity.index * content_.events.size() + std::size_t{emit}];
    if (logged == 0) {
        logged = 1;
        EmittedEvent event{entity, emit, names_[entity.index].type};
        if (const content::Message *found = message(emit)) {
            const std::vector<content::FieldRef> &refs =
                found->refs[event.type];
            for (std::size_t i = 0; i < refs.size(); ++i) {
                event.fields[i] = at(world_, entity, refs[i]);
            }
        }
        emitting_.push_back(event);
    }
}

// At most one transition for the event, then the conditions that hold.
void Game::deliver(std::size_t machine, ecs::Entity entity,
                   content::EventId event, std::optional<float> value,
                   std::optional<float> value2) {
    const auto current = static_cast<content::StateId>(
        world_.value(entity, state_component(machine), 0));
    for (const content::Transition &transition :
         content_.machines[machine].states[current].transitions) {
        if (transition.on == event) {
            if (transition.store && value) {
                at(world_, entity, *transition.store) = *value;
            }
            if (transition.store2 && value2) {
                at(world_, entity, *transition.store2) = *value2;
            }
            enter(machine, entity, transition.target);
            return;
        }
    }
}

void Game::broadcast(std::size_t machine, content::EventId event,
                     std::span<const ecs::ComponentId> required,
                     std::optional<float> value, std::optional<float> value2) {
    world_.each(required, {}, [&](ecs::Entity entity) {
        deliver(machine, entity, event, value, value2);
    });
}

std::optional<ecs::Entity> Game::controlled() {
    if (!content_.controls) {
        return std::nullopt;
    }
    std::optional<ecs::Entity> first;
    const ecs::ComponentId required[] = {
        type_component(content_.controls->entity)};
    world_.each(required, {}, [&](ecs::Entity entity) {
        if (!first || entity.index < first->index) {
            first = entity;
        }
    });
    return first;
}

std::optional<ecs::Entity> Game::hud_entity() {
    if (!content_.hud) {
        return std::nullopt;
    }
    std::optional<ecs::Entity> first;
    const ecs::ComponentId required[] = {type_component(content_.hud->entity)};
    world_.each(required, {}, [&](ecs::Entity entity) {
        if (!first || entity.index < first->index) {
            first = entity;
        }
    });
    return first;
}

std::optional<std::array<float, 3>> Game::camera_target() {
    if (!content_.camera || !position_) {
        return std::nullopt;
    }
    std::optional<ecs::Entity> first;
    const ecs::ComponentId required[] = {
        type_component(content_.camera->follow), *position_};
    world_.each(required, {}, [&](ecs::Entity entity) {
        if (!first || entity.index < first->index) {
            first = entity;
        }
    });
    if (!first) {
        return std::nullopt;
    }
    return std::array<float, 3>{world_.value(*first, *position_, 0),
                                world_.value(*first, *position_, 1),
                                world_.value(*first, *position_, 2)};
}

bool Game::press(content::Key key, bool down) {
    const std::optional<ecs::Entity> target = controlled();
    return target && press(key, down, *target);
}

bool Game::press(content::Key key, bool down, ecs::Entity target) {
    if (!content_.controls ||
        !world_.has(target, type_component(content_.controls->entity))) {
        return false;
    }
    for (const auto &[bound, events] : content_.controls->keys) {
        if (bound != key) {
            continue;
        }
        const std::optional<content::EventId> event =
            down ? events.down : events.up;
        if (!event) {
            return false;
        }
        send(*event, target);
        return true;
    }
    return false;
}

void Game::send(content::EventId event, std::optional<ecs::Entity> target) {
    VERIFY(event < content_.events.size());
    for (std::size_t m = 0; m < content_.machines.size(); ++m) {
        if (!target) {
            broadcast(m, event, required_[m], std::nullopt);
        } else if (world_.matches(*target, required_[m], {})) {
            deliver(m, *target, event, std::nullopt);
        }
    }
    queue(event, std::nullopt);
}

bool Game::run(const content::Behavior &behavior, ecs::Entity entity) {
    return std::visit(
        [this, entity](const auto &kind) {
            return apply(world_, entity, kind);
        },
        behavior);
}

void Game::apply_rules(content::EventId event) {
    for (const content::Rule &rule : content_.rules) {
        if (rule.on != event) {
            continue;
        }
        if (const auto *send = std::get_if<content::SendAction>(&rule.action)) {
            if (send->reach != content::Reach::type) {
                continue; // acts once for each emitter
            }
            spdlog::debug("rule {} sends {}", rule.name,
                          content_.events[send->event]);
            const auto machine = content_.entities[send->to].machine;
            VERIFY(machine.has_value());
            // only the entities of the type, which share the machine
            const ecs::ComponentId required[] = {state_component(*machine),
                                                 type_component(send->to)};
            broadcast(*machine, send->event, required, carried_[event],
                      carried2_[event]);
        } else if (const auto *spawn =
                       std::get_if<content::SpawnAction>(&rule.action)) {
            if (!spawn->at_emitter) {
                spawns_.push_back({spawn->type, std::nullopt});
            }
        } else {
            scenes_.push_back(
                std::get<content::SceneAction>(rule.action).scene);
        }
    }
}

void Game::resolve_bodies() {
    touches_.clear();
    if (!body_ || !position_) {
        return;
    }
    bodies_.clear();
    float widest = 0.0f;
    const ecs::ComponentId required[] = {*body_, *position_};
    world_.each(required, {}, [&](ecs::Entity entity) {
        // fields of engine:body are radius, solid, fixed; of position x, y, z
        const float radius = world_.value(entity, *body_, 0);
        const float x = world_.value(entity, *position_, 0);
        const float z = world_.value(entity, *position_, 2);
        if (std::isfinite(radius) && std::isfinite(x) && std::isfinite(z) &&
            radius > 0.0f && std::abs(x) < 1.0e6f && std::abs(z) < 1.0e6f) {
            bodies_.push_back({entity, x, z, radius,
                               world_.value(entity, *body_, 1) != 0.0f,
                               world_.value(entity, *body_, 2) != 0.0f,
                               names_[entity.index].type});
            widest = std::max(widest, radius);
        }
    });
    if (bodies_.size() < 2) {
        return;
    }
    // bodies that touch are in neighboring cells of this size
    const float cell = 2.0f * widest;
    const auto bucket = [&](float x, float z, int dx, int dz) {
        // a tiny cell must not overflow the cast
        const auto cx = static_cast<std::int32_t>(
                            std::clamp(std::floor(x / cell), -1.0e9f, 1.0e9f)) +
                        dx;
        const auto cz = static_cast<std::int32_t>(
                            std::clamp(std::floor(z / cell), -1.0e9f, 1.0e9f)) +
                        dz;
        return (static_cast<std::uint32_t>(cx) * 73856093u ^
                static_cast<std::uint32_t>(cz) * 19349663u) &
               cell_mask_;
    };
    std::ranges::fill(cell_start_, 0);
    for (const Body &body : bodies_) {
        ++cell_start_[bucket(body.x, body.z, 0, 0) + 1];
    }
    for (std::size_t i = 0; i <= cell_mask_; ++i) {
        cell_start_[i + 1] += cell_start_[i];
    }
    // fills the cells, moving each start to the end of its cell for a while
    for (std::uint32_t i = 0; i < bodies_.size(); ++i) {
        cell_items_[cell_start_[bucket(bodies_[i].x, bodies_[i].z, 0, 0)]++] =
            i;
    }
    for (std::size_t i = cell_mask_ + 1; i > 0; --i) {
        cell_start_[i] = cell_start_[i - 1];
    }
    cell_start_[0] = 0;

    const std::uint64_t max_checks = max_checks_per_body * world_.capacity();
    std::uint64_t checks = 0;
    bool full = false;
    for (std::uint32_t i = 0; i < bodies_.size() && !full; ++i) {
        std::array<std::uint32_t, 9> cells;
        std::size_t count = 0;
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                const std::uint32_t found =
                    bucket(bodies_[i].x, bodies_[i].z, dx, dz);
                // different cells can share a bucket, which is read once
                if (std::find(cells.begin(), cells.begin() + count, found) ==
                    cells.begin() + count) {
                    cells[count++] = found;
                }
            }
        }
        for (std::size_t c = 0; c < count && !full; ++c) {
            // cell_start_[cell] is where it starts, and [cell + 1] where the
            // next one does
            for (std::uint32_t k = cell_start_[cells[c]];
                 k < cell_start_[cells[c] + 1]; ++k) {
                const std::uint32_t j = cell_items_[k];
                if (j <= i) {
                    continue;
                }
                if (++checks > max_checks) {
                    full = true;
                    break;
                }
                Body &one = bodies_[i];
                Body &other = bodies_[j];
                const float dx = one.x - other.x;
                const float dz = one.z - other.z;
                const float reach_sum = one.radius + other.radius;
                const float squared = dx * dx + dz * dz;
                if (!(squared < reach_sum * reach_sum)) {
                    continue;
                }
                for (const content::Contact &contact : content_.contacts) {
                    if (touches_.size() == touches_.capacity()) {
                        break; // a crowd past the limit loses its last touches
                    }
                    if (one.type == contact.a && other.type == contact.b) {
                        touches_.push_back(
                            {contact.event, one.entity, other.entity});
                    } else if (one.type == contact.b &&
                               other.type == contact.a) {
                        touches_.push_back(
                            {contact.event, other.entity, one.entity});
                    }
                }
                if (one.solid && other.solid && !(one.fixed && other.fixed)) {
                    const float distance = std::sqrt(squared);
                    const float overlap = reach_sum - distance;
                    // from the other to this one; any way if they coincide
                    const float nx = distance > 1.0e-6f ? dx / distance : 1.0f;
                    const float nz = distance > 1.0e-6f ? dz / distance : 0.0f;
                    const float mine = one.fixed     ? 0.0f
                                       : other.fixed ? 1.0f
                                                     : 0.5f;
                    one.x += nx * overlap * mine;
                    one.z += nz * overlap * mine;
                    other.x -= nx * overlap * (1.0f - mine);
                    other.z -= nz * overlap * (1.0f - mine);
                    for (const Body *body : {&one, &other}) {
                        world_.value(body->entity, *position_, 0) = body->x;
                        world_.value(body->entity, *position_, 2) = body->z;
                    }
                }
            }
        }
    }
    if (full) {
        spdlog::warn("too many bodies close together");
    }
    // the bodies are told once they have all been moved
    const auto id = [](ecs::Entity entity) {
        return static_cast<float>(entity.index);
    };
    const auto generation = [](ecs::Entity entity) {
        return static_cast<float>(entity.generation & generation_mask);
    };
    for (const Touch &touch : touches_) {
        reach(touch.a, touch.event, id(touch.b), generation(touch.b));
        reach(touch.b, touch.event, id(touch.a), generation(touch.a));
    }
}

void Game::reach(ecs::Entity entity, content::EventId event,
                 std::optional<float> value, std::optional<float> value2) {
    for (std::size_t m = 0; m < content_.machines.size(); ++m) {
        if (world_.matches(entity, required_[m], {})) {
            deliver(m, entity, event, value, value2);
        }
    }
}

void Game::apply_instanced(Emission emission) {
    for (const content::Rule &rule : content_.rules) {
        if (rule.on != emission.event) {
            continue;
        }
        if (const auto *send = std::get_if<content::SendAction>(&rule.action)) {
            if (send->reach == content::Reach::emitter) {
                reach(emission.entity, send->event, emission.value,
                      emission.value2);
            } else if (send->reach == content::Reach::carried &&
                       emission.value && emission.value2) {
                // an id is an index, exact in a float below 2^24, and only
                // the entity of that generation answers to it
                const float id = *emission.value;
                if (id >= 0.0f && id < 16777216.0f) {
                    const auto index = static_cast<std::uint32_t>(id);
                    if (static_cast<float>(index) == id) {
                        const auto target = world_.find(index);
                        if (target && static_cast<float>(target->generation &
                                                         generation_mask) ==
                                          *emission.value2) {
                            reach(*target, send->event, std::nullopt);
                        }
                    }
                }
            }
        } else if (const auto *spawn =
                       std::get_if<content::SpawnAction>(&rule.action)) {
            if (spawn->at_emitter) {
                spawns_.push_back({spawn->type, emission.entity});
            }
        }
    }
}

void Game::answer_events() {
    // an event enters pending_ once a tick, and an entity enters instanced_
    // once a tick for each event, which bounds the loop
    while (answered_ < pending_.size() ||
           instanced_answered_ < instanced_.size()) {
        for (; answered_ < pending_.size(); ++answered_) {
            const content::EventId event = pending_[answered_];
            queued_[event] = static_cast<std::uint8_t>(
                (queued_[event] & is_deferred) | is_answered);
            apply_rules(event);
        }
        for (; instanced_answered_ < instanced_.size(); ++instanced_answered_) {
            apply_instanced(instanced_[instanced_answered_]);
        }
    }
}

void Game::tick() {
    sent_.clear();
    spawned_.clear();
    destroyed_.clear();

    // the scenes: their events that are due
    for (const Due &due : due_) {
        if (due.tick == now_) {
            send(due.event.event, due.event.target);
            sent_.push_back(due.event);
        }
    }
    std::erase_if(due_, [this](const Due &due) { return due.tick <= now_; });

    // the world: rules answer what waited and what came from outside
    answer_events();

    // the entities: what each current state does
    for (std::size_t m = 0; m < content_.machines.size(); ++m) {
        const content::Machine &machine = content_.machines[m];
        world_.each(required_[m], {}, [&](ecs::Entity entity) {
            const auto id = static_cast<content::StateId>(
                world_.value(entity, state_component(m), 0));
            const content::State &state = machine.states[id];
            if (const content::Condition *met = first_met(entity, state)) {
                enter(m, entity, met->target);
                return;
            }
            if (state.run && run(*state.run, entity) && state.done) {
                enter(m, entity, *state.done);
            }
        });
    }

    answer_events();

    for (const content::System &system : content_.systems) {
        world_.each(system.with, system.without,
                    [&](ecs::Entity entity) { run(system.behavior, entity); });
    }

    resolve_bodies();
    answer_events();

    // what was emitted becomes visible; what repeated waits for the next tick
    pending_.swap(deferred_);
    deferred_.clear();
    answered_ = 0;
    for (std::uint8_t &flags : queued_) {
        flags = (flags & is_deferred) != 0 ? is_pending : 0;
    }
    // what an entity emitted again waits for the next tick
    const auto key = [this](const Emission &emission) {
        return emission.entity.index * content_.events.size() + emission.event;
    };
    for (const Emission &emission : instanced_) {
        reached_[key(emission)] = 0;
    }
    instanced_.swap(instanced_next_);
    instanced_next_.clear();
    instanced_answered_ = 0;
    for (const Emission &emission : instanced_) {
        reached_[key(emission)] = reached_now;
    }
    carried_.swap(carrying_);
    std::ranges::fill(carrying_, std::nullopt);
    carried2_.swap(carrying2_);
    std::ranges::fill(carrying2_, std::nullopt);
    emitted_.swap(emitting_);
    emitting_.clear();
    for (const EmittedEvent &event : emitted_) {
        logged_[event.entity.index * content_.events.size() + event.event] = 0;
    }
    ++now_;

    // creation before destruction, so that no index is reused within a tick
    for (const Spawn &request : spawns_) {
        const ecs::Entity entity = spawn(request.type);
        if (request.at && position_ && world_.has(*request.at, *position_) &&
            world_.has(entity, *position_)) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
                world_.value(entity, *position_, axis) =
                    world_.value(*request.at, *position_, axis);
            }
        }
        spawned_.push_back(entity);
    }
    spawns_.clear();
    for (const std::size_t scene : scenes_) {
        load(scene);
    }
    scenes_.clear();
    for (const ecs::Entity entity : doomed_) {
        if (world_.destroy(entity)) { // unless the host already did
            destroyed_.push_back(entity);
        }
    }
    doomed_.clear();
}

} // namespace forgeexten::runtime
