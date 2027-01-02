#pragma once

#include "config.h"
#include "custom_skin.h"
#include "motion_engine.h"
#include "sdf_rasterizer.h"

#include <Windows.h>
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Gdiplus {
class Bitmap;
class Graphics;
}

namespace fc {

enum class HwPointerStatus : int {
    SoftwareNormal = 0,
    HardwareLocal = 1,
    HardwareRemote = 2,
    SoftwareBlockedInvertColor = 3,
    SoftwareBlockedInvertBW = 4,
    SoftwareBlockedRainbow = 5,
    SoftwareBlockedNative = 6,
    SoftwareBlockedCustomSkin = 7,
    SoftwareFallback = 8
};

struct SettingsCallbacks {
    std::function<bool(const AppConfig& cfg, bool saveToDisk)> onConfigChanged;
    std::function<bool(bool forceOverwrite)> onRetrySave;
    std::function<void(bool enabled)> onEnabledChanged;
    std::function<void()> onOpenConfigFile;
    std::function<void()> onRestoreCursors;
    std::function<void(bool enabled)> onAutoStartChanged;
    std::function<void()> onToggleUIAccess;
    std::function<void()> onCheckUpdates;
    std::function<void()> onSettingsClosed;
    std::function<bool(bool isSettingsHotkey, const std::string& spec)> onTryRegisterHotkey;
};

class SettingsUI {
public:
    SettingsUI();
    ~SettingsUI();

    void ShowOrFocus(
        HINSTANCE hInstance,
        HICON windowIcon,
        bool enabled,
        const AppConfig& cfg,
        bool autoStart,
        bool uiAccessActive,
        const SettingsCallbacks& callbacks);

    // Sync UI when config/enabled changes externally (hotkey, tray menu, config.json hot-reload)
    void SyncFromState(bool enabled, const AppConfig& cfg, bool autoStart, bool uiAccessActive);
    void SetHotkeyConflicts(bool toggleConflict, bool settingsConflict);
    void SetConfigSaveState(bool saveFailed, bool autoSavePaused);
    void SetHardwareStatus(HwPointerStatus status);

    void Close();
    bool IsOpen() const { return hwnd_ != nullptr && IsWindow(hwnd_); }
    HWND Handle() const { return hwnd_; }

    enum class HitKind {
        None,
        NavTab,
        MasterToggle,
        CursorTile,
        TrailTile,
        ColorModeSeg,
        ColorSwatch,
        MorphTile,
        ToggleSwitch,
        Slider,
        EngineCard,
        CapsPosSeg,
        UiThemeSeg,
        HotkeyPill,
        ActionButton
    };

    struct HitItem {
        HitKind kind = HitKind::None;
        int id = 0;
        RECT rect{};
        bool scrolls = false;
    };
    struct LanguageOption {
        std::string id;
        std::wstring label;
    };

private:
    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK StaticInlineEditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    void RefreshSystemTheme();
    void ApplyWindowTheme();
    void SyncDialogLabels() const;
    void SaveNow();
    bool ConfirmDiscardOrSaveBeforeClose();
    int EffectivePreviewHover(ULONGLONG nowMs) const;
    void EnsurePreviewBitmaps();
    void RebuildLayout();
    void RecomputeHoverFromCursor();
    void Paint(HDC hdc, const RECT* dirtyRect = nullptr);
    // Optional measurement observer used by the off-screen layout regression test.
    struct TextBounds { float x, y, width, height; };
    using TextAudit = std::function<void(std::wstring_view, TextBounds, bool)>;
    void PaintCanvas(HDC hdc, int width, int height, const TextAudit& audit = {});
    void DrawLivePreviewStage(Gdiplus::Graphics& g, const RECT& stageRect, const TextAudit& audit,
                              const std::function<void(const wchar_t*, float, float, float, float, bool)>& drawBadge);
    void StepLivePreview(double dtSec);
    void SyncPreviewTimer();
    void ReleasePreviewResources();
    RECT LivePreviewStageRect() const;
    friend struct SettingsLayoutTest;
    bool IsItemEnabled(const HitItem& item) const;
    void HandleClick(HitItem item);
    void ShowPresetMenu(const RECT& anchor);
    // Asks before replacing a saved preset with the current appearance, then replaces
    // only the same preset in the same slot (config.json can hot-reload meanwhile).
    bool ConfirmOverwriteUserPreset(size_t idx);
    void ShowExclusionsMenu(const RECT& anchor);
    void UndoChange();
    void FinishSliderDrag(bool cancel);
    void AdoptConfig(const AppConfig& cfg);
    bool UpdateSliderFromX(int sliderId, int mouseX);
    void NudgeSlider(int sliderId, int stepDelta);
    void BeginSliderInlineEdit(int sliderId, const RECT& badgeRect);
    void CommitSliderInlineEdit(bool applyValue);
    void PickColor(int swatchIdx);
    bool PickCustomSkinFile();
    bool HandleHotkeyCaptureKey(WPARAM vk);
    void NotifyConfigChanged(bool saveToDisk, bool syncPreset);
    void UpdateHover(int x, int y);
    int HitTestAt(int x, int y) const;
    void MoveKeyboardFocus(int delta);
    bool HandleFocusedKey(WPARAM vk);
    void ClampScrollOffset();
    std::vector<LanguageOption> LanguageOptions() const;
    RECT LanguagePopupBounds(int width, int height);
    RECT LanguagePopupItemRect(int width, int height, size_t optionIndex);
    void OpenLanguagePopup();
    void CloseLanguagePopup();
    void SelectLanguageOption(size_t optionIndex);
    void MoveLanguagePopupFocus(int delta);
    void RequestRepaint();
    void RequestPreviewRepaint();

    int S(int dip) const;
    float Sf(float dip) const;

    HINSTANCE hInstance_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    ULONG_PTR gdiplusToken_ = 0;
    HICON cachedBigIcon_ = nullptr;
    HICON cachedSmIcon_ = nullptr;
    bool wndClassRegistered_ = false;

    bool darkMode_ = true;
    COLORREF systemAccent_ = RGB(96, 205, 255);
    bool minimized_ = false;
    int activeTab_ = 0;
    struct Section {
        int top, height;
        const wchar_t* title;
        const wchar_t* hint;
    };
    std::vector<Section> sections_;
    int scrollTopPx_ = 0;
    int clientHDip_ = 640;
    int contentScrollY_ = 0;
    int contentMaxScrollY_ = 0;
    int hoverIndex_ = -1;
    int previewHoverIndex_ = -1;
    int activeSliderId_ = -1;
    bool sliderDirtyPending_ = false;
    int wheelAccum_ = 0;
    int wheelSliderId_ = -1;
    int scrollRemainder_ = 0;
    int pressedIndex_ = -1;
    HitKind focusKind_ = HitKind::None;
    int focusId_ = -1;
    HWND inlineEditHwnd_ = nullptr;
    int editingSliderId_ = -1;
    WNDPROC origEditProc_ = nullptr;
    HFONT inlineEditFont_ = nullptr;
    bool languagePopupOpen_ = false;
    int languagePopupHover_ = -1;
    int languagePopupFocus_ = 0;
    int languagePopupScroll_ = 0;
    int capturingHotkeyId_ = -1; // -1 = none, 0 = toggleHotkey, 1 = settingsHotkey
    bool hotkeyConflict_[2]{ false, false };
    bool configSaveFailed_ = false;
    bool configAutoSavePaused_ = false;
    HwPointerStatus hwStatus_ = HwPointerStatus::SoftwareNormal;
    bool trackingMouse_ = false;
    bool previewTimerRunning_ = false;

    // Live 60 FPS animated effect preview engine (strictly continuous: never teleports!)
    MotionEngine previewMotion_;
    MotionSnapshot previewSnap_;
    bool previewMotionInit_ = false;
    float previewCurX_ = 0.0f;
    float previewCurY_ = 0.0f;
    float previewBlendStartX_ = 0.0f;
    float previewBlendStartY_ = 0.0f;
    double previewBlendElapsed_ = 1.0;
    double previewBlendDur_ = 0.24;
    double previewClockSec_ = 1.35;
    double previewDemoElapsed_ = 1.35;
    double previewLastTickSec_ = 0.0;
    int previewLastDemoKey_ = -1;
    int previewLastPattern_ = -1;
    int previewPendingPattern_ = -1;
    ULONGLONG previewPendingSinceMs_ = 0;
    int previewHoldHoverIndex_ = -1;
    ULONGLONG previewHoldUntilMs_ = 0;
    bool previewPrevDown_ = false;
    std::unique_ptr<Gdiplus::Bitmap> livePreviewBmp_;
    std::vector<uint8_t> previewOverlayBuf_;
    BackdropSnapshot previewSplitBackdrop_;
    int previewBackdropW_ = 0;
    int previewBackdropH_ = 0;
    bool previewBackdropSplit_ = false;
    bool previewBackdropDark_ = true;

    SettingsCallbacks callbacks_{};
    AppConfig currentCfg_{};
    AppConfig committedCfg_{};
    AppConfig diskSavedCfg_{};
    bool hasUnsavedChanges_ = false;
    std::vector<AppConfig> history_;
    bool currentEnabled_ = true;
    bool currentAutoStart_ = false;
    bool currentUIAccess_ = false;
    COLORREF customColorSlots_[16]{};

    std::vector<HitItem> hitItems_;

    // Live SDF-rendered preview bitmaps (guaranteed 100% pixel-identical to screen cursor & trail)
    SdfRasterizer previewRast_;
    CustomSkinManager previewSkin_;
    std::array<std::unique_ptr<Gdiplus::Bitmap>, 6> cursorPreviews_;
    std::unique_ptr<Gdiplus::Bitmap> customSkinPreview_;
    std::array<std::unique_ptr<Gdiplus::Bitmap>, 5> trailPreviews_;
    std::string previewCacheKey_;
};

} // namespace fc
