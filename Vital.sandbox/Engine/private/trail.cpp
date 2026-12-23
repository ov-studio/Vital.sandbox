/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: trail.cpp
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
#include <Vital.sandbox/Engine/public/trail.h>
#include <Vital.sandbox/Engine/public/camera.h>
#include <Vital.sandbox/Engine/public/mainmenu.h>


///////////////////////////
// Vital: Engine: Trail //
///////////////////////////

namespace Vital::Engine {
    // Constants //
    const char* const Trail::Internal::TEXTURED_SHADER = R"(
        shader_type spatial;
        render_mode blend_mix, depth_draw_never, unshaded, skip_vertex_transform, cull_disabled;

        uniform sampler2D albedo_texture : source_color, filter_linear_mipmap, repeat_enable;

        void vertex() {
            if (dot(CUSTOM0.xyz, CUSTOM0.xyz) > 0.0) {
                vec3 p = (inverse(MODELVIEW_MATRIX) * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
                p = VERTEX - p;
                vec3 t = CUSTOM0.xyz;
                vec3 binormal = normalize(cross(p, t));
                vec3 normal = normalize(cross(t, binormal));
                vec3 tangent = normalize(cross(binormal, normal));
                VERTEX += CUSTOM0.w * binormal;
                NORMAL = normal;
                TANGENT = tangent;
                BINORMAL = binormal;
            }
        }

        void fragment() {
            vec4 tex = texture(albedo_texture, UV);
            ALBEDO = COLOR.rgb * tex.rgb;
            ALPHA = COLOR.a * tex.a;
        }
    )";


    // Helpers //
    void Trail::Internal::apply_shape(Trail* trail) {
        godot::Ref<godot::Curve> curve;
        curve.instantiate();
        if (HEAD_AT_END) {
            curve -> add_point(godot::Vector2(0, 0), 0, 1);
            curve -> add_point(godot::Vector2(1, 1), 1, 0);
        }
        else {
            curve -> add_point(godot::Vector2(0, 1), 0, -1);
            curve -> add_point(godot::Vector2(1, 0), -1, 0);
        }
        trail -> line -> set_width_curve(curve);
    }

    void Trail::Internal::apply_colors(Trail* trail) {
        trail -> gradient -> set_color(0, HEAD_AT_END ? trail -> color_to : trail -> color_from);
        trail -> gradient -> set_color(1, HEAD_AT_END ? trail -> color_from : trail -> color_to);
        trail -> line -> set_color_gradient(trail -> gradient);
    }

    void Trail::Internal::apply_material(Trail* trail) {
        if (trail -> custom.is_valid()) {
            trail -> line -> set_material(trail -> custom);
            trail -> line -> set_material_mode(godot::LineBase3D::MATERIAL_MODE_CUSTOM);
            return;
        }
        if (trail -> texture.is_null()) {
            trail -> line -> set_material_mode(godot::LineBase3D::MATERIAL_MODE_MIX);
            return;
        }

        if (trail -> textured.is_null()) {
            godot::Ref<godot::Shader> shader;
            shader.instantiate();
            shader -> set_code(TEXTURED_SHADER);
            trail -> textured.instantiate();
            trail -> textured -> set_shader(shader);
        }
        trail -> textured -> set_shader_parameter("albedo_texture", trail -> texture);
        trail -> line -> set_material(trail -> textured);
        trail -> line -> set_material_mode(godot::LineBase3D::MATERIAL_MODE_CUSTOM);
    }

    void Trail::Internal::apply_emitting(Trail* trail) {
        const bool state = trail -> active && trail -> enabled;
        if (trail -> applied == state) return;
        trail -> applied = state;
        trail -> line -> set_emitting(state);
    }

    void Trail::Internal::set_active(Trail* trail, bool state) {
        if (trail -> active == state) return;
        trail -> active = state;
        if (!state) trail -> line -> clear();
        trail -> has_last = false;
        apply_emitting(trail);
    }
}

namespace Vital::Engine {
    // Hooks //
    void Trail::_process(double delta) {
        if (!is_visible_in_tree()) {
            Internal::set_active(this, false);
            return;
        }
        const float mult = Engine::Main_Menu::get_particle_distance();
        if (mult < 1.0f) {
            auto camera = Engine::Camera::get_active();
            if (camera) {
                const float range = camera -> get_far()*mult;
                if (get_global_position().distance_squared_to(camera -> get_global_position()) > range*range) {
                    Internal::set_active(this, false);
                    return;
                }
            }
        }
        Internal::set_active(this, true);
        const godot::Vector3 head = get_global_position();
        if (has_last && head.distance_to(last_position) > Internal::TELEPORT) line -> clear();
        last_position = head;
        has_last = true;
    }


    // Managers //
    Trail* Trail::create() {
        auto trail = memnew(Trail);
        trail -> line = memnew(godot::Trail3D);
        trail -> gradient.instantiate();
        trail -> line -> set_limit_mode(godot::Trail3D::LIMIT_MODE_LIFETIME);
        trail -> line -> set_lifetime(trail -> lifetime);
        trail -> line -> set_width(trail -> width);
        trail -> line -> set_min_section_length(Internal::MIN_SECTION_LENGTH);
        trail -> line -> set_mesh_alignment(godot::LineBase3D::MESH_ALIGNMENT_BILLBOARD);
        trail -> line -> set_cast_shadows_setting(godot::GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
        Internal::apply_shape(trail);
        Internal::apply_colors(trail);
        Internal::apply_material(trail);
        trail -> add_child(trail -> line);
        trail -> set_process(true);
        Engine::Core::get_singleton() -> add_child(trail);
        return trail;
    }

    void Trail::destroy() {
        queue_free();
    }

    void Trail::clear() {
        has_last = false;
        if (line) line -> clear();
    }


    // Checkers //
    bool Trail::is_emitting() const {
        return enabled;
    }

    bool Trail::is_pin_uv() const {
        return line -> get_pin_uv();
    }


    // Getters //
    double Trail::get_lifetime() const {
        return lifetime;
    }

    float Trail::get_width() const {
        return width;
    }

    godot::Color Trail::get_color_from() const {
        return color_from;
    }

    godot::Color Trail::get_color_to() const {
        return color_to;
    }

    godot::Trail3D::LimitMode Trail::get_limit_mode() const {
        return line -> get_limit_mode();
    }

    float Trail::get_max_length() const {
        return line -> get_max_length();
    }

    float Trail::get_current_length() const {
        return line -> get_current_length();
    }

    float Trail::get_min_section_length() const {
        return line -> get_min_section_length();
    }

    godot::LineBase3D::MeshAlignment Trail::get_alignment() const {
        return line -> get_mesh_alignment();
    }

    godot::LineBase3D::TilingMode Trail::get_tiling_mode() const {
        return line -> get_tiling_mode();
    }

    float Trail::get_tiling_multiplier() const {
        return line -> get_tiling_multiplier();
    }


    // Setters //
    void Trail::set_lifetime(double seconds) {
        lifetime = std::max(0.01, seconds);
        line -> set_lifetime(lifetime);
    }

    void Trail::set_width(float size) {
        width = std::max(0.0f, size);
        line -> set_width(width);
    }

    void Trail::set_colors(const godot::Color& from, const godot::Color& to) {
        color_from = from;
        color_to = to;
        Internal::apply_colors(this);
    }

    void Trail::set_emitting(bool state) {
        enabled = state;
        Internal::apply_emitting(this);
    }

    void Trail::set_limit_mode(godot::Trail3D::LimitMode mode) {
        line -> set_limit_mode(mode);
    }

    void Trail::set_max_length(float length) {
        line -> set_max_length(std::max(0.0f, length));
    }

    void Trail::set_min_section_length(float length) {
        line -> set_min_section_length(std::max(0.001f, length));
    }

    void Trail::set_alignment(godot::LineBase3D::MeshAlignment mode) {
        line -> set_mesh_alignment(mode);
    }

    void Trail::set_tiling_mode(godot::LineBase3D::TilingMode mode) {
        line -> set_tiling_mode(mode);
    }

    void Trail::set_tiling_multiplier(float multiplier) {
        line -> set_tiling_multiplier(multiplier);
    }

    void Trail::set_pin_uv(bool state) {
        line -> set_pin_uv(state);
    }

    void Trail::set_material(Engine::Texture* texture) {
        if (!texture) return;
        texture -> heartbeat();
        set_material(godot::Ref<godot::Texture2D>(texture -> get_texture()));
    }

    void Trail::set_material(Engine::Rendertarget* rendertarget) {
        if (!rendertarget) return;
        set_material(godot::Ref<godot::Texture2D>(rendertarget -> get_texture()));
    }

    void Trail::set_material(Engine::Shader* shader) {
        if (!shader) return;
        if (shader -> get_mode() != Engine::Shader::Mode::Spatial) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, "shader must be created with the SPATIAL mode");
        texture.unref();
        custom = shader -> create_surface_material(godot::Ref<godot::Material>());
        Internal::apply_material(this);
    }

    void Trail::set_material(const std::string& path) {
        try {
            auto texture = Engine::Texture::get_from_reference(path);
            if (!texture) texture = Engine::Image::create(path, path);
            set_material(texture);
        }
        catch (...) { std::rethrow_exception(std::current_exception()); }
    }

    void Trail::set_material(const godot::Ref<godot::Texture2D>& value) {
        custom.unref();
        texture = value;
        Internal::apply_material(this);
    }

    void Trail::reset_material() {
        custom.unref();
        texture.unref();
        Internal::apply_material(this);
    }
}
#endif