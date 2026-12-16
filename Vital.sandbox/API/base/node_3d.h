/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: API: base: node_3d.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Node 3D APIs
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Sandbox/runtime/registry.h>
#include <Vital.sandbox/Manager/public/sandbox.h>
#include <Vital.sandbox/Engine/public/syncable.h>
#include <Vital.sandbox/Engine/public/world.h>
#include <Vital.sandbox/Manager/public/network.h>
#include <Vital.sandbox/API/base/syncable.h>


//////////////////////////
// Vital: API: Node_3D //
//////////////////////////

namespace Vital::Sandbox::API {
    struct Node_3D {
        enum class Type {
            Camera,
            Audio,
            Spatial
        };

        static void maybe_force_broadcast(godot::Node3D* node) {
            #if !defined(VSDK_Client)
            if (auto sync = dynamic_cast<Vital::Engine::ISyncable*>(node)) {
                if (sync -> get_sync_authority() > 1) sync -> force_transform_broadcast();
            }
            #endif
        }
    
        static void bind_world_events() {
            static Tool::Event::Handle world_binding;
            world_binding.bind("entity:world_change", [](Tool::Stack args) {
                if (args.array.size() < 5 || !args.array[0].is_raw_ptr<godot::Node3D>()) return;
                std::shared_ptr<vm_instance_base> entity;
                {
                    std::lock_guard<std::mutex> lock(vm_registry_mutex);
                    auto it = vm_node_registry.find(args.array[0].as_raw_ptr<godot::Node3D>());
                    if (it == vm_node_registry.end()) return;
                    entity = it -> second -> get_shared();
                }
                if (!entity) return;
                auto previous_dimension = args.array[1].as<int32_t>();
                auto previous_interior = args.array[2].as<int32_t>();
                auto current_dimension = args.array[3].as<int32_t>();
                auto current_interior = args.array[4].as<int32_t>();
                auto sandbox = Manager::Sandbox::get_singleton();
                if (previous_dimension != current_dimension) sandbox -> signal("entity:dimension_change", Tool::StackValue(entity), Tool::StackValue(previous_dimension), Tool::StackValue(current_dimension));
                if (previous_interior != current_interior) sandbox -> signal("entity:interior_change", Tool::StackValue(entity), Tool::StackValue(previous_interior), Tool::StackValue(current_interior));
            });
        }

        static void reparent_safe(Vital::Engine::Core* core, godot::Node3D* node, godot::Node* target) {
            if (!core || !node) return;
            core -> execute_when_ready(node, target, [](godot::Node3D* entity, godot::Node* parent) {
                if (entity -> get_parent() == parent) return;
                auto previous_dimension = Vital::Engine::World::get_dimension(entity);
                auto previous_interior = Vital::Engine::World::get_interior(entity);
                auto is_root = parent == Vital::Engine::Core::get_singleton();
                entity -> reparent(parent, true);
                Vital::Engine::World::set_dimension(entity, is_root ? previous_dimension : Vital::Engine::World::INHERIT);
                Vital::Engine::World::set_interior(entity, is_root ? previous_interior : Vital::Engine::World::INHERIT);
            });
        }

        template<typename Instance, typename Attach>
        static void spawn_deferred(godot::ObjectID oid, bool remote, Attach attach) {
            Vital::Engine::Core::get_singleton() -> enqueue([oid, remote, attach]() {
                using entity_type = typename Instance::Owner::base_class;
                godot::Object* obj = godot::ObjectDB::get_instance(oid);
                if (!obj) return;
                auto entity = godot::Object::cast_to<entity_type>(obj);
                if (!entity) return;
                if (Instance::find_by_ptr(entity)) return;

                auto instance = Instance::init(nullptr, remote);
                attach(*instance, entity);
                instance -> store(false);
            });
        }

        template<typename Instance, typename Attach>
        static void on_spawn(Tool::Stack& args, Attach attach) {
            using entity_type = typename Instance::Owner::base_class;
            if (args.array.size() < 2) return;
            if (!args.array[0].is_raw_ptr<entity_type>()) return;
            auto entity = args.array[0].as_raw_ptr<entity_type>();
            if (!args.array[1].is<bool>()) return;
            if (Instance::find_by_ptr(entity)) return;
            spawn_deferred<Instance>(godot::ObjectID(entity -> get_instance_id()), args.array[1].as<bool>(), attach);
        }

        template<typename Instance, Type node_type = Type::Spatial>
        static void init(Machine* vm) {
            using entity_type = typename Instance::Owner::base_class;

            bind_world_events();
            static Tool::Event::Handle unspawned_binding;
            unspawned_binding.bind("entity:unspawn", [](Tool::Stack args) {
                if (args.array.empty() || !args.array[0].is_raw_ptr<entity_type>()) return;
                Instance::destroy_by_ptr(args.array[0].as_raw_ptr<entity_type>(), [](std::shared_ptr<Instance> instance) {
                    Instance::clear_entity(*instance);
                });
            });
        }

        template<typename Instance, Type node_type = Type::Spatial>
        static void bind(Machine* vm) {}

        template<typename Instance, Type node_type = Type::Spatial, bool child_entity = false>
        static void methods(Machine* vm) {
            if constexpr (node_type == Type::Spatial) {
                vm_module::bind_method<Instance>(vm, "is_visible", [](auto vm, auto self, auto& id) -> int {
                    vm -> push_value(Vital::Engine::World::is_node_visible(self -> get_node()));
                    return 1;
                });

                vm_module::bind_method<Instance>(vm, "is_visible_in_tree", [](auto vm, auto self, auto& id) -> int {
                    vm -> push_value(self -> get_node() -> is_visible_in_tree());
                    return 1;
                });
            }
            {
                vm_module::bind_method<Instance>(vm, "get_position", [](auto vm, auto self, auto& id) -> int {
                    vm -> push_value(self -> get_node() -> get_position());
                    return 1;
                });

                vm_module::bind_method<Instance>(vm, "get_global_position", [](auto vm, auto self, auto& id) -> int {
                    vm -> push_value(self -> get_node() -> get_global_position());
                    return 1;
                });
            }
            if constexpr (node_type == Type::Spatial || node_type == Type::Camera) {
                vm_module::bind_method<Instance>(vm, "get_scale", [](auto vm, auto self, auto& id) -> int {
                    vm -> push_value(self -> get_node() -> get_scale());
                    return 1;
                });

                vm_module::bind_method<Instance>(vm, "get_global_scale", [](auto vm, auto self, auto& id) -> int {
                    vm -> push_value(self -> get_node() -> get_global_transform().basis.get_scale());
                    return 1;
                });

                vm_module::bind_method<Instance>(vm, "get_rotation", [](auto vm, auto self, auto& id) -> int {
                    vm -> push_value(self -> get_node() -> get_rotation_degrees());
                    return 1;
                });

                vm_module::bind_method<Instance>(vm, "get_global_rotation", [](auto vm, auto self, auto& id) -> int {
                    vm -> push_value(self -> get_node() -> get_global_rotation_degrees());
                    return 1;
                });

                vm_module::bind_method<Instance>(vm, "get_quaternion", [](auto vm, auto self, auto& id) -> int {
                    vm -> push_value(self -> get_node() -> get_quaternion());
                    return 1;
                });
            }
            if constexpr (node_type == Type::Spatial || node_type == Type::Camera) {
                for (auto dimension : {true, false}) {
                    vm_module::bind_method<Instance>(vm, dimension ? "get_dimension" : "get_interior", [dimension](auto vm, auto self, auto& id) -> int {
                        auto node = self -> get_node();
                        vm -> push_value(dimension ? Vital::Engine::World::get_dimension(node) : Vital::Engine::World::get_interior(node));
                        return 1;
                    });
                }
            }
            {
                vm_module::bind_method<Instance>(vm, "get_parent", [](auto vm, auto self, auto& id) -> int {
                    auto parent = self -> get_node() -> get_parent();
                    if (!parent || parent == Vital::Engine::Core::get_singleton()) vm -> push_value(false);
                    else {
                        std::lock_guard<std::mutex> lock(vm_registry_mutex);
                        auto it = vm_node_registry.find(parent);
                        if (it != vm_node_registry.end()) it -> second -> push_self(vm);
                        else vm -> push_value(false);
                    }
                    return 1;
                });
            }
            {
                API::Syncable::bind_method<Instance>(vm, "set_position", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(position)", true)
                        .require(2, &Machine::is_vector3);

                    auto position = vm -> get_vector3(2);
                    self -> get_node() -> set_position(position);
                    maybe_force_broadcast(self -> get_node());
                    vm -> push_value(true);
                    return 1;
                });

                API::Syncable::bind_method<Instance>(vm, "set_global_position", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(position)", true)
                        .require(2, &Machine::is_vector3);

                    auto position = vm -> get_vector3(2);
                    self -> get_node() -> set_global_position(position);
                    maybe_force_broadcast(self -> get_node());
                    vm -> push_value(true);
                    return 1;
                });
            }
            if constexpr (node_type == Type::Spatial || node_type == Type::Camera) {
                API::Syncable::bind_method<Instance>(vm, "set_scale", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(scale)", true)
                        .require(2, &Machine::is_vector3);

                    auto scale = vm -> get_vector3(2);
                    self -> get_node() -> set_scale(scale);
                    maybe_force_broadcast(self -> get_node());
                    vm -> push_value(true);
                    return 1;
                });

                API::Syncable::bind_method<Instance>(vm, "set_rotation", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(rotation)", true)
                        .require(2, &Machine::is_vector3);

                    auto rotation = vm -> get_vector3(2);
                    self -> get_node() -> set_rotation_degrees(rotation);
                    maybe_force_broadcast(self -> get_node());
                    vm -> push_value(true);
                    return 1;
                });

                API::Syncable::bind_method<Instance>(vm, "set_global_rotation", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(rotation)", true)
                        .require(2, &Machine::is_vector3);

                    auto rotation = vm -> get_vector3(2);
                    self -> get_node() -> set_global_rotation_degrees(rotation);
                    maybe_force_broadcast(self -> get_node());
                    vm -> push_value(true);
                    return 1;
                });

                API::Syncable::bind_method<Instance>(vm, "set_quaternion", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(quaternion)", true)
                        .require(2, &Machine::is_quaternion);

                    auto quaternion = vm -> get_quaternion(2);
                    self -> get_node() -> set_quaternion(quaternion);
                    maybe_force_broadcast(self -> get_node());
                    vm -> push_value(true);
                    return 1;
                });
            }
            if constexpr ((node_type == Type::Spatial || node_type == Type::Camera) && !child_entity) {
                for (auto dimension : {true, false}) {
                    API::Syncable::bind_method<Instance>(vm, fmt::format("set_{}", dimension ? "dimension" : "interior"), [dimension](auto vm, auto self, auto& id) -> int {
                        vm_args(vm, id, fmt::format("({})", dimension ? "dimension" : "interior"), true)
                            .require(2, &Machine::is_number)
                            .validate(2, [](Machine* vm, int idx) { return Vital::Engine::World::is_valid(vm -> get_double(idx)); }, fmt::format("out of range [0 - {}]", Vital::Engine::World::LIMIT));

                        auto node = self -> get_node();
                        auto value = vm -> get_int(2);
                        if constexpr (node_type == Type::Camera) {
                            if (dimension) Vital::Engine::World::set_camera_dimension(node, value);
                            else Vital::Engine::World::set_camera_interior(node, value);
                        }
                        else {
                            if (Vital::Engine::World::is_attached(node)) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, fmt::format("cannot set the {} of an attached entity, it follows its parent", dimension ? "dimension" : "interior"));
                            if (dimension) Vital::Engine::World::set_dimension(node, value);
                            else Vital::Engine::World::set_interior(node, value);
                            if (auto syncable = dynamic_cast<Vital::Engine::ISyncable*>(node)) {
                                if (dimension) syncable -> sync_dimension(value);
                                else syncable -> sync_interior(value);
                            }
                        }
                        vm -> push_value(true);
                        return 1;
                    });
                }
            }
            if constexpr (node_type == Type::Spatial) {
                vm_module::bind_method<Instance>(vm, "set_visible", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(visible)", true)
                        .require(2, &Machine::is_bool);

                    auto visible = vm -> get_bool(2);
                    Vital::Engine::World::set_node_visible(self -> get_node(), visible);
                    vm -> push_value(true);
                    return 1;
                });
            }
            if constexpr (!child_entity) {
                vm_module::bind_method<Instance>(vm, "set_parent", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(entity = nil)", true)
                        .optional(2, &vm_module::is_node3d_userdata);

                    auto node = self -> get_node();
                    auto core = Vital::Engine::Core::get_singleton();
                    auto self_syncable = dynamic_cast<Vital::Engine::ISyncable*>(node);
                    bool self_is_server = self_syncable && self_syncable -> get_net_id() > 0;
                    #if defined(VSDK_Client)
                    if (self_is_server) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, "cannot be called on a server entity from the client");
                    #endif

                    if (vm -> is_nil(2)) {
                        #if !defined(VSDK_Client)
                        if (self_is_server) self_syncable -> set_parent(nullptr);
                        #endif
                        {
                            reparent_safe(core, node, core);
                        }
                        vm -> push_value(true);
                        return 1;
                    }

                    auto ud = vm_module::get_userdata_ptr(vm, 2);
                    auto parent_node = static_cast<vm_instance_base*>(*ud) -> get_node_3d();
                    if (!parent_node || parent_node == node || node -> is_ancestor_of(parent_node)) {
                        vm -> push_value(false);
                        return 1;
                    }

                    auto parent_syncable = dynamic_cast<Vital::Engine::ISyncable*>(parent_node);
                    bool parent_is_syncable_type = parent_syncable != nullptr;
                    bool parent_is_server = parent_syncable && parent_syncable -> get_net_id() > 0;
                    #if !defined(VSDK_Client)
                    if (self_is_server) {
                        if (!parent_is_server) {
                            if (!parent_is_syncable_type) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, "target node type is not network-synced and cannot parent a server entity");
                            throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, "server entity cannot be parented to a client-local entity");
                        }
                        self_syncable -> set_parent(parent_node);
                        vm -> push_value(true);
                        return 1;
                    }
                    #endif
                    reparent_safe(core, node, parent_node);
                    vm -> push_value(true);
                    return 1;
                });
            }
            {
                API::Syncable::bind_method<Instance>(vm, "translate", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(offset)", true)
                        .require(2, &Machine::is_vector3);

                    auto offset = vm -> get_vector3(2);
                    self -> get_node() -> translate(offset);
                    vm -> push_value(true);
                    return 1;
                });

                API::Syncable::bind_method<Instance>(vm, "translate_local", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(offset)", true)
                        .require(2, &Machine::is_vector3);

                    auto offset = vm -> get_vector3(2);
                    self -> get_node() -> translate_object_local(offset);
                    vm -> push_value(true);
                    return 1;
                });
            }
            if constexpr (node_type == Type::Spatial || node_type == Type::Camera) {
                vm_module::bind_method<Instance>(vm, "to_local", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(global_point)", true)
                        .require(2, &Machine::is_vector3);

                    auto global_point = vm -> get_vector3(2);
                    auto local_point = self -> get_node() -> to_local(global_point);
                    vm -> push_value(local_point);
                    return 1;
                });

                vm_module::bind_method<Instance>(vm, "to_global", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(local_point)", true)
                        .require(2, &Machine::is_vector3);

                    auto local_point = vm -> get_vector3(2);
                    auto global_point = self -> get_node() -> to_global(local_point);
                    vm -> push_value(global_point);
                    return 1;
                });

                API::Syncable::bind_method<Instance>(vm, "scale_local", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(scale)", true)
                        .require(2, &Machine::is_vector3);

                    auto scale = vm -> get_vector3(2);
                    self -> get_node() -> scale_object_local(scale);
                    vm -> push_value(true);
                    return 1;
                });

                API::Syncable::bind_method<Instance>(vm, "scale_global", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(scale)", true)
                        .require(2, &Machine::is_vector3);

                    auto scale = vm -> get_vector3(2);
                    self -> get_node() -> global_scale(scale);
                    vm -> push_value(true);
                    return 1;
                });

                API::Syncable::bind_method<Instance>(vm, "rotate", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(axis, degrees)", true)
                        .require(2, &Machine::is_vector3)
                        .require(3, &Machine::is_number);

                    auto axis = vm -> get_vector3(2);
                    auto degrees = vm -> get_float(3);
                    self -> get_node() -> rotate(axis, godot::Math::deg_to_rad(degrees));
                    vm -> push_value(true);
                    return 1;
                });

                API::Syncable::bind_method<Instance>(vm, "rotate_local", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(axis, degrees)", true)
                        .require(2, &Machine::is_vector3)
                        .require(3, &Machine::is_number);

                    auto axis = vm -> get_vector3(2);
                    auto degrees = vm -> get_float(3);
                    self -> get_node() -> rotate_object_local(axis, godot::Math::deg_to_rad(degrees));
                    vm -> push_value(true);
                    return 1;
                });

                API::Syncable::bind_method<Instance>(vm, "look_at", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(target, up = {0, 1, 0})", true)
                        .require(2, &Machine::is_vector3)
                        .optional(3, &Machine::is_vector3);

                    auto target = vm -> get_vector3(2);
                    auto up = vm -> is_vector3(3) ? vm -> get_vector3(3) : godot::Vector3(0, 1, 0);
                    self -> get_node() -> look_at(target, up);
                    vm -> push_value(true);
                    return 1;
                });

                API::Syncable::bind_method<Instance>(vm, "look_at_from_position", [](auto vm, auto self, auto& id) -> int {
                    vm_args(vm, id, "(position, target, up = {0, 1, 0})", true)
                        .require(2, &Machine::is_vector3)
                        .require(3, &Machine::is_vector3)
                        .optional(4, &Machine::is_vector3);

                    auto position = vm -> get_vector3(2);
                    auto target = vm -> get_vector3(3);
                    auto up = vm -> is_vector3(4) ? vm -> get_vector3(4) : godot::Vector3(0, 1, 0);
                    self -> get_node() -> look_at_from_position(position, target, up);
                    vm -> push_value(true);
                    return 1;
                });
            }
        }

        template<typename Instance, Type node_type = Type::Spatial>
        static void inject(Machine* vm) {}
    };
}
