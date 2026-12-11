/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: collision_shape.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Collision Shape Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Engine/public/collision_shape.h>


/////////////////////////////////////
// Vital: Engine: Collision_Shape //
/////////////////////////////////////

// TODO: Improve
namespace Vital::Engine {
    // Helpers //
    #if defined(VSDK_Client)
    void Collision_Shape::Internal::add_ring(godot::PackedVector3Array& points, float radius, float y, int plane, int segments) {
        for (int i = 0; i < segments; i++) {
            float a0 = (float)i / segments * 6.28318530717958647692f;
            float a1 = (float)(i + 1) / segments * 6.28318530717958647692f;
            godot::Vector3 p0, p1;
            if (plane == 0) {
                p0 = godot::Vector3(std::cos(a0) * radius, y, std::sin(a0) * radius);
                p1 = godot::Vector3(std::cos(a1) * radius, y, std::sin(a1) * radius);
            }
            else if (plane == 1) {
                p0 = godot::Vector3(std::cos(a0) * radius, std::sin(a0) * radius + y, 0);
                p1 = godot::Vector3(std::cos(a1) * radius, std::sin(a1) * radius + y, 0);
            }
            else {
                p0 = godot::Vector3(0, std::sin(a0) * radius + y, std::cos(a0) * radius);
                p1 = godot::Vector3(0, std::sin(a1) * radius + y, std::cos(a1) * radius);
            }
            points.push_back(p0);
            points.push_back(p1);
        }
    }

    void Collision_Shape::Internal::add_half_ring(godot::PackedVector3Array& points, float radius, float center_y, int plane, bool upper, int segments) {
        float start = upper ? 0.0f : 3.14159265358979323846f;
        float end   = upper ? 3.14159265358979323846f : 6.28318530717958647692f;
        for (int i = 0; i < segments; i++) {
            float a0 = start + (end - start) * (float)i / segments;
            float a1 = start + (end - start) * (float)(i + 1) / segments;
            godot::Vector3 p0, p1;
            if (plane == 1) {
                p0 = godot::Vector3(std::cos(a0) * radius, std::sin(a0) * radius + center_y, 0);
                p1 = godot::Vector3(std::cos(a1) * radius, std::sin(a1) * radius + center_y, 0);
            }
            else {
                p0 = godot::Vector3(0, std::sin(a0) * radius + center_y, std::cos(a0) * radius);
                p1 = godot::Vector3(0, std::sin(a1) * radius + center_y, std::cos(a1) * radius);
            }
            points.push_back(p0);
            points.push_back(p1);
        }
    }
    #endif

    #if defined(VSDK_Client)
    godot::Ref<godot::ArrayMesh> Collision_Shape::Internal::build_wireframe_mesh(const godot::Ref<godot::Shape3D>& shape, const godot::Color& color) {
        godot::PackedVector3Array points;
        if (auto box = godot::Object::cast_to<godot::BoxShape3D>(shape.ptr())) {
            auto s = box -> get_size() * 0.5f;
            godot::Vector3 corners[8] = {
                {-s.x,-s.y,-s.z}, { s.x,-s.y,-s.z}, { s.x,-s.y, s.z}, {-s.x,-s.y, s.z},
                {-s.x, s.y,-s.z}, { s.x, s.y,-s.z}, { s.x, s.y, s.z}, {-s.x, s.y, s.z}
            };
            int edges[12][2] = {{0,1},{1,2},{2,3},{3,0}, {4,5},{5,6},{6,7},{7,4}, {0,4},{1,5},{2,6},{3,7}};
            for (auto& e : edges) {
                points.push_back(corners[e[0]]);
                points.push_back(corners[e[1]]);
            }
        }
        else if (auto sphere = godot::Object::cast_to<godot::SphereShape3D>(shape.ptr())) {
            float r = static_cast<float>(sphere -> get_radius());
            add_ring(points, r, 0, 0);
            add_ring(points, r, 0, 1);
            add_ring(points, r, 0, 2);
        }
        else if (auto capsule = godot::Object::cast_to<godot::CapsuleShape3D>(shape.ptr())) {
            float r      = static_cast<float>(capsule -> get_radius());
            float half_h = std::max<float>(static_cast<float>(capsule -> get_height()) * 0.5f - r, 0.0f);
            add_ring(points, r,  half_h, 0);
            add_ring(points, r, -half_h, 0);
            add_half_ring(points, r,  half_h, 1, true);
            add_half_ring(points, r,  half_h, 2, true);
            add_half_ring(points, r, -half_h, 1, false);
            add_half_ring(points, r, -half_h, 2, false);
            float side_pts[4][2] = {{r,0},{-r,0},{0,r},{0,-r}};
            for (auto& p : side_pts) {
                points.push_back(godot::Vector3(p[0],  half_h, p[1]));
                points.push_back(godot::Vector3(p[0], -half_h, p[1]));
            }
        }
        else if (auto cylinder = godot::Object::cast_to<godot::CylinderShape3D>(shape.ptr())) {
            float r      = static_cast<float>(cylinder -> get_radius());
            float half_h = static_cast<float>(cylinder -> get_height()) * 0.5f;
            add_ring(points, r,  half_h, 0);
            add_ring(points, r, -half_h, 0);
            float side_pts[4][2] = {{r,0},{-r,0},{0,r},{0,-r}};
            for (auto& p : side_pts) {
                points.push_back(godot::Vector3(p[0],  half_h, p[1]));
                points.push_back(godot::Vector3(p[0], -half_h, p[1]));
            }
        }
        else if (auto convex = godot::Object::cast_to<godot::ConvexPolygonShape3D>(shape.ptr())) {
            auto pts = convex -> get_points();
            for (int i = 0; i < pts.size(); i++) {
                for (int j = i + 1; j < pts.size() && j < i + 4; j++) {
                    points.push_back(pts[i]);
                    points.push_back(pts[j]);
                }
            }
        }
        else if (auto concave = godot::Object::cast_to<godot::ConcavePolygonShape3D>(shape.ptr())) {
            auto faces = concave -> get_faces();
            for (int i = 0; i + 2 < faces.size(); i += 3) {
                points.push_back(faces[i]);     points.push_back(faces[i + 1]);
                points.push_back(faces[i + 1]); points.push_back(faces[i + 2]);
                points.push_back(faces[i + 2]); points.push_back(faces[i]);
            }
        }

        godot::Ref<godot::ArrayMesh> mesh;
        mesh.instantiate();
        if (points.size() > 0) {
            godot::Array arrays;
            arrays.resize(godot::Mesh::ARRAY_MAX);
            arrays[godot::Mesh::ARRAY_VERTEX] = points;
            mesh -> add_surface_from_arrays(godot::Mesh::PRIMITIVE_LINES, arrays);
            godot::Ref<godot::StandardMaterial3D> material;
            material.instantiate();
            material -> set_shading_mode(godot::StandardMaterial3D::SHADING_MODE_UNSHADED);
            material -> set_albedo(color);
            mesh -> surface_set_material(0, material);
        }
        return mesh;
    }
    #endif

    godot::Ref<godot::ConvexPolygonShape3D> Collision_Shape::Internal::build_convex_shape(godot::MeshInstance3D* mesh) {
        if (!mesh || !mesh -> get_mesh().is_valid()) return {};
        godot::PackedVector3Array verts;
        for (int s = 0; s < mesh -> get_mesh() -> get_surface_count(); s++) {
            auto arrays = mesh -> get_mesh() -> surface_get_arrays(s);
            auto surface_verts = static_cast<godot::PackedVector3Array>(arrays[godot::Mesh::ARRAY_VERTEX]);
            for (int i = 0; i < surface_verts.size(); i++) verts.push_back(surface_verts[i]);
        }
        godot::Ref<godot::ConvexPolygonShape3D> shape;
        shape.instantiate();
        shape -> set_points(verts);
        return shape;
    }

    godot::Ref<godot::ConcavePolygonShape3D> Collision_Shape::Internal::build_concave_shape(godot::MeshInstance3D* mesh) {
        if (!mesh || !mesh -> get_mesh().is_valid()) return {};
        godot::PackedVector3Array faces;
        for (int s = 0; s < mesh -> get_mesh() -> get_surface_count(); s++) {
            auto arrays = mesh -> get_mesh() -> surface_get_arrays(s);
            auto verts = static_cast<godot::PackedVector3Array>(arrays[godot::Mesh::ARRAY_VERTEX]);
            if (arrays[godot::Mesh::ARRAY_INDEX].get_type() != godot::Variant::NIL) {
                auto indices = static_cast<godot::PackedInt32Array>(arrays[godot::Mesh::ARRAY_INDEX]);
                for (int i = 0; i + 2 < indices.size(); i += 3) {
                    faces.push_back(verts[indices[i]]);
                    faces.push_back(verts[indices[i + 1]]);
                    faces.push_back(verts[indices[i + 2]]);
                }
            }
            else {
                for (int i = 0; i < verts.size(); i++) faces.push_back(verts[i]);
            }
        }
        godot::Ref<godot::ConcavePolygonShape3D> shape;
        shape.instantiate();
        shape -> set_faces(faces);
        shape -> set_backface_collision_enabled(true);
        return shape;
    }

    godot::Ref<godot::Shape3D> Collision_Shape::Internal::build_shape(godot::MeshInstance3D* mesh, const std::string& type) {
        if (type == "concave") return build_concave_shape(mesh);
        return build_convex_shape(mesh);
    }

    godot::Array Collision_Shape::Internal::pack_mesh_ref(const std::string& model_name, Collision_Shape::MeshRefMode mode, const std::vector<Collision_Shape::MeshEntry>& entries) {
        godot::Array params;
        params.push_back(Tool::to_godot_string(model_name));
        params.push_back(static_cast<int>(mode));
        for (const auto& entry : entries) {
            const auto euler = entry.xform.basis.get_euler();
            params.push_back(Tool::to_godot_string(entry.component));
            params.push_back(godot::String(entry.type == "concave" ? "concave" : "convex"));
            params.push_back(entry.xform.origin.x);
            params.push_back(entry.xform.origin.y);
            params.push_back(entry.xform.origin.z);
            params.push_back(godot::Math::rad_to_deg(euler.x));
            params.push_back(godot::Math::rad_to_deg(euler.y));
            params.push_back(godot::Math::rad_to_deg(euler.z));
        }
        return params;
    }

    bool Collision_Shape::Internal::unpack_mesh_ref(const godot::Array& params, std::string& model_name, Collision_Shape::MeshRefMode& mode, std::vector<Collision_Shape::MeshEntry>& entries) {
        constexpr int header_size = 2;      // model_name, mode
        constexpr int entry_size = 8;       // component, type, position xyz, rotation xyz
        if (params.size() < header_size || params[0].get_type() != godot::Variant::STRING) return false;
        const int raw_mode = (int)params[1];
        if (raw_mode != static_cast<int>(Collision_Shape::MeshRefMode::Single) && raw_mode != static_cast<int>(Collision_Shape::MeshRefMode::Children)) return false;
        model_name = Tool::to_std_string((godot::String)params[0]);
        mode = static_cast<Collision_Shape::MeshRefMode>(raw_mode);
        entries.clear();
        for (int i = header_size; i + entry_size <= params.size(); i += entry_size) {
            Collision_Shape::MeshEntry entry;
            entry.component = Tool::to_std_string((godot::String)params[i]);
            entry.type = Tool::to_std_string((godot::String)params[i + 1]);
            const godot::Vector3 position((float)params[i + 2], (float)params[i + 3], (float)params[i + 4]);
            const godot::Vector3 rotation(godot::Math::deg_to_rad((float)params[i + 5]), godot::Math::deg_to_rad((float)params[i + 6]), godot::Math::deg_to_rad((float)params[i + 7]));
            entry.xform = godot::Transform3D(godot::Basis::from_euler(rotation), position);
            entries.push_back(std::move(entry));
        }
        return true;
    }
}

namespace Vital::Engine {
    // Instantiators //
    Collision_Shape::Collision_Shape() {
        #if defined(VSDK_Client)
        {
            std::lock_guard<std::mutex> lock(mutex);
            buffer.insert(this);
        }
        if (debug_all) set_debug_visible(true);
        #endif
    }

    Collision_Shape::~Collision_Shape() {
        #if defined(VSDK_Client)
        std::lock_guard<std::mutex> lock(mutex);
        buffer.erase(this);
        #endif
    }


    // Helpers //
    #if defined(VSDK_Client)
    void Collision_Shape::refresh_debug_mesh() {
        if (!debug_mesh || !current_shape.is_valid()) return;
        auto color = is_replicated() ? debug_replicated_color : debug_local_color;
        debug_mesh -> set_mesh(Internal::build_wireframe_mesh(current_shape, color));
    }
    #endif


    // Hooks //
    void Collision_Shape::_notification(int what) {
        if (what == NOTIFICATION_PREDELETE) Tool::Event::emit("entity:unspawn", Tool::Stack({this}));
    }


    // Managers //
    Collision_Shape* Collision_Shape::create(godot::Node3D* body, bool remote) {
        auto collision = memnew(Collision_Shape);
        if (body) body -> add_child(collision);
        else Engine::Core::get_singleton() -> add_child(collision);
        Tool::Event::emit("entity:spawn", Tool::Stack({collision, remote}));
        return collision;
    }

    Collision_Shape* Collision_Shape::find_or_create(godot::Node3D* body, bool remote) {
        auto* collision = find(body);
        return collision ? collision : create(body, remote);
    }

    void Collision_Shape::destroy_others(godot::Node* body, Collision_Shape* keep) {
        // Per-mesh shapes may be nested under `keep` (old hierarchy) or directly under the body (current hierarchy)
        for (auto* parent : std::initializer_list<godot::Node*>{ keep, body }) {
            if (!parent) continue;
            for (int i = parent -> get_child_count() - 1; i >= 0; i--) {
                auto* child = godot::Object::cast_to<Collision_Shape>(parent -> get_child(i));
                if (child && child != keep) child -> destroy();
            }
        }
    }

    void Collision_Shape::destroy() {
        clear_mesh_children();
        queue_free();
    }

    void Collision_Shape::assign_shape(godot::Ref<godot::Shape3D> shape) {
        clear_mesh_children();
        mesh_ref.clear();
        set_shape(shape);
        #if defined(VSDK_Client)
        current_shape = shape;
        refresh_debug_mesh();
        #endif
    }

    void Collision_Shape::assign_shape(godot::Ref<godot::Shape3D> shape, const godot::Transform3D& xform) {
        // Force shape-owner registration: enable, assign, transform, then toggle disabled so Godot
        // re-binds the shape to its body even when everything is applied in the same tick as add_child.
        set_disabled(false);
        assign_shape(shape);
        set_transform(xform);
        set_disabled(true);
        set_disabled(false);
    }

    void Collision_Shape::add_mesh_child(Collision_Shape* child) {
        if (child) mesh_children.push_back(godot::ObjectID(child -> get_instance_id()));
    }

    void Collision_Shape::clear_mesh_children() {
        for (auto id : mesh_children) {
            auto* child = godot::Object::cast_to<Collision_Shape>(godot::ObjectDB::get_instance(id));
            if (child) child -> destroy();
        }
        mesh_children.clear();
    }


    // Checkers //
    bool Collision_Shape::is_replicated() const {
        return get_parent_net_id() > 0;
    }

    #if defined(VSDK_Client)
    bool Collision_Shape::is_debug_visible() const {
        return debug_mesh && debug_mesh -> is_visible();
    }

    bool Collision_Shape::is_debug_all() {
        return debug_all;
    }
    #endif


    // Getters //
    uint32_t Collision_Shape::get_parent_net_id() const {
        return Engine::get_parent_net_id(this);
    }

    Collision_Shape* Collision_Shape::find(godot::Node* body) {
        if (!body) return nullptr;
        for (int i = 0; i < body -> get_child_count(); i++) {
            if (auto* collision = godot::Object::cast_to<Collision_Shape>(body -> get_child(i))) return collision;
        }
        return nullptr;
    }


    // Setters //
    #if defined(VSDK_Client)
    void Collision_Shape::set_debug_visible(bool state) {
        if (state) {
            if (!debug_mesh) {
                debug_mesh = memnew(godot::MeshInstance3D);
                add_child(debug_mesh);
            }
            debug_mesh -> set_visible(true);
            refresh_debug_mesh();
        }
        else if (debug_mesh) debug_mesh -> set_visible(false);
    }

    void Collision_Shape::set_debug_all(bool state) {
        debug_all = state;
        std::lock_guard<std::mutex> lock(mutex);
        for (auto shape : buffer) shape -> set_debug_visible(state);
    }
    #endif
}
