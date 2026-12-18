/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: webview.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Webview Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#if defined(VSDK_Client)
#include <Vital.sandbox/Engine/public/canvas.h>


/////////////////////////////
// Vital: Engine: Webview //
/////////////////////////////

namespace Vital::Engine {
    class Webview : public godot::Node2D {
        GDCLASS(Webview, godot::Node2D)

        public:
            static constexpr int system_z_floor = 10000;

            struct Options {
                int z_index = 0;
                bool fullscreen = true;
                bool transparent = true;
                bool incognito = true;
                bool autoplay = false;
                bool zoomable = false;
                bool forward_input = false;
                bool overlay = false;
            };
            
            using Payload = std::variant<
                std::monostate, 
                std::string, 
                bool
            >;

            inline static const std::vector<std::string> signal_registry = {
                "preload",
                "load",
                "resize",
                "message"
            };
        private:
            // Members //
            Options options;
            godot::Control* webview = nullptr;
            std::unordered_map<std::string, std::function<void(Payload)>> handlers;
            static inline Webview* input_forwarder = nullptr;
            static inline std::vector<Webview*> buffer;
            static inline Webview* key_forwarder = nullptr;
            bool keys_forwarded = false;
            bool input_blocked = false;
            bool binds_forwarded = false;


            // Instantiators //
            Webview() : Webview(Options{}) {}
            Webview(const Options& options);
            ~Webview();

            static void _bind_methods() {
                godot::ClassDB::bind_method(godot::D_METHOD("on_preload", "url"), &Webview::on_preload);
                godot::ClassDB::bind_method(godot::D_METHOD("on_load", "url"), &Webview::on_load);
                godot::ClassDB::bind_method(godot::D_METHOD("on_resize"), &Webview::on_resize);
                godot::ClassDB::bind_method(godot::D_METHOD("on_message", "message"), &Webview::on_message);
            }


            // Helpers //
            static std::string fetch_bind_list();
            void pause_input_forwarder();
            void sync_bind_forwarding();
            static bool has_visible_system();
            static Webview* select_input_forwarder();
            static void update_input_forwarder();
            static void update_bind_forwarding();
            static void update_key_forwarder();
        public:
            // Managers //
            static Webview* create(const Options& options = {});
            void destroy();


            // Checkers //
            bool is_visible();
            bool is_fullscreen();
            bool is_transparent();
            bool is_overlay();
            bool is_incognito();
            bool is_autoplay();
            bool is_zoomable();
            bool is_forward_input();
            bool is_devtools_visible();
            bool is_system();
            static bool has_input_blocked();


            // Getters //
            static Webview* get_key_forwarder();
            godot::Vector2 get_position();
            godot::Vector2 get_size();
            int get_z_index();


            // Setters //
            void set_visible(bool state);
            void set_focussed(bool state);
            void set_position(const godot::Vector2& position);
            void set_size(const godot::Vector2& size);
            void set_z_index(int value);
            void set_devtools_visible(bool state);
            void set_handler(const std::string& type, std::function<void(Payload)> handler);
            void reset_handler(const std::string& type);


            // Misc //
            void load_url(const std::string& url);
            void load_html(const std::string& raw);
            void clear_history();
            void reload();
            void zoom(float value);
            void eval(const std::string& input);
            void emit(const std::string& input);
            void emit(const rapidjson::Document& document);
            void signal(const std::string& type, Payload payload = std::monostate{});
            std::string parse_action(const godot::String& message, rapidjson::Document& document);


            // Events //
            void on_preload(godot::String url);
            void on_load(godot::String url);
            void on_resize();
            void on_message(godot::String message);
    };
}
#endif