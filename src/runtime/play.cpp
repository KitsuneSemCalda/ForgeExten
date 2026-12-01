#include "runtime/play.hpp"

#include <algorithm>
#include <charconv>
#include <iterator>
#include <string>
#include <vector>

namespace forgeexten::runtime {

namespace {

// without a calendar, how long the world runs before stopping anyway
constexpr std::uint64_t quiet_ticks = 3600 * ticks_per_second;

std::string_view view(const fmt::memory_buffer &text) {
    return {text.data(), text.size()};
}

class Session {
  public:
    Session(Game &game, const content::Role &role, std::istream &in,
            const LineSink &out)
        : game_(game), role_(role), in_(in), out_(out) {}

    // "date: line" of what has just happened
    void news(const EmittedEvent &event) {
        if (std::ranges::find(role_.news, event.event) == role_.news.end()) {
            return;
        }
        fmt::memory_buffer line;
        date(line);
        const std::size_t dated = line.size();
        if (game_.describe(event, line) && line.size() > dated) {
            out_(view(line));
        }
    }

    // False when the player leaves.
    bool ask(const content::Choice &choice, const EmittedEvent &event) {
        header();
        fmt::memory_buffer line;
        game_.describe(choice.text, event.entity, event.type, line);
        out_(view(line));
        for (std::size_t i = 0; i < choice.options.size(); ++i) {
            line.clear();
            fmt::format_to(std::back_inserter(line), "  {}) ", i + 1);
            game_.describe(choice.options[i].text, event.entity, event.type,
                           line);
            out_(view(line));
        }
        std::string answer;
        // every turn takes a line of the input, which ends
        for (out_(">"); read(answer); out_(">")) {
            std::size_t number = 0;
            const auto [end, error] = std::from_chars(
                answer.data(), answer.data() + answer.size(), number);
            if (error == std::errc{} && end == answer.data() + answer.size() &&
                number >= 1 && number <= choice.options.size()) {
                game_.send(choice.options[number - 1].send);
                return true;
            }
            line.clear();
            fmt::format_to(std::back_inserter(line),
                           "Digite de 1 a {} ou q) sair.",
                           choice.options.size());
            out_(view(line));
        }
        return false;
    }

    // False when the player leaves.
    bool pause() {
        header();
        out_("Enter) continuar  q) sair");
        std::string answer;
        return read(answer);
    }

  private:
    bool read(std::string &answer) {
        return static_cast<bool>(std::getline(in_, answer)) && answer != "q";
    }

    void date(fmt::memory_buffer &line) const {
        const content::Calendar *calendar =
            game_.content().calendar ? &*game_.content().calendar : nullptr;
        // of the tick that has run
        const std::uint64_t tick = game_.now() == 0 ? 0 : game_.now() - 1;
        if (calendar != nullptr) {
            write_date(*calendar, tick, line);
        } else {
            const WorldTime time = world_time(tick);
            fmt::format_to(std::back_inserter(line), "{:02}:{:02}",
                           time.minutes, time.seconds);
        }
        fmt::format_to(std::back_inserter(line), ": ");
    }

    // who is playing, when, and how what they watch is doing
    void header() {
        fmt::memory_buffer line;
        out_("");
        date(line);
        fmt::format_to(std::back_inserter(line), "{}", role_.title);
        out_(view(line));
        doing_.reserve(game_.world().capacity());
        game_.doing(doing_, true);
        for (const std::size_t type : role_.watch) {
            for (const Doing &one : doing_) {
                if (one.type != type) {
                    continue;
                }
                line.clear();
                fmt::format_to(std::back_inserter(line), "  ");
                game_.describe(one, line);
                if (line.size() > 2) {
                    out_(view(line));
                }
            }
        }
    }

    Game &game_;
    const content::Role &role_;
    std::istream &in_;
    const LineSink &out_;
    std::vector<Doing> doing_;
};

} // namespace

void take_role(content::Content &content, std::size_t role) {
    VERIFY(role < content.roles.size());
    for (const content::RoleValue &set : content.roles[role].set) {
        for (content::ComponentValues &entry :
             content.entities[set.type].components) {
            if (entry.component == set.field.component) {
                entry.values[set.field.field] = set.value;
            }
        }
    }
}

void play_role(Game &game, const content::Role &role, std::istream &in,
               const LineSink &out, std::optional<std::uint64_t> ticks) {
    const auto &calendar = game.content().calendar;
    const std::uint64_t quiet =
        calendar
            ? std::uint64_t{calendar->ticks_per_day} * calendar->days_per_year
            : quiet_ticks;
    Session session(game, role, in, out);
    std::uint64_t stopped = game.now();
    while (!ticks || game.now() < *ticks) {
        game.tick();
        for (const EmittedEvent &event : game.emitted()) {
            session.news(event);
        }
        for (const content::Choice &choice : role.choices) {
            // asked once, however many ask it in the same tick
            const auto asker = std::ranges::find(game.emitted(), choice.on,
                                                 &EmittedEvent::event);
            if (asker == game.emitted().end() ||
                !game.world().alive(asker->entity)) {
                continue;
            }
            if (!session.ask(choice, *asker)) {
                return;
            }
            stopped = game.now();
        }
        if (game.now() - stopped >= quiet) {
            if (!session.pause()) {
                return;
            }
            stopped = game.now();
        }
    }
}

} // namespace forgeexten::runtime
