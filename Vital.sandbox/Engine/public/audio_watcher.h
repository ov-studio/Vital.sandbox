/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: audio_watcher.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 02/11/2026
     Desc: Audio Watcher Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#if defined(VSDK_Client)
#include <Vital.sandbox/Engine/public/core.h>


///////////////////////////////////
// Vital: Engine: Audio_Watcher //
///////////////////////////////////

namespace Vital::Engine {
    class Audio_Watcher : public godot::Node {
        GDCLASS(Audio_Watcher, godot::Node)

        public:
            inline static const std::vector<std::string> signal_registry = {
                "start",
                "finish"
            };
        private:
            // Members //
            std::function<bool()> playing_resolver;
            std::unordered_map<std::string, std::function<void()>> handlers;
            bool was_playing = false;

        
            // Instantiators //
            Audio_Watcher() = default;
            ~Audio_Watcher() override = default;
            
            static void _bind_methods() {
                godot::ClassDB::bind_method(godot::D_METHOD("on_finished"), &Audio_Watcher::on_finished);
            }
        public:
            // Hooks //
            void _process(double delta) override;


            // Managers //
            static Audio_Watcher* create(godot::Node* player, std::function<bool()> playing_resolver);
            void destroy();


            // Setters //
            void set_handler(const std::string& type, std::function<void()> handler);
            void reset_handler(const std::string& type);


            // Misc //
            void signal(const std::string& type);


            // Events //
            void on_finished();
    };
}
#endif
