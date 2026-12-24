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

namespace Vital::Engine {
    // Helpers //
    int Network::Internal::rpc_sender() {
        auto tree = Engine::Core::get_scene_tree();
        return tree ? tree -> get_multiplayer() -> get_remote_sender_id() : 0;
    }

    #if !defined(VSDK_Client)
    bool Network::Internal::reject_unauthorized(Engine::ISyncable* entity, int sender, int net_id, const char* method, const char* category) {
        if (sender == 0 || sender == entity -> get_sync_authority()) return false;
        Tool::log("warn", "Network.engine", fmt::format("`{}` rejected — peer {} is not the sync authority (net_id={})", method, sender, net_id));
        Manager::Network::get_singleton() -> report_violation(sender, category, "unauthorized", (uint32_t)net_id);
        return true;
    }
    #endif

    std::vector<std::string> Network::Internal::to_std_vector(const godot::PackedStringArray& values) {
        std::vector<std::string> result;
        result.reserve(values.size());
        for (int i = 0; i < values.size(); ++i) result.push_back(Tool::to_std_string(values[i]));
        return result;
    }

    void Network::Internal::sync_world(int net_id, int value, bool dimension) {
        Engine::ISyncable* entity = Manager::Network::get_singleton() -> find_syncable((uint32_t)net_id);
        #if defined(VSDK_Client)
            if (Internal::rpc_sender() != 1) return;
            if (!entity) {
                Manager::Network::get_singleton() -> defer_world_sync((uint32_t)net_id, value, dimension);
                return;
            }

            auto node = godot::Object::cast_to<godot::Node>(dynamic_cast<godot::Object*>(entity));
            if (node) {
                if (dimension) Engine::World::set_dimension(node, value);
                else Engine::World::set_interior(node, value);
            }
        #else
            if (!entity) return;
            int sender = Internal::rpc_sender();
            const char* axis = dimension ? "dimension" : "interior";
            const char* method = dimension ? "on_sync_dimension" : "on_sync_interior";
            if (sender != 0 && sender != entity -> get_sync_authority()) {
                Tool::log("warn", "Network.engine", fmt::format("`{}` rejected — peer {} is not the sync authority (net_id={})", method, sender, net_id));
                Manager::Network::get_singleton() -> report_violation(sender, axis, "unauthorized", (uint32_t)net_id);
                return;
            }
            if (sender != 0 && !Engine::World::is_valid(value)) {
                Tool::log("warn", "Network.engine", fmt::format("`{}` rejected — {} {} is outside 0-{} (peer {}, net_id={})", method, axis, value, Engine::World::LIMIT, sender, net_id));
                Manager::Network::get_singleton() -> report_violation(sender, axis, "invalid", (uint32_t)net_id);
                return;
            }

            auto node = godot::Object::cast_to<godot::Node>(dynamic_cast<godot::Object*>(entity));
            if (!node) return;
            if (sender != 0 && Engine::World::is_attached(node)) {
                Tool::log("warn", "Network.engine", fmt::format("`{}` rejected — entity is attached to a parent and follows its {} (net_id={})", method, axis, net_id));
                Manager::Network::get_singleton() -> report_violation(sender, axis, "attached", (uint32_t)net_id);
                return;
            }
            
            if (dimension) Engine::World::set_dimension(node, value);
            else Engine::World::set_interior(node, value);
            Manager::Network::rpc(false, method, net_id, value);
        #endif
    }

    #if defined(VSDK_Client)
    void Network::Internal::register_spawned(Engine::ISyncable* entity, int authority, godot::Vector3 position, godot::Vector3 rotation) {
        Manager::Network::get_singleton() -> register_syncable(entity);
        if (authority != Manager::Network::get_singleton() -> get_peer_id()) {
            auto node = entity -> get_sync_node();
            if (node) {
                node -> set_global_position(position);
                node -> set_rotation_degrees(rotation);
            }
        }
        Manager::Network::get_singleton() -> replay_pending_syncs(entity);
    }
    
    void Network::Internal::apply_mesh_ref(uint32_t net_id, const std::string& model_name, Engine::Collision_Shape::Mesh_Ref_Mode mode, std::vector<Engine::Collision_Shape::Mesh_Entry> entries, int attempt) {
        Engine::ISyncable* body_entity = Manager::Network::get_singleton() -> find_syncable(net_id);
        if (!body_entity) {
            if (attempt >= MESH_REF_MAX_ATTEMPTS) return;
            Engine::Core::get_singleton() -> enqueue([net_id, model_name, mode, entries, attempt]() {
                Internal::apply_mesh_ref(net_id, model_name, mode, entries, attempt + 1);
            });
            return;
        }

        auto body_node = godot::Object::cast_to<godot::Node3D>(dynamic_cast<godot::Object*>(body_entity));
        if (!body_node) return;
        if (!Engine::Model::is_model_loaded(model_name)) {
            Engine::Model::on_loaded(model_name, [net_id, model_name, mode, entries]() {
                if (!Manager::Network::get_singleton() -> find_syncable(net_id)) return;
                Internal::apply_mesh_ref(net_id, model_name, mode, entries);
            });
            return;
        }

        Engine::Core::get_singleton() -> execute_when_ready(body_node, nullptr, [model_name, entries, mode](godot::Node3D* body_node, godot::Node*) {
            auto get_shape = [&](const std::string& component, const std::string& shape_type) -> godot::Ref<godot::Shape3D> {
                if (component.empty()) return {};
                const std::string key = fmt::format("{}|{}|{}", model_name, component, shape_type);
                auto cached = Engine::Model::shape_cache.find(key);
                if (cached != Engine::Model::shape_cache.end() && cached -> second.is_valid()) return cached -> second;
                auto scene = Engine::Model::get_scene(model_name);
                if (scene.is_null()) return {};
                godot::Node* instance = scene -> instantiate();
                if (!instance) return {};

                auto holder = memnew(godot::Node);
                holder -> add_child(instance);
                godot::Ref<godot::Shape3D> shape;
                if (auto mesh = Engine::Model::get_mesh_node(holder, component)) shape = Engine::Collision_Shape::Internal::build_shape(mesh, shape_type);
                memdelete(holder); 
                if (shape.is_valid()) Engine::Model::shape_cache[key] = shape;
                return shape;
            };

            auto col = Engine::Collision_Shape::find_or_create(body_node, true);
            Engine::Collision_Shape::destroy_others(body_node, col);
            for (const auto& entry : entries) {
                godot::Ref<godot::Shape3D> shape = get_shape(entry.component, entry.type);
                if (!shape.is_valid()) continue;
                if (mode == Engine::Collision_Shape::Mesh_Ref_Mode::Single) {
                    col -> assign_shape(shape, entry.xform);
                    return;
                }
                Engine::Collision_Shape::create(body_node, true) -> assign_shape(shape, entry.xform);
            }
        });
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
    #endif
}

namespace Vital::Engine {
    // Managers //
    void Network::setup_rpc() {
        godot::Dictionary reliable;
        reliable["rpc_mode"] = (int)godot::MultiplayerAPI::RPC_MODE_ANY_PEER;
        reliable["transfer_mode"] = (int)godot::MultiplayerPeer::TRANSFER_MODE_RELIABLE;
        reliable["call_local"] = false;
        reliable["channel"] = 0;
        rpc_config("on_receive", reliable);
        rpc_config("on_sync_dimension", reliable);
        rpc_config("on_sync_interior", reliable);
        rpc_config("on_sync_component_transform", reliable);
        rpc_config("on_sync_blendshape", reliable);
        rpc_config("on_sync_anim_layer", reliable);
        rpc_config("on_sync_anim_layer_filter", reliable);

        godot::Dictionary server_reliable = reliable.duplicate();
        server_reliable["rpc_mode"] = (int)godot::MultiplayerAPI::RPC_MODE_AUTHORITY;
        rpc_config("on_spawn_entity", server_reliable);
        rpc_config("on_destroy_entity", server_reliable);
        rpc_config("on_sync_state", server_reliable);
        rpc_config("on_sync_config", server_reliable);
        rpc_config("on_sync_fps_limit", server_reliable);
        rpc_config("on_set_authority", server_reliable);
        rpc_config("on_reparent_entity", server_reliable);
        rpc_config("on_spawn_wheel", server_reliable);
        rpc_config("on_sync_component_visible", server_reliable);
        rpc_config("on_sync_component_render", server_reliable);
        rpc_config("on_sync_shape", server_reliable);
        rpc_config("on_sync_wheel_config", server_reliable);
        rpc_config("on_sync_wheel_transform", server_reliable);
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

    #if defined(VSDK_Client)
    void Network::apply_shape(uint32_t net_id, godot::String shape_type, godot::Array params) {
        Engine::ISyncable* entity = Manager::Network::get_singleton() -> find_syncable(net_id);
        if (!entity) return;
        auto node = godot::Object::cast_to<godot::Node3D>(dynamic_cast<godot::Object*>(entity));
        if (!node) return;

        auto col = Engine::Collision_Shape::find_or_create(node, true);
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
            Engine::Collision_Shape::destroy_others(node, col);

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
                auto child = Engine::Collision_Shape::create(node, true);
                godot::Basis basis = godot::Basis::from_euler(godot::Vector3(godot::Math::deg_to_rad(rx), godot::Math::deg_to_rad(ry), godot::Math::deg_to_rad(rz)));
                child -> assign_shape(shape, godot::Transform3D(basis, godot::Vector3(px, py, pz)));
            }
        }
        else if (type == "mesh_ref") {
            std::string model_name;
            auto mode = Engine::Collision_Shape::Mesh_Ref_Mode::Single;
            std::vector<Engine::Collision_Shape::Mesh_Entry> entries;
            if (!Engine::Collision_Shape::Internal::unpack_mesh_ref(params, model_name, mode, entries)) return;
            Internal::apply_mesh_ref(net_id, model_name, mode, std::move(entries));
        }
        else Tool::log("warn", "Network.engine", fmt::format("`on_sync_shape` ignored — unknown type or bad params `{}`", Tool::to_std_string(shape_type)));
    }

    void Network::apply_reparent_entity(uint32_t net_id, uint32_t parent_net_id) {
        Engine::ISyncable* child_sync = Manager::Network::get_singleton() -> find_syncable(net_id);
        if (!child_sync) return;
        auto child_node = godot::Object::cast_to<godot::Node3D>(dynamic_cast<godot::Object*>(child_sync));
        if (!child_node) return;

        godot::Node* target = Engine::Core::get_singleton();
        if (parent_net_id != 0) {
            Engine::ISyncable* parent_sync = Manager::Network::get_singleton() -> find_syncable(parent_net_id);
            if (!parent_sync) return;
            auto parent_node = godot::Object::cast_to<godot::Node3D>(dynamic_cast<godot::Object*>(parent_sync));
            if (!parent_node) return;
            target = parent_node;
        }

        if (child_node -> is_inside_tree() && child_node -> get_parent() != target) child_node -> reparent(target, false);
        Engine::World::apply(child_node);
        child_sync -> set_sync_parent_net_id(parent_net_id);
        child_sync -> sync_last_position = child_sync -> get_sync_position();
        child_sync -> sync_last_rotation = child_sync -> get_sync_rotation();
        child_sync -> sync_last_velocity = godot::Vector3();
        child_sync -> reset_sync_state();
        {
            godot::Vector3 force_position, force_rotation;
            godot::Vector3 force_scale = godot::Vector3(1, 1, 1);
            if (Manager::Network::get_singleton() -> take_pending_force_transform(net_id, force_position, force_rotation, force_scale)) {
                child_node -> set_position(force_position);
                child_node -> set_rotation_degrees(force_rotation);
                child_node -> set_scale(force_scale);
                child_sync -> sync_last_position = force_position;
                child_sync -> sync_last_rotation = force_rotation;
                child_sync -> sync_sleeping = false;
                child_sync -> sync_accum = 0.0f;
            }
        }
    }
    #endif


    // Events //
    void Network::on_auth(int id, godot::PackedByteArray data) {
        Manager::Network::get_singleton() -> on_auth(id, data);
    }

    void Network::on_receive(godot::Dictionary data) {
        try { Manager::Network::get_singleton() -> on_receive(data); }
        catch (const std::exception& e) { Tool::log("warn", "Network.engine", fmt::format("dropped malformed packet — {}", e.what())); }
        catch (...) { Tool::log("warn", "Network.engine", "dropped malformed packet — unknown error"); }
    }

    void Network::on_kick(godot::String reason) {
        #if defined(VSDK_Client)
            if (Internal::rpc_sender() != 1) return;
            Manager::Network::get_singleton() -> set_kicked(Tool::to_std_string(reason));
        #endif
    }

    void Network::on_peer_authentication_failed(int id) {
        Manager::Network::get_singleton() -> on_peer_authentication_failed(id);
    }

    #if defined(VSDK_Client)
    void Network::on_authenticating(int id) {
        Manager::Network::get_singleton() -> on_authenticating(id);
    }

    void Network::on_connected_to_server() {
        Manager::Network::get_singleton() -> on_connected_to_server();
    }

    void Network::on_connection_failed() {
        Manager::Network::get_singleton() -> on_connection_failed();
    }

    void Network::on_server_disconnected() {
        Manager::Network::get_singleton() -> on_server_disconnected();
    }
    #else
    void Network::on_peer_connected(int id) {
        Manager::Network::get_singleton() -> on_peer_connected(id);
    }

    void Network::on_peer_disconnected(int id) {
        Manager::Network::get_singleton() -> on_peer_disconnected(id);
    }
    #endif

    void Network::on_spawn_entity(int net_id, int type_id, godot::String name, int authority, godot::Vector3 initial_position, godot::Vector3 initial_rotation) {
        #if defined(VSDK_Client)
            switch (static_cast<Engine::ISyncable::Type>(type_id)) {
                case Engine::ISyncable::Type::Model: {
                    std::string model_name = Tool::to_std_string(name);
                    auto it = Engine::Model::Internal::cache_loaded.find(model_name);
                    Engine::Model* object = memnew(Engine::Model);
                    object -> net_id = (uint32_t)net_id;
                    object -> pending_authority = authority;
                    object -> sync_authority = authority;
                    if (it != Engine::Model::Internal::cache_loaded.end()) {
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
                    Internal::register_spawned(object, authority, initial_position, initial_rotation);
                    Tool::Event::emit("entity:spawn", Tool::Stack({object, true}));
                    break;
                }
                case Engine::ISyncable::Type::PhysicsBody: {
                    std::string sub = Tool::to_std_string(name);
                    Engine::ISyncable* entity = nullptr;
                    Engine::Physics_Type sub_type = Engine::Physics_Type::Rigid;
                    if (sub == "rigid_body") {
                        sub_type = Engine::Physics_Type::Rigid;
                        auto body = memnew(Engine::Rigid_Body);
                        Engine::Core::get_singleton() -> add_child(body);
                        entity = body;
                    }
                    else if (sub == "static_body") {
                        sub_type = Engine::Physics_Type::Static;
                        auto body = memnew(Engine::Static_Body);
                        Engine::Core::get_singleton() -> add_child(body);
                        entity = body;
                    }
                    else if (sub == "character_body") {
                        sub_type = Engine::Physics_Type::Character;
                        auto body = memnew(Engine::Character_Body);
                        Engine::Core::get_singleton() -> add_child(body);
                        entity = body;
                    }
                    else if (sub == "animatable_body") {
                        sub_type = Engine::Physics_Type::Animatable;
                        auto body = memnew(Engine::Animatable_Body);
                        Engine::Core::get_singleton() -> add_child(body);
                        entity = body;
                    }
                    else if (sub == "vehicle_body") {
                        sub_type = Engine::Physics_Type::Vehicle;
                        auto body = memnew(Engine::Vehicle_Body);
                        Engine::Core::get_singleton() -> add_child(body);
                        entity = body;
                    }
                    else Tool::log("warn", "Network.engine", fmt::format("`on_spawn_entity` ignored — unknown physics body sub-type `{}`", Tool::to_std_string(name)));

                    if (entity) {
                        entity -> net_id = (uint32_t)net_id;
                        entity -> sync_authority = authority;
                        entity -> reset_sync_state();
                        Internal::register_spawned(entity, authority, initial_position, initial_rotation);
                        Tool::Event::emit("entity:spawn", Tool::Stack({entity, (int32_t)sub_type, true}));
                    }
                    break;
                }
                default: {
                    Tool::log("warn", "Network.engine", fmt::format("`on_spawn_entity` ignored — unknown type_id={}", type_id));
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
            Engine::ISyncable* entity = Manager::Network::get_singleton() -> find_syncable((uint32_t)net_id);
            if (!entity) return;
            entity -> set_sync_authority(peer_id);
        #endif
    }

    void Network::on_reparent_entity(int net_id, int parent_net_id) {
        #if defined(VSDK_Client)
            Engine::ISyncable* child_sync = Manager::Network::get_singleton() -> find_syncable((uint32_t)net_id);
            Engine::ISyncable* parent_sync = (parent_net_id != 0) ? Manager::Network::get_singleton() -> find_syncable((uint32_t)parent_net_id) : nullptr;
            bool child_ready = child_sync  != nullptr;
            bool parent_ready = (parent_net_id == 0) || (parent_sync != nullptr);
            if (child_ready && parent_ready) apply_reparent_entity((uint32_t)net_id, (uint32_t)parent_net_id);
            else Manager::Network::get_singleton() -> buffer_reparent((uint32_t)net_id, (uint32_t)parent_net_id);
        #endif
    }

    void Network::on_force_transform(int net_id, godot::Vector3 position, godot::Vector3 rotation, godot::Vector3 scale) {
        #if defined(VSDK_Client)
            Engine::ISyncable* entity = Manager::Network::get_singleton() -> find_syncable((uint32_t)net_id);
            if (!entity) {
                Manager::Network::get_singleton() -> buffer_force_transform((uint32_t)net_id, position, rotation, scale);
                return;
            }
            if (entity -> get_sync_parent_net_id() == 0 && Manager::Network::get_singleton() -> has_pending_reparent((uint32_t)net_id)) {
                Manager::Network::get_singleton() -> buffer_force_transform((uint32_t)net_id, position, rotation, scale);
                return;
            }

            auto node = entity -> get_sync_node();
            if (!node) return;
            if (entity -> get_sync_parent_net_id() != 0) {
                node -> set_position(position);
                node -> set_rotation_degrees(rotation);
            }
            else {
                node -> set_global_position(position);
                node -> set_rotation_degrees(rotation);
            }
            node -> set_scale(scale);
            entity -> sync_last_position = position;
            entity -> sync_last_rotation = rotation;
            entity -> sync_last_velocity = godot::Vector3();
            entity -> sync_sleeping = false;
            entity -> sync_accum = 0.0f;
        #endif
    }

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

    void Network::on_sync_component_visible(int net_id, godot::String component, bool state) {
        #if !defined(VSDK_Client)
            Manager::Network::rpc(false, "on_sync_component_visible", net_id, component, state);
        #else
            Engine::ISyncable* entity = Manager::Network::get_singleton() -> find_syncable((uint32_t)net_id);
            if (!entity) {
                Manager::Network::get_singleton() -> defer_component_visible_sync((uint32_t)net_id, component, state);
                return;
            }

            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;
            model -> apply_component_visible(Tool::to_std_string(component), state);
        #endif
    }

    void Network::on_sync_component_render(int net_id, godot::String component, bool state) {
        #if !defined(VSDK_Client)
            Manager::Network::rpc(false, "on_sync_component_render", net_id, component, state);
        #else
            Engine::ISyncable* entity = Manager::Network::get_singleton() -> find_syncable((uint32_t)net_id);
            if (!entity) {
                Manager::Network::get_singleton() -> defer_component_render_sync((uint32_t)net_id, component, state);
                return;
            }

            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;
            model -> apply_component_rendered(Tool::to_std_string(component), state);
        #endif
    }

    void Network::on_sync_component_transform(int net_id, godot::String component, godot::Transform3D transform) {
        Engine::ISyncable* entity = Manager::Network::get_singleton() -> find_syncable((uint32_t)net_id);

        #if defined(VSDK_Client)
            if (Internal::rpc_sender() != 1) return;
            if (!entity) {
                Manager::Network::get_singleton() -> defer_component_transform_sync((uint32_t)net_id, component, transform);
                return;
            }

            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;
            model -> apply_component_transform(Tool::to_std_string(component), transform);
        #else
            if (!entity) return;
            int sender = Internal::rpc_sender();
            if (sender != 0 && sender != entity -> get_sync_authority()) {
                Tool::log("warn", "Network.engine", fmt::format("`on_sync_component_transform` rejected — peer {} is not the sync authority (net_id={})", sender, net_id));
                Manager::Network::get_singleton() -> report_violation(sender, "component", "unauthorized", (uint32_t)net_id);
                return;
            }

            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;
            if (!model -> apply_component_transform(Tool::to_std_string(component), transform)) return;
            for (int pid : Manager::Network::get_singleton() -> get_connected_peers()) {
                if (pid == sender) continue;
                Manager::Network::rpc_id(false, pid, "on_sync_component_transform", net_id, component, transform);
            }
        #endif
    }

    void Network::on_sync_blendshape(int net_id, godot::String component, godot::String blend_shape, float value) {
        Engine::ISyncable* entity = Manager::Network::get_singleton() -> find_syncable((uint32_t)net_id);

        #if defined(VSDK_Client)
            if (Internal::rpc_sender() != 1) return;
            if (!entity) {
                Manager::Network::get_singleton() -> defer_blendshape_sync((uint32_t)net_id, component, blend_shape, value);
                return;
            }
            
            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;
            model -> apply_blendshape_value(Tool::to_std_string(component), Tool::to_std_string(blend_shape), value);
        #else
            if (!entity) return;
            int sender = Internal::rpc_sender();
            if (sender != 0 && sender != entity -> get_sync_authority()) {
                Tool::log("warn", "Network.engine", fmt::format("`on_sync_blendshape` rejected — peer {} is not the sync authority (net_id={})", sender, net_id));
                Manager::Network::get_singleton() -> report_violation(sender, "blendshape", "unauthorized", (uint32_t)net_id);
                return;
            }
            
            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;
            if (!model -> apply_blendshape_value(Tool::to_std_string(component), Tool::to_std_string(blend_shape), value)) return;
            for (int pid : Manager::Network::get_singleton() -> get_connected_peers()) {
                if (pid == sender) continue;
                Manager::Network::rpc_id(false, pid, "on_sync_blendshape", net_id, component, blend_shape, value);
            }
        #endif
    }

    void Network::on_sync_anim_layer(int net_id, int layer, int mode, godot::String name, bool loop, float speed, float weight, float blend_time) {
        Engine::ISyncable* entity = Manager::Network::get_singleton() -> find_syncable((uint32_t)net_id);
        #if defined(VSDK_Client)
            if (Internal::rpc_sender() != 1) return;
            if (!entity) {
                Manager::Network::get_singleton() -> defer_anim_layer_sync((uint32_t)net_id, layer, mode, name, loop, speed, weight, blend_time);
                return;
            }

            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;
            std::string std_name = Tool::to_std_string(name);
            switch (mode) {
                case 0: model -> apply_play_animation_layer(layer, std_name, loop, speed, weight, blend_time); break;
                case 1: model -> apply_stop_animation_layer(layer, blend_time); break;
                case 2: model -> apply_set_animation_layer_weight(layer, weight, blend_time); break;
                case 3: model -> apply_set_animation_layer_speed(layer, speed); break;
                default: Tool::log("warn", "Network.engine", fmt::format("`on_sync_anim_layer` ignored — unknown mode={}", mode)); break;
            }
        #else
            if (!entity) return;
            int sender = Internal::rpc_sender();
            if (sender != 0 && sender != entity -> get_sync_authority()) {
                Tool::log("warn", "Network.engine", fmt::format("`on_sync_anim_layer` rejected — peer {} is not the sync authority (net_id={})", sender, net_id));
                Manager::Network::get_singleton() -> report_violation(sender, "animation", "unauthorized", (uint32_t)net_id);
                return;
            }
            
            Manager::Network::rpc(false, "on_sync_anim_layer", net_id, layer, mode, name, loop, speed, weight, blend_time);
        #endif
    }

    void Network::on_sync_anim_layer_filter(int net_id, int layer, bool enabled, godot::PackedStringArray bones) {
        Engine::ISyncable* entity = Manager::Network::get_singleton() -> find_syncable((uint32_t)net_id);
        #if defined(VSDK_Client)
            if (Internal::rpc_sender() != 1) return;
            if (!entity) {
                std::vector<std::string> paths;
                paths.reserve(bones.size());
                for (int i = 0; i < bones.size(); ++i) paths.push_back(Tool::to_std_string(bones[i]));
                Manager::Network::get_singleton() -> defer_anim_layer_filter_sync((uint32_t)net_id, layer, enabled, paths);
                return;
            }

            auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity));
            if (!model) return;
            std::vector<std::string> paths;
            paths.reserve(bones.size());
            for (int i = 0; i < bones.size(); ++i) paths.push_back(Tool::to_std_string(bones[i]));
            model -> apply_set_animation_layer_filter(layer, enabled, paths);
        #else
            if (!entity) return;
            int sender = Internal::rpc_sender();
            if (sender != 0 && sender != entity -> get_sync_authority()) {
                Tool::log("warn", "Network.engine", fmt::format("`on_sync_anim_layer_filter` rejected — peer {} is not the sync authority (net_id={})", sender, net_id));
                Manager::Network::get_singleton() -> report_violation(sender, "animation", "unauthorized", (uint32_t)net_id);
                return;
            }

            if (auto model = godot::Object::cast_to<Engine::Model>(dynamic_cast<godot::Object*>(entity))) {
                std::vector<std::string> paths;
                paths.reserve(bones.size());
                for (int i = 0; i < bones.size(); ++i) paths.push_back(Tool::to_std_string(bones[i]));
                model -> apply_set_animation_layer_filter(layer, enabled, paths);
            }
            Manager::Network::rpc(false, "on_sync_anim_layer_filter", net_id, layer, enabled, bones);
        #endif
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
            if      (k == "radius")                 wheel -> set_radius((float)value);
            else if (k == "suspension_rest_length") wheel -> set_suspension_rest_length((float)value);
            else if (k == "suspension_travel")      wheel -> set_suspension_travel((float)value);
            else if (k == "suspension_stiffness")   wheel -> set_suspension_stiffness((float)value);
            else if (k == "suspension_max_force")   wheel -> set_suspension_max_force((float)value);
            else if (k == "damping_compression")    wheel -> set_damping_compression((float)value);
            else if (k == "damping_relaxation")     wheel -> set_damping_relaxation((float)value);
            else if (k == "use_as_traction")        wheel -> set_use_as_traction((bool)value);
            else if (k == "use_as_steering")        wheel -> set_use_as_steering((bool)value);
            else if (k == "friction_slip")          wheel -> set_friction_slip((float)value);
            else if (k == "roll_influence")         wheel -> set_roll_influence((float)value);
            else Tool::log("warn", "Network.engine", fmt::format("`on_sync_wheel_config` ignored — unknown key `{}`", Tool::to_std_string(key)));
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
}
