/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: physics_body.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Physics Body Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Engine/public/core.h>
#include <Vital.sandbox/Engine/public/syncable.h>
#include <Vital.sandbox/Engine/public/vehicle_wheel.h>


//////////////////////////////////
// Vital: Engine: Physics_Body //
//////////////////////////////////

namespace Vital::Manager { 
    class Network;
}

namespace Vital::Engine {
    enum class Physics_Type {
        Rigid,
        Static,
        Character,
        Animatable,
        Vehicle,
    };

    template<typename Base>
    class Physics_Body : public Base, public Engine::ISyncable {
        friend class Manager::Network;
        
        private:
            struct Pending_Shape {
                std::string type;
                godot::Array params;
            };


            // Members //
            #if !defined(VSDK_Client)
            std::optional<Pending_Shape> pending_shape_broadcast;
            #endif


            // Helpers //
            void _notify_predelete_sync() {
                Tool::Event::emit("entity:unspawn", Tool::Stack({static_cast<Engine::ISyncable*>(this), (int32_t)get_physics_type()}));
                Manager::Network::get_singleton() -> unregister_syncable(this);
                sync_registered = false;
            }
        protected:
            // Members //
            int pending_authority = 1;


            // Instantiators //
            Physics_Body() = default;
            ~Physics_Body() override = default;


            // Helpers //
            void _ready_sync(int authority_peer) {
                sync_authority = authority_peer;
                sync_last_position = Base::get_global_position();
                sync_last_rotation = Base::get_rotation_degrees();
                sync_sleeping = false;
                sync_accum = 0.0f;
                reset_sync_state();
            }


            // Managers //
            void setup_create() {
                #if !defined(VSDK_Client)
                    net_id = next_net_id++;
                    uint32_t captured_id = net_id;
                    godot::String captured_name = Tool::to_godot_string(get_sync_name());
                    godot::ObjectID captured_oid = godot::ObjectID(get_instance_id());
                    Engine::Core::get_singleton() -> add_child(this);
                    Engine::Core::get_singleton() -> enqueue([captured_oid, captured_id, captured_name]() {
                        godot::Object* obj = godot::ObjectDB::get_instance(captured_oid);
                        if (!obj) return;
                        auto self = dynamic_cast<Physics_Body<Base>*>(obj);
                        if (!self) return;

                        Manager::Network::get_singleton() -> enqueue_syncable_registration(self);
                        Manager::Network::rpc(false, "on_spawn_entity", (int)captured_id, (int)Engine::ISyncable::Type::PhysicsBody, captured_name, self -> get_sync_authority(), self -> get_sync_position(), self -> get_sync_rotation());
                        self -> flush_pending_shape_broadcast();
                        self -> flush_force_transform();
                        Tool::Event::emit("entity:spawn", Tool::Stack({static_cast<Engine::ISyncable*>(self), (int32_t)self -> get_physics_type(), false}));
                    });
                #else
                    Engine::Core::get_singleton() -> add_child(this);
                    Tool::Event::emit("entity:spawn", Tool::Stack({static_cast<Engine::ISyncable*>(this), (int32_t)get_physics_type(), false}));
                #endif
            }

            void setup_destroy() {
                #if !defined(VSDK_Client)
                if (net_id != 0) Manager::Network::rpc(true, "on_destroy_entity", (int)net_id);
                #endif
                Base::queue_free();
            }
        public:
            // Hooks //
            void _notification(int what) {
                if (what == Base::NOTIFICATION_PREDELETE) _notify_predelete_sync();
            }


            // Managers //
            void destroy_sync() override {
                Base::queue_free();
            }

            void apply_sync(godot::Vector3 position, godot::Vector3 rotation, godot::Vector3 velocity, godot::Vector3 scale) override {
                if (!Base::is_inside_tree()) return;
                if (Manager::Network::get_singleton() -> get_peer_id() == sync_authority) return;

                sync_push_snapshot(position, rotation, velocity);
                Base::set_scale(scale);
                sync_last_position = position;
                sync_last_rotation = rotation;
                sync_last_velocity = velocity;
                sync_last_scale = scale;
                sync_sleeping = false;
            }

            void reset_sync_state() override {
                Engine::ISyncable::reset_sync_state();
                if constexpr (std::is_base_of_v<godot::RigidBody3D, Base>) {
                    bool is_authority = Manager::Network::get_singleton() -> get_peer_id() == sync_authority;
                    Base::set_freeze_mode(godot::RigidBody3D::FREEZE_MODE_KINEMATIC);
                    Base::set_freeze_enabled(net_id == 0 ? false : !is_authority);
                }
            }

            #if !defined(VSDK_Client)
            void flush_pending_shape_broadcast() {
                if (!pending_shape_broadcast.has_value()) return;

                Manager::Network::rpc(false, "on_sync_shape", (int)net_id, Tool::to_godot_string(pending_shape_broadcast -> type), pending_shape_broadcast -> params);
                pending_shape_broadcast.reset();
            }
            #endif


            // Checkers //
            bool is_sync_active() const override {
                return const_cast<Physics_Body*>(this) -> Base::is_inside_tree() && net_id != 0;
            }


            // Getters //
            virtual Physics_Type get_physics_type() const = 0;

            Type get_sync_type() const override { 
                return Type::PhysicsBody; 
            }

            virtual std::string get_sync_name() const override {
                switch (get_physics_type()) {
                    case Physics_Type::Rigid:      return "rigid_body";
                    case Physics_Type::Static:     return "static_body";
                    case Physics_Type::Character:  return "character_body";
                    case Physics_Type::Animatable: return "animatable_body";
                    case Physics_Type::Vehicle:    return "vehicle_body";
                }
                return "";
            }

            godot::Node3D* get_sync_node() override {
                return this;
            }

            uint32_t get_net_id() const override {
                return net_id;
            }


            // Setters //
            #if !defined(VSDK_Client)
            void set_pending_shape_broadcast(const std::string& type, const godot::Array& params) {
                pending_shape_broadcast = { type, params };
            }
            #endif
    };
}
