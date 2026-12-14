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

// TODO: Improve

namespace Vital::Engine { 
    class ISyncable; 
}

namespace Vital::Manager {
    class Network : public godot::Node, public Tool::Base<Network> {
        friend class Tool::Base<Network>;
        public:
            static constexpr const char* Name = "Network.manager";
            static constexpr uint32_t STATE_DUMP_MAGIC = 0x56535354u;
            static constexpr double ENET_PEER_PACKET_LOSS_SCALE = 65536.0;
        private:
            godot::Ref<godot::ENetMultiplayerPeer> peer;
            Engine::Network* node = nullptr;

            std::vector<Engine::ISyncable*> sync_models;
            std::mutex sync_models_mutex;
            std::unordered_map<uint32_t, Engine::ISyncable*> sync_id_map;
            std::vector<Engine::ISyncable*> sync_pending;
            std::mutex sync_pending_mutex;

            #if defined(VSDK_Client)
            std::unordered_map<uint32_t, std::pair<godot::String, godot::Array>> pending_shape_syncs;
            std::mutex pending_shape_mutex;
            std::unordered_map<uint32_t, std::tuple<godot::Vector3, godot::Vector3, godot::Vector3, godot::Vector3>> pending_transform_syncs;
            std::mutex pending_transform_mutex;
            std::unordered_map<uint32_t, std::tuple<godot::Vector3, godot::Vector3, godot::Vector3>> pending_force_transform_syncs;
            std::mutex pending_force_transform_mutex;
            std::unordered_map<uint32_t, uint32_t> pending_reparent_syncs;
            std::mutex pending_reparent_mutex;

            // component_visible: net_id → list of (component_pattern, state) pairs
            // component_render:  net_id → list of (component_pattern, state) pairs
            // Both keyed by net_id; applied in replay_pending_syncs when the entity registers.
            std::unordered_map<uint32_t, std::vector<std::pair<godot::String, bool>>> pending_component_visible_syncs;
            std::mutex pending_component_visible_mutex;
            std::unordered_map<uint32_t, std::vector<std::pair<godot::String, bool>>> pending_component_render_syncs;
            std::mutex pending_component_render_mutex;

            // component_transform: net_id → list of (component, local transform) pairs, applied in order.
            std::unordered_map<uint32_t, std::vector<std::pair<godot::String, godot::Transform3D>>> pending_component_transform_syncs;
            std::mutex pending_component_transform_mutex;

            // blendshape: net_id → list of (component, blendshape, value) entries, applied in order.
            struct Pending_Blendshape { godot::String component; godot::String blend_shape; float value; };
            std::unordered_map<uint32_t, std::vector<Pending_Blendshape>> pending_blendshape_syncs;
            std::mutex pending_blendshape_mutex;

            // dimension / interior: net_id → last value received before the entity registered.
            std::unordered_map<uint32_t, int> pending_dimension_syncs;
            std::unordered_map<uint32_t, int> pending_interior_syncs;
            std::mutex pending_dimension_mutex;

            // anim_layer: net_id → list of (layer, mode, name, loop, speed, weight, blend_time) entries.
            // anim_layer_filter: net_id → list of (layer, enabled, bone_paths) entries.
            // Both keyed by net_id; applied in order in replay_pending_syncs when the entity registers.
            std::unordered_map<uint32_t, std::vector<std::tuple<int, int, godot::String, bool, float, float, float>>> pending_anim_layer_syncs;
            std::mutex pending_anim_layer_mutex;
            std::unordered_map<uint32_t, std::vector<std::tuple<int, bool, std::vector<std::string>>>> pending_anim_layer_filter_syncs;
            std::mutex pending_anim_layer_filter_mutex;
            #endif
            godot::PackedByteArray sync_batch_buf;

            float sync_interval = 1.0f / static_cast<float>(Engine::ISyncable::Config{}.rate);

            // FPS limit (0 = no limit).
            // Server: the cap enforced on every connected client; replayed to late-joiners.
            // Client: fps_limit_server is the server-enforced cap (dropped on leaving the server),
            //         fps_limit_client is the local override. The engine's max_fps is always the
            //         stricter of the two, so a client can go lower than the server but never higher.
            #if defined(VSDK_Client)
            int fps_limit_server = 0;
            int fps_limit_client = 0;
            void apply_fps_limit();
            #else
            int fps_limit = 0;
            #endif

            #if defined(VSDK_Client)
            std::string reconnect_ip;
            int reconnect_port = 0;
            int reconnect_http_port = -1;
            // Public identity of the server we are joining, filled from its /info pre-check (empty/-1 when unavailable)
            std::string server_name;
            std::string server_logo_url;
            int server_players = -1;
            int server_max_peers = -1;
            // Set by the server's _kick RPC, consumed on disconnect
            bool kicked = false;
            std::string kick_reason;
            #else
            std::unordered_set<int> connected_peers;
            std::atomic<int> admitted_count{0}; // mirror of connected_peers.size(), safe to read from the HTTP thread
            std::unordered_map<int, std::string> peer_serials;

            struct AuthRate { 
                std::chrono::steady_clock::time_point start; 
                int count = 0; 
            };
            std::unordered_map<std::string, AuthRate> auth_rate;

            // Throttle for the anticheat:* signals (see report_violation): per peer, category and reason, so a flood of bad packets reaches scripts as a few counted signals
            struct ViolationRate {
                std::chrono::steady_clock::time_point last_emit;
                int pending = 0;
                bool emitted = false;
            };
            std::map<std::tuple<int, std::string, std::string>, ViolationRate> violation_rate;
            std::mutex violation_mutex;
            
            const Config::Server* server_config = nullptr;
            std::string server_ip;
            #endif

            struct Internal {
                // Main-thread-only implementations (Godot's MultiplayerAPI is not thread-safe).
                // Public Network APIs marshal onto the main thread before calling these.
                public:
                    // Misc //
                    static bool send(const Tool::Stack& stack, int peer_id);
                    static bool broadcast_sync(const godot::PackedByteArray& data);
                    static bool send_sync_to_server(const godot::PackedByteArray& data);
                    static void set_fps_limit(int limit);
                    #if defined(VSDK_Client)
                    static bool connect_to_server(const std::string& ip, int port, int http_port);
                    static bool reconnect();
                    static bool disconnect_from_server();
                    #else
                    static bool host(Config::Server& config);
                    static bool close();
                    static void disconnect_peer(int peer_id, const std::string& reason);
                    #endif
            };


            // Helpers //
            static godot::SceneTree* get_scene_tree();
            void create();
            void destroy();
            void wire_signals();
            void unwire_signals();
            static godot::SceneMultiplayer* get_scene_multiplayer();
            bool setup_authentication();
        public:
            // Instantiators //
            Network() = default;
            ~Network() = default;

            #if defined(VSDK_Client)
            void buffer_reparent(uint32_t child_net_id, uint32_t parent_net_id) {
                std::lock_guard<std::mutex> lock(pending_reparent_mutex);
                pending_reparent_syncs[child_net_id] = parent_net_id;
            }

            void buffer_force_transform(uint32_t net_id, godot::Vector3 pos, godot::Vector3 rot, godot::Vector3 scale = godot::Vector3(1,1,1)) {
                std::lock_guard<std::mutex> lock(pending_force_transform_mutex);
                pending_force_transform_syncs[net_id] = { pos, rot, scale };
            }

            bool has_pending_reparent(uint32_t child_net_id) {
                std::lock_guard<std::mutex> lock(pending_reparent_mutex);
                return pending_reparent_syncs.find(child_net_id) != pending_reparent_syncs.end();
            }

            bool take_pending_force_transform(uint32_t net_id, godot::Vector3& out_pos, godot::Vector3& out_rot, godot::Vector3& out_scale) {
                std::lock_guard<std::mutex> lock(pending_force_transform_mutex);
                auto it = pending_force_transform_syncs.find(net_id);
                if (it == pending_force_transform_syncs.end()) return false;
                out_pos = std::get<0>(it->second);
                out_rot = std::get<1>(it->second);
                out_scale = std::get<2>(it->second);
                pending_force_transform_syncs.erase(it);
                return true;
            }
            #endif


            // Managers //
            void teardown();
            void reset();
            void _on_packet_received(godot::Dictionary data);


            // Model sync registry //
            void register_syncable(Engine::ISyncable* entity);        // acquires sync_models_mutex
            void register_syncable_locked(Engine::ISyncable* entity); // caller must already hold sync_models_mutex
            void unregister_syncable(Engine::ISyncable* entity);
            #if defined(VSDK_Client)
            void replay_pending_syncs(Engine::ISyncable* entity);     // replays buffered shape/transform/reparent after immediate registration
            #endif
            // Posts to pending queue — safe to call from any thread/enqueue context.
            void enqueue_syncable_registration(Engine::ISyncable* entity);
            void cleanup_remote_bodies();

            #if defined(VSDK_Client)
            // Destroys *every* networked entity this client currently knows about
            // (unlike cleanup_remote_bodies(), which deliberately skips locally-
            // authoritative ones on the assumption something else — e.g. the
            // owning resource — handles those). Used for a full session reset
            // (see Engine::Core::reset()), where nothing should survive
            // regardless of who owned it: the next server's fresh net_id
            // numbering has no relationship to this session's entities, so a
            // locally-owned leftover would be exactly the kind of duplicate/ghost
            // entity this exists to prevent.
            void destroy_all_syncables();
            #endif

            // Clears sync_sleeping on every locally-authoritative syncable (without
            // touching sync_last_pos/rot), forcing one real resend before it re-sleeps.
            // Called for the server's own models and mirrored to clients via
            // "_wake_sync" whenever a new peer joins, so late-joiners get a
            // correcting packet for every entity within one tick.
            void wake_all_syncables();

            #if defined(VSDK_Client)
            // Buffers a shape sync for a net_id not yet registered; poll() applies
            // it via Engine::Network::apply_shape() once it registers.
            void defer_shape_sync(uint32_t net_id, const godot::String& shape_type, const godot::Array& params);

            // Buffers a transform sync for a net_id not yet registered; poll() applies
            // it via ISyncable::apply_sync() once it registers. See pending_transform_syncs.
            void defer_transform_sync(uint32_t net_id, const godot::Vector3& pos, const godot::Vector3& rot, const godot::Vector3& vel, const godot::Vector3& scale = godot::Vector3(1,1,1));

            // Called from Engine::Network::_sync_rate with the server's real
            // physics_tick_rate/sync_rate — keeps client-side sync_interval and
            // every ISyncable's interp_step from staying at compile-time defaults.
            void apply_sync_config(int rate, float buffer_delay_max, float jitter_margin, float snap_threshold);

            // Called from Engine::Network::_sync_fps_limit with the server's current FPS cap
            // (0 = none). Re-applied whenever the server changes it at runtime.
            void apply_server_fps_limit(int limit);

            // Buffers a component_visible/component_render sync for a net_id not yet
            // registered; replay_pending_syncs() applies it via Engine::Model once the
            // entity registers. See pending_component_visible_syncs / pending_component_render_syncs.
            void defer_component_visible_sync(uint32_t net_id, const godot::String& component, bool state);
            void defer_component_render_sync(uint32_t net_id, const godot::String& component, bool state);
            void defer_component_transform_sync(uint32_t net_id, const godot::String& component, const godot::Transform3D& transform);
            void defer_blendshape_sync(uint32_t net_id, const godot::String& component, const godot::String& blend_shape, float value);

            // Buffers a _sync_dimension / _sync_interior for a net_id not yet registered (last write wins);
            // replay_pending_syncs() applies it once the entity registers.
            void defer_dimension_sync(uint32_t net_id, int dimension);
            void defer_interior_sync(uint32_t net_id, int interior);

            // Buffers an animation-layer sync/filter for a net_id not yet registered
            // (e.g. the state-dump RPCs sent to a late-joiner in send_full_state_to_peer
            // step 2.7 can arrive before that entity's own _spawn_entity has finished
            // registering it); replay_pending_syncs() applies them, in arrival order,
            // once the entity registers. See pending_anim_layer_syncs / pending_anim_layer_filter_syncs.
            void defer_anim_layer_sync(uint32_t net_id, int layer, int mode, const godot::String& name, bool loop, float speed, float weight, float blend_time);
            void defer_anim_layer_filter_sync(uint32_t net_id, int layer, bool enabled, const std::vector<std::string>& bone_paths);
            #endif


            // State //
            bool is_connected() const;
            bool is_connecting() const;
            int  get_peer_id() const;

            // ENet peer stats (ms / ratio). Returns -1 if peer is unknown or not connected.
            // Backed by ENetPacketPeer::get_statistic — zero extra traffic.
            double get_peer_rtt(int peer_id) const;            // mean RTT (PEER_ROUND_TRIP_TIME), in ms
            double get_peer_last_rtt(int peer_id) const;       // last sample (PEER_LAST_ROUND_TRIP_TIME), in ms
            double get_peer_packet_loss(int peer_id) const;    // loss ratio (PEER_PACKET_LOSS), normalized to 0.0-1.0

            #if defined(VSDK_Client)
            void connect_to_server(const std::string& ip, int port, int http_port = -1);
            void set_kicked(const std::string& reason);
            void reconnect();
            void disconnect_from_server();
            void _on_connected_to_server();
            void _on_connection_failed();
            void _on_server_disconnected();
            std::string get_server_ip() const;
            int get_server_port() const;
            int get_server_http_port() const;
            std::string get_server_name() const;
            std::string get_server_logo_url() const;
            int get_server_players() const;
            int get_server_max_peers() const;
            #else
            void host(Config::Server& config);
            void close();
            void _on_peer_connected(int id);
            void _on_peer_disconnected(int id);
            const std::unordered_set<int>& get_connected_peers() const;
            int  get_peer_count() const;
            int  get_admitted_count() const { return admitted_count.load(); }
            void disconnect_peer(int peer_id, const std::string& reason = "");
            // Tells server scripts that a peer sent something it is not allowed to, as the signal anticheat:<category> (peer, reason, net_id, count).
            // Thread-safe. Never kicks by itself: scripts decide what to do.
            void report_violation(int peer_id, const std::string& category, const std::string& reason, uint32_t net_id = 0);
            bool is_peer_valid(int peer_id) const;             // true if peer_id is an authenticated and admitted peer
            void assert_peer(int peer_id) const; // throws 'request-failed' (Lua-catchable) if peer_id is not valid
            std::string get_peer_serial(int peer_id) const;
            const Config::Server& get_server_config() const;
            const Engine::ISyncable::Config& get_sync_config() const { return Engine::ISyncable::sync_config; }
            std::string get_server_ip() const;
            #endif


            // Authentication //
            // Runs through SceneMultiplayer's auth step: a peer can only exchange auth packets (no RPCs) until the server accepts it.
            // Auth packet: [AUTH_VERSION:u8][sdk major:u8][fingerprint]. Bumped to 2 when the sdk major byte was added.
            static constexpr uint8_t AUTH_VERSION = 2;
            static constexpr int AUTH_MAX_PAYLOAD = 512;
            static constexpr int AUTH_MAX_FINGERPRINT = 256;
            static constexpr double AUTH_TIMEOUT = 5.0;
            void _on_auth_data(int id, const godot::PackedByteArray& data);
            void _on_peer_authentication_failed(int id);
            #if defined(VSDK_Client)
            void _on_peer_authenticating(int id);
            #endif


            // FPS limit (0 = no limit; negative values are treated as 0) //
            // Server: sets the cap for every connected client, now and in future.
            // Client: sets the local override, which is still clamped under the server's cap.
            void set_fps_limit(int limit);

            // Server: the cap currently enforced on clients.
            // Client: the effective cap actually applied (stricter of server cap and local override).
            int get_fps_limit() const;


            // Shared RPC (channel 0, reliable) //
            void send(const Tool::Stack& stack, int peer_id = 0);
            void broadcast(const Tool::Stack& stack);
            void send_to_server(const Tool::Stack& stack);

            // Sync transport — routed through Godot's RPC layer.
            void broadcast_sync(const godot::PackedByteArray& data);      // server -> all clients (unreliable)
            void send_sync_to_server(const godot::PackedByteArray& data);  // client -> server (unreliable)

            // Inbound dispatch — called by Engine::Network RPC handlers.
            // Works on any ISyncable type via the net_id registry.
            void dispatch_sync_batch(const godot::PackedByteArray& data);
            void dispatch_client_sync(const godot::PackedByteArray& data, int sender);


            #if !defined(VSDK_Client)
            // Sends current transform of all registered syncables to a late-joining peer.
            void send_full_state_to_peer(int peer_id);
            #endif
            // O(1) lookup by net_id — available on both client and server builds.
            Engine::ISyncable* find_syncable(uint32_t net_id);

            // Expose the Engine::Network node so Model can call rpc() on it.
            Engine::Network* get_node() const { return node; }

            // RPC helpers (shared send path, no need to fetch the node at call sites).
            // deferred: queued on Core, so it can never overtake RPCs queued earlier (e.g. the entity's own spawn RPC).
            // Not deferred: sent immediately. `method` must be a string literal/static string (it is captured by pointer)
            static void defer(std::function<void()> exec);

            template<typename... Args>
            static void rpc(bool deferred, const char* method, Args... args) {
                if (deferred) defer([method, args...]() { dispatch_rpc(-1, method, args...); });
                else dispatch_rpc(-1, method, args...);
            }

            template<typename... Args>
            static void rpc_id(bool deferred, int peer_id, const char* method, Args... args) {
                if (deferred) defer([peer_id, method, args...]() { dispatch_rpc(peer_id, method, args...); });
                else dispatch_rpc(peer_id, method, args...);
            }

        private:
            template<typename... Args>
            static void dispatch_rpc(int peer_id, const char* method, const Args&... args) {
                auto manager = get_singleton();
                auto net_node = manager ? manager -> get_node() : nullptr;
                if (!net_node) return;
                if (peer_id < 0) net_node -> rpc(godot::StringName(method), args...);
                else net_node -> rpc_id(peer_id, godot::StringName(method), args...);
            }

        public:

            void poll(double delta = 0.0);
            void sync_tick(double delta);
    };
}
