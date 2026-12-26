#pragma once

#include <atomic>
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

// Shell-owned full-screen surfaces are not full-screen applications. In
// particular, the Windows 11 Start / Task View surface is hosted by
// explorer.exe in a captionless MultitaskingViewFrame window. Treating it as
// a full-screen game would make pauseInFullscreen restore native cursors over
// the whole desktop whenever the Start menu is opened above a game.
constexpr bool IsShellUiWindowClass(std::wstring_view className) noexcept {
    return className == L"Progman" ||
           className == L"WorkerW" ||
           className == L"Shell_TrayWnd" ||
           className == L"Shell_SecondaryTrayWnd" ||
           className == L"MultitaskingViewFrame" ||
           className == L"TaskSwitcherWnd";
}

// Windows 11 Task View (Win+Tab) is hosted by explorer.exe in a captionless
// full-screen Windows.UI.Core.CoreWindow titled "Task View" (window band 5).
// It is not covered by IsShellUiWindowClass because the same window class is
// used by genuine UWP applications, including full-screen ones. Only the
// explorer.exe host is a shell surface; a real UWP game must still pause via
// pauseInFullscreen.
constexpr bool IsShellUiCoreWindow(std::wstring_view className, std::wstring_view processName) noexcept {
    return className == L"Windows.UI.Core.CoreWindow" &&
           (processName == L"explorer.exe" || processName == L"explorer");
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

private:
    std::atomic<bool> hidden_{false};
    std::atomic<bool> restorePending_{false};
};

} // namespace fc
