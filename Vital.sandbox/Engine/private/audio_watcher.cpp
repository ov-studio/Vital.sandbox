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

// TODO: Improve
namespace Vital::Engine {
    // Helpers //
    void Audio_Watcher::notify_start() {
        was_playing = true;
        if (start_handler) start_handler();
    }

    void Audio_Watcher::notify_finish() {
        if (!was_playing) notify_start();
        was_playing = false;
        if (finish_handler) finish_handler();
    }


    // Hooks //
    void Audio_Watcher::_process(double) {
        const bool playing = playing_resolver && playing_resolver();
        if (playing && !was_playing) notify_start();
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
        start_handler = nullptr;
        finish_handler = nullptr;
        playing_resolver = nullptr;
    }


    // Setters //
    void Audio_Watcher::set_start_handler(std::function<void()> handler) {
        start_handler = std::move(handler);
    }

    void Audio_Watcher::set_finish_handler(std::function<void()> handler) {
        finish_handler = std::move(handler);
    }


    // Events //
    void Audio_Watcher::on_finished() {
        notify_finish();
    }
}
#endif
