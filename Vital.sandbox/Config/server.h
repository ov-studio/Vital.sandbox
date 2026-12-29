/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Config: server.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 28/03/2026
     Desc: Server Configuration
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Engine/public/core.h>


////////////////////////////
// Vital: Config: Server //
////////////////////////////

namespace Vital::Config {
    class Server {
        private:
            Tool::YAML yaml;
            bool loaded = false;

            std::string get_str(const char* section, const char* key, const std::string& fallback = "") const {
                if (!loaded || !yaml.has(section)) return fallback;
                return Tool::YAML::get_str(yaml.get_root()[section], key, fallback);
            }

            int get_int(const char* section, const char* key, int fallback = 0) const {
                if (!loaded || !yaml.has(section)) return fallback;
                return Tool::YAML::get_int(yaml.get_root()[section], key, fallback);
            }

            float get_float(const char* section, const char* key, float fallback = 0.0f) const {
                if (!loaded || !yaml.has(section)) return fallback;
                return Tool::YAML::get_float(yaml.get_root()[section], key, fallback);
            }

            bool get_bool(const char* section, const char* key, bool fallback = false) const {
                if (!loaded || !yaml.has(section)) return fallback;
                return Tool::YAML::get_bool(yaml.get_root()[section], key, fallback);
            }
        public:
            Server() = default;
            ~Server() = default;

            bool load() {
                const std::string config_path = "config.yaml";
                bool result = [&]() -> bool {
                    if (!Tool::File::exists(Tool::get_directory(), config_path)) return false;
                    const std::string content = Tool::File::read_text(Tool::get_directory(), config_path);
                    try {
                        yaml.parse(content);
                    }
                    catch (const std::exception& e) {
                        Tool::log("error", "Server.config", fmt::format("malformed yaml in `{}` — {}", config_path, e.what()));
                        return false;
                    }
                    loaded = true;
                    return true;
                }();
                Tool::log(loaded ? "sbox" : "warn", "Server.config", fmt::format("{}\n{}", loaded ? "loaded `config.yaml`" : "`config.yaml` not loaded — using defaults", fetch_info()));
                return result;
            }

            bool is_loaded() const {
                return loaded;
            }

            std::string fetch_info() const {
                auto append_field = [](std::ostringstream& oss, const std::string& label, const std::string& value) {
                    oss << fmt::format("> {} — `{}`\n", label, value.empty() ? "—" : value);
                };
                
                std::ostringstream oss;
                oss << fmt::format("Config: {}\n", loaded ? "Server config loaded successfully" : "Failed to load server config (using defaults)");
                oss << "• Server:\n";
                append_field(oss, "Name", get_server_name());
                append_field(oss, "Version", get_server_version());
                append_field(oss, "Description", get_server_description());
                append_field(oss, "Logo", get_server_logo());
                append_field(oss, "Banner", get_server_banner());
                std::string tags;
                for (const auto& tag : get_server_tags()) tags += fmt::format("{}{}", tags.empty() ? "" : ", ", tag);
                append_field(oss, "Tags", tags);

                oss << "• Social:\n";
                append_field(oss, "Website", get_website());
                append_field(oss, "Discord", get_discord());

                oss << "• Network:\n";
                append_field(oss, "Port", Tool::to_std_string(get_network_port()));
                append_field(oss, "Max Peers", Tool::to_std_string(get_max_peers()));
                append_field(oss, "Auth Rate Limit", get_auth_rate_max() > 0 ? fmt::format("{} per {}s per IP", get_auth_rate_max(), get_auth_rate_window()) : std::string("off"));
                append_field(oss, "Physics Tick Rate", fmt::format("{} Hz", get_physics_tick_rate()));

                oss << "• HTTP:\n";
                append_field(oss, "Port", Tool::to_std_string(get_http_port()));

                oss << "• Sync:\n";
                append_field(oss, "Rate", fmt::format("{} Hz", get_sync_rate()));
                append_field(oss, "Interest Radius", fmt::format("{:.0f}u", get_sync_interest_radius()));
                append_field(oss, "Buffer Delay Max", fmt::format("{:.0f}ms", get_sync_buffer_delay_max() * 1000.0f));
                append_field(oss, "Jitter Margin",    fmt::format("{:.2f}x", get_sync_jitter_margin()));
                append_field(oss, "Snap Threshold",   fmt::format("{:.1f}u", get_sync_snap_threshold()));
                return oss.str();
            }


            // Server //
            std::string get_server_name() const { return get_str("server", "name", "Vital.sandbox Server"); }
            std::string get_server_version() const { return get_str("server", "version", "1.0.0"); }
            std::string get_server_description() const { return get_str("server", "description", ""); }
            std::string get_server_logo() const { return get_str("server", "logo", ""); }
            std::string get_server_banner() const { return get_str("server", "banner", ""); }
            std::string get_server_package() const { return get_str("server", "package", ""); }
            std::vector<std::string> get_server_tags() const {
                std::vector<std::string> result;
                if (!loaded || !yaml.has("server")) return result;
                const auto& section = yaml.get_root()["server"];
                if (!section.is_map() || !section.has_child("tags") || !section["tags"].is_seq()) return result;
                for (ryml::ConstNodeRef node : section["tags"]) {
                    std::string tag;
                    node >> tag;
                    result.push_back(tag);
                }
                return result;
            }


            // Social //
            std::string get_discord() const { return get_str("social", "discord", ""); }
            std::string get_website() const { return get_str("social", "website", ""); }


            // Network //
            int get_network_port() const { return Tool::Singleplayer::is_active() ? Tool::Singleplayer::get_options() -> port : get_int("network", "port", 7777); }
            int get_max_peers() const { return Tool::Singleplayer::is_active() ? 1 : get_int("network", "max_peers", 32); }
            int get_auth_rate_max() const { return Tool::Singleplayer::is_active() ? 0 : std::clamp(get_int("network", "auth_rate_max", 6), 0, 1000); }
            int get_auth_rate_window() const { return std::clamp(get_int("network", "auth_rate_window", 10), 1, 3600); }
            int get_physics_tick_rate() const { return std::clamp(get_int("network", "physics_tick_rate", 60), 1, 120); }


            // HTTP //
            int get_http_port() const { return Tool::Singleplayer::is_active() ? Tool::Singleplayer::get_options() -> http_port : get_int("http", "port", 7778); }


            // Sync //
            int get_sync_rate() const { return std::clamp(get_int("sync", "rate", get_physics_tick_rate()), 1, 128); }
            float get_sync_interest_radius() const { return std::clamp(get_float("sync", "interest_radius", 500.0f), 0.0f, 100000.0f); }
            float get_sync_buffer_delay_max() const { return std::clamp(get_float("sync", "buffer_delay_max", 0.30f), 0.05f, 1.0f); }
            float get_sync_jitter_margin() const { return std::clamp(get_float("sync", "jitter_margin", 1.5f), 0.5f, 5.0f); }
            float get_sync_snap_threshold() const { return std::clamp(get_float("sync", "snap_threshold", 5.0f), 0.5f, 100.0f); }


            // Masterlist //
            bool get_masterlist_enabled() const { return !Tool::Singleplayer::is_active() && get_bool("masterlist", "enabled", false); }
            std::string get_masterlist_token() const { return get_str("masterlist", "token", ""); }
            std::string get_masterlist_url() const { return get_str("masterlist", "url", "https://api.vital-sandbox.com/masterlist"); }


            // Bootstrap //
            std::vector<std::string> get_bootstrap() const {
                std::vector<std::string> result;
                if (!loaded || !yaml.has("bootstrap")) return result;
                const auto& list = yaml.get_root()["bootstrap"];
                if (!list.is_seq()) return result;
                for (ryml::ConstNodeRef node : list) {
                    std::string name;
                    node >> name;
                    if (!name.empty()) result.push_back(name);
                }
                return result;
            }

            
            // Shared public identity — used by /info and masterlist heartbeat
            // so both endpoints expose the same fields without duplicated builders.
            void write_public_info(rapidjson::Value& obj, rapidjson::Document::AllocatorType& alloc) const {
                obj.AddMember(rapidjson::StringRef("name"), rapidjson::Value(get_server_name().c_str(), alloc), alloc);
                obj.AddMember(rapidjson::StringRef("version"), rapidjson::Value(get_server_version().c_str(), alloc), alloc);
                obj.AddMember(rapidjson::StringRef("description"), rapidjson::Value(get_server_description().c_str(), alloc), alloc);
                obj.AddMember(rapidjson::StringRef("logo"), rapidjson::Value(get_server_logo().c_str(), alloc), alloc);
                obj.AddMember(rapidjson::StringRef("banner"), rapidjson::Value(get_server_banner().c_str(), alloc), alloc);
                rapidjson::Value tags(rapidjson::kArrayType);
                for (const auto& tag : get_server_tags()) tags.PushBack(rapidjson::Value(tag.c_str(), alloc), alloc);
                obj.AddMember(rapidjson::StringRef("tags"), tags, alloc);

                obj.AddMember(rapidjson::StringRef("discord"), rapidjson::Value(get_discord().c_str(), alloc), alloc);
                obj.AddMember(rapidjson::StringRef("website"), rapidjson::Value(get_website().c_str(), alloc), alloc);

                obj.AddMember(rapidjson::StringRef("sdk_version"), rapidjson::Value(Tool::Version::SDK.to_string().c_str(), alloc), alloc);
                obj.AddMember(rapidjson::StringRef("port"), rapidjson::Value(get_network_port()), alloc);
                obj.AddMember(rapidjson::StringRef("http_port"), rapidjson::Value(get_http_port()), alloc);
                obj.AddMember(rapidjson::StringRef("max_peers"), rapidjson::Value(get_max_peers()), alloc);
            }
    };
}