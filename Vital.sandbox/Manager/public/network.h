/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Manager: network.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Network Manager
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#if !defined(VSDK_Client)
#include <Vital.sandbox/Config/server.h>
#endif
#include <Vital.sandbox/Engine/public/network.h>
#include <Vital.sandbox/Engine/public/syncable.h>


//////////////////////////////
// Vital: Manager: Network //
//////////////////////////////

namespace Vital::Engine {
    class ISyncable;
}

namespace Vital::Manager {
    class Network : public godot::Node, public Tool::Base<Network> {
        friend class Tool::Base<Network>;

        public:
            static constexpr const char* Name = "Network.manager";
        private:
            // Internals //
            struct Internal {
                public:
                    // Constants //
                    static constexpr int SYNC_PAYLOAD_LIMIT             = 1188;
                    static constexpr float SYNC_REFRESH_INTERVAL        = 1.0f;
                    static constexpr float SYNC_STALE_UPLOAD            = 0.25f;
                    static constexpr int SYNC_FAR_IDLE_PERIODS          = 5;
                    static constexpr double ENET_PEER_PACKET_LOSS_SCALE = 65536.0;
                    static constexpr uint8_t AUTH_VERSION               = 2;
                    static constexpr int AUTH_MAX_PAYLOAD               = 512;
                    static constexpr int AUTH_MAX_FINGERPRINT           = 256;
                    static constexpr double AUTH_TIMEOUT                = 5.0;


                    // Members //
                    #if defined(VSDK_Client)
                    static inline std::string pending_logo;
                    static inline bool custom_icon = false;
                    static inline std::atomic<uint32_t> local_generation { 0 };
                    static inline int local_pid = -1;
                    static inline int local_port = 0;
                    static inline std::string local_game;
                    static inline bool local_booting = false;
                    static inline bool local_joined = false;
                    #endif


                    // Helpers //
                    static godot::SceneMultiplayer* get_scene_multiplayer();
                    static const std::vector<std::pair<const char*, const char*>>& get_signal_bindings();
                    #if defined(VSDK_Client)
                    static std::string get_server_path();
                    #endif
                    static void set_sync_last(Engine::ISyncable* entity, const godot::Vector3& position, const godot::Vector3& rotation, const godot::Vector3& velocity, const godot::Vector3& scale);
                    #if defined(VSDK_Client)
                    static godot::Node3D* set_node_transform(Engine::ISyncable* entity, const godot::Vector3& position, const godot::Vector3& rotation);
                    #endif
                    static bool sync_refresh_due(float& timer, float delta);
                    static godot::Ref<godot::ENetPacketPeer> enet_peer_for(const godot::Ref<godot::ENetMultiplayerPeer>& peer, int peer_id);
                    static void apply_peer_timeout(const godot::Ref<godot::ENetPacketPeer>& ep);
                    static void release_peer();
                    #if defined(VSDK_Client)
                    static void emit_connect_fail(const std::string& reason, Tool::Stack status = {});
                    static std::string fetch_logo(const std::string& url);
                    static void apply_window_icon(const std::string& data);
                    static void reset_window_icon();
                    #else
                    static bool parse_auth_payload(const godot::PackedByteArray& data, int& client_major, std::string& fingerprint);
                    #endif


                    // Misc //
                    #if defined(VSDK_Client)
                    static bool is_singleplayer_server(const std::string& ip, int port);
                    static bool connect_to_server(const std::string& ip, int port, int http_port);
                    static bool reconnect();
                    static bool disconnect_from_server();
                    static bool start_singleplayer(const std::string& game);
                    static void stop_singleplayer();
                    static bool launch_singleplayer(const std::string& game);
                    static void fail_singleplayer(const std::string& message);
                    #else
                    static bool host(Config::Server& config);
                    static bool close();
                    static void disconnect_peer(int peer_id, const std::string& reason);
                    #endif
                    static void set_fps_limit(int limit);
                    static bool send(const Tool::Stack& stack, int peer_id);
                    static bool broadcast_sync(const godot::PackedByteArray& data);
            };

            #if !defined(VSDK_Client)  
            struct Auth_Rate {
                std::chrono::steady_clock::time_point start;
                int count = 0;
            };

            struct Violation_Rate {
                std::chrono::steady_clock::time_point last_emit;
                int pending = 0;
                bool emitted = false;
            };

            struct Sync_Update {
                Engine::ISyncable* model;
                godot::Vector3 position;
                godot::Vector3 rotation;
                godot::Vector3 velocity;
                godot::Vector3 scale;
                uint16_t stamp;
            };

            struct Sync_Observer {
                int peer;
                godot::Vector3 position;
                int dimension;
                int interior;
            };

            #else
            struct Pending_Blendshape { 
                godot::String component; 
                godot::String blend_shape; 
                float value; 
            };
            #endif


            // Members //
            godot::Ref<godot::ENetMultiplayerPeer> peer;
            Engine::Network* node = nullptr;
            std::vector<Engine::ISyncable*> sync_models;
            std::mutex state_mutex;
            std::mutex sync_models_mutex;
            std::unordered_map<uint32_t, Engine::ISyncable*> sync_id_map;
            std::vector<Engine::ISyncable*> sync_pending;
            std::mutex sync_pending_mutex;
            float sync_interval = 1.0f / static_cast<float>(Engine::ISyncable::Config{}.rate);

            #if defined(VSDK_Client)
            godot::PackedByteArray sync_batch_buf;
            std::unordered_map<uint32_t, std::tuple<godot::Vector3, godot::Vector3, godot::Vector3, godot::Vector3>> pending_transform_syncs;
            std::unordered_map<uint32_t, std::tuple<godot::Vector3, godot::Vector3, godot::Vector3>> pending_force_transform_syncs;
            std::unordered_map<uint32_t, uint32_t> pending_reparent_syncs;
            std::array<std::unordered_map<uint32_t, int>, 2> pending_world_syncs;
            std::unordered_map<uint32_t, std::vector<std::pair<godot::String, bool>>> pending_component_visible_syncs;
            std::unordered_map<uint32_t, std::vector<std::pair<godot::String, bool>>> pending_component_render_syncs;
            std::unordered_map<uint32_t, std::vector<std::pair<godot::String, godot::Transform3D>>> pending_component_transform_syncs;
            std::unordered_map<uint32_t, std::vector<Pending_Blendshape>> pending_blendshape_syncs;
            std::unordered_map<uint32_t, std::vector<std::tuple<int, int, godot::String, bool, float, float, float>>> pending_anim_layer_syncs;
            std::unordered_map<uint32_t, std::vector<std::tuple<int, bool, std::vector<std::string>>>> pending_anim_layer_filter_syncs;
            std::unordered_map<uint32_t, std::pair<godot::String, godot::Array>> pending_shape_syncs;

            int fps_limit_server = 0;
            int fps_limit_client = 0;
            std::string reconnect_ip;
            int reconnect_port = 0;
            int reconnect_http_port = -1;
            std::string server_name;
            std::string server_logo_url;
            int server_players = -1;
            int server_max_peers = -1;
            bool kicked = false;
            std::string kick_reason;

            #else
            int fps_limit = 0;
            std::unordered_set<int> connected_peers;
            std::atomic<int> admitted_count{0};
            bool local_joined = false;
            std::unordered_map<int, std::string> peer_serials;
            std::unordered_map<std::string, Auth_Rate> auth_rate;
            std::map<std::tuple<int, std::string, std::string>, Violation_Rate> violation_rate;
            const Config::Server* server_config = nullptr;
            std::string server_ip;
            #endif


            // Helpers //
            void create();
            void destroy();
            void wire_signals();
            void unwire_signals();
            bool setup_authentication();
            std::vector<Engine::ISyncable*> flush_pending_syncables();
            std::vector<Engine::ISyncable*> snapshot_syncables();
            double get_peer_statistic(int peer_id, godot::ENetPacketPeer::PeerStatistic statistic) const;
            #if defined(VSDK_Client)
            void apply_fps_limit();

            template<typename Map>
            std::optional<typename Map::mapped_type> take_pending(Map& map, uint32_t net_id) {
                std::lock_guard<std::mutex> lock(state_mutex);
                auto it = map.find(net_id);
                if (it == map.end()) return std::nullopt;
                std::optional<typename Map::mapped_type> value = std::move(it -> second);
                map.erase(it);
                return value;
            }

            template<typename Visitor>
            void visit_pending(Visitor&& visit) {
                visit(pending_transform_syncs);
                visit(pending_force_transform_syncs);
                visit(pending_reparent_syncs);
                for (auto& pending : pending_world_syncs) visit(pending);
                visit(pending_component_visible_syncs);
                visit(pending_component_render_syncs);
                visit(pending_component_transform_syncs);
                visit(pending_blendshape_syncs);
                visit(pending_anim_layer_syncs);
                visit(pending_anim_layer_filter_syncs);
                visit(pending_shape_syncs);
            }
            #endif

            template<typename... Args>
            static void dispatch_rpc(int peer_id, const char* method, const Args&... args) {
                auto net_node = Manager::Network::get_singleton() -> get_node();
                if (!net_node) return;
                if (peer_id < 0) net_node -> rpc(godot::StringName(method), args...);
                else net_node -> rpc_id(peer_id, godot::StringName(method), args...);
            }
        public:
            // Instantiators //
            Network() = default;
            ~Network() = default;


            // Managers //
            void teardown();
            void poll();
            void register_syncable(Engine::ISyncable* entity);
            void register_syncable_locked(Engine::ISyncable* entity);
            void unregister_syncable(Engine::ISyncable* entity);
            void enqueue_syncable_registration(Engine::ISyncable* entity);
            void wake_all_syncables();
            void sync_tick(double delta);
            #if defined(VSDK_Client)
            void reset();
            void replay_pending_syncs(Engine::ISyncable* entity, bool smooth = false);
            void destroy_all_syncables();
            void buffer_reparent(uint32_t child_net_id, uint32_t parent_net_id);
            void buffer_force_transform(uint32_t net_id, godot::Vector3 position, godot::Vector3 rotation, godot::Vector3 scale = godot::Vector3(1, 1, 1));
            void defer_world_sync(uint32_t net_id, int value, bool dimension);
            void defer_transform_sync(uint32_t net_id, const godot::Vector3& position, const godot::Vector3& rotation, const godot::Vector3& velocity, const godot::Vector3& scale = godot::Vector3(1, 1, 1));
            void defer_component_visible_sync(uint32_t net_id, const godot::String& component, bool state);
            void defer_component_render_sync(uint32_t net_id, const godot::String& component, bool state);
            void defer_component_transform_sync(uint32_t net_id, const godot::String& component, const godot::Transform3D& transform);
            void defer_blendshape_sync(uint32_t net_id, const godot::String& component, const godot::String& blend_shape, float value);
            void defer_anim_layer_sync(uint32_t net_id, int layer, int mode, const godot::String& name, bool loop, float speed, float weight, float blend_time);
            void defer_anim_layer_filter_sync(uint32_t net_id, int layer, bool enabled, const std::vector<std::string>& bone_paths);
            void defer_shape_sync(uint32_t net_id, const godot::String& shape_type, const godot::Array& params);
            void apply_sync_config(int rate, float buffer_delay_max, float jitter_margin, float snap_threshold);
            void apply_server_fps_limit(int limit);
            void connect_to_server(const std::string& ip, int port, int http_port = -1);
            void disconnect_from_server();
            void reconnect();
            void start_singleplayer(const std::string& game);
            #else
            void host(Config::Server& config);
            void close();
            void disconnect_peer(int peer_id, const std::string& reason = "");
            void send_full_state_to_peer(int peer_id);
            #endif


            // Checkers //
            bool is_connected() const;
            bool is_connecting() const;
            #if !defined(VSDK_Client)
            bool is_peer_valid(int peer_id) const;
            #else
            bool is_starting_singleplayer() const;
            bool has_pending_reparent(uint32_t child_net_id);
            #endif


            // Getters //
            Engine::Network* get_node() const;
            int get_fps_limit() const;
            Engine::ISyncable::Config& get_sync_config();
            std::string get_server_ip() const;
            #if defined(VSDK_Client)
            int get_server_port() const;
            int get_server_http_port() const;
            std::string get_server_name() const;
            std::string get_server_logo_url() const;
            int get_server_players() const;
            int get_server_max_peers() const;
            #else
            const Config::Server& get_server_config() const;
            const std::unordered_set<int>& get_connected_peers() const;
            #endif
            
            int get_peer_id() const;
            double get_peer_rtt(int peer_id) const;
            double get_peer_packet_loss(int peer_id) const;
            #if !defined(VSDK_Client)
            std::string get_peer_serial(int peer_id) const;
            int get_peer_count() const;
            int get_admitted_count() const;
            #endif


            // Setters //
            void set_fps_limit(int limit);
            #if defined(VSDK_Client)
            void set_kicked(const std::string& reason);
            #endif


            // Misc //
            template<typename... Args>
            static void rpc(bool deferred, const char* method, Args... args) {
                if (deferred) Engine::Core::get_singleton() -> enqueue([method, args...]() { dispatch_rpc(-1, method, args...); });
                else dispatch_rpc(-1, method, args...);
            }

            template<typename... Args>
            static void rpc_id(bool deferred, int peer_id, const char* method, Args... args) {
                if (deferred) Engine::Core::get_singleton() -> enqueue([peer_id, method, args...]() { dispatch_rpc(peer_id, method, args...); });
                else dispatch_rpc(peer_id, method, args...);
            }

            #if !defined(VSDK_Client)
            template<typename... Args>
            static void rpc_except(int excluded_peer, const char* method, Args... args) {
                for (int peer_id : get_singleton() -> get_connected_peers()) {
                    if (peer_id != excluded_peer) rpc_id(false, peer_id, method, args...);
                }
            }
            #endif

            void send(const Tool::Stack& stack, int peer_id = 0);
            void send_to_server(const Tool::Stack& stack);
            void broadcast(const Tool::Stack& stack);
            void broadcast_sync(const godot::PackedByteArray& data);
            void dispatch_sync_batch(const godot::PackedByteArray& data);
            void dispatch_client_sync(const godot::PackedByteArray& data, int sender);
            Engine::ISyncable* find_syncable(uint32_t net_id);
            #if defined(VSDK_Client)
            bool take_pending_force_transform(uint32_t net_id, godot::Vector3& out_position, godot::Vector3& out_rotation, godot::Vector3& out_scale);
            #else
            void assert_peer(int peer_id) const;
            void report_violation(int peer_id, const std::string& category, const std::string& reason, uint32_t net_id = 0);
            #endif


            // Events //
            void on_auth(int id, const godot::PackedByteArray& data);
            void on_receive(godot::Dictionary data);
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
    };
}
