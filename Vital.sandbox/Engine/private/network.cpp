/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: network.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Network Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Engine/public/network.h>
#include <Vital.sandbox/Engine/public/world.h>
#include <Vital.sandbox/Engine/public/model.h>
#include <Vital.sandbox/Engine/public/rigid_body.h>
#include <Vital.sandbox/Engine/public/static_body.h>
#include <Vital.sandbox/Engine/public/character_body.h>
#include <Vital.sandbox/Engine/public/animatable_body.h>
#include <Vital.sandbox/Engine/public/vehicle_body.h>
#include <Vital.sandbox/Engine/public/vehicle_wheel.h>
#include <Vital.sandbox/Engine/public/collision_shape.h>
#include <Vital.sandbox/API/physics/collision_shape.h>
#include <Vital.sandbox/Manager/public/network.h>
#include <Vital.sandbox/Manager/public/asset.h>


/////////////////////////////
// Vital: Engine: Network //
/////////////////////////////

// TODO: Improve?

namespace Vital::Engine {
    // Helpers //
    int Network::Internal::rpc_sender() {
        auto tree = godot::Object::cast_to<godot::SceneTree>(godot::Engine::get_singleton() -> get_main_loop());
        return tree ? tree -> get_multiplayer() -> get_remote_sender_id() : 0;
    }

    void Network::Internal::sync_world(int net_id, int value, bool dimension) {
        auto mgr = Manager::Network::get_singleton();
        if (!mgr) return;
        Engine::ISyncable* entity = mgr -> find_syncable((uint32_t)net_id);
        auto set_world = [&](godot::Node* node) {
            if (dimension) Engine::World::set_dimension(node, value);
            else Engine::World::set_interior(node, value);
        };
        #if defined(VSDK_Client)
        if (Internal::rpc_sender() != 1) return;
        if (!entity) {
            mgr -> defer_world_sync((uint32_t)net_id, value, dimension);
            return;
        }
        auto node = godot::Object::cast_to<godot::Node>(dynamic_cast<godot::Object*>(entity));
        if (node) set_world(node);
        #else
        const char* axis = dimension ? "dimension" : "interior";
        const char* method = dimension ? "on_sync_dimension" : "on_sync_interior";
        if (!entity) return;
        int sender = Internal::rpc_sender();
        if (sender != 0 && sender != entity -> get_sync_authority()) {
            godot::UtilityFunctions::push_warning(method, ": rejected — sender ", sender,
                " is not the sync authority for net_id=", net_id);
            mgr -> report_violation(sender, axis, "unauthorized", (uint32_t)net_id);
            return;
        }
        if (sender != 0 && !Engine::World::is_valid(value)) {
            godot::UtilityFunctions::push_warning(method, ": rejected — ", axis, " ", value, " is outside 0-", Engine::World::LIMIT,
                " from sender ", sender, " for net_id=", net_id);
            mgr -> report_violation(sender, axis, "invalid", (uint32_t)net_id);
            return;
        }
        auto node = godot::Object::cast_to<godot::Node>(dynamic_cast<godot::Object*>(entity));
        if (!node) return;
        if (sender != 0 && Engine::World::is_attached(node)) {
            godot::UtilityFunctions::push_warning(method, ": rejected — net_id=", net_id,
                " is attached to a parent and follows its ", axis);
            mgr -> report_violation(sender, axis, "attached", (uint32_t)net_id);
            return;
        }
        set_world(node);
        Manager::Network::rpc(false, method, net_id, value);
        #endif
    }

    void Network::Internal::apply_mesh_ref(uint32_t net_id, const std::string& model_name, Engine::Collision_Shape::MeshRefMode mode, std::vector<Engine::Collision_Shape::MeshEntry> entries, int attempt) {
        #if defined(VSDK_Client)
        auto* net_mgr = Manager::Network::get_singleton();
        Engine::ISyncable* body_entity = net_mgr -> find_syncable(net_id);
        if (!body_entity) {
            if (attempt >= 600) return;
            Engine::Core::get_singleton() -> enqueue([net_id, model_name, mode, entries, attempt]() {
                Internal::apply_mesh_ref(net_id, model_name, mode, entries, attempt + 1);
            });
            return;
        }

        auto* body_node = godot::Object::cast_to<godot::Node3D>(dynamic_cast<godot::Object*>(body_entity));
        if (!body_node) return;

        // The model asset isn't loaded yet (first start of a resource, a restart, slow downloads): wait for it
        // instead of building from nothing and leaving the body without collision for good.
        if (!Engine::Model::is_model_loaded(model_name)) {
            Engine::Model::when_loaded(model_name, [net_id, model_name, mode, entries]() {
                if (!Manager::Network::get_singleton() -> find_syncable(net_id)) return; // destroyed while waiting
                Internal::apply_mesh_ref(net_id, model_name, mode, entries);
            });
            return;
        }

        // Wait until the body is actually in the scene tree before touching it.
        Engine::Core::get_singleton() -> execute_when_ready(body_node, nullptr,
            [model_name, entries, mode](godot::Node3D* body_node, godot::Node*) {

            // Shapes are built from the asset and shared between every body that references the same mesh
            auto get_shape = [&](const std::string& component, const std::string& shape_type) -> godot::Ref<godot::Shape3D> {
                if (component.empty()) return {};
                const std::string key = fmt::format("{}|{}|{}", model_name, component, shape_type);
                auto cached = Engine::Model::shape_cache.find(key);
                if (cached != Engine::Model::shape_cache.end() && cached -> second.is_valid()) return cached -> second;

                auto scene = Engine::Model::get_scene(model_name);
                if (scene.is_null()) return {};
                godot::Node* instance = scene -> instantiate();
                if (!instance) return {};
                // Same layout as a Model entity: the scene root is a child of the node the component path starts from
                auto* holder = memnew(godot::Node);
                holder -> add_child(instance);
                godot::Ref<godot::Shape3D> shape;
                if (auto* mesh = Engine::Model::find_mesh_node(holder, component)) shape = Engine::Collision_Shape::Internal::build_shape(mesh, shape_type);
                memdelete(holder); // never entered the tree - frees the instance with it
                if (shape.is_valid()) Engine::Model::shape_cache[key] = shape;
                return shape;
            };

            auto* col = Engine::Collision_Shape::find_or_create(body_node, true);
            // Clear any previous per-mesh shapes. They may live under the anchor
            // (old hierarchy) or directly under the physics body (new hierarchy).
            Engine::Collision_Shape::destroy_others(body_node, col);

            for (const auto& entry : entries) {
                godot::Ref<godot::Shape3D> shape = get_shape(entry.component, entry.type);
                if (!shape.is_valid()) continue;

                // Single mesh (no include_children): the server assigned the shape straight
                // onto its Collision_Shape with no anchor/children, so `col` itself is the
                // right (and only) destination here too.
                if (mode == Engine::Collision_Shape::MeshRefMode::Single) {
                    col -> assign_shape(shape, entry.xform);
                    return; // single mode only ever sends one entry
                }

                // include_children: parent each per-mesh Collision_Shape
                // DIRECTLY under the physics body (body_node), not under the
                // intermediate anchor `col`. Nested CollisionShape3D under another
                // CollisionShape3D often fails to register with the shape owner -
                // debug wireframe appears but character never collides. Parenting
                // to the body keeps the exact same local transform (visualizer
                // stays put) while making the shape a proper direct contributor.
                Engine::Collision_Shape::create(body_node, true) -> assign_shape(shape, entry.xform);
            }
        });
        #endif
    }

    godot::Node3D* Network::Internal::find_vehicle_node(uint32_t net_id) {
        Engine::ISyncable* entity = Manager::Network::get_singleton() -> find_syncable(net_id);
        if (!entity) return nullptr;
        return godot::Object::cast_to<godot::Node3D>(dynamic_cast<godot::Object*>(entity));
    }

    Engine::Vehicle_Wheel* Network::Internal::find_wheel(godot::Node3D* vehicle, int index) {
        for (int i = 0; i < vehicle -> get_child_count(); i++) {
            auto w = godot::Object::cast_to<Engine::Vehicle_Wheel>(vehicle -> get_child(i));
            if (w && w -> get_wheel_id() == index) return w;
        }
        return nullptr;
    }
}

namespace Vital::Engine {
    // Managers //
    void Network::setup_rpc() {
        // Bidirectional: clients may call these on the server (their handlers validate the sender).
        godot::Dictionary reliable;
        reliable["rpc_mode"] = (int)godot::MultiplayerAPI::RPC_MODE_ANY_PEER;
        reliable["transfer_mode"] = (int)godot::MultiplayerPeer::TRANSFER_MODE_RELIABLE;
        reliable["call_local"] = false;
        reliable["channel"] = 0;
        rpc_config("on_receive", reliable);
        rpc_config("on_sync_anim_layer", reliable);
        rpc_config("on_sync_anim_layer_filter", reliable);
        rpc_config("on_sync_dimension", reliable);
        rpc_config("on_sync_interior", reliable);
        rpc_config("on_sync_component_transform", reliable);
        rpc_config("on_sync_blendshape", reliable);

        // Server -> client only: Godot rejects these from any peer except the node's authority (the server),
        // so a client can neither call them on the server nor on other clients.
        godot::Dictionary server_reliable = reliable.duplicate();
        server_reliable["rpc_mode"] = (int)godot::MultiplayerAPI::RPC_MODE_AUTHORITY;
        rpc_config("on_spawn_entity", server_reliable);
        rpc_config("on_destroy_entity", server_reliable);
        rpc_config("on_sync_state", server_reliable);
        rpc_config("on_sync_config", server_reliable);
        rpc_config("on_sync_fps_limit", server_reliable);
        rpc_config("on_set_authority", server_reliable);
        rpc_config("on_sync_shape", server_reliable);
        rpc_config("on_reparent_entity", server_reliable);
        rpc_config("on_spawn_wheel", server_reliable);
        rpc_config("on_sync_wheel_config", server_reliable);
        rpc_config("on_sync_wheel_transform", server_reliable);
        rpc_config("on_sync_component_visible", server_reliable);
        rpc_config("on_sync_component_render", server_reliable);
        rpc_config("on_force_transform", server_reliable);
        rpc_config("on_wake_sync", server_reliable);
        rpc_config("on_kick", server_reliable);

        godot::Dictionary unreliable;
        unreliable["rpc_mode"] = (int)godot::MultiplayerAPI::RPC_MODE_ANY_PEER;
        unreliable["transfer_mode"] = (int)godot::MultiplayerPeer::TRANSFER_MODE_UNRELIABLE_ORDERED;
        unreliable["call_local"] = false;
        unreliable["channel"] = 0;
        rpc_config("on_sync_client", unreliable);

        godot::Dictionary server_unreliable = unreliable.duplicate();
        server_unreliable["rpc_mode"] = (int)godot::MultiplayerAPI::RPC_MODE_AUTHORITY;
        rpc_config("on_sync_entities", server_unreliable);
    }

    void Network::apply_shape(uint32_t net_id, godot::String shape_type, godot::Array params) {
        #if defined(VSDK_Client)
        Engine::ISyncable* entity = Manager::Network::get_singleton() -> find_syncable(net_id);
        if (!entity) return;

        auto node = godot::Object::cast_to<godot::Node3D>(dynamic_cast<godot::Object*>(entity));
        if (!node) return;

        // Find existing Collision_Shape child or create one
        auto* col = Engine::Collision_Shape::find_or_create(node, true);

        // FIXED: now routes through Collision_Shape::assign_shape(), which sets
        // the native shape AND (client-only) keeps current_shape + the debug
        // wireframe in sync itself. Previously this called set_shape() directly
        // and then had to separately walk the Lua API registry to find a
        // matching Instance and manually call refresh_debug_mesh() on it — that
        // walk relied on the Instance already existing at this exact point,
        // which wasn't guaranteed, and it's also just redundant work now that
        // the engine node owns its own debug state.
        std::string type = Tool::to_std_string(shape_type);
        if (type == "box" && params.size() >= 3) {
            godot::Ref<godot::BoxShape3D> s; s.instantiate();
            s -> set_size(godot::Vector3((float)params[0], (float)params[1], (float)params[2]));
            col -> assign_shape(s);
        }
        else if (type == "sphere" && params.size() >= 1) {
            godot::Ref<godot::SphereShape3D> s; s.instantiate();
            s -> set_radius((float)params[0]);
            col -> assign_shape(s);
        }
        else if (type == "capsule" && params.size() >= 2) {
            godot::Ref<godot::CapsuleShape3D> s; s.instantiate();
            s -> set_radius((float)params[0]);
            s -> set_height((float)params[1]);
            col -> assign_shape(s);
        }
        else if (type == "cylinder" && params.size() >= 2) {
            godot::Ref<godot::CylinderShape3D> s; s.instantiate();
            s -> set_radius((float)params[0]);
            s -> set_height((float)params[1]);
            col -> assign_shape(s);
        }
        else if (type == "world_boundary" && params.size() >= 4) {
            godot::Ref<godot::WorldBoundaryShape3D> s; s.instantiate();
            s -> set_plane(godot::Plane(godot::Vector3((float)params[0], (float)params[1], (float)params[2]), (float)params[3]));
            col -> assign_shape(s);
        }
        else if (type == "separation_ray" && params.size() >= 1) {
            godot::Ref<godot::SeparationRayShape3D> s; s.instantiate();
            s -> set_length((float)params[0]);
            col -> assign_shape(s);
        }
        else if (type == "mesh_children") {
            // Remove any existing mesh-children shapes. They may live nested under
            // the anchor `col` (old/buggy hierarchy this branch used to create) or
            // directly under the body node (correct hierarchy — see the FIXED note
            // below). Clear both so a re-sync doesn't leave stale/duplicate shapes.
            Engine::Collision_Shape::destroy_others(node, col);

            // Parse entries. Layout per child:
            //   [String type, float px, py, pz, float rx, ry, rz, int count, float x0, y0, z0, ...]
            int i = 0;
            while (i < params.size()) {
                if (params[i].get_type() != godot::Variant::STRING) break;
                std::string entry_type = Tool::to_std_string((godot::String)params[i]); i++;
                if (i + 7 > params.size()) break;
                float px = (float)params[i++], py = (float)params[i++], pz = (float)params[i++];
                float rx = (float)params[i++], ry = (float)params[i++], rz = (float)params[i++];
                int count = (int)params[i++];
                if (count < 0 || count > (params.size() - i) / 3) break;

                godot::PackedVector3Array verts;
                verts.resize(count);
                for (int v = 0; v < count; v++) {
                    verts[v] = godot::Vector3((float)params[i], (float)params[i+1], (float)params[i+2]);
                    i += 3;
                }

                godot::Ref<godot::Shape3D> shape;
                if (entry_type == "concave") {
                    godot::Ref<godot::ConcavePolygonShape3D> s; s.instantiate();
                    s -> set_faces(verts);
                    s -> set_backface_collision_enabled(true);
                    shape = s;
                }
                else {
                    godot::Ref<godot::ConvexPolygonShape3D> s; s.instantiate();
                    s -> set_points(verts);
                    shape = s;
                }

                // FIXED: parent directly under the body (`node`), i.e. as a SIBLING
                // of the anchor `col`, not as col's child. This matches the real
                // server-side hierarchy set_shape_mesh actually builds (per-mesh
                // shapes are parented under physics_body, never under the anchor
                // Collision_Shape) and matches apply_mesh_ref's proven-working
                // parenting used for everyone already connected when the shape is
                // (re)built. Nesting under `col`, as this branch used to do, left
                // these shapes unregistered with the body's physics shape owner —
                // the debug wireframe still rendered, but nothing actually
                // collided. That's why late-joining players fell straight through
                // the town floor while everyone already connected was fine.
                auto* child = Engine::Collision_Shape::create(node, true);
                godot::Basis basis = godot::Basis::from_euler(godot::Vector3(godot::Math::deg_to_rad(rx), godot::Math::deg_to_rad(ry), godot::Math::deg_to_rad(rz)));
                child -> assign_shape(shape, godot::Transform3D(basis, godot::Vector3(px, py, pz)));
            }
        }
        else if (type == "mesh_ref") {
            // Layout: see Collision_Shape::Internal::pack_mesh_ref
            std::string model_name;
            auto mode = Engine::Collision_Shape::MeshRefMode::Single;
            std::vector<Engine::Collision_Shape::MeshEntry> entries;
            if (!Engine::Collision_Shape::Internal::unpack_mesh_ref(params, model_name, mode, entries)) return;
            Internal::apply_mesh_ref(net_id, model_name, mode, std::move(entries));
        }
        else godot::UtilityFunctions::push_warning("on_sync_shape: unknown type or bad params: ", shape_type);
        #endif
    }

    // on_reparent_entity — server → all clients
    // Moves the remote node for net_id under the remote node for parent_net_id
    // (or back to Core root when parent_net_id == 0).
    // Only the client-side scene tree is touched; the server already performed
    // the real reparent before broadcasting this RPC.
    //
    // Both the child and parent may not be in sync_id_map yet when this RPC
    // arrives (e.g. if apply_reparent_entity races with on_spawn_entity on the
    // same frame).  If either is missing we buffer the reparent in
    // pending_reparent_syncs; poll() replays it once both register.
    void Network::apply_reparent_entity(uint32_t net_id, uint32_t parent_net_id) {
        auto mgr  = Manager::Network::get_singleton();
        auto core = Engine::Core::get_singleton();
        if (!mgr || !core) return;

        Engine::ISyncable* child_sync = mgr -> find_syncable(net_id);
        if (!child_sync) return;
        auto child_node = godot::Object::cast_to<godot::Node3D>(dynamic_cast<godot::Object*>(child_sync));
        if (!child_node) return;

        godot::Node* target = core;
        if (parent_net_id != 0) {
            Engine::ISyncable* parent_sync = mgr -> find_syncable(parent_net_id);
            if (!parent_sync) return;  // caller must retry
            auto parent_node = godot::Object::cast_to<godot::Node3D>(dynamic_cast<godot::Object*>(parent_sync));
            if (!parent_node) return;
            target = parent_node;
        }

        if (child_node -> is_inside_tree() && child_node -> get_parent() != target) {
            // FIXED (again, correctly this time): keep_global_transform=false.
            // on_spawn_entity now sends a parented entity's raw LOCAL offset
            // directly (see the spawn-loop comment in
            // Manager/private/network.cpp) instead of a computed global
            // position, so the node's current transform at this point
            // already holds the correct local value — it was just applied
            // globally as a harmless placeholder while still parented to
            // Core. keep_global=false leaves that value untouched across the
            // reparent instead of recomputing it from (racy) live global
            // positions, so it's already correct the instant parenting
            // actually happens.
            child_node -> reparent(target, false);
        }
        Engine::World::apply(child_node); // inheritance may have changed

        // Switch sync coordinate space for every ISyncable type (Model,
        // Physics_Body subtypes, or anything added later).
        // set_sync_parent_net_id is defined once on ISyncable — no per-type
        // casting required here.  Baseline re-seed must happen AFTER reparent
        // so get_sync_position/rotation already return local-space values.
        child_sync -> set_sync_parent_net_id(parent_net_id);
        child_sync -> sync_last_pos  = child_sync -> get_sync_position();
        child_sync -> sync_last_rot  = child_sync -> get_sync_rotation();
        child_sync -> sync_last_vel  = godot::Vector3();

        // FIXED: the re-seed above only resets the last known transform, not the
        // INTERPOLATION ring buffer (sync_push_snapshot / interp_process).
        // Any snapshots pushed before this reparent were captured in the
        // OLD coordinate space (global, while still parented to Core);
        // interp_process doesn't know the coordinate space changed and
        // will happily keep blending toward/from those stale entries once
        // they're reinterpreted as local-space. The physics body itself
        // never reparents (bodies are always Core children), so this only
        // ever shows up on reparented Models — which is exactly why a
        // kicked ball's visual mesh drifts away from its (correct)
        // collision shape after a late join or set_parent() call, while
        // an idle one looks fine (its stale global snapshot happens to
        // already sit near local (0,0,0)). reset_sync_state() wipes the
        // buffer so the very next snapshot starts a clean interpolation
        // baseline in the new coordinate space — the same fix already
        // used for authority changes elsewhere in this file.
        child_sync -> reset_sync_state();

        #if defined(VSDK_Client)
        // If a on_force_transform was buffered because it arrived before this
        // reparent (or while reparent was still pending), apply it now that
        // we are in the correct parent-relative coordinate space.  Without
        // this, the zeroed local position above would stick until a later
        // force arrives — which is exactly the "local controller needs a
        // timer" bug.  Helpers only exist on the client build.
        {
            godot::Vector3 fpos, frot;
            godot::Vector3 fscale = godot::Vector3(1,1,1);
            if (mgr -> take_pending_force_transform(net_id, fpos, frot, fscale)) {
                child_node -> set_position(fpos);
                child_node -> set_rotation_degrees(frot);
                child_node -> set_scale(fscale);
                child_sync -> sync_last_pos  = fpos;
                child_sync -> sync_last_rot  = frot;
                child_sync -> sync_sleeping  = false;
                child_sync -> sync_accum     = 0.0f;
            }
        }
        #endif
    }


    // Setters //
    void Network::set_handler(const std::string& type, std::function<void(const Payload&)> handler) {
        handlers[type] = std::move(handler);
    }


    // Misc //
    void Network::signal(const std::string& type, const Payload& payload) {
        auto it = handlers.find(type);
        if (it != handlers.end()) it -> second(payload);
    }


    // Events //
    void Network::on_auth(int id, godot::PackedByteArray data) { 
        signal("auth", { id, data }); 
    }

    void Network::on_receive(godot::Dictionary data) {
        // Untrusted peers reach this RPC - never let a C++ exception escape into the engine
        try { Manager::Network::get_singleton() -> on_packet_received(data); }
        catch (const std::exception& e) { godot::UtilityFunctions::push_warning(godot::String("Vital.network: dropped malformed packet - ") + e.what()); }
        catch (...) { godot::UtilityFunctions::push_warning("Vital.network: dropped malformed packet"); }
    }

    // Server -> client, right before it drops us
    void Network::on_kick(godot::String reason) {
        #if defined(VSDK_Client)
        if (Internal::rpc_sender() != 1) return;
        Manager::Network::get_singleton() -> set_kicked(Tool::to_std_string(reason));
        #endif
    }

    void Network::on_peer_authentication_failed(int id) { 
        signal("peer_authentication_failed", { id }); 
    }

    #if defined(VSDK_Client)
    void Network::on_authenticating(int id) { 
        signal("authenticating", { id }); 
    }

    void Network::on_connected_to_server() { 
        signal("connected_to_server"); 
    }

    void Network::on_connection_failed() { 
        signal("connection_failed"); 
    }

    void Network::on_server_disconnected() { 
        signal("server_disconnected"); 
    }
    #else
    void Network::on_peer_connected(int id) { 
        signal("peer_connected", { id }); 
    }

    void Network::on_peer_disconnected(int id) { 
        signal("peer_disconnected", { id }); 
    }
    #endif

    void Network::on_spawn_entity(int net_id, int type_id, godot::String name, int authority, godot::Vector3 init_pos, godot::Vector3 init_rot) {
        #if defined(VSDK_Client)
        using ST = Engine::ISyncable::Type;
        switch (static_cast<ST>(type_id)) {
            case ST::Model: {
                std::string model_name = Tool::to_std_string(name);
                auto it = Engine::Model::cache_loaded.find(model_name);
                Engine::Model* object = memnew(Engine::Model);
                object -> net_id = (uint32_t)net_id;
                object -> pending_authority = authority;
                object -> sync_authority = authority;
                if (it != Engine::Model::cache_loaded.end()) {
                    godot::Node* instance = it -> second -> instantiate();
                    if (instance) object -> add_child(instance);
                    object -> set_model_name(model_name);
                }
                else {
                    object -> set_model_name(model_name);
                    object -> placeholder = true;
                    object -> set_visible(false);
                    Manager::Asset::get_singleton() -> queue_spawn(model_name, godot::ObjectID(object -> get_instance_id()), authority);
                }
                Engine::Core::get_singleton() -> add_child(object);
                auto net_mgr = Manager::Network::get_singleton();
                net_mgr -> register_syncable(object);
                if (authority != net_mgr -> get_peer_id()) {
                    object -> set_global_position(init_pos);
                    object -> set_rotation_degrees(init_rot);
                }
                net_mgr -> replay_pending_syncs(object);
                Tool::Event::emit("entity:spawn", Tool::Stack({object, true}));
                break;
            }
            case ST::PhysicsBody: {
                std::string sub = Tool::to_std_string(name);
                Engine::ISyncable* entity = nullptr;
                Engine::PhysicsType sub_type = Engine::PhysicsType::Rigid;
                if (sub == "rigid_body") {
                    sub_type = Engine::PhysicsType::Rigid;
                    auto body = memnew(Engine::Rigid_Body);
                    Engine::Core::get_singleton() -> add_child(body);
                    entity = body;
                }
                else if (sub == "static_body") {
                    sub_type = Engine::PhysicsType::Static;
                    auto body = memnew(Engine::Static_Body);
                    Engine::Core::get_singleton() -> add_child(body);
                    entity = body;
                }
                else if (sub == "character_body") {
                    sub_type = Engine::PhysicsType::Character;
                    auto body = memnew(Engine::Character_Body);
                    Engine::Core::get_singleton() -> add_child(body);
                    entity = body;
                }
                else if (sub == "animatable_body") {
                    sub_type = Engine::PhysicsType::Animatable;
                    auto body = memnew(Engine::Animatable_Body);
                    Engine::Core::get_singleton() -> add_child(body);
                    entity = body;
                }
                else if (sub == "vehicle_body") {
                    sub_type = Engine::PhysicsType::Vehicle;
                    auto body = memnew(Engine::Vehicle_Body);
                    Engine::Core::get_singleton() -> add_child(body);
                    entity = body;
                }
                else godot::UtilityFunctions::push_warning("on_spawn_entity [PhysicsBody]: unknown sub-type=", name);

                if (entity) {
                    entity -> net_id = (uint32_t)net_id;
                    entity -> sync_authority = authority;
                    entity -> reset_sync_state();
                    auto net_mgr = Manager::Network::get_singleton();
                    net_mgr -> register_syncable(entity);
                    if (authority != net_mgr -> get_peer_id()) {
                        auto node = entity -> get_sync_node();
                        if (node) {
                            node -> set_global_position(init_pos);
                            node -> set_rotation_degrees(init_rot);
                        }
                    }
                    net_mgr -> replay_pending_syncs(entity);
                    Tool::Event::emit("entity:spawn", Tool::Stack({entity, (int32_t)sub_type, true}));
                }
                break;
            }
            default: {
                godot::UtilityFunctions::push_warning("on_spawn_entity: unknown type_id=", type_id);
                break;
            }
        }
        #endif
    }

    void Network::on_destroy_entity(int net_id) {
        #if defined(VSDK_Client)
        Engine::ISyncable* entity = Manager::Network::get_singleton() -> find_syncable((uint32_t)net_id);
        if (!entity) return;
        entity -> destroy_sync();
        #endif
    }

    void Network::on_set_authority(int net_id, int peer_id) {
        #if defined(VSDK_Client)
        auto core = Engine::Core::get_singleton();
        if (!core) return;
        Engine::ISyncable* entity = Manager::Network::get_singleton() -> find_syncable((uint32_t)net_id);
        if (!entity) return;
        entity -> set_sync_authority(peer_id);
        #endif
    }

    void Network::on_reparent_entity(int net_id, int parent_net_id) {
        #if defined(VSDK_Client)
        auto mgr = Manager::Network::get_singleton();
        if (!mgr) return;

        Engine::ISyncable* child_sync  = mgr -> find_syncable((uint32_t)net_id);
        Engine::ISyncable* parent_sync = (parent_net_id != 0) ? mgr -> find_syncable((uint32_t)parent_net_id) : nullptr;
        bool child_ready = child_sync  != nullptr;
        bool parent_ready = (parent_net_id == 0) || (parent_sync != nullptr);
        if (child_ready && parent_ready) apply_reparent_entity((uint32_t)net_id, (uint32_t)parent_net_id);
        else {
            mgr -> buffer_reparent((uint32_t)net_id, (uint32_t)parent_net_id);
        }
        #endif
    }

    void Network::on_force_transform(int net_id, godot::Vector3 pos, godot::Vector3 rot, godot::Vector3 scale) {
        #if defined(VSDK_Client)
        auto mgr = Manager::Network::get_singleton();
        if (!mgr) return;
        Engine::ISyncable* entity = mgr -> find_syncable((uint32_t)net_id);
        if (!entity) {
            // Entity not registered yet — buffer and replay from replay_pending_syncs().
            mgr -> buffer_force_transform((uint32_t)net_id, pos, rot, scale);
            return;
        }
        if (entity -> get_sync_parent_net_id() == 0 && mgr -> has_pending_reparent((uint32_t)net_id)) {
            mgr -> buffer_force_transform((uint32_t)net_id, pos, rot, scale);
            return;
        }
        auto node = entity -> get_sync_node();
        if (!node) return;

        // Parent-relative or global depending on sync coordinate space.
        if (entity -> get_sync_parent_net_id() != 0) {
            node -> set_position(pos);
            node -> set_rotation_degrees(rot);
        }
        else {
            node -> set_global_position(pos);
            node -> set_rotation_degrees(rot);
        }
        node -> set_scale(scale);

        entity -> sync_last_pos  = pos;
        entity -> sync_last_rot  = rot;
        entity -> sync_last_vel  = godot::Vector3();
        entity -> sync_sleeping  = false;
        entity -> sync_accum     = 0.0f;
        #endif
    }

    // on_spawn_wheel: client creates a VehicleWheel3D child on the matching vehicle body.
    // position/rotation are the wheel's local offset from the body center.
    void Network::on_spawn_wheel(int net_id, int wheel_id, godot::Vector3 position, godot::Vector3 rotation) {
        #if defined(VSDK_Client)
        auto vehicle = Internal::find_vehicle_node((uint32_t)net_id);
        if (!vehicle) return;
        if (Internal::find_wheel(vehicle, wheel_id)) return;

        auto wheel = memnew(Engine::Vehicle_Wheel);
        wheel -> set_wheel_id(wheel_id);
        wheel -> set_position(position);
        wheel -> set_rotation(rotation);
        vehicle -> add_child(wheel);
        Tool::Event::emit("entity:spawn", Tool::Stack({wheel, true}));
        #endif
    }


    void Network::on_wake_sync() {
        Manager::Network::get_singleton() -> wake_all_syncables();
    }

    void Network::on_sync_config(int rate, float buffer_delay_max, float jitter_margin, float snap_threshold) {
        #if defined(VSDK_Client)
        Manager::Network::get_singleton() -> apply_sync_config(rate, buffer_delay_max, jitter_margin, snap_threshold);
        #endif
    }

    void Network::on_sync_fps_limit(int limit) {
        #if defined(VSDK_Client)
        if (Internal::rpc_sender() != 1) return;
        Manager::Network::get_singleton() -> apply_server_fps_limit(limit);
        #endif
    }

    void Network::on_sync_entities(godot::PackedByteArray data) {
        Manager::Network::get_singleton() -> dispatch_sync_batch(data);
    }

    void Network::on_sync_state(godot::PackedByteArray data) {
        Manager::Network::get_singleton() -> dispatch_sync_batch(data);
    }

    void Network::on_sync_client(godot::PackedByteArray data) {
        #if !defined(VSDK_Client)
        int sender = Internal::rpc_sender();
        Manager::Network::get_singleton() -> dispatch_client_sync(data, sender);
        #endif
    }

    void Network::on_sync_dimension(int net_id, int dimension) {
        Internal::sync_world(net_id, dimension, true);
    }

    void Network::on_sync_interior(int net_id, int interior) {
        Internal::sync_world(net_id, interior, false);
    }

    void Network::on_sync_shape(int net_id, godot::String shape_type, godot::Array params) {
        #if defined(VSDK_Client)
        Engine::ISyncable* entity = Manager::Network::get_singleton() -> find_syncable((uint32_t)net_id);
        if (!entity) {
            Manager::Network::get_singleton() -> defer_shape_sync((uint32_t)net_id, shape_type, params);
            return;
        }
        apply_shape((uint32_t)net_id, shape_type, params);
        #endif
    }

    void Network::on_sync_wheel_config(int net_id, int wheel_id, godot::String key, godot::Variant value) {
        #if defined(VSDK_Client)
        auto vehicle = Internal::find_vehicle_node((uint32_t)net_id);
        if (!vehicle) return;
        auto wheel = Internal::find_wheel(vehicle, wheel_id);
        if (!wheel) return;

        std::string k = Tool::to_std_string(key);
        if      (k == "radius")                   wheel -> set_radius((float)value);
        else if (k == "suspension_rest_length")   wheel -> set_suspension_rest_length((float)value);
        else if (k == "suspension_travel")        wheel -> set_suspension_travel((float)value);
        else if (k == "suspension_stiffness")     wheel -> set_suspension_stiffness((float)value);
        else if (k == "suspension_max_force")     wheel -> set_suspension_max_force((float)value);
        else if (k == "damping_compression")      wheel -> set_damping_compression((float)value);
        else if (k == "damping_relaxation")       wheel -> set_damping_relaxation((float)value);
        else if (k == "use_as_traction")          wheel -> set_use_as_traction((bool)value);
        else if (k == "use_as_steering")          wheel -> set_use_as_steering((bool)value);
        else if (k == "friction_slip")            wheel -> set_friction_slip((float)value);
        else if (k == "roll_influence")           wheel -> set_roll_influence((float)value);
        else godot::UtilityFunctions::push_warning("on_sync_wheel_config: unknown key: ", key);
        #endif
    }

    void Network::on_sync_wheel_transform(int net_id, int wheel_id, godot::Vector3 position, godot::Vector3 rotation) {
        #if defined(VSDK_Client)
        auto vehicle = Internal::find_vehicle_node((uint32_t)net_id);
        if (!vehicle) return;
        auto wheel = Internal::find_wheel(vehicle, wheel_id);
        if (!wheel) return;
        wheel -> set_position(position);
        wheel -> set_rotation(rotation);
        wheel -> refresh();
        #endif
    }

    void Network::on_sync_anim_layer(int net_id, int layer, int mode, godot::String name, bool loop, float speed, float weight, float blend_time) {
        auto mgr = Manager::Network::get_singleton();
        if (!mgr) return;
        Engine::ISyncable* entity = mgr -> find_syncable((uint32_t)net_id);
        #if defined(VSDK_Client)
        if (Internal::rpc_sender() != 1) return;
        if (!entity) {
            mgr -> defer_anim_layer_sync((uint32_t)net_id, layer, mode, name, loop, speed, weight, blend_time);
            return;
        }
        #else
        if (!entity) return;
        #endif

        #if !defined(VSDK_Client)
            int sender = Internal::rpc_sender();
            if (sender != 0 && sender != entity -> get_sync_authority()) {
                godot::UtilityFunctions::push_warning("on_sync_anim_layer: rejected — sender ", sender,
                    " is not the sync authority for net_id=", net_id);
                mgr -> report_violation(sender, "animation", "unauthorized", (uint32_t)net_id);
                return;
            }
            Manager::Network::rpc(false, "on_sync_anim_layer", net_id, layer, mode, name, loop, speed, weight, blend_time);
        #else
            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;

            std::string std_name = Tool::to_std_string(name);
            switch (mode) {
                case 0: model -> apply_play_animation_layer(layer, std_name, loop, speed, weight, blend_time); break;
                case 1: model -> apply_stop_animation_layer(layer, blend_time); break;
                case 2: model -> apply_set_animation_layer_weight(layer, weight, blend_time); break;
                case 3: model -> apply_set_animation_layer_speed(layer, speed); break;
                default: godot::UtilityFunctions::push_warning("on_sync_anim_layer: unknown mode=", mode); break;
            }
        #endif
    }

    void Network::on_sync_anim_layer_filter(int net_id, int layer, bool enabled, godot::PackedStringArray bones) {
        auto mgr = Manager::Network::get_singleton();
        if (!mgr) return;
        Engine::ISyncable* entity = mgr -> find_syncable((uint32_t)net_id);
        #if defined(VSDK_Client)
        if (Internal::rpc_sender() != 1) return;
        if (!entity) {
            // Entity not registered yet — defer so replay_pending_syncs applies it on spawn.
            std::vector<std::string> paths;
            paths.reserve(bones.size());
            for (int i = 0; i < bones.size(); ++i) paths.push_back(Tool::to_std_string(bones[i]));
            mgr -> defer_anim_layer_filter_sync((uint32_t)net_id, layer, enabled, paths);
            return;
        }
        #else
        if (!entity) return;
        #endif

        #if !defined(VSDK_Client)
            int sender = Internal::rpc_sender();
            if (sender != 0 && sender != entity -> get_sync_authority()) {
                godot::UtilityFunctions::push_warning("on_sync_anim_layer_filter: rejected — sender ", sender,
                    " is not the sync authority for net_id=", net_id);
                mgr -> report_violation(sender, "animation", "unauthorized", (uint32_t)net_id);
                return;
            }
            // Persist on server model state if present (for late-join dump).
            if (auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity))) {
                std::vector<std::string> paths;
                paths.reserve(bones.size());
                for (int i = 0; i < bones.size(); ++i) paths.push_back(Tool::to_std_string(bones[i]));
                model -> apply_set_animation_layer_filter(layer, enabled, paths);
            }
            Manager::Network::rpc(false, "on_sync_anim_layer_filter", net_id, layer, enabled, bones);
        #else
            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;
            std::vector<std::string> paths;
            paths.reserve(bones.size());
            for (int i = 0; i < bones.size(); ++i) paths.push_back(Tool::to_std_string(bones[i]));
            model -> apply_set_animation_layer_filter(layer, enabled, paths);
        #endif
    }

    void Network::on_sync_component_visible(int net_id, godot::String component, bool state) {
        auto mgr = Manager::Network::get_singleton();
        if (!mgr) return;

        #if !defined(VSDK_Client)
            Manager::Network::rpc(false, "on_sync_component_visible", net_id, component, state);
        #else
            Engine::ISyncable* entity = mgr -> find_syncable((uint32_t)net_id);
            if (!entity) {
                // Entity not registered yet — defer so replay_pending_syncs applies it on spawn.
                mgr -> defer_component_visible_sync((uint32_t)net_id, component, state);
                return;
            }
            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;
            model -> apply_component_visible(Tool::to_std_string(component), state);
        #endif
    }

    void Network::on_sync_component_render(int net_id, godot::String component, bool state) {
        auto mgr = Manager::Network::get_singleton();
        if (!mgr) return;

        #if !defined(VSDK_Client)
            Manager::Network::rpc(false, "on_sync_component_render", net_id, component, state);
        #else
            Engine::ISyncable* entity = mgr -> find_syncable((uint32_t)net_id);
            if (!entity) {
                // Entity not registered yet — defer so replay_pending_syncs applies it on spawn.
                mgr -> defer_component_render_sync((uint32_t)net_id, component, state);
                return;
            }
            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;

            model -> apply_component_rendered(Tool::to_std_string(component), state);
        #endif
    }

    void Network::on_sync_component_transform(int net_id, godot::String component, godot::Transform3D transform) {
        auto mgr = Manager::Network::get_singleton();
        if (!mgr) return;
        Engine::ISyncable* entity = mgr -> find_syncable((uint32_t)net_id);

        #if defined(VSDK_Client)
            if (Internal::rpc_sender() != 1) return;
            if (!entity) {
                // Entity not registered yet — defer so replay_pending_syncs applies it on spawn.
                mgr -> defer_component_transform_sync((uint32_t)net_id, component, transform);
                return;
            }
            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;
            model -> apply_component_transform(Tool::to_std_string(component), transform);
        #else
            if (!entity) return;
            int sender = Internal::rpc_sender();
            if (sender != 0 && sender != entity -> get_sync_authority()) {
                godot::UtilityFunctions::push_warning("on_sync_component_transform: rejected — sender ", sender,
                    " is not the sync authority for net_id=", net_id);
                mgr -> report_violation(sender, "component", "unauthorized", (uint32_t)net_id);
                return;
            }
            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;
            if (!model -> apply_component_transform(Tool::to_std_string(component), transform)) return;
            for (int pid : mgr -> get_connected_peers()) {
                if (pid == sender) continue;
                Manager::Network::rpc_id(false, pid, "on_sync_component_transform", net_id, component, transform);
            }
        #endif
    }

    void Network::on_sync_blendshape(int net_id, godot::String component, godot::String blend_shape, float value) {
        auto mgr = Manager::Network::get_singleton();
        if (!mgr) return;
        Engine::ISyncable* entity = mgr -> find_syncable((uint32_t)net_id);

        #if defined(VSDK_Client)
            if (Internal::rpc_sender() != 1) return;
            if (!entity) {
                // Entity not registered yet — defer so replay_pending_syncs applies it on spawn.
                mgr -> defer_blendshape_sync((uint32_t)net_id, component, blend_shape, value);
                return;
            }
            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;
            model -> apply_blendshape_value(Tool::to_std_string(component), Tool::to_std_string(blend_shape), value);
        #else
            if (!entity) return;
            int sender = Internal::rpc_sender();
            if (sender != 0 && sender != entity -> get_sync_authority()) {
                godot::UtilityFunctions::push_warning("on_sync_blendshape: rejected — sender ", sender,
                    " is not the sync authority for net_id=", net_id);
                mgr -> report_violation(sender, "blendshape", "unauthorized", (uint32_t)net_id);
                return;
            }
            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;
            if (!model -> apply_blendshape_value(Tool::to_std_string(component), Tool::to_std_string(blend_shape), value)) return;
            for (int pid : mgr -> get_connected_peers()) {
                if (pid == sender) continue;
                Manager::Network::rpc_id(false, pid, "on_sync_blendshape", net_id, component, blend_shape, value);
            }
        #endif
    }
}
