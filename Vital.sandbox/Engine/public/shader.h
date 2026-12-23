/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: shader.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 22/08/2026
     Desc: Shader Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#if defined(VSDK_Client)
#include <Vital.sandbox/Engine/public/core.h>


////////////////////////////
// Vital: Engine: Shader //
////////////////////////////

namespace Vital::Engine {
    class Rendertarget;
    class Shader {
        public:
            enum class Mode {
                Spatial,
                CanvasItem,
                Postprocess
            };


            // Constants //
            inline static const std::vector<std::pair<std::string, Mode>> mode_registry = {
                { "CANVAS_ITEM",   Mode::CanvasItem   },
                { "SPATIAL",       Mode::Spatial      },
                { "POST_PROCESS",  Mode::Postprocess  }
            };
        private:
            // Internals //
            struct Internal {
                // Constants //
                static constexpr const char* SENTINEL             = "vsdk_sentinel";  // uniform that only survives a successful compile
                static constexpr int INCLUDE_MAX_DEPTH            = 8;               // nesting limit of #include expansion
                inline static const std::string INCLUDE_DIRECTIVE = "#include";      // line prefix that pulls in another file
                inline static const std::string OUTPUT_TOKEN      = "VSDK_OUT";      // call that declares a named output


                struct Entry_Point {
                    std::string signature;
                    std::string usage;
                };

                struct Output_Call {
                    size_t begin = 0;
                    size_t end = 0;
                    std::string name;
                    std::string expr;
                };


                struct Postprocess {
                    godot::ObjectID quad_id;
                    godot::Ref<godot::ShaderMaterial> material;
                    uint64_t last_frame = UINT64_MAX;
                };


                // Members //
                inline static std::vector<Shader*> postprocess_registry;

                
                // Helpers //
                static std::string inject_sentinel(const std::string& src, Mode mode);
                static std::string resolve_includes(const std::string& base, const std::string& path, const std::string& raw);
                static std::string build_source(const std::string& raw, Mode mode, const std::string& active_output = "");
                static bool validate_compiled(godot::Ref<godot::Shader>& shader);
                static std::vector<std::string> scan_outputs(const std::string& raw);
                static std::string rewrite_outputs(const std::string& src, Mode mode, const std::string& active_output);
                static std::string apply_output_render_modes(const std::string& src);
                static std::vector<Output_Call> find_output_calls(const std::string& src);
                static bool is_ident_char(char c);
                static std::string trim_copy(const std::string& value);
                static std::string to_lower(std::string value);
                static int texture_slot_for_uniform(const std::string& raw);
                static godot::MeshInstance3D* get_postprocess_quad(const Shader* instance);
                static void postprocess_init(Shader* instance);
                static void postprocess_free(Shader* instance);
                static void postprocess_draw(Shader* instance);
                static void postprocess_flush();
                static void prune_surface_materials(Shader* instance);
                static bool apply_param(Shader* instance, const std::string& name, const godot::Variant& value);
                static godot::Ref<godot::ShaderMaterial> build_surface_clone(Shader* instance, godot::Ref<godot::Shader> source, godot::Ref<godot::Material> original);
            };

            struct Draw_Clone_Pool {
                std::vector<godot::Ref<godot::ShaderMaterial>> clones;
                size_t used = 0;
                uint64_t last_frame = UINT64_MAX;
                godot::Ref<godot::ShaderMaterial> next(godot::Ref<godot::Shader> shader, godot::Ref<godot::ShaderMaterial> source);
                void clear() { clones.clear(); used = 0; last_frame = UINT64_MAX; }
            };

            struct Output {
                std::string name;
                godot::Ref<godot::Shader> shader;
                godot::ObjectID rendertarget_id;
                Draw_Clone_Pool pool;
            };


            // Members //
            godot::Ref<godot::Shader> shader;
            godot::Ref<godot::ShaderMaterial> material;
            Mode mode = Mode::CanvasItem;
            std::vector<godot::Ref<godot::ShaderMaterial>> surface_materials;
            Internal::Postprocess postprocess;
            Draw_Clone_Pool draw_pool;
            std::vector<Output> outputs;


            // Instantiators //
            Shader() = default;
            ~Shader() = default;
        public:
            // Managers //
            static Shader* create(const std::string& base, const std::string& path, Mode mode = Mode::CanvasItem);
            static Shader* create_from_raw(const std::string& raw, Mode mode = Mode::CanvasItem);
            void destroy();
            void draw();
            static void flush();


            // Checkers //
            bool has_output(const std::string& name) const;


            // Getters //
            Mode get_mode() const;
            std::string get_code() const;
            godot::Ref<godot::ShaderMaterial> get_material() const;
            size_t get_output_count() const;
            std::vector<std::string> get_output_names() const;
            Rendertarget* get_output_target(size_t index) const;


            // Setters //
            bool set_param(const std::string& name, const godot::Variant& value);
            bool set_param_rid(const std::string& name, godot::RID texture);
            bool set_param_texture(const std::string& name, godot::Ref<godot::Texture2D> texture);
            bool set_param_viewport_texture(const std::string& name, godot::Ref<godot::ViewportTexture> texture);
            bool set_output(const std::string& name, Rendertarget* rendertarget);


            // Misc //
            godot::Ref<godot::ShaderMaterial> create_surface_material(godot::Ref<godot::Material> original);
            godot::Ref<godot::ShaderMaterial> create_output_surface_material(size_t index, godot::Ref<godot::Material> original);
            godot::Ref<godot::ShaderMaterial> snapshot_draw_material();
            godot::Ref<godot::ShaderMaterial> snapshot_output_material(size_t index);
    };
}
#endif