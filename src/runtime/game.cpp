#include "runtime/game.hpp"

#include "flags.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace forgeexten::runtime {

namespace {

// What the loops over bodies may do in one tick, for each body that exists.
constexpr std::size_t max_touches_per_body = 8;
constexpr std::uint64_t max_checks_per_body = 64;

// The grid of bodies (ADR 0039): a row of cells takes consecutive buckets, so
// that the three a body looks at in each row are read in one go.
constexpr std::uint32_t row_stride = 0x9e3779b1u;
constexpr std::uint32_t min_buckets = 64;

// The nine cells around a body must be nine buckets, whatever the size of the
// table, or a pair would be looked at twice.
constexpr bool rows_stay_apart() {
    for (std::uint32_t table = min_buckets; table != 0; table *= 2) {
        for (std::uint32_t rows = 1; rows <= 2; ++rows) {
            const std::uint32_t offset = (rows * row_stride) & (table - 1);
            if (offset <= 2 || offset >= table - 2) {
                return false;
            }
        }
    }
    return true;
}
static_assert(rows_stay_apart());

std::vector<std::size_t> field_counts(const content::Content &content) {
    std::vector<std::size_t> counts;
    for (const content::ComponentType &type : content.components) {
        counts.push_back(type.fields.size());
    }
    counts.insert(counts.end(), content.machines.size(), 1); // states
    counts.insert(counts.end(), content.entities.size(), 0); // type tags
    return counts;
}

// How a behavior reaches the fields of its entity: by looking the entity up on
// each read, or through the rows that each_rows() already found.
struct ByEntity {
    ecs::World &world;
    ecs::Entity entity;
    float &operator()(content::FieldRef ref) const {
        return world.value(entity, ref.component, ref.field);
    }
};
struct ByRows {
    ecs::World &world;
    ecs::Rows rows;
    float &operator()(content::FieldRef ref) const {
        return world.column(ref.component, ref.field)[rows[ref.component]];
    }
};

// True once `value` has reached `to`.
template <class At>
bool apply(const At &at, const content::MoveBehavior &move) {
    const float target = at(move.to);
    float &value = at(move.value);
    const float remaining = target - value;
    const float step = std::max(at(move.speed), 0.0f) * fixed_step_seconds;
    if (std::abs(remaining) > step) {
        value += std::copysign(step, remaining);
        return false;
    }
    value = target;
    return true;
}

// Set and add are finished the moment they are applied.
template <class At> bool apply(const At &at, const content::SetBehavior &set) {
    at(set.value) = at(set.to);
    return true;
}

template <class At> bool apply(const At &at, const content::AddBehavior &add) {
    at(add.value) += at(add.by);
    return true;
}

// Step goes on for as long as it runs: it is never done.
template <class At>
bool apply(const At &at, const content::StepBehavior &step) {
    at(step.value) += at(step.by) * at(step.speed) * fixed_step_seconds;
    return false;
}

// True when the behavior is done.
template <class At> bool run(const At &at, const content::Behavior &behavior) {
    return std::visit([&at](const auto &kind) { return apply(at, kind); },
                      behavior);
}

// The first condition of the state that holds, if any.
template <class At>
const content::Condition *first_met(const At &at, const content::State &state) {
    for (const content::Condition &condition : state.when) {
        const float value = at(condition.value);
        const float bound = at(condition.bound);
        if (condition.at_least ? value >= bound : value <= bound) {
            return &condition;
        }
    }
    return nullptr;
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
    std::size_t layers = 0;
    for (const content::Scene &scene : content_.scenes) {
        layers += scene.scenery.size();
    }
    scenery_.reserve(layers);
    for (const content::SceneryType &type : content_.scenery) {
        std::vector<char> &turns = turns_.emplace_back();
        turns.assign(content_.entities.size(), 0);
        for (const std::size_t by : type.touched_by) {
            turns[by] = 1;
        }
    }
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
        std::uint32_t table = min_buckets;
        while (table < 2 * capacity) {
            table *= 2;
        }
        cell_start_.resize(std::size_t{table} + 1);
        cell_mask_ = table - 1;
        touches_.reserve(std::size_t{max_touches_per_body} * capacity);
        fixed_.reserve(capacity);
        fixed_items_.resize(capacity);
        fixed_start_.resize(std::size_t{table} + 1);
        fixed_cell_ = 0.0f; // the table changed: the grid is made again
        fixed_touches_.reserve(std::size_t{max_touches_per_body} * capacity);
        in_contact_.assign(content_.entities.size(), 0);
        for (const content::Contact &contact : content_.contacts) {
            in_contact_[contact.a] = 1;
            in_contact_[contact.b] = 1;
        }
    }
    if (!content_.scenery.empty()) {
        sprouting_.reserve(world_.capacity());
        origin_.resize(world_.capacity());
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
    if (first) {
        lay(scene); // what stands there already is not laid again
    }
    std::vector<ecs::Entity> entities;
    entities.reserve(source.entities.size());
    for (const content::SceneEntity &entry : source.entities) {
        entities.push_back(spawn(entry.type));
        for (const content::FieldValue &value : entry.values) {
            ByEntity{world_, entities.back()}(value.field) = value.value;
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
            return ByEntity{world_, entity}(ref);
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
        const content::Condition *met =
            first_met(ByEntity{world_, entity}, entered);
        if (met == nullptr) {
            return;
        }
        state = met->target;
    }
}

void Game::announce(ecs::Entity entity, const content::State &state) {
    const content::EventId emit = *state.emit;
    std::optional<float> value;
    std::optional<float> value2;
    if (state.carry) {
        value = ByEntity{world_, entity}(*state.carry);
    }
    if (state.carry2) {
        value2 = ByEntity{world_, entity}(*state.carry2);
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
                event.fields[i] = ByEntity{world_, entity}(refs[i]);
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
                ByEntity{world_, entity}(*transition.store) = *value;
            }
            if (transition.store2 && value2) {
                ByEntity{world_, entity}(*transition.store2) = *value2;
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

// Fills bodies_ with those that move and brings fixed_ up to date, saying
// whether any fixed body came, went or changed. Returns the widest radius.
float Game::collect_bodies(bool &fixed_changed) {
    bodies_.clear();
    float widest = 0.0f;
    std::size_t kept = 0;
    fixed_changed = false;
    const ecs::ComponentId required[] = {*body_, *position_};
    // fields of engine:body are radius, solid, fixed; of position x, y, z
    world_.each_rows(required, {}, [&](ecs::Entity entity, ecs::Rows rows) {
        const std::uint32_t body = rows[*body_];
        const std::uint32_t position = rows[*position_];
        const float radius = world_.column(*body_, 0)[body];
        const float x = world_.column(*position_, 0)[position];
        const float z = world_.column(*position_, 2)[position];
        if (!(std::isfinite(radius) && std::isfinite(x) && std::isfinite(z) &&
              radius > 0.0f && std::abs(x) < 1.0e6f && std::abs(z) < 1.0e6f)) {
            return;
        }
        const Body found{entity,
                         x,
                         z,
                         radius,
                         world_.column(*body_, 1)[body] != 0.0f,
                         world_.column(*body_, 2)[body] != 0.0f,
                         names_[entity.index].type};
        widest = std::max(widest, radius);
        if (!found.fixed) {
            bodies_.push_back(found);
            return;
        }
        // the order is the same while the world does not change
        if (kept == fixed_.size()) {
            fixed_.push_back(found);
            fixed_changed = true;
        } else if (Body &was = fixed_[kept];
                   was.entity != found.entity || was.x != x || was.z != z ||
                   was.radius != radius || was.solid != found.solid ||
                   was.type != found.type) {
            was = found;
            fixed_changed = true;
        }
        ++kept;
    });
    if (kept != fixed_.size()) {
        fixed_.erase(fixed_.begin() + static_cast<std::ptrdiff_t>(kept),
                     fixed_.end());
        fixed_changed = true;
    }
    return widest;
}

namespace {

// a tiny cell must not overflow the cast
std::uint32_t cell_of(float value, float cell) {
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(
        std::clamp(std::floor(value / cell), -1.0e9f, 1.0e9f)));
}

} // namespace

// Puts `bodies` in a grid of cells of `cell` meters: where each bucket starts
// in `items`, which holds positions in `bodies`.
void Game::fill_grid(const std::vector<Body> &bodies, float cell,
                     std::vector<std::uint32_t> &start,
                     std::vector<std::uint32_t> &items) const {
    const auto bucket_of = [&](const Body &body) {
        return (cell_of(body.z, cell) * row_stride + cell_of(body.x, cell)) &
               cell_mask_;
    };
    std::ranges::fill(start, 0);
    for (const Body &body : bodies) {
        ++start[bucket_of(body) + 1];
    }
    for (std::size_t i = 0; i <= cell_mask_; ++i) {
        start[i + 1] += start[i];
    }
    // fills the cells, moving each start to the end of its cell for a while
    for (std::uint32_t i = 0; i < bodies.size(); ++i) {
        items[start[bucket_of(bodies[i])]++] = i;
    }
    for (std::size_t i = cell_mask_ + 1; i > 0; --i) {
        start[i] = start[i - 1];
    }
    start[0] = 0;
}

// The parts of the items of a grid with the cells around this body: one for
// each row of three, or three where the row wraps around the table.
std::size_t Game::cells_around(const Body &body, float cell,
                               const std::vector<std::uint32_t> &start,
                               Ranges &ranges) const {
    std::size_t count = 0;
    const std::uint32_t cx = cell_of(body.x, cell);
    const std::uint32_t cz = cell_of(body.z, cell);
    // unsigned, so that -1 wraps as the cells do
    for (const std::uint32_t dz : {~0u, 0u, 1u}) {
        const std::uint32_t first =
            ((cz + dz) * row_stride + cx - 1) & cell_mask_;
        // start[b] is where bucket b starts, [b + 1] the next one
        if (first + 2 <= cell_mask_) {
            ranges[count++] = {start[first], start[first + 3]};
            continue;
        }
        for (std::uint32_t n = 0; n < 3; ++n) {
            const std::uint32_t at = (first + n) & cell_mask_;
            ranges[count++] = {start[at], start[at + 1]};
        }
    }
    return count;
}

// Appends what the content says of these two touching, while there is room.
void Game::tell_touch(const Body &one, const Body &other,
                      std::vector<Touch> &out) const {
    for (const content::Contact &contact : content_.contacts) {
        if (out.size() == out.capacity()) {
            break; // a crowd past the limit loses its last touches
        }
        if (one.type == contact.a && other.type == contact.b) {
            out.push_back({contact.event, one.entity, other.entity});
        } else if (one.type == contact.b && other.type == contact.a) {
            out.push_back({contact.event, other.entity, one.entity});
        }
    }
}

// Two fixed bodies that overlap stay so: they are looked for only when the grid
// of the fixed is made, and only among the types that some contact names.
void Game::find_fixed_touches(float cell) {
    fixed_touches_.clear();
    const std::uint64_t max_checks = max_checks_per_body * world_.capacity();
    std::uint64_t checks = 0;
    Ranges ranges;
    for (std::uint32_t i = 0; i < fixed_.size(); ++i) {
        const Body &one = fixed_[i];
        if (!in_contact_[one.type]) {
            continue;
        }
        const std::size_t count = cells_around(one, cell, fixed_start_, ranges);
        for (std::size_t c = 0; c < count; ++c) {
            for (std::uint32_t k = ranges[c].first; k < ranges[c].second; ++k) {
                const std::uint32_t j = fixed_items_[k];
                if (j <= i) {
                    continue;
                }
                if (++checks > max_checks) {
                    spdlog::warn("too many fixed bodies close together");
                    return;
                }
                const Body &other = fixed_[j];
                const float dx = one.x - other.x;
                const float dz = one.z - other.z;
                const float reach_sum = one.radius + other.radius;
                if (dx * dx + dz * dz < reach_sum * reach_sum) {
                    tell_touch(one, other, fixed_touches_);
                }
            }
        }
    }
}

void Game::lay(std::size_t scene) {
    const auto layers = content_.scenes[scene].scenery.size();
    for (std::uint32_t i = 0; i < layers; ++i) {
        const content::SceneryLayer &layer = content_.scenes[scene].scenery[i];
        scenery_.emplace_back(content_.scenery[layer.type], layer,
                              static_cast<std::uint32_t>(scene), i);
    }
}

void Game::meet_scenery() {
    // a body looks at no more cells than this, whatever its size
    std::uint64_t checks = max_checks_per_body * world_.capacity();
    for (Body &body : bodies_) {
        for (std::uint32_t l = 0; l < scenery_.size(); ++l) {
            Scenery &layer = scenery_[l];
            const content::SceneryType &type = content_.scenery[layer.type()];
            const float reach_sum = body.radius + type.radius;
            // the first and the last column or row that the body can touch
            const auto span = [&](float from, std::uint32_t count) {
                const float first =
                    std::floor((from - reach_sum) / layer.cell_size());
                const float last =
                    std::floor((from + reach_sum) / layer.cell_size());
                const float top = static_cast<float>(count - 1);
                if (last < 0.0f || first > top) {
                    return std::pair<std::uint32_t, std::uint32_t>{1, 0};
                }
                return std::pair{
                    static_cast<std::uint32_t>(std::max(first, 0.0f)),
                    static_cast<std::uint32_t>(std::min(last, top))};
            };
            const auto [left, right] =
                span(body.x - layer.layer().x, layer.columns());
            const auto [near, far] =
                span(body.z - layer.layer().z, layer.rows());
            for (std::uint32_t row = near; row <= far; ++row) {
                for (std::uint32_t column = left; column <= right; ++column) {
                    if (checks == 0) {
                        spdlog::warn("too much scenery close to the bodies");
                        return;
                    }
                    --checks;
                    const std::uint32_t cell = row * layer.columns() + column;
                    if (!layer.has(cell)) {
                        continue;
                    }
                    const std::array<float, 2> at = layer.position(cell);
                    const float dx = body.x - at[0];
                    const float dz = body.z - at[1];
                    const float squared = dx * dx + dz * dz;
                    if (!(squared < reach_sum * reach_sum)) {
                        continue;
                    }
                    if (turns_[layer.type()][body.type] != 0) {
                        // no push: the entity must find them still touching
                        if (sprouting_.size() < sprouting_.capacity()) {
                            layer.set(cell, false);
                            sprouting_.push_back({l, cell});
                        }
                    } else if (body.solid && type.solid) {
                        const float distance = std::sqrt(squared);
                        const float overlap = reach_sum - distance;
                        const float nx =
                            distance > 1.0e-6f ? dx / distance : 1.0f;
                        const float nz =
                            distance > 1.0e-6f ? dz / distance : 0.0f;
                        body.x += nx * overlap;
                        body.z += nz * overlap;
                        world_.value(body.entity, *position_, 0) = body.x;
                        world_.value(body.entity, *position_, 2) = body.z;
                    }
                }
            }
        }
    }
}

void Game::resolve_bodies() {
    touches_.clear();
    if (!body_ || !position_) {
        return;
    }
    bool fixed_changed = false;
    // bodies that touch are in neighboring cells of this size
    const float cell = 2.0f * collect_bodies(fixed_changed);
    if (bodies_.size() + fixed_.size() < 2) {
        fixed_cell_ = 0.0f;
        if (bodies_.empty() || scenery_.empty()) {
            return;
        }
    }
    fill_grid(bodies_, cell, cell_start_, cell_items_);
    if (fixed_changed || cell != fixed_cell_) {
        fixed_cell_ = cell;
        fill_grid(fixed_, cell, fixed_start_, fixed_items_);
        find_fixed_touches(cell);
    }
    for (const Touch &touch : fixed_touches_) {
        if (touches_.size() == touches_.capacity()) {
            break;
        }
        touches_.push_back(touch);
    }

    const std::uint64_t max_checks = max_checks_per_body * world_.capacity();
    std::uint64_t checks = 0;
    bool full = false;
    // Looks at `one`, which moves, against `other`, and pushes them apart.
    const auto meet = [&](Body &one, Body &other) {
        if (++checks > max_checks) {
            full = true;
            return;
        }
        const float dx = one.x - other.x;
        const float dz = one.z - other.z;
        const float reach_sum = one.radius + other.radius;
        const float squared = dx * dx + dz * dz;
        if (!(squared < reach_sum * reach_sum)) {
            return;
        }
        tell_touch(one, other, touches_);
        if (one.solid && other.solid) {
            const float distance = std::sqrt(squared);
            const float overlap = reach_sum - distance;
            // from the other to this one; any way if they coincide
            const float nx = distance > 1.0e-6f ? dx / distance : 1.0f;
            const float nz = distance > 1.0e-6f ? dz / distance : 0.0f;
            const float mine = other.fixed ? 1.0f : 0.5f;
            one.x += nx * overlap * mine;
            one.z += nz * overlap * mine;
            other.x -= nx * overlap * (1.0f - mine);
            other.z -= nz * overlap * (1.0f - mine);
            for (const Body *body : {&one, &other}) {
                world_.value(body->entity, *position_, 0) = body->x;
                world_.value(body->entity, *position_, 2) = body->z;
            }
        }
    };
    Ranges ranges;
    for (std::uint32_t i = 0; i < bodies_.size() && !full; ++i) {
        std::size_t count = cells_around(bodies_[i], cell, cell_start_, ranges);
        for (std::size_t c = 0; c < count && !full; ++c) {
            for (std::uint32_t k = ranges[c].first;
                 k < ranges[c].second && !full; ++k) {
                const std::uint32_t j = cell_items_[k];
                if (j > i) {
                    meet(bodies_[i], bodies_[j]);
                }
            }
        }
        if (fixed_.empty()) {
            continue;
        }
        // the fixed ones last, so that a wall has the final word
        count = cells_around(bodies_[i], cell, fixed_start_, ranges);
        for (std::size_t c = 0; c < count && !full; ++c) {
            for (std::uint32_t k = ranges[c].first;
                 k < ranges[c].second && !full; ++k) {
                meet(bodies_[i], fixed_[fixed_items_[k]]);
            }
        }
    }
    meet_scenery(); // last, as the fixed bodies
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
        const ecs::ComponentId held = state_component(m);
        world_.each_rows(
            required_[m], {}, [&](ecs::Entity entity, ecs::Rows rows) {
                const ByRows at{world_, rows};
                const auto id = static_cast<content::StateId>(
                    world_.column(held, 0)[rows[held]]);
                const content::State &state = machine.states[id];
                if (const content::Condition *met = first_met(at, state)) {
                    enter(m, entity, met->target);
                    return;
                }
                if (state.run && run(at, *state.run) && state.done) {
                    enter(m, entity, *state.done);
                }
            });
    }

    answer_events();

    for (const content::System &system : content_.systems) {
        world_.each_rows(system.with, system.without,
                         [&](ecs::Entity, ecs::Rows rows) {
                             run(ByRows{world_, rows}, system.behavior);
                         });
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
    for (const Piece &piece : sprouting_) {
        const Scenery &layer = scenery_[piece.layer];
        const content::SceneryType &type = content_.scenery[layer.type()];
        const ecs::Entity entity = spawn(*type.becomes);
        const std::array<float, 2> at = layer.position(piece.cell);
        // a type with a body has a position
        world_.value(entity, *position_, 0) = at[0];
        world_.value(entity, *position_, 1) = layer.layer().y;
        world_.value(entity, *position_, 2) = at[1];
        origin_[entity.index] = {entity.generation, piece};
        spawned_.push_back(entity);
    }
    sprouting_.clear();
    for (const ecs::Entity entity : doomed_) {
        if (!world_.alive(entity)) { // the host already destroyed it
            continue;
        }
        // one that settles gives its cell back its piece
        const auto machine =
            content_.entities[names_[entity.index].type].machine;
        if (entity.index < origin_.size() && machine) {
            Origin &origin = origin_[entity.index];
            const auto state = static_cast<std::size_t>(
                world_.value(entity, state_component(*machine), 0));
            if (origin.piece.layer != no_layer &&
                origin.generation == entity.generation &&
                content_.machines[*machine].states[state].settle) {
                scenery_[origin.piece.layer].set(origin.piece.cell, true);
                origin.piece.layer = no_layer;
            }
        }
        if (world_.destroy(entity)) {
            destroyed_.push_back(entity);
        }
    }
    doomed_.clear();
}

} // namespace forgeexten::runtime
