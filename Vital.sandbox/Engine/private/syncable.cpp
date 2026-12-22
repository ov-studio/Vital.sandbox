/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Engine: syncable.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: ISyncable Utilities
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Engine/public/syncable.h>
#include <Vital.sandbox/Engine/public/world.h>
#include <Vital.sandbox/Manager/public/network.h>


///////////////////////////////
// Vital: Engine: ISyncable //
///////////////////////////////

namespace Vital::Engine {
    // Internals //
    float ISyncable::Internal::read_f32(const godot::PackedByteArray& buffer, int offset) {
        uint32_t raw = (uint8_t)buffer[offset]
                     | ((uint8_t)buffer[offset + 1] << 8)
                     | ((uint8_t)buffer[offset + 2] << 16)
                     | ((uint8_t)buffer[offset + 3] << 24);
        float value;
        std::memcpy(&value, &raw, 4);
        return value;
    }

    uint16_t ISyncable::Internal::read_u16(const godot::PackedByteArray& buffer, int offset) {
        return (uint8_t)buffer[offset] | ((uint8_t)buffer[offset + 1] << 8);
    }

    uint32_t ISyncable::Internal::read_u32(const godot::PackedByteArray& buffer, int offset) {
        return (uint8_t)buffer[offset]
             | ((uint8_t)buffer[offset + 1] << 8)
             | ((uint8_t)buffer[offset + 2] << 16)
             | ((uint8_t)buffer[offset + 3] << 24);
    }

    void ISyncable::Internal::write_f32(godot::PackedByteArray& buffer, int offset, float value) {
        uint32_t raw;
        std::memcpy(&raw, &value, 4);
        write_u32(buffer, offset, raw);
    }

    void ISyncable::Internal::write_u16(godot::PackedByteArray& buffer, int offset, uint16_t value) {
        buffer[offset] = value & 0xFF;
        buffer[offset + 1] = (value >> 8) & 0xFF;
    }

    void ISyncable::Internal::write_u32(godot::PackedByteArray& buffer, int offset, uint32_t value) {
        buffer[offset] = value & 0xFF;
        buffer[offset + 1] = (value >> 8) & 0xFF;
        buffer[offset + 2] = (value >> 16) & 0xFF;
        buffer[offset + 3] = (value >> 24) & 0xFF;
    }

    void ISyncable::Internal::send_world_sync(const char* method, uint32_t net_id, int value) {
        #if !defined(VSDK_Client)
            Manager::Network::rpc(true, method, (int)net_id, value);
        #else
            Manager::Network::rpc_id(false, 1, method, (int)net_id, value);
        #endif
    }
}

namespace Vital::Engine {
    // Helpers //
    bool ISyncable::has_sync_moved(const godot::Vector3& position, const godot::Vector3& rotation, const godot::Vector3& scale) const {
        return (
            (position - sync_last_position).length() > MOVE_EPSILON ||
            (rotation - sync_last_rotation).length() > MOVE_EPSILON ||
            (scale - sync_last_scale).length() > MOVE_EPSILON
        );
    }

    void ISyncable::sync_push_snapshot(godot::Vector3 position, godot::Vector3 rotation, godot::Vector3 velocity) {
        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        const double arrival_gap = now - real_arrival_time;
        const double sent_gap = static_cast<int16_t>(static_cast<uint16_t>(sync_rx_stamp - sync_last_stamp)) / 1000.0;
        const bool resync = !interp_ready || arrival_gap > RESYNC_GAP_THRESHOLD || std::abs(sent_gap - arrival_gap) > RESYNC_GAP_THRESHOLD;
        const Snapshot* newest = snap_count > 0 ? &snap_buf[(snap_head + SNAPSHOT_COUNT - 1) % SNAPSHOT_COUNT] : nullptr;
        double time = now;

        if (resync) {
            snap_head = 0;
            snap_count = 0;
            jitter_idx = 0;
            jitter_count = 0;
            sync_remote_time = 0.0;
            sync_clock_offset = now;
            target_delay = adaptive_delay = 2.0f * interp_step;
            interp_ready = true;
        }
        else {
            if (sent_gap <= 0.0) return;
            sync_remote_time += sent_gap;
            const double sample = now - sync_remote_time;
            if (sample < sync_clock_offset) sync_clock_offset = sample;
            else sync_clock_offset += (sample - sync_clock_offset) * 0.02;
            time = sync_remote_time + sync_clock_offset;
            if (newest) time = std::max(time, newest -> time + 0.001);

            jitter_intervals[jitter_idx] = static_cast<float>(sample - sync_clock_offset);
            jitter_idx = (jitter_idx + 1) % JITTER_WINDOW;
            if (jitter_count < JITTER_WINDOW) jitter_count++;
            float mean = 0.0f, variance = 0.0f;
            for (int i = 0; i < jitter_count; i++) mean += jitter_intervals[i];
            mean /= (float)jitter_count;
            for (int i = 0; i < jitter_count; i++) variance += (jitter_intervals[i] - mean) * (jitter_intervals[i] - mean);
            const float stddev = (jitter_count > 1) ? std::sqrt(variance / (float)(jitter_count - 1)) : 0.0f;
            const float floor_delay = 2.0f * interp_step;
            target_delay = std::clamp(floor_delay + mean + sync_config.jitter_margin * stddev, floor_delay, std::max(floor_delay, sync_config.buffer_delay_max));
        }

        sync_last_stamp = sync_rx_stamp;
        real_arrival_time = now;
        Snapshot& slot = snap_buf[snap_head];
        slot.position = position;
        slot.rotation = rotation;
        slot.velocity = velocity;
        slot.time = time;
        snap_head = (snap_head + 1) % SNAPSHOT_COUNT;
        if (snap_count < SNAPSHOT_COUNT) snap_count++;
    }

    void ISyncable::interp_process(double delta, godot::Vector3& out_position, godot::Vector3& out_rotation) {
        if (!interp_ready || snap_count == 0) return;

        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        snap_play += delta;
        if (snap_play < 0.0 || std::abs(now - snap_play) > 0.1) snap_play = now;
        else snap_play += (now - snap_play) * 0.05;
        const float step = static_cast<float>(delta);
        adaptive_delay += std::clamp(target_delay - adaptive_delay, -0.05f * step, 0.25f * step);
        const double render_time = snap_play - adaptive_delay;

        const Snapshot* before = nullptr;
        const Snapshot* after = nullptr;
        for (int i = 0; i < snap_count; i++) {
            int idx = (snap_head - snap_count + i + SNAPSHOT_COUNT) % SNAPSHOT_COUNT;
            const Snapshot& s = snap_buf[idx];
            if (s.time <= render_time) before = &s;
            else if (!after) after = &s;
        }
        if (!before && !after) return;
        if (!before) {
            out_position = after -> position;
            out_rotation = after -> rotation;
            return;
        }
        if (!after) {
            if (before -> velocity.length() > VEL_THRESHOLD) {
                const float extra = std::min(static_cast<float>(render_time - before -> time), std::max(3.0f * interp_step, 0.1f));
                out_position = before -> position + before -> velocity * extra;
            }
            else out_position = before -> position;
            out_rotation = before -> rotation;
            return;
        }

        double from = before -> time;
        if (before -> velocity.length() <= VEL_THRESHOLD && after -> time - from > 3.0 * interp_step) from = after -> time - interp_step;
        const double span = after -> time - from;
        const float t = span > 0.0 ? std::clamp(static_cast<float>((render_time - from) / span), 0.0f, 1.0f) : 1.0f;
        if (before -> position.distance_to(after -> position) > sync_config.snap_threshold) {
            out_position = after -> position;
            out_rotation = after -> rotation;
        }
        else {
            out_position = before -> position.lerp(after -> position, t);
            static constexpr float DEG2RAD = 3.14159265358979323846f / 180.0f;
            static constexpr float RAD2DEG = 180.0f / 3.14159265358979323846f;
            godot::Quaternion q_before = godot::Basis::from_euler(before -> rotation * DEG2RAD).get_quaternion();
            godot::Quaternion q_after = godot::Basis::from_euler(after -> rotation * DEG2RAD).get_quaternion();
            godot::Quaternion q_interp = q_before.slerp(q_after, t);
            out_rotation = godot::Basis(q_interp).get_euler() * RAD2DEG;
        }
    }

    #if !defined(VSDK_Client)
    void ISyncable::apply_parent(godot::Node* parent_node) {
        godot::Node3D* self_node = get_sync_node();
        if (!self_node) return;

        uint32_t parent_net_id = 0;
        godot::Node* target = Engine::Core::get_singleton();
        if (parent_node && parent_node != target) {
            if (auto syncable = dynamic_cast<ISyncable*>(parent_node)) {
                parent_net_id = syncable -> get_net_id();
                target = parent_node;
            }
        }
        auto previous_dimension = Engine::World::get_dimension(self_node);
        auto previous_interior = Engine::World::get_interior(self_node);
        if (self_node -> get_parent() != target) self_node -> reparent(target, true);
        int captured_dimension = (target == Engine::Core::get_singleton()) ? previous_dimension : Engine::World::INHERIT;
        int captured_interior = (target == Engine::Core::get_singleton()) ? previous_interior : Engine::World::INHERIT;
        Engine::World::set_dimension(self_node, captured_dimension);
        Engine::World::set_interior(self_node, captured_interior);
        sync_parent_net_id = parent_net_id;
        sync_last_position = get_sync_position();
        sync_last_rotation = get_sync_rotation();
        sync_last_velocity = godot::Vector3();
        sync_sleeping = false;

        uint32_t captured_net_id = net_id;
        uint32_t captured_parent_id = parent_net_id;
        godot::ObjectID captured_oid = godot::ObjectID(self_node -> get_instance_id());
        Engine::Core::get_singleton() -> enqueue([captured_net_id, captured_parent_id, captured_oid, captured_dimension, captured_interior]() {
            Manager::Network::rpc(false, "on_reparent_entity", (int)captured_net_id, (int)captured_parent_id);
            Manager::Network::rpc(false, "on_sync_dimension", (int)captured_net_id, captured_dimension);
            Manager::Network::rpc(false, "on_sync_interior", (int)captured_net_id, captured_interior);
            auto node = godot::Object::cast_to<godot::Node3D>(godot::ObjectDB::get_instance(captured_oid));
            if (!node) return;

            auto syncable = dynamic_cast<ISyncable*>(node);
            if (!syncable || syncable -> get_net_id() != captured_net_id) return;
            if (syncable -> get_sync_authority() > 1) syncable -> sync_force_transform();
        });
    }
    #endif


    // Managers //
    void ISyncable::reset_sync_state() {
        snap_head = 0;
        snap_count = 0;
        snap_play = -1.0;
        interp_ready = false;
        real_arrival_time = -1.0;
        jitter_idx = 0;
        jitter_count = 0;
        adaptive_delay = BUFFER_DELAY;
        sync_dirty = false;
        sync_received = false;
        for (int i = 0; i < JITTER_WINDOW; i++) jitter_intervals[i] = 0.0f;
    }

    void ISyncable::sync_process(double delta) {
        if (!is_sync_active() || !interp_ready || net_id == 0) return;
        if (Manager::Network::get_singleton() -> get_peer_id() == sync_authority) return;
        auto node = get_sync_node();
        if (!node) return;
        
        godot::Vector3 out_position, out_rotation;
        interp_process(delta, out_position, out_rotation);
        if (sync_parent_net_id != 0) node -> set_position(out_position);
        else node -> set_global_position(out_position);
        node -> set_rotation_degrees(out_rotation);
    }

    void ISyncable::sync_dimension(int dimension) {
        if (is_replicated()) Internal::send_world_sync("on_sync_dimension", net_id, dimension);
    }

    void ISyncable::sync_interior(int interior) {
        if (is_replicated()) Internal::send_world_sync("on_sync_interior", net_id, interior);
    }

    #if !defined(VSDK_Client)
    void ISyncable::sync_force_transform() {
        godot::Vector3 current_position = get_sync_position();
        godot::Vector3 current_rotation = get_sync_rotation();
        godot::Vector3 current_scale = get_sync_scale();
        if (net_id == 0) {
            sync_force_pending = ForceTransform{ current_position, current_rotation, current_scale };
            return;
        }

        godot::Vector3 current_velocity = godot::Vector3();
        godot::PackedByteArray buf;
        sync_last_position = current_position;
        sync_last_rotation = current_rotation;
        sync_last_velocity = current_velocity;
        sync_last_scale = current_scale;
        sync_sleeping = false;
        sync_accum = 0.0f;
        buf.resize(8 + SYNC_PACKET_MAX);
        int written = encode_entry(buf, 8, net_id, clock_stamp(), current_position, current_rotation, current_velocity, current_scale);
        if (written <= 0) return;

        buf.resize(8 + written);
        Internal::write_u32(buf, 0, Internal::FORCE_SYNC_MAGIC);
        Internal::write_u32(buf, 4, (uint32_t)written);
        Manager::Network::get_singleton() -> broadcast_sync(buf);
        if (sync_authority > 1) Manager::Network::rpc(true, "on_force_transform", (int)net_id, current_position, current_rotation, current_scale);
    }

    void ISyncable::flush_force_transform() {
        if (!sync_force_pending.has_value()) return;
        if (sync_authority <= 1) {
            sync_force_pending.reset();
            return;
        }

        Manager::Network::rpc(false, "on_force_transform", (int)net_id, sync_force_pending -> position, sync_force_pending -> rotation, sync_force_pending -> scale);
        sync_force_pending.reset();
    }
    #endif


    // Getters //
    godot::Vector3 ISyncable::get_sync_position() const {
        auto node = const_cast<ISyncable*>(this) -> get_sync_node();
        if (!node || !node -> is_inside_tree()) return godot::Vector3();
        if (sync_parent_net_id != 0) return node -> get_position();
        return node -> get_global_position();
    }

    godot::Vector3 ISyncable::get_sync_rotation() const {
        auto node = const_cast<ISyncable*>(this) -> get_sync_node();
        if (!node || !node -> is_inside_tree()) return godot::Vector3();
        return node -> get_rotation_degrees();
    }

    godot::Vector3 ISyncable::get_sync_scale() const {
        auto node = const_cast<ISyncable*>(this) -> get_sync_node();
        if (!node || !node -> is_inside_tree()) return godot::Vector3(1, 1, 1);
        return node -> get_scale();
    }

    #if !defined(VSDK_Client)
    uint32_t ISyncable::get_parent_net_id() const {
        auto self_node = const_cast<ISyncable*>(this) -> get_sync_node();
        if (!self_node || !self_node -> is_inside_tree()) return 0;
        return Engine::get_parent_net_id(self_node);
    }
    #endif


    // Setters //
    #if !defined(VSDK_Client)
    void ISyncable::set_syncer(int peer_id) {
        if (net_id == 0) return;
        sync_authority = peer_id;
        sync_sleeping = false;
        reset_sync_state();
        if (!sync_registered) return;

        Manager::Network::rpc(true, "on_set_authority", (int)net_id, sync_authority);
    }

    void ISyncable::set_parent(godot::Node3D* parent_node) {
        godot::Node3D* self_node = get_sync_node();
        if (!self_node) return;

        Engine::Core::get_singleton() -> execute_when_ready(self_node, parent_node, [](godot::Node3D* self_n, godot::Node* parent) {
            if (auto syncable = dynamic_cast<ISyncable*>(self_n)) syncable -> apply_parent(parent);
        });
    }
    #endif


    // Misc //
    uint16_t ISyncable::clock_stamp() {
        return static_cast<uint16_t>(godot::Engine::get_singleton() -> get_physics_frames() * 1000 / godot::Engine::get_singleton() -> get_physics_ticks_per_second());
    }

    int ISyncable::encode_entry(godot::PackedByteArray& buffer, int offset, uint32_t id, uint16_t stamp, godot::Vector3 position, godot::Vector3 rotation, godot::Vector3 velocity, godot::Vector3 scale) {
        if (!position.is_finite() || !rotation.is_finite() || !velocity.is_finite() || !scale.is_finite()) return 0;
        uint16_t mask = Internal::MASK_TRANSFORM;
        if (std::abs(velocity.x) > SYNC_VEL_EPSILON) mask |= Internal::MASK_VX;
        if (std::abs(velocity.y) > SYNC_VEL_EPSILON) mask |= Internal::MASK_VY;
        if (std::abs(velocity.z) > SYNC_VEL_EPSILON) mask |= Internal::MASK_VZ;
        if (std::abs(scale.x - 1.0f) > SYNC_SCALE_EPSILON) mask |= Internal::MASK_SX;
        if (std::abs(scale.y - 1.0f) > SYNC_SCALE_EPSILON) mask |= Internal::MASK_SY;
        if (std::abs(scale.z - 1.0f) > SYNC_SCALE_EPSILON) mask |= Internal::MASK_SZ;

        Internal::write_u32(buffer, offset, id);
        Internal::write_u16(buffer, offset + 4, mask);
        Internal::write_u16(buffer, offset + 6, stamp);
        int cursor = offset + 8;
        const float values[] = { position.x, position.y, position.z, rotation.x, rotation.y, rotation.z, velocity.x, velocity.y, velocity.z, scale.x, scale.y, scale.z };
        for (int i = 0; i < 12; i++) {
            if (!(mask & (1 << i))) continue;
            Internal::write_f32(buffer, cursor, values[i]);
            cursor += 4;
        }
        return cursor - offset;
    }

    int ISyncable::decode_entry(const godot::PackedByteArray& buffer, int offset, int buf_size, uint32_t& out_id, uint16_t& out_stamp, godot::Vector3& out_position, godot::Vector3& out_rotation, godot::Vector3& out_velocity, godot::Vector3& out_scale) {
        if (offset + 8 > buf_size) return -1;
        out_id = Internal::read_u32(buffer, offset);
        const uint16_t mask = Internal::read_u16(buffer, offset + 4);
        if ((mask & Internal::MASK_TRANSFORM) != Internal::MASK_TRANSFORM) return -1;
        
        out_stamp = Internal::read_u16(buffer, offset + 6);
        int cursor = offset + 8;
        float values[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1 };
        for (int i = 0; i < 12; i++) {
            if (!(mask & (1 << i))) continue;
            if (cursor + 4 > buf_size) return -1;
            values[i] = Internal::read_f32(buffer, cursor);
            if (!std::isfinite(values[i])) return -1;
            cursor += 4;
        }
        out_position = godot::Vector3(values[0], values[1], values[2]);
        out_rotation = godot::Vector3(values[3], values[4], values[5]);
        out_velocity = godot::Vector3(values[6], values[7], values[8]);
        out_scale = godot::Vector3(values[9], values[10], values[11]);
        return cursor - offset;
    }
}