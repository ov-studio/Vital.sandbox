/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: mainmenu.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Main_Menu Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#if defined(VSDK_Client)
#include <Vital.sandbox/Engine/public/core.h>
#include <Vital.sandbox/Engine/public/webview.h>


///////////////////////////////
// Vital: Engine: Main_Menu //
///////////////////////////////

namespace Vital::Engine {
    class Main_Menu : public godot::Control, public Tool::Base<Main_Menu> {
        friend class Tool::Base<Main_Menu>;
        
        public:
            static constexpr const char* Name = "Main_Menu.engine";
            
            struct Settings {
                Settings() {}
                static constexpr float distance_min = 0.1f;
                static constexpr float distance_max = 2.0f;
                static constexpr float sensitivity_min = 0.01f;
                static constexpr float sensitivity_max = 2.0f;

                std::atomic<float> draw_distance { 1.0f };
                std::atomic<float> particle_distance { 1.0f };
                std::atomic<float> mouse_horizontal_senstivity { 1.0f };
                std::atomic<float> mouse_vertical_senstivity { 1.0f };
                std::optional<std::string> nickname;
            };
        private:
            // Internals //
            struct Internal {
                // Constants //
                static constexpr const char* SETTINGS_FILE = "settings.json";
                static constexpr int64_t UPDATE_COOLDOWN_MS = 10 * 60 * 1000; // between checks, the GitHub API is rate limited per IP
                static constexpr int64_t UPDATE_RETRY_MS    = 60 * 1000;      // after a failed (offline) check


                // One outdated component. state: idle | downloading | ready | installing | error
                struct Update_Entry {
                    std::string name, current, latest, url;
                    std::string state = "idle";
                    std::string message;
                    uint64_t received = 0;
                    uint64_t total = 0;
                    std::string asset_name, asset_url, digest; // Vital.sandbox only (release zip for this platform)
                };


                // Members //
                inline static std::mutex update_mutex;                // guards update_json and update_entries
                inline static std::string update_json;                // last result, re-sent when the UI reloads
                inline static std::vector<Update_Entry> update_entries;
                inline static std::atomic<bool> update_running { false };
                inline static std::atomic<int64_t> update_next { 0 }; // earliest steady clock ms of the next check
                inline static bool staged_loaded = false;
                inline static std::string staged_tag;                 // update downloaded by an earlier session


                // Helpers //
                static rapidjson::Document default_settings();
                static void merge_settings(rapidjson::Document& target, const rapidjson::Value& source);
                static std::string to_json(const rapidjson::Value& value);
                static rapidjson::Document load_settings();
                static void save_settings(const rapidjson::Value& settings);
                static godot::Vector2i monitor_size();
                static void apply_settings(const rapidjson::Value& settings);
                static int64_t now_ms();
                static void load_staged();
                static Update_Entry* find_entry(const std::string& name);
                static std::string update_to_json(const std::vector<Update_Entry>& updates);
                static std::string settings_to_json(const rapidjson::Value& settings);
            };


            // Members //
            inline static std::mutex mutex;
            inline static Settings settings;
            Engine::Webview* webview = nullptr;
            std::atomic<bool> webview_ready { false };
            std::atomic<bool> scan_running { false };
            std::atomic<bool> masterlist_running { false };


            // Instantiators //
            Main_Menu();
            ~Main_Menu();


            // Helpers //
            void set_update_state(const std::string& name, const std::string& state, const std::string& message, const std::string& latest = "");
        public:
            // Managers //
            void ready();
            void show();
            void hide();
            void toggle();
            void check_updates();
            void push_updates();
            void download_update(const std::string& name);
            void apply_update();
            void scan_local_servers();
            void fetch_masterlist();
            void send_connection(const std::string& failure = "", const std::string& ip = "", int port = 0, const std::string& event = "");


            // Checkers //
            bool is_ready();
            bool is_visible();


            // Getters //
            static float get_draw_distance();
            static float get_particle_distance();
            static float get_mouse_horizontal_senstivity();
            static float get_mouse_vertical_senstivity();
            static std::string get_nickname();


            // Setters //
            static void set_draw_distance(float mult);
            static void set_particle_distance(float mult);
            static void set_mouse_horizontal_senstivity(float mult);
            static void set_mouse_vertical_senstivity(float mult);
            static void set_nickname(const std::string& value);


            // Events //
            void on_message(godot::String message);
    };
}
#endif
