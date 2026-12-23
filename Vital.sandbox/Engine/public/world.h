/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: world.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Virtual Worlds
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Engine/public/core.h>


//////////////////////////
// Vital: Engine: World //
//////////////////////////

// TODO: Improve
// A dimension is stored as node meta on the node it was set on; descendants inherit by walking up.
// Interior is a second, independent axis stored and inherited exactly the same way (think GTA SA
// interiors inside a dimension). A "world" is the pair (dimension, interior): two entities only
// see / collide with each other when BOTH match. (0, 0) is the default world.
// Client shows only what matches the ACTIVE camera's dimension + interior (stored the same way,
// per camera). No active camera = everything hidden. Server just stores.
//
// How a non-matching entity is switched off:
//   Node3D (model, particles, lights, bodies...): force-hidden via `visible`. Only the "scope" nodes
//     are flagged (own dimension, or direct Core child); descendants follow through the tree.
//   AudioStreamPlayer3D: force-muted via volume (timeline keeps running).
//   Physics (client + server): every world other than (0, 0) gets its own physics space, bodies/areas are
//     moved into it, so they only collide with / trigger / get hit by queries of the same world.
//     World (0, 0) lives in the default space. Spaces are created on demand and kept.
// Worlds are fully isolated, nothing is shared between them.
// The user's own visible/volume is kept aside while forced and restored after, and
// set_node_visible / set_player_volume keep working meanwhile (they only update the kept value).
namespace Vital::Engine {
    class World {
        public:
            static constexpr int INHERIT = -1;  // network sentinel: drop own override, follow parent
            static constexpr int LIMIT = 65535; // hard cap, every dimension above 0 owns a physics space
            inline static bool dirty = true;    // Core's child list changed (set by Core::_notification)
        private:
            // Internals //
            struct Internal {
                struct Viewer {
                    bool active = false;
                    int dimension = 0;
                    int interior = 0;
                    uint64_t camera = 0;

                    bool operator==(const Viewer& other) const {
                        return (active == other.active) && (dimension == other.dimension) && (interior == other.interior) && (camera == other.camera);
                    }
                };


                // Constants //
                static constexpr const char* META_WORLD        = "vsdk_world";
                static constexpr const char* META_DIMENSION    = "vsdk_dimension";
                static constexpr const char* META_INTERIOR     = "vsdk_interior";
                static constexpr const char* META_FORCE_HIDDEN = "vsdk_force_hidden";
                static constexpr const char* META_USER_VISIBLE = "vsdk_user_visible";
                static constexpr const char* META_FORCE_MUTED  = "vsdk_force_muted";
                static constexpr const char* META_USER_VOLUME  = "vsdk_user_volume";


                // State //
                inline static bool refreshed = false;
                inline static Viewer last_viewer;
                inline static std::unordered_set<uint64_t> known;  // Core children already applied
                inline static std::unordered_map<uint32_t, godot::RID> spaces;  // keyed by space_key(dimension, interior)


                // Helpers //
                static int get_axis(godot::Node* node, const char* meta);
                static void clear(godot::Node* node, const char* meta);
                static void set_axis(godot::Node* node, const char* meta, int value);
                static void assign_axis(godot::Node* node, const char* meta, int value);
                static uint32_t space_key(int dimension, int interior);
                static Viewer get_viewer();
                static bool is_visible(int dimension, int interior, const Viewer& viewer);
                static godot::RID get_default_space();
                static godot::RID get_space(int dimension, int interior);
                static void set_space(godot::CollisionObject3D* object, godot::RID space);
                static void notify(godot::Node3D* node, int dimension, int interior);
                static void apply(godot::Node* node, const Viewer& viewer);
                static void release(godot::Node* node, godot::RID default_space);
                static void sync_children(godot::Node* core, const Viewer& viewer, bool apply_new = true);
            };
        public:
            // Managers //
            static void apply(godot::Node* node);
            static void refresh();
            static void reset();


            // Checkers //
            static bool has_dimension(godot::Node* node);
            static bool has_interior(godot::Node* node);
            static bool is_valid(double dimension);
            static bool is_attached(godot::Node* node);
            static bool is_node_visible(godot::Node3D* node);


            // Getters //
            static int get_dimension(godot::Node* node);
            static int get_interior(godot::Node* node);
            static godot::RID find_space(int dimension, int interior = 0);
            static float get_player_volume(godot::AudioStreamPlayer3D* player);


            // Setters //
            static void set_dimension(godot::Node* node, int dimension);
            static void assign_dimension(godot::Node* node, int dimension);
            static void set_interior(godot::Node* node, int interior);
            static void assign_interior(godot::Node* node, int interior);
            static void set_camera_dimension(godot::Node* camera, int dimension);
            static void set_camera_interior(godot::Node* camera, int interior);
            static void set_node_visible(godot::Node3D* node, bool visible);
            static void set_player_volume(godot::AudioStreamPlayer3D* player, float volume);
    };
}
