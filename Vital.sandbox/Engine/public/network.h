/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: network.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Network Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Engine/public/core.h>
#include <Vital.sandbox/Engine/public/syncable.h>
#include <Vital.sandbox/Engine/public/collision_shape.h>


/////////////////////////////
// Vital: Engine: Network //
/////////////////////////////

namespace Vital::Engine {
    class Vehicle_Wheel;

    class Network : public godot::Node {
        GDCLASS(Network, godot::Node)

        public:
            struct Payload {
                int id = 0;
                godot::PackedByteArray data;
            };
        private:
            // Internals //
            struct Internal {
                public:
                    // Constants //
                    #if defined(VSDK_Client)
                    static constexpr int MESH_REF_MAX_ATTEMPTS = 600;
                    #endif


                    // Helpers //
                    static int rpc_sender();
                    static void sync_world(int net_id, int value, bool dimension);
                    #if defined(VSDK_Client)
                    static void register_spawned(Engine::ISyncable* entity, int authority, godot::Vector3 position, godot::Vector3 rotation);
                    static void apply_mesh_ref(uint32_t net_id, const std::string& model_name, Collision_Shape::MeshRefMode mode, std::vector<Collision_Shape::MeshEntry> entries, int attempt = 0);
                    static godot::Node3D* find_vehicle_node(uint32_t net_id);
                    static Engine::Vehicle_Wheel* find_wheel(godot::Node3D* vehicle, int index);
                    #endif
            };


            // Members //
            std::unordered_map<std::string, std::function<void(const Payload&)>> handlers;


            // Instantiators //
            static void _bind_methods() {
                godot::ClassDB::bind_method(godot::D_METHOD("on_auth", "id", "data"), &Network::on_auth);
                godot::ClassDB::bind_method(godot::D_METHOD("on_receive", "data"), &Network::on_receive);
                godot::ClassDB::bind_method(godot::D_METHOD("on_kick", "reason"), &Network::on_kick);
                godot::ClassDB::bind_method(godot::D_METHOD("on_peer_authentication_failed", "id"), &Network::on_peer_authentication_failed);
                #if defined(VSDK_Client)
                godot::ClassDB::bind_method(godot::D_METHOD("on_authenticating", "id"), &Network::on_authenticating);
                godot::ClassDB::bind_method(godot::D_METHOD("on_connected_to_server"), &Network::on_connected_to_server);
                godot::ClassDB::bind_method(godot::D_METHOD("on_connection_failed"), &Network::on_connection_failed);
                godot::ClassDB::bind_method(godot::D_METHOD("on_server_disconnected"), &Network::on_server_disconnected);
                #else
                godot::ClassDB::bind_method(godot::D_METHOD("on_peer_connected", "id"), &Network::on_peer_connected);
                godot::ClassDB::bind_method(godot::D_METHOD("on_peer_disconnected", "id"), &Network::on_peer_disconnected);
                #endif

                godot::ClassDB::bind_method(godot::D_METHOD("on_spawn_entity", "net_id", "type_id", "name", "authority", "initial_position", "initial_rotation"), &Network::on_spawn_entity);
                godot::ClassDB::bind_method(godot::D_METHOD("on_destroy_entity", "net_id"), &Network::on_destroy_entity);
                godot::ClassDB::bind_method(godot::D_METHOD("on_set_authority", "net_id", "peer_id"), &Network::on_set_authority);
                godot::ClassDB::bind_method(godot::D_METHOD("on_reparent_entity", "net_id", "parent_net_id"), &Network::on_reparent_entity);
                godot::ClassDB::bind_method(godot::D_METHOD("on_force_transform", "net_id", "position", "rotation", "scale"), &Network::on_force_transform);
                godot::ClassDB::bind_method(godot::D_METHOD("on_spawn_wheel", "net_id", "wheel_id", "position", "rotation"), &Network::on_spawn_wheel);

                godot::ClassDB::bind_method(godot::D_METHOD("on_wake_sync"), &Network::on_wake_sync);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_config", "rate", "buffer_delay_max", "jitter_margin", "snap_threshold"), &Network::on_sync_config);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_fps_limit", "limit"), &Network::on_sync_fps_limit);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_entities", "data"), &Network::on_sync_entities);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_state", "data"), &Network::on_sync_state);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_client", "data"), &Network::on_sync_client);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_dimension", "net_id", "dimension"), &Network::on_sync_dimension);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_interior", "net_id", "interior"), &Network::on_sync_interior);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_shape", "net_id", "shape_type", "params"), &Network::on_sync_shape);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_wheel_config", "net_id", "wheel_id", "key", "value"), &Network::on_sync_wheel_config);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_wheel_transform", "net_id", "wheel_id", "position", "rotation"), &Network::on_sync_wheel_transform);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_anim_layer", "net_id", "layer", "mode", "name", "loop", "speed", "weight", "blend_time"), &Network::on_sync_anim_layer);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_anim_layer_filter", "net_id", "layer", "enabled", "bones"), &Network::on_sync_anim_layer_filter);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_component_visible", "net_id", "component", "state"), &Network::on_sync_component_visible);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_component_render", "net_id", "component", "state"), &Network::on_sync_component_render);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_component_transform", "net_id", "component", "transform"), &Network::on_sync_component_transform);
                godot::ClassDB::bind_method(godot::D_METHOD("on_sync_blendshape", "net_id", "component", "blend_shape", "value"), &Network::on_sync_blendshape);
            }
        public:
            // Managers //
            void setup_rpc();
            #if defined(VSDK_Client)
            static void apply_shape(uint32_t net_id, godot::String shape_type, godot::Array params);
            static void apply_reparent_entity(uint32_t net_id, uint32_t parent_net_id);
            #endif


            // Setters //
            void set_handler(const std::string& type, std::function<void(const Payload&)> handler);


            // Misc //
            void signal(const std::string& type, const Payload& payload = {});


            // Events //
            void on_auth(int id, godot::PackedByteArray data);
            void on_receive(godot::Dictionary data);
            void on_kick(godot::String reason);
            void on_peer_authentication_failed(int id);
            #if defined(VSDK_Client)
            void on_authenticating(int id);
            void on_connected_to_server();
            void on_connection_failed();
            void on_server_disconnected();
            #else
            void on_peer_connected(int id);
            void on_peer_disconnected(int id);
            #endif

            void on_spawn_entity(int net_id, int type_id, godot::String name, int authority, godot::Vector3 initial_position, godot::Vector3 initial_rotation);
            void on_destroy_entity(int net_id);
            void on_set_authority(int net_id, int peer_id);
            void on_reparent_entity(int net_id, int parent_net_id);
            void on_force_transform(int net_id, godot::Vector3 position, godot::Vector3 rotation, godot::Vector3 scale = godot::Vector3(1,1,1));
            void on_spawn_wheel(int net_id, int wheel_id, godot::Vector3 position, godot::Vector3 rotation);

            void on_wake_sync();
            void on_sync_config(int rate, float buffer_delay_max, float jitter_margin, float snap_threshold);
            void on_sync_fps_limit(int limit);
            void on_sync_entities(godot::PackedByteArray data);
            void on_sync_state(godot::PackedByteArray data);
            void on_sync_client(godot::PackedByteArray data);
            void on_sync_dimension(int net_id, int dimension);
            void on_sync_interior(int net_id, int interior);
            void on_sync_shape(int net_id, godot::String shape_type, godot::Array params);
            void on_sync_wheel_config(int net_id, int wheel_id, godot::String key, godot::Variant value);
            void on_sync_wheel_transform(int net_id, int wheel_id, godot::Vector3 position, godot::Vector3 rotation);
            void on_sync_anim_layer(int net_id, int layer, int mode, godot::String name, bool loop, float speed, float weight, float blend_time);
            void on_sync_anim_layer_filter(int net_id, int layer, bool enabled, godot::PackedStringArray bones);
            void on_sync_component_visible(int net_id, godot::String component, bool state);
            void on_sync_component_render(int net_id, godot::String component, bool state);
            void on_sync_component_transform(int net_id, godot::String component, godot::Transform3D transform);
            void on_sync_blendshape(int net_id, godot::String component, godot::String blend_shape, float value);
    };
}
