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


// TODO: Improve
///////////////////////////
// Vital: Engine: Trail //
///////////////////////////

namespace Vital::Engine {
    namespace {
        constexpr double TELEPORT = 10.0;            // A jump this long breaks the trail instead of stretching it
        constexpr float MIN_SECTION_LENGTH = 0.02f;  // Distance between sections
        constexpr bool HEAD_AT_END = true;           // Trail3D curve/gradient offset 1 = node (newest), 0 = tail. Flip if the fade looks inverted

        // Trail3D's own billboard shader (see its `material` docs) with the blend mode and an optional texture swapped in
        constexpr const char* BLEND_SHADER = R"(shader_type spatial;
render_mode %BLEND%, depth_draw_never, unshaded, skip_vertex_transform, cull_disabled;
%UNIFORM%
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
    %FRAGMENT%
}
)";
        constexpr const char* PLAIN_UNIFORM = "";
        constexpr const char* PLAIN_FRAGMENT = "ALBEDO = COLOR.rgb;\n    ALPHA = COLOR.a;";
        constexpr const char* TEXTURED_UNIFORM = "\nuniform sampler2D albedo_texture : source_color, filter_linear_mipmap, repeat_enable;\n";
        constexpr const char* TEXTURED_FRAGMENT = "vec4 tex = texture(albedo_texture, UV);\n    ALBEDO = COLOR.rgb * tex.rgb;\n    ALPHA = COLOR.a * tex.a;";
    }

    // Utilities //
    // Full width at the node, thinning out toward the tail
    void Trail::apply_shape() {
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
        line -> set_width_curve(curve);
    }

    // color_from at the node, color_to at the tail
    void Trail::apply_colors() {
        gradient -> set_color(0, HEAD_AT_END ? color_to : color_from);
        gradient -> set_color(1, HEAD_AT_END ? color_from : color_to);
        line -> set_color_gradient(gradient);
    }

    godot::Ref<godot::ShaderMaterial> Trail::make_material(const char* blend, bool textured) {
        godot::Ref<godot::Shader> shader;
        shader.instantiate();
        shader -> set_code(godot::String(BLEND_SHADER)
            .replace("%BLEND%", blend)
            .replace("%UNIFORM%", textured ? TEXTURED_UNIFORM : PLAIN_UNIFORM)
            .replace("%FRAGMENT%", textured ? TEXTURED_FRAGMENT : PLAIN_FRAGMENT));
        godot::Ref<godot::ShaderMaterial> material;
        material.instantiate();
        material -> set_shader(shader);
        return material;
    }

    // A user shader wins, then a texture, then the blend mode: MIX/ADD use Trail3D's built-in materials, the rest need a shader
    void Trail::apply_material() {
        if (custom.is_valid()) {
            line -> set_material(custom);
            line -> set_material_mode(godot::LineBase3D::MATERIAL_MODE_CUSTOM);
            return;
        }

        const bool textured = texture.is_valid();
        int index = 0;
        const char* blend = "blend_mix";
        switch (blend_mode) {
            case godot::BaseMaterial3D::BLEND_MODE_ADD: index = 1; blend = "blend_add"; break;
            case godot::BaseMaterial3D::BLEND_MODE_SUB: index = 2; blend = "blend_sub"; break;
            case godot::BaseMaterial3D::BLEND_MODE_MUL: index = 3; blend = "blend_mul"; break;
            default: break;
        }
        if (!textured && index < 2) {
            line -> set_material_mode(index == 1 ? godot::LineBase3D::MATERIAL_MODE_ADD : godot::LineBase3D::MATERIAL_MODE_MIX);
            return;
        }

        auto& material = cache[textured ? 1 : 0][index];
        if (material.is_null()) material = make_material(blend, textured);
        if (textured) material -> set_shader_parameter("albedo_texture", texture);
        line -> set_material(material);
        line -> set_material_mode(godot::LineBase3D::MATERIAL_MODE_CUSTOM);
    }

    // Setting `emitting` to true wipes the trail, so it is only touched when the effective state changes
    void Trail::apply_emitting() {
        const bool state = active && enabled;
        if (applied == state) return;
        applied = state;
        line -> set_emitting(state);
    }

    // Hidden or culled: drop the trail so no stale one shows on return
    void Trail::set_active(bool state) {
        if (active == state) return;
        active = state;
        if (!state) line -> clear();
        has_last = false;
        apply_emitting();
    }

    // Hooks //
    void Trail::_process(double delta) {
        // Hidden (dimension, visibility): nothing to draw and no stale trail to show on return
        if (!is_visible_in_tree()) {
            set_active(false);
            return;
        }

        // Particle distance setting: past (camera far x multiplier) from the camera the trail is skipped.
        // At 100% there is no extra limit, the camera far plane stays the only one
        const float mult = Engine::MainMenu::get_particle_distance();
        if (mult < 1.0f) {
            auto camera = Engine::Camera::get_active();
            if (camera) {
                const float range = camera -> get_far()*mult;
                if (get_global_position().distance_squared_to(camera -> get_global_position()) > range*range) {
                    set_active(false);
                    return;
                }
            }
        }
        set_active(true);

        // Teleport: break the trail instead of stretching it across the jump
        const godot::Vector3 head = get_global_position();
        if (has_last && head.distance_to(last_position) > TELEPORT) line -> clear();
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
        trail -> line -> set_min_section_length(MIN_SECTION_LENGTH);
        trail -> line -> set_mesh_alignment(godot::LineBase3D::MESH_ALIGNMENT_BILLBOARD);
        trail -> line -> set_cast_shadows_setting(godot::GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
        trail -> apply_shape();
        trail -> apply_colors();
        trail -> apply_material();
        trail -> add_child(trail -> line);

        trail -> set_process(true);
        Engine::Core::get_singleton() -> add_child(trail);
        return trail;
    }

    void Trail::destroy() {
        queue_free();
    }

    // Drops the current trail, e.g. after repositioning the node
    void Trail::clear() {
        has_last = false;
        if (line) line -> clear();
    }

    void Trail::reset_material() {
        custom.unref();
        texture.unref();
        apply_material();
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

    godot::BaseMaterial3D::BlendMode Trail::get_blend_mode() const {
        return blend_mode;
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
        apply_colors();
    }

    void Trail::set_blend_mode(godot::BaseMaterial3D::BlendMode mode) {
        blend_mode = mode;
        apply_material();
    }

    void Trail::set_emitting(bool state) {
        enabled = state;
        apply_emitting();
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
        apply_material();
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
        apply_material();
    }
}
#endif