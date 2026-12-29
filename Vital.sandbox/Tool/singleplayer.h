/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Tool: singleplayer.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 25/12/2026
     Desc: Singleplayer Tools
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Tool/index.h>


////////////////////////////////
// Vital: Tool: Singleplayer //
////////////////////////////////

// Singleplayer is a regular server that the client starts as a hidden local process.
// The client passes it `-- --singleplayer=<port>:<http_port> [--package=<name>]`; the server
// then runs that package, listens on loopback only, admits one player, stays unlisted and exits once that player leaves.
namespace Vital::Tool::Singleplayer {
    inline constexpr const char* ADDRESS = "127.0.0.1";
    inline constexpr const char* ARGUMENT = "--singleplayer=";
    inline constexpr const char* PACKAGE_ARGUMENT = "--package=";
    inline constexpr int TIMEOUT = 120;

    struct Options {
        int port = 0;
        int http_port = 0;
        std::string package;
    };

    inline const std::optional<Options>& get_options() {
        static const std::optional<Options> options = []() -> std::optional<Options> {
            const godot::PackedStringArray args = godot::OS::get_singleton() -> get_cmdline_user_args();
            Options out;
            bool active = false;
            for (int i = 0; i < args.size(); ++i) {
                const std::string arg = Tool::to_std_string(args[i]);
                if (arg.rfind(ARGUMENT, 0) == 0) active = std::sscanf(arg.c_str() + std::strlen(ARGUMENT), "%d:%d", &out.port, &out.http_port) == 2;
                else if (arg.rfind(PACKAGE_ARGUMENT, 0) == 0) out.package = arg.substr(std::strlen(PACKAGE_ARGUMENT));
            }
            if (!active) return std::nullopt;
            return out;
        }();
        return options;
    }

    inline bool is_active() {
        return get_options().has_value();
    }
}
