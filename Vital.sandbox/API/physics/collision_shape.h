/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: API: physics: collision_shape.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Collision Shape APIs
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Manager/public/sandbox.h>
#include <Vital.sandbox/Manager/public/network.h>
#include <Vital.sandbox/Engine/public/collision_shape.h>
#include <Vital.sandbox/API/physics/physics_entity.h>
#include <Vital.sandbox/API/base/node_3d.h>
#include <Vital.sandbox/API/physics/area.h>
#include <Vital.sandbox/API/core/model.h>


//////////////////////////////////
// Vital: API: Collision_Shape //
//////////////////////////////////

namespace Vital::Sandbox::API {
    struct Collision_Shape : vm_module {
        inline static const std::vector<std::string> base_scope = {"physics", "collision_shape"};
        inline static constexpr bool has_remote = true;
        inline static constexpr bool has_streamed = true;
        using base_class = Vital::Engine::Collision_Shape;

        struct Instance : vm_instance<Instance> {
            using Owner = Collision_Shape;
            base_class* body = nullptr;

            auto& get_node() {
                return body;
            }

            void broadcast(const char* shape_type, godot::Array params) {
                #if !defined(VSDK_Client)
                uint32_t nid = body ? body -> get_parent_net_id() : 0;
                if (nid == 0) {
                    if (body) {
                        auto parent = body -> get_parent();
                        if (parent) {
                            using PB_Rigid       = Vital::Engine::Physics_Body<godot::RigidBody3D>;
                            using PB_Static      = Vital::Engine::Physics_Body<godot::StaticBody3D>;
                            using PB_Character   = Vital::Engine::Physics_Body<godot::CharacterBody3D>;
                            using PB_Animatable  = Vital::Engine::Physics_Body<godot::AnimatableBody3D>;
                            auto try_stash = [&](auto pb) -> bool {
                                if (!pb) return false;
                                pb -> pending_shape_broadcast = { shape_type, params };
                                return true;
                            };
                            try_stash(dynamic_cast<PB_Rigid*>(parent))      ||
                            try_stash(dynamic_cast<PB_Static*>(parent))     ||
                            try_stash(dynamic_cast<PB_Character*>(parent))  ||
                            try_stash(dynamic_cast<PB_Animatable*>(parent));
                        }
                    }
                    return;
                }

                Vital::Manager::Network::rpc(true, "_sync_shape", (int)nid, Tool::to_godot_string(shape_type), params);
                #endif
            }
        };
        inline static vm_registry<Instance> registry;

        static godot::Node3D* resolve_owner(Machine* vm, int idx) {
            if (auto node = Physics_Entity::resolve_body(vm, idx)) return node;
            if (vm_module::is_userdata<Area::Instance>(vm, idx)) return vm_module::get_userdata_object<Area::Instance>(vm, idx) -> get_node();
            return nullptr;
        }

        static void init(Machine* vm) {
            API::Node_3D::init<Instance, API::Node_3D::Type::Spatial>(vm);

            static Tool::Event::Handle spawned_binding;
            spawned_binding.bind("entity:spawn", [](Tool::Stack args) {
                API::Node_3D::on_spawn<Instance>(args, [](auto& instance, auto* entity) {
                    instance.body = entity;
                });
            });

            #if defined(VSDK_Client)
            static Tool::Event::Handle reset_binding;
            reset_binding.bind("environment:free", [](Tool::Stack) {
                base_class::set_debug_all(false);
            });
            #endif
        }

        static void bind(Machine* vm) {
            vm_module::register_type<Collision_Shape>(vm);
            
            API::Node_3D::bind<Instance, API::Node_3D::Type::Spatial>(vm);

            API::bind(vm, base_scope, "create", [](auto vm, auto& id) -> int {
                vm_args(vm, id, "(body)", true)
                    .require(1, [](Machine* vm, int idx) { return resolve_owner(vm, idx) != nullptr; });

                auto body = resolve_owner(vm, 1);
                API::Syncable::require_authority(body);
                auto instance = Instance::init(vm);
                instance -> body = base_class::create(body);
                instance -> store(true);
                return 1;
            });

            #if defined(VSDK_Client)
            API::bind(vm, base_scope, "is_debug_all", [](auto vm, auto& id) -> int {
                vm -> push_value(base_class::is_debug_all());
                return 1;
            });

            API::bind(vm, base_scope, "set_debug_all", [](auto vm, auto& id) -> int {
                vm_args(vm, id, "(state)", true)
                    .require(1, &Machine::is_bool);

                auto state = vm -> get_bool(1);
                base_class::set_debug_all(state);
                vm -> push_value(true);
                return 1;
            });
            #endif
        }

        static void methods(Machine* vm) {
            API::Node_3D::methods<Instance, API::Node_3D::Type::Spatial, true>(vm);

            vm_module::bind_method<Instance>(vm, "is_disabled", [](auto vm, auto self, auto& id) -> int {
                vm -> push_value(self -> body -> is_disabled());
                return 1;
            });

            #if defined(VSDK_Client)
            vm_module::bind_method<Instance>(vm, "is_debug_visible", [](auto vm, auto self, auto& id) -> int {
                vm -> push_value(self -> body -> is_debug_visible());
                return 1;
            });
            #endif

            API::Syncable::bind_method<Instance>(vm, "set_disabled", [](auto vm, auto self, auto& id) -> int {
                vm_args(vm, id, "(state)", true)
                    .require(2, &Machine::is_bool);

                auto state = vm -> get_bool(2);
                self -> body -> set_disabled(state);
                vm -> push_value(true);
                return 1;
            });

            #if defined(VSDK_Client)
            vm_module::bind_method<Instance>(vm, "set_debug_visible", [](auto vm, auto self, auto& id) -> int {
                vm_args(vm, id, "(state)", true)
                    .require(2, &Machine::is_bool);

                auto state = vm -> get_bool(2);
                self -> body -> set_debug_visible(state);
                vm -> push_value(true);
                return 1;
            });
            #endif

            API::Syncable::bind_method<Instance>(vm, "set_shape_box", [](auto vm, auto self, auto& id) -> int {
                vm_args(vm, id, "(size)", true)
                    .require(2, &Machine::is_vector3);

                auto size = vm -> get_vector3(2);
                godot::Ref<godot::BoxShape3D> shape;
                shape.instantiate();
                shape -> set_size(size);
                self -> body -> assign_shape(shape);
                #if !defined(VSDK_Client)
                { 
                    godot::Array p; 
                    p.push_back(size.x); 
                    p.push_back(size.y); 
                    p.push_back(size.z); 
                    self -> broadcast("box", p); 
                }
                #endif
                vm -> push_value(true);
                return 1;
            });

            API::Syncable::bind_method<Instance>(vm, "set_shape_sphere", [](auto vm, auto self, auto& id) -> int {
                vm_args(vm, id, "(radius)", true)
                    .require(2, &Machine::is_number);

                auto radius = vm -> get_float(2);
                godot::Ref<godot::SphereShape3D> shape;
                shape.instantiate();
                shape -> set_radius(radius);
                self -> body -> assign_shape(shape);
                #if !defined(VSDK_Client)
                { 
                    godot::Array p; 
                    p.push_back(radius); 
                    self -> broadcast("sphere", p); 
                }
                #endif
                vm -> push_value(true);
                return 1;
            });

            API::Syncable::bind_method<Instance>(vm, "set_shape_capsule", [](auto vm, auto self, auto& id) -> int {
                vm_args(vm, id, "(radius, height)", true)
                    .require(2, &Machine::is_number)
                    .require(3, &Machine::is_number);

                auto radius = vm -> get_float(2);
                auto height = vm -> get_float(3);
                godot::Ref<godot::CapsuleShape3D> shape;
                shape.instantiate();
                shape -> set_radius(radius);
                shape -> set_height(height);
                self -> body -> assign_shape(shape);
                #if !defined(VSDK_Client)
                { 
                    godot::Array p; p.push_back(radius); 
                    p.push_back(height); 
                    self -> broadcast("capsule", p); 
                }
                #endif
                vm -> push_value(true);
                return 1;
            });

            /*
             * set_shape_mesh(model, config = {})
             *
             * config (all optional):
             *   shape_type       = "convex"|"concave"  -- default "convex"
             *                                             used as fallback when no filter matches,
             *                                             and as the sole type when include_children=false
             *   include_children = bool                -- default false
             *                                             true: one child CollisionShape3D per mesh,
             *                                             parented to self->body at the mesh's local offset
             *   filters = {                            -- ORDERED array-of-tables, first-match-wins.
             *                                             Lua hash tables have no guaranteed iteration
             *                                             order, so filters MUST use the array form:
             *     { match = "*_leaves_*",   shape_type = "none"    },  -- checked first (highest priority)
             *     { match = "*_interior_*", shape_type = "concave" },
             *     { match = "*_terrain_*",  shape_type = "convex"  },
             *     { match = "*",            shape_type = "convex"  },  -- catch-all (lowest priority)
             *   }
             *   Wildcards: "*" matches any substring inside a part name.
             *   shape_type = "none" skips the mesh entirely (no CollisionShape3D created for it).
             *
             * Sync behaviour:
             *   Server broadcasts "mesh_ref": the model asset name, which meshes to use and where to place them.
             *   Clients rebuild the shapes from their own loaded copy of that asset, so the model entity can be
             *   destroyed right after this call and clients that are still downloading the asset simply wait for it.
             *   Late-joiners receive the same reference (Collision_Shape::mesh_ref) from the join-sync path in
             *   Manager/private/network.cpp - no geometry is ever sent over the network for model-based shapes.
             *
             * Returns false (and leaves the current shape untouched) when the model is destroyed, the config is invalid
             * (shape_type / filter types must be "convex" or "concave", filters may also use "none") or no mesh produced a shape.
             * Calling it again replaces the previous shape together with all of its per-mesh children.
             */
             // TODO: Improve
            API::Syncable::bind_method<Instance>(vm, "set_shape_mesh", [](auto vm, auto self, auto& id) -> int {
                vm_args(vm, id, "(model, config = {})", true)
                    .require(2, [](Machine* vm, int idx) { return vm_module::is_userdata<Vital::Sandbox::API::Model::Instance>(vm, idx); })
                    .optional(3, &Machine::is_table);

                auto model = vm_module::get_userdata_object<Vital::Sandbox::API::Model::Instance>(vm, 2);
                auto* model_node = (model && model -> is_alive()) ? model -> get_node() : nullptr;
                if (!model_node) { vm -> push_value(false); return 1; }

                // Config //
                auto read_string = [&](const char* key, int idx) -> std::optional<std::string> {
                    std::optional<std::string> value;
                    vm -> get_table_field(key, idx);
                    if (vm -> is_string(-1)) value = vm -> get_string(-1);
                    vm -> pop(1);
                    return value;
                };
                auto is_valid_type = [](const std::string& type) { return type == "convex" || type == "concave"; };

                bool include_children = false;
                std::string shape_type = "convex";
                std::vector<std::pair<std::string, std::string>> filters;
                if (vm -> is_table(3)) {
                    if (auto value = read_string("shape_type", 3)) shape_type = *value;
                    vm -> get_table_field("include_children", 3);
                    if (vm -> is_bool(-1)) include_children = vm -> get_bool(-1);
                    vm -> pop(1);
                    vm -> get_table_field("filters", 3);
                    if (vm -> is_table(-1)) {
                        int n = vm -> get_length(-1);
                        for (int i = 1; i <= n; ++i) {
                            vm -> get_table_field(i, -1);
                            if (vm -> is_table(-1)) {
                                auto match = read_string("match", -1);
                                auto type = read_string("shape_type", -1);
                                if (match && type && !match -> empty() && !type -> empty()) filters.emplace_back(*match, *type);
                            }
                            vm -> pop(1);
                        }
                    }
                    vm -> pop(1);
                }
                bool valid_config = is_valid_type(shape_type);
                for (auto& filter : filters) valid_config = valid_config && (filter.second == "none" || is_valid_type(filter.second));
                if (!valid_config) { vm -> push_value(false); return 1; }

                auto resolve_type = [&](const std::string& component) -> std::string {
                    if (filters.empty()) return shape_type;
                    auto slash = component.rfind('/');
                    auto leaf  = (slash == std::string::npos) ? component : component.substr(slash + 1);
                    for (auto& [pattern, type] : filters) {
                        if (Tool::match_wildcard(pattern, leaf) || Tool::match_wildcard(pattern, component)) return type;
                    }
                    return shape_type;
                };

                // Build //
                // Everything is built first: the body is only touched once at least one shape exists
                auto* body = self -> body;
                auto* physics_body = godot::Object::cast_to<godot::Node3D>(body -> get_parent());
                if (!physics_body) physics_body = body;

                std::vector<base_class::MeshEntry> entries;
                std::vector<godot::Ref<godot::Shape3D>> shapes;
                auto components = model_node -> get_components();
                if (!include_children) {
                    if (components.empty()) { vm -> push_value(false); return 1; }
                    auto* mesh = model_node -> find_mesh_node(model_node, components[0]);
                    auto shape = mesh ? base_class::Internal::build_shape(mesh, shape_type) : godot::Ref<godot::Shape3D>();
                    if (!shape.is_valid()) { vm -> push_value(false); return 1; }
                    entries.push_back({ components[0], shape_type, godot::Transform3D() });     // Identity: the shape sits on the body origin
                    shapes.push_back(shape);
                }
                else {
                    const auto to_body = physics_body -> get_global_transform().inverse();
                    for (auto& component : components) {
                        auto resolved = resolve_type(component);
                        if (resolved == "none") continue;
                        auto* mesh = model_node -> find_mesh_node(model_node, component);
                        if (!mesh) continue;
                        auto shape = base_class::Internal::build_shape(mesh, resolved);
                        if (!shape.is_valid()) continue;
                        entries.push_back({ component, resolved, to_body * mesh -> get_global_transform() });
                        shapes.push_back(shape);
                    }
                    if (entries.empty()) { vm -> push_value(false); return 1; }
                }

                // Apply //
                if (!include_children) body -> assign_shape(shapes.front());
                else {
                    constexpr float anchor_size = 0.001f;
                    godot::Ref<godot::BoxShape3D> anchor;
                    anchor.instantiate();
                    anchor -> set_size(godot::Vector3(anchor_size, anchor_size, anchor_size));
                    body -> assign_shape(anchor);       // Also drops the children and mesh_ref of an earlier call
                    for (size_t i = 0; i < shapes.size(); ++i) {
                        auto* child = base_class::create(physics_body);
                        child -> assign_shape(shapes[i], entries[i].xform);
                        body -> add_mesh_child(child);
                    }
                }

                #if !defined(VSDK_Client)
                // The loaded model asset is referenced, not the entity: the entity may be destroyed right after
                const auto mode = include_children ? base_class::MeshRefMode::Children : base_class::MeshRefMode::Single;
                const auto params = base_class::Internal::pack_mesh_ref(model_node -> get_model_name(), mode, entries);
                self -> broadcast("mesh_ref", params);
                body -> mesh_ref = params;      // Late joiners get the same reference
                #endif
                vm -> push_value(true);
                return 1;
            });

            API::Syncable::bind_method<Instance>(vm, "set_shape_cylinder", [](auto vm, auto self, auto& id) -> int {
                vm_args(vm, id, "(radius, height)", true)
                    .require(2, &Machine::is_number)
                    .require(3, &Machine::is_number);

                auto radius = vm -> get_float(2);
                auto height = vm -> get_float(3);
                godot::Ref<godot::CylinderShape3D> shape;
                shape.instantiate();
                shape -> set_radius(radius);
                shape -> set_height(height);
                self -> body -> assign_shape(shape);
                #if !defined(VSDK_Client)
                { 
                    godot::Array p; 
                    p.push_back(radius); 
                    p.push_back(height); 
                    self -> broadcast("cylinder", p); 
                }
                #endif
                vm -> push_value(true);
                return 1;
            });

            API::Syncable::bind_method<Instance>(vm, "set_shape_world_boundary", [](auto vm, auto self, auto& id) -> int {
                vm_args(vm, id, "(plane_normal, plane_distance = 0)", true)
                    .require(2, &Machine::is_vector3)
                    .optional(3, &Machine::is_number);

                auto normal = vm -> get_vector3(2);
                auto distance = vm -> is_number(3) ? vm -> get_float(3) : 0.f;
                godot::Ref<godot::WorldBoundaryShape3D> shape;
                shape.instantiate();
                shape -> set_plane(godot::Plane(normal, distance));
                self -> body -> assign_shape(shape);
                #if !defined(VSDK_Client)
                { 
                    godot::Array p; 
                    p.push_back(normal.x); 
                    p.push_back(normal.y); 
                    p.push_back(normal.z); 
                    p.push_back(distance); 
                    self -> broadcast("world_boundary", p); 
                }
                #endif
                vm -> push_value(true);
                return 1;
            });


            API::Syncable::bind_method<Instance>(vm, "set_shape_separation_ray", [](auto vm, auto self, auto& id) -> int {
                vm_args(vm, id, "(length)", true)
                    .require(2, &Machine::is_number);

                auto length = vm -> get_float(2);
                godot::Ref<godot::SeparationRayShape3D> shape;
                shape.instantiate();
                shape -> set_length(length);
                self -> body -> assign_shape(shape);
                #if !defined(VSDK_Client)
                { 
                    godot::Array p; 
                    p.push_back(length); 
                    self -> broadcast("separation_ray", p); 
                }
                #endif
                vm -> push_value(true);
                return 1;
            });
        }

        static void inject(Machine* vm) {
            API::Node_3D::inject<Instance, API::Node_3D::Type::Spatial>(vm);
        }

        static void clean(const std::string& env) {
            Instance::collect_env(env);
        }
    };
}
