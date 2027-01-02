#pragma once

#include <Windows.h>
#include <cstddef>
#include <cstdint>

namespace fc {

// Microsoft official extra-info signature for mouse messages synthesized from pen or touch input
// (MI_WP_SIGNATURE = 0xFF515700, mask 0xFFFFFF00).
inline constexpr uint32_t kPenTouchSynthMask = 0xFFFFFF00u;
inline constexpr uint32_t kPenTouchSynthSig  = 0xFF515700u;

constexpr bool IsPenOrTouchSynthesizedMouse(uint32_t extraInfo) noexcept {
    return (extraInfo & kPenTouchSynthMask) == kPenTouchSynthSig;
}

inline uint64_t HashRawHidBytes(const BYTE* data, size_t len) noexcept {
    uint64_t h = 14695981039346656037ULL;
    if (!data || len == 0) return h;
    for (size_t i = 0; i < len; ++i) {
        h ^= static_cast<uint64_t>(data[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

struct PenReportResult {
    bool pushSample = false;     // OS cursor moved with this pen report -> push sample to MotionEngine
    bool wake = false;           // Wake render thread immediately
    bool fallbackActive = false; // Untracked pen input active -> yield to native OS cursor
};

// Tracks HID Digitizer / Pen raw input (Usage Page 0x0D, Usage 0x01/0x02) so that:
//  1. When the OS / tablet driver updates GetCursorPos() during pen motion, FluidCursor wakes
//     at the tablet's native report rate and smoothly renders the fluid cursor + trail (#111).
//  2. When Windows Ink / tablet hover drives an independent pointer without moving GetCursorPos(),
//     FluidCursor detects changing pen HID reports against a frozen OS cursor within ~40ms and
//     gracefully yields to native system cursors (eliminating frozen overlay + blind operation),
//     then resumes instantaneously on any real physical mouse input or 800ms after pen lift.
class PenInputTracker {
public:
    static constexpr ULONGLONG kSessionGapMs = 600;
    static constexpr int       kUntrackedPacketThreshold = 4;
    static constexpr ULONGLONG kUntrackedWindowMs = 40;
    static constexpr ULONGLONG kFallbackHoldMs = 800;

    // Returns true when this RAWMOUSE event is genuine physical mouse input (not pen/touch-synthesized).
    bool OnMouseEvent(uint32_t extraInfo, int lastX, int lastY, uint16_t buttonFlags, ULONGLONG /*nowMs*/) noexcept {
        if (IsPenOrTouchSynthesizedMouse(extraInfo)) {
            return false;
        }
        if (lastX == 0 && lastY == 0 && buttonFlags == 0) {
            return false;
        }
        untrackedFallbackUntilMs_ = 0;
        sessionActive_ = false;
        sessionTracked_ = false;
        distinctMoves_ = 0;
        untrackedChangingCount_ = 0;
        firstUntrackedMs_ = 0;
        return true;
    }

    PenReportResult OnPenHidReport(POINT cursorPt, uint64_t reportHash, ULONGLONG nowMs) noexcept {
        PenReportResult res{};

        if (!sessionActive_ || (nowMs >= lastPenReportMs_ && (nowMs - lastPenReportMs_) > kSessionGapMs)) {
            sessionActive_ = true;
            sessionTracked_ = false;
            distinctMoves_ = 0;
            untrackedChangingCount_ = 0;
            firstUntrackedMs_ = 0;
            lastCursorPt_ = cursorPt;
            lastReportHash_ = reportHash;
        }
        lastPenReportMs_ = nowMs;

        if (cursorPt.x != lastCursorPt_.x || cursorPt.y != lastCursorPt_.y) {
            lastCursorPt_ = cursorPt;
            lastReportHash_ = reportHash;
            ++distinctMoves_;
            untrackedChangingCount_ = 0;
            firstUntrackedMs_ = 0;
            if (distinctMoves_ >= 2) {
                sessionTracked_ = true;
                untrackedFallbackUntilMs_ = 0;
            }
            res.pushSample = true;
            res.wake = true;
            res.fallbackActive = IsFallbackActive(nowMs);
            return res;
        }

        if (reportHash != lastReportHash_) {
            lastReportHash_ = reportHash;
            if (!sessionTracked_) {
                if (untrackedChangingCount_ == 0) {
                    firstUntrackedMs_ = nowMs;
                }
                ++untrackedChangingCount_;
                if (untrackedChangingCount_ >= kUntrackedPacketThreshold &&
                    nowMs >= firstUntrackedMs_ &&
                    (nowMs - firstUntrackedMs_) >= kUntrackedWindowMs) {
                    const bool wasActive = IsFallbackActive(nowMs);
                    untrackedFallbackUntilMs_ = nowMs + kFallbackHoldMs;
                    res.wake = !wasActive;
                    res.fallbackActive = true;
                    return res;
                }
            }
        }

        if (IsFallbackActive(nowMs)) {
            untrackedFallbackUntilMs_ = nowMs + kFallbackHoldMs;
            res.fallbackActive = true;
        }
        return res;
    }

    bool IsFallbackActive(ULONGLONG nowMs) const noexcept {
        return untrackedFallbackUntilMs_ != 0 && nowMs < untrackedFallbackUntilMs_;
    }

    ULONGLONG FallbackUntilMs() const noexcept {
        return untrackedFallbackUntilMs_;
    }

    bool IsSessionTracked() const noexcept {
        return sessionTracked_;
    }

private:
    bool      sessionActive_ = false;
    bool      sessionTracked_ = false;
    int       distinctMoves_ = 0;
    int       untrackedChangingCount_ = 0;
    ULONGLONG firstUntrackedMs_ = 0;
    ULONGLONG lastPenReportMs_ = 0;
    ULONGLONG untrackedFallbackUntilMs_ = 0;
    POINT     lastCursorPt_{ 0, 0 };
    uint64_t  lastReportHash_ = 0;
};

} // namespace fc
