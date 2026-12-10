/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Manager: masterlist.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Masterlist Manager
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#if !defined(VSDK_Client)
#include <Vital.sandbox/Engine/public/core.h>
#include <Vital.sandbox/Manager/public/network.h>
#include <Vital.sandbox/Manager/public/kit.h>
#include <Vital.sandbox/Manager/public/masterlist.h>
#include <Vital.sandbox/Tool/http.h>


/////////////////////////////////
// Vital: Manager: Masterlist //
/////////////////////////////////

namespace Vital::Manager {
    // Helpers //
    bool Masterlist::send_heartbeat() {
        if (!server_config) return false;
        auto nm = Manager::Network::get_singleton();
        rapidjson::Document document;
        document.SetObject();
        auto& alloc = document.GetAllocator();
        server_config -> write_public_info(document, alloc);
        document.AddMember(rapidjson::StringRef("token"), rapidjson::Value(server_config -> get_masterlist_token().c_str(), alloc), alloc);
        document.AddMember(rapidjson::StringRef("ip"), rapidjson::Value(nm -> get_server_ip().c_str(), alloc), alloc);
        document.AddMember(rapidjson::StringRef("players"), rapidjson::Value(nm -> get_peer_count()), alloc);

        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        document.Accept(writer);
        try {
            rapidjson::Document reply;
            reply.Parse(Tool::HTTP::post(fmt::format("{}/heartbeat", server_config -> get_masterlist_url()), buffer.GetString(), {}, 15).c_str());
            if (!reply.HasParseError() && reply.IsObject() && reply.HasMember("ignoredTags") && reply["ignoredTags"].IsArray() && !reply["ignoredTags"].Empty()) {
                std::string ignored;
                for (const auto& tag : reply["ignoredTags"].GetArray()) {
                    if (tag.IsString()) ignored += (ignored.empty() ? "" : ", ") + std::string(tag.GetString());
                }
                log("warn", fmt::format("unknown server tags ignored — {} (valid tags: https://vital-sandbox.com/docs/server/config#server)", ignored));
            }
        }
        catch (const std::exception& e) {
            if (std::string(e.what()).find("409") != std::string::npos) {
                log("warn", "masterlist token already in use by another running server — not listing this server (each server needs its own token)");
                halt();
                return false;
            }
            log("warn", fmt::format("heartbeat failed — {}", e.what()));
        }
        catch (...) { log("warn", "heartbeat failed — unknown error"); }
        return true;
    }

    void Masterlist::send_offline() const {
        if (!server_config) return;
        rapidjson::Document document;
        document.SetObject();
        auto& alloc = document.GetAllocator();
        auto nm = Manager::Network::get_singleton();
        document.AddMember(rapidjson::StringRef("token"), rapidjson::Value(server_config -> get_masterlist_token().c_str(), alloc), alloc);
        document.AddMember(rapidjson::StringRef("ip"), rapidjson::Value(nm -> get_server_ip().c_str(), alloc), alloc);
        document.AddMember(rapidjson::StringRef("port"), rapidjson::Value(server_config -> get_network_port()), alloc);
        
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        document.Accept(writer);
        try { Tool::HTTP::del(fmt::format("{}/heartbeat", server_config -> get_masterlist_url()), buffer.GetString(), {}, 10); }
        catch (const std::exception& e) { log("warn", fmt::format("deregister failed — {}", e.what())); }
    }

    void Masterlist::halt() {
        if (heartbeat_timer) {
            heartbeat_timer -> stop();
            heartbeat_timer = nullptr;
        }
        {
            std::lock_guard<std::mutex> lock(debounce_mutex);
            if (debounce_timer) {
                debounce_timer -> stop();
                debounce_timer = nullptr;
            }
        }
        state = false;
        server_config = nullptr;
    }


    // Managers //
    void Masterlist::start(const Config::Server& config) {
        if (state) return;
        if (!config.get_masterlist_enabled()) return;
        if (config.get_masterlist_token().empty()) {
            log("warn", "masterlist enabled but token missing in config.yaml — skipping");
            return;
        }

        server_config = &config;
        state = true;
        if (!send_heartbeat()) return;
        auto interval = Manager::Kit::get_singleton() -> get_json_value("config/masterlist", "interval").as<int32_t>();
        if (interval <= 0) interval = 300 * 1000;
        heartbeat_timer = Tool::Timer::create([this](Tool::Timer*, int) {
            Engine::Core::get_singleton() -> execute([this]() { send_heartbeat(); });
        }, interval, 0);
        log("sbox", fmt::format("reporting to masterlist every {}s", interval / 1000));
    }

    void Masterlist::stop() {
        if (!state) return;
        if (heartbeat_timer) {
            heartbeat_timer -> stop();
            heartbeat_timer = nullptr;
        }
        {
            std::lock_guard<std::mutex> lock(debounce_mutex);
            if (debounce_timer) {
                debounce_timer -> stop();
                debounce_timer = nullptr;
            }
        }
        send_offline();
        state = false;
        server_config = nullptr;
    }

    void Masterlist::teardown() {
        stop();
    }

    void Masterlist::refresh() {
        if (!state) return;
        std::lock_guard<std::mutex> lock(debounce_mutex);
        if (debounce_timer) return;

        auto interval = Manager::Kit::get_singleton() -> get_json_value("config/masterlist", "debounce").as<int32_t>();
        if (interval <= 0) interval = 5 * 1000;
        debounce_timer = Tool::Timer::create([this](Tool::Timer*, int) {
            Engine::Core::get_singleton() -> execute([this]() {
                send_heartbeat();
                std::lock_guard<std::mutex> inner_lock(debounce_mutex);
                debounce_timer = nullptr;
            });
        }, interval, 1);
    }


    // Checkers //
    bool Masterlist::is_active() const {
        return state;
    }
}
#endif