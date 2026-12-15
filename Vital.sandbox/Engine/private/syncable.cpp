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

// TODO: Improve
namespace Vital::Engine {
    float ISyncable::Internal::read_f32(const godot::PackedByteArray& buffer, int offset) {
        uint32_t raw = (uint8_t)buffer[offset]
                     | ((uint8_t)buffer[offset+1] << 8)
                     | ((uint8_t)buffer[offset+2] << 16)
                     | ((uint8_t)buffer[offset+3] << 24);
        float value; std::memcpy(&value, &raw, 4); return value;
    }

    uint16_t ISyncable::Internal::read_u16(const godot::PackedByteArray& buffer, int offset) {
        return (uint8_t)buffer[offset] | ((uint8_t)buffer[offset+1] << 8);
    }

    uint32_t ISyncable::Internal::read_u32(const godot::PackedByteArray& buffer, int offset) {
        return (uint8_t)buffer[offset]
             | ((uint8_t)buffer[offset+1] << 8)
             | ((uint8_t)buffer[offset+2] << 16)
             | ((uint8_t)buffer[offset+3] << 24);
    }

    void ISyncable::Internal::write_f32(godot::PackedByteArray& buffer, int offset, float value) {
        uint32_t raw; std::memcpy(&raw, &value, 4); write_u32(buffer, offset, raw);
    }

    void ISyncable::Internal::write_u16(godot::PackedByteArray& buffer, int offset, uint16_t value) {
        buffer[offset]   =  value       & 0xFF;
        buffer[offset+1] = (value >> 8) & 0xFF;
    }

    void ISyncable::Internal::write_u32(godot::PackedByteArray& buffer, int offset, uint32_t value) {
        buffer[offset]   =  value        & 0xFF;
        buffer[offset+1] = (value >>  8) & 0xFF;
        buffer[offset+2] = (value >> 16) & 0xFF;
        buffer[offset+3] = (value >> 24) & 0xFF;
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
    void ISyncable::sync_push_snapshot(godot::Vector3 pos, godot::Vector3 rot, godot::Vector3 vel) {
        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        const double arrival_gap = now - real_arrival_time;
        const double sent_gap = static_cast<int16_t>(static_cast<uint16_t>(sync_rx_stamp - sync_last_stamp)) / 1000.0;
        // Start over on the first snapshot, after silence, or when the sender's clock changed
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
            if (sent_gap <= 0.0) return; // repeat of a snapshot that is already buffered
            sync_remote_time += sent_gap;
            // Snapshots are placed by when they were sent, so uneven arrival doesn't become uneven movement.
            // The offset follows the fastest arrivals at once and slower ones gradually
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
            // Two send intervals keep a snapshot ahead of the render time even when one is skipped
            const float floor_delay = 2.0f * interp_step;
            target_delay = std::clamp(floor_delay + mean + sync_config.jitter_margin * stddev, floor_delay, std::max(floor_delay, sync_config.buffer_delay_max));
        }

        sync_last_stamp = sync_rx_stamp;
        real_arrival_time = now;
        Snapshot& slot = snap_buf[snap_head];
        slot.pos = pos;
        slot.rot = rot;
        slot.vel = vel;
        slot.time = time;
        snap_head = (snap_head + 1) % SNAPSHOT_COUNT;
        if (snap_count < SNAPSHOT_COUNT) snap_count++;
    }

    void ISyncable::interp_process(double delta, godot::Vector3& out_pos, godot::Vector3& out_rot) {
        if (!interp_ready || snap_count == 0) return;

        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        snap_play += delta;
        if (snap_play < 0.0 || std::abs(now - snap_play) > 0.1) snap_play = now;
        else snap_play += (now - snap_play) * 0.05;
        // The delay changes slowly: a jump in it would show as a jump in position
        const float step = static_cast<float>(delta);
        adaptive_delay += std::clamp(target_delay - adaptive_delay, -0.05f * step, 0.25f * step);
        const double render_time = snap_play - adaptive_delay;

        const Snapshot* before = nullptr;
        const Snapshot* after  = nullptr;
        for (int i = 0; i < snap_count; i++) {
            int idx = (snap_head - snap_count + i + SNAPSHOT_COUNT) % SNAPSHOT_COUNT;
            const Snapshot& s = snap_buf[idx];
            if (s.time <= render_time) before = &s;
            else if (!after) after = &s;
        }

        if (!before && !after) return;
        if (!before) {
            out_pos = after -> pos;
            out_rot = after -> rot;
            return;
        }

        if (!after) {
            // Ran out of snapshots: carry on at the last velocity for a short while
            if (before -> vel.length() > VEL_THRESHOLD) {
                const float extra = std::min(static_cast<float>(render_time - before -> time), std::max(3.0f * interp_step, 0.1f));
                out_pos = before -> pos + before -> vel * extra;
            }
            else out_pos = before -> pos;
            out_rot = before -> rot;
            return;
        }

        double from = before -> time;
        // An entity that was at rest sent nothing in between: don't start moving it early
        if (before -> vel.length() <= VEL_THRESHOLD && after -> time - from > 3.0 * interp_step) from = after -> time - interp_step;
        const double span = after -> time - from;
        const float t = span > 0.0 ? std::clamp(static_cast<float>((render_time - from) / span), 0.0f, 1.0f) : 1.0f;
        if (before -> pos.distance_to(after -> pos) > sync_config.snap_threshold) {
            out_pos = after -> pos;
            out_rot = after -> rot;
        }
        else {
            out_pos = before -> pos.lerp(after -> pos, t);
            static constexpr float DEG2RAD = 3.14159265358979323846f / 180.0f;
            static constexpr float RAD2DEG = 180.0f / 3.14159265358979323846f;
            godot::Quaternion q_before = godot::Basis::from_euler(before -> rot * DEG2RAD).get_quaternion();
            godot::Quaternion q_after  = godot::Basis::from_euler(after  -> rot * DEG2RAD).get_quaternion();
            godot::Quaternion q_interp = q_before.slerp(q_after, t);
            out_rot = godot::Basis(q_interp).get_euler() * RAD2DEG;
        }
    }

    bool ISyncable::has_sync_moved(const godot::Vector3& pos, const godot::Vector3& rot, const godot::Vector3& scale) const {
        constexpr float MOVE_EPSILON = 0.001f;
        return (
            (pos - sync_last_pos).length() > MOVE_EPSILON || 
            (rot - sync_last_rot).length() > MOVE_EPSILON || 
            (scale - sync_last_scale).length() > MOVE_EPSILON
        );
    }

    #if !defined(VSDK_Client)
    void ISyncable::apply_parent(godot::Node* parent_node) {
        auto core = Engine::Core::get_singleton();
        if (!core) return;
        godot::Node3D* self_node = get_sync_node();
        if (!self_node) return;

        uint32_t parent_net_id = 0;
        godot::Node* target     = core;
        if (parent_node && parent_node != target) {
            if (auto syncable = dynamic_cast<ISyncable*>(parent_node)) {
                parent_net_id = syncable -> get_net_id();
                target = parent_node;
            }
        }
        auto previous_dimension = Engine::World::get_dimension(self_node);
        auto previous_interior = Engine::World::get_interior(self_node);
        if (self_node -> get_parent() != target) self_node -> reparent(target, true);
        int captured_dimension = (target == core) ? previous_dimension : Engine::World::INHERIT;
        int captured_interior = (target == core) ? previous_interior : Engine::World::INHERIT;
        Engine::World::set_dimension(self_node, captured_dimension);
        Engine::World::set_interior(self_node, captured_interior);
        sync_parent_net_id = parent_net_id;
        sync_last_pos = get_sync_position(); 
        sync_last_rot = get_sync_rotation();
        sync_last_vel = godot::Vector3();
        sync_sleeping = false;

        uint32_t captured_net_id    = net_id;
        uint32_t captured_parent_id = parent_net_id;
        godot::ObjectID captured_oid = godot::ObjectID(self_node -> get_instance_id());
        core -> enqueue([captured_net_id, captured_parent_id, captured_oid, captured_dimension, captured_interior]() {
            Manager::Network::rpc(false, "_reparent_entity", (int)captured_net_id, (int)captured_parent_id);
            Manager::Network::rpc(false, "_sync_dimension", (int)captured_net_id, captured_dimension);
            Manager::Network::rpc(false, "_sync_interior", (int)captured_net_id, captured_interior);
            auto node = godot::Object::cast_to<godot::Node3D>(godot::ObjectDB::get_instance(captured_oid));
            if (!node) return;
            
            auto syncable = dynamic_cast<ISyncable*>(node);
            if (!syncable || syncable -> get_net_id() != captured_net_id) return;
            if (syncable -> get_sync_authority() > 1) syncable -> force_transform_broadcast();
        });
    }
    #endif


    // Managers //
    void ISyncable::on_sync_process(double delta) {
        if (!is_sync_active() || !interp_ready || net_id == 0) return;
        auto net = Manager::Network::get_singleton();
        if (net && net -> get_peer_id() == sync_authority) return;
        auto node = get_sync_node();
        if (!node) return;
        
        godot::Vector3 out_pos, out_rot;
        interp_process(delta, out_pos, out_rot);
        if (sync_parent_net_id != 0) node -> set_position(out_pos);
        else node -> set_global_position(out_pos);
        node -> set_rotation_degrees(out_rot);
    }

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

    // Server broadcasts to everyone, a client reports to the server (which validates and relays)
    static void send_world_sync(const char* method, uint32_t net_id, int value) {
        #if !defined(VSDK_Client)
        Manager::Network::rpc(true, method, (int)net_id, value);
        #else
        Manager::Network::rpc_id(false, 1, method, (int)net_id, value);
        #endif
    }

    void ISyncable::sync_dimension(int dimension) {
        if (is_replicated()) Internal::send_world_sync("_sync_dimension", net_id, dimension);
    }

    void ISyncable::sync_interior(int interior) {
        if (is_replicated()) Internal::send_world_sync("_sync_interior", net_id, interior);
    }

    #if !defined(VSDK_Client)
    void ISyncable::force_transform_broadcast() {
        godot::Vector3 cur_pos = get_sync_position();
        godot::Vector3 cur_rot = get_sync_rotation();
        godot::Vector3 cur_scale = get_sync_scale();
        if (net_id == 0) {
            pending_force_transform = PendingForceTransform{ cur_pos, cur_rot, cur_scale };
            return;
        }

        godot::Vector3 cur_vel = godot::Vector3();
        godot::PackedByteArray buf;
        sync_last_pos = cur_pos;
        sync_last_rot = cur_rot;
        sync_last_vel = cur_vel;
        sync_last_scale = cur_scale;
        sync_sleeping = false;
        sync_accum = 0.0f;
        buf.resize(8 + SYNC_PACKET_MAX);
        int written = encode_entry(buf, 8, net_id, clock_stamp(), cur_pos, cur_rot, cur_vel, cur_scale);
        if (written <= 0) return;
        
        buf.resize(8 + written);
        auto wu32 = [&](int off, uint32_t v) {
            buf[off]   =  v        & 0xFF;
            buf[off+1] = (v >>  8) & 0xFF;
            buf[off+2] = (v >> 16) & 0xFF;
            buf[off+3] = (v >> 24) & 0xFF;
        };
        wu32(0, Internal::FORCE_SYNC_MAGIC);
        wu32(4, (uint32_t)written);

        Manager::Network::get_singleton() -> broadcast_sync(buf);
        if (sync_authority > 1) {
            Manager::Network::rpc(true, "_force_transform", (int)net_id, cur_pos, cur_rot, cur_scale);
        }
    }

    void ISyncable::flush_pending_force_transform() {
        if (!pending_force_transform.has_value()) return;
        if (sync_authority <= 1) { 
            pending_force_transform.reset(); 
            return;
        }
        
        Manager::Network::rpc(false, "_force_transform", (int)net_id, pending_force_transform -> pos, pending_force_transform -> rot, pending_force_transform -> scale);
        pending_force_transform.reset();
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
    // Hands the entity over to `peer_id` (engine id, 1 is the server) and tells clients
    void ISyncable::set_syncer(int peer_id) {
        if (net_id == 0) return;
        sync_authority = peer_id;
        sync_sleeping = false;
        reset_sync_state();
        if (!sync_registered) return;

        Manager::Network::rpc(true, "_set_authority", (int)net_id, sync_authority);
    }

    void ISyncable::set_parent(godot::Node3D* parent_node) {
        auto core = Engine::Core::get_singleton();
        if (!core) return;
        godot::Node3D* self_node = get_sync_node();
        if (!self_node) return;

        core -> execute_when_ready(self_node, parent_node, [](godot::Node3D* self_n, godot::Node* parent) {
            if (auto syncable = dynamic_cast<ISyncable*>(self_n)) syncable -> apply_parent(parent);
        });
    }
    #endif


    // Misc //
    uint16_t ISyncable::clock_stamp() {
        auto engine = godot::Engine::get_singleton();
        return static_cast<uint16_t>(engine -> get_physics_frames() * 1000 / engine -> get_physics_ticks_per_second());
    }

    int ISyncable::encode_entry(godot::PackedByteArray& buffer, int offset, uint32_t id, uint16_t stamp, godot::Vector3 pos, godot::Vector3 rot, godot::Vector3 vel, godot::Vector3 scale) {
        if (!pos.is_finite() || !rot.is_finite() || !vel.is_finite() || !scale.is_finite()) return 0;
        uint16_t mask = Internal::MASK_TRANSFORM;
        if (std::abs(vel.x) > SYNC_VEL_EPSILON) mask |= Internal::MASK_VX;
        if (std::abs(vel.y) > SYNC_VEL_EPSILON) mask |= Internal::MASK_VY;
        if (std::abs(vel.z) > SYNC_VEL_EPSILON) mask |= Internal::MASK_VZ;
        if (std::abs(scale.x - 1.0f) > SYNC_SCALE_EPSILON) mask |= Internal::MASK_SX;
        if (std::abs(scale.y - 1.0f) > SYNC_SCALE_EPSILON) mask |= Internal::MASK_SY;
        if (std::abs(scale.z - 1.0f) > SYNC_SCALE_EPSILON) mask |= Internal::MASK_SZ;

        Internal::write_u32(buffer, offset, id);
        Internal::write_u16(buffer, offset + 4, mask);
        Internal::write_u16(buffer, offset + 6, stamp);
        int cursor = offset + 8;
        const float values[] = { pos.x, pos.y, pos.z, rot.x, rot.y, rot.z, vel.x, vel.y, vel.z, scale.x, scale.y, scale.z };
        for (int i = 0; i < 12; i++) {
            if (!(mask & (1 << i))) continue;
            Internal::write_f32(buffer, cursor, values[i]);
            cursor += 4;
        }
        return cursor - offset;
    }

    int ISyncable::decode_entry(const godot::PackedByteArray& buffer, int offset, int buf_size, uint32_t& out_id, uint16_t& out_stamp, godot::Vector3& out_pos, godot::Vector3& out_rot, godot::Vector3& out_vel, godot::Vector3& out_scale) {
        if (offset + 8 > buf_size) return -1;
        out_id = Internal::read_u32(buffer, offset);
        const uint16_t mask = Internal::read_u16(buffer, offset + 4);
        if ((mask & Internal::MASK_TRANSFORM) != Internal::MASK_TRANSFORM) return -1; // position and rotation have no default
        out_stamp = Internal::read_u16(buffer, offset + 6);
        int cursor = offset + 8;
        float values[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1 };
        for (int i = 0; i < 12; i++) {
            if (!(mask & (1 << i))) continue;
            if (cursor + 4 > buf_size) return -1;
            values[i] = Internal::read_f32(buffer, cursor);
            if (!std::isfinite(values[i])) return -1; // NaN / +-inf would propagate into transforms and physics
            cursor += 4;
        }
        out_pos   = godot::Vector3(values[0], values[1], values[2]);
        out_rot   = godot::Vector3(values[3], values[4], values[5]);
        out_vel   = godot::Vector3(values[6], values[7], values[8]);
        out_scale = godot::Vector3(values[9], values[10], values[11]);
        return cursor - offset;
    }
}