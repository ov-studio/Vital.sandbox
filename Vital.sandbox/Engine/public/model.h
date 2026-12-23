/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: model.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Model Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Engine/public/core.h>
#include <Vital.sandbox/Engine/public/syncable.h>


///////////////////////////
// Vital: Engine: Model //
///////////////////////////

// TODO: Improve
namespace Vital::Manager { 
    class Network;
}

namespace Vital::Engine {
    class Model : public godot::Node3D, public Engine::ISyncable {
        GDCLASS(Model, godot::Node3D)
        friend class Network;
        friend class Manager::Network;

        public:
            static constexpr int ANIM_LAYER_SOFT_MAX = 16;

            // Automatic mesh LOD generation for runtime-loaded models (client only). Same defaults as the editor scene importer
            // ("lods/normal_merge_angle" = 60, "lods/normal_split_angle" = 25, degrees), so LODs look like imported ones.
            static constexpr float LOD_NORMAL_MERGE_ANGLE = 60.0f;
            static constexpr float LOD_NORMAL_SPLIT_ANGLE = 25.0f;
            using Models = std::unordered_map<std::string, godot::Ref<godot::PackedScene>>;

            enum class Format {
                GLB,
                UNKNOWN
            };

            inline static const std::vector<Tool::Format::Descriptor<Format>> format_registry = {
                { Format::GLB, "glb", { 0x67, 0x6C, 0x54, 0x46 } }
            };
        private:
            struct Anim_Layer_State {
                std::string current_anim;
                float speed = 1.0f;
                bool loop = true;
                float weight = 0.0f;
                float weight_target = 0.0f;
                float weight_rate = 0.0f; 
                bool one_shot = false;
                float one_shot_remaining = 0.0f;
                bool filter_enabled = false;
                std::vector<std::string> filter_bones;
            };

            // Where each detached component lived before removal (parent + child index),
            // so re-attaching puts it back under its original parent (e.g. the Skeleton3D)
            // instead of the Model root. Parent is stored as an instance id so a freed parent is detected safely.
            struct Detached_Origin {
                uint64_t parent_id = 0;
                int index = -1;
            };


            // Members //
            std::string model_name;
            int pending_authority = 1;
            bool placeholder = false;
            godot::Skeleton3D* skeleton = nullptr;
            godot::AnimationPlayer* anim_player = nullptr;
            godot::AnimationTree* anim_tree = nullptr;
            godot::Ref<godot::AnimationNodeBlendTree> blend_tree;

            std::vector<Anim_Layer_State> anim_layers;

            // Detached components — removed from the scene tree but kept alive
            // so they can be reattached later without reloading from the GLB.
            // Keyed by the same component path string used in find_mesh_node.
            std::unordered_map<std::string, godot::MeshInstance3D*> detached_components;

            std::unordered_map<std::string, Detached_Origin> detached_origins;

            // Detach `mesh` from its parent remembering the origin; returns false if it has no parent.
            bool detach_component_mesh(const std::string& name, godot::MeshInstance3D* mesh);
            // Re-attach a previously detached `mesh` to its original parent/index (falls back to the Model root).
            void reattach_component_mesh(const std::string& name, godot::MeshInstance3D* mesh);

            // Persistent state for late-join replication.
            // component_hidden: components explicitly hidden via set_component_visible(false).
            //   Stored as a flat set — presence = hidden. Not set for components
            //   that are simply at their default visible state.
            // component_detached: components currently detached from the scene tree.
            //   Stored as a flat set — presence = detached.
            std::unordered_set<std::string> component_hidden;
            std::unordered_set<std::string> component_detached;

            // Local transforms set via set_component_position/rotation/scale/quaternion (+ global variants).
            // Keyed by component path; only components that were explicitly transformed are present.
            // Replayed by hydrate() once the mesh tree exists and by the late-join dump.
            std::unordered_map<std::string, godot::Transform3D> component_transforms;

            // component -> (blendshape -> value) for every blendshape set so far, resolved to exact names.
            // Replayed by hydrate() once the mesh tree exists and by the late-join dump.
            std::unordered_map<std::string, std::unordered_map<std::string, float>> blendshape_values;

            #if defined(VSDK_Client)
            // Debug wireframe overlay (client only), shared by every model that has it on. wireframe_all is applied to
            // models spawned/hydrated later too, like Collision_Shape::debug_all.
            inline static bool wireframe_all = false;
            inline static godot::Ref<godot::ShaderMaterial> wireframe_material;
            #endif

            // Sync state lives in ISyncable base class.
            inline static Models cache_loaded;
            // SHA-256 of source file at load time — used to invalidate
            // same-path updates without wiping the whole resource cache.
            inline static std::unordered_map<std::string, std::string> cache_hashes;
            // Callers waiting for a model asset that isn't loaded yet (see when_loaded)
            inline static std::unordered_map<std::string, std::vector<std::function<void()>>> load_waiters;

            
            // Asserts //
            godot::MeshInstance3D* assert_component(const std::string& component);
            std::pair<godot::MeshInstance3D*, int> assert_material(const std::string& component, const std::string& material);
            godot::Skeleton3D* assert_skeleton();
            void assert_material_feature(int feature);
            void assert_material_flag(int flag);


            // Instantiators //
            Model() = default;
            ~Model() override = default;
            
            static void _bind_methods() {}


            // Helpers //
            bool ensure_animation_layer(int layer);
            void build_animation_tree();
            void update_animation_layers(float delta);
            bool apply_play_animation_layer(int layer, const std::string& name, bool loop, float speed, float weight, float blend_time);
            void apply_stop_animation_layer(int layer, float blend_time);
            bool apply_set_animation_layer_weight(int layer, float weight, float blend_time);
            void apply_set_animation_layer_speed(int layer, float speed);
            void apply_set_animation_layer_filter(int layer, bool enabled, const std::vector<std::string>& bone_paths);
            void broadcast_animation_layer(int mode, int layer, const std::string& name, bool loop, float speed, float weight, float blend_time);
            void broadcast_animation_layer_filter(int layer, bool enabled, const std::vector<std::string>& bone_paths);
            #if defined(VSDK_Client)
            static godot::Array build_lod_skin_pose(const godot::Ref<godot::GLTFState>& state, int skin_index);
            static godot::Ref<godot::ShaderMaterial> get_wireframe_material();
            #endif

            template<typename T>
            T* find_node(godot::Node* node, T*& cache) {
                if (!node || cache) return cache;
                if (auto result = godot::Object::cast_to<T>(node)) { cache = result; return cache; }
                for (int i = 0; i < node -> get_child_count(); i++) {
                    if (find_node(node -> get_child(i), cache)) break;
                }
                return cache;
            }

            template<typename F>
            bool apply_standard_material(godot::MeshInstance3D* mesh, int idx, F&& exec) {
                if (idx < 0) return false;
                godot::Ref<godot::Material> mat = mesh -> get_active_material(idx);
                godot::Ref<godot::StandardMaterial3D> std_mat = godot::Object::cast_to<godot::StandardMaterial3D>(mat.ptr());
                if (!std_mat.is_valid()) {
                    if (mat.is_valid()) return false;
                    std_mat = godot::Ref<godot::StandardMaterial3D>(memnew(godot::StandardMaterial3D));
                    mesh -> set_surface_override_material(idx, std_mat);
                }
                exec(std_mat);
                return true;
            }

            template<typename C, typename F>
            bool apply_wildcard(const std::string& pattern, C&& condition, F&& exec) {
                if (Tool::contains_wildcard(pattern)) {
                    for (const auto& name : condition()) {
                        if (Tool::match_wildcard(pattern, name)) exec(name);
                    }
                    return true;
                }
                return exec(pattern);
            }

            int find_material_index(godot::MeshInstance3D* mesh, const std::string& material);
            // Live or detached component, nullptr if neither exists. Non-throwing, used by the network apply path.
            godot::MeshInstance3D* find_component(const std::string& component);
        public:
            static godot::MeshInstance3D* find_mesh_node(godot::Node* node, const std::string& path);
            // Collision shapes built from a loaded model asset, keyed by "name|component|type" and shared by every body that uses the same mesh.
            // Dropped together with the asset (unload / new session).
            inline static std::unordered_map<std::string, godot::Ref<godot::Shape3D>> shape_cache;
            static godot::Ref<godot::PackedScene> get_scene(const std::string& name);
            // Runs `exec` once the named model asset is loaded - immediately if it already is. Dropped if the asset is unloaded first.
            static void when_loaded(const std::string& name, std::function<void()> exec);
            void collect_mesh_nodes(godot::Node* node, std::vector<std::string>& out, const std::string& current_path);
            // Hooks //
            void _ready() override;
            void _notification(int what);
            void _process(double delta) override;

            
            // Managers //
            static bool load(const std::string& name, const std::string& base, const std::string& path);
            static bool load_from_buffer(const std::string& name, const godot::PackedByteArray& buffer);
            static bool unload(const std::string& name);
            static Model* create(const std::string& name);
            static void cleanup_spawned();
            static void on_connected();
            void destroy();
            #if defined(VSDK_Client)
            void hydrate(int authority_peer);
            #endif

            static std::vector<std::string> filter_resource_models(const std::string& resource, const std::vector<std::string>& files);
            static void load_resource_models(const std::string& resource, const std::vector<std::string>& files);
            // Keep cache warm across restarts, but drop entries no longer listed
            // (and load any new ones). Safe for production resource updates.
            static void sync_resource_models(const std::string& resource, const std::vector<std::string>& files);
            static void unload_resource_models(const std::string& resource);


            // Checkers //
            static bool is_model_loaded(const std::string& name);
            bool is_component_visible(const std::string& component);
            bool is_material_visible(const std::string& component, const std::string& material);
            bool is_material_feature(const std::string& component, const std::string& material, int feature);
            bool is_material_flag(const std::string& component, const std::string& material, int flag);
            bool is_animation_layer_playing(int layer) const;


            // ISyncable interface //
            Type get_sync_type() const override { return Type::Model; }
            std::string get_sync_name() const override { return model_name; }
            bool is_sync_active() const override;
            // get_sync_position()/get_sync_rotation()/get_sync_scale(): no
            // override needed — ISyncable's shared defaults (see
            // syncable.cpp) already handle this via get_sync_node() below.
            void apply_sync(godot::Vector3 position, godot::Vector3 rotation, godot::Vector3 velocity, godot::Vector3 scale) override;
            // sync_process(): no override needed — uses ISyncable's
            // shared default (see syncable.cpp), driven by is_sync_active()
            // and get_sync_node() below.
            void destroy_sync() override { this -> queue_free(); }
            godot::Node3D* get_sync_node() override { return this; }


            // Getters //
            std::string get_model_name();
            std::vector<std::string> get_components(bool include_all = false);
            std::vector<std::string> get_materials(const std::string& component);
            std::vector<std::string> get_blendshapes(const std::string& component);
            std::vector<std::string> get_bones();
            std::vector<std::string> get_animations();
            float get_blendshape_value(const std::string& component, const std::string& blend_shape);
            godot::Vector3 get_bone_position(const std::string& bone);
            int get_animation_layer_count() const;
            float get_animation_layer_weight(int layer) const;
            float get_animation_layer_speed(int layer) const;
            std::string get_current_animation_layer(int layer) const;
            uint32_t get_net_id() const;


            // Setters //
            void set_model_name(const std::string& name);

            // Keys of replicated state that was changed with sync = false, so other peers don't have it yet.
            std::unordered_set<std::string> unsynced_keys;

            // Decides whether a setter must broadcast. `changed` is whether the call changed this peer's state.
            // Unchanged values are not re-sent, except when an earlier sync = false call left the peers behind (see unsynced_keys).
            // A sync = false call never broadcasts and remembers that the peers are behind.
            bool needs_broadcast(const std::string& key, bool changed, bool sync);

            // Every `sync` argument goes through this: the server is the source of truth, so it always replicates
            // and ignores sync = false. Only a client (owning the entity) can keep a change local.
            static constexpr bool resolve_sync(bool sync) {
                #if !defined(VSDK_Client)
                return true;
                #else
                return sync;
                #endif
            }

            bool set_component_visible(const std::string& component, bool state, bool sync = true);
            bool set_component_rendered(const std::string& component, bool state, bool sync = true);
            bool is_component_rendered(const std::string& component);

            // Pure local application — never broadcasts, never throws. Same
            // relationship to set_component_visible()/set_component_rendered()
            // that apply_play_animation_layer() etc. have to their public
            // API counterparts: called by Network::on_sync_component_visible /
            // on_sync_component_render when mirroring a remote peer's state,
            // where an unhandled exception would unwind back through Godot's
            // GDExtensionCallError/MethodBind RPC dispatch and crash instead
            // of just failing the call. While `placeholder` is true (mesh
            // subtree not instanced yet — see hydrate()) these only update
            // component_hidden/component_detached; hydrate() re-applies both
            // sets to the real mesh tree once it exists, mirroring how
            // ensure_animation_layer() replays anim_layers after hydrate.
            bool apply_component_visible(const std::string& component, bool state);
            bool apply_component_rendered(const std::string& component, bool state);

            // Broadcast helpers (server→clients, then stores state for late-join dump).
            void broadcast_component_visible(const std::string& component, bool state);
            void broadcast_component_rendered(const std::string& component, bool state);

            // Late-join accessors used by Manager::Network::send_full_state_to_peer.
            const std::unordered_set<std::string>& get_components_hidden() const { return component_hidden; }
            const std::unordered_set<std::string>& get_components_detached() const { return component_detached; }
            const std::unordered_map<std::string, godot::Transform3D>& get_component_transforms() const { return component_transforms; }

            // Component transforms.
            // get_component_node(): the live component's node, throws if it doesn't exist (API getters/setters work on it directly).
            // sync_component_transform(): call after changing that node's transform - records it and replicates it.
            // apply_component_transform(): pure local application of a received transform, never broadcasts, never throws.
            // broadcast_component_transform(): server -> all clients, owning client -> server (which validates and relays).
            godot::MeshInstance3D* get_component_node(const std::string& component) { return assert_component(component); }
            void sync_component_transform(const std::string& component, bool sync = true);
            bool apply_component_transform(const std::string& component, const godot::Transform3D& transform);
            void broadcast_component_transform(const std::string& component, const godot::Transform3D& transform);
            bool set_material_visible(const std::string& component, const std::string& material, bool state);
            bool set_material_feature(const std::string& component, const std::string& material, int feature, bool state);
            bool set_material_flag(const std::string& component, const std::string& material, int flag, bool state);
            bool set_blendshape_value(const std::string& component, const std::string& blend_shape, float value, bool sync = true);

            // Per-component automatic mesh LOD bias (GeometryInstance3D::lod_bias). 
            // 0 forces the lowest LOD, 1 is Godot's default, higher keeps detail at greater distance. Clamped to >= 0.
            // Local render setting - never broadcasts. Multiplies with the global Display LOD threshold (effective detail ~ bias / threshold).
            // set_component_lod_bias(): wildcards supported ("*", "wheel_*"), throws when an exact (non-wildcard) component doesn't exist.
            // get_component_lod_bias(): exact component only, throws when it doesn't exist.
            bool set_component_lod_bias(const std::string& component, float bias);
            float get_component_lod_bias(const std::string& component);

            #if defined(VSDK_Client)
            // Debug wireframe overlay, to check LODs and lod bias visually: the lines follow the LOD that is actually drawn.
            // Local render setting - never broadcasts. Skinned components included.
            // set_component_wireframe(): wildcards supported ("*", "wheel_*"), throws when an exact (non-wildcard) component
            // doesn't exist. Turning it off leaves any other overlay material alone.
            // is_component_wireframe(): exact component only, throws when it doesn't exist.
            // set_wireframe_all(): every model, including ones spawned later. Overrides per-component choices, like set_debug_all.
            bool is_component_wireframe(const std::string& component);
            bool set_component_wireframe(const std::string& component, bool state);
            static bool is_wireframe_all();
            static void set_wireframe_all(bool state);
            #endif

            // Pure local application of a received blendshape value — never broadcasts, never throws (safe from RPC callbacks).
            // While `placeholder` it only stores the value, hydrate() applies it. Returns false when nothing was applied.
            bool apply_blendshape_value(const std::string& component, const std::string& blend_shape, float value);
            // server -> all clients, owning client -> server (which validates and relays)
            void broadcast_blendshape_value(const std::string& component, const std::string& blend_shape, float value);
            // Late-join accessor used by Manager::Network::send_full_state_to_peer.
            const std::unordered_map<std::string, std::unordered_map<std::string, float>>& get_blendshape_values() const { return blendshape_values; }
            void set_animation_layer_speed(int layer, float speed, bool sync = true);
            bool set_animation_layer_weight(int layer, float weight, float blend_time = 0.0f, bool sync = true);


            // Misc //
            bool play_animation_layer(int layer, const std::string& name, bool loop = true, float speed = 1.0f, float weight = 1.0f, float blend_time = 0.25f, bool sync = true);
            void stop_animation_layer(int layer, float blend_time = 0.25f, bool sync = true);
            bool set_animation_layer_filter(int layer, bool enabled, const std::vector<std::string>& bone_paths = {}, bool sync = true);
            using Surface_Material_Factory = std::function<godot::Ref<godot::Material>(godot::Ref<godot::Material>)>;
            int apply_material_shader(const std::string& component, const std::string& material, godot::Ref<godot::ShaderMaterial> shader_material);
            int apply_material_shader(const std::string& component, const std::string& material, const Surface_Material_Factory& factory);

            // Shader output proxies: hidden copies of a component seen only by one 3D rendertarget's layer.
            // Surfaces not using an output draw opaque black so they still occlude.
            void clear_material_proxies(const std::string& component, const std::string& material);
            bool apply_material_proxy(const std::string& component, const std::string& material, int layer_bit, godot::Ref<godot::Material> proxy_material);
            void sync_material_proxies();
        private:
            // Members //
            std::vector<std::pair<godot::ObjectID, godot::ObjectID>> proxy_pairs;
            static godot::Ref<godot::Material> get_occluder_material();
    };
}
