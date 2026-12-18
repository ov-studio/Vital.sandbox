/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: API: core: display.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Display APIs
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#if defined(VSDK_Client)
#include <Vital.sandbox/Manager/public/sandbox.h>
#include <Vital.sandbox/Engine/public/display.h>


//////////////////////////
// Vital: API: Display //
//////////////////////////

namespace Vital::Sandbox::API {
    struct Display : vm_module {
        inline static const std::vector<std::string> base_scope = {"core", "display"};
        using base_class = Vital::Engine::Display;

        struct Instance : vm_instance<Instance> {
            using Owner = Display;
            bool last_frame = false;

            godot::Ref<godot::ViewportTexture> get_texture() const {
                return base_class::get_singleton() -> get_texture();
            }
        };
        inline static vm_registry<Instance> registry;

        static void bind(Machine* vm) {
            vm_module::register_type<Display>(vm);

            API::bind(vm, base_scope, "get_resolution", [](auto vm, auto& id) -> int {
                vm -> push_value(base_class::get_singleton() -> get_resolution());
                return 1;
            });

            API::bind(vm, base_scope, "get_adapter_name", [](auto vm, auto& id) -> int {
                vm -> push_value(Tool::to_std_string(godot::RenderingServer::get_singleton() -> get_video_adapter_name()));
                return 1;
            });

            API::bind(vm, base_scope, "get_rendering_driver", [](auto vm, auto& id) -> int {
                vm -> push_value(Tool::to_std_string(godot::RenderingServer::get_singleton() -> get_current_rendering_driver_name()));
                return 1;
            });
            
            API::bind(vm, base_scope, "get_texture", [](auto vm, auto& id) -> int {
                vm_args(vm, id, "(last_frame = false)")
                    .optional(1, &Machine::is_bool);

                auto last_frame = vm -> is_bool(1) ? vm -> get_bool(1) : false;
                std::shared_ptr<Instance> instance;
                {
                    std::lock_guard<std::mutex> lock(registry.mutex);
                    for (auto& [key, value] : registry.buffer) {
                        if (value && value -> is_alive() && value -> last_frame == last_frame) {
                            instance = value;
                            break;
                        }
                    }
                }
                if (!instance) Instance::make(vm, true) -> last_frame = last_frame;
                else instance -> push_self(vm);
                return 1;
            });
            
            API::bind(vm, base_scope, "get_lod_threshold", [](auto vm, auto& id) -> int {
                vm -> push_value(base_class::get_singleton() -> get_lod_threshold());
                return 1;
            });

            API::bind(vm, base_scope, "set_lod_threshold", [](auto vm, auto& id) -> int {
                vm_args(vm, id, "(threshold)")
                    .require(1, &Machine::is_number);

                auto threshold = vm -> get_float(1);
                base_class::get_singleton() -> set_lod_threshold(threshold);
                vm -> push_value(true);
                return 1;
            });

            API::bind(vm, base_scope, "screenshot", [](auto vm, auto& id) -> int {
                vm_args(vm, id, "(path)")
                    .require(1, &Machine::is_string);

                auto path = vm -> get_string(1);
                base_class::get_singleton() -> screenshot(API::File::get_base(vm, path, true), path);
                vm -> push_value(true);
                return 1;
            });
        }

        static void clean(const std::string& env) {
            Instance::collect_env(env);
        }
    };
}
#else
namespace Vital::Sandbox::API {
    struct Display : vm_module {};
}
#endif