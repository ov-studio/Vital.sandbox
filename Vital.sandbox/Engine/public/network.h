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

// TODO: Improve
namespace Vital::Engine {
    class Network : public godot::Node {
        GDCLASS(Network, godot::Node)

        private:
            static void _bind_methods() {
                godot::ClassDB::bind_method(godot::D_METHOD("setup_rpc"), &Network::setup_rpc);
                godot::ClassDB::bind_method(godot::D_METHOD("_receive", "data"), &Network::_receive);
                godot::ClassDB::bind_method(godot::D_METHOD("_spawn_entity", "net_id", "type_id", "name", "authority"), &Network::_spawn_entity);
                godot::ClassDB::bind_method(godot::D_METHOD("_destroy_entity", "net_id"), &Network::_destroy_entity);
                godot::ClassDB::bind_method(godot::D_METHOD("_set_authority", "net_id", "peer_id"), &Network::_set_authority);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_entities", "data"), &Network::_sync_entities);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_state", "data"), &Network::_sync_state);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_client", "data"), &Network::_sync_client);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_config", "rate", "buffer_delay_max", "jitter_margin", "snap_threshold"), &Network::_sync_config);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_fps_limit", "limit"), &Network::_sync_fps_limit);
                godot::ClassDB::bind_method(godot::D_METHOD("_wake_sync"), &Network::_wake_sync);
                godot::ClassDB::bind_method(godot::D_METHOD("_kick", "reason"), &Network::_kick);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_shape", "net_id", "shape_type", "params"), &Network::_sync_shape);
                godot::ClassDB::bind_method(godot::D_METHOD("_reparent_entity", "net_id", "parent_net_id"), &Network::_reparent_entity);
                godot::ClassDB::bind_method(godot::D_METHOD("_spawn_wheel", "net_id", "wheel_id", "position", "rotation"), &Network::_spawn_wheel);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_wheel_config", "net_id", "wheel_id", "key", "value"), &Network::_sync_wheel_config);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_wheel_transform", "net_id", "wheel_id", "position", "rotation"), &Network::_sync_wheel_transform);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_anim_layer", "net_id", "layer", "mode", "name", "loop", "speed", "weight", "blend_time"), &Network::_sync_anim_layer);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_anim_layer_filter", "net_id", "layer", "enabled", "bones"), &Network::_sync_anim_layer_filter);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_component_visible", "net_id", "component", "state"), &Network::_sync_component_visible);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_component_render", "net_id", "component", "state"), &Network::_sync_component_render);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_component_transform", "net_id", "component", "transform"), &Network::_sync_component_transform);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_blendshape", "net_id", "component", "blend_shape", "value"), &Network::_sync_blendshape);
                godot::ClassDB::bind_method(godot::D_METHOD("_force_transform", "net_id", "pos", "rot", "scale"), &Network::_force_transform);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_dimension", "net_id", "dimension"), &Network::_sync_dimension);
                godot::ClassDB::bind_method(godot::D_METHOD("_sync_interior", "net_id", "interior"), &Network::_sync_interior);
                godot::ClassDB::bind_method(godot::D_METHOD("_on_auth", "id", "data"), &Network::_on_auth);
                godot::ClassDB::bind_method(godot::D_METHOD("_on_peer_authentication_failed", "id"), &Network::_on_peer_authentication_failed);
                #if defined(VSDK_Client)
                godot::ClassDB::bind_method(godot::D_METHOD("_on_peer_authenticating", "id"), &Network::_on_peer_authenticating);
                godot::ClassDB::bind_method(godot::D_METHOD("_on_connected_to_server"), &Network::_on_connected_to_server);
                godot::ClassDB::bind_method(godot::D_METHOD("_on_connection_failed"), &Network::_on_connection_failed);
                godot::ClassDB::bind_method(godot::D_METHOD("_on_server_disconnected"), &Network::_on_server_disconnected);
                #else
                godot::ClassDB::bind_method(godot::D_METHOD("_on_peer_connected", "id"), &Network::_on_peer_connected);
                godot::ClassDB::bind_method(godot::D_METHOD("_on_peer_disconnected", "id"), &Network::_on_peer_disconnected);
                #endif
            }
        public:
            // Members //
            std::function<void(int, const godot::PackedByteArray&)> on_auth;
            std::function<void(int)> on_peer_authentication_failed;
            #if defined(VSDK_Client)
            std::function<void(int)> on_peer_authenticating;
            std::function<void()> on_connected_to_server;
            std::function<void()> on_connection_failed;
            std::function<void()> on_server_disconnected;
            #else
            std::function<void(int)> on_peer_connected;
            std::function<void(int)> on_peer_disconnected;
            #endif


            // Managers //
            void setup_rpc();


            // Signals //
            void _receive(godot::Dictionary data);
            void _spawn_entity(int net_id, int type_id, godot::String name, int authority, godot::Vector3 init_pos, godot::Vector3 init_rot);
            void _destroy_entity(int net_id);
            void _reparent_entity(int net_id, int parent_net_id);
            void _set_authority(int net_id, int peer_id);
            void _sync_entities(godot::PackedByteArray data);
            void _sync_state(godot::PackedByteArray data);
            void _sync_client(godot::PackedByteArray data);
            void _sync_config(int rate, float buffer_delay_max, float jitter_margin, float snap_threshold);
            void _sync_fps_limit(int limit);
            void _wake_sync();
            void _kick(godot::String reason);
            void _sync_shape(int net_id, godot::String shape_type, godot::Array params);
            static void apply_shape(uint32_t net_id, godot::String shape_type, godot::Array params);
            // Rebuilds "mesh_ref" shapes (see Collision_Shape::set_shape_mesh) locally
            // from the client's own already-loaded model *asset* (referenced by name)
            // instead of transmitted vertex/face data. The model entity doesn't have to
            // exist (it may already be destroyed), only the asset must be - if it isn't
            // loaded yet the call waits for it. Retries itself (via Core::enqueue) until
            // the body is registered, then waits for it to be in-tree via Core::execute_when_ready.
            static void apply_mesh_ref(uint32_t net_id, const std::string& model_name, Collision_Shape::MeshRefMode mode, std::vector<Collision_Shape::MeshEntry> entries, int attempt = 0);
            static void apply_reparent_entity(uint32_t net_id, uint32_t parent_net_id);
            void _spawn_wheel(int net_id, int wheel_id, godot::Vector3 position, godot::Vector3 rotation);
            void _sync_wheel_config(int net_id, int wheel_id, godot::String key, godot::Variant value);
            void _sync_wheel_transform(int net_id, int wheel_id, godot::Vector3 position, godot::Vector3 rotation);
            void _sync_anim_layer(int net_id, int layer, int mode, godot::String name, bool loop, float speed, float weight, float blend_time);
            void _sync_anim_layer_filter(int net_id, int layer, bool enabled, godot::PackedStringArray bones);
            void _sync_component_visible(int net_id, godot::String component, bool state);
            void _sync_component_render(int net_id, godot::String component, bool state);
            void _sync_component_transform(int net_id, godot::String component, godot::Transform3D transform);
            void _sync_blendshape(int net_id, godot::String component, godot::String blend_shape, float value);
            void _force_transform(int net_id, godot::Vector3 pos, godot::Vector3 rot, godot::Vector3 scale = godot::Vector3(1,1,1));
            void _sync_dimension(int net_id, int dimension);
            void _sync_interior(int net_id, int interior);
            void sync_world(int net_id, int value, bool dimension);
            // Authentication (SceneMultiplayer auth_callback) - peers are only admitted after the server accepts them //
            std::function<void(int, const godot::PackedByteArray&)> on_auth;
            std::function<void(int)> on_peer_authentication_failed;
            void _on_auth(int id, godot::PackedByteArray data);
            void _on_peer_authentication_failed(int id);
            #if defined(VSDK_Client)
            std::function<void(int)> on_peer_authenticating;
            void _on_peer_authenticating(int id);
            std::function<void()> on_connected_to_server;
            std::function<void()> on_connection_failed;
            std::function<void()> on_server_disconnected;
            void _on_connected_to_server();
            void _on_connection_failed();
            void _on_server_disconnected();
            #else
            std::function<void(int)> on_peer_connected;
            std::function<void(int)> on_peer_disconnected;
            void _on_peer_connected(int id);
            void _on_peer_disconnected(int id);
            #endif
    };
}
