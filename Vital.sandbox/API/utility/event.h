/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: API: utility: event.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Event APIs
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Manager/public/sandbox.h>
#include <Vital.sandbox/Manager/public/network.h>
#include <Vital.sandbox/Manager/public/resource.h>
#include <Vital.sandbox/Engine/public/core.h>
#include <Vital.sandbox/API/utility/promise.h>
#include <Vital.sandbox/API/utility/thread.h>


////////////////////////
// Vital: API: Event //
////////////////////////

namespace Vital::Sandbox::API {
    struct Event : vm_module {
        inline static const std::vector<std::string> base_scope = {"util", "event"};
        inline static constexpr bool pre_cleanup = false;

        struct Handler {
            std::string env;
            int exec_ref = LUA_NOREF;
            bool async = false;
            int subscription_limit = 0;
            int subscription_count = 0;
            int priority = 0;
            bool remote = false;
        };

        enum class Fire_Mode {
            Emit,
            EmitCallback
        };

        struct Emit_Options {
            bool remote = false;
            int peer_id = 0;
            int args_start = 2;
            bool collect_all = false;
        };

        struct Agg_State {
            int total;
            std::atomic<int> done { 0 };
            std::vector<std::vector<Tool::Stack_Value>> results;
            std::weak_ptr<API::Promise::Instance> agg_promise;
            Machine* vm;
        };

        struct Pending_Remote {
            std::shared_ptr<API::Promise::Instance> promise;
            std::chrono::steady_clock::time_point created;
            int peer = 0;
        };

        using Reply_Callback = std::function<void(Machine*, const Tool::Stack&)>;
        inline static constexpr int remote_timeout_ms = 30000;
        inline static constexpr int remote_sweep_interval_ms = 5000;
        inline static int dispatch_depth = 0;
        inline static std::mutex mutex;
        inline static std::unordered_map<std::string, std::vector<Handler>> buffer;
        inline static std::unordered_map<uint32_t, Pending_Remote> pending_remote;
        inline static std::atomic<uint32_t> serial_counter { 0 };
        inline static std::unordered_map<int, Reply_Callback> reply_callbacks;
        inline static std::unordered_map<std::string, std::vector<Tool::Stack>> pending_resource_remote;

        static void read_config(Machine* vm, int idx, Handler& handler) {
            if ((vm -> get_count() < idx) || !vm -> is_table(idx)) return;
            vm -> table_get_value("async", idx); handler.async = vm -> get_bool(-1); vm -> pop(1);
            vm -> table_get_value("subscription_limit", idx);
            if (vm -> is_number(-1)) handler.subscription_limit = std::max(1, vm -> get_int(-1));
            vm -> pop(1);
            vm -> table_get_value("priority", idx);
            if (vm -> is_number(-1)) handler.priority = vm -> get_int(-1);
            vm -> pop(1);
            vm -> table_get_value("remote", idx); handler.remote = vm -> get_bool(-1); vm -> pop(1);
        }

        static void insert_ordered(std::vector<Handler>& handlers, Handler handler) {
            auto pos = std::find_if(handlers.begin(), handlers.end(), [&](const Handler& other) { return other.priority < handler.priority; });
            handlers.insert(pos, std::move(handler));
        }

        static std::vector<Handler> get_handlers(const std::string& name) {
            std::lock_guard lock(mutex);
            auto it = buffer.find(name);
            return it != buffer.end() ? it -> second : std::vector<Handler>();
        }

        static Emit_Options read_emit_options(Machine* vm) {
            Emit_Options opts;
            if (vm -> get_count() >= 2 && vm -> is_table(2)) {
                vm -> table_get_value("remote", 2);
                if (!vm -> is_nil(-1)) opts.remote = vm -> get_bool(-1);
                vm -> pop(1);
                vm -> table_get_value("collect_all", 2);
                if (!vm -> is_nil(-1)) opts.collect_all = vm -> get_bool(-1);
                vm -> pop(1);
                #if !defined(VSDK_Client)
                vm -> table_get_value("peer", 2);
                if (vm -> is_number(-1)) opts.peer_id = vm -> get_int(-1);
                vm -> pop(1);
                #endif
                opts.args_start = 3;
            }
            return opts;
        }

        #if !defined(VSDK_Client)
        static void verify_peer(const std::string& caller, int peer_id, bool required) {
            if (peer_id <= 0) {
                if (required) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, fmt::format("`options.peer` is required for remote {} on server", caller));
                return;
            }
            Manager::Network::get_singleton() -> assert_peer(peer_id);
        }
        #endif

        static void push_promise(Machine* vm, std::shared_ptr<API::Promise::Instance> promise) {
            vm -> get_raw_reference(promise -> get_reference(promise -> self_reference()));
        }

        static void push_array(Machine* vm, const std::vector<Tool::Stack_Value>& array) {
            vm -> create_table();
            const int table = vm -> get_count();
            for (int i = 0; i < static_cast<int>(array.size()); ++i) {
                vm -> push_value(array[i]);
                vm -> set_table_field(i + 1, table);
            }
        }

        static int store_stack_args(Machine* vm, const std::vector<Tool::Stack_Value>& array) {
            const int top = vm -> get_count();
            push_array(vm, array);
            const int args_ref = vm -> set_raw_reference(-1);
            vm -> pop(vm -> get_count() - top);
            return args_ref;
        }

        static std::vector<Tool::Stack_Value> collect_values(Machine* vm, const std::shared_ptr<API::Promise::Instance>& promise) {
            std::vector<Tool::Stack_Value> values;
            for (int i = 1; i <= promise -> values; ++i) {
                vm -> get_raw_reference(promise -> get_reference(promise -> value_reference(i)));
                std::unordered_set<const void*> visited;
                values.emplace_back(vm -> collect_value(vm -> get_count(), visited));
                vm -> pop(1);
            }
            return values;
        }

        static void send_packet(const Tool::Stack& payload, int peer_id = 0) {
            #if defined(VSDK_Client)
                Manager::Network::get_singleton() -> send_to_server(payload);
            #else
                if (peer_id > 0) Manager::Network::get_singleton() -> send(payload, peer_id);
                else Manager::Network::get_singleton() -> broadcast(payload);
            #endif
        }

        static bool get_sender(const Tool::Stack& payload, int& sender) {
            auto ptr = payload.get("sender");
            if (!ptr || !ptr -> is<int32_t>()) return false;
            sender = ptr -> as<int32_t>();
            return true;
        }

        static bool to_serial(double value, uint32_t& serial) {
            if (!(value >= 1.0 && value <= 4294967295.0)) return false;
            serial = static_cast<uint32_t>(value);
            return true;
        }

        static void send_reply(uint32_t serial, int reply_peer, const std::vector<Tool::Stack_Value>* results = nullptr, bool failed = false) {
            #if !defined(VSDK_Client)
            if (reply_peer <= 0) return;
            #endif
            Tool::Stack reply;
            reply.object["__reply_serial"] = Tool::Stack_Value(static_cast<double>(serial));
            if (failed) reply.object["__reply_error"] = Tool::Stack_Value(true);
            if (results) for (auto& v : *results) reply.array.push_back(v);
            send_packet(reply, reply_peer);
        }

        static std::shared_ptr<API::Promise::Instance> send_remote_emit(Machine* vm, const std::string& name, Tool::Stack payload, int peer_id, bool wants_callback, bool collect_all = false) {
            payload.object["__event"] = Tool::Stack_Value(name);
            payload.object["__source_resource"] = Tool::Stack_Value(Manager::Resource::get_resource_from_vm(vm));
            std::shared_ptr<API::Promise::Instance> promise;
            if (wants_callback) {
                uint32_t serial = ++serial_counter;
                payload.object["__serial"] = Tool::Stack_Value(static_cast<double>(serial));
                if (collect_all) payload.object["__collect_all"] = Tool::Stack_Value(true);
                promise = API::Promise::make(vm);
                {
                    std::lock_guard lock(mutex);
                    #if defined(VSDK_Client)
                    int expected_peer = 1;
                    #else
                    int expected_peer = peer_id;
                    #endif
                    pending_remote[serial] = Pending_Remote { promise, std::chrono::steady_clock::now(), expected_peer };
                }
            }
            #if defined(VSDK_Client)
                send_packet(payload, peer_id);
            #else
                Vital::Engine::Core::get_singleton() -> enqueue([payload, peer_id]() { send_packet(payload, peer_id); });
            #endif
            return promise;
        }

        static void sweep_pending_remote() {
            std::vector<std::shared_ptr<API::Promise::Instance>> timed_out;
            {
                std::lock_guard lock(mutex);
                auto now = std::chrono::steady_clock::now();
                for (auto it = pending_remote.begin(); it != pending_remote.end(); ) {
                    if (now - it -> second.created > std::chrono::milliseconds(remote_timeout_ms)) {
                        timed_out.push_back(it -> second.promise);
                        it = pending_remote.erase(it);
                    }
                    else ++it;
                }
            }
            if (timed_out.empty()) return;

            auto vm = Manager::Sandbox::get_singleton() -> get_vm();
            if (!vm) return;
            for (auto& promise : timed_out) {
                if (API::Promise::is_pending(promise)) API::Promise::settle(promise, API::Promise::State::Rejected, vm, 0, 0);
            }
        }

        static void bump_subscription(const std::string& name, int ref, std::vector<int>& exhausted) {
            std::lock_guard lock(mutex);
            auto it = buffer.find(name);
            if (it == buffer.end()) return;
            for (auto& handler : it -> second) {
                if (handler.exec_ref != ref) continue;
                if (++handler.subscription_count >= handler.subscription_limit) exhausted.push_back(ref);
                return;
            }
        }

        static void sweep_exhausted(Machine* vm, const std::string& name, const std::vector<int>& dead_refs) {
            if (dead_refs.empty()) return;
            std::lock_guard lock(mutex);
            auto it = buffer.find(name);
            if (it == buffer.end()) return;

            auto& handlers = it -> second;
            for (auto hit = handlers.begin(); hit != handlers.end(); ) {
                if (std::find(dead_refs.begin(), dead_refs.end(), hit -> exec_ref) != dead_refs.end()) {
                    vm -> del_raw_reference(hit -> exec_ref);
                    hit = handlers.erase(hit);
                }
                else ++hit;
            }
        }

        static void release_refs(const std::vector<int>& refs) {
            if (!Manager::Sandbox::has_singleton()) return;
            auto vm = Manager::Sandbox::get_singleton() -> get_vm();
            if (!vm) return;
            if (dispatch_depth > 0) {
                Machine::enqueue([refs]() { release_refs(refs); });
                return;
            }

            for (int ref : refs) vm -> del_raw_reference(ref);
        }

        static void spawn_thread(Machine* vm, int exec_ref, int args_ref, std::shared_ptr<API::Promise::Instance> promise = nullptr, const std::string& env = "") {
            auto root_vm = vm -> get_root();
            vm -> get_raw_reference(exec_ref);
            auto instance = API::Thread::make(vm);
            if (!env.empty()) instance -> env = env;
            vm -> get_raw_reference(exec_ref);
            int n_args = vm -> push_args(args_ref);
            vm -> move(instance -> thread_vm, 1 + n_args);

            auto weak_promise = std::weak_ptr<API::Promise::Instance>(promise);
            instance -> thread_vm -> set_finish_hook([weak_promise, root_vm, instance](Machine* thread_vm, int nresults) {
                instance -> thread_state = nullptr;
                auto promise = weak_promise.lock();
                if (!API::Promise::is_pending(promise)) return;
                if (nresults < 0) API::Promise::settle(promise, API::Promise::State::Rejected, root_vm, 0, 0);
                else {
                    int base = root_vm -> get_count() + 1;
                    thread_vm -> move(root_vm, nresults);
                    API::Promise::settle(promise, API::Promise::State::Resolved, root_vm, base, nresults);
                }
            });
            API::Thread::safe_resume(instance, n_args);
        }

        struct Client_Scope {
            Machine* vm = nullptr;
            int env_ref = LUA_NOREF;
            int prev_ref = LUA_NOREF;
            bool active = false;

            Client_Scope(Machine* vm, int exec_ref, int sender) : vm(vm) {
                const int base = vm -> get_count();
                vm -> get_raw_reference(exec_ref);
                if (!vm -> is_function(-1)) { vm -> pop(vm -> get_count() - base); return; }
                
                bool found = false;
                for (int i = 1; ; ++i) {
                    const char* upname = vm -> get_upvalue(-1, i);
                    if (!upname) break;
                    if (std::strcmp(upname, "_ENV") == 0) { found = true; break; }
                    vm -> pop(1);
                }
                if (!found || !vm -> is_table(-1)) { vm -> pop(vm -> get_count() - base); return; }

                vm -> push(-1);
                vm -> get_raw_table(LUA_REGISTRYINDEX);
                const bool registered = vm -> is_string(-1);
                vm -> pop(1);
                if (!registered) { vm -> pop(vm -> get_count() - base); return; }

                const int env_idx = vm -> get_count();
                vm -> push_string("client");
                vm -> get_raw_table(env_idx);
                const bool had_prev = !vm -> is_nil(-1);
                if (sender <= 0 && !had_prev) { vm -> pop(vm -> get_count() - base); return; }

                prev_ref = vm -> set_raw_reference(-1);
                vm -> pop(1);
                vm -> push_string("client");
                if (sender > 0) vm -> push_value(sender);
                else vm -> push_nil();
                vm -> set_raw_table(env_idx);
                env_ref = vm -> set_raw_reference(env_idx);
                vm -> pop(vm -> get_count() - base);
                active = true;
            }

            ~Client_Scope() {
                if (!active) return;
                vm -> get_raw_reference(env_ref);
                const int env_idx = vm -> get_count();
                vm -> push_string("client");
                if (prev_ref == LUA_REFNIL || prev_ref == LUA_NOREF) vm -> push_nil();
                else vm -> get_raw_reference(prev_ref);
                vm -> set_raw_table(env_idx);
                vm -> pop(1);
                vm -> del_raw_reference(prev_ref);
                vm -> del_raw_reference(env_ref);
            }
        };

        static std::shared_ptr<API::Promise::Instance> fire_one(Machine* vm, const Handler& handler, int args_ref, Fire_Mode mode, int sender = 0) {
            Client_Scope client_scope(vm, handler.exec_ref, sender);
            std::shared_ptr<API::Promise::Instance> promise;
            if (mode == Fire_Mode::EmitCallback) promise = API::Promise::make(vm);
            if (handler.async) {
                const int base = vm -> get_count();
                vm -> get_raw_reference(args_ref);
                const int orig = vm -> get_count();
                vm -> create_table();
                const int copy = vm -> get_count();
                int n = vm -> get_length(orig);
                for (int i = 1; i <= n; ++i) {
                    vm -> table_get_value(i, orig);
                    vm -> set_table_field(i, copy);
                }
                int args_ref_copy = vm -> set_raw_reference(copy);
                vm -> pop(vm -> get_count() - base);
                spawn_thread(vm, handler.exec_ref, args_ref_copy, promise, handler.env);
                vm -> del_raw_reference(args_ref_copy);
            }
            else {
                vm -> get_raw_reference(handler.exec_ref);
                int n_args = vm -> push_args(args_ref);
                if (mode == Fire_Mode::EmitCallback) {
                    int base = vm -> get_count() - n_args - 1;
                    if (vm -> call(n_args)) {
                        int result_count = vm -> get_count() - base;
                        API::Promise::settle(promise, API::Promise::State::Resolved, vm, base + 1, result_count);
                    }
                    else API::Promise::settle(promise, API::Promise::State::Rejected, vm, 0, 0);
                }
                else vm -> call(n_args, 0);
            }
            return promise;
        }

        static void fire_all(Machine* vm, std::vector<Handler> snapshot, const std::string& name, int args_ref, Fire_Mode mode, std::vector<std::shared_ptr<API::Promise::Instance>>* promises = nullptr, bool collect_all = false, int sender = 0) {
            std::vector<int> exhausted;
            ++dispatch_depth;
            for (auto& handler : snapshot) {
                auto promise = fire_one(vm, handler, args_ref, mode, sender);
                if (promise && promises) promises -> push_back(promise);
                if (handler.subscription_limit > 0) bump_subscription(name, handler.exec_ref, exhausted);
                if (mode == Fire_Mode::EmitCallback && !collect_all) break;
            }
            --dispatch_depth;
            sweep_exhausted(vm, name, exhausted);
        }

        static void settle_aggregate(std::shared_ptr<Agg_State> state) {
            Machine::enqueue([state]() {
                auto agg = state -> agg_promise.lock();
                if (!API::Promise::is_pending(agg)) return;

                auto root_vm = state -> vm;
                root_vm -> create_table();
                int tbl = root_vm -> get_count();
                for (int i = 0; i < static_cast<int>(state -> results.size()); ++i) {
                    push_array(root_vm, state -> results[i]);
                    root_vm -> set_table_field(i + 1, tbl);
                }
                API::Promise::settle(agg, API::Promise::State::Resolved, root_vm, tbl, 1);
            });
        }

        static void register_reply_callback(std::shared_ptr<API::Promise::Instance> promise, Reply_Callback cb) {
            {
                std::lock_guard lock(mutex);
                reply_callbacks[promise -> id] = std::move(cb);
            }
            promise -> waiting.push_back(-1);
        }

        static std::shared_ptr<API::Promise::Instance> aggregate_promises(Machine* vm, std::vector<std::shared_ptr<API::Promise::Instance>>& per_handler) {
            if (per_handler.empty()) {
                auto promise = API::Promise::make(vm);
                API::Promise::settle(promise, API::Promise::State::Resolved, vm, 0, 0);
                return promise;
            }
            if (per_handler.size() == 1) return per_handler[0];

            auto agg = API::Promise::make(vm);
            auto agg_state = std::make_shared<Agg_State>();
            agg_state -> total = static_cast<int>(per_handler.size());
            agg_state -> results.resize(agg_state -> total);
            agg_state -> agg_promise = agg;
            agg_state -> vm = vm -> get_root();

            for (int i = 0; i < agg_state -> total; ++i) {
                auto& promise = per_handler[i];
                int slot = i;
                if (!API::Promise::is_pending(promise)) {
                    agg_state -> results[slot] = collect_values(vm -> get_root(), promise);
                    if (++agg_state -> done == agg_state -> total) settle_aggregate(agg_state);
                    continue;
                }
                register_reply_callback(promise, [agg_state, slot](Machine* root_vm, const Tool::Stack& results) {
                    agg_state -> results[slot] = results.array;
                    if (++agg_state -> done == agg_state -> total) settle_aggregate(agg_state);
                });
            }
            return agg;
        }

        static void dispatch_remote(Machine* vm, const Tool::Stack& payload) {
            auto reply_ptr = payload.get("__reply_serial");
            if (reply_ptr && reply_ptr -> is<double>()) {
                uint32_t serial = 0;
                int sender = 0;
                if (!to_serial(reply_ptr -> as<double>(), serial) || !get_sender(payload, sender)) return;
                std::shared_ptr<API::Promise::Instance> promise;
                {
                    std::lock_guard lock(mutex);
                    auto it = pending_remote.find(serial);
                    if (it != pending_remote.end() && it -> second.peer == sender) {
                        promise = it -> second.promise;
                        pending_remote.erase(it);
                    }
                }
                if (!API::Promise::is_pending(promise)) return;

                auto root_vm = vm -> get_root();
                auto error_ptr = payload.get("__reply_error");
                if (error_ptr && error_ptr -> is<bool>() && error_ptr -> as<bool>()) {
                    API::Promise::settle(promise, API::Promise::State::Rejected, root_vm, 0, 0);
                    return;
                }
                
                const int base = root_vm -> get_count() + 1;
                for (auto& v : payload.array) root_vm -> push_value(v);
                API::Promise::settle(promise, API::Promise::State::Resolved, root_vm, base, static_cast<int>(payload.array.size()));
                return;
            }

            auto event_name_ptr = payload.get("__event");
            if (!event_name_ptr || !event_name_ptr -> is<std::string>()) return;
            std::string name = event_name_ptr -> as<std::string>();
            #if defined(VSDK_Client)
            {
                auto src_ptr = payload.get("__source_resource");
                if (src_ptr && src_ptr -> is<std::string>()) {
                    std::string src = src_ptr -> as<std::string>();
                    if (!Manager::Resource::get_singleton() -> is_running(src)) {
                        std::lock_guard lock(mutex);
                        pending_resource_remote[src].push_back(payload);
                        return;
                    }
                }
            }
            #endif

            auto serial_ptr = payload.get("__serial");
            bool wants_reply = serial_ptr && serial_ptr -> is<double>();
            uint32_t serial = 0;
            if (wants_reply && !to_serial(serial_ptr -> as<double>(), serial)) wants_reply = false;
            int reply_peer = 0;
            get_sender(payload, reply_peer);
            #if defined(VSDK_Client)
            const int client_peer = 0;
            #else
            const int client_peer = reply_peer;
            #endif
            auto collect_ptr = payload.get("__collect_all");
            bool collect_all = wants_reply && collect_ptr && collect_ptr -> is<bool>() && collect_ptr -> as<bool>();
            auto snapshot = get_handlers(name);
            #if !defined(VSDK_Client)
            snapshot.erase(std::remove_if(snapshot.begin(), snapshot.end(), [](const Handler& handler) { return !handler.remote; }), snapshot.end());
            #endif

            int args_ref = store_stack_args(vm, payload.array);
            if (snapshot.empty()) {
                vm -> del_raw_reference(args_ref);
                if (wants_reply) send_reply(serial, reply_peer);
                return;
            }
            if (!wants_reply) {
                fire_all(vm, std::move(snapshot), name, args_ref, Fire_Mode::Emit, nullptr, false, client_peer);
                vm -> del_raw_reference(args_ref);
                return;
            }

            std::vector<std::shared_ptr<API::Promise::Instance>> promises;
            fire_all(vm, std::move(snapshot), name, args_ref, Fire_Mode::EmitCallback, &promises, collect_all, client_peer);
            vm -> del_raw_reference(args_ref);
            if (promises.empty()) return;

            auto agg = aggregate_promises(vm, promises);
            if (!API::Promise::is_pending(agg)) {
                auto root_vm = vm -> get_root();
                const auto results = collect_values(root_vm, agg);
                send_reply(serial, reply_peer, &results, agg -> state == API::Promise::State::Rejected);
                return;
            }

            std::weak_ptr<API::Promise::Instance> weak_agg = agg;
            register_reply_callback(agg, [serial, reply_peer, weak_agg](Machine* root_vm, const Tool::Stack& results) {
                auto settled = weak_agg.lock();
                send_reply(serial, reply_peer, &results.array, settled && settled -> state == API::Promise::State::Rejected);
            });
        }

        static void init(Machine* vm) {
            static bool initialized = false;
            if (initialized) return;
            initialized = true;

            Tool::Timer::create([](Tool::Timer*, int) {
                sweep_pending_remote();
            }, remote_sweep_interval_ms, 0);
            
            Tool::Event::bind("promise:reply", [](Tool::Stack args) {
                if (args.array.size() < 1) return;
                if (!args.array[0].is_ptr<API::Promise::Instance>()) return;

                auto promise = args.array[0].as_ptr<API::Promise::Instance>();
                Reply_Callback cb;
                {
                    std::lock_guard lock(mutex);
                    auto it = reply_callbacks.find(promise -> id);
                    if (it == reply_callbacks.end()) return;
                    cb = std::move(it -> second);
                    reply_callbacks.erase(it);
                }
                auto root_vm = Manager::Sandbox::get_singleton() -> get_vm();
                if (!root_vm || !cb) return;
                
                Tool::Stack results;
                results.array = collect_values(root_vm, promise);
                cb(root_vm, results);
            });

            #if defined(VSDK_Client)
            Tool::Event::bind("resource:start", [](Tool::Stack args) {
                if (args.array.empty() || !args.array[0].is<std::string>()) return;
                std::string resource_name = args.array[0].as<std::string>();
                std::vector<Tool::Stack> queued;
                {
                    std::lock_guard lock(mutex);
                    auto it = pending_resource_remote.find(resource_name);
                    if (it != pending_resource_remote.end()) {
                        queued = std::move(it -> second);
                        pending_resource_remote.erase(it);
                    }
                }
                if (queued.empty()) return;
                auto vm = Manager::Sandbox::get_singleton() -> get_vm();
                if (!vm) return;

                for (auto& packet : queued) dispatch_remote(vm, packet);
            });

            Tool::Event::bind("resource:stop", [](Tool::Stack args) {
                if (args.array.empty() || !args.array[0].is<std::string>()) return;
                std::string resource_name = args.array[0].as<std::string>();
                std::lock_guard lock(mutex);
                pending_resource_remote.erase(resource_name);
            });

            Tool::Event::bind("environment:free", [](Tool::Stack) {
                std::lock_guard lock(mutex);
                pending_resource_remote.clear();
            });
            #endif

            Tool::Event::bind("sandbox:signal", [](Tool::Stack args) {
                if (args.array.size() < 2) return;
                if (!args.array[0].is<std::string>() || !args.array[1].is<std::shared_ptr<Tool::Stack>>()) return;
                auto stack = args.array[1].as<std::shared_ptr<Tool::Stack>>();
                if (!stack) return;
                auto vm = Manager::Sandbox::get_singleton() -> get_vm();
                if (!vm) return;
            
                std::string name = args.array[0].as<std::string>();
                auto snapshot = get_handlers(name);
                if (snapshot.empty()) return;

                int args_ref = store_stack_args(vm, stack -> array);
                fire_all(vm, std::move(snapshot), name, args_ref, Fire_Mode::Emit);
                vm -> del_raw_reference(args_ref);
            });
        }

        static void bind(Machine* vm) {
            API::bind(vm, base_scope, "on", [](auto vm, auto& id) -> int {
                vm_args(vm, id, "(name, exec, config = nil)")
                    .require(1, &Machine::is_string)
                    .require(2, &Machine::is_function)
                    .optional(3, &Machine::is_table);

                std::string name = vm -> get_string(1);
                Handler handler;
                handler.exec_ref = vm -> set_raw_reference(2);
                handler.env = vm -> get_environment_id();
                read_config(vm, 3, handler);
                {
                    std::lock_guard lock(mutex);
                    insert_ordered(buffer[name], handler);
                }
                vm -> push_value(true);
                return 1;
            });

            API::bind(vm, base_scope, "off", [](auto vm, auto& id) -> int {
                vm_args(vm, id, "(name, exec)")
                    .require(1, &Machine::is_string)
                    .require(2, &Machine::is_function);

                std::string name = vm -> get_string(1);
                bool removed = false;
                int lookup_ref = vm -> set_raw_reference(2);
                {
                    std::lock_guard lock(mutex);
                    auto it = buffer.find(name);
                    if (it != buffer.end()) {
                        auto& vec = it -> second;
                        for (auto vit = vec.begin(); vit != vec.end(); ++vit) {
                            vm -> get_raw_reference(lookup_ref);
                            vm -> get_raw_reference(vit -> exec_ref);
                            bool eq = vm -> is_raw_equal(-1, -2);
                            vm -> pop(2);
                            if (!eq) continue;
                            vm -> del_raw_reference(vit -> exec_ref);
                            vec.erase(vit);
                            removed = true;
                            break;
                        }
                    }
                }
                vm -> del_raw_reference(lookup_ref);
                vm -> push_value(removed);
                return 1;
            });

            API::bind(vm, base_scope, "emit", [](auto vm, auto& id) -> int {
                vm_args(vm, id, "(name, options = nil, ...)")
                    .require(1, &Machine::is_string)
                    .optional(2, &Machine::is_table);

                std::string name = vm -> get_string(1);
                auto opts = read_emit_options(vm);
                if (opts.remote) {
                    #if !defined(VSDK_Client)
                    verify_peer("event.emit", opts.peer_id, false);
                    #endif
                    send_remote_emit(vm, name, vm -> collect_args(opts.args_start), opts.peer_id, false);
                }
                else {
                    auto snapshot = get_handlers(name);
                    if (!snapshot.empty()) {
                        int args_ref = vm -> store_args(opts.args_start);
                        fire_all(vm, std::move(snapshot), name, args_ref, Fire_Mode::Emit);
                        vm -> del_raw_reference(args_ref);
                    }
                }
                vm -> push_value(true);
                return 1;
            });

            #if defined(VSDK_Benchmark)
            API::bind(vm, base_scope, "emit_native", [](auto vm, auto& id) -> int {
                vm_args(vm, id, "(name, ...)")
                    .require(1, &Machine::is_string);

                std::string name = vm -> get_string(1);
                Tool::Stack payload = vm -> collect_args(2);
                Vital::Engine::Core::get_singleton() -> emit_native(name, payload);
                vm -> push_value(true);
                return 1;
            });
            #endif
            
            API::bind(vm, base_scope, "emit_callback", [](auto vm, auto& id) -> int {
                vm_args(vm, id, "(name, options = nil, ...)")
                    .require(1, &Machine::is_string)
                    .optional(2, &Machine::is_table);

                std::string name = vm -> get_string(1);
                auto opts = read_emit_options(vm);
                if (opts.remote) {
                    #if !defined(VSDK_Client)
                    if (opts.peer_id > 0 && !Manager::Network::get_singleton() -> is_peer_valid(opts.peer_id)) {
                        Tool::log("warn", "Event.api", fmt::format("`event.emit_callback` skipped — peer {} is not connected", opts.peer_id));
                        auto rejected = API::Promise::make(vm);
                        API::Promise::settle(rejected, API::Promise::State::Rejected, vm, 0, 0);
                        push_promise(vm, rejected);
                        return 1;
                    }
                    verify_peer("event.emit_callback", opts.peer_id, true);
                    #endif

                    auto promise = send_remote_emit(vm, name, vm -> collect_args(opts.args_start), opts.peer_id, true, opts.collect_all);
                    push_promise(vm, promise);
                    return 1;
                }

                auto snapshot = get_handlers(name);
                int args_ref = vm -> store_args(opts.args_start);
                std::vector<std::shared_ptr<API::Promise::Instance>> promises;
                fire_all(vm, std::move(snapshot), name, args_ref, Fire_Mode::EmitCallback, &promises, opts.collect_all);
                vm -> del_raw_reference(args_ref);
                auto agg = aggregate_promises(vm, promises);
                push_promise(vm, agg);
                return 1;
            });
        }

        static void clean(const std::string& env) {
            std::vector<int> refs;
            {
                std::lock_guard lock(mutex);
                for (auto eit = buffer.begin(); eit != buffer.end(); ) {
                    auto& vec = eit -> second;
                    for (auto vit = vec.begin(); vit != vec.end(); ) {
                        if (vit -> env == env) {
                            refs.push_back(vit -> exec_ref);
                            vit = vec.erase(vit);
                        }
                        else ++vit;
                    }
                    if (vec.empty()) eit = buffer.erase(eit);
                    else ++eit;
                }
            }
            if (!refs.empty()) release_refs(refs);
        }
    };
}