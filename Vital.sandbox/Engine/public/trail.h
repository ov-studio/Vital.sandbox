/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: trail.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 15/10/2026
     Desc: Trail Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#if defined(VSDK_Client)
#include <Vital.sandbox/Engine/public/core.h>
#include <Vital.sandbox/Engine/public/texture.h>
#include <Vital.sandbox/Engine/public/image.h>
#include <Vital.sandbox/Engine/public/rendertarget.h>
#include <Vital.sandbox/Engine/public/shader.h>


// TODO: Improve
///////////////////////////
// Vital: Engine: Trail //
///////////////////////////

namespace Vital::Engine {
    class Trail : public godot::Node3D, public Engine::Entity<Trail> {
        GDCLASS(Trail, godot::Node3D)
        private:
            godot::Trail3D* line = nullptr;
            godot::Ref<godot::Gradient> gradient;
            godot::Ref<godot::Texture2D> texture;
            godot::Ref<godot::ShaderMaterial> custom;
            godot::Ref<godot::ShaderMaterial> cache[2][4];
            godot::BaseMaterial3D::BlendMode blend_mode = godot::BaseMaterial3D::BLEND_MODE_MIX;
            double lifetime = 0.5;
            float width = 0.1f;
            godot::Color color_from = godot::Color(1, 1, 1, 1);
            godot::Color color_to = godot::Color(1, 1, 1, 0);
            godot::Vector3 last_position;
            bool has_last = false;
            bool active = true; 
            bool enabled = true;
            bool applied = true;


            // Instantiators //
            Trail() = default;
            ~Trail() override = default;

            static void _bind_methods() {}


            // Utilities //
            void apply_shape();
            void apply_colors();
            void apply_material();
            void apply_emitting();
            void set_active(bool state);
            godot::Ref<godot::ShaderMaterial> make_material(const char* blend, bool textured);
        public:
            // Hooks //
            void _process(double delta) override;


            // Managers //
            static Trail* create();
            void destroy();
            void clear();
            void reset_material();


            // Checkers //
            bool is_emitting() const;
            bool is_pin_uv() const;


            // Getters //
            double get_lifetime() const;
            float get_width() const;
            godot::Color get_color_from() const;
            godot::Color get_color_to() const;
            godot::BaseMaterial3D::BlendMode get_blend_mode() const;
            godot::Trail3D::LimitMode get_limit_mode() const;
            float get_max_length() const;
            float get_current_length() const;
            float get_min_section_length() const;
            godot::LineBase3D::MeshAlignment get_alignment() const;
            godot::LineBase3D::TilingMode get_tiling_mode() const;
            float get_tiling_multiplier() const;


            // Setters //
            void set_lifetime(double seconds);
            void set_width(float size);
            void set_colors(const godot::Color& from, const godot::Color& to);
            void set_blend_mode(godot::BaseMaterial3D::BlendMode mode);
            void set_emitting(bool state);
            void set_limit_mode(godot::Trail3D::LimitMode mode);
            void set_max_length(float length);
            void set_min_section_length(float length);
            void set_alignment(godot::LineBase3D::MeshAlignment mode);
            void set_tiling_mode(godot::LineBase3D::TilingMode mode);
            void set_tiling_multiplier(float multiplier);
            void set_pin_uv(bool state);
            void set_material(Engine::Texture* texture);
            void set_material(Engine::Rendertarget* rendertarget);
            void set_material(Engine::Shader* shader);
            void set_material(const std::string& path);
            void set_material(const godot::Ref<godot::Texture2D>& texture);
    };
}
#endif