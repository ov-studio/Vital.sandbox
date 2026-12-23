/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: display.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Display Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#if defined(VSDK_Client)
#include <Vital.sandbox/Engine/public/core.h>


/////////////////////////////
// Vital: Engine: Display //
/////////////////////////////

namespace Vital::Engine {
    class Display : public godot::Object, public Tool::Base<Display> {
        GDCLASS(Display, godot::Object)
        friend class Tool::Base<Display>;

        public:
            static constexpr const char* Name = "Display.engine";
        private:
            // Internals //
            struct Internal {
                struct Last_Frame {
                    godot::RID viewport;
                    godot::RID target;
                    godot::RID rid;
                    godot::RID texture;
                    godot::Vector2i size;
                    std::atomic<bool> requested { false };
                    std::atomic<bool> ready { false };
                    std::atomic<bool> pinned { false };
                    bool connected = false;
                    int idle = 0;
                };


                // Constants //
                static constexpr int LAST_FRAME_IDLE_LIMIT = 120;
                static constexpr const char* SCREEN_SHADER = R"(
                    shader_type canvas_item;
                    uniform sampler2D screen_tex : hint_screen_texture, filter_linear, repeat_disable;
                    void fragment() { COLOR = vec4(texture(screen_tex, UV).rgb, 1.0)*COLOR; }
                )";


                // Helpers //
                static godot::Ref<godot::ShaderMaterial> create_screen_material();
                static void ensure_last_frame_texture(Display* display);
                static void free_last_frame(Display* display);
            };


            // Members //
            Internal::Last_Frame last_frame;
            godot::Ref<godot::ShaderMaterial> screen_material;


            // Instantiators //
            Display() = default;
            ~Display() override { Internal::free_last_frame(this); }

            static void _bind_methods() {
                godot::ClassDB::bind_method(godot::D_METHOD("on_frame_post_draw"), &Display::on_frame_post_draw);
                godot::ClassDB::bind_method(godot::D_METHOD("on_frame_copy"), &Display::on_frame_copy);
                godot::ClassDB::bind_method(godot::D_METHOD("on_frame_release", "texture"), &Display::on_frame_release);
            }
        public:
            // Getters //
            godot::Vector2 get_resolution();
            godot::Ref<godot::ViewportTexture> get_texture();
            godot::Ref<godot::ShaderMaterial> get_screen_material();
            float get_lod_threshold();
            godot::RID get_last_frame_texture();


            // Setters //
            void set_lod_threshold(float threshold);


            // Misc //
            godot::RID pin_last_frame_texture();
            void screenshot(const std::string& base, const std::string& path);


            // Events //
            void on_frame_post_draw();
            void on_frame_copy();
            void on_frame_release(godot::RID texture);
    };
}
#endif
