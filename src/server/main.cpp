// ForgeExten-server: `ForgeExten serve` alone, without anything that draws
// (ADR 0048).

#include "app/command.hpp"
#include "server/serve.hpp"

#include <spdlog/spdlog.h>

#include <string_view>

int main(int argc, char **argv) {
    using namespace forgeexten;
    app::start_log();
    if (argc > 1 && std::string_view(argv[1]) == "--help") {
        spdlog::info("usage: ForgeExten-server {}", server::serve_arguments);
        return 0;
    }
    return server::serve(argc - 1, argv + 1);
}
