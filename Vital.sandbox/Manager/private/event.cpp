/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Boostrap: event.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Event Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

// TODO: Remove later
#pragma once
#include <Vital.sandbox/Vital/entrypoint.h>
#include <Vital.sandbox/API/core/model.h>


/////////////
// Events //
/////////////

#if !defined(VSDK_Client)
#include <Vital.sandbox/Manager/public/masterlist.h>
#endif

void setup() {
    #if defined(VSDK_Client)
    Vital::Tool::Event::bind("network:connect", [](Vital::Tool::Stack) {
        Vital::Tool::log("sbox", Vital::Manager::Network::Name, "connecting...");
    });
    Vital::Tool::Event::bind("network:connect:fail", [](Vital::Tool::Stack) {
        Vital::Tool::log("sbox", Vital::Manager::Network::Name, "failed to connect");
    });
    Vital::Tool::Event::bind("network:disconnect", [](Vital::Tool::Stack) {
        Vital::Tool::log("sbox", Vital::Manager::Network::Name, "disconnected cleanly");
    });
    #else
    Vital::Tool::Event::bind("network:host", [](Vital::Tool::Stack) {
        Vital::Manager::Masterlist::get_singleton() -> start(Vital::Engine::Core::get_singleton() -> get_server_config());
    });
    Vital::Tool::Event::bind("peer:join", [](Vital::Tool::Stack arguments) {
        Vital::Tool::log("sbox", Vital::Manager::Network::Name, fmt::format("peer {} joined", arguments.array[0].as<int32_t>()));
        Vital::Manager::Masterlist::get_singleton() -> refresh();
    });
    Vital::Tool::Event::bind("peer:leave", [](Vital::Tool::Stack arguments) {
        Vital::Tool::log("sbox", Vital::Manager::Network::Name, fmt::format("peer {} left", arguments.array[0].as<int32_t>()));
        Vital::Manager::Masterlist::get_singleton() -> refresh();
    });
    Vital::Tool::Event::bind("network:close", [](Vital::Tool::Stack) {
        Vital::Tool::log("sbox", Vital::Manager::Network::Name, "server closed");
        Vital::Manager::Masterlist::get_singleton() -> stop();
    });
    #endif
}

void vsdk_initialize() {
    // Core //
    Vital::Tool::Event::bind("core:preready", [](Vital::Tool::Stack arguments) {
        #if defined(VSDK_Client)
        Vital::Engine::Splash::get_singleton();
        Vital::Engine::Main_Menu::get_singleton();
        #endif
        Vital::Engine::Console::get_singleton();
    });

    Vital::Tool::Event::bind("core:ready", [](Vital::Tool::Stack arguments) {
        #if defined(VSDK_Client)
        Vital::Engine::Canvas::get_singleton();
        Vital::Engine::Display::get_singleton();
        Vital::Engine::Monitor::get_singleton();
        Vital::Manager::Discord::get_singleton();
        #endif
        Vital::Manager::Asset::get_singleton();
        Vital::Manager::Resource::get_singleton();
        setup();
    });

    Vital::Tool::Event::bind("core:free", [](Vital::Tool::Stack arguments) {
        #if defined(VSDK_Client)
        Vital::Engine::Splash::free_singleton();
        Vital::Engine::Main_Menu::free_singleton();
        Vital::Engine::Canvas::free_singleton();
        Vital::Engine::Display::free_singleton();
        Vital::Engine::Bind::free_singleton();
        Vital::Engine::Monitor::free_singleton();
        Vital::Manager::Discord::free_singleton();
        #endif
        Vital::Engine::Console::free_singleton();
        Vital::Manager::Sandbox::free_singleton();
        Vital::Manager::Resource::free_singleton();
        Vital::Manager::Kit::free_singleton();
        // Network/Masterlist/Asset teardown now lives in Core::teardown() itself
        // (Engine/private/core.cpp), which runs *before* this "core:free" event
        // even fires — see the comment there for why it moved.
    });


    // Network //
    #if defined(VSDK_Client)
    Vital::Tool::Event::bind("network:connect:success", [](Vital::Tool::Stack) {
        Vital::Tool::log("sbox", Vital::Manager::Network::Name, fmt::format("connected (peer {})", Vital::Manager::Network::get_singleton() -> get_peer_id()));
        Vital::Engine::Model::on_connected();
        #if defined(VSDK_Client)
        Vital::Engine::Core::get_singleton() -> get_environment();
        #endif
        if (Vital::Manager::Discord::has_singleton()) Vital::Manager::Discord::get_singleton() -> enter_server();
    });

    Vital::Tool::Event::bind("network:server:disconnect", [](Vital::Tool::Stack) {
        Vital::Tool::log("sbox", Vital::Manager::Network::Name, "lost connection to server");
        Vital::Engine::Core::get_singleton() -> reset();
        if (Vital::Manager::Discord::has_singleton()) Vital::Manager::Discord::get_singleton() -> leave_server();
    });

    // Same full reset for a *manual* disconnect (leaving to a main menu /
    // connecting to a different server) — previously nothing at all handled
    // this event, so leaving on purpose skipped every bit of cleanup that a
    // server-initiated drop got.
    Vital::Tool::Event::bind("network:disconnect", [](Vital::Tool::Stack) {
        Vital::Tool::log("sbox", Vital::Manager::Network::Name, "disconnected from server");
        Vital::Engine::Core::get_singleton() -> reset();
        if (Vital::Manager::Discord::has_singleton()) Vital::Manager::Discord::get_singleton() -> leave_server();
    });
    #endif


    // Process //
    Vital::Tool::Event::bind("sandbox:process", [](Vital::Tool::Stack arguments) {
        static bool network_initialized = false;
        if (!network_initialized) {
            network_initialized = true;
            #if !defined(VSDK_Client)
                auto& server_config = Vital::Engine::Core::get_singleton() -> get_server_config();
                server_config.load();
                Vital::Manager::Network::get_singleton() -> host(server_config);
                if (!Vital::Manager::Network::get_singleton() -> is_connected()) return;
                Vital::Manager::Asset::get_singleton() -> set_http_port(server_config.get_http_port());
                Vital::Manager::Asset::get_singleton() -> start_http_server();
                // Announce to clients on this machine (main menu lists these), whatever ports the config picked
                Vital::Tool::LocalServer::publish(server_config.get_network_port(), server_config.get_http_port());
            #endif
        }

        #if defined(VSDK_Client)
        Vital::Manager::Discord::get_singleton() -> process();
        #endif
        Vital::Manager::Network::get_singleton() -> poll();
    });
}
