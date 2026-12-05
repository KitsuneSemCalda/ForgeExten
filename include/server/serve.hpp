#pragma once

#include <string_view>

namespace forgeexten::server {

// The arguments of serve(), for the usage lines of the two programs.
inline constexpr std::string_view serve_arguments =
    "[--port N] [--public] [--max-players N] [--receive-buffer KiB] "
    "[--ticks N] [--load file] [--save file] [--save-every seconds] "
    "[--zone name --link-key secret --link-port N [--link-public] "
    "[--peer zone=linkhost:linkport,clienthost:clientport]...] "
    "[packages directory]";

// `ForgeExten serve` and ForgeExten-server, with the arguments after the
// command. The process's exit code.
int serve(int argc, char **argv);

} // namespace forgeexten::server
