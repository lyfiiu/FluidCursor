#pragma once

#include <atomic>
#include <mutex>
#include <string_view>

namespace fc {

// Keep the app's cursor-visibility decision separate from the state of our
// installed standard cursor slots. An app can temporarily hide the pointer
// and show it again before our next poll.
enum class CursorVisibilityAction {
    RestoreAndSuspend,
    RetainAndSuspend,
    RestoreAndTrail,
    HideAndDetect,
};

constexpr CursorVisibilityAction DecideCursorVisibility(
    bool cursorInfoOk, bool showing, bool hasCursorHandle, bool systemSuppressed,
    bool overlayOccluded, bool wantHideSystemCursors) {
    if (!cursorInfoOk || systemSuppressed || overlayOccluded) {
        return CursorVisibilityAction::RestoreAndSuspend;
    }
    // SetCursor(nullptr) removes the pointer even if a visibility counter
    // remains nonnegative. It has no glyph to replace.
    if (!showing || !hasCursorHandle) {
        return wantHideSystemCursors ? CursorVisibilityAction::RetainAndSuspend
                                     : CursorVisibilityAction::RestoreAndSuspend;
    }
    return wantHideSystemCursors ? CursorVisibilityAction::HideAndDetect
                                 : CursorVisibilityAction::RestoreAndTrail;
}

// DWM composites the hardware cursor above every Z-order band. When a strictly
// higher-band shell surface (Alt+Tab / Task View / Start on a non-UIAccess
// install) blocks our software overlay, installing the custom hardware slots
// keeps the tool's cursor visible there instead of restoring the native arrow.
// Security / lock / screenshot surfaces are intentionally excluded: they are
// hard-occluded without shellBandOccluded.
constexpr bool ShouldFallbackToHardwareCursor(
    bool cursorInfoOk, bool wantHideSystemCursors, bool hasCustomHardwareCursors,
    bool shellBandOccluded, bool systemSuppressed, bool selfUIAccess) {
    // UIAccess overlays already render above shell UI with full morph / trail;
    // never downgrade them to the trail-less hardware cursor fallback.
    return cursorInfoOk && !systemSuppressed && !selfUIAccess && wantHideSystemCursors &&
           hasCustomHardwareCursors && shellBandOccluded;
}

// A baked custom hardware cursor slot holds ONE still frame. Windows animates the native
// Wait / AppStarting (spinner) glyphs itself, but a baked HCURSOR can never advance, so
// hardware-pointer mode freezes those busy animations on the bake frame (#110: "pointer
// animation stuck on a frame"). While such an animated shape is actually visible and not
// occluded, hand it back to the live SDF overlay (which advances MotionSnapshot::timeSec)
// instead of drawing the frozen hardware slot. Every static shape keeps the 0 ms hardware
// pointer, and hidden/occluded busy cursors keep the hardware slot so nothing vanishes.
constexpr bool ShouldDeferHardwareCursorToOverlay(
    bool cursorInfoOk, bool showing, bool hasCursorHandle, bool occluded, bool animatedShape) {
    return cursorInfoOk && showing && hasCursorHandle && !occluded && animatedShape;
}

// Shell-owned full-screen surfaces are not full-screen applications. In
// particular, the Windows 11 Start / Task View / Alt+Tab surfaces are hosted by
// explorer.exe in captionless MultitaskingViewFrame / XamlExplorerHostIslandWindow
// windows. Treating them as full-screen games would make pauseInFullscreen restore
// native cursors whenever Start, Task View, or Alt+Tab opens.
constexpr bool IsShellUiWindowClass(std::wstring_view className) noexcept {
    return className == L"Progman" ||
           className == L"WorkerW" ||
           className == L"Shell_TrayWnd" ||
           className == L"Shell_SecondaryTrayWnd" ||
           className == L"MultitaskingViewFrame" ||
           className == L"TaskSwitcherWnd" ||
           className == L"TaskSwitcherOverlayWnd" ||
           className == L"XamlExplorerHostIslandWindow" ||
           className == L"Xaml_WindowedPopupClass" ||
           className == L"PopupHost" ||
           className == L"Microsoft.UI.Content.PopupWindowSiteBridge" ||
           className == L"Windows.UI.Composition.DesktopWindowContentBridge" ||
           className == L"NotifyIconOverflowWindow" ||
           className == L"TopLevelWindowForOverflowXamlIsland" ||
           className == L"ControlCenterWindow";
}

constexpr bool EqualsAsciiIgnoreCase(std::wstring_view a, std::wstring_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        wchar_t ca = (a[i] >= L'A' && a[i] <= L'Z') ? static_cast<wchar_t>(a[i] + 32) : a[i];
        wchar_t cb = (b[i] >= L'A' && b[i] <= L'Z') ? static_cast<wchar_t>(b[i] + 32) : b[i];
        if (ca != cb) return false;
    }
    return true;
}

// Windows Shell host processes whose captionless CoreWindow / XAML backdrops
// (Start, Search, Quick Settings, Task View, Widgets, IME) are OS UI surfaces,
// never full-screen games or media players.
constexpr bool IsShellHostProcessName(std::wstring_view exeName) noexcept {
    return EqualsAsciiIgnoreCase(exeName, L"explorer.exe") ||
           EqualsAsciiIgnoreCase(exeName, L"SearchHost.exe") ||
           EqualsAsciiIgnoreCase(exeName, L"StartMenuExperienceHost.exe") ||
           EqualsAsciiIgnoreCase(exeName, L"ShellExperienceHost.exe") ||
           EqualsAsciiIgnoreCase(exeName, L"ShellHost.exe") ||
           EqualsAsciiIgnoreCase(exeName, L"TextInputHost.exe") ||
           EqualsAsciiIgnoreCase(exeName, L"Widgets.exe") ||
           EqualsAsciiIgnoreCase(exeName, L"WidgetBoard.exe") ||
           EqualsAsciiIgnoreCase(exeName, L"MicrosoftStartFeedProvider.exe");
}

// Bongo Cat is a desktop pet with a transparent Unity window that spans the
// monitor. Clicking it can foreground it, but it is not a full-screen game and
// must not trigger pauseInFullscreen.
constexpr bool IsDesktopPetProcessName(std::wstring_view exeName) noexcept {
    return EqualsAsciiIgnoreCase(exeName, L"BongoCat.exe");
}

// An app-owned cursor (such as Chromium's pan cursor) is hidden with a
// temporary Magnification override. Keep that override while the overlay is
// drawing the pointer itself: Chromium can briefly report the standard arrow
// between two app-owned pan cursors. Releasing the override on that frame
// exposes the native pan glyph until the next frame detects it again.
constexpr bool ShouldRestoreGrabCursor(
    bool standardShape, bool transparentClone, bool appOwnedShape) {
    return !(standardShape || transparentClone || appOwnedShape);
}

// If restoring the native cursor failed, retry on later frames where the
// overlay is still drawing a standard shape. A normal transient arrow between
// pan handles does not have a pending restore, so it never releases the
// Magnification override.
constexpr bool ShouldAttemptGrabRestore(
    bool standardShape, bool transparentClone, bool appOwnedShape,
    bool restorePending) {
    return ShouldRestoreGrabCursor(standardShape, transparentClone, appOwnedShape) ||
           ((standardShape || transparentClone) && restorePending);
}

// State of the temporary Magnification override used for app-owned cursors.
// Kept separate from CursorGuard's OS calls so the restore/retry transitions
// can be tested without touching the desktop cursor.
class GrabCursorOverride {
public:
    bool IsHidden() const noexcept {
        return hidden_.load(std::memory_order_acquire);
    }
    bool HasRestorePending() const noexcept {
        return restorePending_.load(std::memory_order_acquire);
    }
    bool BeginRestore() noexcept {
        return hidden_.exchange(false, std::memory_order_acq_rel);
    }
    void FinishRestore(bool success) noexcept {
        if (success) {
            restorePending_.store(false, std::memory_order_release);
        } else {
            hidden_.store(true, std::memory_order_release);
            restorePending_.store(true, std::memory_order_release);
        }
    }
    // Shutdown can only drop ownership of the override when the native
    // cursor was actually restored. If MagShowSystemCursor(TRUE) failed, keep
    // the pending state so a later EmergencyRestore retry still runs.
    bool CanReleaseForShutdown() const noexcept {
        return !IsHidden() && !HasRestorePending();
    }
    void OnHideSucceeded() noexcept {
        hidden_.store(true, std::memory_order_release);
        restorePending_.store(false, std::memory_order_release);
    }
    void Reset() noexcept {
        hidden_.store(false, std::memory_order_release);
        restorePending_.store(false, std::memory_order_release);
    }

    // Composite sequences shared by the render thread (hide) and the UI/crash
    // restore paths. They must be atomic with respect to each other: BeginRestore()
    // clears hidden_ before MagShowSystemCursor(TRUE), so an interleaved hide can
    // otherwise finish with hidden_ == true while the last OS call showed the
    // cursor. Recursive so a crash handler on a thread interrupted inside a
    // sequence can still restore.
    template <class HideFn>
    bool HideIfNeeded(HideFn&& hide) {
        std::lock_guard<std::recursive_mutex> lk(mutex_);
        if (IsHidden()) return true;
        if (!hide()) return false;
        OnHideSucceeded();
        return true;
    }

    template <class RestoreFn>
    void RestoreExclusive(RestoreFn&& restore) {
        std::lock_guard<std::recursive_mutex> lk(mutex_);
        if (!BeginRestore()) return;
        FinishRestore(restore());
    }

    void ResetIfCanRelease() {
        std::lock_guard<std::recursive_mutex> lk(mutex_);
        if (CanReleaseForShutdown()) Reset();
    }

private:
    mutable std::recursive_mutex mutex_;
    std::atomic<bool> hidden_{false};
    std::atomic<bool> restorePending_{false};
};

} // namespace fc
