#ifdef FORGEEXTEN_NET
#include "net/client.hpp"
#include "net/playback.hpp"
#include "net/server.hpp"
#include "render/feed.hpp"
#endif
#include "project/project.hpp"
#include "render/font.hpp"
#include "render/renderer.hpp"
#include "runtime/game.hpp"
#include "runtime/play.hpp"
#include "runtime/sentence.hpp"
#include "script/script.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace forgeexten;

namespace {

// "name", or "type#index" for an entity that no scene named.
fmt::memory_buffer label(const runtime::Game &game, ecs::Entity entity) {
    fmt::memory_buffer text;
    fmt::format_to(std::back_inserter(text), "{}", game.name(entity));
    if (!game.named(entity)) {
        fmt::format_to(std::back_inserter(text), "#{}", entity.index);
    }
    return text;
}

std::string_view view(const fmt::memory_buffer &text) {
    return {text.data(), text.size()};
}

// One line per component, short enough for spdlog not to allocate.
void log_state(runtime::Game &game, ecs::Entity entity, std::string_view name) {
    if (!spdlog::should_log(spdlog::level::debug)) {
        return;
    }
    const content::Content &content = game.content();
    if (const auto state = game.state(entity)) {
        spdlog::debug("  {} state={}", name, *state);
    }
    for (ecs::ComponentId id = 0; id < content.components.size(); ++id) {
        if (!game.world().has(entity, id)) {
            continue;
        }
        const content::ComponentType &type = content.components[id];
        fmt::memory_buffer line;
        fmt::format_to(std::back_inserter(line), "  {} {}", name, type.name);
        for (std::size_t i = 0; i < type.fields.size(); ++i) {
            const float value = game.world().value(entity, id, i);
            if (type.fields[i].type == content::FieldType::text) {
                fmt::format_to(std::back_inserter(line), " {}={}",
                               type.fields[i].name,
                               content.texts[static_cast<std::size_t>(value)]);
            } else if (type.fields[i].type == content::FieldType::boolean) {
                fmt::format_to(std::back_inserter(line), " {}={}",
                               type.fields[i].name, value != 0.0f);
            } else {
                fmt::format_to(std::back_inserter(line), " {}={}",
                               type.fields[i].name, value);
            }
        }
        spdlog::debug("{}", std::string_view(line.data(), line.size()));
    }
}

// "tick N (date): line". The date is the world's, or the time run so far.
// When a tick was, by the calendar of the content or the time run.
void write_when(const content::Content &content, std::uint64_t tick,
                fmt::memory_buffer &out) {
    if (content.calendar) {
        runtime::write_date(*content.calendar, tick, out);
    } else {
        const runtime::WorldTime time = runtime::world_time(tick);
        fmt::format_to(std::back_inserter(out), "{:02}:{:02}", time.minutes,
                       time.seconds);
    }
}

void log_told(const content::Content &content, std::uint64_t tick,
              std::string_view line) {
    fmt::memory_buffer date;
    write_when(content, tick, date);
    spdlog::info("tick {} ({}): {}", tick, view(date), line);
}

// What goes on in every tick, whether or not something happened in it.
void log_doing(runtime::Game &game, std::uint64_t tick,
               std::vector<runtime::Doing> &doing) {
    if (game.content().activities.empty()) {
        return;
    }
    doing.reserve(game.world().capacity()); // grows only with the world
    game.doing(doing);
    for (const runtime::Doing &one : doing) {
        fmt::memory_buffer line;
        game.describe(one, line);
        if (line.size() > 0) {
            log_told(game.content(), tick, view(line));
        }
    }
}

void log_tick(runtime::Game &game, std::uint64_t tick) {
    const content::Content &content = game.content();
    for (const runtime::SentEvent &sent : game.sent()) {
        if (!sent.target) {
            spdlog::info("tick {}: {} -> all", tick,
                         content.events[sent.event]);
            continue;
        }
        const auto name = label(game, *sent.target);
        spdlog::info("tick {}: {} -> {}", tick, content.events[sent.event],
                     view(name));
        log_state(game, *sent.target, view(name));
    }
    // a game with messages tells its story with them; the rest is for --debug
    const auto level =
        content.messages.empty() ? spdlog::level::info : spdlog::level::debug;
    for (const runtime::EmittedEvent &event : game.emitted()) {
        const auto name = label(game, event.entity);
        fmt::memory_buffer line;
        if (!game.describe(event, line)) {
            spdlog::log(level, "tick {}: {} ({})", tick,
                        content.events[event.event], view(name));
        } else if (line.size() > 0) {
            log_told(content, tick, view(line));
            spdlog::debug("  {} ({})", content.events[event.event], view(name));
        }
        log_state(game, event.entity, view(name));
    }
    for (const ecs::Entity entity : game.spawned()) {
        const auto name = label(game, entity);
        spdlog::log(level, "tick {}: spawned {}", tick, view(name));
        log_state(game, entity, view(name));
    }
    for (const ecs::Entity entity : game.destroyed()) {
        spdlog::log(level, "tick {}: destroyed {}", tick,
                    view(label(game, entity)));
    }
}

// A window showing the world. Built at boot, so it may throw.
class Display {
  public:
    Display(const content::Content &content, std::uint32_t capacity,
            std::span<const render::Model> models, bool validate)
        : window_("ForgeExten", {1280, 720}),
          renderer_(window_, render::instance_capacity(content, capacity),
                    validate, models) {
        radius_.push_back(render::cube_model().radius);
        for (const render::Model &model : models) {
            radius_.push_back(model.radius);
        }
        reserve(capacity);
#ifdef FORGEEXTEN_NET
        drawn_.reserve(net::max_pieces);
#endif
        instances_.reserve(render::instance_capacity(content, capacity));
        if (content.hud || !content.messages.empty()) {
            font_.emplace();
            renderer_.use_font(*font_);
            text_.reserve(render::Renderer::max_text_vertices);
        }
    }

    // False when the window was closed or can no longer be drawn.
    bool show(runtime::Game &game) {
        if (!window_.poll()) {
            return false;
        }
        // keys act on the entity of the player at the next tick
        for (const render::KeyEvent &key : window_.keys()) {
            game.press(key.key, key.down);
        }
        const std::uint32_t capacity = game.world().capacity();
        reserve(capacity); // does nothing unless the world has grown
        game.snapshot(views_);
        write_hud(game);
        return present(game.content(), game.camera_target(), game.scenery());
    }

#ifdef FORGEEXTEN_NET
    // The same for a player of a server: what the server last said, and the
    // keys go to the server.
    bool show_remote(net::Client &client, const content::Content &content) {
        if (!window_.poll()) {
            return false;
        }
        for (const render::KeyEvent &key : window_.keys()) {
            client.press(key.key, key.down);
        }
        views_.clear();
        std::optional<std::array<float, 3>> target;
        // a little in the past, between what the server said (ADR 0045)
        playback_.frame(client.received(), drawn_);
        for (const net::Piece &piece : drawn_) {
            views_.push_back({ecs::Entity{piece.id, 1}, piece.type, piece.state,
                              piece.position});
            if (piece.id == client.self() && content.camera) {
                target = piece.position;
            }
        }
        write_hud(client, content);
        write_feed();
        return present(content, target, client.scenery());
    }
#endif

    bool failed() const { return failed_; }

#ifdef FORGEEXTEN_NET
    // A line of what the server said, shown for a while.
    void hear(std::string_view text) { feed_.add(text); }
#endif

  private:
    // Draws views_ and the scenery, with the camera at `target` if there is
    // one.
    bool present(const content::Content &content,
                 const std::optional<std::array<float, 3>> &target,
                 std::span<const runtime::Scenery> scenery) {
        // the grid only widens, when entities reach an index never used
        for (const runtime::EntityView &view : views_) {
            cells_ = std::max(cells_, view.entity.index + 1);
        }
        const std::uint32_t columns = render::grid_columns(cells_);
        render::layout(content, views_, columns, instances_);
        // a wide window shows more than the range to the sides
        render::append_scenery(content, scenery, target,
                               target ? 2.0f * content.camera->range : 0.0f,
                               instances_);
        if (target) {
            // the camera of the content goes where its entity goes
            frame_ = render::around(*target, content.camera->range);
        } else {
            // the frame only grows, so that the camera does not shake
            for (const render::Instance &instance : instances_) {
                frame_.include(instance.position,
                               radius_[instance.model] * instance.size);
            }
        }
        const render::Size size = renderer_.size();
        const float aspect = size.height == 0
                                 ? 1.0f
                                 : static_cast<float>(size.width) /
                                       static_cast<float>(size.height);
        if (!renderer_.draw(instances_, render::view_projection(frame_, aspect),
                            text_)) {
            spdlog::error("rendering failed");
            failed_ = true;
            return false;
        }
        return true;
    }

    // The lines of the hud, with the values of now, in the top left corner and
    // over a shadow so that they can be read over any picture.
    void write_hud(runtime::Game &game) {
        text_.clear();
        if (!font_) {
            return;
        }
        const auto entity = game.hud_entity();
        if (!entity) {
            return;
        }
        const content::Hud &hud = *game.content().hud;
        float y = 16.0f;
        for (const content::Sentence &line : hud.lines) {
            line_.clear();
            game.describe(line, *entity, static_cast<std::uint32_t>(hud.entity),
                          line_);
            draw_line(y);
        }
    }

#ifdef FORGEEXTEN_NET
    // The same with the values that the server told.
    void write_hud(const net::Client &client, const content::Content &content) {
        text_.clear();
        const auto values = client.hud();
        if (!font_ || !values) {
            return;
        }
        const content::Hud &hud = *content.hud;
        const auto type = static_cast<std::uint32_t>(hud.entity);
        std::size_t at = 0;
        float y = 16.0f;
        for (const content::Sentence &line : hud.lines) {
            line_.clear();
            runtime::write_sentence(
                content, line, type,
                [&](std::size_t i, content::FieldRef) {
                    return (*values)[at + i];
                },
                line_);
            at += line.refs[type].size();
            draw_line(y);
        }
    }
#endif

#ifdef FORGEEXTEN_NET
    // The last lines said, from the bottom left corner up.
    void write_feed() {
        feed_.step();
        if (!font_) {
            return;
        }
        constexpr float step = 30.0f;
        float y = std::max(static_cast<float>(renderer_.size().height) - 16.0f -
                               step * static_cast<float>(feed_.size()),
                           16.0f);
        for (std::size_t i = 0; i < feed_.size(); ++i) {
            line_.clear();
            const std::string_view text = feed_.line(i);
            line_.append(text.data(), text.data() + text.size());
            draw_line(y);
        }
    }
#endif

    // Adds line_ to text_ at `y`, over a shadow, and moves `y` to the next.
    void draw_line(float &y) {
        const render::Size size = renderer_.size();
        constexpr float height = 24.0f;
        const std::string_view text(line_.data(), line_.size());
        font_->layout(text, 18.0f, y + 2.0f, height, size,
                      {0.0f, 0.0f, 0.0f, 0.8f}, text_,
                      render::Renderer::max_text_vertices);
        font_->layout(text, 16.0f, y, height, size, {1.0f, 1.0f, 1.0f, 1.0f},
                      text_, render::Renderer::max_text_vertices);
        y += height + 6.0f;
    }

    void reserve(std::uint32_t capacity) {
        views_.reserve(capacity);
        instances_.reserve(capacity);
    }

    render::Window window_;
    render::Renderer renderer_;
    std::vector<runtime::EntityView> views_;
#ifdef FORGEEXTEN_NET
    net::Playback playback_;
    render::Feed feed_;
    std::vector<net::Piece> drawn_;
#endif
    std::vector<render::Instance> instances_;
    std::vector<float> radius_; // per model
    render::Frame frame_;
    std::optional<render::Font> font_;     // only with a hud
    std::vector<render::TextVertex> text_; // the hud, as drawn
    fmt::memory_buffer line_;
    std::uint32_t cells_ = 1;
    bool failed_ = false;
};

// Where a game is kept between runs (ADR 0036).
struct Keep {
    std::string load; // a saved game to start from
    std::string save; // where to write the game, now and then and at the end
    std::uint64_t every = 60 * 60; // ticks between two saves
};

// Set by Ctrl+C, so that a run ends with a last save instead of being cut.
volatile std::sig_atomic_t interrupted = 0;
void on_interrupt(int) { interrupted = 1; }

// Whether `argument` was one of the options about keeping a game, and took its
// value from `argv`. False for `ok` when its value is wrong.
bool keep_option(std::string_view argument, int &i, int argc, char **argv,
                 Keep &keep, bool &consumed, std::uint32_t ticks_per_second) {
    consumed = true;
    const auto value = [&]() -> std::string_view {
        return i + 1 < argc ? argv[++i] : "";
    };
    if (argument == "--save" || argument == "--load") {
        const std::string_view path = value();
        if (path.empty()) {
            spdlog::error("{} needs a file", argument);
            return false;
        }
        (argument == "--save" ? keep.save : keep.load) = std::string(path);
        return true;
    }
    if (argument == "--save-every") {
        std::uint64_t seconds = 0;
        const std::string_view text = value();
        const auto [end, error] =
            std::from_chars(text.data(), text.data() + text.size(), seconds);
        if (text.empty() || error != std::errc{} ||
            end != text.data() + text.size() || seconds < 1) {
            spdlog::error("--save-every needs a number of seconds");
            return false;
        }
        keep.every = seconds * ticks_per_second;
        return true;
    }
    consumed = false;
    return true;
}

// The bytes of a file, or nothing if it cannot be read.
std::optional<std::vector<std::uint8_t>> read_all(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::nullopt;
    }
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(file),
                                     std::istreambuf_iterator<char>());
}

// Writes next to the file and then renames it, so that a run cut in the middle
// leaves the last good save and not half of a new one.
bool write_atomic(const std::string &path,
                  const std::vector<std::uint8_t> &bytes) {
    const std::string temporary = path + ".part";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char *>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
        if (!file) {
            return false;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    return !error;
}

void save_now(runtime::Game &game, const Keep &keep) {
    if (keep.save.empty()) {
        return;
    }
    if (write_atomic(keep.save, game.save())) {
        spdlog::info("game saved at tick {}", game.now());
    } else {
        spdlog::error("cannot write {}", keep.save);
    }
}

// Puts a saved game in a new one. False, with the error told, if it cannot.
bool load_saved(runtime::Game &game, const std::string &path) {
    const auto bytes = read_all(path);
    if (!bytes) {
        spdlog::error("cannot read {}", path);
        return false;
    }
    if (const auto restored = game.restore(*bytes); !restored) {
        spdlog::error("{}: {}", path, restored.error());
        return false;
    }
    spdlog::info("game loaded at tick {}", game.now());
    return true;
}

// Runs until interrupted, in real time. With `ticks`, runs that many: at once,
// unless a window shows them.
void play(runtime::Game &game, std::optional<std::uint64_t> ticks,
          Display *display, const Keep &keep) {
    std::signal(SIGINT, on_interrupt);
    auto due = std::chrono::steady_clock::now();
    std::vector<runtime::Doing> doing;
    doing.reserve(game.world().capacity());
    while ((!ticks || game.now() < *ticks) && interrupted == 0) {
        if (!ticks || display != nullptr) {
            std::this_thread::sleep_until(due);
            due = runtime::next_step(due, std::chrono::steady_clock::now());
        }
        const std::uint64_t tick = game.now();
        game.tick();
        log_tick(game, tick);
        log_doing(game, tick, doing);
        if (game.now() % keep.every == 0) {
            save_now(game, keep);
        }
        if (display != nullptr && !display->show(game)) {
            break;
        }
    }
    save_now(game, keep);
}

// Room for the scene that starts the world and as much again for what comes,
// so that a game of any size grows its storage only if it keeps growing.
std::uint32_t capacity_for(const content::Content &content) {
    const std::size_t starting = content.scenes.front().entities.size();
    return std::max<std::uint32_t>(64,
                                   2 * static_cast<std::uint32_t>(starting));
}

// False, with the error told, when `text` is not a whole number.
bool read_count(std::string_view text, std::uint64_t &count) {
    const auto [end, error] =
        std::from_chars(text.data(), text.data() + text.size(), count);
    return !text.empty() && error == std::errc{} &&
           end == text.data() + text.size();
}

// The role called `wanted`, or the one the player picks when there is a choice.
std::optional<std::size_t> pick_role(const content::Content &content,
                                     std::string_view wanted) {
    if (!wanted.empty()) {
        const auto found = content::find_named(content.roles, wanted);
        if (!found) {
            spdlog::error("no role '{}'", wanted);
            return std::nullopt;
        }
        return *found;
    }
    if (content.roles.size() == 1) {
        return 0;
    }
    spdlog::info("Quem você será?");
    for (std::size_t i = 0; i < content.roles.size(); ++i) {
        spdlog::info("  {}) {}", i + 1, content.roles[i].title);
    }
    std::string answer;
    while (std::getline(std::cin, answer) && answer != "q") {
        std::uint64_t number = 0;
        if (read_count(answer, number) && number >= 1 &&
            number <= content.roles.size()) {
            return number - 1;
        }
        spdlog::info("Digite de 1 a {} ou q) sair.", content.roles.size());
    }
    return std::nullopt;
}

int play_game(int argc, char **argv) {
    const char *directory = "packages";
    std::string_view wanted;
    std::optional<std::uint64_t> ticks;
    for (int i = 0; i < argc; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "--role") {
            wanted = i + 1 < argc ? argv[++i] : "";
            if (wanted.empty()) {
                spdlog::error("--role needs a name");
                return 1;
            }
        } else if (argument == "--ticks") {
            std::uint64_t count = 0;
            if (!read_count(i + 1 < argc ? argv[++i] : "", count)) {
                spdlog::error("--ticks needs a number");
                return 1;
            }
            ticks = count;
        } else {
            directory = argv[i];
        }
    }
    content::Content content;
    try {
        content = script::load_packages(directory);
    } catch (const std::exception &error) {
        spdlog::error("boot failed: {}", error.what());
        return 1;
    }
    if (content.scenes.empty() || content.roles.empty()) {
        spdlog::error("nothing to play: a game needs a scene and a role");
        return 1;
    }
    // the story, without the marks of a log
    spdlog::set_pattern("%v");
    spdlog::flush_on(spdlog::level::info);
    const auto role = pick_role(content, wanted);
    if (!role) {
        return wanted.empty() ? 0 : 1;
    }
    runtime::take_role(content, *role);
    const std::uint32_t capacity = capacity_for(content);
    runtime::Game game(std::move(content), capacity);
    game.load(0);
    runtime::play_role(
        game, game.content().roles[*role], std::cin,
        [](std::string_view line) { spdlog::info("{}", line); }, ticks);
    return 0;
}

int run(int argc, char **argv) {
    const char *directory = "packages";
    std::optional<std::uint64_t> ticks;
    bool window = false;
    Keep keep;
    for (int i = 0; i < argc; ++i) {
        const std::string_view argument = argv[i];
        bool consumed = false;
        if (!keep_option(argument, i, argc, argv, keep, consumed,
                         runtime::ticks_per_second)) {
            return 1;
        }
        if (consumed) {
            continue;
        }
        if (argument == "--debug") {
            spdlog::set_level(spdlog::level::debug);
        } else if (argument == "--window") {
            window = true;
        } else if (argument == "--ticks") {
            std::uint64_t count = 0;
            if (!read_count(i + 1 < argc ? argv[++i] : "", count)) {
                spdlog::error("--ticks needs a number");
                return 1;
            }
            ticks = count;
        } else {
            directory = argv[i];
        }
    }

    content::Content content;
    try {
        content = script::load_packages(directory);
    } catch (const std::exception &error) {
        spdlog::error("boot failed: {}", error.what());
        return 1;
    }
    if (content.scenes.empty()) {
        spdlog::info("no scene is registered, nothing to run");
        return 0;
    }
    // so that an interrupted run loses no lines when piped
    spdlog::flush_on(spdlog::level::debug);
    const std::uint32_t capacity = capacity_for(content);
    runtime::Game game(std::move(content), capacity);
    if (!keep.load.empty()) {
        // the scenes that were loaded are in the saved game
        if (!load_saved(game, keep.load)) {
            return 1;
        }
    } else {
        game.load(0);
        for (const ecs::Entity entity : game.spawned()) {
            log_state(game, entity, view(label(game, entity)));
        }
    }
    // a game with keys has someone to press them: one entity of the type that
    // the controls name, unless the scene made it (or a saved game has it)
    if (game.content().controls && !game.controlled()) {
        const ecs::Entity player = game.spawn(game.content().controls->entity);
        spdlog::info("you control {}", game.name(player));
        if (window) {
            std::string keys;
            for (const auto &[key, events] : game.content().controls->keys) {
                keys += keys.empty() ? "" : ", ";
                keys += content::key_names[static_cast<std::size_t>(key)];
            }
            spdlog::info("keys: {} (in the window)", keys);
        }
    }
    std::optional<Display> display;
    if (window) {
        try {
            std::vector<render::Model> models;
            for (const content::Model &model : game.content().models) {
                models.push_back(render::load_model(model.path));
            }
            display.emplace(game.content(), game.world().capacity(), models,
                            spdlog::should_log(spdlog::level::debug));
        } catch (const std::exception &error) {
            spdlog::error("no window: {}", error.what());
            return 1;
        }
    }
    play(game, ticks, display ? &*display : nullptr, keep);
    return display && display->failed() ? 1 : 0;
}

#ifdef FORGEEXTEN_NET
constexpr std::uint16_t default_port = 7777;

// A port from 1 to 65535.
bool read_port(std::string_view text, std::uint16_t &port) {
    std::uint64_t number = 0;
    if (!read_count(text, number) || number < 1 || number > 65535) {
        return false;
    }
    port = static_cast<std::uint16_t>(number);
    return true;
}

// A host and a port from "host:port".
bool read_address(std::string_view text, std::string &host,
                  std::uint16_t &port) {
    const std::size_t colon = text.rfind(':');
    if (colon == std::string_view::npos || colon == 0 ||
        !read_port(text.substr(colon + 1), port)) {
        return false;
    }
    host = std::string(text.substr(0, colon));
    return true;
}

// The key that the processes of a world share, from the text given.
std::uint64_t key_of(std::string_view text) {
    std::uint64_t hash = 14695981039346656037ull; // FNV-1a
    for (const char c : text) {
        hash = (hash ^ static_cast<std::uint8_t>(c)) * 1099511628211ull;
    }
    return hash;
}

// Runs the world in real time and lets players join, until interrupted or
// after `ticks`.
int serve(int argc, char **argv) {
    const char *directory = "packages";
    std::optional<std::uint64_t> ticks;
    net::ServerOptions options;
    options.port = default_port;
    Keep keep;
    // the zone of this process, and how the others are reached (ADR 0037)
    std::string zone_name;
    std::string link_key;
    std::uint16_t link_port = 0;
    bool link_any = false;
    std::vector<std::string> peer_texts;
    for (int i = 0; i < argc; ++i) {
        const std::string_view argument = argv[i];
        const auto next = [&]() -> std::string_view {
            return i + 1 < argc ? argv[++i] : "";
        };
        bool consumed = false;
        if (!keep_option(argument, i, argc, argv, keep, consumed,
                         runtime::ticks_per_second)) {
            return 1;
        }
        if (consumed) {
            continue;
        }
        if (argument == "--zone") {
            zone_name = std::string(next());
        } else if (argument == "--link-key") {
            link_key = std::string(next());
        } else if (argument == "--link-port") {
            if (!read_port(next(), link_port)) {
                spdlog::error("--link-port needs a number from 1 to 65535");
                return 1;
            }
        } else if (argument == "--link-public") {
            link_any = true;
        } else if (argument == "--peer") {
            peer_texts.emplace_back(next());
        } else if (argument == "--port") {
            if (!read_port(next(), options.port)) {
                spdlog::error("--port needs a number from 1 to 65535");
                return 1;
            }
        } else if (argument == "--public") {
            options.any = true;
        } else if (argument == "--max-players") {
            std::uint64_t count = 0;
            if (!read_count(next(), count) || count < 1) {
                spdlog::error("--max-players needs a number");
                return 1;
            }
            options.max_players = static_cast<std::size_t>(count);
        } else if (argument == "--receive-buffer") {
            std::uint64_t kib = 0;
            if (!read_count(next(), kib) ||
                kib > net::max_receive_buffer / 1024) {
                spdlog::error("--receive-buffer needs KiB from 0 to {}",
                              net::max_receive_buffer / 1024);
                return 1;
            }
            options.receive_buffer = static_cast<std::size_t>(kib) * 1024;
        } else if (argument == "--ticks") {
            std::uint64_t count = 0;
            if (!read_count(next(), count)) {
                spdlog::error("--ticks needs a number");
                return 1;
            }
            ticks = count;
        } else {
            directory = argv[i];
        }
    }
    try {
        content::Content content = script::load_packages(directory);
        if (content.scenes.empty()) {
            spdlog::info("no scene is registered, nothing to serve");
            return 0;
        }
        spdlog::flush_on(spdlog::level::debug);
        // room for the scene and for the players, and as much again
        const std::uint32_t capacity = std::max<std::uint32_t>(
            capacity_for(content),
            static_cast<std::uint32_t>(2 * options.max_players));
        // the zone this process runs, if the game has zones
        std::size_t scene = 0;
        if (!content.zones.empty() || !zone_name.empty()) {
            const auto zone = content::find_named(content.zones, zone_name);
            if (!zone) {
                spdlog::error("this game has zones: say which one with "
                              "--zone ({})",
                              content.zones.empty() ? "it has none"
                                                    : content.zones[0].name);
                return 1;
            }
            if (link_key.empty()) {
                spdlog::error("a zone needs --link-key, the secret that the "
                              "processes of the world share");
                return 1;
            }
            scene = content.zones[*zone].scene;
            net::ZoneOptions zone_options;
            zone_options.zone = static_cast<std::uint32_t>(*zone);
            zone_options.link_port = link_port;
            zone_options.link_any = link_any;
            zone_options.key = key_of(link_key);
            for (const std::string &text : peer_texts) {
                // zone=linkhost:linkport,clienthost:clientport
                const std::size_t equals = text.find('=');
                const std::size_t comma = text.find(',');
                net::LinkPeer peer;
                const auto other =
                    equals == std::string::npos
                        ? std::nullopt
                        : content::find_named(
                              content.zones,
                              std::string_view(text).substr(0, equals));
                if (!other || comma == std::string::npos ||
                    !read_address(std::string_view(text).substr(
                                      equals + 1, comma - equals - 1),
                                  peer.link_host, peer.link_port) ||
                    !read_address(std::string_view(text).substr(comma + 1),
                                  peer.client_host, peer.client_port)) {
                    spdlog::error("--peer needs zone=linkhost:linkport,"
                                  "clienthost:clientport");
                    return 1;
                }
                peer.zone = static_cast<std::uint32_t>(*other);
                zone_options.peers.push_back(peer);
            }
            options.zone = zone_options;
        }
        runtime::Game game(std::move(content), capacity);
        if (!keep.load.empty()) {
            if (!load_saved(game, keep.load)) {
                return 1;
            }
            // the players of that run are gone: their entities are not kept,
            // and each player that joins gets a new one
            std::vector<runtime::EntityView> views;
            game.snapshot(views);
            const std::size_t player_type = game.content().controls->entity;
            for (const runtime::EntityView &view : views) {
                if (view.type == player_type) {
                    game.world().destroy(view.entity).value();
                }
            }
        } else {
            game.load(scene);
        }
        net::Server server(game, options);
        std::signal(SIGINT, on_interrupt);
        auto due = std::chrono::steady_clock::now();
        while ((!ticks || game.now() < *ticks) && interrupted == 0) {
            std::this_thread::sleep_until(due);
            due = runtime::next_step(due, std::chrono::steady_clock::now());
            server.poll();
            game.tick();
            server.after_tick();
            if (game.now() % keep.every == 0) {
                save_now(game, keep);
            }
        }
        save_now(game, keep);
    } catch (const std::exception &error) {
        spdlog::error("serve failed: {}", error.what());
        return 1;
    }
    return 0;
}

// Joins a server as a player: the keys go to it and what it says is drawn, or
// told in the log without a window.
int join(int argc, char **argv) {
    const char *directory = "packages";
    std::string host;
    std::uint16_t port = default_port;
    std::optional<std::uint64_t> frames;
    bool window = false;
    for (int i = 0; i < argc; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "--window") {
            window = true;
        } else if (argument == "--ticks") {
            std::uint64_t count = 0;
            if (!read_count(i + 1 < argc ? argv[++i] : "", count)) {
                spdlog::error("--ticks needs a number");
                return 1;
            }
            frames = count;
        } else if (host.empty()) {
            // host or host:port
            const std::size_t colon = argument.rfind(':');
            host = std::string(argument.substr(0, colon));
            if (colon != std::string_view::npos &&
                !read_port(argument.substr(colon + 1), port)) {
                spdlog::error("the port of the host is not a number from 1 "
                              "to 65535");
                return 1;
            }
        } else {
            directory = argv[i];
        }
    }
    if (host.empty()) {
        spdlog::error("join needs a host, as in 127.0.0.1:{}", default_port);
        return 1;
    }
    try {
        content::Content content = script::load_packages(directory);
        net::Client client(content, host, port);
        std::optional<Display> display;
        if (window) {
            std::vector<render::Model> models;
            for (const content::Model &model : content.models) {
                models.push_back(render::load_model(model.path));
            }
            // a snapshot has at most max_pieces things to draw
            display.emplace(content,
                            static_cast<std::uint32_t>(net::max_pieces), models,
                            spdlog::should_log(spdlog::level::debug));
        }
        auto due = std::chrono::steady_clock::now();
        auto state = net::Client::State::connecting;
        for (std::uint64_t frame = 0; !frames || frame < *frames; ++frame) {
            std::this_thread::sleep_until(due);
            due = runtime::next_step(due, std::chrono::steady_clock::now());
            client.poll();
            if (client.state() != state) {
                state = client.state();
                switch (state) {
                case net::Client::State::joined:
                    spdlog::info("joined as {}", client.self());
                    break;
                case net::Client::State::refused:
                    spdlog::error("the server refused: reason {}",
                                  static_cast<int>(*client.refusal()));
                    return 1;
                case net::Client::State::lost:
                    spdlog::error("lost the server");
                    return 1;
                case net::Client::State::connecting:
                    break;
                }
            }
            // what happened, as the log of `run` tells it
            for (const net::News &news : client.news()) {
                fmt::memory_buffer line;
                runtime::write_sentence(
                    content, content.messages[news.message], news.type,
                    [&](std::size_t i, content::FieldRef) {
                        return news.values[i];
                    },
                    line);
                log_told(content, news.tick, view(line));
                if (display) {
                    fmt::memory_buffer dated;
                    write_when(content, news.tick, dated);
                    fmt::format_to(std::back_inserter(dated), "  {}",
                                   view(line));
                    display->hear(view(dated));
                }
            }
            if (display && !display->show_remote(client, content)) {
                return display->failed() ? 1 : 0;
            }
            if (!display && state == net::Client::State::joined &&
                frame % 60 == 0) {
                spdlog::info("{} things near, tick {}",
                             client.snapshot().pieces.size(),
                             client.snapshot().tick);
            }
        }
        if (state == net::Client::State::connecting) {
            spdlog::error("no answer from {}:{}", host, port);
            return 1;
        }
    } catch (const std::exception &error) {
        spdlog::error("join failed: {}", error.what());
        return 1;
    }
    return 0;
}
#endif

int new_game(const char *name) {
    try {
        const auto game = project::create_game(".", name);
        spdlog::info("created {}", game.lexically_normal().string());
    } catch (const std::exception &error) {
        spdlog::error("{}", error.what());
        return 1;
    }
    return 0;
}

int install_skills() {
    const char *home = std::getenv("HOME");
    if (home == nullptr || *home == '\0') {
        spdlog::error("HOME is not set");
        return 1;
    }
    const auto directory = std::filesystem::path(home) / ".claude" / "skills";
    try {
        project::install_skills(directory);
    } catch (const std::exception &error) {
        spdlog::error("{}", error.what());
        return 1;
    }
    spdlog::info("skills installed in {}", directory.string());
    return 0;
}

void log_usage() {
    spdlog::info("usage: ForgeExten new <name>");
    spdlog::info("       ForgeExten run [--debug] [--window] [--ticks N] "
                 "[--load file] [--save file] [--save-every seconds] "
                 "[packages directory]");
    spdlog::info("       ForgeExten play [--role name] [--ticks N] "
                 "[packages directory]");
    spdlog::info("       ForgeExten skills install");
    spdlog::info("       ForgeExten licenses");
#ifdef FORGEEXTEN_NET
    spdlog::info("       ForgeExten serve [--port N] [--public] "
                 "[--max-players N] [--receive-buffer KiB] [--ticks N] "
                 "[--load file] [--save file] "
                 "[--save-every seconds] [--zone name --link-key secret "
                 "--link-port N [--link-public] [--peer zone=linkhost:linkport,"
                 "clienthost:clientport]...] [packages directory]");
    spdlog::info("       ForgeExten join <host[:port]> [--window] [--ticks N] "
                 "[packages directory]");
#endif
}

} // namespace

int main(int argc, char **argv) {
    // creates the default logger at boot, so that nothing does it in the loop
    spdlog::set_pattern("[%^%l%$] %v");
    const std::string_view command = argc > 1 ? argv[1] : "";
    if (command == "new" && argc == 3) {
        return new_game(argv[2]);
    }
    if (command == "play") {
        return play_game(argc - 2, argv + 2);
    }
    if (command == "run") {
        return run(argc - 2, argv + 2);
    }
#ifdef FORGEEXTEN_NET
    if (command == "serve") {
        return serve(argc - 2, argv + 2);
    }
    if (command == "join") {
        return join(argc - 2, argv + 2);
    }
#endif
    if (command == "licenses" && argc == 2) {
        // the font of the HUD asks that its license goes with the executable
        std::cout << "Liberation Sans Regular 2.1.5, embedded unmodified.\n\n"
                  << render::font_license();
        return 0;
    }
    if (command == "skills" && argc == 3 &&
        std::string_view(argv[2]) == "install") {
        return install_skills();
    }
    log_usage();
    return argc > 1 ? 1 : 0;
}
