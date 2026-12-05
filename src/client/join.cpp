#include "client/join.hpp"

#include "app/command.hpp"
#include "app/told.hpp"
#include "client/client.hpp"
#include "client/display.hpp"
#include "runtime/game.hpp"
#include "runtime/sentence.hpp"
#include "script/script.hpp"

#include <spdlog/spdlog.h>

#include <chrono>
#include <cstdint>
#include <exception>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace forgeexten::client {

int join(int argc, char **argv) {
    const char *directory = "packages";
    std::string host;
    std::uint16_t port = app::default_port;
    std::optional<std::uint64_t> frames;
    bool window = false;
    for (int i = 0; i < argc; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "--window") {
            window = true;
        } else if (argument == "--ticks") {
            std::uint64_t count = 0;
            if (!app::read_count(i + 1 < argc ? argv[++i] : "", count)) {
                spdlog::error("--ticks needs a number");
                return 1;
            }
            frames = count;
        } else if (host.empty()) {
            // host or host:port
            const std::size_t colon = argument.rfind(':');
            host = std::string(argument.substr(0, colon));
            if (colon != std::string_view::npos &&
                !app::read_port(argument.substr(colon + 1), port)) {
                spdlog::error("the port of the host is not a number from 1 "
                              "to 65535");
                return 1;
            }
        } else {
            directory = argv[i];
        }
    }
    if (host.empty()) {
        spdlog::error("join needs a host, as in 127.0.0.1:{}",
                      app::default_port);
        return 1;
    }
    try {
        content::Content content = script::load_packages(directory);
        Client client(content, host, port);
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
        auto state = Client::State::connecting;
        for (std::uint64_t frame = 0; !frames || frame < *frames; ++frame) {
            std::this_thread::sleep_until(due);
            due = runtime::next_step(due, std::chrono::steady_clock::now());
            client.poll();
            if (client.state() != state) {
                state = client.state();
                switch (state) {
                case Client::State::joined:
                    spdlog::info("joined as {}", client.self());
                    break;
                case Client::State::refused:
                    spdlog::error("the server refused: reason {}",
                                  static_cast<int>(*client.refusal()));
                    return 1;
                case Client::State::lost:
                    spdlog::error("lost the server");
                    return 1;
                case Client::State::connecting:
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
                app::log_told(content, news.tick, app::view(line));
                if (display) {
                    fmt::memory_buffer dated;
                    app::write_when(content, news.tick, dated);
                    fmt::format_to(std::back_inserter(dated), "  {}",
                                   app::view(line));
                    display->hear(app::view(dated));
                }
            }
            if (display && !display->show_remote(client, content)) {
                return display->failed() ? 1 : 0;
            }
            if (!display && state == Client::State::joined && frame % 60 == 0) {
                spdlog::info("{} things near, tick {}",
                             client.snapshot().pieces.size(),
                             client.snapshot().tick);
            }
        }
        if (state == Client::State::connecting) {
            spdlog::error("no answer from {}:{}", host, port);
            return 1;
        }
    } catch (const std::exception &error) {
        spdlog::error("join failed: {}", error.what());
        return 1;
    }
    return 0;
}

} // namespace forgeexten::client
