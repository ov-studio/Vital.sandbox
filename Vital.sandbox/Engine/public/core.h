/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: core.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Core Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Vital/sandbox.h>
#include <Vital.sandbox/Engine/public/entity.h>
#if defined(VSDK_Client)
// TODO: Move to pch.h
#include <godot_cpp/classes/compositor.hpp>
#endif


//////////////////////////
// Vital: Engine: Core //
//////////////////////////

#if !defined(VSDK_Client)
namespace Vital::Config { 
    class Server; 
}
#endif

namespace Vital::Engine {
    class Core : public godot::Node, public Tool::Base<Core> {
        GDCLASS(Core, godot::Node)
        friend class Tool::Base<Core>;
        protected:
            #if defined(VSDK_Client)
            inline static godot::WorldEnvironment* environment = nullptr;
            #endif

            std::mutex mutex;
            std::thread kit_thread;
            std::atomic<bool> kit_ready { false };
            std::atomic<bool> kit_abort { false };
            std::vector<std::function<void()>> work_queue;
            #if defined(VSDK_Client)
            godot::CanvasLayer* window_frame = nullptr;
            bool window_frame_enabled = false;
            bool window_frame_revealed = false;
            Tool::HTTP::Server http_server;
            #else
            std::unique_ptr<Config::Server> server_config;
            #endif
        public:
            static constexpr const char* Name = "Core.engine";
        private:
            // Instantiators //
            Core() = default;
            ~Core() override = default;

            static void _bind_methods() {
                godot::ClassDB::bind_method(godot::D_METHOD("drain"), &Core::drain);
                godot::ClassDB::bind_method(godot::D_METHOD("shutdown"), &Core::shutdown);
                #if defined(VSDK_Benchmark)
                ADD_SIGNAL(godot::MethodInfo("native_event", godot::PropertyInfo(godot::Variant::STRING, "name"), godot::PropertyInfo(godot::Variant::DICTIONARY, "payload")));
                #endif
            };
        public:
            // Hooks //
            void _ready() override;
            void _exit_tree() override;
            void _notification(int what);
            void _process(double delta) override;
            void _physics_process(double delta) override;
            #if defined(VSDK_Client)
            void _unhandled_input(godot::Ref<godot::InputEvent> event);
            #endif


            // Singleton //
            static Core* get_singleton();
            static void free_singleton();


            // Managers //
            #if defined(VSDK_Client)
            void reveal_window_frame();
            void update_window_frame();
            static void free_environment();
            static void reset_environment();
            #endif
            void execute(std::function<void()> exec);
            void enqueue(std::function<void()> exec);
            void execute_when_ready(godot::Node3D* node, godot::Node* target, std::function<void(godot::Node3D*, godot::Node*)> exec);
            #if defined(VSDK_Benchmark)
            void emit_native(const std::string& name, const Tool::Stack& payload);
            #endif
            void drain();
            void reset();
            void teardown();
            void shutdown();


            // Checkers //
            bool is_ready();
            #if defined(VSDK_Client)
            bool is_sandbox_ui_ready();
            bool is_input_blocked();
            #endif


            // Getters //
            static godot::SceneTree* get_scene_tree();
            static godot::Window* get_scene_root();
            #if defined(VSDK_Client)
            static godot::DisplayServer* get_display_server();
            static godot::RenderingServer* get_rendering_server();
            static godot::AudioServer* get_audio_server();
            static godot::Ref<godot::Environment> get_environment();
            static godot::Ref<godot::Sky> get_sky();
            static godot::Ref<godot::Compositor> get_compositor();
            std::string get_http_url(const std::string& path = "") const;
            #else
            Config::Server& get_server_config();
            #endif


            // Setters //
            #if defined(VSDK_Client)
            void set_window_frame(bool enabled);
            #endif
    };
}
