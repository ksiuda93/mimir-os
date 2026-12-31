#pragma once
#include <algorithm>
#include <cstdint>

namespace mimir {
constexpr uint8_t CaptureReleaseSignal = 1u << 0;
constexpr uint8_t CaptureCancelSignal = 1u << 1;
constexpr uint32_t GatewayAckMagic = 0x3441494d;
constexpr uint32_t GatewayReplyMagic = 0x3452494d;

enum class CaptureAction { Idle, Capture, Submit, Discard, Overflow };

struct CaptureDecision {
    CaptureAction action;
    uint32_t samples;
};

struct CaptureSession {
    static constexpr uint32_t min_samples = 4800;
    static constexpr uint32_t max_samples = 12 * 16000;

    bool armed = false;
    bool active = false;
    uint32_t samples = 0;

    void reset() {
        armed = active = false;
        samples = 0;
    }

    bool pending() const { return armed || active; }

    CaptureDecision step(bool held, uint8_t signals, bool muted, uint32_t frame_samples) {
        if (muted || (signals & CaptureCancelSignal)) {
            reset();
            return {CaptureAction::Discard, 0};
        }

        if (!active) {
            if (!held) {
                armed = true;
                return {CaptureAction::Idle, 0};
            }
            if (!armed) return {CaptureAction::Idle, 0};
            active = true;
            armed = false;
        }

        if (signals & CaptureReleaseSignal) {
            uint32_t captured = samples;
            bool submit = captured >= min_samples;
            reset();
            return {submit ? CaptureAction::Submit : CaptureAction::Discard, captured};
        }

        if (!held) {
            uint32_t captured = samples;
            reset();
            return {CaptureAction::Discard, captured};
        }

        if (frame_samples > max_samples - samples) {
            reset();
            return {CaptureAction::Overflow, 0};
        }

        samples += frame_samples;
        return {CaptureAction::Capture, samples};
    }
};

struct ReplyGuard {
    uint32_t id = 0;
    int64_t deadline = 0;
    bool active = false;

    void begin(uint32_t expected_id, int64_t deadline_at) {
        id = expected_id;
        deadline = deadline_at;
        active = true;
    }

    bool expired(int64_t now) const { return !active || now >= deadline; }

    bool accepts(uint32_t reply_id, uint32_t bytes, uint32_t max_bytes, int64_t now) const {
        return active && now < deadline && reply_id == id &&
               bytes > 0 && bytes <= max_bytes && bytes % 2 == 0;
    }
};

template <typename Reader>
bool find_gateway_magic(Reader &read, uint32_t &magic, int64_t deadline) {
    uint32_t window=0;
    for (;;) {
        uint8_t byte;
        if (!read(&byte,sizeof byte,deadline)) return false;
        window=(window>>8)|(uint32_t(byte)<<24);
        if (window==GatewayAckMagic || window==GatewayReplyMagic) {
            magic=window;
            return true;
        }
    }
}

template <typename Reader>
bool discard_gateway_reply(Reader &read, uint32_t bytes, uint32_t max_bytes, int64_t deadline) {
    if (bytes>max_bytes || bytes%2) return false;
    uint8_t discard[512];
    while (bytes) {
        uint32_t size=std::min<uint32_t>(bytes,sizeof discard);
        if (!read(discard,size,deadline)) return false;
        bytes-=size;
    }
    return true;
}

template <typename Reader>
bool receive_gateway_ack(Reader &read, uint32_t expected_id, uint32_t max_bytes, int64_t deadline) {
    uint32_t magic;
    while (find_gateway_magic(read,magic,deadline)) {
        if (magic==GatewayAckMagic) {
            uint32_t id;
            if (!read(&id,sizeof id,deadline)) return false;
            if (id==expected_id) return true;
        } else {
            uint32_t stale[3];
            if (!read(stale,sizeof stale,deadline) ||
                !discard_gateway_reply(read,stale[1],max_bytes,deadline)) return false;
        }
    }
    return false;
}

template <typename Reader>
bool receive_gateway_reply(Reader &read, uint32_t expected_id, uint32_t max_bytes,
                           int64_t deadline, uint32_t (&reply)[4]) {
    uint32_t magic;
    while (find_gateway_magic(read,magic,deadline)) {
        if (magic==GatewayAckMagic) {
            uint32_t stale_id;
            if (!read(&stale_id,sizeof stale_id,deadline)) return false;
            continue;
        }

        uint32_t rest[3];
        if (!read(rest,sizeof rest,deadline) || rest[1]>max_bytes || rest[1]%2) return false;
        if (rest[0]==expected_id) {
            reply[0]=magic;
            reply[1]=rest[0];
            reply[2]=rest[1];
            reply[3]=rest[2];
            return true;
        }
        if (!discard_gateway_reply(read,rest[1],max_bytes,deadline)) return false;
    }
    return false;
}
}
