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
    static constexpr int SYNC_ENTRIES_PER_PACKET = 22;     // 22 full entries stay under a ~1200 byte payload
    static constexpr float SYNC_REFRESH_INTERVAL = 1.0f;   // idle entities are resent this often, in case the last update was lost
    static constexpr float SYNC_STALE_UPLOAD = 0.25f;      // a syncer silent for this long is treated as stopped
    static constexpr int SYNC_FAR_IDLE_PERIODS = 5;        // unmoved entities are resent to out of range peers every this many refreshes

    // Advances an entity's keepalive timer, true when it is due. The leftover is kept so entities stay spread across ticks
    static bool _sync_refresh_due(float& timer, float delta) {
        timer += delta;
        if (timer < SYNC_REFRESH_INTERVAL) return false;
        timer = std::fmod(timer, SYNC_REFRESH_INTERVAL);
        return true;
    }

    #if defined(VSDK_Client)
    // Server logo shown as the window/taskbar icon while connected; the default (project) icon is restored otherwise
    static std::string _pending_logo;
    static bool _icon_custom = false;

    static std::string _fetch_logo(const std::string& url) {
        if (url.rfind("https://", 0) != 0) return "";
        try { return Tool::HTTP::get(url, {}, 3, true, nullptr, 2ull * 1024 * 1024); }
        catch (...) { return ""; }
    }

    static void _reset_window_icon() {
        if (!_icon_custom) return;
        _icon_custom = false;
        auto ds = godot::DisplayServer::get_singleton();
        auto ps = godot::ProjectSettings::get_singleton();
        auto loader = godot::ResourceLoader::get_singleton();
        if (!ds || !ps || !loader) return;
        godot::Ref<godot::Texture2D> texture = loader -> load(ps -> get_setting("application/config/icon"));
        if (!texture.is_valid()) return;
        godot::Ref<godot::Image> image = texture -> get_image();
        if (!image.is_valid()) return;
        if (image -> is_compressed()) image -> decompress();
        ds -> set_icon(image);
    }

    static void _apply_window_icon(const std::string& data) {
        if (data.size() < 12) return;
        auto ds = godot::DisplayServer::get_singleton();
        if (!ds) return;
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
        ds -> set_icon(image);
        _icon_custom = true;
    }
    #endif

    static godot::Ref<godot::ENetPacketPeer> _enet_peer_for(const godot::Ref<godot::ENetMultiplayerPeer>& peer, int peer_id) {
        if (!peer.is_valid()) return {};
        if (peer->get_connection_status() != godot::MultiplayerPeer::CONNECTION_CONNECTED) return {};
        return peer->get_peer(peer_id);
    }

    // ENet is only serviced from the main thread, so a script that hogs it (e.g. creating thousands of
    // textures in one loop) stops acks/pings from going out, and the other side would drop us after ENet's
    // default ~5s minimum timeout. Keep the tolerance wide enough that a long freeze isn't read as a dead link.
    static void _apply_peer_timeout(const godot::Ref<godot::ENetPacketPeer>& ep) {
        if (!ep.is_valid()) return;
        ep->set_timeout(32, 30000, 60000);   // limit (ENet default), min ms, max ms
    }


    // Misc //
    bool Network::Internal::send(const Tool::Stack& stack, int peer_id) {
        Tool::assert_main_thread("Network::Internal::send");
        auto nm = Network::get_singleton();
        if (!nm -> node || !nm -> peer.is_valid()) return false;
        #if defined(VSDK_Client)
        if (!nm -> is_connected()) return false;
        #endif
        if (peer_id == 0) nm -> node->rpc("_receive", stack.to_dict());
        else nm -> node->rpc_id(peer_id, "_receive", stack.to_dict());
        return true;
    }

    bool Network::Internal::broadcast_sync(const godot::PackedByteArray& data) {
        Tool::assert_main_thread("Network::Internal::broadcast_sync");
        auto nm = Network::get_singleton();
        #if defined(VSDK_Client)
            return false;
        #else
            if (!nm -> node || !nm -> is_connected()) return false;
            nm -> node->rpc("_sync_entities", data);
            return true;
        #endif
    }

    bool Network::Internal::send_sync_to_server(const godot::PackedByteArray& data) {
        Tool::assert_main_thread("Network::Internal::send_sync_to_server");
        auto nm = Network::get_singleton();
        #if !defined(VSDK_Client)
            return false;
        #else
            if (!nm -> node || !nm -> is_connected()) return false;
            nm -> node->rpc_id(1, "_sync_client", data);
            return true;
        #endif
    }

    void Network::Internal::set_fps_limit(int limit) {
        Tool::assert_main_thread("Network::Internal::set_fps_limit");
        auto nm = Network::get_singleton();
        limit = std::max(limit, 0);
        #if defined(VSDK_Client)
        nm -> fps_limit_client = limit;
        nm -> apply_fps_limit();
        #else
        if (nm -> fps_limit == limit) return;
        nm -> fps_limit = limit;
        // Reliable broadcast to everyone already connected; peers joining later
        // are sent the current value from _on_peer_connected.
        if (nm -> node && nm -> is_connected()) nm -> node->rpc("_sync_fps_limit", limit);
        nm -> log("sbox", fmt::format("fps limit -> {}", limit > 0 ? fmt::format("{} FPS", limit) : "unlimited"));
        #endif
    }

    #if defined(VSDK_Client)
    bool Network::Internal::connect_to_server(const std::string& ip, int port, int http_port) {
        Tool::assert_main_thread("Network::Internal::connect_to_server");
        auto nm = Network::get_singleton();
        _pending_logo.clear();
        nm -> server_name.clear();
        nm -> server_logo_url.clear();
        nm -> server_players = -1;
        nm -> server_max_peers = -1;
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
                    // Dev and stable builds must never talk (dev reports v0.0.0-dev, i.e. major 0, which would match any stable v0.x)
                    const bool server_is_dev = server_sdk == Tool::Version::Info{ 0, 0, 0, "dev" }.to_string();
                    if (server_is_dev) server_major = -1;
                    const int client_major = Tool::Version::SDK.get_network_major();
                    if ((server_major >= 0 || server_is_dev) && server_major != client_major) {
                        nm -> log("sbox", fmt::format("server version mismatch — refused {}:{}  (server sdk={}, client sdk={})", ip, port, server_sdk, Tool::Version::SDK.to_string()));
                        Tool::Stack status;
                        status.object["reason"] = Tool::StackValue(std::string("version-mismatch"));
                        status.object["ip"] = Tool::StackValue(ip);
                        status.object["port"] = Tool::StackValue(Tool::to_std_string(port));
                        status.object["server_sdk"] = Tool::StackValue(server_sdk);
                        status.object["client_sdk"] = Tool::StackValue(Tool::Version::SDK.to_string());
                        Tool::Event::emit("network:connect:fail", status);
                        return false;
                    }
                    if (auto* am = Manager::Asset::get_singleton()) am->set_server_http_ip(ip);
                    if (doc.HasMember("logo") && doc["logo"].IsString()) nm -> server_logo_url = doc["logo"].GetString();
                    if (doc.HasMember("name") && doc["name"].IsString()) nm -> server_name = doc["name"].GetString();
                    if (doc.HasMember("players") && doc["players"].IsInt()) nm -> server_players = doc["players"].GetInt();
                    if (doc.HasMember("max_peers") && doc["max_peers"].IsInt()) nm -> server_max_peers = doc["max_peers"].GetInt();
                    if (doc.HasMember("logo") && doc["logo"].IsString()) _pending_logo = _fetch_logo(doc["logo"].GetString());
                    nm -> log("sbox", fmt::format("version pre-check ok (sdk={})", server_sdk));
                }
            }
            catch (const std::exception& e) { nm -> log("sbox", fmt::format("version pre-check failed ({}): {}", info_url, e.what())); }
            catch (...) { nm -> log("sbox", fmt::format("version pre-check failed ({}): unknown error", info_url)); }
        }

        Internal::disconnect_from_server();
        nm -> kicked = false;
        nm -> kick_reason.clear();
        if (auto* am = Manager::Asset::get_singleton()) am -> set_server_id(ip, port);
        nm -> create();
        nm -> peer.instantiate();

        godot::Error err = nm -> peer->create_client(Tool::to_godot_string(ip), port, 0, 0, 0);
        if (err != godot::OK) {
            nm -> log("sbox", fmt::format("failed to connect to {}:{}", ip, port));
            nm -> peer.unref();
            Tool::Stack status;
            status.object["reason"] = Tool::StackValue(std::string("connect-error"));
            status.object["ip"] = Tool::StackValue(ip);
            status.object["port"] = Tool::StackValue(Tool::to_std_string(port));
            Tool::Event::emit("network:connect:fail", status);
            return false;
        }

        auto tree = get_scene_tree();
        if (!tree) { 
            nm -> peer.unref(); 
            return false;
        }

        if (!nm -> setup_authentication()) {
            nm -> peer.unref();
            Tool::Stack status;
            status.object["reason"] = Tool::StackValue(std::string("connect-error"));
            Tool::Event::emit("network:connect:fail", status);
            return false;
        }
        tree->get_multiplayer()->set_multiplayer_peer(nm -> peer);
        nm -> wire_signals();
        nm -> reconnect_ip = ip;
        nm -> reconnect_port = port;
        nm -> reconnect_http_port = http_port;
        nm -> log("sbox", fmt::format("connecting to {}:{}", ip, port));
        Tool::Event::emit("network:connect", {});
        return true;
    }

    bool Network::Internal::reconnect() {
        Tool::assert_main_thread("Network::Internal::reconnect");
        auto nm = Network::get_singleton();
        if (nm -> reconnect_ip.empty() || nm -> reconnect_port <= 0) {
            nm -> log("sbox", "reconnect failed — no previous server");
            Tool::Stack status;
            status.object["reason"] = Tool::StackValue(std::string("no-previous-server"));
            Tool::Event::emit("network:connect:fail", status);
            return false;
        }
        nm -> log("sbox", fmt::format("reconnecting to {}:{}", nm -> reconnect_ip, nm -> reconnect_port));
        return Internal::connect_to_server(nm -> reconnect_ip, nm -> reconnect_port, nm -> reconnect_http_port);
    }

    bool Network::Internal::disconnect_from_server() {
        Tool::assert_main_thread("Network::Internal::disconnect_from_server");
        auto nm = Network::get_singleton();
        if (!nm -> peer.is_valid()) return false;
        nm -> unwire_signals();
        Internal::send(Tool::Stack::make_packet(Network::Name, { 
            Tool::StackValue(std::string("quit")) 
        }), 1);
        nm -> peer->close();
        nm -> peer.unref();
        auto tree = get_scene_tree();
        if (tree) tree->get_multiplayer()->set_multiplayer_peer(nullptr);
        _reset_window_icon();
        nm -> log("sbox", "disconnected");
        Tool::Event::emit("network:disconnect", {});
        Engine::Core::get_singleton() -> reset();
        return true;
    }
    #else
    bool Network::Internal::host(Config::Server& config) {
        Tool::assert_main_thread("Network::Internal::host");
        auto nm = Network::get_singleton();
        if (nm -> is_connected()) {
            nm -> log("sbox", "already hosting");
            return false;
        }

        const int net_port = config.get_network_port();
        {
            godot::Ref<godot::UDPServer> probe;
            probe.instantiate();
            if (probe->listen(net_port) != godot::OK) {
                nm -> log("error", fmt::format("Port {} is already in use", net_port));
                nm -> log("error", "Shutting down in 2.5 seconds...");
                std::this_thread::sleep_for(std::chrono::milliseconds(2500));
                std::exit(1);
                return false;
            }
            probe->stop();
        }

        nm -> server_config = &config;
        nm -> create();
        nm -> peer.instantiate();

        // ENet with default channel count (RPC via MultiplayerAPI)
        godot::Error err = nm -> peer->create_server(net_port, config.get_max_peers(), 0, 0, 0);
        if (err != godot::OK) {
            nm -> log("sbox", fmt::format("failed to host on port {} (err={})", net_port, (int)err));
            nm -> peer.unref();
            nm -> server_config = nullptr;
            return false;
        }
        auto tree = get_scene_tree();
        if (!tree) { nm -> peer.unref(); nm -> server_config = nullptr; return false; }
        // Fail closed: never accept peers without the authentication step in place
        if (!nm -> setup_authentication()) { nm -> peer.unref(); nm -> server_config = nullptr; return false; }
        tree->get_multiplayer()->set_multiplayer_peer(nm -> peer);
        nm -> wire_signals();
        try {
            const std::string body = Tool::HTTP::get(Manager::Kit::get_singleton() -> get_url("ip", "api"), {}, 10);
            rapidjson::Document doc;
            if (!doc.Parse(body.c_str()).HasParseError() && doc.IsObject() && doc.HasMember("ip") && doc["ip"].IsString()) nm -> server_ip = doc["ip"].GetString();
        }
        catch (...) {}
        
        // Physics tick rate is normally fixed at compile time (project.godot),
        // which would mean the owner is stuck with whatever rate we shipped.
        // godot::Engine allows setting it at runtime, and this runs before any
        // physics has stepped (host() is called on the very first sandbox:process
        // tick, before resources/bodies exist), so it's safe to apply here —
        // giving the owner full control over both tick rate and sync rate from
        // config.yaml alone, with no rebuild required for any value we support.
        int physics_rate = config.get_physics_tick_rate();
        godot::Engine::get_singleton()->set_physics_ticks_per_second(physics_rate);

        // sync_rate can't usefully exceed physics_rate — a body's position can't
        // change more often than physics steps it, so sending faster than that
        // just re-sends stale data. Clamp and warn if the owner set it higher.
        int effective_sync_rate = std::min(config.get_sync_rate(), physics_rate);
        nm -> sync_interval                               = 1.0f / static_cast<float>(effective_sync_rate);
        auto& sync_config = nm -> get_sync_config();
        sync_config.rate             = effective_sync_rate;
        sync_config.buffer_delay_max = config.get_sync_buffer_delay_max();
        sync_config.jitter_margin    = config.get_sync_jitter_margin();
        sync_config.snap_threshold   = config.get_sync_snap_threshold();
        if (effective_sync_rate < config.get_sync_rate()) {
            nm -> log("warn", fmt::format(
                "network.sync_rate ({} Hz) exceeds network.physics_tick_rate ({} Hz) in config.yaml — "
                "capping effective sync rate to {} Hz. Raise physics_tick_rate to send updates faster.",
                config.get_sync_rate(), physics_rate, effective_sync_rate
            ));
        }

        nm -> log("sbox", fmt::format(
            "Server is live!\n"
            "> IP — `{}`\n"
            "> Port — `{}`",
            nm -> get_server_ip(),
            nm -> get_server_config().get_network_port()
        ));
        Tool::Event::emit("network:host", {});
        return true;
    }

    bool Network::Internal::close() {
        Tool::assert_main_thread("Network::Internal::close");
        auto nm = Network::get_singleton();
        if (!nm -> peer.is_valid()) return false;
        nm -> unwire_signals();
        nm -> connected_peers.clear();
        nm -> admitted_count = 0;
        nm -> peer_serials.clear();
        nm -> peer->close();
        nm -> peer.unref();
        auto tree = get_scene_tree();
        if (tree) tree->get_multiplayer()->set_multiplayer_peer(nullptr);
        nm -> log("sbox", "server closed");
        Tool::LocalServer::retract_published(nm -> get_server_config().get_network_port());
        Tool::Event::emit("network:close", {});
        return true;
    }

    void Network::Internal::disconnect_peer(int peer_id, const std::string& reason) {
        Tool::assert_main_thread("Network::Internal::disconnect_peer");
        auto nm = Network::get_singleton();
        // Unknown/stale ids must not reach ENetMultiplayerPeer::get_peer() — it
        // prints an engine error for ids missing from its peer map.
        if (!nm -> is_peer_valid(peer_id)) { Tool::print("warn", fmt::format("Peer `{}` is not connected", peer_id)); return; }
        auto ep = _enet_peer_for(nm -> peer, peer_id);
        if (!ep.is_valid()) return;
        // disconnect_peer() drops packets still queued for the peer, so the _kick RPC would never leave. Disconnect later, once the queue is sent
        Network::rpc_id(false, peer_id, "_kick", Tool::to_godot_string(reason).substr(0, 200));
        ep -> peer_disconnect_later();
    }
    #endif
}

namespace Vital::Manager {
    //--------------------//
    //   Network: Init    //
    //--------------------//

    godot::SceneTree* Network::get_scene_tree() {
        return godot::Object::cast_to<godot::SceneTree>(godot::Engine::get_singleton()->get_main_loop());
    }

    void Network::teardown() {
        #if defined(VSDK_Client)
        Internal::disconnect_from_server();
        #else
        Internal::close();
        #endif
        singleton->unwire_signals();
        singleton->destroy();
        if (singleton->peer.is_valid()) {
            singleton->peer->close();
            singleton->peer.unref();
        }
    }

    #if defined(VSDK_Client)
    void Network::reset() {
        destroy_all_syncables();
        Engine::Model::cleanup_spawned();
        Manager::Asset::get_singleton() -> clear();
        // Leaving a server drops its FPS cap; only the client's own override remains.
        fps_limit_server = 0;
        apply_fps_limit();
    }
    #endif


    //--------------------//
    //    Node Helpers    //
    //--------------------//

    void Network::create() {
        if (node) return;
        node = memnew(Engine::Network);
        node->set_name("VitalNetwork");
        Engine::Core::get_scene_root()->add_child(node);
        node->setup_rpc();
        node->on_auth = [this](int id, const godot::PackedByteArray& data) { _on_auth_data(id, data); };
        node->on_peer_authentication_failed = [this](int id) { _on_peer_authentication_failed(id); };
        #if defined(VSDK_Client)
            node->on_peer_authenticating = [this](int id) { _on_peer_authenticating(id); };
            node->on_connected_to_server = [this]() { _on_connected_to_server(); };
            node->on_connection_failed   = [this]() { _on_connection_failed(); };
            node->on_server_disconnected = [this]() { _on_server_disconnected(); };
        #else
            node->on_peer_connected    = [this](int id) { _on_peer_connected(id); };
            node->on_peer_disconnected = [this](int id) { _on_peer_disconnected(id); };
        #endif
    }

    void Network::destroy() {
        if (!node) return;
        node->queue_free();
        node = nullptr;
    }

    void Network::wire_signals() {
        if (!node) return;
        auto mp = get_scene_tree()->get_multiplayer();
        if (!mp.is_valid()) return;
        mp->connect("peer_authentication_failed", godot::Callable(node, "_on_peer_authentication_failed"));
        #if defined(VSDK_Client)
            mp->connect("peer_authenticating",   godot::Callable(node, "_on_peer_authenticating"));
            mp->connect("connected_to_server", godot::Callable(node, "_on_connected_to_server"));
            mp->connect("connection_failed",   godot::Callable(node, "_on_connection_failed"));
            mp->connect("server_disconnected", godot::Callable(node, "_on_server_disconnected"));
        #else
            mp->connect("peer_connected",    godot::Callable(node, "_on_peer_connected"));
            mp->connect("peer_disconnected", godot::Callable(node, "_on_peer_disconnected"));
        #endif
    }

    void Network::unwire_signals() {
        auto tree = get_scene_tree();
        if (!tree || !node) return;
        auto mp = tree->get_multiplayer();
        if (!mp.is_valid()) return;
        auto try_disconnect = [&](const char* signal, const char* method) {
            godot::Callable cb(node, method);
            if (mp->is_connected(signal, cb)) mp->disconnect(signal, cb);
        };
        try_disconnect("peer_authentication_failed", "_on_peer_authentication_failed");
        #if defined(VSDK_Client)
            try_disconnect("peer_authenticating", "_on_peer_authenticating");
            try_disconnect("connected_to_server", "_on_connected_to_server");
            try_disconnect("connection_failed",   "_on_connection_failed");
            try_disconnect("server_disconnected", "_on_server_disconnected");
        #else
            try_disconnect("peer_connected",    "_on_peer_connected");
            try_disconnect("peer_disconnected", "_on_peer_disconnected");
        #endif
    }


    //-------------------------//
    //    Authentication       //
    //-------------------------//

    godot::SceneMultiplayer* Network::get_scene_multiplayer() {
        auto tree = get_scene_tree();
        if (!tree) return nullptr;
        auto mp = tree->get_multiplayer();
        if (!mp.is_valid()) return nullptr;
        return godot::Object::cast_to<godot::SceneMultiplayer>(mp.ptr());
    }

    // Must run on every host/connect, right before the peer is assigned: the callback targets the live network node,
    // and SceneMultiplayer admits peers without any authentication if the callback is not valid.
    bool Network::setup_authentication() {
        auto sm = get_scene_multiplayer();
        if (!sm || !node) {
            log("error", "authentication unavailable - multiplayer API is not a SceneMultiplayer");
            return false;
        }
        sm->set_auth_callback(godot::Callable(node, "_on_auth"));
        sm->set_auth_timeout(AUTH_TIMEOUT);
        return true;
    }

    void Network::_on_peer_authentication_failed(int id) {
        log("warn", fmt::format("authentication failed / timed out <- peer {}", id));
    }

    #if defined(VSDK_Client)
    // Client: send our credentials, then mark our side complete. The server decides whether the connection is admitted.
    void Network::_on_peer_authenticating(int id) {
        auto sm = get_scene_multiplayer();
        if (!sm) return;
        const std::string fingerprint = Tool::Inspect::fingerprint();
        godot::PackedByteArray payload;
        payload.push_back(AUTH_VERSION);
        payload.push_back(static_cast<uint8_t>(Tool::Version::SDK.get_network_major())); // dev (-1) travels as 255
        for (const char c : fingerprint) payload.push_back(static_cast<uint8_t>(c));
        if (sm->send_auth(id, payload) != godot::OK) { log("error", "failed to send authentication data"); return; }
        sm->complete_auth(id);
    }

    // The server never sends authentication data - nothing to process on the client
    void Network::_on_auth_data(int id, const godot::PackedByteArray& data) {}
    #else
    // Server: strict, bounded format - [version:u8][sdk major:u8][fingerprint: printable ASCII, 1..AUTH_MAX_FINGERPRINT bytes]
    static bool parse_auth_payload(const godot::PackedByteArray& data, int& client_major, std::string& fingerprint) {
        const int size = data.size();
        if (size < 3 || size > Network::AUTH_MAX_PAYLOAD || size - 2 > Network::AUTH_MAX_FINGERPRINT) return false;
        const uint8_t* bytes = data.ptr();
        if (bytes[0] != Network::AUTH_VERSION) return false;
        client_major = bytes[1];
        fingerprint.clear();
        fingerprint.reserve(static_cast<size_t>(size - 2));
        for (int i = 2; i < size; ++i) {
            if (bytes[i] < 0x21 || bytes[i] > 0x7E) return false;
            fingerprint.push_back(static_cast<char>(bytes[i]));
        }
        return true;
    }

    void Network::_on_auth_data(int id, const godot::PackedByteArray& data) {
        auto sm = get_scene_multiplayer();
        if (!sm) return;
        std::string fingerprint;
        int client_major = -1;
        // A client on an older/newer build speaks a different auth packet layout: say so instead of "malformed data"
        if (id > 0 && data.size() > 0 && data[0] != AUTH_VERSION) {
            log("warn", fmt::format("authentication rejected <- peer {} (version mismatch: client auth protocol {}, server {} - sdk {})", id, static_cast<int>(data[0]), static_cast<int>(AUTH_VERSION), Tool::Version::SDK.to_string()));
            sm->disconnect_peer(id);
            return;
        }
        if (id <= 0 || !parse_auth_payload(data, client_major, fingerprint)) {
            log("warn", fmt::format("authentication rejected <- peer {} (malformed data)", id));
            sm->disconnect_peer(id);
            return;
        }
        // Server-side backstop for the client's HTTP /info pre-check, which fails open when the HTTP port is unreachable
        const int server_major = static_cast<uint8_t>(Tool::Version::SDK.get_network_major()); // same u8 wrap as the client (dev -> 255)
        if (client_major != server_major) {
            log("warn", fmt::format("authentication rejected <- peer {} (version mismatch: client sdk major {}, server sdk {})", id, client_major, Tool::Version::SDK.to_string()));
            sm->disconnect_peer(id);
            return;
        }
        // Per-IP limit on accepted authentications (network.auth_rate_max per network.auth_rate_window seconds),
        // so reconnect churn can't force repeated full world dumps. 0 disables it.
        const int rate_max = get_server_config().get_auth_rate_max();
        const auto rate_window = std::chrono::seconds(get_server_config().get_auth_rate_window());
        auto ep = _enet_peer_for(peer, id);
        if (rate_max > 0 && ep.is_valid()) {
            const std::string ip = Tool::to_std_string(ep->get_remote_address());
            const auto now = std::chrono::steady_clock::now();
            if (auth_rate.size() > 1024) {
                for (auto it = auth_rate.begin(); it != auth_rate.end();) {
                    if (now - it->second.start > rate_window) it = auth_rate.erase(it);
                    else ++it;
                }
            }
            auto& rate = auth_rate[ip];
            if (rate.count == 0 || now - rate.start > rate_window) { rate.start = now; rate.count = 0; }
            if (++rate.count > rate_max) {
                log("warn", fmt::format("authentication rejected <- peer {} (too many connections from {})", id, ip));
                sm->disconnect_peer(id);
                return;
            }
        }
        peer_serials[id] = fingerprint;
        sm->complete_auth(id);
    }
    #endif


    //----------------------------//
    //    Model Sync Registry     //
    //----------------------------//

    // Lock-free core — caller MUST already hold sync_models_mutex.
    // Used by poll() (which locks the mutex itself before calling this) so we
    // never attempt a recursive lock on a non-recursive mutex.
    void Network::register_syncable_locked(Engine::ISyncable* entity) {
        if (entity->sync_registered) return;
        sync_models.push_back(entity);
        sync_id_map[entity->get_net_id()] = entity;
        entity->sync_registered = true;
        entity->interp_step = sync_interval;
        entity->sync_refresh = static_cast<float>(entity->get_net_id() % 61) / 61.0f * SYNC_REFRESH_INTERVAL;
    }

    // Public entry point — acquires sync_models_mutex then delegates.
    // Safe to call from any thread / Lua callback that does NOT already hold
    // sync_models_mutex (e.g. _spawn_entity -> "entity:spawn" -> entity:create).
    void Network::register_syncable(Engine::ISyncable* entity) {
        std::lock_guard<std::mutex> lock(sync_models_mutex);
        register_syncable_locked(entity);
    }

    #if defined(VSDK_Client)
    // Called immediately after register_syncable() in _spawn_entity so that
    // shape/transform/reparent RPCs that arrived in the same batch (before the
    // entity was in sync_id_map) are applied right away instead of being lost.
    // Previously this was handled by the poll() flush loop's "incoming" list,
    // but _spawn_entity now bypasses sync_pending so "incoming" is empty for
    // these entities and the replay blocks never fired — causing the floor
    // and ball to have no collision shape on the client.
    void Network::replay_pending_syncs(Engine::ISyncable* entity) {
        uint32_t nid = entity->get_net_id();

        // 1. Transform
        {
            std::tuple<godot::Vector3, godot::Vector3, godot::Vector3, godot::Vector3> state;
            bool found = false;
            {
                std::lock_guard<std::mutex> lock(pending_transform_mutex);
                auto it = pending_transform_syncs.find(nid);
                if (it != pending_transform_syncs.end()) {
                    state = it->second;
                    pending_transform_syncs.erase(it);
                    found = true;
                }
            }
            if (found && entity->get_sync_authority() != get_peer_id()) {
                godot::Vector3 pos = std::get<0>(state);
                godot::Vector3 rot = std::get<1>(state);
                godot::Vector3 vel = std::get<2>(state);
                godot::Vector3 scale = std::get<3>(state);
                entity->delta_last_pos = pos;
                entity->delta_last_rot = rot;
                entity->delta_last_vel = vel;
                entity->delta_last_scale = scale;
                auto node = entity->get_sync_node();
                if (node && node->is_inside_tree()) {
                    if (entity->get_sync_parent_net_id() != 0) node->set_position(pos);
                    else node->set_global_position(pos);
                    node->set_rotation_degrees(rot);
                    node->set_scale(scale);
                }
            }
        }

        // 2. Shape
        {
            std::pair<godot::String, godot::Array> shape;
            bool found = false;
            {
                std::lock_guard<std::mutex> lock(pending_shape_mutex);
                auto it = pending_shape_syncs.find(nid);
                if (it != pending_shape_syncs.end()) {
                    shape = it->second;
                    pending_shape_syncs.erase(it);
                    found = true;
                }
            }
            if (found)
                Engine::Network::apply_shape(nid, shape.first, shape.second);
        }

        // 3. Reparent (as child or as parent)
        {
            std::vector<std::pair<uint32_t, uint32_t>> to_apply;
            {
                std::lock_guard<std::mutex> lock(pending_reparent_mutex);
                auto it = pending_reparent_syncs.find(nid);
                if (it != pending_reparent_syncs.end()) {
                    to_apply.emplace_back(nid, it->second);
                    pending_reparent_syncs.erase(it);
                }
                for (auto it2 = pending_reparent_syncs.begin(); it2 != pending_reparent_syncs.end(); ) {
                    if (it2->second == nid) {
                        to_apply.emplace_back(it2->first, it2->second);
                        it2 = pending_reparent_syncs.erase(it2);
                    } 
                    else ++it2;
                }
            }
            for (size_t i = 0; i < to_apply.size(); ++i)
                Engine::Network::apply_reparent_entity(to_apply[i].first, to_apply[i].second);
        }

        // 4. Forced transform override (_force_transform RPC that arrived before
        //    this entity was registered).  Applied AFTER reparent so sync_parent_net_id
        //    is already set and we write into the correct coordinate space.
        //    NO authority check — the whole point of _force_transform is to override
        //    the owning client's position regardless of who holds sync authority.
        {
            godot::Vector3 pos, rot, scale = godot::Vector3(1,1,1);
            bool found = false;
            {
                std::lock_guard<std::mutex> lock(pending_force_transform_mutex);
                auto it = pending_force_transform_syncs.find(nid);
                if (it != pending_force_transform_syncs.end()) {
                    pos = std::get<0>(it->second);
                    rot = std::get<1>(it->second);
                    scale = std::get<2>(it->second);
                    pending_force_transform_syncs.erase(it);
                    found = true;
                }
            }
            if (found) {
                auto node = entity->get_sync_node();
                if (node && node->is_inside_tree()) {
                    if (entity->get_sync_parent_net_id() != 0)
                        node->set_position(pos);
                    else
                        node->set_global_position(pos);
                    node->set_rotation_degrees(rot);
                }
                entity->sync_last_pos  = pos;
                entity->sync_last_rot  = rot;
                entity->sync_last_vel  = godot::Vector3();
                entity->delta_last_pos = pos;
                entity->delta_last_rot = rot;
                entity->delta_last_vel = godot::Vector3();
                entity->sync_sleeping  = false;
                entity->sync_accum     = 0.0f;
            }
        }

        // 4b. Dimension (_sync_dimension that arrived before this entity registered).
        //     assign, not set: a replayed parent must not wipe a child's own override.
        {
            int dimension = 0;
            bool found = false;
            {
                std::lock_guard<std::mutex> lock(pending_dimension_mutex);
                auto it = pending_dimension_syncs.find(nid);
                if (it != pending_dimension_syncs.end()) {
                    dimension = it->second;
                    pending_dimension_syncs.erase(it);
                    found = true;
                }
            }
            if (found) {
                auto dim_node = godot::Object::cast_to<godot::Node>(dynamic_cast<godot::Object*>(entity));
                if (dim_node) Engine::World::assign_dimension(dim_node, dimension);
            }
        }

        // 4c. Interior (_sync_interior that arrived before this entity registered), same rules as 4b.
        {
            int interior = 0;
            bool found = false;
            {
                std::lock_guard<std::mutex> lock(pending_dimension_mutex);
                auto it = pending_interior_syncs.find(nid);
                if (it != pending_interior_syncs.end()) {
                    interior = it->second;
                    pending_interior_syncs.erase(it);
                    found = true;
                }
            }
            if (found) {
                auto dim_node = godot::Object::cast_to<godot::Node>(dynamic_cast<godot::Object*>(entity));
                if (dim_node) Engine::World::assign_interior(dim_node, interior);
            }
        }

        // 5. Component visibility overrides (_sync_component_visible that arrived
        //    before this entity registered — applied in order so last write wins).
        {
            std::vector<std::pair<godot::String, bool>> entries;
            {
                std::lock_guard<std::mutex> lock(pending_component_visible_mutex);
                auto it = pending_component_visible_syncs.find(nid);
                if (it != pending_component_visible_syncs.end()) {
                    entries = std::move(it->second);
                    pending_component_visible_syncs.erase(it);
                }
            }
            auto model = dynamic_cast<Engine::Model*>(entity);
            if (model) {
                for (const auto& [comp, state] : entries)
                    model->set_component_visible(Tool::to_std_string(comp), state);
            }
        }

        // 6. Component render (detach/reattach) overrides (_sync_component_render
        //    that arrived before this entity registered).
        {
            std::vector<std::pair<godot::String, bool>> entries;
            {
                std::lock_guard<std::mutex> lock(pending_component_render_mutex);
                auto it = pending_component_render_syncs.find(nid);
                if (it != pending_component_render_syncs.end()) {
                    entries = std::move(it->second);
                    pending_component_render_syncs.erase(it);
                }
            }
            auto model = dynamic_cast<Engine::Model*>(entity);
            if (model) {
                for (const auto& [comp, state] : entries)
                    model->set_component_rendered(Tool::to_std_string(comp), state);
            }
        }

        // 6b. Component transforms (_sync_component_transform that arrived before
        //     this entity registered).
        {
            std::vector<std::pair<godot::String, godot::Transform3D>> entries;
            {
                std::lock_guard<std::mutex> lock(pending_component_transform_mutex);
                auto it = pending_component_transform_syncs.find(nid);
                if (it != pending_component_transform_syncs.end()) {
                    entries = std::move(it->second);
                    pending_component_transform_syncs.erase(it);
                }
            }
            auto model = dynamic_cast<Engine::Model*>(entity);
            if (model) {
                for (const auto& [comp, transform] : entries)
                    model->apply_component_transform(Tool::to_std_string(comp), transform);
            }
        }

        // 6c. Blendshape values (_sync_blendshape that arrived before this entity registered).
        {
            std::vector<Pending_Blendshape> entries;
            {
                std::lock_guard<std::mutex> lock(pending_blendshape_mutex);
                auto it = pending_blendshape_syncs.find(nid);
                if (it != pending_blendshape_syncs.end()) {
                    entries = std::move(it->second);
                    pending_blendshape_syncs.erase(it);
                }
            }
            auto model = dynamic_cast<Engine::Model*>(entity);
            if (model) {
                for (const auto& entry : entries)
                    model->apply_blendshape_value(Tool::to_std_string(entry.component), Tool::to_std_string(entry.blend_shape), entry.value);
            }
        }

        // 7. Animation-layer state (_sync_anim_layer that arrived before this
        //    entity registered — most commonly the state-dump RPC send_full_state_to_peer
        //    sends a late-joiner for every OTHER player's current pose, which can win the
        //    race against that same player's own _spawn_entity). Applied in arrival order
        //    via the same private apply_* dispatch _sync_anim_layer itself uses.
        {
            std::vector<std::tuple<int, int, godot::String, bool, float, float, float>> entries;
            {
                std::lock_guard<std::mutex> lock(pending_anim_layer_mutex);
                auto it = pending_anim_layer_syncs.find(nid);
                if (it != pending_anim_layer_syncs.end()) {
                    entries = std::move(it->second);
                    pending_anim_layer_syncs.erase(it);
                }
            }
            auto model = dynamic_cast<Engine::Model*>(entity);
            if (model) {
                for (const auto& [layer, mode, name, loop, speed, weight, blend_time] : entries) {
                    std::string std_name = Tool::to_std_string(name);
                    switch (mode) {
                        case 0: model->apply_play_animation_layer(layer, std_name, loop, speed, weight, blend_time); break;
                        case 1: model->apply_stop_animation_layer(layer, blend_time); break;
                        case 2: model->apply_set_animation_layer_weight(layer, weight, blend_time); break;
                        case 3: model->apply_set_animation_layer_speed(layer, speed); break;
                        default: break;
                    }
                }
            }
        }

        // 8. Animation-layer bone filters (_sync_anim_layer_filter that arrived
        //    before this entity registered).
        {
            std::vector<std::tuple<int, bool, std::vector<std::string>>> entries;
            {
                std::lock_guard<std::mutex> lock(pending_anim_layer_filter_mutex);
                auto it = pending_anim_layer_filter_syncs.find(nid);
                if (it != pending_anim_layer_filter_syncs.end()) {
                    entries = std::move(it->second);
                    pending_anim_layer_filter_syncs.erase(it);
                }
            }
            auto model = dynamic_cast<Engine::Model*>(entity);
            if (model) {
                for (const auto& [layer, enabled, bones] : entries)
                    model->apply_set_animation_layer_filter(layer, enabled, bones);
            }
        }
    }
    #endif

    // Frees all remote (non-authority) synced bodies on the client — called on
    // disconnect. Bodies spawned by _spawn_entity live as direct Core children and
    // are not owned by any resource, so stop_all() does not reach them.
    void Network::cleanup_remote_bodies() {
        #if defined(VSDK_Client)
        std::vector<Engine::ISyncable*> snapshot;
        {
            std::lock_guard<std::mutex> lock(sync_models_mutex);
            snapshot = sync_models;
        }
        int my_id = get_peer_id();
        for (auto entity : snapshot) {
            if (entity->get_sync_authority() == my_id) continue; // locally owned, resource handles it
            entity->destroy_sync();
        }
        #endif
    }

    #if defined(VSDK_Client)
    void Network::destroy_all_syncables() {
        std::vector<Engine::ISyncable*> snapshot;
        {
            std::lock_guard<std::mutex> lock(sync_models_mutex);
            snapshot = sync_models;
        }
        {
            // Anything still in sync_pending hasn't been flushed by poll() yet —
            // include it so no orphaned live nodes are left behind.
            std::lock_guard<std::mutex> lock(sync_pending_mutex);
            snapshot.insert(snapshot.end(), sync_pending.begin(), sync_pending.end());
            sync_pending.clear();
        }
        // No authority check, unlike cleanup_remote_bodies() — see the header
        // comment for why. destroy_sync() -> queue_free(); each entity's own
        // NOTIFICATION_PREDELETE handler calls unregister_syncable() when Godot
        // actually frees it, so sync_models/sync_id_map are already correctly
        // emptied by the time that happens — nothing further to clear there.
        for (auto entity : snapshot) entity -> destroy_sync();

        {
            std::lock_guard<std::mutex> lock(pending_shape_mutex);
            pending_shape_syncs.clear();
        }
        {
            std::lock_guard<std::mutex> lock(pending_transform_mutex);
            pending_transform_syncs.clear();
        }
        {
            std::lock_guard<std::mutex> lock(pending_reparent_mutex);
            pending_reparent_syncs.clear();
        }
        {
            std::lock_guard<std::mutex> lock(pending_component_visible_mutex);
            pending_component_visible_syncs.clear();
        }
        {
            std::lock_guard<std::mutex> lock(pending_component_render_mutex);
            pending_component_render_syncs.clear();
        }
        {
            std::lock_guard<std::mutex> lock(pending_component_transform_mutex);
            pending_component_transform_syncs.clear();
        }
        {
            std::lock_guard<std::mutex> lock(pending_blendshape_mutex);
            pending_blendshape_syncs.clear();
        }
        {
            std::lock_guard<std::mutex> lock(pending_dimension_mutex);
            pending_dimension_syncs.clear();
            pending_interior_syncs.clear();
        }
        {
            std::lock_guard<std::mutex> lock(pending_anim_layer_mutex);
            pending_anim_layer_syncs.clear();
        }
        {
            std::lock_guard<std::mutex> lock(pending_anim_layer_filter_mutex);
            pending_anim_layer_filter_syncs.clear();
        }
    }
    #endif

    void Network::unregister_syncable(Engine::ISyncable* entity) {
        {
            std::lock_guard<std::mutex> lock(sync_models_mutex);
            sync_models.erase(
                std::remove(sync_models.begin(), sync_models.end(), entity),
                sync_models.end()
            );
            sync_id_map.erase(entity->get_net_id());
        }

        // Also purge it from the pending-registration queue. An entity that
        // is created and destroyed inside the same tick (or any tick before
        // poll() next drains sync_pending) leaves a dangling raw pointer in
        // that queue — poll() would then dereference freed memory
        // (entity->sync_registered, entity->get_net_id()) on the next flush.
        // Without this, that's a guaranteed use-after-free/crash any time a
        // resource creates and immediately destroys a body (e.g. a throwaway
        // physics entity), or destroys one mid-frame right after creation.
        {
            std::lock_guard<std::mutex> lock(sync_pending_mutex);
            sync_pending.erase(
                std::remove(sync_pending.begin(), sync_pending.end(), entity),
                sync_pending.end()
            );
        }

        #if defined(VSDK_Client)
        // Same reasoning for the buffered pre-registration replay maps: if
        // the entity never lives long enough to register, these can hold
        // state keyed to a net_id that will now never be claimed. Harmless
        // memory-wise (no dangling pointer — these are stored by value/
        // net_id, not by ISyncable*), but left forever they're a slow leak,
        // so clear them here too.
        uint32_t nid = entity->get_net_id();
        {
            std::lock_guard<std::mutex> lock(pending_shape_mutex);
            pending_shape_syncs.erase(nid);
        }
        {
            std::lock_guard<std::mutex> lock(pending_transform_mutex);
            pending_transform_syncs.erase(nid);
        }
        {
            std::lock_guard<std::mutex> lock(pending_reparent_mutex);
            pending_reparent_syncs.erase(nid);
            for (auto it = pending_reparent_syncs.begin(); it != pending_reparent_syncs.end(); ) {
                if (it->second == nid) it = pending_reparent_syncs.erase(it);
                else ++it;
            }
        }
        {
            std::lock_guard<std::mutex> lock(pending_component_visible_mutex);
            pending_component_visible_syncs.erase(nid);
        }
        {
            std::lock_guard<std::mutex> lock(pending_component_render_mutex);
            pending_component_render_syncs.erase(nid);
        }
        {
            std::lock_guard<std::mutex> lock(pending_component_transform_mutex);
            pending_component_transform_syncs.erase(nid);
        }
        {
            std::lock_guard<std::mutex> lock(pending_blendshape_mutex);
            pending_blendshape_syncs.erase(nid);
        }
        {
            std::lock_guard<std::mutex> lock(pending_dimension_mutex);
            pending_dimension_syncs.erase(nid);
            pending_interior_syncs.erase(nid);
        }
        {
            std::lock_guard<std::mutex> lock(pending_anim_layer_mutex);
            pending_anim_layer_syncs.erase(nid);
        }
        {
            std::lock_guard<std::mutex> lock(pending_anim_layer_filter_mutex);
            pending_anim_layer_filter_syncs.erase(nid);
        }
        #endif
    }

    void Network::defer(std::function<void()> exec) {
        Engine::Core::get_singleton() -> enqueue(std::move(exec));
    }

    // Posts to the pending queue — safe to call from any thread/enqueue context.
    void Network::enqueue_syncable_registration(Engine::ISyncable* entity) {
        std::lock_guard<std::mutex> lock(sync_pending_mutex);
        sync_pending.push_back(entity);
    }

    // Shared between client and server builds (unlike most of this file's
    // networking code) — a client build needs this to service the "_wake_sync"
    // RPC on its own locally-owned bodies, and the server needs it to wake its
    // own authority==1 bodies directly in _on_peer_connected. Must NOT live
    // inside the #if defined(VSDK_Client)/#else server-only split further down,
    // or the symbol goes missing from whichever build's object file falls on
    // the other side of that split — see _wake_sync's link error otherwise.
    //
    // Clearing sync_sleeping alone isn't enough: the per-tick loop still
    // encodes the next packet as a delta against delta_last_pos/rot/vel, which
    // for a body that hasn't actually moved already equals its real current
    // value — so the "forced" resend comes out with an empty or near-empty
    // mask and corrects nothing. Zeroing delta_last_* too forces the next
    // encode_delta call to treat every field as changed, producing a full,
    // baseline-independent packet — the only kind that's guaranteed correct
    // for a peer whose own decode baseline (zero, for anything it hasn't
    // been continuously connected to receive deltas for) doesn't match the
    // sender's. This is what actually fixes a late-joiner's stale axes
    // without requiring the body to move first.
    void Network::wake_all_syncables() {
        int my_id =
        #if defined(VSDK_Client)
            get_peer_id();
        #else
            1;
        #endif

        std::lock_guard<std::mutex> lock(sync_models_mutex);
        for (auto model : sync_models) {
            if (model->get_sync_authority() != my_id) continue;
            // FIXED: only reset bodies that are actually asleep. A body that's
            // currently moving is already broadcasting fresh, correctly-baselined
            // packets every tick — zeroing its delta_last_* out from under it here
            // doesn't help it, but it DOES corrupt the next packet for everyone:
            // the regular per-tick send transmits real (non-zeroed) velocity, so
            // any axis whose velocity happens to be near zero on this exact tick
            // (e.g. a ball at the top of a bounce) gets masked out relative to the
            // freshly-zeroed baseline — the brand-new peer, whose own baseline for
            // that axis came from the dump's always-zeroed velocity, has no real
            // value to fall back on and stays stale on that one axis while the
            // rest of the body races ahead, producing a visible offset that only
            // shows up on bodies that were moving when the peer joined.
            if (!model->sync_sleeping) continue;
            model->sync_sleeping   = false;
            model->delta_last_pos  = godot::Vector3();
            model->delta_last_rot  = godot::Vector3();
            model->delta_last_vel  = godot::Vector3();
        }
    }

    #if defined(VSDK_Client)
    void Network::defer_shape_sync(uint32_t net_id, const godot::String& shape_type, const godot::Array& params) {
        std::lock_guard<std::mutex> lock(pending_shape_mutex);
        pending_shape_syncs[net_id] = { shape_type, params };
    }

    void Network::defer_transform_sync(uint32_t net_id, const godot::Vector3& pos, const godot::Vector3& rot, const godot::Vector3& vel, const godot::Vector3& scale) {
        std::lock_guard<std::mutex> lock(pending_transform_mutex);
        pending_transform_syncs[net_id] = { pos, rot, vel, scale };
    }

    void Network::defer_component_visible_sync(uint32_t net_id, const godot::String& component, bool state) {
        std::lock_guard<std::mutex> lock(pending_component_visible_mutex);
        pending_component_visible_syncs[net_id].emplace_back(component, state);
    }

    void Network::defer_component_render_sync(uint32_t net_id, const godot::String& component, bool state) {
        std::lock_guard<std::mutex> lock(pending_component_render_mutex);
        pending_component_render_syncs[net_id].emplace_back(component, state);
    }

    void Network::defer_component_transform_sync(uint32_t net_id, const godot::String& component, const godot::Transform3D& transform) {
        std::lock_guard<std::mutex> lock(pending_component_transform_mutex);
        pending_component_transform_syncs[net_id].emplace_back(component, transform);
    }

    void Network::defer_blendshape_sync(uint32_t net_id, const godot::String& component, const godot::String& blend_shape, float value) {
        std::lock_guard<std::mutex> lock(pending_blendshape_mutex);
        pending_blendshape_syncs[net_id].push_back({ component, blend_shape, value });
    }

    void Network::defer_dimension_sync(uint32_t net_id, int dimension) {
        std::lock_guard<std::mutex> lock(pending_dimension_mutex);
        pending_dimension_syncs[net_id] = dimension;
    }

    void Network::defer_interior_sync(uint32_t net_id, int interior) {
        std::lock_guard<std::mutex> lock(pending_dimension_mutex);
        pending_interior_syncs[net_id] = interior;
    }

    void Network::defer_anim_layer_sync(uint32_t net_id, int layer, int mode, const godot::String& name, bool loop, float speed, float weight, float blend_time) {
        std::lock_guard<std::mutex> lock(pending_anim_layer_mutex);
        pending_anim_layer_syncs[net_id].emplace_back(layer, mode, name, loop, speed, weight, blend_time);
    }

    void Network::defer_anim_layer_filter_sync(uint32_t net_id, int layer, bool enabled, const std::vector<std::string>& bone_paths) {
        std::lock_guard<std::mutex> lock(pending_anim_layer_filter_mutex);
        pending_anim_layer_filter_syncs[net_id].emplace_back(layer, enabled, bone_paths);
    }

    // Received via the "_sync_config" RPC, sent by the server the moment we connect.
    // Replaces the compile-time defaults with the server's actual config values so
    // client-side interp uses the same tuning the server was built with.
    void Network::apply_sync_config(int rate, float buffer_delay_max, float jitter_margin, float snap_threshold) {
        if (rate < 1) rate = 1;
        if (rate > 128) rate = 128;
        auto& sync_config = get_sync_config();
        sync_config.rate             = rate;
        sync_interval                = 1.0f / static_cast<float>(rate);
        sync_config.buffer_delay_max = buffer_delay_max;
        sync_config.jitter_margin    = jitter_margin;
        sync_config.snap_threshold   = snap_threshold;

        std::lock_guard<std::mutex> lock(sync_models_mutex);
        for (auto m : sync_models) m->interp_step = sync_interval;

        log("sbox", fmt::format("sync config confirmed by server -> {} Hz, delay_max={:.0f}ms, jitter={:.2f}x, snap={:.1f}u",
            rate, buffer_delay_max * 1000.0f, jitter_margin, snap_threshold));
    }

    // Pushes the effective limit (see get_fps_limit) to the engine.
    void Network::apply_fps_limit() {
        godot::Engine::get_singleton() -> set_max_fps(get_fps_limit());
    }

    // Received via the "_sync_fps_limit" RPC: on connect, and again whenever the server changes it.
    void Network::apply_server_fps_limit(int limit) {
        fps_limit_server = std::max(limit, 0);
        apply_fps_limit();
        log("sbox", fmt::format("fps limit set by server -> {}", fps_limit_server > 0 ? fmt::format("{} FPS", fps_limit_server) : "unlimited"));
    }
    #endif


    //----------------//
    //     State      //
    //----------------//

    Engine::ISyncable::Config& Network::get_sync_config() { 
        return Engine::ISyncable::sync_config; 
    }

    bool Network::is_connected() const {
        return peer.is_valid() && peer->get_connection_status() == godot::MultiplayerPeer::CONNECTION_CONNECTED;
    }

    bool Network::is_connecting() const {
        return peer.is_valid() && peer->get_connection_status() == godot::MultiplayerPeer::CONNECTION_CONNECTING;
    }

    int Network::get_peer_id() const {
        auto tree = get_scene_tree();
        if (!tree) return 0;
        auto mp = tree->get_multiplayer();
        return mp.is_valid() ? mp->get_unique_id() : 0;
    }

    double Network::get_peer_rtt(int peer_id) const {
        #if !defined(VSDK_Client)
        if (!is_peer_valid(peer_id)) return -1.0;
        #endif
        auto ep = _enet_peer_for(peer, peer_id);
        if (!ep.is_valid()) return -1.0;
        return ep->get_statistic(godot::ENetPacketPeer::PEER_ROUND_TRIP_TIME);
    }

    double Network::get_peer_last_rtt(int peer_id) const {
        #if !defined(VSDK_Client)
        if (!is_peer_valid(peer_id)) return -1.0;
        #endif
        auto ep = _enet_peer_for(peer, peer_id);
        if (!ep.is_valid()) return -1.0;
        return ep->get_statistic(godot::ENetPacketPeer::PEER_LAST_ROUND_TRIP_TIME);
    }

    double Network::get_peer_packet_loss(int peer_id) const {
        #if !defined(VSDK_Client)
        if (!is_peer_valid(peer_id)) return -1.0;
        #endif
        auto ep = _enet_peer_for(peer, peer_id);
        if (!ep.is_valid()) return -1.0;
        return ep->get_statistic(godot::ENetPacketPeer::PEER_PACKET_LOSS)/ENET_PEER_PACKET_LOSS_SCALE;
    }


    //--------------------//
    //  Packet Received   //
    //--------------------//

    void Network::_on_packet_received(godot::Dictionary data) {
        auto tree = get_scene_tree();
        if (!tree) return;
        auto mp = tree->get_multiplayer();
        int32_t sender = mp.is_valid() ? mp->get_remote_sender_id() : 0;

        // Only authenticated and admitted peers get this far (see setup_authentication / _on_peer_connected)
        #if !defined(VSDK_Client)
        if (sender <= 0 || !connected_peers.count(sender)) return;
        #endif

        godot::Dictionary obj = (data.has("object") && data["object"].get_type() == godot::Variant::DICTIONARY) ? (godot::Dictionary)data["object"] : godot::Dictionary();
        obj["sender"] = (int64_t)sender;
        data["object"] = obj;

        Tool::Stack stack = Tool::Stack::from_dict(data);

        #if !defined(VSDK_Client)
        if (stack.is_packet(Network::Name)) {
            // The only internal command left is "quit" - strictly ["quit"], nothing else
            if (stack.array.size() == 1 && stack.array[0].is<std::string>() && stack.array[0].as<std::string>() == "quit") {
                if (peer.is_valid()) peer->disconnect_peer(sender);
            }
            return;
        }
        #else
        // Internal protocol packets are never forwarded to scripts.
        if (stack.is_packet(Network::Name)) return;
        #endif

        #if defined(VSDK_Client)
        if (stack.has("__event")) {
            // Run after the entity spawn work already queued this frame, so a script handling a remote event
            // sees the entities spawned just before it (their Lua instances are created via Core::enqueue)
            Engine::Core::get_singleton() -> enqueue([stack]() {
                auto sandbox = Manager::Sandbox::get_singleton();
                auto vm = sandbox ? sandbox -> get_vm() : nullptr;
                if (vm) Vital::Sandbox::API::Event::dispatch_remote(vm, stack);
            });
            return;
        }
        #endif
        if (stack.has("__event") || stack.has("__reply_serial")) {
            auto vm = Manager::Sandbox::get_singleton()->get_vm();
            Vital::Sandbox::API::Event::dispatch_remote(vm, stack);
            return;
        }

        Tool::Event::emit("network:packet", stack);
    }


    //-----------------------------------//
    //   Low-level Sync Transport        //
    //-----------------------------------//
    //
    // Sync is routed through Godot's RPC layer (_sync_entities / _sync_client /
    // _sync_state) to avoid scene_cache_interface conflicts with the normal
    // MultiplayerAPI path.

    void Network::broadcast_sync(const godot::PackedByteArray& data) {
        Engine::Core::get_singleton() -> execute([data]() { Internal::broadcast_sync(data); });
    }

    void Network::send_sync_to_server(const godot::PackedByteArray& data) {
        Engine::Core::get_singleton() -> execute([data]() { Internal::send_sync_to_server(data); });
    }

    // Called by Engine::Network::_sync_entities (unreliable) and _sync_state (reliable).
    // All sync packets use VSST batch format — no single-model packets.
    void Network::dispatch_sync_batch(const godot::PackedByteArray& data) {
        if (data.size() < 8) return;
        if (Engine::ISyncable::read_u32(data, 0) != STATE_DUMP_MAGIC) return;
        uint32_t payload_bytes = Engine::ISyncable::read_u32(data, 4);
        if ((uint64_t)data.size() < 8ull + payload_bytes) return;

        int my_id = get_peer_id();
        std::lock_guard<std::mutex> lock(sync_models_mutex);

        int offset = 8;
        int end    = 8 + (int)payload_bytes;
        while (offset < end) {
            uint32_t net_id = 0;
            godot::Vector3 pos, rot, vel, scale;

            auto it_model = sync_id_map.end();
            // Peek net_id to find model before decoding (need delta_last_* from model).
            if (offset + 4 > end) break;
            net_id = Engine::ISyncable::read_u32(data, offset);
            it_model = sync_id_map.find(net_id);

            Engine::ISyncable* model = (it_model != sync_id_map.end()) ? it_model->second : nullptr;
            const bool own = model && model->get_sync_authority() == my_id;
            int consumed;
            if (model && !own) consumed = model->parse_sync_packet_at(data, offset, net_id, pos, rot, vel, scale);
            else {
                // Unknown model — most likely still mid-registration: its
                // _spawn_entity RPC landed this same batch of incoming RPCs, but
                // poll() hasn't drained sync_pending yet (registration happens once
                // per frame, not the instant the RPC is handled). Decoding against
                // a zero baseline reconstructs the true values for a state dump
                // (always a full packet — see send_full_state_to_peer) and is
                // best-effort for a live delta. Buffer it instead of discarding it
                // so poll() can apply it the moment this net_id registers — mirrors
                // defer_shape_sync/pending_shape_syncs above. Without this, every
                // entry in a state dump can silently vanish if it beats
                // registration, leaving the body at whatever transform
                // _spawn_entity defaulted it to until it happens to move.
                godot::Vector3 dp, dr, dv, ds = godot::Vector3(1,1,1);
                consumed = Engine::ISyncable::decode_delta(data, offset, (int)data.size(), net_id, pos, rot, vel, scale, dp, dr, dv, ds);
                #if defined(VSDK_Client)
                if (!model && consumed >= 0) defer_transform_sync(net_id, pos, rot, vel, scale);
                #endif
            }
            if (consumed < 0) break;
            offset += consumed;

            if (!model || own) continue;
            model->apply_sync(pos, rot, vel, scale);
        }
    }

    // Called by Engine::Network::_sync_client — batched client-auth upload on server.
    // Client packet layout: [sender u32][VSST magic u32][count u32][N*28 bytes]
    void Network::dispatch_client_sync(const godot::PackedByteArray& data, int sender) {
        #if !defined(VSDK_Client)
        if (data.size() < 12) return;
        if (connected_peers.find(sender) == connected_peers.end()) return;
        if ((int)Engine::ISyncable::read_u32(data, 0) != sender) { report_violation(sender, "sync", "spoofed"); return; } // anti-spoof
        if (Engine::ISyncable::read_u32(data, 4) != STATE_DUMP_MAGIC) return;

        uint32_t payload_bytes = Engine::ISyncable::read_u32(data, 8);
        if ((uint64_t)data.size() < 12ull + payload_bytes) return;

        // Decode only the declared frame: entries must not read or relay bytes past the logical end.
        const godot::PackedByteArray frame = data.slice(0, 12 + (int)payload_bytes);

        // Only the server's state is updated here. sync_tick() relays it, batched per peer
        std::lock_guard<std::mutex> lock(sync_models_mutex);
        int offset = 12;
        int end    = 12 + (int)payload_bytes;
        while (offset < end) {
            if (offset + 4 > end) break;
            uint32_t net_id = Engine::ISyncable::read_u32(frame, offset);
            godot::Vector3 pos, rot, vel, scale;

            auto it = sync_id_map.find(net_id);
            Engine::ISyncable* model = (it != sync_id_map.end()) ? it->second : nullptr;

            // Only the entity's syncer may touch its real delta baseline. Entries from anyone else (and for unknown entities)
            // are decoded against a throwaway one just to find where the next entry starts, so they can't skew the owner's deltas
            const bool authorized = model && model->get_sync_authority() == sender;
            // An entity that exists but belongs to someone else. Unknown ids are not reported: entities can be destroyed while a client's packet is in flight
            if (model && !authorized) report_violation(sender, "sync", "unauthorized", net_id);
            int consumed;
            if (authorized) consumed = model->parse_sync_packet_at(frame, offset, net_id, pos, rot, vel, scale);
            else {
                godot::Vector3 dp, dr, dv, ds = godot::Vector3(1,1,1);
                consumed = Engine::ISyncable::decode_delta(frame, offset, (int)frame.size(), net_id, pos, rot, vel, scale, dp, dr, dv, ds);
            }
            if (consumed < 0) { report_violation(sender, "sync", "malformed", net_id); break; }

            if (authorized) {
                model->apply_sync(pos, rot, vel, scale);
                model->sync_last_pos   = pos;
                model->sync_last_rot   = rot;
                model->sync_last_vel   = vel;
                model->sync_last_scale = scale;
                model->sync_idle       = 0.0f;
                model->sync_dirty      = true;
                model->sync_received   = true;
            }
            offset += consumed;
        }
        #endif
    }


    Engine::ISyncable* Network::find_syncable(uint32_t net_id) {
        std::lock_guard<std::mutex> lock(sync_models_mutex);
        auto it = sync_id_map.find(net_id);
        return (it != sync_id_map.end()) ? it->second : nullptr;
    }


    //------------------//
    //  Client Methods  //
    //------------------//

    #if defined(VSDK_Client)
    void Network::connect_to_server(const std::string& ip, int port, int http_port) {
        Engine::Core::get_singleton() -> execute([ip, port, http_port]() { Internal::connect_to_server(ip, port, http_port); });
    }

    void Network::reconnect() {
        Engine::Core::get_singleton() -> execute([]() { Internal::reconnect(); });
    }

    void Network::disconnect_from_server() {
        Engine::Core::get_singleton() -> execute([]() { Internal::disconnect_from_server(); });
    }

    void Network::set_kicked(const std::string& reason) {
        kicked = true;
        kick_reason = reason;
    }

    void Network::_on_connected_to_server() {
        _apply_peer_timeout(_enet_peer_for(peer, 1));
        log("sbox", "connected (authenticated)");
        _apply_window_icon(_pending_logo);
        Tool::Event::emit("network:connect:success", {});
    }

    void Network::_on_connection_failed() {
        log("sbox", "connection failed");
        _pending_logo.clear();
        unwire_signals();
        if (peer.is_valid()) peer.unref();
        Tool::Stack status;
        status.object["reason"] = Tool::StackValue(std::string("timed-out"));
        Tool::Event::emit("network:connect:fail", status);
    }

    void Network::_on_server_disconnected() {
        log("sbox", "server dropped connection");
        _reset_window_icon();
        unwire_signals();
        if (peer.is_valid()) peer.unref();
        auto tree = get_scene_tree();
        if (tree) tree->get_multiplayer()->set_multiplayer_peer(nullptr);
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

    std::string Network::get_server_ip() const { return reconnect_ip; }
    int Network::get_server_port() const { return reconnect_port; }
    int Network::get_server_http_port() const { return reconnect_http_port; }
    std::string Network::get_server_name() const { return server_name; }
    std::string Network::get_server_logo_url() const { return server_logo_url; }
    int Network::get_server_players() const { return server_players; }
    int Network::get_server_max_peers() const { return server_max_peers; }


    //------------------//
    //  Server Methods  //
    //------------------//

    #else
    void Network::host(Config::Server& config) {
        Engine::Core::get_singleton() -> execute([config = &config]() { Internal::host(*config); });
    }

    void Network::close() {
        Engine::Core::get_singleton() -> execute([]() { Internal::close(); });
    }

    // Full state dump for late-joiners.
    //
    // Packet layout for each model — identical to the normal sync packet (28 bytes)
    // but sent reliably so it's guaranteed to arrive after the
    // spawn RPCs that Godot emits for the same peer.
    //
    // We batch all models into a single reliable send via a small framing header:
    //   [0..3]   uint32  magic  0x56535354 ("VSST" — Vital Sync State Table)
    //   [4..7]   uint32  count  number of model entries that follow
    //   [8..]    variable-length delta entries (6 + N*4 bytes each)
    //
    // The client's dispatch_sync_batch() recognises the magic and unpacks all entries
    // in one pass, so there is no per-model packet overhead on the receiving side.
    //
    void Network::send_full_state_to_peer(int peer_id) {
        if (!peer.is_valid() || !is_connected()) return;

        // sync_pending was already flushed by _on_peer_connected before this call.
        std::vector<Engine::ISyncable*> snapshot;
        {
            std::lock_guard<std::mutex> lock(sync_models_mutex);
            snapshot = sync_models;
        }
        if (snapshot.empty()) return;

        // Build the batch buffer.
        const uint32_t count = static_cast<uint32_t>(snapshot.size());
        godot::PackedByteArray buf;
        buf.resize(8 + count * Engine::ISyncable::SYNC_PACKET_MAX);

        auto wu32 = [&](int off, uint32_t v) {
            buf[off]   =  v        & 0xFF;
            buf[off+1] = (v >>  8) & 0xFF;
            buf[off+2] = (v >> 16) & 0xFF;
            buf[off+3] = (v >> 24) & 0xFF;
        };

        wu32(0, STATE_DUMP_MAGIC);
        // [4..7] will be filled with payload_bytes after encoding.

        // Late-joiners have no delta state, so every component is sent.
        //
        // NOTE: peer-authority bodies used to be skipped here on the assumption
        // that the first _sync_client relay from the owning peer would arrive
        // "within one physics tick" and correct the position. That assumption
        // breaks the moment the body is already asleep (sync_sleeping == true)
        // when the new peer connects: a sleeping body never sends another
        // _sync_client update (see the "!moved && sync_sleeping -> continue"
        // gate in poll()), so the relay that was supposed to fix the position
        // never arrives, and the late-joiner is left with whatever _spawn_entity
        // defaulted the node to (typically world origin) forever — this is the
        // "entities half-sunk at 0,0,0 until they move" bug. The server always
        // has an up-to-date get_sync_position()/get_sync_rotation() for every
        // model (kept current via apply_sync on every relayed packet, or the
        // real spawn transform if none has arrived yet), so it's always safe to
        // include every model in this dump using its real current transform.
        int cursor = 8;
        for (auto model : snapshot) {
            godot::Vector3 pos = model->get_sync_position();
            godot::Vector3 rot = model->get_sync_rotation();
            godot::Vector3 scale = model->get_sync_scale();
            // Always zero velocity in state dump — continuous _sync_entities corrects
            // position within frames. Real velocity causes BUFFER_DELAY extrapolation error.
            godot::Vector3 vel;
            int written = Engine::ISyncable::encode_full(buf, cursor, model->get_net_id(), pos, rot, vel, scale);
            cursor += written;
        }
        buf.resize(cursor);
        wu32(4, (uint32_t)(cursor - 8)); // payload_bytes

        // Send reliable unicast to the joining peer via RPC.
        if (node) node->rpc_id(peer_id, "_sync_state", buf);

        log("sbox", fmt::format("state dump -> peer {}  ({} models, {} bytes)",
            peer_id, count, buf.size()));
    }

    void Network::_on_peer_connected(int id) {
        _apply_peer_timeout(_enet_peer_for(peer, id));
        log("sbox", fmt::format("peer connecting -> {} (authenticated)", id));

        // 0. Tell the joining peer our real sync rate. Reliable + channel 0, sent
        //    before the spawn/state-dump RPCs below on the same channel, so ENet's
        //    ordering guarantee lands it first. Fixes relayed/remote entities being
        //    interpolated as if packets arrive at the 20 Hz client-side default
        //    (see sync_interval / ISyncable::sync_config.rate) instead of the
        //    server's configured physics_tick_rate/sync_rate.
        if (node) node->rpc_id(id, "_sync_config", get_sync_config().rate,
            get_server_config().get_sync_buffer_delay_max(),
            get_server_config().get_sync_jitter_margin(),
            get_server_config().get_sync_snap_threshold());

        // 0b. Same for the FPS cap, so late-joiners start under the current limit.
        if (node) node->rpc_id(id, "_sync_fps_limit", fps_limit);

        // 1. Flush pending so newly created models are in sync_models before we iterate.
        //    (send_full_state_to_peer does this too, but we need the list for spawns first.)
        {
            std::vector<Engine::ISyncable*> incoming;
            {
                std::lock_guard<std::mutex> lock(sync_pending_mutex);
                incoming.swap(sync_pending);
            }
            if (!incoming.empty()) {
                std::lock_guard<std::mutex> lock(sync_models_mutex);
                for (auto m : incoming) register_syncable_locked(m);
            }
        }

        // 2. Send _spawn_entity for every existing model so the late-joiner
        //    creates the nodes before the transform state dump arrives.
        //    (Peer-authority bodies used to get their delta_last_* zeroed here,
        //    back when they were excluded from the state dump below — see the
        //    dump's own comment. That only reset the server's *decode* baseline,
        //    never the real source of truth (the owning peer's *encode*
        //    baseline), so it couldn't actually fix a stale late-joiner and
        //    risked corrupting the server's own tracked position if a partial
        //    delta from the owner arrived before anything forced a full packet.
        //    wake_all_syncables()/_wake_sync below fix this at the source
        //    instead, so this no longer needs to touch delta_last_* at all.)
        if (node) {
            std::lock_guard<std::mutex> lock(sync_models_mutex);
            for (auto e : sync_models) {
                // get_sync_position()/get_sync_rotation() (ISyncable's shared
                // defaults, see syncable.cpp) already dispatch to LOCAL when
                // parented and GLOBAL otherwise — this used to re-implement
                // that dispatch here (and, before that, tried computing a
                // global placement from the parent's live transform, which
                // raced against the body's own unreliable position broadcasts
                // and baked in bogus offsets for anything still moving —
                // confirmed via logging, (11.5, 3.58, -4.44) on a kicked
                // ball). None of that branching was needed: the entity's own
                // get_sync_position() already returns the right value for
                // both cases with zero risk of racing anything, since it
                // reads nothing but this entity's own current state.
                // apply_reparent_entity uses keep_global_transform=false, so
                // a parented entity's local value survives the reparent
                // untouched — already correct the moment parenting actually
                // happens.
                godot::Vector3 spawn_pos = e->get_sync_position();
                godot::Vector3 spawn_rot = e->get_sync_rotation();
                node->rpc_id(id, "_spawn_entity",
                    (int)e->get_net_id(),
                    (int)e->get_sync_type(),
                    Tool::to_godot_string(e->get_sync_name()),
                    e->get_sync_authority(),
                    spawn_pos,
                    spawn_rot);
            }
        }

        // 2.5. Send _sync_shape for every synced body that already has a collision shape,
        //      so the late-joiner's physics matches the server's simulation immediately.
        //      VehicleWheel3D children are driven by Godot locally — no shape sync needed.
        if (node) {
            std::lock_guard<std::mutex> lock(sync_models_mutex);
            for (auto e : sync_models) {
                auto godot_obj = dynamic_cast<godot::Object*>(e);
                if (!godot_obj) continue;
                auto parent_node = godot::Object::cast_to<godot::Node3D>(godot_obj);
                if (!parent_node) continue;

                // FIXED: set_shape_mesh's include_children mode parents every
                // per-mesh Collision_Shape DIRECTLY under the body (siblings of
                // the anchor), not nested under one another. The old code below
                // treated each of those siblings as its own independent "col" and
                // fired one "_sync_shape" RPC per mesh — all targeting the SAME
                // body net_id. On the client, _sync_shape/apply_shape has no way
                // to tell those calls apart (Collision_Shape isn't itself
                // net-synced), so each new call wiped out whatever the previous
                // call had just built: only the last submesh ever survived a late
                // join, and even that one went out with an identity transform
                // instead of its real per-mesh offset (see pack_mesh_entry below).
                // Fix: accumulate every mesh-derived Collision_Shape sibling on
                // this body into ONE combined "mesh_children" payload — mirroring
                // how the live "mesh_ref" broadcast already batches them — and
                // send it as a single RPC after the loop.
                // Shapes built from a model asset (set_shape_mesh) are described by a tiny reference instead of geometry
                godot::Array mesh_ref_params;
                for (int i = 0; i < parent_node->get_child_count(); i++) {
                    auto ref_col = godot::Object::cast_to<Engine::Collision_Shape>(parent_node->get_child(i));
                    if (ref_col && ref_col->mesh_ref.size() > 0) { mesh_ref_params = ref_col->mesh_ref; break; }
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
                        auto faces = cs->get_faces();
                        mesh_children_params.push_back((int)faces.size());
                        for (int fi = 0; fi < faces.size(); fi++) {
                            mesh_children_params.push_back(faces[fi].x); mesh_children_params.push_back(faces[fi].y); mesh_children_params.push_back(faces[fi].z);
                        }
                    } 
                    else {
                        auto cs = godot::Object::cast_to<godot::ConvexPolygonShape3D>(s2.ptr());
                        auto pts = cs->get_points();
                        mesh_children_params.push_back((int)pts.size());
                        for (int pi = 0; pi < pts.size(); pi++) {
                            mesh_children_params.push_back(pts[pi].x); mesh_children_params.push_back(pts[pi].y); mesh_children_params.push_back(pts[pi].z);
                        }
                    }
                };

                for (int i = 0; i < parent_node->get_child_count(); i++) {
                    auto col = godot::Object::cast_to<Engine::Collision_Shape>(parent_node->get_child(i));
                    if (!col) continue;
                    auto shape = col->get_shape();
                    if (!shape.is_valid()) continue;

                    godot::String shape_type;
                    godot::Array params;

                    if (auto s = godot::Object::cast_to<godot::BoxShape3D>(shape.ptr())) {
                        shape_type = "box";
                        auto sz = s->get_size();
                        params.push_back(sz.x); params.push_back(sz.y); params.push_back(sz.z);
                    }
                    else if (auto s = godot::Object::cast_to<godot::SphereShape3D>(shape.ptr())) {
                        shape_type = "sphere";
                        params.push_back(s->get_radius());
                    }
                    else if (auto s = godot::Object::cast_to<godot::CapsuleShape3D>(shape.ptr())) {
                        shape_type = "capsule";
                        params.push_back(s->get_radius()); params.push_back(s->get_height());
                    }
                    else if (auto s = godot::Object::cast_to<godot::CylinderShape3D>(shape.ptr())) {
                        shape_type = "cylinder";
                        params.push_back(s->get_radius()); params.push_back(s->get_height());
                    }
                    else if (auto s = godot::Object::cast_to<godot::WorldBoundaryShape3D>(shape.ptr())) {
                        shape_type = "world_boundary";
                        auto pl = s->get_plane();
                        params.push_back(pl.normal.x); params.push_back(pl.normal.y);
                        params.push_back(pl.normal.z); params.push_back(pl.d);
                    }
                    else if (auto s = godot::Object::cast_to<godot::SeparationRayShape3D>(shape.ptr())) {
                        shape_type = "separation_ray";
                        params.push_back(s->get_length());
                    }
                    else if (godot::Object::cast_to<godot::ConvexPolygonShape3D>(shape.ptr()) ||
                             godot::Object::cast_to<godot::ConcavePolygonShape3D>(shape.ptr())) {
                        // Mesh shape. Three possible layouts for `col`:
                        //   (a) single-mesh root (no include_children) — col carries
                        //       the shape directly, identity transform is correct
                        //       since there's no per-mesh body-relative offset.
                        //   (b) legacy nested include_children — per-mesh shapes are
                        //       grandchildren of col.
                        //   (c) current include_children — col is itself just ONE of
                        //       several per-mesh shapes living as a direct SIBLING
                        //       under the body, each with its own real transform
                        //       (set via set_transform(rel) when it was built) that
                        //       MUST be preserved — using identity here (the old bug)
                        //       silently discards that offset for every submesh.
                        // All three funnel into the same accumulator and go out
                        // together as one "mesh_children" RPC after this loop —
                        // never sent per-col (see the stomping bug explained above).
                        if (mesh_ref_params.size() > 0) continue; // covered by the mesh_ref sent after this loop
                        bool has_mesh_children = false;
                        for (int ci = 0; ci < col->get_child_count(); ci++) {
                            if (godot::Object::cast_to<Engine::Collision_Shape>(col->get_child(ci))) { has_mesh_children = true; break; }
                        }
                        if (has_mesh_children) {
                            for (int ci = 0; ci < col->get_child_count(); ci++) {
                                auto child_col = godot::Object::cast_to<Engine::Collision_Shape>(col->get_child(ci));
                                if (!child_col) continue;
                                auto cs = child_col->get_shape();
                                if (cs.is_valid()) pack_mesh_entry(cs, child_col->get_transform());
                            }
                        } 
                        else {
                            pack_mesh_entry(shape, col->get_transform());
                        }
                        continue; // accumulated, not sent individually
                    }
                    else continue; // unknown shape type — skip

                    node->rpc_id(id, "_sync_shape", (int)e->get_net_id(), shape_type, params);
                }

                if (mesh_ref_params.size() > 0)
                    node->rpc_id(id, "_sync_shape", (int)e->get_net_id(), godot::String("mesh_ref"), mesh_ref_params);
                else if (mesh_children_params.size() > 0)
                    node->rpc_id(id, "_sync_shape", (int)e->get_net_id(), godot::String("mesh_children"), mesh_children_params);

                // 2.5b. Send wheel spawn + config for any Vehicle_Wheel children.
                // Per-tick inputs (engine_force/brake/steering) are NOT sent —
                // they only matter on the authority peer.
                for (int wi = 0; wi < parent_node->get_child_count(); wi++) {
                    auto wheel = godot::Object::cast_to<Engine::Vehicle_Wheel>(parent_node->get_child(wi));
                    if (!wheel) continue;

                    node->rpc_id(id, "_spawn_wheel", (int)e->get_net_id(), wheel->get_wheel_id(), wheel->get_position(), wheel->get_rotation());

                    auto send_cfg = [&](const char* key, godot::Variant val) {
                        node->rpc_id(id, "_sync_wheel_config", (int)e->get_net_id(), wheel->get_wheel_id(), Tool::to_godot_string(key), val);
                    };
                    send_cfg("radius",                 wheel->get_radius());
                    send_cfg("suspension_rest_length", wheel->get_suspension_rest_length());
                    send_cfg("suspension_travel",      wheel->get_suspension_travel());
                    send_cfg("suspension_stiffness",   wheel->get_suspension_stiffness());
                    send_cfg("suspension_max_force",   wheel->get_suspension_max_force());
                    send_cfg("damping_compression",    wheel->get_damping_compression());
                    send_cfg("damping_relaxation",     wheel->get_damping_relaxation());
                    send_cfg("use_as_traction",        wheel->is_used_as_traction());
                    send_cfg("use_as_steering",        wheel->is_used_as_steering());
                    send_cfg("friction_slip",          wheel->get_friction_slip());
                    send_cfg("roll_influence",         wheel->get_roll_influence());
                }
            }
        }

        // 2.6. Replay parent relationships so late-joiners reconstruct the correct
        //      scene tree.  Only models can be server-reparented via set_parent();
        //      physics bodies are always Core children.  We check every synced model:
        //      if its Godot parent is itself an ISyncable (non-zero net_id) we send a
        //      _reparent_entity so the client mirrors that relationship before the
        //      first transform dump arrives (which uses global positions — the client
        //      must already have the right scene hierarchy for reparent to be a no-op).
        if (node) {
            std::lock_guard<std::mutex> lock(sync_models_mutex);
            for (auto e : sync_models) {
                auto model = dynamic_cast<Engine::Model*>(e);
                if (!model) continue;
                uint32_t parent_net_id = model->get_parent_net_id();
                if (parent_net_id == 0) continue;  // parented to Core, no replay needed
                node->rpc_id(id, "_reparent_entity", (int)e->get_net_id(), (int)parent_net_id);
            }
        }

        // 2.6b. Replay explicit dimensions and interiors so late-joiners see the same world
        //       state. Parents first: the client's set clears descendants' overrides.
        //       Entities without their own override on an axis inherit it, so nothing to send.
        if (node) {
            std::vector<std::pair<int, Engine::ISyncable*>> entries;
            {
                std::lock_guard<std::mutex> lock(sync_models_mutex);
                for (auto e : sync_models) {
                    auto dim_node = godot::Object::cast_to<godot::Node>(dynamic_cast<godot::Object*>(e));
                    if (!Engine::World::has_dimension(dim_node) && !Engine::World::has_interior(dim_node)) continue;
                    int depth = 0;
                    for (auto it = dim_node->get_parent(); it; it = it->get_parent()) depth++;
                    entries.emplace_back(depth, e);
                }
            }
            std::stable_sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            for (const auto& [depth, e] : entries) {
                auto dim_node = godot::Object::cast_to<godot::Node>(dynamic_cast<godot::Object*>(e));
                if (Engine::World::has_dimension(dim_node)) node->rpc_id(id, "_sync_dimension", (int)e->get_net_id(), Engine::World::get_dimension(dim_node));
                if (Engine::World::has_interior(dim_node)) node->rpc_id(id, "_sync_interior", (int)e->get_net_id(), Engine::World::get_interior(dim_node));
            }
        }

        // 2.7. Replay current animation-layer state so late-joiners see
        //      everyone's current walk/run/aim pose immediately instead of
        //      idle/T-pose until the owning peer's next animation change.
        //      Sent as an instant snap (blend_time = 0) using each layer's
        //      own current weight — including layers that have since faded
        //      back to 0 — so the late-joiner lands in exactly the same
        //      blended state as everyone else, not just "whatever was last
        //      played". Mirrors how 2.5b replays wheel config on spawn.
        if (node) {
            std::lock_guard<std::mutex> lock(sync_models_mutex);
            for (auto e : sync_models) {
                auto model = dynamic_cast<Engine::Model*>(e);
                if (!model) continue;
                for (int layer = 0; layer < model->get_animation_layer_count(); layer++) {
                    auto& state = model->anim_layers[layer];
                    if (state.current_anim.empty()) continue;
                    node->rpc_id(id, "_sync_anim_layer", (int)e->get_net_id(), layer, 0, Tool::to_godot_string(state.current_anim), state.loop, state.speed, state.weight_target, 0.0f);
                }
                // Bone filters (not part of play packet).
                for (int layer = 1; layer < model->get_animation_layer_count(); layer++) {
                    auto& state = model->anim_layers[layer];
                    if (!state.filter_enabled) continue;
                    godot::PackedStringArray bones;
                    for (const auto& b : state.filter_bones) bones.push_back(Tool::to_godot_string(b));
                    node->rpc_id(id, "_sync_anim_layer_filter", (int)e->get_net_id(), layer, true, bones);
                }
            }
        }

        // 2.8. Replay non-default component visibility/render state so late-joiners
        //      see the same hidden/detached components (e.g. a hat hiding hair,
        //      a removed clothing piece) that everyone else already sees, instead
        //      of the model's default fully-visible/fully-attached appearance.
        //      component_hidden/component_detached are both flat sets that only
        //      ever hold NON-default entries (presence = hidden/detached — see
        //      Model::set_component_visible/set_component_rendered), so this only
        //      sends the overrides that actually differ from spawn defaults.
        //      Uses the same _sync_component_visible/_sync_component_render RPCs the
        //      live broadcast path uses, so the client applies them identically
        //      (including the pending-registration defer/replay if this races the
        //      model's own _spawn_entity).
        if (node) {
            std::lock_guard<std::mutex> lock(sync_models_mutex);
            for (auto e : sync_models) {
                auto model = dynamic_cast<Engine::Model*>(e);
                if (!model) continue;
                for (const auto& name : model->get_components_hidden())
                    node->rpc_id(id, "_sync_component_visible", (int)e->get_net_id(), Tool::to_godot_string(name), false);
                for (const auto& name : model->get_components_detached())
                    node->rpc_id(id, "_sync_component_render", (int)e->get_net_id(), Tool::to_godot_string(name), false);
                for (const auto& [name, transform] : model->get_component_transforms())
                    node->rpc_id(id, "_sync_component_transform", (int)e->get_net_id(), Tool::to_godot_string(name), transform);
                for (const auto& [component, shapes] : model->get_blendshape_values())
                    for (const auto& [name, value] : shapes)
                        node->rpc_id(id, "_sync_blendshape", (int)e->get_net_id(), Tool::to_godot_string(component), Tool::to_godot_string(name), value);
            }
        }

        // 3. Send transform state dump (reliable) so all models snap to correct
        //    positions. wake_all_syncables() + _wake_sync below then force a
        //    fresh live packet from every sleeping body within one physics tick,
        //    so no follow-up dump is needed.
        send_full_state_to_peer(id);

        // 4. Wake every currently-sleeping syncable so a fresh, authoritative
        // packet goes out over the normal broadcast/relay path within one tick —
        // belt-and-braces on top of the state dump above, and the actual fix for
        // peer-authority bodies that have been asleep since before this peer
        // connected (their owner stopped sending updates, so only a fresh wake
        // gets them a real packet again). wake_all_syncables() handles our own
        // (server-authority) models directly; _wake_sync asks every other
        // connected peer to do the same for the bodies they own. The new peer
        // itself doesn't need the RPC (it has no owned models yet).
        wake_all_syncables();
        if (node) node->rpc("_wake_sync");

        // The peer already passed authentication (peer_connected only fires afterwards), so admit it now.
        // Done last so scripts see the peer only after it has been sent the full world state.
        connected_peers.insert(id);
        admitted_count = static_cast<int>(connected_peers.size());
        log("sbox", fmt::format("peer admitted <- peer {}", id));
        Manager::Sandbox::get_singleton() -> signal("peer:join", Tool::StackValue((int32_t)id));
    }

    void Network::_on_peer_disconnected(int id) {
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

        // Auto-revoke and peer:leave only apply to peers that were admitted —
        // a peer that dropped before that was never visible to Lua scripts.
        if (was_admitted) {
            {
                std::vector<Engine::ISyncable*> snapshot;
                {
                    std::lock_guard<std::mutex> lock(sync_models_mutex);
                    snapshot = sync_models;
                }
                for (auto entity : snapshot) {
                    if (entity->get_sync_authority() == id) {
                        entity->sync_authority = 1;
                        entity->sync_sleeping  = false;
                        if (node) node->rpc("_set_authority", (int)entity->get_net_id(), 1);
                        log("sbox", fmt::format("auto-revoke: net_id={} -> server (peer {} disconnected)",
                        entity->get_net_id(), id));
                    }
                }
            }
            Manager::Sandbox::get_singleton() -> signal("peer:leave", Tool::StackValue((int32_t)id));
        }
    }

    void Network::report_violation(int peer_id, const std::string& category, const std::string& reason, uint32_t net_id) {
        if (peer_id <= 0) return;
        constexpr auto window = std::chrono::seconds(1);
        int count = 0;
        {
            std::lock_guard<std::mutex> lock(violation_mutex);
            if (violation_rate.size() > 1024) violation_rate.clear(); // peers that left are erased on disconnect, this only bounds a pathological case
            auto& rate = violation_rate[{ peer_id, category, reason }];
            const auto now = std::chrono::steady_clock::now();
            ++rate.pending;
            // First one goes out immediately, the rest are counted and sent at most once per window
            if (rate.emitted && now - rate.last_emit < window) return;
            rate.emitted = true;
            rate.last_emit = now;
            count = rate.pending;
            rate.pending = 0;
        }
        log("warn", fmt::format("peer {} anticheat: {}:{} (net_id={}, x{})", peer_id, category, reason, net_id, count));
        // Always deferred to the core queue: callers sit inside RPC handlers and inside the sync loop (which holds sync_models_mutex),
        // and a script handler must not run there (it could destroy the entity being processed or take the same lock)
        Engine::Core::get_singleton() -> enqueue([peer_id, category, reason, net_id, count]() {
            Manager::Sandbox::get_singleton() -> signal("anticheat:" + category, Tool::StackValue((int32_t)peer_id), Tool::StackValue(reason), Tool::StackValue((int32_t)net_id), Tool::StackValue((int32_t)count));
        });
    }

    const std::unordered_set<int>& Network::get_connected_peers() const { return connected_peers; }
    int  Network::get_peer_count() const { return static_cast<int>(connected_peers.size()); }

    std::string Network::get_peer_serial(int peer_id) const {
        auto it = peer_serials.find(peer_id);
        return it != peer_serials.end() ? it -> second : std::string();
    }

    bool Network::is_peer_valid(int peer_id) const {
        return peer_id > 0 && connected_peers.count(peer_id) > 0;
    }

    void Network::assert_peer(int peer_id) const {
        if (!is_peer_valid(peer_id)) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, fmt::format("peer '{}' is not connected", peer_id));
    }

    void Network::disconnect_peer(int peer_id, const std::string& reason) {
        Engine::Core::get_singleton() -> execute([peer_id, reason]() { Internal::disconnect_peer(peer_id, reason); });
    }

    const Config::Server& Network::get_server_config() const { 
        return *server_config; 
    }

    std::string Network::get_server_ip() const { 
        return server_ip; 
    }
    #endif


    //--------------------//
    //   Send / Receive   //
    //--------------------//

    void Network::send(const Tool::Stack& stack, int peer_id) {
        Engine::Core::get_singleton() -> execute([stack, peer_id]() { Internal::send(stack, peer_id); });
    }

    void Network::broadcast(const Tool::Stack& stack)      { send(stack, 0); }
    void Network::send_to_server(const Tool::Stack& stack) { send(stack, 1); }

    void Network::set_fps_limit(int limit) {
        Engine::Core::get_singleton() -> execute([limit]() { Internal::set_fps_limit(limit); });
    }

    int Network::get_fps_limit() const {
        #if defined(VSDK_Client)
        // 0 means "no limit" on either side, so it only wins when both are 0;
        // otherwise the stricter (lower) of the two applies.
        return fps_limit_server <= 0 ? fps_limit_client
            : (fps_limit_client <= 0 ? fps_limit_server : std::min(fps_limit_server, fps_limit_client));
        #else
        return fps_limit;
        #endif
    }


    //----------//
    //   Poll   //
    //----------//
    //
    // Render-tick housekeeping only: reconnect state, draining the
    // pending-registration queue, and replaying anything buffered for a
    // net_id that just registered. Deliberately does NOT sample or send any
    // transform data any more — that moved to sync_tick(), driven by the
    // fixed physics tick. See sync_tick() for why.

    void Network::poll(double delta) {

        // Flush the pending registration queue — models posted via
        // enqueue_syncable_registration() from deferred add_child callbacks.
        // O(pending) not O(all children), so it scales cleanly.
        {
            std::vector<Engine::ISyncable*> incoming;
            {
                std::lock_guard<std::mutex> lock(sync_pending_mutex);
                incoming.swap(sync_pending);
            }
            if (!incoming.empty()) {
                std::lock_guard<std::mutex> lock(sync_models_mutex);
                for (auto entity : incoming) register_syncable_locked(entity);
            }

            #if defined(VSDK_Client)
            // Replay any transform syncs that arrived before these bodies registered.
            if (!incoming.empty()) {
                int my_id = get_peer_id();
                std::vector<std::pair<Engine::ISyncable*, std::tuple<godot::Vector3, godot::Vector3, godot::Vector3, godot::Vector3>>> to_apply;
                {
                    std::lock_guard<std::mutex> lock(pending_transform_mutex);
                    for (auto entity : incoming) {
                        uint32_t nid = entity->get_net_id();
                        auto it = pending_transform_syncs.find(nid);
                        if (it != pending_transform_syncs.end()) {
                            to_apply.emplace_back(entity, it->second);
                            pending_transform_syncs.erase(it);
                        }
                    }
                }
                for (size_t i = 0; i < to_apply.size(); ++i) {
                    auto entity = to_apply[i].first;
                    if (entity->get_sync_authority() == my_id) continue;
                    godot::Vector3 pos = std::get<0>(to_apply[i].second);
                    godot::Vector3 rot = std::get<1>(to_apply[i].second);
                    godot::Vector3 vel = std::get<2>(to_apply[i].second);
                    godot::Vector3 scale = std::get<3>(to_apply[i].second);
                    entity->apply_sync(pos, rot, vel, scale);
                    // apply_sync only moves the node — it never touches
                    // delta_last_*, which is this client's own decode baseline
                    // for *future* incoming packets. Without seeding it here,
                    // it stays at its zero default, and the first live delta
                    // this body sends after registering will omit any axis
                    // that hasn't changed since the sender's own baseline —
                    // decode_delta then falls back to that stale zero for the
                    // omitted axes instead of the real resting value, visibly
                    // yanking that axis toward zero until enough subsequent
                    // touches happen to cover every axis at least once. Seeding
                    // delta_last_* with the same real values we just applied
                    // means the very next partial delta decodes correctly for
                    // every axis, touched or not.
                    entity->delta_last_pos = pos;
                    entity->delta_last_rot = rot;
                    entity->delta_last_vel = vel;
                    entity->delta_last_scale = scale;
                }
            }

            // Replay any shape syncs that arrived before these bodies registered.
            if (!incoming.empty()) {
                std::vector<std::pair<uint32_t, std::pair<godot::String, godot::Array>>> to_apply;
                {
                    std::lock_guard<std::mutex> lock(pending_shape_mutex);
                    for (auto entity : incoming) {
                        uint32_t nid = entity->get_net_id();
                        auto it = pending_shape_syncs.find(nid);
                        if (it != pending_shape_syncs.end()) {
                            to_apply.emplace_back(nid, it->second);
                            pending_shape_syncs.erase(it);
                        }
                    }
                }
                for (size_t i = 0; i < to_apply.size(); ++i)
                    Engine::Network::apply_shape(to_apply[i].first, to_apply[i].second.first, to_apply[i].second.second);
            }

            // Replay any reparents that arrived before child or parent registered.
            if (!incoming.empty()) {
                std::vector<std::pair<uint32_t, uint32_t>> reparents_to_apply;
                {
                    std::lock_guard<std::mutex> lock(pending_reparent_mutex);
                    for (auto entity : incoming) {
                        uint32_t nid = entity->get_net_id();
                        // Child just registered.
                        auto it = pending_reparent_syncs.find(nid);
                        if (it != pending_reparent_syncs.end()) {
                            reparents_to_apply.emplace_back(nid, it->second);
                            pending_reparent_syncs.erase(it);
                        }
                        // Parent just registered — child was already registered.
                        for (auto it2 = pending_reparent_syncs.begin(); it2 != pending_reparent_syncs.end(); ) {
                            if (it2->second == nid) {
                                reparents_to_apply.emplace_back(it2->first, it2->second);
                                it2 = pending_reparent_syncs.erase(it2);
                            } 
                            else ++it2;
                        }
                    }
                }
                for (size_t i = 0; i < reparents_to_apply.size(); ++i)
                    Engine::Network::apply_reparent_entity(reparents_to_apply[i].first, reparents_to_apply[i].second);
            }
            #endif
        }
    }


    //--------------//
    //  Sync Tick   //
    //--------------//
    //
    // Split out of poll() — see the header comment on sync_tick() for why.
    // Short version: RigidBody3D/CharacterBody3D transforms only actually
    // change once per physics step, but poll() used to sample
    // get_sync_position() once per *rendered* frame. On any machine where
    // render fps doesn't line up 1:1 with the physics tick (i.e. basically
    // always), that meant several consecutive samples reading the exact same
    // stale transform, followed by one sample that jumped a whole physics
    // step at once — and since the outgoing "velocity" was derived from
    // (displacement / sync_interval) across THAT uneven sampling, the value
    // sent over the wire swung between ~0 and a spike instead of tracking
    // the real, smoothly-changing velocity. The client's jitter buffer and
    // extrapolation are built to smooth over real network jitter, not a
    // corrupted source signal — so it faithfully reproduced the corruption
    // as visible overshoot-then-snap-back stutter on every falling/moving
    // synced body. Calling this from Core::_physics_process instead makes
    // every sample line up with exactly one simulation step, so the
    // position/velocity actually sent is clean.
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
            // 1. Collect what has to go out this tick
            struct Update { Engine::ISyncable* model; godot::Vector3 pos, rot, vel, scale; };
            std::vector<Update> updates;
            for (auto model : snapshot) {
                if (!model->is_sync_active()) continue;
                const bool refresh = _sync_refresh_due(model->sync_refresh, step);
                if (refresh && (++model->sync_far_age >= SYNC_FAR_IDLE_PERIODS || model->get_sync_position() != model->sync_far_pos)) model->sync_far_due = true;

                // Client-synced: relay what the syncer uploaded
                if (model->get_sync_authority() != 1) {
                    model->sync_idle += step;
                    const bool stale = model->sync_idle >= SYNC_STALE_UPLOAD;
                    if (!model->sync_dirty && !(refresh && stale)) continue;
                    model->sync_dirty = false;
                    if (model->sync_received) updates.push_back({model, model->sync_last_pos, model->sync_last_rot, stale ? godot::Vector3() : model->sync_last_vel, model->sync_last_scale});
                    else updates.push_back({model, model->get_sync_position(), model->get_sync_rotation(), godot::Vector3(), model->get_sync_scale()});
                    continue;
                }

                godot::Vector3 cur_pos = model->get_sync_position();
                godot::Vector3 cur_rot = model->get_sync_rotation();
                godot::Vector3 cur_scale = model->get_sync_scale();
                bool moved = model->has_sync_moved(cur_pos, cur_rot, cur_scale);

                // One send on the sleep transition and one on wake, without waiting for the rate limit
                bool was_sleeping = model->sync_sleeping;
                if (!moved) {
                    if (model->sync_sleeping) {
                        if (refresh) updates.push_back({model, cur_pos, cur_rot, godot::Vector3(), cur_scale});
                        continue;
                    }
                    model->sync_sleeping = true;
                }
                else model->sync_sleeping = false;
                bool woke_up = was_sleeping && !model->sync_sleeping;
                model->sync_accum += step;
                if (model->sync_accum < sync_interval && !model->sync_sleeping && !woke_up) continue;

                // Velocity over the time actually elapsed since the last send
                godot::Vector3 cur_vel = (cur_pos - model->sync_last_pos) / model->sync_accum;
                model->sync_accum      = 0.0f;
                model->sync_last_pos   = cur_pos;
                model->sync_last_rot   = cur_rot;
                model->sync_last_scale = cur_scale;
                model->sync_last_vel   = cur_vel;
                updates.push_back({model, cur_pos, cur_rot, cur_vel, cur_scale});
            }
            if (updates.empty() || connected_peers.empty()) return;

            // 2. Index where each peer is (the entities it syncs) into a grid, so an update only looks at nearby peers
            const float radius = server_config ? server_config->get_sync_interest_radius() : 0.0f;
            const float cell = std::max(radius, 1.0f);
            const std::vector<int> peers(connected_peers.begin(), connected_peers.end());
            std::unordered_map<int, int> peer_index;
            for (int i = 0; i < (int)peers.size(); i++) peer_index[peers[i]] = i;

            struct Observer { int peer; godot::Vector3 pos; int dimension, interior; };
            std::unordered_map<uint64_t, std::vector<Observer>> grid;
            std::vector<bool> located(peers.size(), false);
            auto cell_of = [&](float value) { return static_cast<int>(std::floor(value / cell)); };
            // A hash collision only adds candidates: every one is still checked below
            auto cell_key = [](int dimension, int interior, int x, int z) {
                uint64_t key = (static_cast<uint64_t>(dimension) << 16) ^ static_cast<uint64_t>(interior);
                key = key * 0x9E3779B97F4A7C15ull + static_cast<uint32_t>(x);
                return key * 0x9E3779B97F4A7C15ull + static_cast<uint32_t>(z);
            };
            if (radius > 0.0f) {
                for (auto model : snapshot) {
                    auto owner = peer_index.find(model->get_sync_authority());
                    if (owner == peer_index.end() || !model->is_sync_active()) continue;
                    auto body = model->get_sync_node();
                    if (!body) continue;
                    const godot::Vector3 pos = body->get_global_position();
                    const int dimension = Engine::World::get_dimension(body), interior = Engine::World::get_interior(body);
                    grid[cell_key(dimension, interior, cell_of(pos.x), cell_of(pos.z))].push_back({owner->second, pos, dimension, interior});
                    located[owner->second] = true;
                }
            }
            // Peers with no known position (nothing to sync yet, or filtering is off) receive everything
            std::vector<int> everywhere;
            for (int i = 0; i < (int)peers.size(); i++) if (!located[i]) everywhere.push_back(i);

            // 3. Encode each update once and append it to the batch of every peer that needs it
            constexpr int entry_size = Engine::ISyncable::SYNC_PACKET_MAX;
            std::vector<std::vector<uint8_t>> batches(peers.size());
            std::vector<size_t> added(peers.size(), 0); // last update appended per peer (index + 1), prevents duplicates
            godot::PackedByteArray entry;
            entry.resize(entry_size);
            for (size_t u = 0; u < updates.size(); u++) {
                const Update& update = updates[u];
                // A short entry means a non-finite value, which receivers would reject anyway
                if (Engine::ISyncable::encode_full(entry, 0, update.model->get_net_id(), update.pos, update.rot, update.vel, update.scale) != entry_size) continue;
                const uint8_t* bytes = entry.ptr();
                const int owner = update.model->get_sync_authority();
                auto append = [&](int i) {
                    if (added[i] == u + 1 || peers[i] == owner) return; // a syncer is never sent its own entity
                    added[i] = u + 1;
                    batches[i].insert(batches[i].end(), bytes, bytes + entry_size);
                };
                for (int i : everywhere) append(i);
                if (grid.empty()) continue;
                if (update.model->sync_far_due) {
                    update.model->sync_far_due = false;
                    update.model->sync_far_age = 0;
                    update.model->sync_far_pos = update.model->get_sync_position();
                    for (int i = 0; i < (int)peers.size(); i++) append(i);
                    continue;
                }

                auto body = update.model->get_sync_node();
                if (!body) continue;
                const godot::Vector3 pos = body->get_global_position();
                const int dimension = Engine::World::get_dimension(body), interior = Engine::World::get_interior(body);
                const int cx = cell_of(pos.x), cz = cell_of(pos.z);
                for (int x = cx - 1; x <= cx + 1; x++) {
                    for (int z = cz - 1; z <= cz + 1; z++) {
                        auto found = grid.find(cell_key(dimension, interior, x, z));
                        if (found == grid.end()) continue;
                        for (const Observer& observer : found->second) {
                            if (observer.dimension == dimension && observer.interior == interior && observer.pos.distance_squared_to(pos) <= radius * radius) append(observer.peer);
                        }
                    }
                }
            }

            // 4. Send, split into packets small enough to avoid fragmentation
            constexpr int packet_bytes = SYNC_ENTRIES_PER_PACKET * entry_size;
            for (int i = 0; i < (int)peers.size(); i++) {
                for (int from = 0; from < (int)batches[i].size(); from += packet_bytes) {
                    const int size = std::min(packet_bytes, (int)batches[i].size() - from);
                    godot::PackedByteArray packet;
                    packet.resize(8 + size);
                    uint8_t* out = packet.ptrw();
                    for (int b = 0; b < 4; b++) {
                        out[b]     = (STATE_DUMP_MAGIC >> (8 * b)) & 0xFF;
                        out[4 + b] = (static_cast<uint32_t>(size) >> (8 * b)) & 0xFF;
                    }
                    memcpy(out + 8, batches[i].data() + from, size);
                    node->rpc_id(peers[i], "_sync_entities", packet);
                }
            }
        }
        #else
        {
            int my_id = get_peer_id();
            constexpr int entry_size = Engine::ISyncable::SYNC_PACKET_MAX;
            // Client batch: [sender u32][VSST magic u32][payload_bytes u32][entries]
            auto wu32 = [&](int off, uint32_t v) {
                sync_batch_buf[off]   =  v        & 0xFF;
                sync_batch_buf[off+1] = (v >>  8) & 0xFF;
                sync_batch_buf[off+2] = (v >> 16) & 0xFF;
                sync_batch_buf[off+3] = (v >> 24) & 0xFF;
            };
            int cursor = 12;
            auto flush = [&]() {
                if (cursor == 12) return;
                sync_batch_buf.resize(cursor);
                wu32(0, (uint32_t)my_id);
                wu32(4, STATE_DUMP_MAGIC);
                wu32(8, (uint32_t)(cursor - 12));
                node->rpc_id(1, "_sync_client", sync_batch_buf);
                cursor = 12;
            };

            for (auto model : snapshot) {
                if (!model->is_sync_active()) continue;
                if (model->get_sync_authority() != my_id) continue;
                const bool refresh = _sync_refresh_due(model->sync_refresh, step);
                godot::Vector3 cur_pos = model->get_sync_position();
                godot::Vector3 cur_rot = model->get_sync_rotation();
                godot::Vector3 cur_scale = model->get_sync_scale();
                bool moved = model->has_sync_moved(cur_pos, cur_rot, cur_scale);
                bool was_sleeping = model->sync_sleeping;
                bool keepalive = false;
                if (!moved) {
                    if (model->sync_sleeping) {
                        if (!refresh) continue;
                        keepalive = true;
                    }
                    model->sync_sleeping = true;
                }
                else model->sync_sleeping = false;
                godot::Vector3 cur_vel;
                if (!keepalive) {
                    bool woke_up = was_sleeping && !model->sync_sleeping;
                    model->sync_accum += step;
                    if (model->sync_accum < sync_interval && !model->sync_sleeping && !woke_up) continue;
                    cur_vel = (cur_pos - model->sync_last_pos) / model->sync_accum;
                }
                model->sync_accum      = 0.0f;
                model->sync_last_pos   = cur_pos;
                model->sync_last_rot   = cur_rot;
                model->sync_last_scale = cur_scale;
                model->sync_last_vel   = cur_vel;
                sync_batch_buf.resize(cursor + entry_size);
                cursor += Engine::ISyncable::encode_full(sync_batch_buf, cursor, model->get_net_id(), cur_pos, cur_rot, cur_vel, cur_scale);
                if (cursor >= 12 + SYNC_ENTRIES_PER_PACKET * entry_size) flush();
            }
            flush();
        }
        #endif
    }
}
