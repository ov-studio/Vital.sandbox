/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Manager: network.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Network Manager
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Manager/public/network.h>
#include <Vital.sandbox/Manager/public/sandbox.h>
#include <Vital.sandbox/Manager/public/asset.h>
#include <Vital.sandbox/Manager/public/kit.h>
#include <Vital.sandbox/Engine/public/syncable.h>
#include <Vital.sandbox/Engine/public/world.h>
#include <Vital.sandbox/Engine/public/model.h>
#include <Vital.sandbox/Engine/public/collision_shape.h>
#include <Vital.sandbox/Engine/public/vehicle_wheel.h>
#include <Vital.sandbox/API/utility/event.h>
#include <Vital.sandbox/Tool/version.h>
#include <Vital.sandbox/Tool/http.h>
#include <Vital.sandbox/Tool/inspect.h>
#include <Vital.sandbox/Tool/localserver.h>


//////////////////////////////
// Vital: Manager: Network //
//////////////////////////////

// TODO: Improve

namespace Vital::Manager {
    // Helpers //
    godot::SceneTree* Network::Internal::get_scene_tree() {
        return godot::Object::cast_to<godot::SceneTree>(godot::Engine::get_singleton() -> get_main_loop());
    }

    godot::SceneMultiplayer* Network::Internal::get_scene_multiplayer() {
        auto tree = Internal::get_scene_tree();
        if (!tree) return nullptr;
        auto mp = tree -> get_multiplayer();
        if (!mp.is_valid()) return nullptr;
        return godot::Object::cast_to<godot::SceneMultiplayer>(mp.ptr());
    }

    const std::vector<std::pair<const char*, const char*>>& Network::Internal::get_signal_bindings() {
        static const std::vector<std::pair<const char*, const char*>> bindings = {
            {"peer_authentication_failed", "on_peer_authentication_failed"},
            #if defined(VSDK_Client)
            {"peer_authenticating", "on_authenticating"},
            {"connected_to_server", "on_connected_to_server"},
            {"connection_failed", "on_connection_failed"},
            {"server_disconnected", "on_server_disconnected"}
            #else
            {"peer_connected", "on_peer_connected"},
            {"peer_disconnected", "on_peer_disconnected"}
            #endif
        };
        return bindings;
    }

    bool Network::Internal::sync_refresh_due(float& timer, float delta) {
        timer += delta;
        if (timer < Internal::SYNC_REFRESH_INTERVAL) return false;
        timer = std::fmod(timer, Internal::SYNC_REFRESH_INTERVAL);
        return true;
    }

    godot::Ref<godot::ENetPacketPeer> Network::Internal::enet_peer_for(const godot::Ref<godot::ENetMultiplayerPeer>& peer, int peer_id) {
        if (!peer.is_valid()) return {};
        if (peer -> get_connection_status() != godot::MultiplayerPeer::CONNECTION_CONNECTED) return {};
        return peer -> get_peer(peer_id);
    }

    void Network::Internal::apply_peer_timeout(const godot::Ref<godot::ENetPacketPeer>& ep) {
        if (!ep.is_valid()) return;
        ep -> set_timeout(32, 30000, 60000);
    }

    void Network::Internal::release_peer() {
        Manager::Network::get_singleton() -> peer.unref();
        auto tree = Internal::get_scene_tree();
        if (tree) tree -> get_multiplayer() -> set_multiplayer_peer(nullptr);
    }

    void Network::Internal::set_sync_last(Engine::ISyncable* entity, const godot::Vector3& position, const godot::Vector3& rotation, const godot::Vector3& velocity, const godot::Vector3& scale) {
        entity -> sync_last_position = position;
        entity -> sync_last_rotation = rotation;
        entity -> sync_last_velocity = velocity;
        entity -> sync_last_scale = scale;
    }

    #if defined(VSDK_Client)
    void Network::Internal::emit_connect_fail(const std::string& reason, Tool::Stack status) {
        status.object["reason"] = Tool::StackValue(reason);
        Tool::Event::emit("network:connect:fail", status);
    }

    std::string Network::Internal::fetch_logo(const std::string& url) {
        if (url.rfind("https://", 0) != 0) return "";
        try { return Tool::HTTP::get(url, {}, 3, true, nullptr, 2ull * 1024 * 1024); }
        catch (...) { return ""; }
    }

    void Network::Internal::apply_window_icon(const std::string& data) {
        if (data.size() < 12) return;
        godot::PackedByteArray buffer;
        buffer.resize(data.size());
        memcpy(buffer.ptrw(), data.data(), data.size());
        const unsigned char* b = reinterpret_cast<const unsigned char*>(data.data());
        godot::Ref<godot::Image> image;
        image.instantiate();
        godot::Error status = godot::ERR_FILE_UNRECOGNIZED;
        if (b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G') status = image -> load_png_from_buffer(buffer);
        else if (b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF) status = image -> load_jpg_from_buffer(buffer);
        else if (memcmp(b, "RIFF", 4) == 0 && memcmp(b + 8, "WEBP", 4) == 0) status = image -> load_webp_from_buffer(buffer);
        if (status != godot::OK) return;
        godot::DisplayServer::get_singleton() -> set_icon(image);
        Internal::custom_icon = true;
    }

    void Network::Internal::reset_window_icon() {
        if (!Internal::custom_icon) return;
        Internal::custom_icon = false;
        godot::Ref<godot::Texture2D> texture = godot::ResourceLoader::get_singleton() -> load(godot::ProjectSettings::get_singleton() -> get_setting("application/config/icon"));
        if (!texture.is_valid()) return;
        godot::Ref<godot::Image> image = texture -> get_image();
        if (!image.is_valid()) return;
        if (image -> is_compressed()) image -> decompress();
        godot::DisplayServer::get_singleton() -> set_icon(image);
    }

    godot::Node3D* Network::Internal::set_node_transform(Engine::ISyncable* entity, const godot::Vector3& position, const godot::Vector3& rotation) {
        auto body = entity -> get_sync_node();
        if (!body || !body -> is_inside_tree()) return nullptr;
        if (entity -> get_sync_parent_net_id() != 0) body -> set_position(position);
        else body -> set_global_position(position);
        body -> set_rotation_degrees(rotation);
        return body;
    }

    #else
    bool Network::Internal::parse_auth_payload(const godot::PackedByteArray& data, int& client_major, std::string& fingerprint) {
        const int size = data.size();
        if (size < 3 || size > Internal::AUTH_MAX_PAYLOAD || size - 2 > Internal::AUTH_MAX_FINGERPRINT) return false;
        const uint8_t* bytes = data.ptr();
        if (bytes[0] != Internal::AUTH_VERSION) return false;

        client_major = bytes[1];
        fingerprint.clear();
        fingerprint.reserve(static_cast<size_t>(size - 2));
        for (int i = 2; i < size; ++i) {
            if (bytes[i] < 0x21 || bytes[i] > 0x7E) return false;
            fingerprint.push_back(static_cast<char>(bytes[i]));
        }
        return true;
    }
    #endif


    // Misc //
    #if defined(VSDK_Client)
    bool Network::Internal::connect_to_server(const std::string& ip, int port, int http_port) {
        Tool::assert_main_thread("Network::Internal::connect_to_server");
        Internal::pending_logo.clear();
        Manager::Network::get_singleton() -> server_name.clear();
        Manager::Network::get_singleton() -> server_logo_url.clear();
        Manager::Network::get_singleton() -> server_players = -1;
        Manager::Network::get_singleton() -> server_max_peers = -1;
        if (http_port > 0) {
            const std::string info_url = fmt::format("http://{}:{}/info", ip, http_port);
            try {
                const std::string body = Tool::HTTP::get(info_url, {}, 3);
                rapidjson::Document doc;
                if (!doc.Parse(body.c_str()).HasParseError() && doc.IsObject() && doc.HasMember("sdk_version") && doc["sdk_version"].IsString()) {
                    int server_major = -1;
                    const std::string server_sdk = doc["sdk_version"].GetString();
                    size_t start = (!server_sdk.empty() && (server_sdk[0] == 'v')) ? 1 : 0;
                    size_t end = server_sdk.find('.', start);
                    if (end == std::string::npos) end = server_sdk.size();
                    try { server_major = std::stoi(server_sdk.substr(start, end - start)); }
                    catch (...) {}
                    const bool server_is_dev = server_sdk == Tool::Version::Info{ 0, 0, 0, "dev" }.to_string();
                    if (server_is_dev) server_major = -1;
                    const int client_major = Tool::Version::SDK.get_network_major();
                    if ((server_major >= 0 || server_is_dev) && server_major != client_major) {
                        Manager::Network::get_singleton() -> log("sbox", fmt::format("server version mismatch — refused {}:{}  (server sdk={}, client sdk={})", ip, port, server_sdk, Tool::Version::SDK.to_string()));
                        Tool::Stack status;
                        status.object["ip"] = Tool::StackValue(ip);
                        status.object["port"] = Tool::StackValue(Tool::to_std_string(port));
                        status.object["server_sdk"] = Tool::StackValue(server_sdk);
                        status.object["client_sdk"] = Tool::StackValue(Tool::Version::SDK.to_string());
                        Internal::emit_connect_fail("version-mismatch", status);
                        return false;
                    }
                    
                    Manager::Asset::get_singleton() -> set_server_http_ip(ip);
                    if (doc.HasMember("name") && doc["name"].IsString()) Manager::Network::get_singleton() -> server_name = doc["name"].GetString();
                    if (doc.HasMember("players") && doc["players"].IsInt()) Manager::Network::get_singleton() -> server_players = doc["players"].GetInt();
                    if (doc.HasMember("max_peers") && doc["max_peers"].IsInt()) Manager::Network::get_singleton() -> server_max_peers = doc["max_peers"].GetInt();
                    if (doc.HasMember("logo") && doc["logo"].IsString()) {
                        Manager::Network::get_singleton() -> server_logo_url = doc["logo"].GetString();
                        Internal::pending_logo = Internal::fetch_logo(doc["logo"].GetString());
                    }
                    Manager::Network::get_singleton() -> log("sbox", fmt::format("version pre-check ok (sdk={})", server_sdk));
                }
            }
            catch (const std::exception& e) { Manager::Network::get_singleton() -> log("sbox", fmt::format("version pre-check failed ({}): {}", info_url, e.what())); }
            catch (...) { Manager::Network::get_singleton() -> log("sbox", fmt::format("version pre-check failed ({}): unknown error", info_url)); }
        }

        Internal::disconnect_from_server();
        Manager::Network::get_singleton() -> kicked = false;
        Manager::Network::get_singleton() -> kick_reason.clear();
        Manager::Asset::get_singleton() -> set_server_id(ip, port);
        Manager::Network::get_singleton() -> create();
        Manager::Network::get_singleton() -> peer.instantiate();
        godot::Error err = Manager::Network::get_singleton() -> peer -> create_client(Tool::to_godot_string(ip), port, 0, 0, 0);
        if (err != godot::OK) {
            Manager::Network::get_singleton() -> log("sbox", fmt::format("failed to connect to {}:{}", ip, port));
            Manager::Network::get_singleton() -> peer.unref();
            Tool::Stack status;
            status.object["ip"] = Tool::StackValue(ip);
            status.object["port"] = Tool::StackValue(Tool::to_std_string(port));
            Internal::emit_connect_fail("connect-error", status);
            return false;
        }
        auto tree = Internal::get_scene_tree();
        if (!tree) {
            Manager::Network::get_singleton() -> peer.unref();
            return false;
        }
        if (!Manager::Network::get_singleton() -> setup_authentication()) {
            Manager::Network::get_singleton() -> peer.unref();
            Internal::emit_connect_fail("connect-error");
            return false;
        }

        tree -> get_multiplayer() -> set_multiplayer_peer(Manager::Network::get_singleton() -> peer);
        Manager::Network::get_singleton() -> wire_signals();
        Manager::Network::get_singleton() -> reconnect_ip = ip;
        Manager::Network::get_singleton() -> reconnect_port = port;
        Manager::Network::get_singleton() -> reconnect_http_port = http_port;
        Manager::Network::get_singleton() -> log("sbox", fmt::format("connecting to {}:{}", ip, port));
        Tool::Event::emit("network:connect", {});
        return true;
    }

    bool Network::Internal::reconnect() {
        Tool::assert_main_thread("Network::Internal::reconnect");
        if (Manager::Network::get_singleton() -> reconnect_ip.empty() || Manager::Network::get_singleton() -> reconnect_port <= 0) {
            Manager::Network::get_singleton() -> log("sbox", "reconnect failed — no previous server");
            Internal::emit_connect_fail("no-previous-server");
            return false;
        }

        Manager::Network::get_singleton() -> log("sbox", fmt::format("reconnecting to {}:{}", Manager::Network::get_singleton() -> reconnect_ip, Manager::Network::get_singleton() -> reconnect_port));
        return Internal::connect_to_server(Manager::Network::get_singleton() -> reconnect_ip, Manager::Network::get_singleton() -> reconnect_port, Manager::Network::get_singleton() -> reconnect_http_port);
    }

    bool Network::Internal::disconnect_from_server() {
        Tool::assert_main_thread("Network::Internal::disconnect_from_server");
        if (!Manager::Network::get_singleton() -> peer.is_valid()) return false;

        Manager::Network::get_singleton() -> unwire_signals();
        Internal::send(Tool::Stack::make_packet(Network::Name, {
            Tool::StackValue(std::string("quit"))
        }), 1);

        Manager::Network::get_singleton() -> peer -> close();
        Manager::Network::get_singleton() -> peer.unref();
        auto tree = Internal::get_scene_tree();
        if (tree) tree -> get_multiplayer() -> set_multiplayer_peer(nullptr);
        Internal::reset_window_icon();
        Manager::Network::get_singleton() -> log("sbox", "disconnected");
        Tool::Event::emit("network:disconnect", {});
        Engine::Core::get_singleton() -> reset();
        return true;
    }

    #else
    bool Network::Internal::host(Config::Server& config) {
        Tool::assert_main_thread("Network::Internal::host");
        if (Manager::Network::get_singleton() -> is_connected()) {
            Manager::Network::get_singleton() -> log("sbox", "already hosting");
            return false;
        }

        const int net_port = config.get_network_port();
        {
            godot::Ref<godot::UDPServer> probe;
            probe.instantiate();
            if (probe -> listen(net_port) != godot::OK) {
                Manager::Network::get_singleton() -> log("error", fmt::format("Port {} is already in use", net_port));
                Manager::Network::get_singleton() -> log("error", "Shutting down in 2.5 seconds...");
                std::this_thread::sleep_for(std::chrono::milliseconds(2500));
                std::exit(1);
                return false;
            }
            probe -> stop();
        }

        auto abort_host = []() {
            Manager::Network::get_singleton() -> peer.unref();
            Manager::Network::get_singleton() -> server_config = nullptr;
            return false;
        };

        Manager::Network::get_singleton() -> server_config = &config;
        Manager::Network::get_singleton() -> create();
        Manager::Network::get_singleton() -> peer.instantiate();
        godot::Error err = Manager::Network::get_singleton() -> peer -> create_server(net_port, config.get_max_peers(), 0, 0, 0);
        if (err != godot::OK) {
            Manager::Network::get_singleton() -> log("sbox", fmt::format("failed to host on port {} (err={})", net_port, (int)err));
            return abort_host();
        }
        auto tree = Internal::get_scene_tree();
        if (!tree) return abort_host();
        if (!Manager::Network::get_singleton() -> setup_authentication()) return abort_host();

        tree -> get_multiplayer() -> set_multiplayer_peer(Manager::Network::get_singleton() -> peer);
        Manager::Network::get_singleton() -> wire_signals();
        try {
            const std::string body = Tool::HTTP::get(Manager::Kit::get_singleton() -> get_url("ip", "api"), {}, 10);
            rapidjson::Document doc;
            if (!doc.Parse(body.c_str()).HasParseError() && doc.IsObject() && doc.HasMember("ip") && doc["ip"].IsString()) Manager::Network::get_singleton() -> server_ip = doc["ip"].GetString();
        }
        catch (...) {}

        int physics_rate = config.get_physics_tick_rate();
        godot::Engine::get_singleton() -> set_physics_ticks_per_second(physics_rate);
        int effective_sync_rate = std::min(config.get_sync_rate(), physics_rate);
        Manager::Network::get_singleton() -> sync_interval = 1.0f / static_cast<float>(effective_sync_rate);
        auto& sync_config = Manager::Network::get_singleton() -> get_sync_config();
        sync_config.rate = effective_sync_rate;
        sync_config.buffer_delay_max = config.get_sync_buffer_delay_max();
        sync_config.jitter_margin = config.get_sync_jitter_margin();
        sync_config.snap_threshold = config.get_sync_snap_threshold();
        if (effective_sync_rate < config.get_sync_rate()) {
            Manager::Network::get_singleton() -> log("warn", fmt::format(
                "network.sync_rate ({} Hz) exceeds network.physics_tick_rate ({} Hz) in config.yaml — "
                "capping effective sync rate to {} Hz. Raise physics_tick_rate to send updates faster.",
                config.get_sync_rate(), physics_rate, effective_sync_rate
            ));
        }
        
        Manager::Network::get_singleton() -> log("sbox", fmt::format(
            "Server is live!\n"
            "> IP — `{}`\n"
            "> Port — `{}`",
            Manager::Network::get_singleton() -> get_server_ip(),
            Manager::Network::get_singleton() -> get_server_config().get_network_port()
        ));
        Tool::Event::emit("network:host", {});
        return true;
    }

    bool Network::Internal::close() {
        Tool::assert_main_thread("Network::Internal::close");
        if (!Manager::Network::get_singleton() -> peer.is_valid()) return false;

        Manager::Network::get_singleton() -> unwire_signals();
        Manager::Network::get_singleton() -> connected_peers.clear();
        Manager::Network::get_singleton() -> admitted_count = 0;
        Manager::Network::get_singleton() -> peer_serials.clear();
        Manager::Network::get_singleton() -> peer -> close();
        Manager::Network::get_singleton() -> peer.unref();
        auto tree = Internal::get_scene_tree();
        if (tree) tree -> get_multiplayer() -> set_multiplayer_peer(nullptr);
        Manager::Network::get_singleton() -> log("sbox", "server closed");
        Tool::LocalServer::retract_published(Manager::Network::get_singleton() -> get_server_config().get_network_port());
        Tool::Event::emit("network:close", {});
        return true;
    }

    void Network::Internal::disconnect_peer(int peer_id, const std::string& reason) {
        Tool::assert_main_thread("Network::Internal::disconnect_peer");
        if (!Manager::Network::get_singleton() -> is_peer_valid(peer_id)) { 
            Tool::print("warn", fmt::format("Peer `{}` is not connected", peer_id)); 
            return; 
        }
        
        auto ep = Internal::enet_peer_for(Manager::Network::get_singleton() -> peer, peer_id);
        if (!ep.is_valid()) return;
        Network::rpc_id(false, peer_id, "on_kick", Tool::to_godot_string(reason).substr(0, 200));
        ep -> peer_disconnect_later();
    }
    #endif

    bool Network::Internal::send(const Tool::Stack& stack, int peer_id) {
        Tool::assert_main_thread("Network::Internal::send");
        if (!Manager::Network::get_singleton() -> node || !Manager::Network::get_singleton() -> peer.is_valid()) return false;

        #if defined(VSDK_Client)
            if (!Manager::Network::get_singleton() -> is_connected()) return false;
        #endif
        if (peer_id == 0) Manager::Network::get_singleton() -> node -> rpc("on_receive", stack.to_dict());
        else Manager::Network::get_singleton() -> node -> rpc_id(peer_id, "on_receive", stack.to_dict());
        return true;
    }

    bool Network::Internal::broadcast_sync(const godot::PackedByteArray& data) {
        Tool::assert_main_thread("Network::Internal::broadcast_sync");
        #if defined(VSDK_Client)
            return false;
        #else
            if (!Manager::Network::get_singleton() -> node || !Manager::Network::get_singleton() -> is_connected()) return false;
            Manager::Network::get_singleton() -> node -> rpc("on_sync_entities", data);
            return true;
        #endif
    }

    void Network::Internal::set_fps_limit(int limit) {
        Tool::assert_main_thread("Network::Internal::set_fps_limit");
        limit = std::max(limit, 0);
        #if defined(VSDK_Client)
            Manager::Network::get_singleton() -> fps_limit_client = limit;
            Manager::Network::get_singleton() -> apply_fps_limit();
        #else
            if (Manager::Network::get_singleton() -> fps_limit == limit) return;
            Manager::Network::get_singleton() -> fps_limit = limit;
            if (Manager::Network::get_singleton() -> node && Manager::Network::get_singleton() -> is_connected()) Manager::Network::get_singleton() -> node -> rpc("on_sync_fps_limit", limit);
            Manager::Network::get_singleton() -> log("sbox", fmt::format("fps limit -> {}", limit > 0 ? fmt::format("{} FPS", limit) : "unlimited"));
        #endif
    }
}

namespace Vital::Manager {
    // Helpers //
    void Network::create() {
        if (node) return;
        node = memnew(Engine::Network);
        node -> set_name("VitalNetwork");
        Engine::Core::get_scene_root() -> add_child(node);
        node -> setup_rpc();
    }

    void Network::destroy() {
        if (!node) return;
        node -> queue_free();
        node = nullptr;
    }

    void Network::wire_signals() {
        if (!node) return;
        auto mp = Internal::get_scene_tree() -> get_multiplayer();
        if (!mp.is_valid()) return;

        mp -> connect("peer_authentication_failed", godot::Callable(node, "on_peer_authentication_failed"));
        #if defined(VSDK_Client)
            mp -> connect("peer_authenticating",   godot::Callable(node, "on_authenticating"));
            mp -> connect("connected_to_server", godot::Callable(node, "on_connected_to_server"));
            mp -> connect("connection_failed",   godot::Callable(node, "on_connection_failed"));
            mp -> connect("server_disconnected", godot::Callable(node, "on_server_disconnected"));
        #else
            mp -> connect("peer_connected",    godot::Callable(node, "on_peer_connected"));
            mp -> connect("peer_disconnected", godot::Callable(node, "on_peer_disconnected"));
        #endif
    }

    void Network::unwire_signals() {
        auto tree = Internal::get_scene_tree();
        if (!tree || !node) return;
        auto mp = tree -> get_multiplayer();
        if (!mp.is_valid()) return;

        auto try_disconnect = [&](const char* signal, const char* method) {
            godot::Callable cb(node, method);
            if (mp -> is_connected(signal, cb)) mp -> disconnect(signal, cb);
        };
        
        try_disconnect("peer_authentication_failed", "on_peer_authentication_failed");
        #if defined(VSDK_Client)
            try_disconnect("peer_authenticating", "on_authenticating");
            try_disconnect("connected_to_server", "on_connected_to_server");
            try_disconnect("connection_failed",   "on_connection_failed");
            try_disconnect("server_disconnected", "on_server_disconnected");
        #else
            try_disconnect("peer_connected",    "on_peer_connected");
            try_disconnect("peer_disconnected", "on_peer_disconnected");
        #endif
    }

    bool Network::setup_authentication() {
        auto sm = Internal::get_scene_multiplayer();
        if (!sm || !node) {
            log("error", "authentication unavailable - multiplayer API is not a SceneMultiplayer");
            return false;
        }
        
        sm -> set_auth_callback(godot::Callable(node, "on_auth"));
        sm -> set_auth_timeout(Internal::AUTH_TIMEOUT);
        return true;
    }

    std::vector<Engine::ISyncable*> Network::flush_pending_syncables() {
        std::vector<Engine::ISyncable*> incoming;
        {
            std::lock_guard<std::mutex> lock(sync_pending_mutex);
            incoming.swap(sync_pending);
        }
        if (!incoming.empty()) {
            std::lock_guard<std::mutex> lock(sync_models_mutex);
            for (auto entity : incoming) register_syncable_locked(entity);
        }
        return incoming;
    }

    #if defined(VSDK_Client)
    void Network::apply_fps_limit() {
        godot::Engine::get_singleton() -> set_max_fps(get_fps_limit());
    }
    #endif

    // Managers //
    void Network::teardown() {
        #if defined(VSDK_Client)
            Internal::disconnect_from_server();
        #else
            Internal::close();
        #endif
        singleton -> destroy();
    }

    void Network::poll() {
        const auto incoming = flush_pending_syncables();
        #if defined(VSDK_Client)
            for (auto entity : incoming) replay_pending_syncs(entity, true);
        #endif
    }

    void Network::register_syncable(Engine::ISyncable* entity) {
        std::lock_guard<std::mutex> lock(sync_models_mutex);
        register_syncable_locked(entity);
    }

    void Network::register_syncable_locked(Engine::ISyncable* entity) {
        if (entity -> sync_registered) return;
        sync_models.push_back(entity);
        sync_id_map[entity -> get_net_id()] = entity;
        entity -> sync_registered = true;
        entity -> interp_step = sync_interval;
        entity -> sync_refresh = static_cast<float>(entity -> get_net_id() % 61) / 61.0f * Internal::SYNC_REFRESH_INTERVAL;
    }

    void Network::unregister_syncable(Engine::ISyncable* entity) {
        {
            std::lock_guard<std::mutex> lock(sync_models_mutex);
            sync_models.erase(
                std::remove(sync_models.begin(), sync_models.end(), entity),
                sync_models.end()
            );
            sync_id_map.erase(entity -> get_net_id());
        }
        {
            std::lock_guard<std::mutex> lock(sync_pending_mutex);
            sync_pending.erase(
                std::remove(sync_pending.begin(), sync_pending.end(), entity),
                sync_pending.end()
            );
        }
        #if defined(VSDK_Client)
            uint32_t nid = entity -> get_net_id();
            {
                std::lock_guard<std::mutex> lock(pending_mutex);
                pending_shape_syncs.erase(nid);
                pending_transform_syncs.erase(nid);
                pending_reparent_syncs.erase(nid);
                for (auto it = pending_reparent_syncs.begin(); it != pending_reparent_syncs.end(); ) {
                    if (it -> second == nid) it = pending_reparent_syncs.erase(it);
                    else ++it;
                }
                pending_component_visible_syncs.erase(nid);
                pending_component_render_syncs.erase(nid);
                pending_component_transform_syncs.erase(nid);
                pending_blendshape_syncs.erase(nid);
                for (auto& pending : pending_world_syncs) pending.erase(nid);
                pending_anim_layer_syncs.erase(nid);
                pending_anim_layer_filter_syncs.erase(nid);
            }
        #endif
    }

    void Network::enqueue_syncable_registration(Engine::ISyncable* entity) {
        std::lock_guard<std::mutex> lock(sync_pending_mutex);
        sync_pending.push_back(entity);
    }

    void Network::wake_all_syncables() {
        int my_id =
        #if defined(VSDK_Client)
            get_peer_id();
        #else
            1;
        #endif

        std::lock_guard<std::mutex> lock(sync_models_mutex);
        for (auto model : sync_models) {
            if (model -> get_sync_authority() != my_id) continue;
            model -> sync_sleeping = false;
        }
    }

    void Network::sync_tick(double delta) {
        std::vector<Engine::ISyncable*> snapshot;
        {
            std::lock_guard<std::mutex> lock(sync_models_mutex);
            snapshot = sync_models;
        }
        if (snapshot.empty() || !node || !is_connected()) return;

        const float step = static_cast<float>(delta);
        #if !defined(VSDK_Client)
            {
                struct Update { Engine::ISyncable* model; godot::Vector3 position, rotation, velocity, scale; uint16_t stamp; };
                const uint16_t now_stamp = Engine::ISyncable::clock_stamp();
                std::vector<Update> updates;
                for (auto model : snapshot) {
                    if (!model -> is_sync_active()) continue;
                    const bool refresh = Internal::sync_refresh_due(model -> sync_refresh, step);
                    if (refresh && (++model -> sync_far_age >= Internal::SYNC_FAR_IDLE_PERIODS || model -> get_sync_position() != model -> sync_far_position)) model -> sync_far_due = true;
                    if (model -> get_sync_authority() != 1) {
                        model -> sync_idle += step;
                        const bool stale = model -> sync_idle >= Internal::SYNC_STALE_UPLOAD;
                        if (!model -> sync_dirty && !(refresh && stale)) continue;
                        model -> sync_dirty = false;
                        if (model -> sync_received) updates.push_back({model, model -> sync_last_position, model -> sync_last_rotation, stale ? godot::Vector3() : model -> sync_last_velocity, model -> sync_last_scale, static_cast<uint16_t>(model -> sync_rx_stamp + (stale ? static_cast<int>(model -> sync_idle * 1000.0f) : 0))});
                        else updates.push_back({model, model -> get_sync_position(), model -> get_sync_rotation(), godot::Vector3(), model -> get_sync_scale(), now_stamp});
                        continue;
                    }

                    godot::Vector3 current_position = model -> get_sync_position();
                    godot::Vector3 current_rotation = model -> get_sync_rotation();
                    godot::Vector3 current_scale = model -> get_sync_scale();
                    bool moved = model -> has_sync_moved(current_position, current_rotation, current_scale);
                    bool was_sleeping = model -> sync_sleeping;
                    if (!moved) {
                        if (model -> sync_sleeping) {
                            if (refresh) updates.push_back({model, current_position, current_rotation, godot::Vector3(), current_scale, now_stamp});
                            continue;
                        }
                        model -> sync_sleeping = true;
                    }
                    else model -> sync_sleeping = false;
                    bool woke_up = was_sleeping && !model -> sync_sleeping;
                    model -> sync_accum += step;
                    if (model -> sync_accum < sync_interval && !model -> sync_sleeping && !woke_up) continue;

                    godot::Vector3 current_velocity = (current_position - model -> sync_last_position) / model -> sync_accum;
                    model -> sync_accum      = 0.0f;
                    model -> sync_last_position   = current_position;
                    model -> sync_last_rotation   = current_rotation;
                    model -> sync_last_scale = current_scale;
                    model -> sync_last_velocity   = current_velocity;
                    updates.push_back({model, current_position, current_rotation, current_velocity, current_scale, now_stamp});
                }
                if (updates.empty() || connected_peers.empty()) return;

                const float radius = server_config ? server_config -> get_sync_interest_radius() : 0.0f;
                const float cell = std::max(radius, 1.0f);
                const std::vector<int> peers(connected_peers.begin(), connected_peers.end());
                std::unordered_map<int, int> peer_index;
                for (int i = 0; i < (int)peers.size(); i++) peer_index[peers[i]] = i;

                struct Observer { int peer; godot::Vector3 position; int dimension, interior; };
                std::unordered_map<uint64_t, std::vector<Observer>> grid;
                std::vector<bool> located(peers.size(), false);
                auto cell_of = [&](float value) { return static_cast<int>(std::floor(value / cell)); };
                auto cell_key = [](int dimension, int interior, int x, int z) {
                    uint64_t key = (static_cast<uint64_t>(dimension) << 16) ^ static_cast<uint64_t>(interior);
                    key = key * 0x9E3779B97F4A7C15ull + static_cast<uint32_t>(x);
                    return key * 0x9E3779B97F4A7C15ull + static_cast<uint32_t>(z);
                };
                if (radius > 0.0f) {
                    for (auto model : snapshot) {
                        auto owner = peer_index.find(model -> get_sync_authority());
                        if (owner == peer_index.end() || !model -> is_sync_active()) continue;
                        auto body = model -> get_sync_node();
                        if (!body) continue;
                        const godot::Vector3 position = body -> get_global_position();
                        const int dimension = Engine::World::get_dimension(body), interior = Engine::World::get_interior(body);
                        grid[cell_key(dimension, interior, cell_of(position.x), cell_of(position.z))].push_back({owner -> second, position, dimension, interior});
                        located[owner -> second] = true;
                    }
                }
                std::vector<int> everywhere;
                for (int i = 0; i < (int)peers.size(); i++) if (!located[i]) everywhere.push_back(i);

                std::vector<std::vector<std::vector<uint8_t>>> batches(peers.size());
                std::vector<size_t> added(peers.size(), 0);
                godot::PackedByteArray entry;
                entry.resize(Engine::ISyncable::SYNC_PACKET_MAX);
                for (size_t u = 0; u < updates.size(); u++) {
                    const Update& update = updates[u];
                    const int entry_size = Engine::ISyncable::encode_entry(entry, 0, update.model -> get_net_id(), update.stamp, update.position, update.rotation, update.velocity, update.scale);
                    if (entry_size == 0) continue;
                    const uint8_t* bytes = entry.ptr();
                    const int owner = update.model -> get_sync_authority();
                    auto append = [&](int i) {
                        if (added[i] == u + 1 || peers[i] == owner) return;
                        added[i] = u + 1;
                        auto& packets = batches[i];
                        if (packets.empty() || (int)packets.back().size() + entry_size > Internal::SYNC_PAYLOAD_LIMIT) packets.emplace_back();
                        packets.back().insert(packets.back().end(), bytes, bytes + entry_size);
                    };
                    for (int i : everywhere) append(i);
                    if (grid.empty()) continue;
                    if (update.model -> sync_far_due) {
                        update.model -> sync_far_due = false;
                        update.model -> sync_far_age = 0;
                        update.model -> sync_far_position = update.model -> get_sync_position();
                        for (int i = 0; i < (int)peers.size(); i++) append(i);
                        continue;
                    }
                    auto body = update.model -> get_sync_node();
                    if (!body) continue;
                    
                    const godot::Vector3 position = body -> get_global_position();
                    const int dimension = Engine::World::get_dimension(body), interior = Engine::World::get_interior(body);
                    const int cx = cell_of(position.x), cz = cell_of(position.z);
                    for (int x = cx - 1; x <= cx + 1; x++) {
                        for (int z = cz - 1; z <= cz + 1; z++) {
                            auto found = grid.find(cell_key(dimension, interior, x, z));
                            if (found == grid.end()) continue;
                            for (const Observer& observer : found -> second) {
                                if (observer.dimension == dimension && observer.interior == interior && observer.position.distance_squared_to(position) <= radius * radius) append(observer.peer);
                            }
                        }
                    }
                }

                for (int i = 0; i < (int)peers.size(); i++) {
                    for (const auto& payload : batches[i]) {
                        const int size = (int)payload.size();
                        godot::PackedByteArray packet;
                        packet.resize(8 + size);
                        Engine::ISyncable::write_frame_header(packet, 0, static_cast<uint32_t>(size));
                        memcpy(packet.ptrw() + 8, payload.data(), size);
                        node -> rpc_id(peers[i], "on_sync_entities", packet);
                    }
                }
            }
        #else
            {
                int my_id = get_peer_id();
                int cursor = 12;
                auto flush = [&]() {
                    if (cursor == 12) return;
                    sync_batch_buf.resize(cursor);
                    Engine::ISyncable::write_u32(sync_batch_buf, 0, (uint32_t)my_id);
                    Engine::ISyncable::write_frame_header(sync_batch_buf, 4, (uint32_t)(cursor - 12));
                    node -> rpc_id(1, "on_sync_client", sync_batch_buf);
                    cursor = 12;
                };

                for (auto model : snapshot) {
                    if (!model -> is_sync_active()) continue;
                    if (model -> get_sync_authority() != my_id) continue;
                    const bool refresh = Internal::sync_refresh_due(model -> sync_refresh, step);
                    godot::Vector3 current_position = model -> get_sync_position();
                    godot::Vector3 current_rotation = model -> get_sync_rotation();
                    godot::Vector3 current_scale = model -> get_sync_scale();
                    bool moved = model -> has_sync_moved(current_position, current_rotation, current_scale);
                    bool was_sleeping = model -> sync_sleeping;
                    bool keepalive = false;
                    if (!moved) {
                        if (model -> sync_sleeping) {
                            if (!refresh) continue;
                            keepalive = true;
                        }
                        model -> sync_sleeping = true;
                    }
                    else model -> sync_sleeping = false;

                    godot::Vector3 current_velocity;
                    if (!keepalive) {
                        bool woke_up = was_sleeping && !model -> sync_sleeping;
                        model -> sync_accum += step;
                        if (model -> sync_accum < sync_interval && !model -> sync_sleeping && !woke_up) continue;
                        current_velocity = (current_position - model -> sync_last_position) / model -> sync_accum;
                    }
                    model -> sync_accum      = 0.0f;
                    model -> sync_last_position   = current_position;
                    model -> sync_last_rotation   = current_rotation;
                    model -> sync_last_scale = current_scale;
                    model -> sync_last_velocity   = current_velocity;
                    sync_batch_buf.resize(cursor + Engine::ISyncable::SYNC_PACKET_MAX);
                    cursor += Engine::ISyncable::encode_entry(sync_batch_buf, cursor, model -> get_net_id(), Engine::ISyncable::clock_stamp(), current_position, current_rotation, current_velocity, current_scale);
                    if (cursor + Engine::ISyncable::SYNC_PACKET_MAX > 12 + Internal::SYNC_PAYLOAD_LIMIT) flush();
                }
                flush();
            }
        #endif
    }

    #if defined(VSDK_Client)
    void Network::reset() {
        destroy_all_syncables();
        Engine::Model::cleanup_spawned();
        Manager::Asset::get_singleton() -> clear();
        fps_limit_server = 0;
        apply_fps_limit();
    }

    void Network::replay_pending_syncs(Engine::ISyncable* entity, bool smooth) {
        uint32_t nid = entity -> get_net_id();
        {
            std::tuple<godot::Vector3, godot::Vector3, godot::Vector3, godot::Vector3> state;
            bool found = false;
            {
                std::lock_guard<std::mutex> lock(pending_mutex);
                auto it = pending_transform_syncs.find(nid);
                if (it != pending_transform_syncs.end()) {
                    state = it -> second;
                    pending_transform_syncs.erase(it);
                    found = true;
                }
            }
            if (found && entity -> get_sync_authority() != get_peer_id()) {
                godot::Vector3 position = std::get<0>(state);
                godot::Vector3 rotation = std::get<1>(state);
                godot::Vector3 velocity = std::get<2>(state);
                godot::Vector3 scale = std::get<3>(state);
                auto node = entity -> get_sync_node();
                if (smooth) entity -> apply_sync(position, rotation, velocity, scale);
                else if (node && node -> is_inside_tree()) {
                    if (entity -> get_sync_parent_net_id() != 0) node -> set_position(position);
                    else node -> set_global_position(position);
                    node -> set_rotation_degrees(rotation);
                    node -> set_scale(scale);
                }
            }
        }
        {
            std::pair<godot::String, godot::Array> shape;
            bool found = false;
            {
                std::lock_guard<std::mutex> lock(pending_mutex);
                auto it = pending_shape_syncs.find(nid);
                if (it != pending_shape_syncs.end()) {
                    shape = it -> second;
                    pending_shape_syncs.erase(it);
                    found = true;
                }
            }
            if (found) Engine::Network::apply_shape(nid, shape.first, shape.second);
        }
        {
            std::vector<std::pair<uint32_t, uint32_t>> to_apply;
            {
                std::lock_guard<std::mutex> lock(pending_mutex);
                auto it = pending_reparent_syncs.find(nid);
                if (it != pending_reparent_syncs.end()) {
                    to_apply.emplace_back(nid, it -> second);
                    pending_reparent_syncs.erase(it);
                }
                for (auto it2 = pending_reparent_syncs.begin(); it2 != pending_reparent_syncs.end(); ) {
                    if (it2 -> second == nid) {
                        to_apply.emplace_back(it2 -> first, it2 -> second);
                        it2 = pending_reparent_syncs.erase(it2);
                    }
                    else ++it2;
                }
            }
            for (size_t i = 0; i < to_apply.size(); ++i) Engine::Network::apply_reparent_entity(to_apply[i].first, to_apply[i].second);
        }
        {
            godot::Vector3 position, rotation, scale = godot::Vector3(1, 1, 1);
            bool found = false;
            {
                std::lock_guard<std::mutex> lock(pending_mutex);
                auto it = pending_force_transform_syncs.find(nid);
                if (it != pending_force_transform_syncs.end()) {
                    position = std::get<0>(it -> second);
                    rotation = std::get<1>(it -> second);
                    scale = std::get<2>(it -> second);
                    pending_force_transform_syncs.erase(it);
                    found = true;
                }
            }
            if (found) {
                auto node = entity -> get_sync_node();
                if (node && node -> is_inside_tree()) {
                    if (entity -> get_sync_parent_net_id() != 0) node -> set_position(position);
                    else node -> set_global_position(position);
                    node -> set_rotation_degrees(rotation);
                }
                entity -> sync_last_position  = position;
                entity -> sync_last_rotation  = rotation;
                entity -> sync_last_velocity  = godot::Vector3();
                entity -> sync_sleeping  = false;
                entity -> sync_accum     = 0.0f;
            }
        }
        for (int axis = 0; axis < 2; axis++) {
            int value = 0;
            bool found = false;
            {
                std::lock_guard<std::mutex> lock(pending_mutex);
                auto it = pending_world_syncs[axis].find(nid);
                if (it != pending_world_syncs[axis].end()) {
                    value = it -> second;
                    pending_world_syncs[axis].erase(it);
                    found = true;
                }
            }
            if (found) {
                auto world_node = godot::Object::cast_to<godot::Node>(dynamic_cast<godot::Object*>(entity));
                if (world_node) {
                    if (axis == 0) Engine::World::assign_dimension(world_node, value);
                    else Engine::World::assign_interior(world_node, value);
                }
            }
        }
        {
            std::vector<std::pair<godot::String, bool>> entries;
            {
                std::lock_guard<std::mutex> lock(pending_mutex);
                auto it = pending_component_visible_syncs.find(nid);
                if (it != pending_component_visible_syncs.end()) {
                    entries = std::move(it -> second);
                    pending_component_visible_syncs.erase(it);
                }
            }
            auto model = dynamic_cast<Engine::Model*>(entity);
            if (model) {
                for (const auto& [comp, state] : entries) model -> set_component_visible(Tool::to_std_string(comp), state);
            }
        }
        {
            std::vector<std::pair<godot::String, bool>> entries;
            {
                std::lock_guard<std::mutex> lock(pending_mutex);
                auto it = pending_component_render_syncs.find(nid);
                if (it != pending_component_render_syncs.end()) {
                    entries = std::move(it -> second);
                    pending_component_render_syncs.erase(it);
                }
            }
            auto model = dynamic_cast<Engine::Model*>(entity);
            if (model) {
                for (const auto& [comp, state] : entries) model -> set_component_rendered(Tool::to_std_string(comp), state);
            }
        }
        {
            std::vector<std::pair<godot::String, godot::Transform3D>> entries;
            {
                std::lock_guard<std::mutex> lock(pending_mutex);
                auto it = pending_component_transform_syncs.find(nid);
                if (it != pending_component_transform_syncs.end()) {
                    entries = std::move(it -> second);
                    pending_component_transform_syncs.erase(it);
                }
            }
            auto model = dynamic_cast<Engine::Model*>(entity);
            if (model) {
                for (const auto& [comp, transform] : entries) model -> apply_component_transform(Tool::to_std_string(comp), transform);
            }
        }
        {
            std::vector<Pending_Blendshape> entries;
            {
                std::lock_guard<std::mutex> lock(pending_mutex);
                auto it = pending_blendshape_syncs.find(nid);
                if (it != pending_blendshape_syncs.end()) {
                    entries = std::move(it -> second);
                    pending_blendshape_syncs.erase(it);
                }
            }
            auto model = dynamic_cast<Engine::Model*>(entity);
            if (model) {
                for (const auto& entry : entries) model -> apply_blendshape_value(Tool::to_std_string(entry.component), Tool::to_std_string(entry.blend_shape), entry.value);
            }
        }
        {
            std::vector<std::tuple<int, int, godot::String, bool, float, float, float>> entries;
            {
                std::lock_guard<std::mutex> lock(pending_mutex);
                auto it = pending_anim_layer_syncs.find(nid);
                if (it != pending_anim_layer_syncs.end()) {
                    entries = std::move(it -> second);
                    pending_anim_layer_syncs.erase(it);
                }
            }
            auto model = dynamic_cast<Engine::Model*>(entity);
            if (model) {
                for (const auto& [layer, mode, name, loop, speed, weight, blend_time] : entries) {
                    std::string std_name = Tool::to_std_string(name);
                    switch (mode) {
                        case 0: model -> apply_play_animation_layer(layer, std_name, loop, speed, weight, blend_time); break;
                        case 1: model -> apply_stop_animation_layer(layer, blend_time); break;
                        case 2: model -> apply_set_animation_layer_weight(layer, weight, blend_time); break;
                        case 3: model -> apply_set_animation_layer_speed(layer, speed); break;
                        default: break;
                    }
                }
            }
        }
        {
            std::vector<std::tuple<int, bool, std::vector<std::string>>> entries;
            {
                std::lock_guard<std::mutex> lock(pending_mutex);
                auto it = pending_anim_layer_filter_syncs.find(nid);
                if (it != pending_anim_layer_filter_syncs.end()) {
                    entries = std::move(it -> second);
                    pending_anim_layer_filter_syncs.erase(it);
                }
            }
            auto model = dynamic_cast<Engine::Model*>(entity);
            if (model) {
                for (const auto& [layer, enabled, bones] : entries) model -> apply_set_animation_layer_filter(layer, enabled, bones);
            }
        }
    }

    void Network::destroy_all_syncables() {
        std::vector<Engine::ISyncable*> snapshot;
        {
            std::lock_guard<std::mutex> lock(sync_models_mutex);
            snapshot = sync_models;
        }
        {
            std::lock_guard<std::mutex> lock(sync_pending_mutex);
            snapshot.insert(snapshot.end(), sync_pending.begin(), sync_pending.end());
            sync_pending.clear();
        }
        for (auto entity : snapshot) entity -> destroy_sync();

        {
            std::lock_guard<std::mutex> lock(pending_mutex);
            pending_shape_syncs.clear();
            pending_transform_syncs.clear();
            pending_reparent_syncs.clear();
            pending_component_visible_syncs.clear();
            pending_component_render_syncs.clear();
            pending_component_transform_syncs.clear();
            pending_blendshape_syncs.clear();
            for (auto& pending : pending_world_syncs) pending.clear();
            pending_anim_layer_syncs.clear();
            pending_anim_layer_filter_syncs.clear();
        }
    }

    void Network::buffer_reparent(uint32_t child_net_id, uint32_t parent_net_id) {
        std::lock_guard<std::mutex> lock(pending_mutex);
        pending_reparent_syncs[child_net_id] = parent_net_id;
    }

    void Network::buffer_force_transform(uint32_t net_id, godot::Vector3 position, godot::Vector3 rotation, godot::Vector3 scale) {
        std::lock_guard<std::mutex> lock(pending_mutex);
        pending_force_transform_syncs[net_id] = { position, rotation, scale };
    }

    void Network::defer_world_sync(uint32_t net_id, int value, bool dimension) {
        std::lock_guard<std::mutex> lock(pending_mutex);
        pending_world_syncs[dimension ? 0 : 1][net_id] = value;
    }

    void Network::defer_transform_sync(uint32_t net_id, const godot::Vector3& position, const godot::Vector3& rotation, const godot::Vector3& velocity, const godot::Vector3& scale) {
        std::lock_guard<std::mutex> lock(pending_mutex);
        pending_transform_syncs[net_id] = { position, rotation, velocity, scale };
    }

    void Network::defer_shape_sync(uint32_t net_id, const godot::String& shape_type, const godot::Array& params) {
        std::lock_guard<std::mutex> lock(pending_mutex);
        pending_shape_syncs[net_id] = { shape_type, params };
    }

    void Network::defer_component_visible_sync(uint32_t net_id, const godot::String& component, bool state) {
        std::lock_guard<std::mutex> lock(pending_mutex);
        pending_component_visible_syncs[net_id].emplace_back(component, state);
    }

    void Network::defer_component_render_sync(uint32_t net_id, const godot::String& component, bool state) {
        std::lock_guard<std::mutex> lock(pending_mutex);
        pending_component_render_syncs[net_id].emplace_back(component, state);
    }

    void Network::defer_component_transform_sync(uint32_t net_id, const godot::String& component, const godot::Transform3D& transform) {
        std::lock_guard<std::mutex> lock(pending_mutex);
        pending_component_transform_syncs[net_id].emplace_back(component, transform);
    }

    void Network::defer_blendshape_sync(uint32_t net_id, const godot::String& component, const godot::String& blend_shape, float value) {
        std::lock_guard<std::mutex> lock(pending_mutex);
        pending_blendshape_syncs[net_id].push_back({ component, blend_shape, value });
    }

    void Network::defer_anim_layer_sync(uint32_t net_id, int layer, int mode, const godot::String& name, bool loop, float speed, float weight, float blend_time) {
        std::lock_guard<std::mutex> lock(pending_mutex);
        pending_anim_layer_syncs[net_id].emplace_back(layer, mode, name, loop, speed, weight, blend_time);
    }

    void Network::defer_anim_layer_filter_sync(uint32_t net_id, int layer, bool enabled, const std::vector<std::string>& bone_paths) {
        std::lock_guard<std::mutex> lock(pending_mutex);
        pending_anim_layer_filter_syncs[net_id].emplace_back(layer, enabled, bone_paths);
    }

    void Network::apply_sync_config(int rate, float buffer_delay_max, float jitter_margin, float snap_threshold) {
        if (rate < 1) rate = 1;
        if (rate > 128) rate = 128;
        auto& sync_config = get_sync_config();
        sync_config.rate = rate;
        sync_interval = 1.0f / static_cast<float>(rate);
        sync_config.buffer_delay_max = buffer_delay_max;
        sync_config.jitter_margin = jitter_margin;
        sync_config.snap_threshold = snap_threshold;
        std::lock_guard<std::mutex> lock(sync_models_mutex);
        for (auto m : sync_models) m -> interp_step = sync_interval;
        log("sbox", fmt::format("sync config confirmed by server -> {} Hz, delay_max={:.0f}ms, jitter={:.2f}x, snap={:.1f}u", rate, buffer_delay_max * 1000.0f, jitter_margin, snap_threshold));
    }

    void Network::apply_server_fps_limit(int limit) {
        fps_limit_server = std::max(limit, 0);
        apply_fps_limit();
        log("sbox", fmt::format("fps limit set by server -> {}", fps_limit_server > 0 ? fmt::format("{} FPS", fps_limit_server) : "unlimited"));
    }

    void Network::connect_to_server(const std::string& ip, int port, int http_port) {
        Engine::Core::get_singleton() -> execute([ip, port, http_port]() { 
            Internal::connect_to_server(ip, port, http_port); 
        });
    }

    void Network::disconnect_from_server() {
        Engine::Core::get_singleton() -> execute([]() { 
            Internal::disconnect_from_server(); 
        });
    }

    void Network::reconnect() {
        Engine::Core::get_singleton() -> execute([]() { 
            Internal::reconnect(); 
        });
    }
    #else
    void Network::host(Config::Server& config) {
        Engine::Core::get_singleton() -> execute([config = &config]() { 
            Internal::host(*config); 
        });
    }

    void Network::close() {
        Engine::Core::get_singleton() -> execute([]() { 
            Internal::close(); 
        });
    }

    void Network::disconnect_peer(int peer_id, const std::string& reason) {
        Engine::Core::get_singleton() -> execute([peer_id, reason]() { 
            Internal::disconnect_peer(peer_id, reason); 
        });
    }

    void Network::send_full_state_to_peer(int peer_id) {
        if (!peer.is_valid() || !is_connected()) return;
        std::vector<Engine::ISyncable*> snapshot;
        {
            std::lock_guard<std::mutex> lock(sync_models_mutex);
            snapshot = sync_models;
        }
        if (snapshot.empty()) return;

        int cursor = 8;
        const uint32_t count = static_cast<uint32_t>(snapshot.size());
        godot::PackedByteArray buf;
        buf.resize(8 + count * Engine::ISyncable::SYNC_PACKET_MAX);
        for (auto model : snapshot) {
            godot::Vector3 position = model -> get_sync_position();
            godot::Vector3 rotation = model -> get_sync_rotation();
            godot::Vector3 scale = model -> get_sync_scale();
            godot::Vector3 velocity;
            int written = Engine::ISyncable::encode_entry(buf, cursor, model -> get_net_id(), Engine::ISyncable::clock_stamp(), position, rotation, velocity, scale);
            cursor += written;
        }
        buf.resize(cursor);
        Engine::ISyncable::write_frame_header(buf, 0, (uint32_t)(cursor - 8));
        if (node) node -> rpc_id(peer_id, "on_sync_state", buf);
        log("sbox", fmt::format("state dump -> peer {}  ({} models, {} bytes)", peer_id, count, buf.size()));
    }
    #endif


    // Checkers //
    bool Network::is_connected() const {
        return peer.is_valid() && peer -> get_connection_status() == godot::MultiplayerPeer::CONNECTION_CONNECTED;
    }

    bool Network::is_connecting() const {
        return peer.is_valid() && peer -> get_connection_status() == godot::MultiplayerPeer::CONNECTION_CONNECTING;
    }

    #if !defined(VSDK_Client)
    bool Network::is_peer_valid(int peer_id) const {
        return peer_id > 0 && connected_peers.count(peer_id) > 0;
    }

    #else
    bool Network::has_pending_reparent(uint32_t child_net_id) {
        std::lock_guard<std::mutex> lock(pending_mutex);
        return pending_reparent_syncs.find(child_net_id) != pending_reparent_syncs.end();
    }
    #endif


    // Getters //
    Engine::Network* Network::get_node() const {
        return node;
    }

    int Network::get_fps_limit() const {
        #if defined(VSDK_Client)
            return fps_limit_server <= 0 ? fps_limit_client : (fps_limit_client <= 0 ? fps_limit_server : std::min(fps_limit_server, fps_limit_client));
        #else
            return fps_limit;
        #endif
    }

    Engine::ISyncable::Config& Network::get_sync_config() {
        return Engine::ISyncable::sync_config;
    }

    std::string Network::get_server_ip() const {
        #if defined(VSDK_Client)
            return reconnect_ip;
        #else
            return server_ip;
        #endif
    }

    #if defined(VSDK_Client)
    int Network::get_server_port() const { 
        return reconnect_port; 
    }

    int Network::get_server_http_port() const { 
        return reconnect_http_port; 
    }
    
    std::string Network::get_server_name() const { 
        return server_name; 
    }

    std::string Network::get_server_logo_url() const { 
        return server_logo_url;
    }

    int Network::get_server_players() const { 
        return server_players;
    }

    int Network::get_server_max_peers() const { 
        return server_max_peers; 
    }

    #else
    const Config::Server& Network::get_server_config() const {
        return *server_config;
    }

    const std::unordered_set<int>& Network::get_connected_peers() const { 
        return connected_peers; 
    }
    #endif

    int Network::get_peer_id() const {
        auto tree = Internal::get_scene_tree();
        if (!tree) return 0;
        auto mp = tree -> get_multiplayer();
        return mp.is_valid() ? mp -> get_unique_id() : 0;
    }

    double Network::get_peer_rtt(int peer_id) const {
        #if !defined(VSDK_Client)
            if (!is_peer_valid(peer_id)) return -1.0;
        #endif
        auto ep = Internal::enet_peer_for(peer, peer_id);
        if (!ep.is_valid()) return -1.0;
        return ep -> get_statistic(godot::ENetPacketPeer::PEER_ROUND_TRIP_TIME);
    }

    double Network::get_peer_packet_loss(int peer_id) const {
        #if !defined(VSDK_Client)
            if (!is_peer_valid(peer_id)) return -1.0;
        #endif
        auto ep = Internal::enet_peer_for(peer, peer_id);
        if (!ep.is_valid()) return -1.0;
        return ep -> get_statistic(godot::ENetPacketPeer::PEER_PACKET_LOSS)/Internal::ENET_PEER_PACKET_LOSS_SCALE;
    }

    #if !defined(VSDK_Client)
    std::string Network::get_peer_serial(int peer_id) const {
        auto it = peer_serials.find(peer_id);
        return it != peer_serials.end() ? it -> second : std::string();
    }

    int Network::get_peer_count() const { 
        return static_cast<int>(connected_peers.size()); 
    }

    int Network::get_admitted_count() const { 
        return admitted_count.load(); 
    }
    #endif

    // Setters //
    void Network::set_fps_limit(int limit) {
        Engine::Core::get_singleton() -> execute([limit]() { 
            Internal::set_fps_limit(limit); 
        });
    }

    #if defined(VSDK_Client)
    void Network::set_kicked(const std::string& reason) {
        kicked = true;
        kick_reason = reason;
    }
    #endif

    // Misc //
    void Network::send(const Tool::Stack& stack, int peer_id) {
        Engine::Core::get_singleton() -> execute([stack, peer_id]() { 
            Internal::send(stack, peer_id); 
        });
    }

    void Network::send_to_server(const Tool::Stack& stack) { 
        send(stack, 1); 
    }

    void Network::broadcast(const Tool::Stack& stack) { 
        send(stack, 0);
    }

    void Network::broadcast_sync(const godot::PackedByteArray& data) {
        Engine::Core::get_singleton() -> execute([data]() { 
            Internal::broadcast_sync(data);
        });
    }

    void Network::dispatch_sync_batch(const godot::PackedByteArray& data) {
        if (data.size() < 8) return;
        if (Engine::ISyncable::read_u32(data, 0) != Engine::ISyncable::Internal::SYNC_FRAME_MAGIC) return;
        uint32_t payload_bytes = Engine::ISyncable::read_u32(data, 4);
        if ((uint64_t)data.size() < 8ull + payload_bytes) return;

        int my_id = get_peer_id();
        std::lock_guard<std::mutex> lock(sync_models_mutex);
        int offset = 8;
        int end    = 8 + (int)payload_bytes;
        while (offset < end) {
            uint32_t net_id = 0;
            uint16_t stamp = 0;
            godot::Vector3 position, rotation, velocity, scale;
            const int consumed = Engine::ISyncable::decode_entry(data, offset, (int)data.size(), net_id, stamp, position, rotation, velocity, scale);
            if (consumed < 0) break;
            offset += consumed;
            auto it_model = sync_id_map.find(net_id);
            Engine::ISyncable* model = (it_model != sync_id_map.end()) ? it_model -> second : nullptr;
            const bool own = model && model -> get_sync_authority() == my_id;
            #if defined(VSDK_Client)
            if (!model) defer_transform_sync(net_id, position, rotation, velocity, scale);
            #endif
            if (!model || own) continue;
            model -> sync_rx_stamp = stamp;
            model -> apply_sync(position, rotation, velocity, scale);
        }
    }

    void Network::dispatch_client_sync(const godot::PackedByteArray& data, int sender) {
        #if !defined(VSDK_Client)
            if (data.size() < 12) return;
            if (connected_peers.find(sender) == connected_peers.end()) return;
            if ((int)Engine::ISyncable::read_u32(data, 0) != sender) { report_violation(sender, "sync", "spoofed"); return; }
            if (Engine::ISyncable::read_u32(data, 4) != Engine::ISyncable::Internal::SYNC_FRAME_MAGIC) return;
            uint32_t payload_bytes = Engine::ISyncable::read_u32(data, 8);
            if ((uint64_t)data.size() < 12ull + payload_bytes) return;

            const godot::PackedByteArray frame = data.slice(0, 12 + (int)payload_bytes);
            std::lock_guard<std::mutex> lock(sync_models_mutex);
            int offset = 12;
            int end    = 12 + (int)payload_bytes;
            while (offset < end) {
                uint32_t net_id = 0;
                uint16_t stamp = 0;
                godot::Vector3 position, rotation, velocity, scale;
                const int consumed = Engine::ISyncable::decode_entry(frame, offset, (int)frame.size(), net_id, stamp, position, rotation, velocity, scale);
                if (consumed < 0) { report_violation(sender, "sync", "malformed", net_id); break; }
                auto it = sync_id_map.find(net_id);
                Engine::ISyncable* model = (it != sync_id_map.end()) ? it -> second : nullptr;
                const bool authorized = model && model -> get_sync_authority() == sender;
                if (model && !authorized) report_violation(sender, "sync", "unauthorized", net_id);
                if (authorized) {
                    model -> sync_rx_stamp = stamp;
                    model -> apply_sync(position, rotation, velocity, scale);
                    model -> sync_last_position   = position;
                    model -> sync_last_rotation   = rotation;
                    model -> sync_last_velocity   = velocity;
                    model -> sync_last_scale = scale;
                    model -> sync_idle       = 0.0f;
                    model -> sync_dirty      = true;
                    model -> sync_received   = true;
                }
                offset += consumed;
            }
        #endif
    }

    Engine::ISyncable* Network::find_syncable(uint32_t net_id) {
        std::lock_guard<std::mutex> lock(sync_models_mutex);
        auto it = sync_id_map.find(net_id);
        return (it != sync_id_map.end()) ? it -> second : nullptr;
    }

    #if defined(VSDK_Client)
    bool Network::take_pending_force_transform(uint32_t net_id, godot::Vector3& out_position, godot::Vector3& out_rotation, godot::Vector3& out_scale) {
        std::lock_guard<std::mutex> lock(pending_mutex);
        auto it = pending_force_transform_syncs.find(net_id);
        if (it == pending_force_transform_syncs.end()) return false;
        out_position = std::get<0>(it -> second);
        out_rotation = std::get<1>(it -> second);
        out_scale = std::get<2>(it -> second);
        pending_force_transform_syncs.erase(it);
        return true;
    }

    #else
    void Network::assert_peer(int peer_id) const {
        if (!is_peer_valid(peer_id)) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, fmt::format("peer '{}' is not connected", peer_id));
    }

    void Network::report_violation(int peer_id, const std::string& category, const std::string& reason, uint32_t net_id) {
        if (peer_id <= 0) return;
        constexpr auto window = std::chrono::seconds(1);
        int count = 0;
        {
            std::lock_guard<std::mutex> lock(violation_mutex);
            if (violation_rate.size() > 1024) violation_rate.clear();
            auto& rate = violation_rate[{ peer_id, category, reason }];
            const auto now = std::chrono::steady_clock::now();
            ++rate.pending;
            if (rate.emitted && now - rate.last_emit < window) return;
            rate.emitted = true;
            rate.last_emit = now;
            count = rate.pending;
            rate.pending = 0;
        }
        log("warn", fmt::format("peer {} anticheat: {}:{} (net_id={}, x{})", peer_id, category, reason, net_id, count));
        Engine::Core::get_singleton() -> enqueue([peer_id, category, reason, net_id, count]() {
            Manager::Sandbox::get_singleton() -> signal("anticheat:" + category, Tool::StackValue((int32_t)peer_id), Tool::StackValue(reason), Tool::StackValue((int32_t)net_id), Tool::StackValue((int32_t)count));
        });
    }
    #endif

    // Events //
    void Network::on_auth(int id, const godot::PackedByteArray& data) {
        #if !defined(VSDK_Client)
            auto sm = Internal::get_scene_multiplayer();
            if (!sm) return;
            std::string fingerprint;
            int client_major = -1;
            if (id > 0 && data.size() > 0 && data[0] != Internal::AUTH_VERSION) {
                log("warn", fmt::format("authentication rejected <- peer {} (version mismatch: client auth protocol {}, server {} - sdk {})", id, static_cast<int>(data[0]), static_cast<int>(Internal::AUTH_VERSION), Tool::Version::SDK.to_string()));
                sm -> disconnect_peer(id);
                return;
            }
            if (id <= 0 || !Internal::parse_auth_payload(data, client_major, fingerprint)) {
                log("warn", fmt::format("authentication rejected <- peer {} (malformed data)", id));
                sm -> disconnect_peer(id);
                return;
            }
            const int server_major = static_cast<uint8_t>(Tool::Version::SDK.get_network_major());
            if (client_major != server_major) {
                log("warn", fmt::format("authentication rejected <- peer {} (version mismatch: client sdk major {}, server sdk {})", id, client_major, Tool::Version::SDK.to_string()));
                sm -> disconnect_peer(id);
                return;
            }

            const int rate_max = get_server_config().get_auth_rate_max();
            const auto rate_window = std::chrono::seconds(get_server_config().get_auth_rate_window());
            auto ep = Internal::enet_peer_for(peer, id);
            if (rate_max > 0 && ep.is_valid()) {
                const std::string ip = Tool::to_std_string(ep -> get_remote_address());
                const auto now = std::chrono::steady_clock::now();
                if (auth_rate.size() > 1024) {
                    for (auto it = auth_rate.begin(); it != auth_rate.end();) {
                        if (now - it -> second.start > rate_window) it = auth_rate.erase(it);
                        else ++it;
                    }
                }
                auto& rate = auth_rate[ip];
                if (rate.count == 0 || now - rate.start > rate_window) { rate.start = now; rate.count = 0; }
                if (++rate.count > rate_max) {
                    log("warn", fmt::format("authentication rejected <- peer {} (too many connections from {})", id, ip));
                    sm -> disconnect_peer(id);
                    return;
                }
            }
            peer_serials[id] = fingerprint;
            sm -> complete_auth(id);
        #endif
    }

    void Network::on_receive(godot::Dictionary data) {
        auto tree = Internal::get_scene_tree();
        if (!tree) return;
        auto mp = tree -> get_multiplayer();
        int32_t sender = mp.is_valid() ? mp -> get_remote_sender_id() : 0;

        #if !defined(VSDK_Client)
            if (sender <= 0 || !connected_peers.count(sender)) return;
        #endif
        godot::Dictionary obj = (data.has("object") && data["object"].get_type() == godot::Variant::DICTIONARY) ? (godot::Dictionary)data["object"] : godot::Dictionary();
        obj["sender"] = (int64_t)sender;
        data["object"] = obj;
        Tool::Stack stack = Tool::Stack::from_dict(data);

        #if !defined(VSDK_Client)
            if (stack.is_packet(Network::Name)) {
                if (stack.array.size() == 1 && stack.array[0].is<std::string>() && stack.array[0].as<std::string>() == "quit") {
                    if (peer.is_valid()) peer -> disconnect_peer(sender);
                }
                return;
            }
        #else
            if (stack.is_packet(Network::Name)) return;
        #endif
        #if defined(VSDK_Client)
            if (stack.has("__event")) {
                Engine::Core::get_singleton() -> enqueue([stack]() {
                    auto vm = Manager::Sandbox::get_singleton() -> get_vm();
                    if (vm) Vital::Sandbox::API::Event::dispatch_remote(vm, stack);
                });
                return;
            }
        #endif
        if (stack.has("__event") || stack.has("__reply_serial")) {
            auto vm = Manager::Sandbox::get_singleton() -> get_vm();
            Vital::Sandbox::API::Event::dispatch_remote(vm, stack);
            return;
        }

        Tool::Event::emit("network:packet", stack);
    }

    void Network::on_peer_authentication_failed(int id) {
        log("warn", fmt::format("authentication failed / timed out <- peer {}", id));
    }

    #if defined(VSDK_Client)
    void Network::on_authenticating(int id) {
        auto sm = Internal::get_scene_multiplayer();
        if (!sm) return;
        const std::string fingerprint = Tool::Inspect::fingerprint();
        godot::PackedByteArray payload;
        payload.push_back(Internal::AUTH_VERSION);
        payload.push_back(static_cast<uint8_t>(Tool::Version::SDK.get_network_major()));
        for (const char c : fingerprint) payload.push_back(static_cast<uint8_t>(c));
        if (sm -> send_auth(id, payload) != godot::OK) { log("error", "failed to send authentication data"); return; }
        sm -> complete_auth(id);
    }

    void Network::on_connected_to_server() {
        Internal::apply_peer_timeout(Internal::enet_peer_for(peer, 1));
        log("sbox", "connected (authenticated)");
        Internal::apply_window_icon(Internal::pending_logo);
        Tool::Event::emit("network:connect:success", {});
    }

    void Network::on_connection_failed() {
        log("sbox", "connection failed");
        Internal::pending_logo.clear();
        unwire_signals();
        if (peer.is_valid()) peer.unref();
        Internal::emit_connect_fail("timed-out");
    }

    void Network::on_server_disconnected() {
        log("sbox", "server dropped connection");
        Internal::reset_window_icon();
        unwire_signals();
        Internal::release_peer();
        Tool::Stack status;
        if (kicked) {
            status.object["kicked"] = Tool::StackValue(true);
            status.object["reason"] = Tool::StackValue(kick_reason);
            log("sbox", kick_reason.empty() ? std::string("kicked by the server") : fmt::format("kicked by the server: {}", kick_reason));
        }
        kicked = false;
        kick_reason.clear();
        Tool::Event::emit("network:server:disconnect", status);
        Engine::Core::get_singleton() -> reset();
    }
    #else
    void Network::on_peer_connected(int id) {
        Internal::apply_peer_timeout(Internal::enet_peer_for(peer, id));
        log("sbox", fmt::format("peer connecting -> {} (authenticated)", id));

        if (node) node -> rpc_id(id, "on_sync_config", get_sync_config().rate,
            get_server_config().get_sync_buffer_delay_max(),
            get_server_config().get_sync_jitter_margin(),
            get_server_config().get_sync_snap_threshold());

        if (node) node -> rpc_id(id, "on_sync_fps_limit", fps_limit);

        flush_pending_syncables();
        {
            std::lock_guard<std::mutex> lock(sync_models_mutex);

            if (node) {
                for (auto e : sync_models) {
                    godot::Vector3 spawn_pos = e -> get_sync_position();
                    godot::Vector3 spawn_rot = e -> get_sync_rotation();
                    node -> rpc_id(id, "on_spawn_entity",
                        (int)e -> get_net_id(),
                        (int)e -> get_sync_type(),
                        Tool::to_godot_string(e -> get_sync_name()),
                        e -> get_sync_authority(),
                        spawn_pos,
                        spawn_rot);
                }
            }

            if (node) {
                for (auto e : sync_models) {
                    auto godot_obj = dynamic_cast<godot::Object*>(e);
                    if (!godot_obj) continue;
                    auto parent_node = godot::Object::cast_to<godot::Node3D>(godot_obj);
                    if (!parent_node) continue;

                    godot::Array mesh_ref_params;
                    for (int i = 0; i < parent_node -> get_child_count(); i++) {
                        auto ref_col = godot::Object::cast_to<Engine::Collision_Shape>(parent_node -> get_child(i));
                        if (ref_col && ref_col -> mesh_ref.size() > 0) { mesh_ref_params = ref_col -> mesh_ref; break; }
                    }
                    godot::Array mesh_children_params;
                    auto pack_mesh_entry = [&](godot::Ref<godot::Shape3D> s2, godot::Transform3D t) {
                        bool is_concave = godot::Object::cast_to<godot::ConcavePolygonShape3D>(s2.ptr()) != nullptr;
                        mesh_children_params.push_back(is_concave ? godot::String("concave") : godot::String("convex"));
                        auto euler = t.basis.get_euler() * (180.f / 3.14159265358979323846f);
                        mesh_children_params.push_back(t.origin.x); mesh_children_params.push_back(t.origin.y); mesh_children_params.push_back(t.origin.z);
                        mesh_children_params.push_back(euler.x); mesh_children_params.push_back(euler.y); mesh_children_params.push_back(euler.z);
                        if (is_concave) {
                            auto cs = godot::Object::cast_to<godot::ConcavePolygonShape3D>(s2.ptr());
                            auto faces = cs -> get_faces();
                            mesh_children_params.push_back((int)faces.size());
                            for (int fi = 0; fi < faces.size(); fi++) {
                                mesh_children_params.push_back(faces[fi].x); mesh_children_params.push_back(faces[fi].y); mesh_children_params.push_back(faces[fi].z);
                            }
                        }
                        else {
                            auto cs = godot::Object::cast_to<godot::ConvexPolygonShape3D>(s2.ptr());
                            auto pts = cs -> get_points();
                            mesh_children_params.push_back((int)pts.size());
                            for (int pi = 0; pi < pts.size(); pi++) {
                                mesh_children_params.push_back(pts[pi].x); mesh_children_params.push_back(pts[pi].y); mesh_children_params.push_back(pts[pi].z);
                            }
                        }
                    };

                    for (int i = 0; i < parent_node -> get_child_count(); i++) {
                        auto col = godot::Object::cast_to<Engine::Collision_Shape>(parent_node -> get_child(i));
                        if (!col) continue;
                        auto shape = col -> get_shape();
                        if (!shape.is_valid()) continue;

                        godot::String shape_type;
                        godot::Array params;
                        if (auto s = godot::Object::cast_to<godot::BoxShape3D>(shape.ptr())) {
                            shape_type = "box";
                            auto sz = s -> get_size();
                            params.push_back(sz.x); params.push_back(sz.y); params.push_back(sz.z);
                        }
                        else if (auto s = godot::Object::cast_to<godot::SphereShape3D>(shape.ptr())) {
                            shape_type = "sphere";
                            params.push_back(s -> get_radius());
                        }
                        else if (auto s = godot::Object::cast_to<godot::CapsuleShape3D>(shape.ptr())) {
                            shape_type = "capsule";
                            params.push_back(s -> get_radius()); params.push_back(s -> get_height());
                        }
                        else if (auto s = godot::Object::cast_to<godot::CylinderShape3D>(shape.ptr())) {
                            shape_type = "cylinder";
                            params.push_back(s -> get_radius()); params.push_back(s -> get_height());
                        }
                        else if (auto s = godot::Object::cast_to<godot::WorldBoundaryShape3D>(shape.ptr())) {
                            shape_type = "world_boundary";
                            auto pl = s -> get_plane();
                            params.push_back(pl.normal.x); params.push_back(pl.normal.y);
                            params.push_back(pl.normal.z); params.push_back(pl.d);
                        }
                        else if (auto s = godot::Object::cast_to<godot::SeparationRayShape3D>(shape.ptr())) {
                            shape_type = "separation_ray";
                            params.push_back(s -> get_length());
                        }
                        else if (godot::Object::cast_to<godot::ConvexPolygonShape3D>(shape.ptr()) || godot::Object::cast_to<godot::ConcavePolygonShape3D>(shape.ptr())) {
                            if (mesh_ref_params.size() > 0) continue;
                            bool has_mesh_children = false;
                            for (int ci = 0; ci < col -> get_child_count(); ci++) {
                                if (godot::Object::cast_to<Engine::Collision_Shape>(col -> get_child(ci))) { has_mesh_children = true; break; }
                            }
                            if (has_mesh_children) {
                                for (int ci = 0; ci < col -> get_child_count(); ci++) {
                                    auto child_col = godot::Object::cast_to<Engine::Collision_Shape>(col -> get_child(ci));
                                    if (!child_col) continue;
                                    auto cs = child_col -> get_shape();
                                    if (cs.is_valid()) pack_mesh_entry(cs, child_col -> get_transform());
                                }
                            }
                            else {
                                pack_mesh_entry(shape, col -> get_transform());
                            }
                            continue;
                        }
                        else continue;
                        node -> rpc_id(id, "on_sync_shape", (int)e -> get_net_id(), shape_type, params);
                    }

                    if (mesh_ref_params.size() > 0) node -> rpc_id(id, "on_sync_shape", (int)e -> get_net_id(), godot::String("mesh_ref"), mesh_ref_params);
                    else if (mesh_children_params.size() > 0) node -> rpc_id(id, "on_sync_shape", (int)e -> get_net_id(), godot::String("mesh_children"), mesh_children_params);
                    for (int wi = 0; wi < parent_node -> get_child_count(); wi++) {
                        auto wheel = godot::Object::cast_to<Engine::Vehicle_Wheel>(parent_node -> get_child(wi));
                        if (!wheel) continue;

                        auto send_cfg = [&](const char* key, godot::Variant val) {
                            node -> rpc_id(id, "on_sync_wheel_config", (int)e -> get_net_id(), wheel -> get_wheel_id(), Tool::to_godot_string(key), val);
                        };
                        
                        node -> rpc_id(id, "on_spawn_wheel", (int)e -> get_net_id(), wheel -> get_wheel_id(), wheel -> get_position(), wheel -> get_rotation());
                        send_cfg("radius",                 wheel -> get_radius());
                        send_cfg("suspension_rest_length", wheel -> get_suspension_rest_length());
                        send_cfg("suspension_travel",      wheel -> get_suspension_travel());
                        send_cfg("suspension_stiffness",   wheel -> get_suspension_stiffness());
                        send_cfg("suspension_max_force",   wheel -> get_suspension_max_force());
                        send_cfg("damping_compression",    wheel -> get_damping_compression());
                        send_cfg("damping_relaxation",     wheel -> get_damping_relaxation());
                        send_cfg("use_as_traction",        wheel -> is_used_as_traction());
                        send_cfg("use_as_steering",        wheel -> is_used_as_steering());
                        send_cfg("friction_slip",          wheel -> get_friction_slip());
                        send_cfg("roll_influence",         wheel -> get_roll_influence());
                    }
                }
            }

            if (node) {
                for (auto e : sync_models) {
                    auto model = dynamic_cast<Engine::Model*>(e);
                    if (!model) continue;
                    uint32_t parent_net_id = model -> get_parent_net_id();
                    if (parent_net_id == 0) continue;
                    node -> rpc_id(id, "on_reparent_entity", (int)e -> get_net_id(), (int)parent_net_id);
                }
            }

            if (node) {
                std::vector<std::pair<int, Engine::ISyncable*>> entries;
                {
                    for (auto e : sync_models) {
                        auto dim_node = godot::Object::cast_to<godot::Node>(dynamic_cast<godot::Object*>(e));
                        if (!Engine::World::has_dimension(dim_node) && !Engine::World::has_interior(dim_node)) continue;
                        int depth = 0;
                        for (auto it = dim_node -> get_parent(); it; it = it -> get_parent()) depth++;
                        entries.emplace_back(depth, e);
                    }
                }
                std::stable_sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                for (const auto& [depth, e] : entries) {
                    auto dim_node = godot::Object::cast_to<godot::Node>(dynamic_cast<godot::Object*>(e));
                    if (Engine::World::has_dimension(dim_node)) node -> rpc_id(id, "on_sync_dimension", (int)e -> get_net_id(), Engine::World::get_dimension(dim_node));
                    if (Engine::World::has_interior(dim_node)) node -> rpc_id(id, "on_sync_interior", (int)e -> get_net_id(), Engine::World::get_interior(dim_node));
                }
            }

            if (node) {
                for (auto e : sync_models) {
                    auto model = dynamic_cast<Engine::Model*>(e);
                    if (!model) continue;
                    for (int layer = 0; layer < model -> get_animation_layer_count(); layer++) {
                        auto& state = model -> anim_layers[layer];
                        if (state.current_anim.empty()) continue;
                        node -> rpc_id(id, "on_sync_anim_layer", (int)e -> get_net_id(), layer, 0, Tool::to_godot_string(state.current_anim), state.loop, state.speed, state.weight_target, 0.0f);
                    }
                    for (int layer = 1; layer < model -> get_animation_layer_count(); layer++) {
                        auto& state = model -> anim_layers[layer];
                        if (!state.filter_enabled) continue;
                        godot::PackedStringArray bones;
                        for (const auto& b : state.filter_bones) bones.push_back(Tool::to_godot_string(b));
                        node -> rpc_id(id, "on_sync_anim_layer_filter", (int)e -> get_net_id(), layer, true, bones);
                    }
                }
            }

            if (node) {
                for (auto e : sync_models) {
                    auto model = dynamic_cast<Engine::Model*>(e);
                    if (!model) continue;
                    for (const auto& name : model -> get_components_hidden()) node -> rpc_id(id, "on_sync_component_visible", (int)e -> get_net_id(), Tool::to_godot_string(name), false);
                    for (const auto& name : model -> get_components_detached()) node -> rpc_id(id, "on_sync_component_render", (int)e -> get_net_id(), Tool::to_godot_string(name), false);
                    for (const auto& [name, transform] : model -> get_component_transforms()) node -> rpc_id(id, "on_sync_component_transform", (int)e -> get_net_id(), Tool::to_godot_string(name), transform);
                    for (const auto& [component, shapes] : model -> get_blendshape_values())
                    for (const auto& [name, value] : shapes) node -> rpc_id(id, "on_sync_blendshape", (int)e -> get_net_id(), Tool::to_godot_string(component), Tool::to_godot_string(name), value);
                }
            }
        }

        send_full_state_to_peer(id);
        wake_all_syncables();
        if (node) node -> rpc("on_wake_sync");
        connected_peers.insert(id);
        admitted_count = static_cast<int>(connected_peers.size());
        log("sbox", fmt::format("peer admitted <- peer {}", id));
        Manager::Sandbox::get_singleton() -> signal("peer:join", Tool::StackValue((int32_t)id));
    }

    void Network::on_peer_disconnected(int id) {
        bool was_admitted = connected_peers.erase(id) > 0;
        admitted_count = static_cast<int>(connected_peers.size());
        peer_serials.erase(id);
        {
            std::lock_guard<std::mutex> lock(violation_mutex);
            for (auto it = violation_rate.begin(); it != violation_rate.end(); ) {
                if (std::get<0>(it -> first) == id) it = violation_rate.erase(it);
                else ++it;
            }
        }
        log("sbox", fmt::format("peer left -> {}  remaining: {}", id, (int)connected_peers.size()));

        if (was_admitted) {
            {
                std::vector<Engine::ISyncable*> snapshot;
                {
                    std::lock_guard<std::mutex> lock(sync_models_mutex);
                    snapshot = sync_models;
                }
                for (auto entity : snapshot) {
                    if (entity -> get_sync_authority() == id) {
                        entity -> sync_authority = 1;
                        entity -> sync_sleeping  = false;
                        if (node) node -> rpc("on_set_authority", (int)entity -> get_net_id(), 1);
                        log("sbox", fmt::format("auto-revoke: net_id={} -> server (peer {} disconnected)",
                        entity -> get_net_id(), id));
                    }
                }
            }
            Manager::Sandbox::get_singleton() -> signal("peer:leave", Tool::StackValue((int32_t)id));
        }
    }
    #endif
}
