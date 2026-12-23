/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: collision_shape.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Collision Shape Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Engine/public/core.h>
#include <Vital.sandbox/Engine/public/syncable.h>


/////////////////////////////////////
// Vital: Engine: Collision_Shape //
/////////////////////////////////////

namespace Vital::Engine {
    class Collision_Shape : public godot::CollisionShape3D, public Engine::ISync_Child {
        GDCLASS(Collision_Shape, godot::CollisionShape3D)
        friend class Network;

        public:
            enum class Mesh_Ref_Mode : int {
                Single = 0,
                Children = 1
            };

            struct Mesh_Entry {
                std::string component;
                std::string type;
                godot::Transform3D xform;
            };
        private:
            // Members //
            #if defined(VSDK_Client)
            inline static bool debug_all  = false;
            inline static std::mutex mutex;
            inline static std::unordered_set<Collision_Shape*> buffer;
            inline static godot::Color debug_local_color = godot::Color(0.0f, 1.0f, 0.0f);
            inline static godot::Color debug_replicated_color = godot::Color(1.0f, 0.55f, 0.0f);
            
            godot::Ref<godot::Shape3D> current_shape;
            godot::MeshInstance3D* debug_mesh = nullptr;
            #endif
            std::vector<godot::ObjectID> mesh_children;


            // Instantiators //
            Collision_Shape();
            ~Collision_Shape() override;
            
            static void _bind_methods() {}


            // Helpers //
            #if defined(VSDK_Client)
            void refresh_debug_mesh();
            #endif
        public:
            // Internals //
            struct Internal {
                private:
                    // Helpers //
                    #if defined(VSDK_Client)
                    static void add_ring(godot::PackedVector3Array& points, float radius, float y, int plane, int segments = 24);
                    static void add_half_ring(godot::PackedVector3Array& points, float radius, float center_y, int plane, bool upper, int segments = 12);
                    #endif
                public:
                    // Constants //
                    static constexpr int MESH_REF_HEADER_SIZE = 2; // model_name, mode
                    static constexpr int MESH_REF_ENTRY_SIZE  = 8; // component, type, position xyz, rotation xyz


                    // Helpers //
                    #if defined(VSDK_Client)
                    static godot::Ref<godot::ArrayMesh> build_wireframe_mesh(const godot::Ref<godot::Shape3D>& shape, const godot::Color& color);
                    #endif
                    static godot::Ref<godot::ConvexPolygonShape3D> build_convex_shape(godot::MeshInstance3D* mesh);
                    static godot::Ref<godot::ConcavePolygonShape3D> build_concave_shape(godot::MeshInstance3D* mesh);
                    static godot::Ref<godot::Shape3D> build_shape(godot::MeshInstance3D* mesh, const std::string& type);
                    static godot::Array pack_mesh_ref(const std::string& model_name, Collision_Shape::Mesh_Ref_Mode mode, const std::vector<Collision_Shape::Mesh_Entry>& entries);
                    static bool unpack_mesh_ref(const godot::Array& params, std::string& model_name, Collision_Shape::Mesh_Ref_Mode& mode, std::vector<Collision_Shape::Mesh_Entry>& entries);
            };

            
            // Hooks //
            void _notification(int what);


            // Managers //
            static Collision_Shape* create(godot::Node3D* body, bool remote = false);
            static Collision_Shape* find_or_create(godot::Node3D* body, bool remote = false);
            static void destroy_others(godot::Node* body, Collision_Shape* keep);
            void destroy();
            void assign_shape(godot::Ref<godot::Shape3D> shape);
            void assign_shape(godot::Ref<godot::Shape3D> shape, const godot::Transform3D& xform);
            void add_mesh_child(Collision_Shape* child);
            void clear_mesh_children();

            // Server: the "mesh_ref" params this shape was built from (model asset name, mode, meshes + transforms), set by
            // set_shape_mesh. Late joiners get this small reference instead of raw geometry. Cleared when another shape is assigned.
            // TODO: Move to private ?
            godot::Array mesh_ref;


            // Checkers //
            bool is_replicated() const;
            #if defined(VSDK_Client)
            bool is_debug_visible() const;
            static bool is_debug_all();
            #endif


            // Getters //
            uint32_t get_parent_net_id() const;
            godot::Array get_mesh_ref() const;
            static Collision_Shape* find(godot::Node* body);


            // Setters //
            void set_mesh_ref(const godot::Array& params);
            #if defined(VSDK_Client)
            void set_debug_visible(bool state);
            static void set_debug_all(bool state);
            #endif
    };
}
