/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Sandbox: instance.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Sandbox Instance
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Sandbox/runtime/module.h>


/////////////////////
// Vital: Sandbox //
/////////////////////

namespace Vital::Sandbox {
    struct vm_instance_base {
        virtual ~vm_instance_base() = default;
        virtual void push_self(Machine* vm) = 0;
        virtual godot::Node3D* get_node_3d() { return nullptr; }
        virtual std::shared_ptr<vm_instance_base> get_shared() { return nullptr; }

        template<typename NodeT>
        static bool is_node_streamed(NodeT* node) {
            #if defined(VSDK_Client)
                if (!node || !node -> is_inside_tree() || !node -> is_visible_in_tree()) return false;
                auto camera = Engine::Core::get_scene_root() -> get_camera_3d();
                if (!camera) return false;
                return camera -> is_position_in_frustum(node -> get_global_position());
            #else
                return true;
            #endif
        }
    };

    template<typename Derived>
    struct vm_instance : public vm_instance_base, public std::enable_shared_from_this<Derived> {
        using std::enable_shared_from_this<Derived>::shared_from_this;
        
        private:
            std::vector<std::string> references;
        public:
            int id {};
            std::string env;
            std::atomic<bool> destroyed { false };
            Machine* vm = nullptr;
            void** userdata = nullptr;
            std::string self_reference() const { return fmt::format("vm_instance:{}:{}:self", vm_module::scope_id(Derived::Owner::base_scope), id); }
            std::string value_reference(int idx) const { return fmt::format("vm_instance:{}:{}:value:{}", vm_module::scope_id(Derived::Owner::base_scope), id, idx); }
            std::string value_reference(const std::string& idx) const { return fmt::format("vm_instance:{}:{}:value:{}", vm_module::scope_id(Derived::Owner::base_scope), id, idx); }

            std::shared_ptr<vm_instance_base> get_shared() override {
                return this -> weak_from_this().lock();
            }

            bool is_alive() const {
                if constexpr (has_get_node<Derived>::value) return static_cast<bool>(static_cast<Derived*>(const_cast<vm_instance*>(this)) -> get_node());
                return true;
            }

            bool is_remote() const {
                return env.empty();
            }

            bool is_streamed() const {
                if constexpr (handle_is_node_3d<Derived>::value) return is_node_streamed(static_cast<Derived*>(const_cast<vm_instance*>(this)) -> get_node());
                return true;
            }

            void set_reference(const std::string& name, int idx) {
                vm -> set_reference("runtime", name, idx);
                if (std::find(references.begin(), references.end(), name) == references.end()) references.push_back(name);
            }

            int get_reference(const std::string& name, bool push_to_stack = false, Machine* target_vm = nullptr) {
                int ref = vm -> get_reference("runtime", name, false);
                if (push_to_stack) {
                    auto dest = (target_vm && target_vm != vm) ? target_vm : vm;
                    dest -> get_raw_reference(ref);
                }
                return ref;
            }

            void del_reference(const std::string& name) {
                vm -> del_reference("runtime", name);
                auto it = std::find(references.begin(), references.end(), name);
                if (it != references.end()) references.erase(it);
            }
        private:
            template<typename T, typename = void>
            struct has_node3d_node : std::false_type {};

            template<typename T>
            struct has_node3d_node<T, std::void_t<decltype(static_cast<godot::Node3D*>(std::declval<T*>() -> get_node()))>> : std::true_type {};

            template<typename T, typename = void>
            struct has_get_entity : std::false_type {};

            template<typename T>
            struct has_get_entity<T, std::void_t<decltype(std::declval<T&>().get_entity())>> : std::true_type {};

            template<typename T, typename = void>
            struct has_get_node : std::false_type {};

            template<typename T>
            struct has_get_node<T, std::void_t<decltype(std::declval<T&>().get_node())>> : std::true_type {};

            template<typename T, typename = void>
            struct handle_is_node_3d : std::false_type {};

            template<typename T>
            struct handle_is_node_3d<T, std::enable_if_t<has_get_node<T>::value && std::is_base_of_v<godot::Node3D, std::remove_pointer_t<std::remove_reference_t<decltype(std::declval<T&>().get_node())>>>>> : std::true_type {};
        public:
            godot::Node3D* get_node_3d() override {
                if constexpr (has_node3d_node<Derived>::value) return static_cast<godot::Node3D*>(static_cast<Derived*>(this) -> get_node());
                return nullptr;
            }

            void push_self(Machine* vm) override {
                auto self = static_cast<Derived*>(this);
                if (!self -> userdata) vm -> push_nil();
                else self -> get_reference(self_reference(), true, vm);
            }

            bool store(bool push_to_stack = false) {
                return Derived::store(static_cast<Derived*>(this) -> shared_from_this(), push_to_stack);
            }

            bool erase() {
                return Derived::erase(static_cast<Derived*>(this) -> shared_from_this());
            }

            bool erase_unlocked() {
                return Derived::erase_unlocked(static_cast<Derived*>(this) -> shared_from_this());
            }

            bool release() {
                return Derived::release(static_cast<Derived*>(this) -> shared_from_this());
            }

            void clean() {
                return Derived::clean(static_cast<Derived*>(this) -> shared_from_this());
            }

            template<typename P>
            static bool is_entity(Derived& instance, P* ptr) {
                if constexpr (has_get_entity<Derived>::value) return instance.get_entity() == ptr;
                else return instance.get_node() == ptr;
            }

            static void clear_entity(Derived& instance) {
                if constexpr (has_get_entity<Derived>::value) instance.get_entity() = nullptr;
                else if constexpr (std::is_lvalue_reference_v<decltype(instance.get_node())>) instance.get_node() = nullptr;
            }

            template<typename T = Derived, typename = typename T::Owner::base_class>
            static std::shared_ptr<Derived> find_by_ptr(typename T::Owner::base_class* ptr) {
                if (!ptr) return nullptr;
                std::lock_guard<std::mutex> lock(Derived::Owner::registry.mutex);
                for (auto& [id, instance] : Derived::Owner::registry.buffer) {
                    if (find_unlocked(instance) && is_entity(*instance, ptr)) return instance;
                }
                return nullptr;
            }
            
            template<typename T = Derived, typename = typename T::Owner::base_class>
            static void destroy_by_ptr(typename T::Owner::base_class* ptr, std::function<void(std::shared_ptr<Derived>)> on_release = nullptr) {
                if (!ptr) return;
                std::lock_guard<std::mutex> lock(Derived::Owner::registry.mutex);
                for (auto it = Derived::Owner::registry.buffer.begin(); it != Derived::Owner::registry.buffer.end();) {
                    auto& instance = it -> second;
                    ++it;
                    if (!is_entity(*instance, ptr)) continue;
                    erase_unlocked(instance);
                    Engine::Core::get_singleton() -> execute([instance, on_release]() {
                        if (on_release) on_release(instance);
                        release(instance);
                    });
                }
            }

            static std::shared_ptr<Derived> find(int id) {
                std::lock_guard<std::mutex> lock(Derived::Owner::registry.mutex);
                return find_unlocked(id);
            }

            static std::shared_ptr<Derived> find_unlocked(int id) {
                auto it = Derived::Owner::registry.buffer.find(id);
                if (it == Derived::Owner::registry.buffer.end() || it -> second -> destroyed || !it -> second -> is_alive()) return nullptr;
                return it -> second;
            }

            static std::shared_ptr<Derived> find_unlocked(const std::shared_ptr<Derived> instance) {
                if (!instance || instance -> destroyed || !instance -> is_alive()) return nullptr;
                return instance;
            }

            static bool store(const std::shared_ptr<Derived> instance, bool push_to_stack = false) {
                {
                    std::lock_guard<std::mutex> lock(Derived::Owner::registry.mutex);
                    Derived::Owner::registry.buffer[instance -> id] = instance;
                }
                auto calling_vm = instance -> vm;
                auto root_vm = calling_vm -> get_root();
                calling_vm -> create_object(vm_module::scope_id(Derived::Owner::base_scope), instance.get());
                instance -> userdata = vm_module::get_userdata_ptr(calling_vm, -1);
                {
                    auto node_3d = instance -> get_node_3d();
                    if (node_3d) {
                        std::lock_guard<std::mutex> lock(vm_registry_mutex);
                        vm_node_registry[node_3d] = instance.get();
                        vm_instance_registry[static_cast<void*>(instance.get())] = instance.get();
                    }
                }
                if (calling_vm != root_vm) {
                    calling_vm -> move(root_vm, 1);
                    instance -> vm = root_vm;
                    instance -> set_reference(instance -> self_reference(), -1);
                    if (push_to_stack) {
                        root_vm -> push(-1);
                        root_vm -> move(calling_vm, 1);
                    }
                    root_vm -> pop(1);
                }
                else {
                    instance -> set_reference(instance -> self_reference(), -1);
                    if (!push_to_stack) calling_vm -> pop(1);
                }
                Manager::Sandbox::get_singleton() -> signal("entity:create", Tool::StackValue(instance));
                return true;
            }

            static bool erase(const std::shared_ptr<Derived> instance) {
                std::lock_guard<std::mutex> lock(Derived::Owner::registry.mutex);
                return erase_unlocked(instance);
            }

            static bool erase_unlocked(const std::shared_ptr<Derived> instance) {
                auto it = Derived::Owner::registry.buffer.find(instance -> id);
                if (it == Derived::Owner::registry.buffer.end()) return false;
                Manager::Sandbox::get_singleton() -> signal("entity:destroy", Tool::StackValue(instance));
                {
                    auto node_3d = instance -> get_node_3d();
                    if (node_3d) {
                        std::lock_guard<std::mutex> lock(vm_registry_mutex);
                        auto node_it = vm_node_registry.find(node_3d);
                        if (node_it != vm_node_registry.end() && node_it -> second == instance.get()) vm_node_registry.erase(node_it);
                    }
                }
                Derived::Owner::registry.buffer.erase(it);
                instance -> destroyed = true;
                return true;
            }

            static bool release(const std::shared_ptr<Derived> instance) {
                {
                    std::lock_guard<std::mutex> lock(vm_registry_mutex);
                    vm_instance_registry.erase(static_cast<void*>(instance.get()));
                }
                vm_module::release_userdata_ptr(instance -> userdata);
                if (instance -> vm) {
                    auto snapshot = instance -> references;
                    for (auto& name : snapshot) instance -> del_reference(name);
                }
                instance -> vm = nullptr;
                return true;
            }

            void destroy_resource() {
                if constexpr (has_get_node<Derived>::value) {
                    auto& handle = static_cast<Derived*>(this) -> get_node();
                    if (handle) {
                        handle -> destroy();
                        handle = nullptr;
                    }
                }
            }

            static void clean(const std::shared_ptr<Derived> instance) {
                if (!erase(instance)) return;
                instance -> destroy_resource();
                release(instance);
            }

            static std::shared_ptr<Derived> init(Machine* vm, bool remote = false) {
                auto instance = std::make_shared<Derived>();
                instance -> id = Derived::Owner::registry.next_id.fetch_add(1);
                instance -> vm = (!vm || remote) ? Manager::Sandbox::get_singleton() -> get_vm() -> get_root() : vm;
                if (vm && !remote) instance -> env = vm -> get_environment_id();
                return instance;
            }

            static std::shared_ptr<Derived> make(Machine* vm, bool push_to_stack = false) {
                auto instance = Derived::init(vm);
                Derived::store(instance, push_to_stack);
                return instance;
            }

            static int destroy(Machine* vm) {
                auto ud = vm_module::get_userdata_ptr(vm, 1);
                if (ud && *ud) {
                    auto instance = Derived::find_unlocked(static_cast<Derived*>(*ud) -> id);
                    if (instance) instance -> clean();
                }
                vm_module::release_userdata(vm, 1);
                vm -> push_value(true);
                return 1;
            }

            static void collect_env(const std::string& env) {
                vm_module::collect_env(Derived::Owner::registry, env, std::function<void(std::shared_ptr<Derived>)>([](std::shared_ptr<Derived> instance) {
                    instance -> clean();
                }));
            }
    };
}