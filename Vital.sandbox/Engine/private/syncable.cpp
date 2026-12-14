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

}

namespace Vital::Engine {
    // Helpers //
    void ISyncable::sync_push_snapshot(godot::Vector3 pos, godot::Vector3 rot, godot::Vector3 vel) {
        double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (!interp_ready) {
            snap_clock = BUFFER_DELAY;
            real_arrival_time = now;
            jitter_last_arrival = snap_clock;
            interp_ready = true;
        }
        else {
            float interval = (real_arrival_time >= 0.0) ? static_cast<float>(now - real_arrival_time) : 0.0f;
            if (interval > RESYNC_GAP_THRESHOLD) {
                snap_count = 0;
                snap_head  = 0;
                jitter_idx = 0;
                jitter_count = 0;
                adaptive_delay = BUFFER_DELAY;
                snap_clock = BUFFER_DELAY;
                real_arrival_time = now;
                jitter_last_arrival = snap_clock;
                Snapshot& slot = snap_buf[snap_head];
                slot.pos = pos;
                slot.rot = rot;
                slot.vel = vel;
                slot.time = snap_clock - adaptive_delay;
                snap_head = (snap_head + 1) % SNAPSHOT_COUNT;
                snap_count = 1;
                return;
            }

            if (interval > 0.0f) {
                jitter_intervals[jitter_idx] = interval;
                jitter_idx = (jitter_idx + 1) % JITTER_WINDOW;
                if (jitter_count < JITTER_WINDOW) jitter_count++;

                float mean = 0.0f;
                for (int i = 0; i < jitter_count; i++) mean += jitter_intervals[i];
                mean /= (float)jitter_count;
                float variance = 0.0f;
                for (int i = 0; i < jitter_count; i++) {
                    float d = jitter_intervals[i] - mean;
                    variance += d * d;
                }
                float stddev = (jitter_count > 1) ? std::sqrt(variance / (float)(jitter_count - 1)) : 0.0f;
                float target = std::clamp(interp_step + sync_config.jitter_margin * stddev, BUFFER_DELAY_MIN, sync_config.buffer_delay_max);
                if (target > adaptive_delay) adaptive_delay = target;
                else adaptive_delay = adaptive_delay * 0.95f + target * 0.05f;
            }
            real_arrival_time = now;
            jitter_last_arrival = snap_clock;
        }

        Snapshot& slot = snap_buf[snap_head];
        slot.pos = pos;
        slot.rot = rot;
        slot.vel = vel;
        slot.time = snap_clock - adaptive_delay;
        snap_head = (snap_head + 1) % SNAPSHOT_COUNT;
        if (snap_count < SNAPSHOT_COUNT) snap_count++;
    }

    void ISyncable::interp_process(double delta, godot::Vector3& out_pos, godot::Vector3& out_rot) {
        if (!interp_ready || snap_count == 0) return;

        snap_clock += static_cast<float>(delta);
        float render_time = snap_clock - adaptive_delay;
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
            if (before -> vel.length() > VEL_THRESHOLD) {
                float cap = interp_step;
                float extra = std::min(render_time - before -> time, cap);
                float t = cap > 0.0f ? std::clamp(extra / cap, 0.0f, 1.0f) : 0.0f;
                float ease = 1.0f - t * 0.5f;
                out_pos = before -> pos + before -> vel * extra * ease;
            }
            else out_pos = before -> pos;
            out_rot = before -> rot;
            return;
        }

        float span = after -> time - before -> time;
        if (span <= 0.0f) { out_pos = after -> pos; out_rot = after -> rot; return; }
        float t = std::clamp((render_time - before -> time) / span, 0.0f, 1.0f);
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
        snap_clock = 0.0f;
        interp_ready = false;
        jitter_last_arrival = -1.0f;
        real_arrival_time = -1.0;
        jitter_idx = 0;
        jitter_count = 0;
        adaptive_delay = BUFFER_DELAY;
        sync_dirty = false;
        sync_received = false;
        for (int i = 0; i < JITTER_WINDOW; i++) jitter_intervals[i] = 0.0f;
    }

    void ISyncable::sync_dimension(int dimension) {
        if (!is_replicated()) return;
        #if !defined(VSDK_Client)
        Manager::Network::rpc(true, "_sync_dimension", (int)net_id, dimension);
        #else
        Manager::Network::rpc_id(false, 1, "_sync_dimension", (int)net_id, dimension);
        #endif
    }

    void ISyncable::sync_interior(int interior) {
        if (!is_replicated()) return;
        #if !defined(VSDK_Client)
        Manager::Network::rpc(true, "_sync_interior", (int)net_id, interior);
        #else
        Manager::Network::rpc_id(false, 1, "_sync_interior", (int)net_id, interior);
        #endif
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
        int written = encode_entry(buf, 8, net_id, cur_pos, cur_rot, cur_vel, cur_scale);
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


    int ISyncable::encode_entry(godot::PackedByteArray& buffer, int offset, uint32_t id, godot::Vector3 pos, godot::Vector3 rot, godot::Vector3 vel, godot::Vector3 scale) {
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
        int cursor = offset + 6;
        const float values[] = { pos.x, pos.y, pos.z, rot.x, rot.y, rot.z, vel.x, vel.y, vel.z, scale.x, scale.y, scale.z };
        for (int i = 0; i < 12; i++) {
            if (!(mask & (1 << i))) continue;
            Internal::write_f32(buffer, cursor, values[i]);
            cursor += 4;
        }
        return cursor - offset;
    }

    int ISyncable::decode_entry(const godot::PackedByteArray& buffer, int offset, int buf_size, uint32_t& out_id, godot::Vector3& out_pos, godot::Vector3& out_rot, godot::Vector3& out_vel, godot::Vector3& out_scale) {
        if (offset + 6 > buf_size) return -1;
        out_id = Internal::read_u32(buffer, offset);
        const uint16_t mask = Internal::read_u16(buffer, offset + 4);
        if ((mask & Internal::MASK_TRANSFORM) != Internal::MASK_TRANSFORM) return -1; // position and rotation have no default
        int cursor = offset + 6;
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