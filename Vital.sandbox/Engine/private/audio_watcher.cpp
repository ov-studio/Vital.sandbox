/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: audio_watcher.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 02/11/2026
     Desc: Audio Watcher Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#if defined(VSDK_Client)
#include <Vital.sandbox/Engine/public/audio_watcher.h>


///////////////////////////////////
// Vital: Engine: Audio_Watcher //
///////////////////////////////////

namespace Vital::Engine {
    // Helpers //
    void Audio_Watcher::notify(const std::string& type) {
        if (type == "start") was_playing = true;
        else if (type == "finish") {
            if (!was_playing) notify("start");
            was_playing = false;
        }
        auto it = handlers.find(type);
        if (it == handlers.end() || !it -> second) return;
        it -> second();
    }


    // Hooks //
    void Audio_Watcher::_process(double) {
        const bool playing = playing_resolver && playing_resolver();
        if (playing && !was_playing) notify("start");
        was_playing = playing;
    }


    // Managers //
    Audio_Watcher* Audio_Watcher::create(godot::Node* player, std::function<bool()> playing_resolver) {
        auto watcher = memnew(Audio_Watcher);
        watcher -> playing_resolver = std::move(playing_resolver);
        watcher -> set_process(true);
        player -> connect("finished", godot::Callable(watcher, "_on_finished"));
        player -> add_child(watcher);
        return watcher;
    }

    void Audio_Watcher::destroy() {
        handlers.clear();
        playing_resolver = nullptr;
    }


    // Setters //
    void Audio_Watcher::set_handler(const std::string& type, std::function<void()> handler) {
        handlers[type] = std::move(handler);
    }

    void Audio_Watcher::reset_handler(const std::string& type) {
        handlers.erase(type);
    }


    // Events //
    void Audio_Watcher::on_finished() {
        notify("finish");
    }
}
#endif
