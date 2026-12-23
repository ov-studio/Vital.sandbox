/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: API: utility: promise.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Promise APIs
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Manager/public/sandbox.h>


//////////////////////////
// Vital: API: Promise //
//////////////////////////

namespace Vital::Sandbox::API {
    struct Promise : vm_module {
        inline static const std::vector<std::string> base_scope = {"util", "promise"};

        enum class State {
            Pending,
            Resolved,
            Rejected
        };

        struct Instance : vm_instance<Instance> {
            using Owner = Promise;
            State state { State::Pending };
            std::vector<int> waiting;
            bool resolved = false;
            int values = 0;

            void clean() {
                auto instance = shared_from_this();
                if ((instance -> state == State::Pending) && (instance -> vm)) settle(instance, State::Rejected, instance -> vm, 0, 0);
                if (!instance -> erase()) return;
                instance -> waiting.clear();
                instance -> release();
            }
        };
        inline static vm_registry<Instance> registry;

        static bool is_pending(const std::shared_ptr<Instance> instance) {
            return Instance::find_unlocked(instance) && (instance -> state == State::Pending);
        }

        static int push_values(const std::shared_ptr<Instance> instance, Machine* dst) {
            if (!Instance::find_unlocked(instance) || !instance -> vm || instance -> values == 0) return 0;
            auto state = dst -> get_state();
            for (int i = 1; i <= instance -> values; ++i) {
                int ref = instance -> get_reference(instance -> value_reference(i));
                lua_rawgeti(state, LUA_REGISTRYINDEX, ref);
            }
            return instance -> values;
        }

        static void settle(const std::shared_ptr<Instance> instance, State result_state, Machine* vm, int args_start, int args_count) {
            if (!is_pending(instance) || !vm) return;
            instance -> state = result_state;
            instance -> resolved = (result_state == State::Resolved);
            instance -> values = args_count;
            if (instance -> vm != vm) {
                int root_base = instance -> vm -> get_count() + 1;
                for (int i = 0; i < args_count; ++i) vm -> push(args_start + i);
                vm -> move(instance -> vm, args_count);
                for (int i = 0; i < args_count; ++i) instance -> set_reference(instance -> value_reference(i + 1), root_base + i);
                instance -> vm -> pop(args_count);
            }
            else {
                for (int i = 0; i < args_count; ++i) instance -> set_reference(instance -> value_reference(i + 1), args_start + i);
            }
            vm -> pop(args_count);

            auto waiting = instance -> waiting;
            instance -> waiting.clear();
            bool resolved = instance -> resolved;
            for (int tid : waiting) {
                Tool::Event::emit("promise:settle", Tool::Stack({
                    Tool::Stack_Value(tid),
                    Tool::Stack_Value(resolved),
                    Tool::Stack_Value(instance)
                }));
            }
        }

        template<typename Push>
        static void settle_later_with(int promise_id, State state, Push push, std::function<void()> before = nullptr) {
            Machine::enqueue([promise_id, state, push, before]() {
                if (before) before();
                auto promise = Instance::find(promise_id);
                if (!is_pending(promise)) return;
                auto vm = promise -> vm;
                push(vm);
                settle(promise, state, vm, vm -> get_count(), 1);
            });
        }

        template<typename T>
        static void settle_later(int promise_id, State state, T value, std::function<void()> before = nullptr) {
            settle_later_with(promise_id, state, [value](Machine* vm) {
                vm -> push_value(value);
            }, before);
        }

        template<typename Work, typename Push>
        static void run_async_with(int promise_id, Work work, Push push, std::function<void()> before = nullptr) {
            Tool::Thread::create([promise_id, work, push, before](Tool::Thread*) {
                try {
                    auto result = work();
                    settle_later_with(promise_id, State::Resolved, [result, push](Machine* vm) {
                        push(vm, result);
                    }, before);
                }
                catch (const std::exception& error) {
                    settle_later(promise_id, State::Rejected, std::string(error.what()), before);
                }
            }) -> detach();
        }

        template<typename Work>
        static void run_async(int promise_id, Work work, std::function<void()> before = nullptr) {
            run_async_with(promise_id, work, [](Machine* vm, const auto& value) {
                vm -> push_value(value);
            }, before);
        }
    
        static std::shared_ptr<Instance> make(Machine* vm, bool push_to_stack = false) {
            return Instance::make(vm, push_to_stack);
        }

        static void bind(Machine* vm) {
            vm_module::register_type<Promise>(vm);

            API::bind(vm, base_scope, "create", [](auto vm, auto& id) -> int {
                Promise::make(vm, true);
                return 1;
            });
        }

        static void methods(Machine* vm) {
            vm_module::bind_method<Instance>(vm, "is_pending", [](auto vm, auto self, auto& id) -> int {
                vm -> push_value(is_pending(self));
                return 1;
            });

            vm_module::bind_method<Instance>(vm, "resolve", [](auto vm, auto self, auto& id) -> int {
                if (!is_pending(self)) vm -> push_value(false);
                else {
                    settle(self, State::Resolved, vm, 2, vm -> get_count() - 1);
                    vm -> push_value(true);
                }
                return 1;
            });

            vm_module::bind_method<Instance>(vm, "reject", [](auto vm, auto self, auto& id) -> int {
                if (!is_pending(self)) vm -> push_value(false);
                else {
                    settle(self, State::Rejected, vm, 2, vm -> get_count() - 1);
                    vm -> push_value(true);
                }
                return 1;
            });
        }

        static void clean(const std::string& env) {
            Instance::collect_env(env);
        }
    };
}