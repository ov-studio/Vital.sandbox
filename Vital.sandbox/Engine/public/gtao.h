/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: gtao.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 10/11/2026
     Desc: GTAO Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#if defined(VSDK_Client)
#include <Vital.sandbox/Engine/public/core.h>


//////////////////////////
// Vital: Engine: GTAO //
//////////////////////////

// TODO: Improve
namespace Vital::Engine {
    class GTAO : public godot::CompositorEffect {
        GDCLASS(GTAO, godot::CompositorEffect)

        public:
            struct Settings {
                int quality = 2;
                int denoise = 3;
                float radius = 2.0f;
                float intensity = 1.0f;
                float radius_multiplier = 1.457f;
                float falloff_range = 0.615f;
                float sample_distribution_power = 2.0f;
                float thin_occluder_compensation = 0.0f;
                float final_value_power = 2.2f;
                float depth_mip_sampling_offset = 3.30f;
                float blur = 0.5f;
                int smooth_radius = 6;
                int half_res = 1;
                bool multi_bounce = false;
            };
        private:
            // Internals //
            struct Internal {
                struct Constants {
                    int32_t viewport_size[2];
                    float pixel_size[2];
                    float depth_unpack[2];
                    float ndc_to_view_mul[2];
                    float ndc_to_view_add[2];
                    float ndc_to_view_mul_x_pixel_size[2];
                    float effect_radius;
                    float effect_falloff_range;
                    float radius_multiplier;
                    float far_cut;
                    float final_value_power;
                    float denoise_blur_beta;
                    float sample_distribution_power;
                    float thin_occluder_compensation;
                    float depth_mip_sampling_offset;
                    int32_t noise_index;
                    float intensity;
                    int32_t blur_radius;
                    int32_t full_size[2];
                    int32_t options[2];
                };
                static_assert(sizeof(Constants) == 112, "GTAO push constant block must be 112 bytes");


                // Constants //
                static constexpr const char* CONTEXT = "gtao";
                static constexpr int SLICE_COUNTS[4] = { 1, 2, 3, 9 };
                static constexpr int STEP_COUNTS[4] = { 2, 2, 3, 3 };
                static const char* const SHADER_COMMON;
                static const char* const SHADER_PREFILTER;
                static const char* const SHADER_MAIN;
                static const char* const SHADER_DENOISE;
                static const char* const SHADER_UPSAMPLE;
                static const char* const SHADER_BLUR;


                // Helpers //
                static void report(const std::string& message, bool error = false);
                static bool compile(godot::RenderingDevice* rd, const std::string& source, const char* name, godot::RID& shader, godot::RID& pipeline);
                static bool init_resources(GTAO* gtao, godot::RenderingDevice* rd);
                static bool init_main(GTAO* gtao, godot::RenderingDevice* rd, int quality);
                static void free_resources(GTAO* gtao);
            };


            // Members //
            inline static std::mutex mutex;
            inline static Settings settings;
            inline static bool enabled = false;
            inline static std::atomic<uint32_t> frame_index { 0 };

            bool ready = false;
            bool failed = false;
            bool warned_set = false;
            bool warned_normals = false;
            godot::RID sampler;
            godot::RID prefilter_shader, prefilter_pipeline;
            godot::RID main_shader[4], main_pipeline[4];
            godot::RID denoise_shader, denoise_pipeline;
            godot::RID final_shader, final_pipeline;
            godot::RID upsample_shader, upsample_pipeline;
            godot::RID blur_h_shader, blur_h_pipeline;
            godot::RID blur_v_shader, blur_v_pipeline;


            // Instantiators //
            GTAO() = default;
            ~GTAO() override = default;

            static void _bind_methods() {}
        public:
            // Hooks //
            void _notification(int what);
            void _render_callback(int32_t type, godot::RenderData* data) override;


            // Managers //
            static godot::Ref<GTAO> create();
            static void update(const std::function<void(Settings&)>& exec);
            static void reset();


            // Checkers //
            static bool is_enabled();


            // Getters //
            static Settings get_settings();


            // Setters //
            static void set_enabled(bool state);
    };
}
#endif
