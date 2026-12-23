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
