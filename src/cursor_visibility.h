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
           className == L"XamlExplorerHostIslandWindow";
}

// Windows Shell host processes whose captionless CoreWindow / XAML backdrops
// (Start, Search, Quick Settings, Task View, Widgets, IME) are OS UI surfaces,
// never full-screen games or media players.
constexpr bool IsShellHostProcessName(std::wstring_view exeName) noexcept {
    auto eq = [](std::wstring_view a, std::wstring_view b) constexpr noexcept {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            wchar_t ca = (a[i] >= L'A' && a[i] <= L'Z') ? static_cast<wchar_t>(a[i] + 32) : a[i];
            wchar_t cb = (b[i] >= L'A' && b[i] <= L'Z') ? static_cast<wchar_t>(b[i] + 32) : b[i];
            if (ca != cb) return false;
        }
        return true;
    };
    return eq(exeName, L"explorer.exe") ||
           eq(exeName, L"SearchHost.exe") ||
           eq(exeName, L"StartMenuExperienceHost.exe") ||
           eq(exeName, L"ShellExperienceHost.exe") ||
           eq(exeName, L"ShellHost.exe") ||
           eq(exeName, L"TextInputHost.exe") ||
           eq(exeName, L"Widgets.exe") ||
           eq(exeName, L"WidgetBoard.exe") ||
           eq(exeName, L"MicrosoftStartFeedProvider.exe");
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
