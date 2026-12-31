/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Vital: entrypoint.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: SDK Entrypoint
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Vital/entrypoint.h>


////////////////
// SDK Hooks //
////////////////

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
        Vital::Manager::Vault::free_singleton();
        #endif
        Vital::Engine::Console::free_singleton();
        Vital::Manager::Sandbox::free_singleton();
        Vital::Manager::Resource::free_singleton();
        Vital::Manager::Kit::free_singleton();
    });


    // Sandbox //
    Vital::Tool::Event::bind("sandbox:process", [](Vital::Tool::Stack arguments) {
        #if !defined(VSDK_Client)
        static bool hosted = false;
        if (!hosted) {
            hosted = true;
            auto& server_config = Vital::Engine::Core::get_singleton() -> get_server_config();
            server_config.load();
            Vital::Manager::Network::get_singleton() -> host(server_config);
        }
        #endif

        #if defined(VSDK_Client)
        Vital::Manager::Discord::get_singleton() -> process();
        #endif
        Vital::Manager::Network::get_singleton() -> poll();
    });
}
