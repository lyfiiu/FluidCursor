#pragma once

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace fc {

// Immutable screen-space desktop RGB snapshot captured asynchronously off the render thread.
// Indexed by physical virtual-screen coordinates (sx, sy) so the render thread always samples
// the exact background pixel underneath the cursor with 0.0 ms spatial lag at any refresh rate.
struct BackdropSnapshot {
    int originX = 0;           // Virtual desktop X corresponding to pixel x = 0
    int originY = 0;           // Virtual desktop Y corresponding to pixel y = 0
    int width = 0;             // Patch width in physical pixels
    int height = 0;            // Patch height in physical pixels
    uint64_t seq = 0;          // Monotonic capture sequence counter
    std::vector<uint8_t> bgra; // Top-down 32bpp BGRX buffer (width * height * 4)

    bool Valid() const noexcept {
        return width > 0 && height > 0 &&
               bgra.size() == static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    }

    inline void SampleRGB(int sx, int sy, float& outR, float& outG, float& outB) const noexcept {
        const int lx = std::clamp(sx - originX, 0, width - 1);
        const int ly = std::clamp(sy - originY, 0, height - 1);
        const size_t idx = (static_cast<size_t>(ly) * static_cast<size_t>(width) + static_cast<size_t>(lx)) * 4u;
        constexpr float kInv255 = 1.0f / 255.0f;
        outB = static_cast<float>(bgra[idx + 0]) * kInv255;
        outG = static_cast<float>(bgra[idx + 1]) * kInv255;
        outR = static_cast<float>(bgra[idx + 2]) * kInv255;
    }
};

// Lightweight asynchronous desktop patch sampler for subpixel anti-aliased real-time cursor inversion.
// - Allocates ZERO threads and ZERO memory while realInvertCursor is disabled.
// - Captures a 512x512 (~1 MiB) screen-space patch (~6 ms off-thread BitBlt, 0 ms render-thread stall).
// - When WDA_EXCLUDEFROMCAPTURE is active, DWM natively excludes our overlay from BitBlt(SRCCOPY).
// - When WDA_NONE is active (e.g. OBS/screenshots or Apollo virtual display), preserves previously-seen
//   clean pixels under the cursor's own tight mask rect to prevent self-inversion feedback flickering.
class BackdropSampler {
public:
    static constexpr int kPatchSize = 512;

    BackdropSampler() = default;
    ~BackdropSampler() { Shutdown(); }

    BackdropSampler(const BackdropSampler&) = delete;
    BackdropSampler& operator=(const BackdropSampler&) = delete;

    void SetChangeCallback(std::function<void()> cb) {
        std::lock_guard<std::mutex> lk(mu_);
        onChanged_ = std::move(cb);
    }

    void SetEnabled(bool enabled) {
        if (enabled == enabled_) return;
        enabled_ = enabled;
        if (enabled) {
            {
                std::lock_guard<std::mutex> lk(mu_);
                stop_ = false;
                needImmediate_ = true;
                displayReset_ = true;
            }
            worker_ = std::thread([this]() { WorkerLoop(); });
        } else {
            Shutdown();
        }
    }

    void SetPaused(bool paused) {
        if (!enabled_) return;
        bool notify = false;
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (paused_ != paused) {
                paused_ = paused;
                if (!paused_) needImmediate_ = true;
                notify = true;
            }
        }
        if (notify) cv_.notify_one();
    }

    void NotifyDisplayChanged() {
        if (!enabled_) return;
        {
            std::lock_guard<std::mutex> lk(mu_);
            displayReset_ = true;
            needImmediate_ = true;
        }
        cv_.notify_one();
    }

    void UpdateHint(POINT cursorPt, bool excludedFromCapture, const RECT& cursorMaskRect, bool isMoving) {
        if (!enabled_) return;
        bool wake = false;
        {
            std::lock_guard<std::mutex> lk(mu_);
            const bool movedFar =
                (std::abs(cursorPt.x - lastCapturedCenter_.x) > 28) ||
                (std::abs(cursorPt.y - lastCapturedCenter_.y) > 28);
            const bool posChanged = (cursorPt.x != targetPt_.x || cursorPt.y != targetPt_.y);
            targetPt_ = cursorPt;
            excludedFromCapture_ = excludedFromCapture;
            if (cursorMaskRect.right > cursorMaskRect.left && cursorMaskRect.bottom > cursorMaskRect.top) {
                prevMaskRect_ = curMaskRect_;
                curMaskRect_ = cursorMaskRect;
                hasMaskRect_ = true;
            } else {
                prevMaskRect_ = {};
                curMaskRect_ = {};
                hasMaskRect_ = false;
            }
            if (isMoving || posChanged) {
                lastMotionMs_ = GetTickCount64();
            }
            if (movedFar) {
                needImmediate_ = true;
                wake = true;
            }
        }
        if (wake) cv_.notify_one();
    }

    std::shared_ptr<const BackdropSnapshot> GetSnapshot() const {
        std::lock_guard<std::mutex> lk(snapMu_);
        return latestSnap_;
    }

    void Shutdown() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            stop_ = true;
        }
        cv_.notify_all();
        if (worker_.joinable()) {
            worker_.join();
        }
        enabled_ = false;
        paused_ = false;
        {
            std::lock_guard<std::mutex> lk(snapMu_);
            latestSnap_.reset();
        }
    }

private:
    static bool RectEmpty(const RECT& r) noexcept {
        return r.right <= r.left || r.bottom <= r.top;
    }

    static RECT UnionRectSafe(const RECT& a, const RECT& b) noexcept {
        if (RectEmpty(a)) return b;
        if (RectEmpty(b)) return a;
        return {
            std::min(a.left, b.left),
            std::min(a.top, b.top),
            std::max(a.right, b.right),
            std::max(a.bottom, b.bottom)
        };
    }

    void WorkerLoop() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

        HDC screenDC = nullptr;
        HDC memDC = nullptr;
        HBITMAP dibBmp = nullptr;
        HGDIOBJ oldBmp = nullptr;
        uint8_t* dibBits = nullptr;

        auto releaseGdi = [&]() {
            if (memDC && oldBmp) {
                SelectObject(memDC, oldBmp);
                oldBmp = nullptr;
            }
            if (dibBmp) {
                DeleteObject(dibBmp);
                dibBmp = nullptr;
            }
            if (memDC) {
                DeleteDC(memDC);
                memDC = nullptr;
            }
            if (screenDC) {
                ReleaseDC(nullptr, screenDC);
                screenDC = nullptr;
            }
            dibBits = nullptr;
        };

        auto ensureGdi = [&]() -> bool {
            if (screenDC && memDC && dibBmp && dibBits) return true;
            releaseGdi();
            screenDC = GetDC(nullptr);
            if (!screenDC) return false;
            memDC = CreateCompatibleDC(screenDC);
            if (!memDC) {
                releaseGdi();
                return false;
            }
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = kPatchSize;
            bi.bmiHeader.biHeight = -kPatchSize; // top-down 32bpp BGRX
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            dibBmp = CreateDIBSection(memDC, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (!dibBmp || !bits) {
                releaseGdi();
                return false;
            }
            oldBmp = SelectObject(memDC, dibBmp);
            dibBits = static_cast<uint8_t*>(bits);
            return true;
        };

        std::shared_ptr<BackdropSnapshot> prevSnap;
        std::vector<uint8_t> prevCleanMask;
        uint64_t seq = 0;

        for (;;) {
            POINT targetPt{};
            bool excluded = true;
            RECT selfMask{};
            bool resetGdi = false;
            std::function<void()> cbCopy;

            {
                std::unique_lock<std::mutex> lk(mu_);
                auto waitDur = [&]() -> std::chrono::milliseconds {
                    const ULONGLONG now = GetTickCount64();
                    if (now - lastMotionMs_ < 450) {
                        return std::chrono::milliseconds(16);
                    }
                    return std::chrono::milliseconds(45);
                };

                if (stop_) break;
                if (paused_) {
                    cv_.wait(lk, [&]() { return stop_ || !paused_; });
                    if (stop_) break;
                } else if (!needImmediate_ && seq > 0) {
                    cv_.wait_for(lk, waitDur(), [&]() { return stop_ || paused_ || needImmediate_; });
                    if (stop_) break;
                    if (paused_) continue;
                }

                needImmediate_ = false;
                resetGdi = displayReset_;
                displayReset_ = false;
                targetPt = targetPt_;
                excluded = excludedFromCapture_;
                if (hasMaskRect_) {
                    selfMask = UnionRectSafe(curMaskRect_, prevMaskRect_);
                }
                cbCopy = onChanged_;
            }

            if (resetGdi) {
                releaseGdi();
                prevSnap.reset();
                prevCleanMask.clear();
            }
            if (!ensureGdi()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(30));
                continue;
            }

            const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
            const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
            const int vw = std::max(GetSystemMetrics(SM_CXVIRTUALSCREEN), 1);
            const int vh = std::max(GetSystemMetrics(SM_CYVIRTUALSCREEN), 1);

            const int maxOx = std::max(vx, vx + vw - kPatchSize);
            const int maxOy = std::max(vy, vy + vh - kPatchSize);
            const int originX = std::clamp(static_cast<int>(targetPt.x) - kPatchSize / 2, vx, maxOx);
            const int originY = std::clamp(static_cast<int>(targetPt.y) - kPatchSize / 2, vy, maxOy);

            if (!BitBlt(memDC, 0, 0, kPatchSize, kPatchSize, screenDC, originX, originY, SRCCOPY)) {
                releaseGdi();
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                continue;
            }

            auto nextSnap = std::make_shared<BackdropSnapshot>();
            nextSnap->originX = originX;
            nextSnap->originY = originY;
            nextSnap->width = kPatchSize;
            nextSnap->height = kPatchSize;
            nextSnap->seq = ++seq;
            const size_t byteCount = static_cast<size_t>(kPatchSize) * static_cast<size_t>(kPatchSize) * 4u;
            nextSnap->bgra.resize(byteCount);

            std::vector<uint8_t> nextCleanMask(static_cast<size_t>(kPatchSize) * static_cast<size_t>(kPatchSize), 1u);

            if (excluded || RectEmpty(selfMask)) {
                // DWM excluded our overlay cleanly; every single captured pixel is ground-truth background!
                std::memcpy(nextSnap->bgra.data(), dibBits, byteCount);
            } else {
                // WDA_NONE active (e.g. OBS/screenshots/Apollo): BitBlt contains our own overlay pixels
                // inside selfMask. Copy fresh desktop outside selfMask and preserve previously-seen clean
                // pixels inside selfMask so the inverted cursor NEVER flickers or inverts itself.
                std::memcpy(nextSnap->bgra.data(), dibBits, byteCount);

                const int ml = std::clamp(static_cast<int>(selfMask.left) - originX, 0, kPatchSize);
                const int mt = std::clamp(static_cast<int>(selfMask.top) - originY, 0, kPatchSize);
                const int mr = std::clamp(static_cast<int>(selfMask.right) - originX, 0, kPatchSize);
                const int mb = std::clamp(static_cast<int>(selfMask.bottom) - originY, 0, kPatchSize);

                if (mr > ml && mb > mt) {
                    // Detect abrupt scene switches / scrolling underneath a stationary cursor by checking
                    // whether the 1px uncovered ring immediately outside selfMask shifted significantly.
                    bool borderShifted = false;
                    if (prevSnap && prevSnap->Valid() && prevCleanMask.size() == nextCleanMask.size()) {
                        int borderTested = 0;
                        int borderChanged = 0;
                        auto checkBorderPx = [&](int lx, int ly) {
                            if (lx < 0 || lx >= kPatchSize || ly < 0 || ly >= kPatchSize) return;
                            const int sx = originX + lx;
                            const int sy = originY + ly;
                            const int plx = sx - prevSnap->originX;
                            const int ply = sy - prevSnap->originY;
                            if (plx < 0 || plx >= prevSnap->width || ply < 0 || ply >= prevSnap->height) return;
                            const size_t pIdx = static_cast<size_t>(ply) * static_cast<size_t>(prevSnap->width) + static_cast<size_t>(plx);
                            if (!prevCleanMask[pIdx]) return;
                            const size_t cOff = (static_cast<size_t>(ly) * static_cast<size_t>(kPatchSize) + static_cast<size_t>(lx)) * 4u;
                            const size_t pOff = pIdx * 4u;
                            const int dB = std::abs(static_cast<int>(dibBits[cOff + 0]) - static_cast<int>(prevSnap->bgra[pOff + 0]));
                            const int dG = std::abs(static_cast<int>(dibBits[cOff + 1]) - static_cast<int>(prevSnap->bgra[pOff + 1]));
                            const int dR = std::abs(static_cast<int>(dibBits[cOff + 2]) - static_cast<int>(prevSnap->bgra[pOff + 2]));
                            ++borderTested;
                            if (dB + dG + dR > 42) ++borderChanged;
                        };
                        for (int lx = ml; lx < mr; lx += 2) {
                            checkBorderPx(lx, mt - 1);
                            checkBorderPx(lx, mb);
                        }
                        for (int ly = mt; ly < mb; ly += 2) {
                            checkBorderPx(ml - 1, ly);
                            checkBorderPx(mr, ly);
                        }
                        if (borderTested >= 12 && borderChanged * 100 >= borderTested * 38) {
                            borderShifted = true;
                        }
                    }

                    const int bTop = std::max(0, mt - 1);
                    const int bBot = std::min(kPatchSize - 1, mb);
                    const int bLeft = std::max(0, ml - 1);
                    const int bRight = std::min(kPatchSize - 1, mr);

                    for (int ly = mt; ly < mb; ++ly) {
                        const int sy = originY + ly;
                        for (int lx = ml; lx < mr; ++lx) {
                            const int sx = originX + lx;
                            const size_t dstPx = static_cast<size_t>(ly) * static_cast<size_t>(kPatchSize) + static_cast<size_t>(lx);
                            const size_t dstOff = dstPx * 4u;

                            bool copiedClean = false;
                            if (!borderShifted && prevSnap && prevSnap->Valid() && prevCleanMask.size() == nextCleanMask.size()) {
                                const int plx = sx - prevSnap->originX;
                                const int ply = sy - prevSnap->originY;
                                if (plx >= 0 && plx < prevSnap->width && ply >= 0 && ply < prevSnap->height) {
                                    const size_t pIdx = static_cast<size_t>(ply) * static_cast<size_t>(prevSnap->width) + static_cast<size_t>(plx);
                                    if (prevCleanMask[pIdx]) {
                                        const size_t pOff = pIdx * 4u;
                                        nextSnap->bgra[dstOff + 0] = prevSnap->bgra[pOff + 0];
                                        nextSnap->bgra[dstOff + 1] = prevSnap->bgra[pOff + 1];
                                        nextSnap->bgra[dstOff + 2] = prevSnap->bgra[pOff + 2];
                                        nextSnap->bgra[dstOff + 3] = 255;
                                        nextCleanMask[dstPx] = 1u;
                                        copiedClean = true;
                                    }
                                }
                            }
                            if (!copiedClean) {
                                // Smooth nearest-edge sample from the clean border immediately outside selfMask
                                const int dL = lx - ml;
                                const int dR = (mr - 1) - lx;
                                const int dT = ly - mt;
                                const int dB = (mb - 1) - ly;
                                int sxEdge = lx;
                                int syEdge = ly;
                                const int minH = std::min(dL, dR);
                                const int minV = std::min(dT, dB);
                                if (minH < minV) {
                                    sxEdge = (dL <= dR) ? bLeft : bRight;
                                } else {
                                    syEdge = (dT <= dB) ? bTop : bBot;
                                }
                                const size_t srcOff = (static_cast<size_t>(syEdge) * static_cast<size_t>(kPatchSize) + static_cast<size_t>(sxEdge)) * 4u;
                                nextSnap->bgra[dstOff + 0] = dibBits[srcOff + 0];
                                nextSnap->bgra[dstOff + 1] = dibBits[srcOff + 1];
                                nextSnap->bgra[dstOff + 2] = dibBits[srcOff + 2];
                                nextSnap->bgra[dstOff + 3] = 255;
                                nextCleanMask[dstPx] = 0u;
                            }
                        }
                    }
                }
            }

            // Detect whether pixels near the cursor changed so stationary cursors over dynamic
            // video/UI wake the render thread immediately while static desktops stay 0% idle.
            bool localChanged = (!prevSnap || !prevSnap->Valid());
            if (!localChanged) {
                const int cx = static_cast<int>(targetPt.x);
                const int cy = static_cast<int>(targetPt.y);
                constexpr int kCheckHalf = 48;
                for (int sy = cy - kCheckHalf; sy <= cy + kCheckHalf && !localChanged; sy += 2) {
                    const int ny = sy - originY;
                    const int py = sy - prevSnap->originY;
                    if (ny < 0 || ny >= kPatchSize || py < 0 || py >= prevSnap->height) continue;
                    for (int sx = cx - kCheckHalf; sx <= cx + kCheckHalf; sx += 2) {
                        const int nx = sx - originX;
                        const int px = sx - prevSnap->originX;
                        if (nx < 0 || nx >= kPatchSize || px < 0 || px >= prevSnap->width) continue;
                        const size_t nOff = (static_cast<size_t>(ny) * static_cast<size_t>(kPatchSize) + static_cast<size_t>(nx)) * 4u;
                        const size_t pOff = (static_cast<size_t>(py) * static_cast<size_t>(prevSnap->width) + static_cast<size_t>(px)) * 4u;
                        if (std::abs(static_cast<int>(nextSnap->bgra[nOff + 0]) - static_cast<int>(prevSnap->bgra[pOff + 0])) > 4 ||
                            std::abs(static_cast<int>(nextSnap->bgra[nOff + 1]) - static_cast<int>(prevSnap->bgra[pOff + 1])) > 4 ||
                            std::abs(static_cast<int>(nextSnap->bgra[nOff + 2]) - static_cast<int>(prevSnap->bgra[pOff + 2])) > 4) {
                            localChanged = true;
                            break;
                        }
                    }
                }
            }

            prevSnap = nextSnap;
            prevCleanMask = std::move(nextCleanMask);

            {
                std::lock_guard<std::mutex> lk(snapMu_);
                latestSnap_ = nextSnap;
            }
            {
                std::lock_guard<std::mutex> lk(mu_);
                lastCapturedCenter_ = { originX + kPatchSize / 2, originY + kPatchSize / 2 };
            }

            if (localChanged && cbCopy) {
                cbCopy();
            }
        }

        releaseGdi();
    }

    bool enabled_ = false;
    bool paused_ = false;
    bool stop_ = false;
    bool needImmediate_ = false;
    bool displayReset_ = false;
    bool excludedFromCapture_ = true;
    bool hasMaskRect_ = false;

    POINT targetPt_{ 0, 0 };
    POINT lastCapturedCenter_{ -100000, -100000 };
    RECT curMaskRect_{};
    RECT prevMaskRect_{};
    ULONGLONG lastMotionMs_ = 0;

    std::function<void()> onChanged_;
    std::mutex mu_;
    std::condition_variable cv_;
    mutable std::mutex snapMu_;
    std::shared_ptr<const BackdropSnapshot> latestSnap_;
    std::thread worker_;
};

} // namespace fc
