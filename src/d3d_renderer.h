#pragma once

#include "config.h"
#include "custom_skin.h"
#include "motion_engine.h"
#include "sdf_rasterizer.h"

#include <Windows.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace fc {

struct MonitorDesc {
    HMONITOR hMonitor = nullptr;
    RECT bounds{};           // Physical virtual screen coordinates (inset 1px on auto-hide taskbar/bottom edge)
    RECT rawBounds{};        // Full physical monitor bounds
    float dpiScale = 1.0f;
    float refreshHz = 60.0f;
    bool isVirtualDisplay = false; // True for remote virtual displays (Apollo SudoVDA, GameViewer, Parsec VDD, MttVDD, etc.)
};

struct HardwareCursorBakeMetrics {
    int dim = 128;
    POINT hotspot{ 0, 0 };
    float appliedScale = 1.0f;
};

// CPU/GPU 16x16 tile-culled SDF + movable WS_EX_LAYERED (UpdateLayeredWindow) renderer.
// Uses 1 overlay HWND for everyday motion and lazily partitions giant 4K sweeps into up to 8
// strictly disjoint tight strip windows sharing a single <=4 MiB DIBSection.
class D3DRenderer {
public:
    static constexpr int kMaxDibPixels      = 1048576; // 4.0 MiB hard single-DIB Commit ceiling
    static constexpr int kMaxDibSide        = 4096;    // Supports full 4K horizontal/vertical strips
    static constexpr int kBaseDibSide       = 256;     // Idle/everyday pooled DIB dimension (256 KB)
    static constexpr int kMaxOverlayWindows = 8;       // Covers full 4K (3840x2160) with <=4 MiB/tile

    D3DRenderer();
    ~D3DRenderer();

    // Pure geometry helper: partitions snap's clamped dirty region into strictly disjoint,
    // non-overlapping screen-space RECTs (each <= maxTilePixels) with zero trail clipping.
    static std::vector<RECT> ComputeDisjointOverlayTiles(
        const MotionSnapshot& snap,
        const AppConfig& cfg,
        bool showArrow,
        const RECT& clampBounds,
        int maxTilePixels = kMaxDibPixels,
        int maxTileSide = kMaxDibSide,
        int maxTiles = kMaxOverlayWindows);

    // Headless initialization (does NOT create any HWND; used by offline --render-* CLI & unit tests)
    bool InitializeDeviceOnly();

    // Render-thread live overlay window lifecycle (overlay HWND strictly owned by render thread)
    bool InitializeOverlayWindow(HINSTANCE hInstance, bool excludeFromCapture = false);
    void DestroyOverlayWindow();
    void Shutdown();

    // Refresh monitor DPI/refresh/bounds cache (call on display/DPI/workarea change on render thread)
    void RefreshMonitorCache();

    // Fast O(1) topology drift check (handles hot-plugged virtual monitors like Apollo SudoVDA even if
    // WM_DISPLAYCHANGE arrived early or was missed). Returns true when monitor cache was refreshed.
    bool EnsureMonitorCacheCurrent(POINT pt, ULONGLONG nowMs);

    // Render-thread window policy updates (zero cross-thread Win32k contention).
    // Returns true if the display affinity actually changed and requires a fresh commit.
    bool SetCaptureExclusion(bool excludeFromCapture);
    // True ONLY when WDA_EXCLUDEFROMCAPTURE is verified active on the live overlay window(s).
    // On Win10 where ULW_ALPHA rejects WDA_EXCLUDEFROMCAPTURE, this triggers the lazy
    // DirectComposition (WS_EX_NOREDIRECTIONBITMAP) presenter so Snipaste/PixPin/BitBlt
    // genuinely exclude FluidCursor and BackdropSampler never self-captures (#89).
    // Click-through (v2.9.0 regression): the DComp overlay is created non-layered, binds WDA,
    // and only then gets WS_EX_LAYERED so WS_EX_TRANSPARENT works across processes on Win10
    // (see AddLayeredStyleForDCompOverlay in d3d_renderer.cpp). If that sequence cannot be
    // verified, the renderer falls back to the always-click-through ULW_ALPHA presenter.
    bool IsCaptureExclusionActive() const { return captureExclusionActive_; }
    bool IsDCompPresenterActive() const { return dcompMode_; }
    // Diagnostic/test hook to exercise the Win10 DirectComposition presenter path on Win11.
    void SetForceDCompCaptureExclusionForTest(bool force) { forceDCompForTest_ = force; }
    void SetOverlaySuspended(bool suspended);
    void RefreshOverlayTopmost();

    // Shrink pooled DIBSection back to 256x256 (256 KB) and trim large GPU buffers when idle.
    void TrimIdleMemory();

    // Render one frame directly into pooled 32bpp premultiplied DIBSection and commit via UpdateLayeredWindow.
    bool RenderFrame(
        const MotionSnapshot& snap,
        const AppConfig& cfg,
        bool showArrow,
        bool visible,
        bool forceSubmit = false,
        const BackdropSnapshot* backdrop = nullptr);

    // CPU-synthesize all 16 standard Windows system cursor slots (Arrow..Person) as 32bpp Straight-Alpha
    // ARGB hardware HCURSOR handles using the exact same SDF engine for physical 0.0ms latency.
    bool BuildCustomHardwareCursors(
        const AppConfig& cfg,
        float dpiScale,
        std::array<HCURSOR, 16>& outCursors,
        std::array<POINT, 16>& outHotspots,
        std::array<HardwareCursorBakeMetrics, 16>* outMetrics = nullptr,
        const std::wstring* debugPreviewPngPath = nullptr,
        bool capsLockA = false);

    // Query DPI scale, native refresh rate, and virtual-display flag of the monitor containing point
    float GetDpiScaleAt(POINT pt) const;
    float GetRefreshHzAt(POINT pt) const;
    bool IsPointOnVirtualDisplay(POINT pt) const;
    bool HasAnyVirtualDisplay() const;

    // Retrieve active overlay HWNDs (for Z-order occlusion checks)
    const std::vector<HWND>& GetOverlayWindows() const { return overlayHwnds_; }
    const std::vector<RECT>& GetLastSubmittedTiles() const { return lastSubmittedTiles_; }

    // Offline visual verification sheets (pure CPU SDF -> WIC PNG)
    bool RenderVerificationSheet(const std::wstring& outPngPath, const AppConfig& cfg);
    bool RenderShapesShowcase(const std::wstring& outPngPath, const AppConfig& cfg);
    bool RenderRecoveryShowcase(const std::wstring& outPngPath, const AppConfig& cfg);

    // Direct access for unit-test benchmarking
    SdfRasterizer& Rasterizer() { return rasterizer_; }
    bool IsCustomSkinAnimated(CursorShape shape) const { return customSkin_.IsAnimated(shape); }

private:
    static LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static bool RegisterOverlayClass(HINSTANCE hInstance);

    struct DCompState;

    HWND CreateSingleOverlayWindow();
    bool EnsureOverlayWindowCount(size_t count);
    bool EnsureDibCapacity(int reqW, int reqH);
    void ReleaseDib();
    bool CommitLayeredWindow(size_t windowIdx, POINT ptDst, SIZE sz, bool moveOnly);
    bool CommitDCompWindow(size_t windowIdx, POINT ptDst, SIZE sz, bool moveOnly);
    bool EnableDCompCaptureExclusionMode();
    void DisableDCompCaptureExclusionMode(bool recreateLayeredWindow);
    void ReleaseDCompState();
    bool BindDCompSlot(size_t windowIdx, HWND hwnd);
    void SubmitTransparentOneByOne(size_t windowIdx);
    void SubmitAllTransparent();

    SdfRasterizer rasterizer_;
    GpuTiles gpu_;
    CustomSkinManager customSkin_;
    std::vector<MonitorDesc> monitors_;
    RECT virtualBounds_{ 0, 0, 1920, 1080 };

    HINSTANCE hInstance_ = nullptr;
    std::vector<HWND> overlayHwnds_;
    std::vector<bool> overlayHasContent_;
    std::vector<bool> overlayCommittedBlank_;
    std::vector<bool> overlayWindowShown_;
    std::vector<RECT> lastSubmittedTiles_;
    bool overlaySuspended_ = false;
    HDC screenDC_ = nullptr;
    HDC memDC_ = nullptr;
    HBITMAP dibBitmap_ = nullptr;
    HGDIOBJ oldBitmap_ = nullptr;
    uint8_t* dibBits_ = nullptr;
    int dibW_ = 0;
    int dibH_ = 0;

    bool excludeFromCapture_ = false;
    bool captureExclusionActive_ = false;
    bool dcompMode_ = false;
    bool dcompInitFailed_ = false;
    bool forceDCompForTest_ = false;
    std::unique_ptr<DCompState> dcomp_;
    bool hasMirroredVirtualDisplay_ = false;
    ULONGLONG smallDemandSinceMs_ = 0;
    ULONGLONG lastTopologyMissRefreshMs_ = 0;
    struct TopologySignature {
        int monitorCount = 0;
        int vx = 0;
        int vy = 0;
        int vw = 0;
        int vh = 0;
        bool valid = false;
        bool operator==(const TopologySignature& o) const {
            return valid == o.valid &&
                   monitorCount == o.monitorCount &&
                   vx == o.vx && vy == o.vy &&
                   vw == o.vw && vh == o.vh;
        }
        bool operator!=(const TopologySignature& o) const { return !(*this == o); }
    } lastTopoSig_{};

    // Fast move-only cache: when slow-moving a static resting cursor (morph==0, no trail/sparks/click),
    // the rendered DIB is 100% pixel-identical; UpdateLayeredWindow moves pptDst alone in ~20 us!
    struct StaticBitmapKey {
        bool valid = false;
        int currShape = -1;
        CursorStyle cursorStyle = CursorStyle::Skydive;
        TrailStyle trailStyle = TrailStyle::Comet;
        ThemePreset preset = ThemePreset::Mist;
        float arrowSize = 0.0f;
        float arrowOpacity = 0.0f;
        float glowStrength = 0.0f;
        float glowWidth = 1.0f;
        float shadowOpacity = 0.30f;
        float shadowBlur = 1.0f;
        float dpiScale = 0.0f;
        float clickScale = 0.0f;
        float arrowAngle = 0.0f;
        int w = 0;
        int h = 0;
        float relHeadX = 0.0f;
        float relHeadY = 0.0f;
        std::string customColorHex;
        std::string customAccentHex;
        std::string customGlowColor2Hex;
        std::string customTrailHex;
        std::string customShadowHex;
    } staticCache_;
};

} // namespace fc
