/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: webview.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Webview Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#if defined(VSDK_Client)
#include <Vital.sandbox/Engine/public/webview.h>
#include <Vital.sandbox/Manager/public/kit.h>


/////////////////////////////
// Vital: Engine: Webview //
/////////////////////////////

namespace Vital::Engine {
    // Instantiators //
    Webview::Webview(const Options& options) {
        godot::Object* object = godot::ClassDB::instantiate("WebView");
        if (!object) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, "webview plugin missing");
        else webview = godot::Object::cast_to<godot::Control>(object);
        this -> options = options;
        buffer.push_back(this);
        webview -> set("window_z_index", options.z_index);
        webview -> set("full_window_size", options.fullscreen);
        webview -> set("transparent", options.transparent);
        webview -> set("overlay", options.overlay);
        webview -> set("incognito", options.incognito);
        webview -> set("autoplay", options.autoplay);
        webview -> set("zoom_hotkeys", options.zoomable);
        webview -> set("focused_when_created", false);
        Engine::Canvas::get_singleton() -> add_child(webview);
        webview -> connect("page_load_started", godot::Callable(this, "on_preload"));
        webview -> connect("page_load_finished", godot::Callable(this, "on_load"));
        webview -> connect("resized", godot::Callable(this, "on_resize"));
        webview -> connect("ipc_message", godot::Callable(this, "on_message"));
        set_visible(false);
        set_devtools_visible(false);
    }

    Webview::~Webview() {
        if (!webview) return;
        pause_input_forwarder();
        if (key_forwarder == this) key_forwarder = nullptr;
        buffer.erase(std::remove(buffer.begin(), buffer.end(), this), buffer.end());
        update_input_forwarder();
        update_key_forwarder();
        webview -> queue_free();
        webview = nullptr;
    }


    // Helpers //
    std::string Webview::fetch_bind_list() {
        rapidjson::Document document;
        document.SetArray();
        auto& alloc = document.GetAllocator();
        if (auto kit = Manager::Kit::get_singleton()) {
            for (const char* config : { "config/console", "config/mainmenu", "config/screenshot" }) {
                const auto bind = kit -> get_json_value(config, "bind");
                if (bind.is<std::string>()) document.PushBack(rapidjson::Value(bind.as<std::string>().c_str(), alloc), alloc);
            }
        }
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        document.Accept(writer);
        return buffer.GetString();
    }

    void Webview::pause_input_forwarder() {
        if (input_forwarder != this) return;
        eval("window.vsdk_forward_input = false;");
        input_forwarder = nullptr;
        if (!has_visible_system()) webview -> call_deferred("focus_parent");
    }

    void Webview::sync_bind_forwarding() {
        eval(fmt::format("window.vsdk_forward_binds = {};", binds_forwarded ? fetch_bind_list() : std::string("null")));
    }

    bool Webview::has_visible_system() {
        return key_forwarder && key_forwarder -> is_system() && key_forwarder -> is_visible();
    }

    Webview* Webview::select_input_forwarder() {
        std::vector<Webview*> candidates;
        for (Webview* instance : buffer) {
            if (instance -> options.overlay) continue;
            if (!instance -> options.forward_input) continue;
            if (!instance -> is_visible()) continue;
            candidates.push_back(instance);
        }
        if (candidates.empty()) return nullptr;

        std::vector<Webview*> fullscreen_candidates;
        for (Webview* instance : candidates) {
            if (instance -> is_fullscreen()) fullscreen_candidates.push_back(instance);
        }

        std::vector<Webview*> pool;
        if (!fullscreen_candidates.empty()) pool = fullscreen_candidates;
        else {
            float best_area = -1.0f;
            for (Webview* instance : candidates) {
                godot::Vector2 size = instance -> get_size();
                float area = size.x * size.y;
                if (area > best_area) {
                    best_area = area;
                    pool.clear();
                    pool.push_back(instance);
                }
                else if (area == best_area) pool.push_back(instance);
            }
        }
        static std::mt19937 rng{std::random_device{}()};
        std::uniform_int_distribution<size_t> dist(0, pool.size() - 1);
        return pool[dist(rng)];
    }

    void Webview::update_input_forwarder() {
        if (input_forwarder != nullptr) return;
        auto fallback = select_input_forwarder();
        if (fallback) fallback -> set_focussed(true);
    }

    void Webview::update_bind_forwarding() {
        for (Webview* instance : buffer) {
            const bool state = !instance -> is_system() && !instance -> options.overlay && !instance -> options.forward_input && !instance -> is_fullscreen() && instance -> is_visible();
            if (state == instance -> binds_forwarded) continue;
            instance -> binds_forwarded = state;
            instance -> sync_bind_forwarding();
        }
    }

    void Webview::update_key_forwarder() {
        update_bind_forwarding();
        Webview* best = nullptr;
        for (Webview* instance : buffer) {
            if (instance -> options.overlay || !instance -> is_visible()) continue;
            if (!instance -> is_system() && (instance -> options.forward_input || !instance -> is_fullscreen())) continue;
            const bool beats = !best || (instance -> is_system() && !best -> is_system()) || (instance -> is_system() == best -> is_system() && instance -> get_z_index() >= best -> get_z_index());
            if (beats) best = instance;
        }
        for (Webview* instance : buffer) {
            const bool state = !instance -> options.overlay && instance -> is_visible() && (instance == best || instance -> is_system());
            if (state == instance -> keys_forwarded) continue;
            instance -> keys_forwarded = state;
            instance -> eval(fmt::format("window.vsdk_forward_keys = {};", state ? "true" : "false"));
        }
        if (best == key_forwarder) return;
        key_forwarder = best;
        if (!best) return;
        best -> webview -> call_deferred("focus");
    }


    // Managers //
    Webview* Webview::create(const Options& options) {
        return memnew(Webview(options));
    }

    void Webview::destroy() {
        memdelete(this);
    }


    // Checkers //
    bool Webview::is_visible() {
        return webview -> is_visible();
    }

    bool Webview::is_fullscreen() {
        return webview -> get("full_window_size");
    }

    bool Webview::is_transparent() {
        return webview -> get("transparent");
    }

    bool Webview::is_overlay() {
        return options.overlay;
    }

    bool Webview::is_incognito() {
        return webview -> get("incognito");
    }

    bool Webview::is_autoplay() {
        return webview -> get("autoplay");
    }

    bool Webview::is_zoomable() {
        return webview -> get("zoom_hotkeys");
    }

    bool Webview::is_forward_input() {
        return options.forward_input;
    }

    bool Webview::is_devtools_visible() {
        return webview -> call("is_devtools_open");
    }

    bool Webview::is_system() {
        return get_z_index() > system_z_floor;
    }

    bool Webview::has_input_blocked() {
        for (Webview* instance : buffer) {
            if (!instance -> options.overlay && instance -> input_blocked && instance -> is_visible()) return true;
        }
        return false;
    }


    // Getters //
    Webview* Webview::get_key_forwarder() {
        return key_forwarder;
    }

    godot::Vector2 Webview::get_position() {
        return webview -> get_global_position();
    }

    godot::Vector2 Webview::get_size() {
        return webview -> get_size();
    }

    int Webview::get_z_index() {
        return webview -> get("window_z_index");
    }


    // Setters //
    void Webview::set_visible(bool state) {
        if (!state) input_blocked = false;
        webview -> set_visible(state);
        eval(fmt::format("window.dispatchEvent(new CustomEvent('webview:visible', {{ detail: {{ visible: {} }} }}));", state ? "true" : "false"));
        if (state) update_input_forwarder();
        else {
            if (input_forwarder == this) {
                pause_input_forwarder();
                update_input_forwarder();
            }
            else if (!has_visible_system()) webview -> call_deferred("focus_parent");
        }
        update_key_forwarder();
        if (!state && key_forwarder && key_forwarder != this && key_forwarder -> is_system() && key_forwarder -> is_visible()) key_forwarder -> webview -> call_deferred("focus");
    }

    void Webview::set_focussed(bool state) {
        if (options.overlay) return;
        if (!state) input_blocked = false;
        if (state) {
            if (!is_visible()) return;
            if (!is_system() && has_visible_system() && key_forwarder != this) key_forwarder -> webview -> call_deferred("focus");
            else {
                input_blocked = !options.forward_input;
                webview -> call_deferred("focus");
            }
            if (!options.forward_input) return;
            if (input_forwarder == this) return;
            if (input_forwarder) input_forwarder -> pause_input_forwarder();
            input_forwarder = this;
            eval("window.vsdk_forward_input = true;");
        }
        else {
            if (input_forwarder == this) {
                pause_input_forwarder();
                update_input_forwarder();
            }
            else if (!has_visible_system()) webview -> call_deferred("focus_parent");
        }
    }

    void Webview::set_position(const godot::Vector2& position) {
        webview -> set_global_position(position);
    }

    void Webview::set_size(const godot::Vector2& size) {
        webview -> set_size(size);
    }

    void Webview::set_z_index(int value) {
        webview -> set("window_z_index", value);
        const bool was_input_blocked = input_blocked;
        set_focussed(true);
        input_blocked = was_input_blocked;
        update_key_forwarder();
    }

    void Webview::set_devtools_visible(bool state) {
        if (state) webview -> call_deferred("open_devtools");
        else webview -> call_deferred("close_devtools");
    }

    void Webview::set_handler(const std::string& type, std::function<void(Payload)> handler) {
        handlers[type] = std::move(handler);
    }

    void Webview::reset_handler(const std::string& type) {
        handlers.erase(type);
    }


    // Misc //
    void Webview::load_url(const std::string& url) {
        webview -> call_deferred("load_url", Tool::to_godot_string(url));
    }

    void Webview::load_html(const std::string& raw) {
        webview -> call_deferred("load_html", Tool::to_godot_string(raw));
    }

    void Webview::clear_history() {
        webview -> call_deferred("clear_all_browsing_data");
    }

    void Webview::reload() {
        webview -> call_deferred("reload");
    }

    void Webview::zoom(float value) {
        webview -> call_deferred("zoom", value);
    }

    void Webview::eval(const std::string& input) {
        webview -> call_deferred("eval", Tool::to_godot_string(input));
    }

    void Webview::emit(const std::string& input) {
        webview -> call_deferred("post_message", Tool::to_godot_string(input));
    }

    void Webview::emit(const rapidjson::Document& document) {
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        document.Accept(writer);
        emit(std::string(buffer.GetString()));
    }

    void Webview::signal(const std::string& type, Payload payload) {
        auto it = handlers.find(type);
        if (it == handlers.end()) return;
        it -> second(payload);
    }

    std::string Webview::parse_action(const godot::String& message, rapidjson::Document& document) {
        document.Parse(Tool::to_std_string(message).c_str());
        if (document.HasParseError() || !document.IsObject() || !document.HasMember("action") || !document["action"].IsString()) return "";
        return document["action"].GetString();
    }


    // Events //
    void Webview::on_preload(godot::String url) {
        if (is_fullscreen()) eval("window.vsdk_fullscreen = true;");
        std::ostringstream js;
        js << "(function() {";
        for (const auto& [src, content] : Manager::Kit::get_singleton() -> get_module("js")) js << content << "\n";
        js << "})();";
        eval(js.str());
        if (input_forwarder == this) eval("window.vsdk_forward_input = true;");
        if (keys_forwarded) eval("window.vsdk_forward_keys = true;");
        if (binds_forwarded) sync_bind_forwarding();
        signal("preload", Tool::to_std_string(url));
    }

    void Webview::on_load(godot::String url) {
        signal("load", Tool::to_std_string(url));
    }

    void Webview::on_resize() {
        update_input_forwarder();
        signal("resize");
    }

    void Webview::on_message(godot::String message) {
        signal("message", Tool::to_std_string(message));
    }
}
#endif
