/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: dimension.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Virtual Dimensions
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Engine/public/core.h>


/////////////////////////////////
// Vital: Engine: Dimension //
/////////////////////////////////

// TODO: Improve
// Dimension is stored as node meta on the node it was set on; descendants inherit by walking up.
// Client shows only what matches the ACTIVE camera's dimension (camera dimension is stored the
// same way, per camera). No active camera = everything hidden. Server just stores.
//
// How a non-matching entity is switched off:
//   Node3D (model, particles, lights, bodies...): force-hidden via `visible`. Only the "scope" nodes
//     are flagged (own dimension, or direct Core child); descendants follow through the tree.
//   AudioStreamPlayer3D: force-muted via volume (timeline keeps running).
//   Physics (client + server): every dimension > 0 gets its own physics space, bodies/areas are moved into
//     it, so they only collide with / trigger / get hit by queries of the same dimension. Dimension 0
//     lives in the default space. Spaces are created on demand and kept.
// Dimensions are fully isolated, nothing is shared between them.
// The user's own visible/volume is kept aside while forced and restored after, and
// set_node_visible / set_player_volume keep working meanwhile (they only update the kept value).
namespace Vital::Engine {
    class Dimension {
        public:
            static constexpr int INHERIT = -1;  // network sentinel: drop own override, follow parent
            static constexpr int LIMIT = 65535; // hard cap, every dimension above 0 owns a physics space
            inline static bool dirty = true;    // Core's child list changed (set by Core::_notification)
        private:
            struct Internal {
                struct Viewer {
                    bool active = false;
                    int dimension = 0;
                    uint64_t camera = 0;
                };


                // Constants //
                static constexpr const char* META_DIMENSION = "vsdk_dimension";
                static constexpr const char* META_FORCE_HIDDEN = "vsdk_force_hidden";
                static constexpr const char* META_USER_VISIBLE = "vsdk_user_visible";
                static constexpr const char* META_FORCE_MUTED = "vsdk_force_muted";
                static constexpr const char* META_USER_VOLUME = "vsdk_user_volume";


                // State //
                inline static bool refreshed = false;
                inline static Viewer last_viewer;
                inline static std::unordered_set<uint64_t> known;
                inline static std::unordered_map<int, godot::RID> spaces;


                // Helpers //
                static void clear(godot::Node* node);
                static Viewer get_viewer();
                static bool is_visible(int dimension, const Viewer& viewer);
                static godot::RID get_space(int dimension);
                static void apply_space(godot::CollisionObject3D* object, int dimension);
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
            static bool has(godot::Node* node);
            static bool is_valid(double dimension);
            static bool is_attached(godot::Node* node);
            static bool is_node_visible(godot::Node3D* node);


            // Getters //
            static int get(godot::Node* node);
            static godot::RID find_space(int dimension);
            static float get_player_volume(godot::AudioStreamPlayer3D* player);


            // Setters //
            static void set(godot::Node* node, int dimension);
            static void assign(godot::Node* node, int dimension);
            static void set_camera_dimension(godot::Node* camera, int dimension);
            static void set_node_visible(godot::Node3D* node, bool visible);
            static void set_player_volume(godot::AudioStreamPlayer3D* player, float volume);
    };
}
