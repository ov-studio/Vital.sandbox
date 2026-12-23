/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: vehicle_wheel.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Vehicle Wheel Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Engine/public/vehicle_wheel.h>


///////////////////////////////////
// Vital: Engine: Vehicle_Wheel //
///////////////////////////////////

namespace Vital::Engine {
    // Helpers //
    #if defined(VSDK_Client)
    void Vehicle_Wheel::Internal::debug_line(godot::ImmediateMesh* mesh, const godot::Vector3& a, const godot::Vector3& b, const godot::Color& color_a, const godot::Color& color_b) {
        mesh -> surface_set_color(color_a);
        mesh -> surface_add_vertex(a);
        mesh -> surface_set_color(color_b);
        mesh -> surface_add_vertex(b);
    }

    void Vehicle_Wheel::Internal::debug_line(godot::ImmediateMesh* mesh, const godot::Vector3& a, const godot::Vector3& b, const godot::Color& color) {
        debug_line(mesh, a, b, color, color);
    }

    void Vehicle_Wheel::Internal::debug_tick(godot::ImmediateMesh* mesh, const godot::Vector3& point, const godot::Vector3& axis, float half_size, const godot::Color& color) {
        debug_line(mesh, point - axis * half_size, point + axis * half_size, color);
    }

    void Vehicle_Wheel::Internal::debug_cross(godot::ImmediateMesh* mesh, const godot::Vector3& center, float size, const godot::Color& color) {
        debug_line(mesh, center - godot::Vector3(size, 0, 0), center + godot::Vector3(size, 0, 0), color);
        debug_line(mesh, center - godot::Vector3(0, size, 0), center + godot::Vector3(0, size, 0), color);
        debug_line(mesh, center - godot::Vector3(0, 0, size), center + godot::Vector3(0, 0, size), color);
    }

    void Vehicle_Wheel::Internal::update_debug(Vehicle_Wheel* wheel) {
        if (!wheel -> debug_visible || !wheel -> debug_wheel.node || !wheel -> debug_suspension.node || !wheel -> is_inside_tree()) return;

        const float radius = static_cast<float>(wheel -> get_radius());
        const bool contact = wheel -> is_in_contact();
        const float skid = std::clamp(static_cast<float>(wheel -> get_skidinfo()), 0.0f, 1.0f);
        {
            const godot::Color ring_color = contact ? debug_skid_color.lerp(debug_grip_color, skid) : debug_airborne_color;
            const int segments = 32;
            const int spokes = 6;
            const float axle_half = std::max(0.1f, radius * 0.35f);
            auto rim = [&](float angle) { return godot::Vector3(0, std::cos(angle) * radius, std::sin(angle) * radius); };
            auto mesh = wheel -> debug_wheel.mesh.ptr();
            mesh -> clear_surfaces();
            mesh -> surface_begin(godot::Mesh::PRIMITIVE_LINES, wheel -> debug_material);
            for (int i = 0; i < segments; i++) debug_line(mesh, rim((float)i / segments * godot::Math::TAU), rim((float)(i + 1) / segments * godot::Math::TAU), ring_color);
            for (int i = 0; i < spokes; i++) debug_line(mesh, godot::Vector3(), rim((float)i / spokes * godot::Math::TAU), i == 0 ? debug_spoke_color : ring_color);
            debug_line(mesh, godot::Vector3(-axle_half, 0, 0), godot::Vector3(axle_half, 0, 0), debug_axle_color);
            mesh -> surface_end();
        }

        auto parent = godot::Object::cast_to<godot::Node3D>(wheel -> get_parent());
        if (!parent || !wheel -> rest_transform) {
            wheel -> debug_suspension.node -> set_visible(false);
            return;
        }
        wheel -> debug_suspension.node -> set_visible(true);

        const auto& rest_xform = *wheel -> rest_transform;
        const godot::Vector3 hard_point = rest_xform.origin;
        const godot::Transform3D node_xform = parent -> get_global_transform() * godot::Transform3D(godot::Basis(), hard_point);
        wheel -> debug_suspension.node -> set_global_transform(node_xform);

        const godot::Vector3 dir = -rest_xform.basis.get_column(1).normalized();
        const godot::Vector3 axle = rest_xform.basis.get_column(0).normalized();
        const float rest = static_cast<float>(wheel -> get_suspension_rest_length());
        const float travel = static_cast<float>(wheel -> get_suspension_travel());
        const godot::Vector3 center = wheel -> get_position() - hard_point;
        const float length = center.dot(dir);
        const float compression = travel > 0.0001f ? std::clamp((rest - length) / travel, 0.0f, 1.0f) : 0.0f;
        const godot::Color spring_color = debug_spring_rest_color.lerp(debug_spring_compressed_color, compression);

        auto mesh = wheel -> debug_suspension.mesh.ptr();
        mesh -> clear_surfaces();
        mesh -> surface_begin(godot::Mesh::PRIMITIVE_LINES, wheel -> debug_material);
        debug_cross(mesh, godot::Vector3(), 0.08f, debug_anchor_color);

        const godot::Vector3 ray_end = dir * (rest + radius);
        debug_line(mesh, godot::Vector3(), ray_end, debug_ray_color);
        debug_tick(mesh, ray_end, axle, 0.06f, debug_ray_color);

        const godot::Vector3 travel_offset = axle * 0.08f;
        const godot::Vector3 travel_min = dir * (rest - travel) + travel_offset;
        const godot::Vector3 travel_max = dir * rest + travel_offset;
        debug_line(mesh, travel_min, travel_max, debug_travel_color);
        debug_tick(mesh, travel_min, axle, 0.04f, debug_travel_color);
        debug_tick(mesh, travel_max, axle, 0.04f, debug_travel_color);
        debug_line(mesh, godot::Vector3(), center, spring_color);
        debug_cross(mesh, center, 0.06f, spring_color);
        if (contact) {
            const godot::Transform3D inverse = node_xform.affine_inverse();
            const godot::Vector3 point = inverse.xform(wheel -> get_contact_point());
            const godot::Vector3 normal = inverse.basis.xform(wheel -> get_contact_normal()).normalized();
            debug_line(mesh, center, point, debug_radius_color);
            debug_cross(mesh, point, 0.08f, debug_contact_color);
            debug_line(mesh, point, point + normal * 0.5f, debug_contact_color, debug_normal_color);
        }
        mesh -> surface_end();
    }
    #endif
}

namespace Vital::Engine {
    // Instantiators //
    Vehicle_Wheel::Vehicle_Wheel() {
        #if defined(VSDK_Client)
        std::lock_guard<std::mutex> lock(mutex);
        buffer.insert(this);
        #endif
    }

    Vehicle_Wheel::~Vehicle_Wheel() {
        #if defined(VSDK_Client)
        std::lock_guard<std::mutex> lock(mutex);
        buffer.erase(this);
        #endif
    }


    // Hooks //
    void Vehicle_Wheel::_notification(int what) {
        #if defined(VSDK_Client)
        if (what == NOTIFICATION_ENTER_TREE) {
            if (godot::Object::cast_to<godot::VehicleBody3D>(get_parent())) rest_transform = get_transform();
            else rest_transform.reset();
            if (debug_all && !debug_visible) set_debug_visible(true);
        }
        #endif
        if (what == NOTIFICATION_PREDELETE) Tool::Event::emit("entity:unspawn", Tool::Stack({this}));
    }

    #if defined(VSDK_Client)
    void Vehicle_Wheel::_process(double delta) {
        Internal::update_debug(this);
    }
    #endif


    // Managers //
    Vehicle_Wheel* Vehicle_Wheel::create(godot::Node3D* body) {
        auto wheel = memnew(Vehicle_Wheel);
        if (body) body -> add_child(wheel);
        else Engine::Core::get_singleton() -> add_child(wheel);
        if (auto vehicle = godot::Object::cast_to<godot::VehicleBody3D>(body)) wheel -> set_brake(vehicle -> get_brake());
        wheel -> sync();
        Tool::Event::emit("entity:spawn", Tool::Stack({wheel, false}));
        return wheel;
    }

    void Vehicle_Wheel::destroy() {
        queue_free();
    }

    void Vehicle_Wheel::refresh() {
        const godot::ObjectID oid(get_instance_id());
        Engine::Core::get_singleton() -> execute([oid]() {
            auto wheel = godot::Object::cast_to<Vehicle_Wheel>(godot::ObjectDB::get_instance(oid));
            if (!wheel || !wheel -> is_inside_tree()) return;
            auto parent = wheel -> get_parent();
            if (!parent) return;
            const int index = wheel -> get_index();
            parent -> remove_child(wheel);
            parent -> add_child(wheel);
            parent -> move_child(wheel, index);
        });
    }

    void Vehicle_Wheel::sync() {
        auto vehicle = godot::Object::cast_to<godot::VehicleBody3D>(get_parent());
        if (!vehicle) return;
        if (is_used_as_traction()) set_engine_force(vehicle -> get_engine_force());
        if (is_used_as_steering()) set_steering(vehicle -> get_steering());
    }


    // Checkers //
    #if defined(VSDK_Client)
    bool Vehicle_Wheel::is_debug_visible() const {
        return debug_visible;
    }

    bool Vehicle_Wheel::is_debug_all() {
        return debug_all;
    }
    #endif


    // Getters //
    int Vehicle_Wheel::get_wheel_id() const {
        return wheel_id;
    }

    uint32_t Vehicle_Wheel::get_parent_net_id() const {
        return Engine::get_parent_net_id(this);
    }


    // Setters //
    void Vehicle_Wheel::set_wheel_id(int index) {
        wheel_id = index;
    }

    #if defined(VSDK_Client)
    void Vehicle_Wheel::set_debug_visible(bool state) {
        debug_visible = state;
        if (state) {
            if (!debug_material.is_valid()) {
                debug_material.instantiate();
                debug_material -> set_shading_mode(godot::StandardMaterial3D::SHADING_MODE_UNSHADED);
                debug_material -> set_flag(godot::StandardMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
                debug_material -> set_flag(godot::StandardMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
                debug_material -> set_albedo(godot::Color(1, 1, 1));
                debug_material -> set_render_priority(64);
            }

            auto make_layer = [&](Debug_Layer& layer, const char* name, bool top_level) {
                if (layer.node) return;
                layer.mesh.instantiate();
                layer.node = memnew(godot::MeshInstance3D);
                layer.node -> set_name(name);
                layer.node -> set_mesh(layer.mesh);
                layer.node -> set_cast_shadows_setting(godot::GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
                if (top_level) layer.node -> set_as_top_level(true);
                add_child(layer.node);
            };
            make_layer(debug_wheel, "__debug_wheel", false);
            make_layer(debug_suspension, "__debug_suspension", true);
        }
        for (auto layer : {&debug_wheel, &debug_suspension}) if (layer -> node) layer -> node -> set_visible(state);
        set_process(state);
        if (state) Internal::update_debug(this);
    }

    void Vehicle_Wheel::set_debug_all(bool state) {
        debug_all = state;
        std::lock_guard<std::mutex> lock(mutex);
        for (auto wheel : buffer) wheel -> set_debug_visible(state);
    }
    #endif
}
