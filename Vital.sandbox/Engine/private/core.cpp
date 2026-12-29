/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: core.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Core Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Vital/config.h>
#include <Vital.sandbox/Engine/public/core.h>
#include <Vital.sandbox/Engine/public/console.h>
#include <Vital.sandbox/Engine/public/splash.h>
#include <Vital.sandbox/Engine/public/mainmenu.h>
#include <Vital.sandbox/Engine/public/webview.h>
#include <Vital.sandbox/Engine/public/model.h>
#include <Vital.sandbox/Engine/public/world.h>
#include <Vital.sandbox/Manager/public/kit.h>
#include <Vital.sandbox/Manager/public/asset.h>
#include <Vital.sandbox/Manager/public/sandbox.h>
#include <Vital.sandbox/Manager/public/resource.h>
#include <Vital.sandbox/Manager/public/masterlist.h>
#include <Vital.sandbox/Manager/public/update.h>
#include <Vital.sandbox/Manager/public/network.h>


//////////////////////////
// Vital: Engine: Core //
//////////////////////////

namespace Vital::Engine {
    // Hooks //
    void Core::_ready() {
        singleton = singleton ? singleton : this;
        set_process(false);
        set_physics_process(false);
        set_process_unhandled_input(false);
        if (!Tool::is_runtime()) return;

        kit_abort.store(false);
        Tool::Event::emit("core:preready");
        log("sbox", "bootstrapping Vital.kit...");
        Manager::Kit::get_singleton();
        kit_thread = std::thread([this]() {
            const bool kit_ok = Manager::Kit::get_singleton() -> ensure();
            if (!kit_abort.load() && !kit_ok) {
                log("error", "Vital.kit unavailable — download/verification failed and no usable cache, not starting");
                return;
            }
            if (!kit_abort.load()) {
                enqueue([this]() {
                    log("sbox", "Vital.kit ready");
                    #if defined(VSDK_Client)
                    http_server.set_bind_address("127.0.0.1");
                    http_server.set_label(Name);
                    http_server.add_mount("/cache", Tool::get_directory("cache"));
                    http_server.add_mount("/resources", Tool::get_directory("resources"));
                    http_server.set_filter([](const std::string& path) { return path.rfind("/resources", 0) != 0 || Manager::Asset::get_singleton() -> is_served_path(path); });
                    http_server.start(true);
                    #endif
                    kit_ready.store(true);
                    Tool::Event::emit("kit:ready");
                    Tool::Event::emit("core:ready");
                    #if !defined(VSDK_Client)
                    Manager::Update::watch();
                    #endif
                    set_process(true);
                    set_physics_process(true);
                    #if defined(VSDK_Client)
                    set_process_unhandled_input(true);
                    #endif
                });
                call_deferred("drain");
            }
        });
    }

    void Core::_exit_tree() {
        kit_abort.store(true);
        kit_ready.store(false);
        if (kit_thread.joinable()) kit_thread.join();
        {
            std::lock_guard<std::mutex> lock(mutex);
            work_queue.clear();
        }
        if (!is_ready()) return;
        teardown();
        Tool::Event::emit("core:free");
    }

    void Core::_notification(int what) {
        if (what == NOTIFICATION_CHILD_ORDER_CHANGED) Engine::World::dirty = true;
    }

    void Core::_process(double delta) {
        if (!is_ready()) return;
        Manager::Sandbox::get_singleton() -> drain();
        Manager::Sandbox::get_singleton() -> process(delta);
        Engine::World::refresh();
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!work_queue.empty()) call_deferred("drain");
        }
    }

    void Core::_physics_process(double delta) {
        if (!is_ready()) return;
        Manager::Sandbox::get_singleton() -> physics_process(delta);
        Manager::Network::get_singleton() -> sync_tick(delta);
    }

    #if defined(VSDK_Client)
    void Core::_unhandled_input(godot::Ref<godot::InputEvent> event) {
        if (!is_ready()) return;
        Manager::Sandbox::get_singleton() -> input(event);
    }
    #endif


    // Singleton //
    Core* Core::get_singleton() {
        return singleton;
    }

    void Core::free_singleton() {
        if (!singleton) return;
        singleton -> get_scene_tree() -> quit(0);
    }


    // Managers //
    #if defined(VSDK_Client)
    void Core::reveal_window_frame() {
        window_frame_revealed = true;
        update_window_frame();
    }

    void Core::update_window_frame() {
        enqueue([this]() {
            const bool visible = window_frame_enabled && window_frame_revealed;
            if (!window_frame) {
                if (!visible) return;
                auto channel = [&](int index) -> float { return Manager::Kit::get_singleton() -> get_json_value("config/theme", "accent", index).as<int32_t>() / 255.0f; };
                const godot::Color color(channel(0), channel(1), channel(2), 1.0f);
                const float thickness = static_cast<float>(Manager::Kit::get_singleton() -> get_json_value("config/theme", "frame", "thickness").as<int32_t>());

                window_frame = memnew(godot::CanvasLayer);
                window_frame -> set_layer(127);
                add_child(window_frame);
                auto add_edge = [&](godot::Control::LayoutPreset preset, godot::Side side, float offset) {
                    auto edge = memnew(godot::ColorRect);
                    edge -> set_color(color);
                    edge -> set_mouse_filter(godot::Control::MOUSE_FILTER_IGNORE);
                    window_frame -> add_child(edge);
                    edge -> set_anchors_and_offsets_preset(preset);
                    edge -> set_offset(side, offset);
                };
                add_edge(godot::Control::PRESET_TOP_WIDE,    godot::SIDE_BOTTOM,  thickness);
                add_edge(godot::Control::PRESET_BOTTOM_WIDE, godot::SIDE_TOP,    -thickness);
                add_edge(godot::Control::PRESET_LEFT_WIDE,   godot::SIDE_RIGHT,   thickness);
                add_edge(godot::Control::PRESET_RIGHT_WIDE,  godot::SIDE_LEFT,   -thickness);
            }
            window_frame -> set_visible(visible);
        });
    }

    void Core::free_environment() {
        if (!environment) return;
        environment -> queue_free();
        environment = nullptr;
        Tool::Event::emit("environment:free");
    }
    #endif

    void Core::execute(std::function<void()> exec) {
        if (Tool::is_main_thread()) exec();
        else enqueue(std::move(exec));
    }

    void Core::enqueue(std::function<void()> exec) {
        std::lock_guard<std::mutex> lock(mutex);
        work_queue.push_back(std::move(exec));
    }

    void Core::execute_when_ready(godot::Node3D* node, godot::Node* target, std::function<void(godot::Node3D*, godot::Node*)> exec) {
        if (!node) return;
        if (node -> is_inside_tree() && (!target || target -> is_inside_tree())) {
            exec(node, target);
            return;
        }
        
        godot::ObjectID node_id = godot::ObjectID(node -> get_instance_id());
        godot::ObjectID target_id = target ? godot::ObjectID(target -> get_instance_id()) : godot::ObjectID();
        enqueue([node_id, target_id, exec]() {
            auto __node = godot::Object::cast_to<godot::Node3D>(godot::ObjectDB::get_instance(node_id));
            if (!__node) return;
            godot::Node* __target = target_id.is_valid() ? godot::Object::cast_to<godot::Node>(godot::ObjectDB::get_instance(target_id)) : nullptr;
            if (target_id.is_valid() && !__target) return;
            Engine::Core::get_singleton() -> execute_when_ready(__node, __target, exec);
        });
    }

    #if defined(VSDK_Benchmark)
    void Core::emit_native(const std::string& name, const Tool::Stack& payload) {
        execute([this, name, payload]() {
            emit_signal("native_event", Tool::to_godot_string(name), payload.to_dict());
        });
    }
    #endif

    void Core::drain() {
        std::vector<std::function<void()>> local;
        {
            std::lock_guard<std::mutex> lock(mutex);
            local.swap(work_queue);
        }
        for (auto& exec : local) exec();
    }

    void Core::reset() {
        log("sbox", "resetting session...");
        Manager::Resource::get_singleton() -> stop_all();
        #if defined(VSDK_Client)
        Manager::Network::get_singleton() -> reset();
        free_environment();
        #endif
        Engine::World::reset();
        enqueue([]() {
            Manager::Sandbox::free_singleton();
            Tool::Event::emit("core:reset");
        });
    }

    void Core::teardown() {
        log("sbox", "tearing down...");
        #if defined(VSDK_Client)
        static bool covered = false;
        if (!covered) {
            covered = true;
            godot::RenderingServer::get_singleton() -> set_default_clear_color(godot::Color(0, 0, 0, 1));
            auto cover = memnew(godot::ColorRect);
            cover -> set_color(godot::Color(0, 0, 0, 1));
            cover -> set_as_top_level(true);
            cover -> set_z_index(godot::RenderingServer::CANVAS_ITEM_Z_MAX);
            add_child(cover);
            cover -> set_anchors_and_offsets_preset(godot::Control::PRESET_FULL_RECT);
            godot::RenderingServer::get_singleton() -> force_draw();
        }
        #endif
        Engine::Console::get_singleton() -> teardown();
        reset();
        #if !defined(VSDK_Client)
        Manager::Masterlist::free_singleton();
        Manager::Update::halt();
        #endif
        Manager::Network::free_singleton();
        Manager::Asset::free_singleton();
        Tool::Event::emit("core:teardown");
    }

    void Core::shutdown() {
        log("sbox", "shutting down...");
        enqueue([this]() {
            teardown();
            log("sbox", "shutdown complete");
            std::this_thread::sleep_for(std::chrono::milliseconds(2500));
            free_singleton();
        });
    }


    // Checkers //
    bool Core::is_ready() {
        return Tool::is_runtime() && kit_ready.load();
    }

    #if defined(VSDK_Client)
    bool Core::is_sandbox_ui_ready() {
        static const std::vector<std::function<bool()>> checks = {
            [] { return Engine::Console::has_singleton()   && Engine::Console::get_singleton() -> is_ready();   },
            [] { return Engine::Splash::has_singleton()    && Engine::Splash::get_singleton() -> is_ready();    },
            [] { return Engine::Main_Menu::has_singleton() && Engine::Main_Menu::get_singleton() -> is_ready(); }
        };
        return std::any_of(checks.begin(), checks.end(), [](auto& check) { return check(); });
    }

    bool Core::is_input_blocked() {
        static const std::vector<std::function<bool()>> checks = {
            [] { return Engine::Console::has_singleton()      && Engine::Console::get_singleton() -> is_visible();   },
            [] { return Engine::Splash::has_singleton()       && Engine::Splash::get_singleton() -> is_visible();    },
            [] { return Engine::Main_Menu::has_singleton()    && Engine::Main_Menu::get_singleton() -> is_visible(); },
            [] { return Engine::Webview::has_input_blocked();                                                        }
        };
        return std::any_of(checks.begin(), checks.end(), [](auto& check) { return check(); });
    }
    #endif


    // Getters //
    godot::SceneTree* Core::get_scene_tree() {
        return godot::Object::cast_to<godot::SceneTree>(godot::Engine::get_singleton() -> get_main_loop());
    }

    godot::Window* Core::get_scene_root() {
        return get_scene_tree() -> get_root();
    }

    #if defined(VSDK_Client)
    godot::DisplayServer* Core::get_display_server() {
        return godot::DisplayServer::get_singleton();
    }

    godot::RenderingServer* Core::get_rendering_server() {
        return godot::RenderingServer::get_singleton();
    }

    godot::AudioServer* Core::get_audio_server() {
        return godot::AudioServer::get_singleton();
    }

    godot::Ref<godot::Environment> Core::get_environment() {
        if (!environment) {
            environment = memnew(godot::WorldEnvironment);
            get_singleton() -> enqueue([]() {
                get_singleton() -> add_child(environment);
            });
            godot::Ref<godot::Environment> env;
            env.instantiate();
            environment -> set_environment(env);
            get_sky();
            Tool::Event::emit("environment:ready");
        }
        return environment -> get_environment();
    }

    godot::Ref<godot::Sky> Core::get_sky() {
        auto environment = get_environment();
        godot::Ref<godot::Sky> sky = environment -> get_sky();
        if (!sky.is_valid()) {
            sky.instantiate();
            environment -> set_sky(sky);
        }
        return sky;
    }

    godot::Ref<godot::Compositor> Core::get_compositor() {
        get_environment();
        godot::Ref<godot::Compositor> compositor = environment -> get_compositor();
        if (!compositor.is_valid()) {
            compositor.instantiate();
            environment -> set_compositor(compositor);
        }
        return compositor;
    }

    std::string Core::get_http_url(const std::string& path) const {
        return http_server.get_url(path);
    }
    #else
    Config::Server& Core::get_server_config() {
        if (!server_config) server_config = std::make_unique<Config::Server>();
        return *server_config;
    }
    #endif


    // Setters //
    #if defined(VSDK_Client)
    void Core::set_window_frame(bool enabled) {
        window_frame_enabled = enabled;
        update_window_frame();
    }
    #endif
}
