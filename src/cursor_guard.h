#pragma once

#include <Windows.h>
#include <array>
#include <functional>
#include <string>
#include <vector>

namespace fc {

enum class CursorShape : int {
    Arrow       = 0,  // OCR_NORMAL      / IDC_ARROW
    Hand        = 1,  // OCR_HAND        / IDC_HAND
    IBeam       = 2,  // OCR_IBEAM       / IDC_IBEAM
    ResizeH     = 3,  // OCR_SIZEWE      / IDC_SIZEWE
    ResizeV     = 4,  // OCR_SIZENS      / IDC_SIZENS
    ResizeNWSE  = 5,  // OCR_SIZENWSE    / IDC_SIZENWSE
    ResizeNESW  = 6,  // OCR_SIZENESW    / IDC_SIZENESW
    Cross       = 7,  // OCR_CROSS       / IDC_CROSS
    MoveAll     = 8,  // OCR_SIZEALL     / IDC_SIZEALL
    AppStarting = 9,  // OCR_APPSTARTING / IDC_APPSTARTING (arrow + spinning liquid arc)
    Wait        = 10, // OCR_WAIT        / IDC_WAIT (luminous spinning liquid ring)
    No          = 11, // OCR_NO          / IDC_NO (unavailable / forbidden slash ring)
    Help        = 12, // 32651           / IDC_HELP (arrow + question mark badge)
    UpArrow     = 13, // OCR_UP          / IDC_UPARROW (vertical up-pointing arrow)
    Pin         = 14, // 32671           / IDC_PIN (arrow + location pin badge)
    Person      = 15, // 32672           / IDC_PERSON (arrow + person badge)
    Grab        = 16, // Application-owned hands have no Win32 system slots
    Grabbing    = 17,
    PanAll      = 18, // Middle-click autoscroll indicator (4-way center)
    PanV        = 19, // Middle-click autoscroll indicator (vertical center)
    PanH        = 20, // Middle-click autoscroll indicator (horizontal center)
    PanN        = 21, // Middle-click autoscroll directional (North .. North-West)
    PanNE       = 22,
    PanE        = 23,
    PanSE       = 24,
    PanS        = 25,
    PanSW       = 26,
    PanW        = 27,
    PanNW       = 28,
    ZoomIn      = 29, // Magnifying glass '+' (browser/PDF/map zoom-in)
    ZoomOut     = 30, // Magnifying glass '-' (browser/PDF/map zoom-out)
    Cell        = 31, // Spreadsheet thick plus selector (cell)
    ColResize   = 32, // Column splitter resize (<-|->)
    RowResize   = 33, // Row splitter resize (^--v)
    VertText    = 34, // Horizontal I-Beam for vertical text
    Copy        = 35, // Current cursor style + '+' copy badge
    Alias       = 36, // Current cursor style + shortcut curved arrow badge
    RightArrow  = 37, // Right-pointing line-selection arrow (Word/Notepad/RichEdit/IDE left margin)
    Count       = 38
};

inline bool IsAnimatedCursorShape(CursorShape s) {
    return s == CursorShape::AppStarting || s == CursorShape::Wait;
}

enum class HardwareSlotMode {
    Native = 0,          // Original Windows system cursors
    Transparent = 1,     // 16 standard slots transparent; Overlay draws full cursor + morph + trail
    CustomHardware = 2   // 16 standard slots replaced by GPU-synthesized 32bpp ARGB hardware cursors (0ms latency)
};

enum class CursorControlMode {
    CustomCursorAndTrail, // Recognized cursor hidden; render unified SDF shape + morph + trail
    TrailOnly,            // Custom app cursor, hardware cursor mode, or user chose not to hide system cursors
    Suspended             // Hidden by app/game, fullscreen game, unliftable higher-band/elevated window, or paused
};

struct CursorGuardState {
    CursorControlMode mode = CursorControlMode::Suspended;
    CursorShape shape = CursorShape::Arrow;
    bool requestTopmostRefresh = false;
    bool hardwareCursorActive = false;
    bool shellBandOccluded = false;
    // True while the hardware slots were swapped for transparent ones so the live
    // SDF overlay can animate a busy cursor shape (Wait / AppStarting).
    bool hardwareDeferredForAnimation = false;
};

class CursorGuard {
public:
    CursorGuard();
    ~CursorGuard();

    bool Initialize();
    void Shutdown();

    // Emergency restore safe to call from crash/exit/guardian handlers
    static void EmergencyRestoreSystemCursors();

    // Immediately restore native Windows cursors (e.g. if overlay presentation fails)
    void ForceRestoreNativeSlots();

    // Returns true if current process is running with genuine Windows UIAccess (ZBID_UIACCESS)
    static bool IsCurrentProcessUIAccess();

    static constexpr size_t kSlotCount = static_cast<size_t>(CursorShape::Grab);

    // Transfer ownership of 16 GPU-synthesized ARGB hardware cursors + exact hotspots.
    // Reinstalls immediately if CustomHardware mode is currently active.
    void SetCustomHardwareCursors(
        const std::array<HCURSOR, kSlotCount>& cursors,
        const std::array<POINT, kSlotCount>& hotspots);
    bool HasCustomHardwareCursors() const { return hasCustomHardwareCursors_; }
    HardwareSlotMode CurrentSlotMode() const { return slotMode_; }

    // Throttled (1000ms) detection of active remote desktop / Parsec streaming session
    bool IsRemoteSessionActive(ULONGLONG nowMs);

    // Throttled (250ms) check of whether the current foreground window (fullscreen game or
    // blacklisted process) should suspend overlays entirely (allowing SW_HIDE for HDR/DirectFlip).
    bool ShouldSuspendForForeground(
        bool pauseInFullscreen,
        const std::vector<std::string>& disabledProcesses,
        ULONGLONG nowMs);

    // Update hiding/hardware slot state and detect exact active cursor shape.
    // desktopAccessible is false when UAC Secure Desktop or Lock Screen is active.
    CursorGuardState Update(
        bool userEnabled,
        bool wantHideSystemCursors,
        bool pauseInFullscreen,
        bool desktopAccessible,
        POINT cursorPt,
        const std::vector<HWND>& overlayWindows,
        const std::vector<std::string>& disabledProcesses = {},
        bool preferHardwareCursor = false);

    // Inject shared Magnification initializer owned by BackdropSampler's STA thread so
    // WC_MAGNIFIER capture and MagShowSystemCursor share one clean process-wide session.
    void SetMagInitProvider(std::function<bool()> fn) { magInitProvider_ = std::move(fn); }

    bool AreSystemCursorsHidden() const { return slotMode_ == HardwareSlotMode::Transparent; }

private:
    bool CreateTransparentCursorSlots();
    void ApplySlotMode(HardwareSlotMode targetMode, bool forceReinstall = false);
    bool DetectShapeFromHandle(HCURSOR hCur, CursorShape& outShape) const;
    bool MatchTransparentSlotClone(HCURSOR hCur, ULONGLONG now, CursorShape& outShape);
    bool TryAppCursor(HCURSOR cursor, ULONGLONG now, CursorShape& shape);
    bool IsFullscreenAppActive(HWND fg) const;
    bool IsDisabledProcessForeground(HWND fg, const std::vector<std::string>& disabledProcesses) const;
    bool IsStrictlyUnliftableWindow(HWND hitHwnd, HWND rootHwnd, DWORD selfBand,
                                    bool* outShellBandAbove = nullptr) const;
    bool IsPointOccludedAboveOverlays(POINT pt, const std::vector<HWND>& overlayWindows,
                                      bool& outRequestTopmost, bool& outHardOccluded,
                                      bool& outShellBandOccluded);

    using GetWindowBandFn = BOOL(WINAPI*)(HWND, PDWORD);

    std::array<HCURSOR, kSlotCount> transparentCursors_{};
    std::array<HCURSOR, kSlotCount> customHardwareCursors_{};
    std::array<HCURSOR, kSlotCount> savedCursors_{};
    std::array<HCURSOR, kSlotCount> sharedHandles_{};
    std::array<bool, kSlotCount> slotActive_{};
    std::array<bool, kSlotCount> slotModified_{};
    POINT customSlot0Hotspot_{ 12, 12 };
    bool hasCustomHardwareCursors_ = false;
    HardwareSlotMode slotMode_ = HardwareSlotMode::Native;

    GetWindowBandFn getWindowBand_ = nullptr;
    DWORD selfOverlayBand_ = 1; // ZBID_DESKTOP by default; queried live from overlay HWND
    bool selfBandQueried_ = false;

    bool initialized_ = false;
    bool selfElevated_ = false;
    bool selfUIAccess_ = false;
    bool magInitialized_ = false;
    bool magOwnedLocally_ = false;
    std::function<bool()> magInitProvider_;
    ULONGLONG retryMagAfter_ = 0;
    HCURSOR grabCursor_ = nullptr;
    CursorShape cachedGrab_ = CursorShape::Count;
    ULONGLONG grabCacheUntil_ = 0;
    ULONGLONG lastAppCursorMs_ = 0;
    HCURSOR blankCheckCursor_ = nullptr;
    CursorShape cachedBlankSlot_ = CursorShape::Count;
    ULONGLONG blankCheckUntil_ = 0;
    HCURSOR blankAppCheckCursor_ = nullptr;
    ULONGLONG blankAppCheckUntil_ = 0;
    bool cachedBlankApp_ = false;
    bool occludedState_ = false;
    bool cachedZOrderOccluded_ = false;
    bool cachedZOrderShellBand_ = false;
    bool cachedHitShellBand_ = false;
    HWND cachedHitRoot_ = nullptr;
    HWND lastLiftAttemptHwnd_ = nullptr;
    int liftAttemptsForHwnd_ = 0;
    bool cachedHitUnliftable_ = false;
    ULONGLONG lastZOrderPollMs_ = 0;
    ULONGLONG lastOcclusionChangeMs_ = 0;
    ULONGLONG lastFullscreenCheckMs_ = 0;
    HWND lastForeground_ = nullptr;
    ULONGLONG lastEmergencyRestoreMs_ = 0;
    ULONGLONG lastRestoreAttemptMs_ = 0;
    ULONGLONG lastLiftAttemptMs_ = 0;
    ULONGLONG lastSlotVerifyMs_ = 0;
    ULONGLONG lastRemoteCheckMs_ = 0;
    HWND cachedParsecHwnd_ = nullptr;
    bool cachedRemoteActive_ = false;
    bool cachedFullscreen_ = false;
};

} // namespace fc
