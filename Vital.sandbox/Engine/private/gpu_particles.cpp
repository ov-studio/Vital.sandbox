/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: gpu_particles.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 11/10/2026
     Desc: GPU Particles Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#if defined(VSDK_Client)
#include <Vital.sandbox/Engine/public/gpu_particles.h>
#include <Vital.sandbox/Engine/public/camera.h>
#include <Vital.sandbox/Engine/public/mainmenu.h>


///////////////////////////////////
// Vital: Engine: GPU_Particles //
///////////////////////////////////

// TODO: Improve
namespace Vital::Engine {
    // Internal //
    // Far plane of the active camera (already includes the draw distance), looked up once per frame for all emitters
    float GPU_Particles::Internal::get_reference_clip() {
        static uint64_t frame = UINT64_MAX;
        static float clip = 0.0f;
        const uint64_t current = godot::Engine::get_singleton() -> get_process_frames();
        if (current != frame) {
            frame = current;
            auto* camera = Engine::Camera::get_active();
            clip = camera ? camera -> get_far() : 0.0f;
        }
        return clip;
    }

    // Keeps the shared height field collider around the camera, once per frame. The collider re-renders the level from
    // above every time it moves, so it moves in coarse steps (2 m sideways, 4 m up and down, a small part of its size)
    // instead of following the camera texel by texel: that would redraw the whole level almost every frame while walking.
    // It also keeps the collision surface from shimmering
    void GPU_Particles::Internal::update_world_collider() {
        if (!world_collider) return;
        static uint64_t frame = UINT64_MAX;
        const uint64_t current = godot::Engine::get_singleton() -> get_process_frames();
        if (current == frame) return;
        frame = current;
        auto* camera = Engine::Camera::get_active();
        if (!camera) return;
        const godot::Vector3 position = camera -> get_global_position();
        const float step_x = std::max(2.0f, world_collider_size.x/(float)world_collider_resolution);
        const float step_z = std::max(2.0f, world_collider_size.z/(float)world_collider_resolution);
        const float step_y = 4.0f;
        world_collider -> set_global_position(godot::Vector3(
            std::floor(position.x/step_x + 0.5f)*step_x,
            std::floor(position.y/step_y + 0.5f)*step_y,
            std::floor(position.z/step_z + 0.5f)*step_z
        ));
    }

    // Particle distance setting: past (camera far x multiplier) Godot stops rendering the emitter.
    // At 100% the range is switched off, so the far plane stays the only limit.
    void GPU_Particles::Internal::sync_distance(GPU_Particles* particles) {
        const float mult = Engine::MainMenu::get_particle_distance();
        float range = 0.0f;
        if (mult < 1.0f) {
            const float clip = get_reference_clip();
            if (clip <= 0.0f) return;
            range = clip*mult;
        }
        if (range == particles -> distance_range) return;
        particles -> distance_range = range;
        particles -> set_visibility_range_end(range);
    }

    // An emission cycle started: fires "particle:emit"
    void GPU_Particles::Internal::notify_emit(GPU_Particles* particles) {
        particles -> was_emitting = true;
        if (particles -> emit_handler) particles -> emit_handler();
    }

    void GPU_Particles::Internal::apply_billboard(GPU_Particles* particles) {
        // Trail meshes orient themselves from the particle transform, so
        // material billboarding is forced off while trail mode is active
        particles -> material -> set_billboard_mode((particles -> billboard && !particles -> trail_mode) ? godot::BaseMaterial3D::BILLBOARD_PARTICLES : godot::BaseMaterial3D::BILLBOARD_DISABLED);
    }

    void GPU_Particles::Internal::apply_draw_passes(GPU_Particles* particles) {
        // Trail wins over custom meshes, which win over the default quad
        if (particles -> trail_mode) {
            particles -> set_draw_passes(1);
            particles -> set_draw_pass_mesh(0, particles -> ribbon);
        }
        else if (!particles -> meshes.empty()) {
            particles -> set_draw_passes((int32_t)particles -> meshes.size());
            for (int i = 0; i < (int)particles -> meshes.size(); i++) particles -> set_draw_pass_mesh(i, particles -> meshes[i]);
        }
        else {
            particles -> set_draw_passes(1);
            particles -> set_draw_pass_mesh(0, particles -> quad);
        }
    }

    void GPU_Particles::Internal::apply_material(GPU_Particles* particles) {
        // Quad and ribbon carry the built-in material themselves. Custom meshes keep
        // their own materials unless a texture was set, then the built-in material is forced
        if (particles -> draw_shader.is_valid()) particles -> set_material_override(particles -> draw_shader);
        else if (!particles -> trail_mode && !particles -> meshes.empty() && particles -> textured) particles -> set_material_override(particles -> material);
        else particles -> set_material_override(godot::Ref<godot::Material>());
    }
}

namespace Vital::Engine {
    // Hooks //
    void GPU_Particles::_process(double) {
        Internal::sync_distance(this);
        Internal::update_world_collider();

        // Emission started by anything that bypasses emit/burst/restart_emission (set_emitting from the
        // engine, preprocess, a one-shot restarting itself): picked up on the rising edge
        const bool emitting = is_emitting();
        if (emitting && !was_emitting) Internal::notify_emit(this);
        was_emitting = emitting;
    }


    // Managers //
    GPU_Particles* GPU_Particles::create() {
        auto particles = memnew(GPU_Particles);

        // Draw pass: a camera facing quad, tinted by the particle color
        particles -> quad.instantiate();
        particles -> quad -> set_size(godot::Vector2(1, 1));
        particles -> material.instantiate();
        particles -> material -> set_shading_mode(godot::BaseMaterial3D::SHADING_MODE_UNSHADED);
        particles -> material -> set_transparency(godot::BaseMaterial3D::TRANSPARENCY_ALPHA);
        particles -> material -> set_flag(godot::BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
        particles -> material -> set_cull_mode(godot::BaseMaterial3D::CULL_DISABLED);
        Internal::apply_billboard(particles);
        particles -> quad -> set_material(particles -> material);

        // Process pass: emits upwards so a bare create() is visible straight away
        particles -> process.instantiate();
        particles -> process -> set_direction(godot::Vector3(0, 1, 0));
        particles -> process -> set_spread(25.0f);
        particles -> process -> set_param_min(godot::ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 1.0f);
        particles -> process -> set_param_max(godot::ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 2.0f);
        particles -> process -> set_gravity(godot::Vector3(0, 0, 0));

        particles -> set_draw_passes(1);
        particles -> set_draw_pass_mesh(0, particles -> quad);
        particles -> set_process_material(particles -> process);

        // The default AABB is tiny: particles travelling outside of it get culled
        particles -> set_visibility_aabb(godot::AABB(godot::Vector3(-10, -10, -10), godot::Vector3(20, 20, 20)));
        particles -> set_cast_shadows_setting(godot::GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);

        // Visual layer 20: still seen by the main camera, but outside of the height field collider's mask (see Internal::WORLD_COLLIDER_MASK)
        particles -> set_layer_mask(Internal::EMITTER_LAYER_MASK);

        // Keeps the particle distance setting applied (see Internal::sync_distance) and watches for emission starts
        particles -> set_process(true);

        // Godot's own "finished" signal: only emitted by one-shot emitters, once every particle is gone
        particles -> connect("finished", godot::Callable(particles, "on_finished"));

        Engine::Core::get_singleton() -> add_child(particles);
        return particles;
    }

    void GPU_Particles::destroy() {
        // No signal may fire once the emitter is on its way out
        emit_handler = nullptr;
        finished_handler = nullptr;
        queue_free();
    }

    void GPU_Particles::emit() {
        // Already emitting: nothing started, so no signal
        const bool running = is_emitting();
        set_emitting(true);
        if (!running) Internal::notify_emit(this);
    }

    void GPU_Particles::restart_emission() {
        restart();
        Internal::notify_emit(this);
    }

    void GPU_Particles::burst() {
        set_one_shot(true);
        restart();
        set_emitting(true);
        Internal::notify_emit(this);
    }


    // Checkers //
    bool GPU_Particles::has_world_collision() {
        return Internal::world_collider != nullptr;
    }

    bool GPU_Particles::is_trail_mode() const {
        return trail_mode;
    }

    bool GPU_Particles::is_billboard() const {
        return billboard;
    }

    bool GPU_Particles::has_draw_shader() const {
        return draw_shader.is_valid();
    }

    bool GPU_Particles::has_mesh() const {
        return !meshes.empty();
    }


    // Getters //
    godot::Ref<godot::ParticleProcessMaterial> GPU_Particles::get_process_params() const {
        return process;
    }

    godot::Ref<godot::StandardMaterial3D> GPU_Particles::get_draw_material() const {
        return material;
    }

    godot::Vector2 GPU_Particles::get_draw_size() const {
        return quad -> get_size();
    }


    // Setters //
    void GPU_Particles::set_draw_size(const godot::Vector2& size) {
        quad -> set_size(size);
        if (ribbon.is_valid()) ribbon -> set_size(size.x);
    }

    void GPU_Particles::set_layer(Engine::Rendertarget* rendertarget) {
        if (!rendertarget) {
            set_layer_mask(Internal::EMITTER_LAYER_MASK);
            return;
        }
        rendertarget -> enable_3d();
        set_layer_mask(1u << rendertarget -> get_layer_bit());
    }

    void GPU_Particles::set_billboard(bool state) {
        billboard = state;
        Internal::apply_billboard(this);
    }

    void GPU_Particles::set_material(const godot::Ref<godot::Texture2D>& texture) {
        // A texture is shown through the built-in material, so it replaces any shader
        draw_shader.unref();
        textured = texture.is_valid();
        material -> set_texture(godot::BaseMaterial3D::TEXTURE_ALBEDO, texture);
        Internal::apply_material(this);
    }

    void GPU_Particles::set_material(Engine::Texture* texture) {
        if (!texture) return;
        texture -> heartbeat();
        set_material(godot::Ref<godot::Texture2D>(texture -> get_texture()));
    }

    void GPU_Particles::set_material(Engine::Rendertarget* rendertarget) {
        if (!rendertarget) return;
        set_material(godot::Ref<godot::Texture2D>(rendertarget -> get_texture()));
    }

    void GPU_Particles::set_material(Engine::Shader* shader) {
        if (!shader) return;
        if (shader -> get_mode() != Engine::Shader::Mode::Spatial) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, "shader must be created with the SPATIAL mode");
        draw_shader = shader -> create_surface_material(godot::Ref<godot::Material>());
        Internal::apply_material(this);
    }

    void GPU_Particles::set_material(const std::string& path) {
        try {
            auto texture = Engine::Texture::get_from_reference(path);
            if (!texture) texture = Engine::Image::create(path, path);
            set_material(texture);
        }
        catch (...) { std::rethrow_exception(std::current_exception()); }
    }

    void GPU_Particles::reset_material() {
        draw_shader.unref();
        textured = false;
        material -> set_texture(godot::BaseMaterial3D::TEXTURE_ALBEDO, godot::Ref<godot::Texture2D>());
        Internal::apply_material(this);
    }

    void GPU_Particles::set_mesh(Engine::Model* model, const std::string& component) {
        if (!model) return;
        std::vector<godot::Ref<godot::Mesh>> collected;
        if (!component.empty()) {
            auto node = model -> find_mesh_node(model, component);
            if (!node) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, fmt::format("component '{}' not found in model '{}'", component, model -> get_model_name()));
            if (node -> get_mesh().is_valid()) collected.push_back(node -> get_mesh());
        }
        else {
            for (const auto& path : model -> get_components()) {
                if ((int)collected.size() >= godot::GPUParticles3D::MAX_DRAW_PASSES) break;
                auto node = model -> find_mesh_node(model, path);
                if (node && node -> get_mesh().is_valid()) collected.push_back(node -> get_mesh());
            }
        }
        if (collected.empty()) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, fmt::format("model '{}' has no meshes to use (not loaded yet?)", model -> get_model_name()));
        if (trail_mode) set_trail(false, 0.0);
        meshes = collected;
        billboard = false;
        Internal::apply_billboard(this);
        Internal::apply_draw_passes(this);
        Internal::apply_material(this);
    }

    void GPU_Particles::reset_mesh() {
        meshes.clear();
        billboard = true;
        Internal::apply_billboard(this);
        Internal::apply_draw_passes(this);
        Internal::apply_material(this);
    }

    void GPU_Particles::set_color_ramp(const godot::Color& from, const godot::Color& to) {
        godot::Ref<godot::Gradient> gradient;
        gradient.instantiate();
        gradient -> set_color(0, from);
        gradient -> set_color(1, to);
        godot::Ref<godot::GradientTexture1D> ramp;
        ramp.instantiate();
        ramp -> set_gradient(gradient);
        process -> set_color_ramp(ramp);
    }

    void GPU_Particles::reset_color_ramp() {
        process -> set_color_ramp(godot::Ref<godot::Texture2D>());
    }

    void GPU_Particles::set_scale_curve(float from, float to) {
        godot::Ref<godot::Curve> curve;
        curve.instantiate();
        curve -> set_min_value(0.0f);
        curve -> set_max_value(std::max({from, to, 1.0f}));
        curve -> clear_points();
        curve -> add_point(godot::Vector2(0, from));
        curve -> add_point(godot::Vector2(1, to));
        godot::Ref<godot::CurveTexture> texture;
        texture.instantiate();
        texture -> set_curve(curve);
        process -> set_param_texture(godot::ParticleProcessMaterial::PARAM_SCALE, texture);
    }

    void GPU_Particles::reset_scale_curve() {
        process -> set_param_texture(godot::ParticleProcessMaterial::PARAM_SCALE, godot::Ref<godot::Texture2D>());
    }

    void GPU_Particles::set_trail(bool state, double lifetime) {
        if (state) {
            if (!ribbon.is_valid()) {
                ribbon.instantiate();
                ribbon -> set_size(quad -> get_size().x);
                ribbon -> set_sections(4);
                ribbon -> set_section_length(0.2f);
                ribbon -> set_section_segments(1);
                ribbon -> set_material(material);
            }
            trail_mode = true;
            material -> set_flag(godot::BaseMaterial3D::FLAG_PARTICLE_TRAILS_MODE, true);
            Internal::apply_billboard(this);
            Internal::apply_draw_passes(this);
            Internal::apply_material(this);
            set_transform_align(godot::GPUParticles3D::TRANSFORM_ALIGN_Z_BILLBOARD_Y_TO_VELOCITY);
            set_trail_lifetime(lifetime);
            set_trail_enabled(true);
        }
        else {
            set_trail_enabled(false);
            trail_mode = false;
            material -> set_flag(godot::BaseMaterial3D::FLAG_PARTICLE_TRAILS_MODE, false);
            Internal::apply_billboard(this);
            Internal::apply_draw_passes(this);
            Internal::apply_material(this);
            set_transform_align(godot::GPUParticles3D::TRANSFORM_ALIGN_DISABLED);
        }
    }

    void GPU_Particles::set_world_collision(bool state, const godot::Vector3& size, int resolution) {
        if (!state) {
            if (Internal::world_collider) {
                Internal::world_collider -> queue_free();
                Internal::world_collider = nullptr;
            }
            return;
        }
        // Height map sizes Godot offers: 256 << 0 ... 256 << 5
        int step = 0;
        while (step < 5 && (256 << step) < resolution) step++;
        Internal::world_collider_resolution = 256 << step;
        Internal::world_collider_size = godot::Vector3(std::max(size.x, 1.0f), std::max(size.y, 1.0f), std::max(size.z, 1.0f));
        if (!Internal::world_collider) {
            Internal::world_collider = memnew(godot::GPUParticlesCollisionHeightField3D);
            // Layers 1-19: the level and its models. Layer 20 is where the emitters live, layers 21-31 the output proxies
            Internal::world_collider -> set_heightfield_mask(Internal::WORLD_COLLIDER_MASK);
            Internal::world_collider -> set_follow_camera_enabled(false);
            Internal::world_collider -> set_update_mode(godot::GPUParticlesCollisionHeightField3D::UPDATE_MODE_WHEN_MOVED);
            Engine::Core::get_singleton() -> add_child(Internal::world_collider);
        }
        Internal::world_collider -> set_size(Internal::world_collider_size);
        Internal::world_collider -> set_resolution(static_cast<godot::GPUParticlesCollisionHeightField3D::Resolution>(step));
    }

    void GPU_Particles::set_collision(godot::ParticleProcessMaterial::CollisionMode mode, float bounce, float friction) {
        process -> set_collision_mode(mode);
        process -> set_collision_bounce(godot::Math::clamp(bounce, 0.0f, 1.0f));
        process -> set_collision_friction(godot::Math::clamp(friction, 0.0f, 1.0f));
    }

    void GPU_Particles::attach_sub_emitter(GPU_Particles* target, godot::ParticleProcessMaterial::SubEmitterMode mode, int amount, float frequency) {
        if (!target || target == this) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, "sub-emitter must be another emitter");
        amount = std::max(amount, 1);
        process -> set_sub_emitter_mode(mode);
        process -> set_sub_emitter_frequency(std::max(frequency, 0.01f));
        process -> set_sub_emitter_amount_at_start(amount);
        process -> set_sub_emitter_amount_at_end(amount);
        process -> set_sub_emitter_amount_at_collision(amount);
        process -> set_sub_emitter_keep_velocity(false);
        // The sub-emitter only ever emits what its parent spawns for it, never on its own
        target -> set_emitting(false);
        godot::GPUParticles3D::set_sub_emitter(get_path_to(target));
    }

    void GPU_Particles::detach_sub_emitter() {
        process -> set_sub_emitter_mode(godot::ParticleProcessMaterial::SUB_EMITTER_DISABLED);
        godot::GPUParticles3D::set_sub_emitter(godot::NodePath());
    }

    void GPU_Particles::set_emit_handler(std::function<void()> handler) {
        emit_handler = std::move(handler);
    }

    void GPU_Particles::set_finished_handler(std::function<void()> handler) {
        finished_handler = std::move(handler);
    }


    // Events //
    void GPU_Particles::on_finished() {
        // Every particle of a one-shot cycle is gone: fires "particle:finish"
        if (finished_handler) finished_handler();
    }
}
#endif
