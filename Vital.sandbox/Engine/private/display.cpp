/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: display.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Display Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#if defined(VSDK_Client)
#include <Vital.sandbox/Engine/public/display.h>


/////////////////////////////
// Vital: Engine: Display //
/////////////////////////////

namespace Vital::Engine {
    // Helpers //
    godot::Ref<godot::ShaderMaterial> Display::Internal::create_screen_material() {
        godot::Ref<godot::Shader> shader;
        shader.instantiate();
        shader -> set_code(SCREEN_SHADER);
        godot::Ref<godot::ShaderMaterial> material;
        material.instantiate();
        material -> set_shader(shader);
        return material;
    }

    void Display::Internal::ensure_last_frame_texture(Display* display) {
        if (!display -> last_frame.connected) {
            godot::RenderingServer::get_singleton() -> connect("frame_post_draw", godot::Callable(display, "on_frame_post_draw"));
            display -> last_frame.connected = true;
        }
        if (!display -> last_frame.texture.is_valid()) display -> last_frame.texture = godot::RenderingServer::get_singleton() -> texture_2d_placeholder_create();
        display -> last_frame.idle = 0;
        display -> last_frame.requested = true;
    }

    void Display::Internal::free_last_frame(Display* display) {
        display -> last_frame.ready = false;

        godot::RenderingServer::get_singleton() -> force_sync();
        if (display -> last_frame.texture.is_valid()) godot::RenderingServer::get_singleton() -> free_rid(display -> last_frame.texture);
        auto rd = godot::RenderingServer::get_singleton() -> get_rendering_device();
        if (rd && display -> last_frame.rid.is_valid()) rd -> free_rid(display -> last_frame.rid);
        display -> last_frame.texture = godot::RID();
        display -> last_frame.rid = godot::RID();
    }
}

namespace Vital::Engine {
    // Getters //
    godot::Vector2 Display::get_resolution() {
        return Engine::Core::get_display_server() -> window_get_size();
    }

    godot::Ref<godot::ViewportTexture> Display::get_texture() {
        return Engine::Core::get_scene_root() -> get_texture();
    }

    godot::Ref<godot::ShaderMaterial> Display::get_screen_material() {
        if (!screen_material.is_valid()) screen_material = Internal::create_screen_material();
        return screen_material;
    }

    float Display::get_lod_threshold() {
        return Engine::Core::get_scene_root() -> get_mesh_lod_threshold();
    }

    godot::RID Display::get_last_frame_texture() {
        Internal::ensure_last_frame_texture(this);
        return last_frame.ready ? last_frame.texture : godot::RID();
    }


    // Setters //
    void Display::set_lod_threshold(float threshold) {
        Engine::Core::get_scene_root() -> set_mesh_lod_threshold(std::max(0.0f, threshold));
    }


    // Misc //
    godot::RID Display::pin_last_frame_texture() {
        Internal::ensure_last_frame_texture(this);
        last_frame.pinned = true;
        return last_frame.texture;
    }

    void Display::screenshot(const std::string& base, const std::string& path) {
        auto target = Tool::to_godot_string(fmt::format("{}/{}", base, path));
        auto image = get_texture() -> get_image();
        godot::DirAccess::make_dir_recursive_absolute(target.get_base_dir());
        if (!image.is_valid()) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, "failed to capture screenshot");
        if (image -> save_png(target) != godot::OK) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, "failed to save screenshot");
    }


    // Events //
    void Display::on_frame_post_draw() {
        if (last_frame.requested.exchange(false) || last_frame.pinned) {
            last_frame.idle = 0;
            last_frame.viewport = Engine::Core::get_scene_root() -> get_viewport_rid();
            last_frame.target = last_frame.texture;
            godot::RenderingServer::get_singleton() -> call_on_render_thread(godot::Callable(this, "on_frame_copy"));
            return;
        }
        last_frame.ready = false;
        if (!last_frame.texture.is_valid() || ++last_frame.idle < Internal::LAST_FRAME_IDLE_LIMIT) return;

        godot::RID texture = last_frame.texture;
        last_frame.texture = godot::RID();
        last_frame.idle = 0;
        godot::RenderingServer::get_singleton() -> call_on_render_thread(godot::Callable(this, "on_frame_release").bind(texture));
    }

    void Display::on_frame_copy() {
        auto rd = godot::RenderingServer::get_singleton() -> get_rendering_device();
        if (!rd || !last_frame.target.is_valid()) return;
        godot::RID source = godot::RenderingServer::get_singleton() -> texture_get_rd_texture(godot::RenderingServer::get_singleton() -> viewport_get_texture(last_frame.viewport));
        if (!source.is_valid()) return;
        auto source_format = rd -> texture_get_format(source);
        if (!source_format.is_valid()) return;

        godot::Vector2i size = {(int)source_format -> get_width(), (int)source_format -> get_height()};
        if (!last_frame.rid.is_valid() || size != last_frame.size) {
            godot::Ref<godot::RDTextureFormat> format;
            format.instantiate();
            format -> set_format(source_format -> get_format());
            format -> set_width(size.x);
            format -> set_height(size.y);
            format -> set_usage_bits(static_cast<int64_t>(
                godot::RenderingDevice::TEXTURE_USAGE_SAMPLING_BIT
                | godot::RenderingDevice::TEXTURE_USAGE_CAN_COPY_TO_BIT
                | godot::RenderingDevice::TEXTURE_USAGE_CAN_COPY_FROM_BIT
            ));
            godot::Ref<godot::RDTextureView> view;
            view.instantiate();
            godot::RID created = rd -> texture_create(format, view);
            if (!created.is_valid()) return;

            godot::RenderingServer::get_singleton() -> texture_replace(last_frame.target, godot::RenderingServer::get_singleton() -> texture_rd_create(created));
            if (last_frame.rid.is_valid()) rd -> free_rid(last_frame.rid);
            last_frame.rid = created;
            last_frame.size = size;
        }
        rd -> texture_copy(source, last_frame.rid, godot::Vector3(0, 0, 0), godot::Vector3(0, 0, 0), godot::Vector3(size.x, size.y, 1), 0, 0, 0, 0);
        last_frame.ready = true;
    }

    void Display::on_frame_release(godot::RID texture) {
        if (texture.is_valid()) godot::RenderingServer::get_singleton() -> free_rid(texture);
        auto rd = godot::RenderingServer::get_singleton() -> get_rendering_device();
        if (rd && last_frame.rid.is_valid()) rd -> free_rid(last_frame.rid);
        last_frame.rid = godot::RID();
        last_frame.size = godot::Vector2i();
    }
}
#endif
