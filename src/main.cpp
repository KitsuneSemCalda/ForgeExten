#include "project/project.hpp"
#include "render/font.hpp"
#include "render/renderer.hpp"
#include "runtime/game.hpp"
#include "runtime/play.hpp"
#include "script/script.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <filesystem>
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
void log_told(const content::Content &content, std::uint64_t tick,
              std::string_view line) {
    fmt::memory_buffer date;
    if (content.calendar) {
        runtime::write_date(*content.calendar, tick, date);
    } else {
        const runtime::WorldTime time = runtime::world_time(tick);
        fmt::format_to(std::back_inserter(date), "{:02}:{:02}", time.minutes,
                       time.seconds);
    }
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
    Display(runtime::Game &game, std::span<const render::Model> models,
            bool validate)
        : window_("ForgeExten", {1280, 720}),
          renderer_(window_, game.world().capacity(), validate, models) {
        radius_.push_back(render::cube_model().radius);
        for (const render::Model &model : models) {
            radius_.push_back(model.radius);
        }
        reserve(game.world().capacity());
        if (game.content().hud) {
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
        // the grid only widens, when entities reach an index never used
        for (const runtime::EntityView &view : views_) {
            cells_ = std::max(cells_, view.entity.index + 1);
        }
        const std::uint32_t columns = render::grid_columns(cells_);
        render::layout(game.content(), views_, columns, instances_);
        if (const auto target = game.camera_target()) {
            // the camera of the content goes where its entity goes
            frame_ = render::around(*target, game.content().camera->range);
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
        write_hud(game);
        if (!renderer_.draw(instances_, render::view_projection(frame_, aspect),
                            text_)) {
            spdlog::error("rendering failed");
            failed_ = true;
            return false;
        }
        return true;
    }

    bool failed() const { return failed_; }

  private:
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
        const render::Size size = renderer_.size();
        constexpr float height = 24.0f;
        float y = 16.0f;
        for (const content::Sentence &line : hud.lines) {
            line_.clear();
            game.describe(line, *entity, static_cast<std::uint32_t>(hud.entity),
                          line_);
            const std::string_view text(line_.data(), line_.size());
            font_->layout(text, 18.0f, y + 2.0f, height, size,
                          {0.0f, 0.0f, 0.0f, 0.8f}, text_,
                          render::Renderer::max_text_vertices);
            font_->layout(text, 16.0f, y, height, size,
                          {1.0f, 1.0f, 1.0f, 1.0f}, text_,
                          render::Renderer::max_text_vertices);
            y += height + 6.0f;
        }
    }

    void reserve(std::uint32_t capacity) {
        views_.reserve(capacity);
        instances_.reserve(capacity);
    }

    render::Window window_;
    render::Renderer renderer_;
    std::vector<runtime::EntityView> views_;
    std::vector<render::Instance> instances_;
    std::vector<float> radius_; // per model
    render::Frame frame_;
    std::optional<render::Font> font_;     // only with a hud
    std::vector<render::TextVertex> text_; // the hud, as drawn
    fmt::memory_buffer line_;
    std::uint32_t cells_ = 1;
    bool failed_ = false;
};

// Runs until interrupted, in real time. With `ticks`, runs that many: at once,
// unless a window shows them.
void play(runtime::Game &game, std::optional<std::uint64_t> ticks,
          Display *display) {
    auto due = std::chrono::steady_clock::now();
    std::vector<runtime::Doing> doing;
    doing.reserve(game.world().capacity());
    while (!ticks || game.now() < *ticks) {
        if (!ticks || display != nullptr) {
            std::this_thread::sleep_until(due);
            due = runtime::next_step(due, std::chrono::steady_clock::now());
        }
        const std::uint64_t tick = game.now();
        game.tick();
        log_tick(game, tick);
        log_doing(game, tick, doing);
        if (display != nullptr && !display->show(game)) {
            return;
        }
    }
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
    for (int i = 0; i < argc; ++i) {
        const std::string_view argument = argv[i];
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
    game.load(0);
    for (const ecs::Entity entity : game.spawned()) {
        log_state(game, entity, view(label(game, entity)));
    }
    std::optional<Display> display;
    if (window) {
        try {
            std::vector<render::Model> models;
            for (const content::Model &model : game.content().models) {
                models.push_back(render::load_model(model.path));
            }
            display.emplace(game, models,
                            spdlog::should_log(spdlog::level::debug));
        } catch (const std::exception &error) {
            spdlog::error("no window: {}", error.what());
            return 1;
        }
    }
    play(game, ticks, display ? &*display : nullptr);
    return display && display->failed() ? 1 : 0;
}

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
                 "[packages directory]");
    spdlog::info("       ForgeExten play [--role name] [--ticks N] "
                 "[packages directory]");
    spdlog::info("       ForgeExten skills install");
    spdlog::info("       ForgeExten licenses");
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
