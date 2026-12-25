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

namespace Vital::Manager {
    class Network;
}

namespace Vital::Engine {
    class Model : public godot::Node3D, public Engine::ISyncable {
        GDCLASS(Model, godot::Node3D)
        friend class Network;
        friend class Manager::Network;

        public:
            // Constants //
            static constexpr int ANIM_LAYER_SOFT_MAX      = 16;
            static constexpr float LOD_NORMAL_MERGE_ANGLE = 60.0f;
            static constexpr float LOD_NORMAL_SPLIT_ANGLE = 25.0f;

            enum class Format {
                GLB,
                UNKNOWN
            };

            inline static const std::vector<Tool::Format::Descriptor<Format>> format_registry = {
                { Format::GLB, "glb", { 0x67, 0x6C, 0x54, 0x46 } }
            };

            using Models = std::unordered_map<std::string, godot::Ref<godot::PackedScene>>;
            using Surface_Material_Factory = std::function<godot::Ref<godot::Material>(godot::Ref<godot::Material>)>;


            // Members //
            inline static std::unordered_map<std::string, godot::Ref<godot::Shape3D>> shape_cache;
        private:
            // Internals //
            struct Internal {
                // Types //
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

                struct Detached_Origin {
                    uint64_t parent_id = 0;
                    int index = -1;
                };


                #if defined(VSDK_Client)
                struct Pending_Spawn {
                    godot::ObjectID placeholder;
                    int authority_peer = 1;
                };
                #endif


                // Members //
                #if defined(VSDK_Client)
                inline static bool wireframe_all = false;
                inline static godot::Ref<godot::ShaderMaterial> wireframe_material;
                inline static uint32_t spawn_generation = 0;
                inline static std::unordered_map<std::string, std::vector<Pending_Spawn>> spawn_queue;
                #endif
                inline static Models cache_loaded;
                inline static std::unordered_map<std::string, std::string> cache_hashes;
                inline static std::unordered_map<std::string, std::vector<std::function<void()>>> load_waiters;


                // Helpers //
                static godot::Ref<godot::Material> get_occluder_material();
                #if defined(VSDK_Client)
                static godot::Ref<godot::ShaderMaterial> get_wireframe_material();
                #endif
                static int get_material_index(godot::MeshInstance3D* mesh, const std::string& material);
                #if defined(VSDK_Client)
                static godot::Array build_lod_skin_pose(const godot::Ref<godot::GLTFState>& state, int skin_index);
                #endif

                template<typename T>
                static T* get_child_of_type(godot::Node* node, T*& cache) {
                    if (!node || cache) return cache;
                    if (auto result = godot::Object::cast_to<T>(node)) { cache = result; return cache; }
                    for (int i = 0; i < node -> get_child_count(); i++) {
                        if (get_child_of_type(node -> get_child(i), cache)) break;
                    }
                    return cache;
                }

                template<typename F>
                static bool apply_standard_material(godot::MeshInstance3D* mesh, int idx, F&& exec) {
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
                static bool apply_wildcard(const std::string& pattern, C&& condition, F&& exec) {
                    if (Tool::contains_wildcard(pattern)) {
                        for (const auto& name : condition()) {
                            if (Tool::match_wildcard(pattern, name)) exec(name);
                        }
                        return true;
                    }
                    return exec(pattern);
                }

                static constexpr bool resolve_sync(bool sync) {
                    #if !defined(VSDK_Client)
                    return true;
                    #else
                    return sync;
                    #endif
                }
            };


            // Members //
            std::string model_name;
            int pending_authority = 1;
            bool placeholder = false;
            godot::Skeleton3D* skeleton = nullptr;
            godot::AnimationPlayer* anim_player = nullptr;
            godot::AnimationTree* anim_tree = nullptr;
            godot::Ref<godot::AnimationNodeBlendTree> blend_tree;
            std::vector<Internal::Anim_Layer_State> anim_layers;
            std::vector<std::pair<godot::ObjectID, godot::ObjectID>> proxy_pairs;
            std::unordered_set<std::string> unsynced_keys;
            std::unordered_set<std::string> component_hidden;
            std::unordered_set<std::string> component_detached;
            std::unordered_map<std::string, godot::Transform3D> component_transforms;
            std::unordered_map<std::string, godot::MeshInstance3D*> detached_components;
            std::unordered_map<std::string, Internal::Detached_Origin> detached_origins;
            std::unordered_map<std::string, std::unordered_map<std::string, float>> blendshape_values;


            // Instantiators //
            Model() = default;
            ~Model() override = default;

            static void _bind_methods() {}


            // Helpers //
            godot::MeshInstance3D* get_component(const std::string& component);
            godot::MeshInstance3D* assert_component(const std::string& component);
            std::pair<godot::MeshInstance3D*, int> assert_material(const std::string& component, const std::string& material);
            godot::Skeleton3D* assert_skeleton();
            void assert_material_feature(int feature);
            void assert_material_flag(int flag);
            bool apply_play_animation_layer(int layer, const std::string& name, bool loop, float speed, float weight, float blend_time);
            void apply_stop_animation_layer(int layer, float blend_time);
            bool apply_set_animation_layer_weight(int layer, float weight, float blend_time);
            void apply_set_animation_layer_speed(int layer, float speed);
            void apply_set_animation_layer_filter(int layer, bool enabled, const std::vector<std::string>& bone_paths);
            void broadcast_animation_layer(int mode, int layer, const std::string& name, bool loop, float speed, float weight, float blend_time);
            void broadcast_animation_layer_filter(int layer, bool enabled, const std::vector<std::string>& bone_paths);
            bool ensure_animation_layer(int layer);
            void build_animation_tree();
            void update_animation_layers(float delta);
            bool detach_component_mesh(const std::string& name, godot::MeshInstance3D* mesh);
            void reattach_component_mesh(const std::string& name, godot::MeshInstance3D* mesh);
            bool needs_broadcast(const std::string& key, bool changed, bool sync);
        public:
            // Hooks //
            void _ready() override;
            void _notification(int what);
            void _process(double delta) override;


            // Managers //
            static bool load(const std::string& name, const std::string& base, const std::string& path);
            static bool load_from_buffer(const std::string& name, const godot::PackedByteArray& buffer);
            static void load_resource_models(const std::string& resource, const std::vector<std::string>& files);
            static bool unload(const std::string& name);
            static void unload_resource_models(const std::string& resource);
            static Model* create(const std::string& name);
            void destroy();
            void destroy_sync() override;
            #if defined(VSDK_Client)
            void hydrate(int authority_peer);
            #endif
            static void cleanup_spawned();
            void sync_component_transform(const std::string& component, bool sync = true);
            static void sync_resource_models(const std::string& resource, const std::vector<std::string>& files);
            void sync_material_proxies();
            void apply_sync(godot::Vector3 position, godot::Vector3 rotation, godot::Vector3 velocity, godot::Vector3 scale) override;
            bool apply_component_visible(const std::string& component, bool state);
            bool apply_component_rendered(const std::string& component, bool state);
            bool apply_component_transform(const std::string& component, const godot::Transform3D& transform);
            bool apply_blendshape_value(const std::string& component, const std::string& blend_shape, float value);
            int apply_material_shader(const std::string& component, const std::string& material, godot::Ref<godot::ShaderMaterial> shader_material);
            int apply_material_shader(const std::string& component, const std::string& material, const Surface_Material_Factory& factory);
            bool apply_material_proxy(const std::string& component, const std::string& material, int layer_bit, godot::Ref<godot::Material> proxy_material);
            void broadcast_component_visible(const std::string& component, bool state);
            void broadcast_component_rendered(const std::string& component, bool state);
            void broadcast_component_transform(const std::string& component, const godot::Transform3D& transform);
            void broadcast_blendshape_value(const std::string& component, const std::string& blend_shape, float value);


            // Checkers //
            static bool is_model_loaded(const std::string& name);
            bool is_sync_active() const override;
            bool is_component_visible(const std::string& component);
            bool is_component_rendered(const std::string& component);
            #if defined(VSDK_Client)
            bool is_component_wireframe(const std::string& component);
            static bool is_wireframe_all();
            #endif
            bool is_material_visible(const std::string& component, const std::string& material);
            bool is_material_feature(const std::string& component, const std::string& material, int feature);
            bool is_material_flag(const std::string& component, const std::string& material, int flag);
            bool is_animation_layer_playing(int layer) const;


            // Getters //
            Type get_sync_type() const override;
            std::string get_sync_name() const override;
            godot::Node3D* get_sync_node() override;
            static godot::Ref<godot::PackedScene> get_scene(const std::string& name);
            static godot::MeshInstance3D* get_mesh_node(godot::Node* node, const std::string& path);
            std::string get_model_name();
            uint32_t get_net_id() const;
            std::vector<std::string> get_components(bool include_all = false);
            godot::MeshInstance3D* get_component_node(const std::string& component);
            float get_component_lod_bias(const std::string& component);
            const std::unordered_set<std::string>& get_components_hidden() const;
            const std::unordered_set<std::string>& get_components_detached() const;
            const std::unordered_map<std::string, godot::Transform3D>& get_component_transforms() const;
            std::vector<std::string> get_materials(const std::string& component);
            std::vector<std::string> get_blendshapes(const std::string& component);
            float get_blendshape_value(const std::string& component, const std::string& blend_shape);
            const std::unordered_map<std::string, std::unordered_map<std::string, float>>& get_blendshape_values() const;
            std::vector<std::string> get_bones();
            godot::Vector3 get_bone_position(const std::string& bone);
            std::vector<std::string> get_animations();
            std::string get_current_animation_layer(int layer) const;
            float get_animation_layer_speed(int layer) const;
            float get_animation_layer_weight(int layer) const;
            int get_animation_layer_count() const;


            // Setters //
            void set_model_name(const std::string& name);
            bool set_component_visible(const std::string& component, bool state, bool sync = true);
            bool set_component_rendered(const std::string& component, bool state, bool sync = true);
            bool set_component_lod_bias(const std::string& component, float bias);
            #if defined(VSDK_Client)
            bool set_component_wireframe(const std::string& component, bool state);
            static void set_wireframe_all(bool state);
            #endif
            bool set_material_visible(const std::string& component, const std::string& material, bool state);
            bool set_material_feature(const std::string& component, const std::string& material, int feature, bool state);
            bool set_material_flag(const std::string& component, const std::string& material, int flag, bool state);
            bool set_blendshape_value(const std::string& component, const std::string& blend_shape, float value, bool sync = true);
            void set_animation_layer_speed(int layer, float speed, bool sync = true);
            bool set_animation_layer_weight(int layer, float weight, float blend_time = 0.0f, bool sync = true);
            bool set_animation_layer_filter(int layer, bool enabled, const std::vector<std::string>& bone_paths = {}, bool sync = true);


            // Misc //
            bool play_animation_layer(int layer, const std::string& name, bool loop = true, float speed = 1.0f, float weight = 1.0f, float blend_time = 0.25f, bool sync = true);
            void stop_animation_layer(int layer, float blend_time = 0.25f, bool sync = true);
            void clear_material_proxies(const std::string& component, const std::string& material);
            void collect_mesh_nodes(godot::Node* node, std::vector<std::string>& out, const std::string& current_path);
            static std::vector<std::string> filter_resource_models(const std::string& resource, const std::vector<std::string>& files);
            #if defined(VSDK_Client)
            static void queue_spawn(const std::string& name, godot::ObjectID placeholder, int authority_peer = 1);
            static void flush_spawn_queue(const std::string& loaded_name);
            static void flush_ready_spawns();
            static void clear_spawn_queue(const std::string& loaded_name);
            static void clear_spawn_queue_prefix(const std::string& prefix);
            #endif


            // Events //
            static void on_connected();
            static void on_loaded(const std::string& name, std::function<void()> exec);
    };
}
