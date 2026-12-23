/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: vehicle_wheel.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Vehicle Wheel Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Engine/public/core.h>
#include <Vital.sandbox/Engine/public/syncable.h>


///////////////////////////////////
// Vital: Engine: Vehicle_Wheel //
///////////////////////////////////

namespace Vital::Engine {
    class Vehicle_Wheel : public godot::VehicleWheel3D, public Engine::ISync_Child {
        GDCLASS(Vehicle_Wheel, godot::VehicleWheel3D)
        friend class Network;

        private:
            // Internals //
            #if defined(VSDK_Client)
            struct Internal {
                // Constants //
                inline static const godot::Color debug_grip_color              = godot::Color(0.0f, 1.0f, 1.0f);
                inline static const godot::Color debug_skid_color              = godot::Color(1.0f, 0.15f, 0.15f);
                inline static const godot::Color debug_airborne_color          = godot::Color(1.0f, 0.0f, 1.0f);
                inline static const godot::Color debug_spoke_color             = godot::Color(1.0f, 1.0f, 0.0f);
                inline static const godot::Color debug_axle_color              = godot::Color(0.85f, 0.85f, 0.85f);
                inline static const godot::Color debug_anchor_color            = godot::Color(1.0f, 1.0f, 1.0f);
                inline static const godot::Color debug_ray_color               = godot::Color(1.0f, 0.6f, 0.0f);
                inline static const godot::Color debug_travel_color            = godot::Color(0.3f, 0.5f, 1.0f);
                inline static const godot::Color debug_spring_rest_color       = godot::Color(0.2f, 1.0f, 0.2f);
                inline static const godot::Color debug_spring_compressed_color = godot::Color(1.0f, 0.2f, 0.2f);
                inline static const godot::Color debug_contact_color           = godot::Color(1.0f, 0.1f, 0.1f);
                inline static const godot::Color debug_normal_color            = godot::Color(1.0f, 1.0f, 0.0f);
                inline static const godot::Color debug_radius_color            = godot::Color(0.5f, 0.5f, 0.5f);


                // Helpers //
                static void debug_line(godot::ImmediateMesh* mesh, const godot::Vector3& a, const godot::Vector3& b, const godot::Color& color_a, const godot::Color& color_b);
                static void debug_line(godot::ImmediateMesh* mesh, const godot::Vector3& a, const godot::Vector3& b, const godot::Color& color);
                static void debug_tick(godot::ImmediateMesh* mesh, const godot::Vector3& point, const godot::Vector3& axis, float half_size, const godot::Color& color);
                static void debug_cross(godot::ImmediateMesh* mesh, const godot::Vector3& center, float size, const godot::Color& color);
                static void update_debug(Vehicle_Wheel* wheel);
            };
            #endif

            #if defined(VSDK_Client)
            struct Debug_Layer {
                godot::MeshInstance3D* node = nullptr;
                godot::Ref<godot::ImmediateMesh> mesh;
            };
            #endif


            // Members //
            #if defined(VSDK_Client)
            inline static bool debug_all = false;
            inline static std::mutex mutex;
            inline static std::unordered_set<Vehicle_Wheel*> buffer;
            #endif

            int wheel_id = -1;
            #if defined(VSDK_Client)
            bool debug_visible = false;
            std::optional<godot::Transform3D> rest_transform;
            Debug_Layer debug_wheel;
            Debug_Layer debug_suspension;
            godot::Ref<godot::StandardMaterial3D> debug_material;
            #endif


            // Instantiators //
            Vehicle_Wheel();
            ~Vehicle_Wheel() override;
            
            static void _bind_methods() {}
        public:
            // Hooks //
            void _notification(int what);
            #if defined(VSDK_Client)
            void _process(double delta) override;
            #endif


            // Managers //
            static Vehicle_Wheel* create(godot::Node3D* body);
            void destroy();
            void refresh();
            void sync();


            // Checkers //
            #if defined(VSDK_Client)
            bool is_debug_visible() const;
            static bool is_debug_all();
            #endif


            // Getters //
            int get_wheel_id() const;
            uint32_t get_parent_net_id() const;


            // Setters //
            void set_wheel_id(int index);
            #if defined(VSDK_Client)
            void set_debug_visible(bool state);
            static void set_debug_all(bool state);
            #endif
    };
}
