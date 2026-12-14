/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: dimension.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Virtual Dimensions
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Engine/public/dimension.h>


/////////////////////////////////
// Vital: Engine: Dimension //
/////////////////////////////////

// TODO: Improve
namespace Vital::Engine {
    // Internal //
    void Dimension::Internal::clear(godot::Node* node) {
        if (node -> has_meta(Internal::META_DIMENSION)) node -> remove_meta(Internal::META_DIMENSION);
        for (int i = 0; i < node -> get_child_count(); i++) clear(node -> get_child(i));
    }

    // Currently active camera + its dimension
    Dimension::Internal::Viewer Dimension::Internal::get_viewer() {
        Viewer viewer;
        #if defined(VSDK_Client)
        auto root = Vital::Engine::Core::get_scene_root();
        auto camera = root ? root -> get_camera_3d() : nullptr;
        if (camera) {
            viewer.active = true;
            viewer.dimension = get(camera);
            viewer.camera = (uint64_t)camera -> get_instance_id();
        }
        #endif
        return viewer;
    }

    bool Dimension::Internal::is_visible(int dimension, const Viewer& viewer) {
        #if defined(VSDK_Client)
        return viewer.active && dimension == viewer.dimension;
        #else
        return true;
        #endif
    }

    // Physics space of a dimension (0 = the default world space)
    godot::RID Dimension::Internal::get_space(int dimension) {
        auto default_space = Vital::Engine::Core::get_singleton() -> get_viewport() -> get_world_3d() -> get_space();
        if (dimension <= 0 || dimension > LIMIT) return default_space;
        auto it = spaces.find(dimension);
        if (it != spaces.end()) return it -> second;
        auto server = godot::PhysicsServer3D::get_singleton();
        auto space = server -> space_create();
        server -> space_set_active(space, true);
        // A new space's default area starts empty: copy the default world's environment
        for (auto param : {godot::PhysicsServer3D::AREA_PARAM_GRAVITY, godot::PhysicsServer3D::AREA_PARAM_GRAVITY_VECTOR, godot::PhysicsServer3D::AREA_PARAM_LINEAR_DAMP, godot::PhysicsServer3D::AREA_PARAM_ANGULAR_DAMP}) {
            server -> area_set_param(space, param, server -> area_get_param(default_space, param));
        }
        spaces[dimension] = space;
        return space;
    }

    // Entering the tree resets a body to the default space, so this runs again after reparents
    void Dimension::Internal::apply_space(godot::CollisionObject3D* object, int dimension) {
        if (!object -> is_inside_tree()) return;
        auto server = godot::PhysicsServer3D::get_singleton();
        auto space = get_space(dimension);
        auto rid = object -> get_rid();
        if (godot::Object::cast_to<godot::Area3D>(object)) {
            if (server -> area_get_space(rid) != space) server -> area_set_space(rid, space);
        }
        else if (server -> body_get_space(rid) != space) server -> body_set_space(rid, space);
    }

    void Dimension::Internal::apply(godot::Node* node, const Viewer& viewer) {
        if (!node) return;
        auto dimension = get(node);
        #if defined(VSDK_Client)
        auto visible = is_visible(dimension, viewer);
        auto node_3d = godot::Object::cast_to<godot::Node3D>(node);
        if (node_3d && !godot::Object::cast_to<godot::Camera3D>(node)) {
            auto scope = has(node) || node -> get_parent() == Vital::Engine::Core::get_singleton();
            if (scope && !visible) {
                if (!node_3d -> has_meta(Internal::META_FORCE_HIDDEN)) {
                    node_3d -> set_meta(Internal::META_USER_VISIBLE, node_3d -> is_visible());
                    node_3d -> set_meta(Internal::META_FORCE_HIDDEN, true);
                }
                node_3d -> set_visible(false);
            }
            else if (node_3d -> has_meta(Internal::META_FORCE_HIDDEN)) {
                node_3d -> set_visible((bool)node_3d -> get_meta(Internal::META_USER_VISIBLE));
                node_3d -> remove_meta(Internal::META_FORCE_HIDDEN);
                node_3d -> remove_meta(Internal::META_USER_VISIBLE);
            }
        }
        if (auto player = godot::Object::cast_to<godot::AudioStreamPlayer3D>(node)) {
            if (!visible) {
                if (!player -> has_meta(Internal::META_FORCE_MUTED)) {
                    player -> set_meta(Internal::META_USER_VOLUME, player -> get_volume_linear());
                    player -> set_meta(Internal::META_FORCE_MUTED, true);
                }
                player -> set_volume_linear(0.0f);
            }
            else if (player -> has_meta(Internal::META_FORCE_MUTED)) {
                player -> set_volume_linear((float)player -> get_meta(Internal::META_USER_VOLUME));
                player -> remove_meta(Internal::META_FORCE_MUTED);
                player -> remove_meta(Internal::META_USER_VOLUME);
            }
        }
        #endif
        if (auto object = godot::Object::cast_to<godot::CollisionObject3D>(node)) apply_space(object, dimension);
        for (int i = 0; i < node -> get_child_count(); i++) apply(node -> get_child(i), viewer);
    }

    // Session end (disconnect / shutdown): frees every dimension physics space and resets the
    // refresh tracking. Objects still inside a dimension space are moved back to the default one
    // first, since freeing a space under live objects is physics-backend dependent. Anything that
    // survives is re-gated and re-spaced on the next refresh, spaces get recreated on demand.
    void Dimension::Internal::release(godot::Node* node, godot::RID default_space) {
        auto server = godot::PhysicsServer3D::get_singleton();
        if (auto object = godot::Object::cast_to<godot::CollisionObject3D>(node)) {
            if (object -> is_inside_tree()) {
                auto rid = object -> get_rid();
                if (godot::Object::cast_to<godot::Area3D>(object)) {
                    if (server -> area_get_space(rid) != default_space) server -> area_set_space(rid, default_space);
                }
                else if (server -> body_get_space(rid) != default_space) server -> body_set_space(rid, default_space);
            }
        }
        for (int i = 0; i < node -> get_child_count(); i++) release(node -> get_child(i), default_space);
    }

    // Applies not-yet-known Core children and forgets removed ones. Tracked by instance id, not by
    // child count: a removal and an addition in the same frame leave the count unchanged.
    void Dimension::Internal::sync_children(godot::Node* core, const Viewer& viewer, bool apply_new) {
        std::unordered_set<uint64_t> current;
        auto count = core -> get_child_count();
        current.reserve(count);
        for (int i = 0; i < count; i++) {
            auto child = core -> get_child(i);
            auto id = (uint64_t)child -> get_instance_id();
            current.insert(id);
            if (apply_new && !known.count(id)) apply(child, viewer);
        }
        known = std::move(current);
    }


    // Managers //
    // Re-evaluates rendering for node + descendants. Also called from Model::hydrate().
    void Dimension::apply(godot::Node* node) {
        Internal::apply(node, Internal::get_viewer());
    }

    // Called every frame from Core::_process and right after the active camera changes.
    // Client: full re-apply when the active camera, or its dimension, changes (incl. none).
    // Both: newly added Core children get gated / moved into their physics space.
    void Dimension::refresh() {
        auto core = Vital::Engine::Core::get_singleton();
        if (!core) return;
        #if defined(VSDK_Client)
        auto viewer = Internal::get_viewer();
        if (!Internal::refreshed || viewer.active != Internal::last_viewer.active || viewer.dimension != Internal::last_viewer.dimension || viewer.camera != Internal::last_viewer.camera) {
            Internal::refreshed = true;
            Internal::last_viewer = viewer;
            dirty = false;
            Internal::apply(core, viewer);
            Internal::sync_children(core, viewer, false);
            return;
        }
        #else
        Internal::Viewer viewer;
        #endif
        if (!dirty) return;
        dirty = false;
        Internal::sync_children(core, viewer);
    }

    void Dimension::reset() {
        auto server = godot::PhysicsServer3D::get_singleton();
        if (server && !Internal::spaces.empty()) {
            auto core = Vital::Engine::Core::get_singleton();
            auto viewport = core ? core -> get_viewport() : nullptr;
            auto world = viewport ? viewport -> get_world_3d() : godot::Ref<godot::World3D>();
            if (world.is_valid()) Internal::release(core, world -> get_space());
            for (auto& [dimension, space] : Internal::spaces) server -> free_rid(space);
        }
        Internal::spaces.clear();
        Internal::refreshed = false;
        dirty = true;
        Internal::known.clear();
        Internal::last_viewer = Internal::Viewer();
    }


    // Checkers //
    bool Dimension::has(godot::Node* node) {
        return node && node -> has_meta(Internal::META_DIMENSION);
    }

    // Takes a double so out-of-range Lua numbers are rejected before any int cast (NaN fails too)
    bool Dimension::is_valid(double dimension) {
        return dimension >= 0 && dimension <= LIMIT;
    }

    // Attached = parented to another entity. Only root entities (direct Core children) own a
    // dimension; attached ones always follow their parent, so a child can never split from it.
    bool Dimension::is_attached(godot::Node* node) {
        auto parent = node ? node -> get_parent() : nullptr;
        return parent && parent != Vital::Engine::Core::get_singleton();
    }

    // User-facing visible, aware of the force-hidden flag
    bool Dimension::is_node_visible(godot::Node3D* node) {
        return node -> has_meta(Internal::META_FORCE_HIDDEN) ? (bool)node -> get_meta(Internal::META_USER_VISIBLE) : node -> is_visible();
    }


    // Getters //
    int Dimension::get(godot::Node* node) {
        for (auto it = node; it; it = it -> get_parent()) {
            if (it -> has_meta(Internal::META_DIMENSION)) return (int)it -> get_meta(Internal::META_DIMENSION);
        }
        return 0;
    }

    // Read-only lookup for queries: never creates a space, an unused dimension has none (= nothing in it)
    godot::RID Dimension::find_space(int dimension) {
        if (dimension <= 0) return Vital::Engine::Core::get_singleton() -> get_viewport() -> get_world_3d() -> get_space();
        auto it = Internal::spaces.find(dimension);
        return it != Internal::spaces.end() ? it -> second : godot::RID();
    }

    float Dimension::get_player_volume(godot::AudioStreamPlayer3D* player) {
        return player -> has_meta(Internal::META_FORCE_MUTED) ? (float)player -> get_meta(Internal::META_USER_VOLUME) : player -> get_volume_linear();
    }


    // Setters //
    // Sets node's dimension and makes descendants follow it. INHERIT drops node's own override.
    void Dimension::set(godot::Node* node, int dimension) {
        if (dimension != INHERIT && !is_valid(dimension)) return;
        Internal::clear(node);
        if (dimension != INHERIT) node -> set_meta(Internal::META_DIMENSION, dimension);
        apply(node);
    }

    // Same as set, but leaves descendants' overrides alone (deferred network replay).
    void Dimension::assign(godot::Node* node, int dimension) {
        if (dimension != INHERIT && !is_valid(dimension)) return;
        if (dimension == INHERIT) {
            if (node -> has_meta(Internal::META_DIMENSION)) node -> remove_meta(Internal::META_DIMENSION);
        }
        else node -> set_meta(Internal::META_DIMENSION, dimension);
        apply(node);
    }

    // Only re-renders when this is the active camera (see refresh)
    void Dimension::set_camera_dimension(godot::Node* camera, int dimension) {
        set(camera, dimension);
        refresh();
    }

    // Force-hidden nodes only remember the value; it applies once they're shown again
    void Dimension::set_node_visible(godot::Node3D* node, bool visible) {
        if (node -> has_meta(Internal::META_FORCE_HIDDEN)) node -> set_meta(Internal::META_USER_VISIBLE, visible);
        else node -> set_visible(visible);
    }

    void Dimension::set_player_volume(godot::AudioStreamPlayer3D* player, float volume) {
        if (player -> has_meta(Internal::META_FORCE_MUTED)) player -> set_meta(Internal::META_USER_VOLUME, volume);
        else player -> set_volume_linear(volume);
    }
}
