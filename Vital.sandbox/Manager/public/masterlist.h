/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Manager: masterlist.h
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
#include <Vital.sandbox/Config/server.h>
#include <Vital.sandbox/Engine/public/core.h>


/////////////////////////////////
// Vital: Manager: Masterlist //
/////////////////////////////////

namespace Vital::Manager {
    class Masterlist : public godot::Node, public Tool::Base<Masterlist> {
        friend class Tool::Base<Masterlist>;
        
        public:
            static constexpr const char* Name = "Masterlist.manager";
        private:
            // Members //
            const Config::Server* server_config = nullptr;
            bool state = false;
            Tool::Timer* heartbeat_timer = nullptr;
            Tool::Timer* debounce_timer = nullptr;
            std::mutex debounce_mutex;


            // Instantiators //
            Masterlist() = default;
            ~Masterlist() = default;


            // Helpers //
            bool send_heartbeat();
            void send_offline() const;
            void halt();
        public:
            // Managers //
            void start(const Config::Server& config);
            void stop();
            void teardown();
            void refresh();


            // Checkers //
            bool is_active() const;
    };
}
#endif