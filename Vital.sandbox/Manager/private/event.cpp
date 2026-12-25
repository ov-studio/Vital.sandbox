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


/////////////
// Events //
/////////////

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
    });


    // Network //
    #if defined(VSDK_Client)
    Vital::Tool::Event::bind("network:connect:success", [](Vital::Tool::Stack) {
        Vital::Engine::Model::on_connected();
        #if defined(VSDK_Client)
        Vital::Engine::Core::get_singleton() -> get_environment();
        #endif
        if (Vital::Manager::Discord::has_singleton()) Vital::Manager::Discord::get_singleton() -> enter_server();
    });

    Vital::Tool::Event::bind("network:server:disconnect", [](Vital::Tool::Stack) {
        Vital::Engine::Core::get_singleton() -> reset();
        if (Vital::Manager::Discord::has_singleton()) Vital::Manager::Discord::get_singleton() -> leave_server();
    });

    Vital::Tool::Event::bind("network:disconnect", [](Vital::Tool::Stack) {
        Vital::Engine::Core::get_singleton() -> reset();
        if (Vital::Manager::Discord::has_singleton()) Vital::Manager::Discord::get_singleton() -> leave_server();
    });
    #endif


    // Sandbox //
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
                Vital::Tool::LocalServer::publish(server_config.get_network_port(), server_config.get_http_port());
            #endif
        }

        #if defined(VSDK_Client)
        Vital::Manager::Discord::get_singleton() -> process();
        #endif
        Vital::Manager::Network::get_singleton() -> poll();
    });
}
