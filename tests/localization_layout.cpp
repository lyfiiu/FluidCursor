#include "../src/localization.h"
#include "../src/settings_ui.h"

#include <algorithm>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace fc {
struct SettingsLayoutTest {
    static std::string Narrow(const std::wstring& value) {
        std::string result;
        result.reserve(value.size());
        for (const wchar_t c : value) result.push_back(static_cast<char>(c));
        return result;
    }

    static bool Inside(const RECT& rect, int width, int height) {
        return rect.left >= 0 && rect.top >= 0 && rect.right <= width && rect.bottom <= height;
    }

    static bool Inside(const RECT& inner, const RECT& outer) {
        return inner.left >= outer.left && inner.top >= outer.top &&
               inner.right <= outer.right && inner.bottom <= outer.bottom;
    }

    static bool Positive(const RECT& rect) {
        return rect.right > rect.left && rect.bottom > rect.top;
    }

    static bool Overlap(const RECT& a, const RECT& b) {
        return std::min(a.right, b.right) > std::max(a.left, b.left) &&
               std::min(a.bottom, b.bottom) > std::max(a.top, b.top);
    }

    static bool Empty(const RECT& rect) {
        return !Positive(rect);
    }

    // Used as an independent negative control: the layout should only reject
    // the deliberately impossible label below, not this realistic one.
    static void AuditText(std::initializer_list<UINT> dpis, int& cases, int& checks, int& failures) {
        SettingsUI ui;
        HDC screen = GetDC(nullptr);
        HDC dc = CreateCompatibleDC(screen);
        HBITMAP bitmap = CreateCompatibleBitmap(screen, 1600, 1400);
        if (!dc || !bitmap) {
            if (bitmap) DeleteObject(bitmap);
            if (dc) DeleteDC(dc);
            if (screen) ReleaseDC(nullptr, screen);
            ++failures;
            return;
        }
        const HGDIOBJ old = SelectObject(dc, bitmap);
        const int width = ui.S(740), height = ui.S(640);
        ui.languagePopupOpen_ = true;
        for (const UINT dpi : dpis) {
            ui.dpi_ = dpi;
            ui.RebuildLayout();
            ui.PaintCanvas(dc, width, height, [&](std::wstring_view label,
                                         SettingsUI::TextBounds bounds, bool fits) {
                ++checks;
                if (!fits || bounds.x < -1 || bounds.y < -1 ||
                    bounds.x + bounds.width > width + 1 ||
                    bounds.y + bounds.height > height + 1) {
                    ++failures;
                    std::fwprintf(stderr, L"Diagnostic popup text does not fit: DPI %u: %.*ls\n",
                                  dpi, static_cast<int>(label.size()), label.data());
                }
            });
            ++cases;
        }
        SelectObject(dc, old);
        DeleteObject(bitmap);
        DeleteDC(dc);
        ReleaseDC(nullptr, screen);
    }

    // Exercise actual event handlers without installing cursors, global hotkeys or a tray icon.
    static bool CheckInteractions() {
        using Kind = SettingsUI::HitKind;
        using Item = SettingsUI::HitItem;
        SettingsUI panel;
        int previews = 0, saves = 0;
        AppConfig applied;
        panel.callbacks_.onConfigChanged = [&](const AppConfig& cfg, bool save) {
            if (save) ++saves;
            else ++previews;
            applied = cfg;
            return true;
        };
        auto find = [&](Kind kind, int ordinal = 0) {
            for (auto& it : panel.hitItems_) {
                if (it.kind == kind && ordinal-- == 0) return it;
            }
            return Item{};
        };
        auto page = [&](int index) {
            panel.WndProc(nullptr, WM_KEYDOWN, '1' + index, 0);
        };
        auto drag = [&](const Item& slider, int x) {
            panel.activeSliderId_ = slider.id;
            panel.UpdateSliderFromX(slider.id, x);
        };
        auto release = [&](int x) {
            panel.WndProc(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(x, 0));
        };
        auto test = [](bool ok, int line) {
            if (!ok) std::fprintf(stderr, "Settings interaction failed at line %d\\n", line);
            return ok;
        };
#define CHECK_UI(expr) do { if (!test((expr), __LINE__)) return false; } while (0)
        panel.RebuildLayout();
        const auto size = find(Kind::Slider);
        CHECK_UI(size.kind == Kind::Slider);
        const auto before = panel.currentCfg_;
        // Clicking a control focuses it; clicking blank space must clear that
        // focus so the ring can be dismissed with the mouse again.
        panel.HandleClick(find(Kind::NavTab));
        CHECK_UI(panel.focusKind_ == Kind::NavTab && panel.focusId_ == 0);
        panel.WndProc(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(735, 635));
        CHECK_UI(panel.focusKind_ == Kind::None && panel.focusId_ == -1);
        panel.WndProc(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(735, 635));
        panel.WndProc(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(size.rect.left + 8, size.rect.top + 5));
        CHECK_UI(panel.activeSliderId_ == -1 && panel.currentCfg_ == before);
        for (int x = 360; x <= 630; ++x) drag(size, x);
        CHECK_UI(saves == 0 && previews == 45 && applied.arrowSize == 56);
        release(630);
        panel.WndProc(nullptr, WM_CAPTURECHANGED, 0, 0);
        CHECK_UI(saves == 1 && panel.history_.size() == 1);
        drag(size, 630);
        release(630);
        CHECK_UI(saves == 1 && previews == 45);
        drag(size, 360);
        panel.WndProc(nullptr, WM_KEYDOWN, VK_ESCAPE, 0);
        CHECK_UI(saves == 1 && applied.arrowSize == 56 && applied == panel.currentCfg_);
        drag(size, 360);
        panel.WndProc(nullptr, WM_CAPTURECHANGED, 0, 0);
        release(360);
        CHECK_UI(saves == 2 && applied.arrowSize == 12);
        panel.UndoChange();
        CHECK_UI(applied.arrowSize == 56);
        panel.UndoChange();
        CHECK_UI(applied == before && panel.history_.empty());

        // A real EDIT child tests numeric commit/cancel without showing the panel.
        panel.hInstance_ = GetModuleHandleW(nullptr);
        panel.hwnd_ = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 740, 640,
                                      nullptr, nullptr, panel.hInstance_, nullptr);
        CHECK_UI(panel.hwnd_);
        const RECT badge{640, size.rect.top, 706, size.rect.bottom};
        for (const auto* invalid : {L"25px", L"NaN", L"2.5.6", L""}) {
            panel.BeginSliderInlineEdit(size.id, badge);
            CHECK_UI(panel.inlineEditHwnd_);
            SetWindowTextW(panel.inlineEditHwnd_, invalid);
            panel.CommitSliderInlineEdit(true);
            CHECK_UI(panel.currentCfg_ == before);
        }
        panel.BeginSliderInlineEdit(size.id, badge);
        SetWindowTextW(panel.inlineEditHwnd_, L"41");
        SendMessageW(panel.inlineEditHwnd_, WM_KEYDOWN, VK_ESCAPE, 0);
        CHECK_UI(panel.currentCfg_ == before && !panel.inlineEditHwnd_);
        panel.BeginSliderInlineEdit(size.id, badge);
        SetWindowTextW(panel.inlineEditHwnd_, L"  41 ");
        SendMessageW(panel.inlineEditHwnd_, WM_KEYDOWN, VK_RETURN, 0);
        CHECK_UI(applied.arrowSize == 41 && !panel.inlineEditHwnd_);
        panel.UndoChange();

        // A click outside the open language popup is consumed by the popup
        // branch; it must also clear the language button's focus ring in the
        // same click, not leave it for a second click. ACT_LANGUAGE == 6.
        panel.focusKind_ = Kind::ActionButton;
        panel.focusId_ = 6;
        panel.languagePopupOpen_ = true;
        panel.languagePopupHover_ = -1;
        panel.WndProc(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(735, 635));
        CHECK_UI(!panel.languagePopupOpen_ && panel.focusKind_ == Kind::None && panel.focusId_ == -1);

        panel.Close();

        CHECK_UI(find(Kind::ColorSwatch).id != 0);
        panel.HandleClick(find(Kind::ColorModeSeg));
        CHECK_UI(find(Kind::ColorSwatch).id == 0 && applied.invertMode == InvertMode::Off);
        const int afterColor = saves;
        panel.HandleClick(find(Kind::ColorModeSeg));
        CHECK_UI(saves == afterColor);
        // An external replace (tray preset, config.json hot-reload) must not
        // wipe the Undo stack: the state committed before it becomes one more
        // Undo step, so the user can still go back after the sync.
        panel.currentCfg_.arrowSize = panel.currentCfg_.arrowSize == 30.0f ? 31.0f : 30.0f;
        panel.NotifyConfigChanged(true, true);
        const size_t historyBeforeAdopt = panel.history_.size();
        const AppConfig committedBeforeAdopt = panel.committedCfg_;
        CHECK_UI(historyBeforeAdopt > 0);
        auto external = panel.currentCfg_;
        external.sparkParticles = true;
        external.SyncPresetFromValues();
        CHECK_UI(external != committedBeforeAdopt);
        panel.AdoptConfig(external);
        CHECK_UI(panel.history_.size() == historyBeforeAdopt + 1);
        CHECK_UI(panel.history_.back() == committedBeforeAdopt);
        CHECK_UI(panel.committedCfg_ == external && panel.currentCfg_ == external);
        panel.UndoChange();
        CHECK_UI(panel.currentCfg_ == committedBeforeAdopt && panel.history_.size() == historyBeforeAdopt);
        panel.AdoptConfig(external); // re-apply the external state for the rest of the test
        page(1);
        const auto toggle = find(Kind::ToggleSwitch);
        panel.HandleClick(toggle);
        CHECK_UI(!applied.enableTrail && applied.sparkParticles);
        const auto off = applied;
        for (const auto& it : panel.hitItems_) {
            if (it.kind == Kind::Slider || it.kind == Kind::TrailTile || it.kind == Kind::ColorSwatch ||
                (it.kind == Kind::ToggleSwitch && it.id != toggle.id)) {
                CHECK_UI(!panel.IsItemEnabled(it));
                CHECK_UI(panel.HitTestAt(it.rect.left + 5, it.rect.top + 5) == -1);
                panel.HandleClick(it);
            }
        }
        CHECK_UI(panel.currentCfg_ == off);
        panel.HandleClick(toggle);
        CHECK_UI(applied.enableTrail && applied.sparkParticles);
        page(2);
        const auto speed = find(Kind::Slider);
        const float originalFull = applied.morphFullSpeed;
        drag(speed, 630);
        CHECK_UI(applied.morphFullSpeed >= applied.morphStartSpeed + 120);
        drag(speed, 400);
        release(400);
        CHECK_UI(applied.morphFullSpeed == originalFull);
        drag(find(Kind::Slider, 1), 630);
        release(630);
        CHECK_UI(applied.morphFullSpeed == 4000);
        drag(find(Kind::Slider, 4), 630);
        release(630);
        CHECK_UI(applied.autoHideDelaySec == 300);
        // Undo must be unavailable while a slider drag owns the mouse: the
        // button's enabled state has to match UndoChange()'s own guard.
        const Item undoButton{Kind::ActionButton, 12}; // ACT_UNDO_PROFILE
        const AppConfig committedBeforeDrag = panel.committedCfg_;
        drag(speed, 500);
        CHECK_UI(panel.activeSliderId_ >= 0 && !panel.history_.empty());
        CHECK_UI(!panel.IsItemEnabled(undoButton));
        external = before;
        external.disabledProcesses = {"Editor.exe"};
        panel.AdoptConfig(external);
        CHECK_UI(panel.activeSliderId_ == -1 && panel.currentCfg_ == external);
        CHECK_UI(panel.IsItemEnabled(undoButton));
        release(500);
        CHECK_UI(panel.currentCfg_ == external);
        // The state committed before the drag is what Undo restores, not the
        // half-dragged preview value.
        panel.UndoChange();
        CHECK_UI(panel.currentCfg_ == committedBeforeDrag);

        // Small work areas: all fixed actions are visible. Tab skips disabled
        // controls and brings the focused row into view below the preview.
        panel.clientHDip_ = 420;
        panel.configAutoSavePaused_ = true;
        panel.currentCfg_.enableHotkeys = false;
        panel.currentCfg_.capsLockIndicator = true;
        for (UINT dpi : {96u, 120u, 144u, 192u}) {
            panel.dpi_ = dpi;
            for (int tab = 0; tab < 5; ++tab) {
                page(tab);
                panel.RebuildLayout();
                CHECK_UI(panel.activeTab_ == tab && panel.contentMaxScrollY_ > 0);
                for (size_t i = 0; i < panel.hitItems_.size(); ++i) {
                    const auto& a = panel.hitItems_[i];
                    if (a.scrolls) continue;
                    CHECK_UI(Inside(a.rect, panel.S(740), panel.S(420)));
                    for (size_t j = 0; j < i; ++j) {
                        const auto& b = panel.hitItems_[j];
                        RECT overlap{};
                        CHECK_UI(b.scrolls || !IntersectRect(&overlap, &a.rect, &b.rect));
                    }
                }
                const auto steps = panel.hitItems_.size();
                bool scrolled = false;
                for (size_t n = 0; n < steps; ++n) {
                    panel.MoveKeyboardFocus(1);
                    const auto it = std::find_if(panel.hitItems_.begin(), panel.hitItems_.end(), [&](const Item& hit) {
                        return hit.kind == panel.focusKind_ && hit.id == panel.focusId_;
                    });
                    CHECK_UI(it != panel.hitItems_.end() && panel.IsItemEnabled(*it));
                    CHECK_UI(!it->scrolls || (it->rect.top >= panel.scrollTopPx_ && it->rect.bottom <= panel.S(420)));
                    scrolled |= panel.contentScrollY_ > 0;
                }
                CHECK_UI(scrolled);
            }
        }
        // The same custom colors can use different shadow rules after the
        // base preset or inversion mode changes (#87).
        SdfRasterizer raster;
        AppConfig cfg;
        cfg.customColorHex = "#FAFAFA";
        cfg.SyncPresetFromValues();
        const float invertedShadow = raster.ResolveThemeCached(cfg).arrowShadow.a;
        cfg.invertMode = InvertMode::Off;
        cfg.realInvertCursor = false;
        CHECK_UI(raster.ResolveThemeCached(cfg).arrowShadow.a != invertedShadow);
        cfg.basePreset = ThemePreset::Obsidian;
        CHECK_UI(raster.ResolveThemeCached(cfg).arrowShadow.a == cfg.ResolveTheme().arrowShadow.a);
#undef CHECK_UI
        return true;
    }

    static int Run(bool embeddedOnly, bool negativeControl) {
        i18n::Init(embeddedOnly ? std::filesystem::path{} : std::filesystem::path(L"locales"));
        if (i18n::languages.size() < 8 || !CheckInteractions()) return 1;
        HDC screen = GetDC(nullptr);
        HDC dc = CreateCompatibleDC(screen);
        HBITMAP bitmap = CreateCompatibleBitmap(screen, 1600, 1400);
        if (!dc || !bitmap) {
            if (bitmap) DeleteObject(bitmap);
            if (dc) DeleteDC(dc);
            if (screen) ReleaseDC(nullptr, screen);
            return 1;
        }
        auto old = SelectObject(dc, bitmap);
        SettingsUI ui;
        int cases = 0, checks = 0, failures = 0;
        for (const auto& id : i18n::languages) {
            std::string lang;
            for (auto c : id) lang.push_back(static_cast<char>(c));
            i18n::Select(lang);
            for (UINT dpi : {96u, 120u, 144u, 192u}) {
                ui.dpi_ = dpi;
                for (int state = 0; state < 6; ++state) {
                    ui.currentCfg_.ApplyPreset(static_cast<ThemePreset>(state));
                    ui.currentCfg_.language = state % 2 ? "auto" : lang;
                    ui.currentCfg_.gpuAcceleration = state % 3 != 0;
                    ui.currentCfg_.cpuRendering = state % 3 == 1;
                    ui.currentCfg_.hardwareCursorMode = (state % 2 != 0);
                    ui.currentCfg_.autoHardwareCursorInRemote = (state % 3 != 0);
                    ui.currentCfg_.capsLockIndicator = (state % 2 != 0);
                    ui.currentCfg_.capsLockIndicatorPos = static_cast<CapsLockPos>(state % 3);
                    ui.currentCfg_.enableTrail = (state != 5);
                    ui.currentCfg_.enableMorph = (state != 5);
                    ui.configAutoSavePaused_ = (state == 3);
                    ui.configSaveFailed_ = (state == 2);
                    ui.history_.resize(state == 3 ? 1 : 0);
                    ui.hwStatus_ = (state == 1) ? HwPointerStatus::HardwareRemote
                                 : (state == 2) ? HwPointerStatus::SoftwareBlockedRainbow
                                 : (state == 3) ? HwPointerStatus::HardwareLocal
                                 : (state == 4) ? HwPointerStatus::SoftwareBlockedCustomSkin
                                 : (state == 5) ? HwPointerStatus::SoftwareBlockedInvertBW
                                                : HwPointerStatus::SoftwareNormal;
                    if (state == 1) {
                        ui.currentCfg_.cursorStyle = CursorStyle::Native;
                    } else if (state == 2) {
                        ui.currentCfg_.rainbowCursor = true;
                        ui.currentCfg_.invertMode = InvertMode::Off;
                        ui.currentCfg_.realInvertCursor = false;
                    } else if (state == 4) {
                        ui.currentCfg_.cursorStyle = CursorStyle::CustomSkin;
                        ui.currentCfg_.customSkinPath = "C:\\Skins\\pointer.png";
                        ui.currentCfg_.SaveCurrentToProfile();
                    } else if (state == 5) {
                        ui.currentCfg_.invertMode = InvertMode::BW;
                        ui.currentCfg_.realInvertCursor = true;
                        ui.currentCfg_.rainbowCursor = false;
                        ui.currentCfg_.ClearSavedProfile();
                    }
                    ui.currentCfg_.enableHotkeys = state != 5;
                    ui.currentCfg_.toggleHotkey = state == 2 ? "Ctrl+Alt+Shift+Win+Backspace" : "Ctrl+Alt+M";
                    ui.currentCfg_.settingsHotkey = state == 3 ? "Ctrl+Shift+Win+PageDown" : "Ctrl+Alt+S";
                    ui.hotkeyConflict_[0] = state == 2;
                    ui.hotkeyConflict_[1] = state == 3;
                    ui.currentUIAccess_ = state % 2 != 0;
                    ui.currentEnabled_ = state % 2 == 0;
                    ui.currentAutoStart_ = state % 2 != 0;
                    for (int tab = 0; tab < 5; ++tab) {
                        ui.activeTab_ = tab;
                        ui.RebuildLayout();
                        const int width = ui.S(740), height = ui.S(640);
                        std::vector<std::pair<SettingsUI::TextBounds, std::wstring>> seen;
                        // Left rail text columns: icon tabs start after the icon (x+38),
                        // while the icon-less rows (Effects, Language, bottom actions)
                        // keep the plain x+12 text edge.
                        std::vector<std::pair<std::wstring, SettingsUI::TextBounds>> plainLabels;
                        const std::vector<std::wstring> iconTabLabels{
                            fc::i18n::Tr(L"Cursor"), fc::i18n::Tr(L"Trail"), fc::i18n::Tr(L"Animation"),
                            fc::i18n::Tr(L"Rendering"), fc::i18n::Tr(L"System")};
                        const std::vector<std::wstring> plainRailLabels{
                            fc::i18n::Tr(L"Effects"), fc::i18n::Tr(L"Language"),
                            fc::i18n::Tr(L"Restore defaults"), fc::i18n::Tr(L"Open config file"),
                            fc::i18n::Tr(L"Restore cursors"), fc::i18n::Tr(L"Check for updates")};
                        ui.PaintCanvas(dc, width, height, [&](std::wstring_view label,
                                         SettingsUI::TextBounds bounds, bool fits) {
                            ++checks;
                            if (!fits || bounds.x < -1 || bounds.y < -1 ||
                                bounds.x + bounds.width > width + 1 ||
                                bounds.y + bounds.height > height + 1) {
                                ++failures;
                                std::fwprintf(stderr, L"Text does not fit: %ls, DPI %u, tab %d: %.*ls\n",
                                              id.c_str(), dpi, tab, static_cast<int>(label.size()), label.data());
                            }
                            for (const auto& [other, otherLabel] : seen) {
                                const float overlapW = std::min(bounds.x + bounds.width, other.x + other.width) -
                                    std::max(bounds.x, other.x);
                                const float overlapH = std::min(bounds.y + bounds.height, other.y + other.height) -
                                    std::max(bounds.y, other.y);
                                if (overlapW > 2 && overlapH > 2) {
                                    ++failures;
                                    std::fwprintf(stderr, L"Overlap: %ls, DPI %u, tab %d: %ls / %.*ls\n",
                                                  id.c_str(), dpi, tab, otherLabel.c_str(),
                                                  static_cast<int>(label.size()), label.data());
                                }
                            }
                            seen.emplace_back(bounds, std::wstring(label));
                            if (bounds.x < ui.S(172) && std::find(plainRailLabels.begin(), plainRailLabels.end(), label) != plainRailLabels.end()) {
                                plainLabels.emplace_back(std::wstring(label), bounds);
                            }
                            if (bounds.x < ui.S(172) && std::find(iconTabLabels.begin(), iconTabLabels.end(), label) != iconTabLabels.end()) {
                                ++checks;
                                if (std::abs(bounds.x - ui.Sf(12.0f + 38.0f)) > 0.6f) {
                                    ++failures;
                                    std::fwprintf(stderr, L"Icon tab label left the x+38 column: %ls, DPI %u, tab %d, x %.2f: %ls\n",
                                                  id.c_str(), dpi, tab, bounds.x, std::wstring(label).c_str());
                                }
                            }
                        });
                        ++checks;
                        if (plainLabels.size() < 6) {
                            ++failures;
                            std::fwprintf(stderr, L"Plain rail labels missing from paint audit: %ls, DPI %u, tab %d, got %zu\n",
                                          id.c_str(), dpi, tab, plainLabels.size());
                        }
                        for (const auto& [plainLabel, pb] : plainLabels) {
                            ++checks;
                            if (std::abs(pb.x - ui.Sf(12.0f + 12.0f)) > 0.6f) {
                                ++failures;
                                std::fwprintf(stderr, L"Plain rail label not at the x+12 text edge: %ls, DPI %u, tab %d, x %.2f: %ls\n",
                                              id.c_str(), dpi, tab, pb.x, plainLabel.c_str());
                            }
                        }
                        ++cases;
                    }
                }
            }
        }

        // Custom language picker: audit the popup over every interface
        // language, including the real "auto" selection (not only a locale).
        // Ordinary view overlap checks above remain separate: the popup covers
        // underlying text by design. Popup text must still fit and stay in its
        // own header/row rect, and every emitted text must stay in the canvas.
        for (const auto& id : i18n::languages) {
            const std::string lang = Narrow(id);
            for (const std::string selection : {lang, std::string("auto")}) {
                i18n::Select(selection);
                for (UINT dpi : {96u, 120u, 144u, 192u}) {
                    ui.dpi_ = dpi;
                    ui.currentCfg_.language = selection;
                    ui.activeTab_ = 0;
                    ui.RebuildLayout();
                    ui.languagePopupOpen_ = true;
                    ui.languagePopupFocus_ = 0;
                    ui.languagePopupHover_ = -1;
                    const auto options = ui.LanguageOptions();
                    const auto activeIndex = [&]() -> size_t {
                        const auto it = std::find_if(options.begin(), options.end(),
                            [&](const SettingsUI::LanguageOption& option) { return option.id == selection; });
                        return it == options.end() ? options.size() : static_cast<size_t>(it - options.begin());
                    }();
                    ++checks;
                    if (activeIndex == options.size()) {
                        ++failures;
                        std::fwprintf(stderr, L"Missing selected language option: %ls, DPI %u, option %hs\n",
                                      id.c_str(), dpi, selection.c_str());
                    }
                    const int width = ui.S(740), height = ui.S(640);
                    const RECT popup = ui.LanguagePopupBounds(width, height);
                    RECT anchor{};
                    bool foundAnchor = false;
                    bool locatedPopup = false;
                    for (const auto& hit : ui.hitItems_) {
                        if (hit.kind == SettingsUI::HitKind::ActionButton && hit.id == 6) {
                            anchor = hit.rect;
                            foundAnchor = true;
                            break;
                        }
                    }
                    ++checks;
                    const bool compactPopup = (popup.right - popup.left) <= ui.S(140);
                    const bool centerAligned =
                        std::abs((popup.top + popup.bottom) - (anchor.top + anchor.bottom)) <= 2;
                    const bool onRightSide = popup.left >= anchor.right;
                    if (!foundAnchor || !Positive(popup) || !Inside(popup, width, height) ||
                        !Inside(anchor, width, height) || !Positive(anchor) ||
                        !compactPopup || !centerAligned || !onRightSide) {
                        locatedPopup = true; // keep the independent text checks running
                        ++failures;
                        std::fwprintf(stderr, L"Popup outside client or invalid: %ls, DPI %u, option %hs, bounds [%ld,%ld,%ld,%ld], button [%ld,%ld,%ld,%ld], compact %d, centered %d, right %d, client %dx%d\n",
                                      id.c_str(), dpi, selection.c_str(), popup.left, popup.top, popup.right, popup.bottom,
                                      anchor.left, anchor.top, anchor.right, anchor.bottom, compactPopup, centerAligned,
                                      onRightSide, width, height);
                    }

                    struct VisibleRow {
                        size_t index;
                        RECT rect;
                        std::wstring label;
                        bool seen = false;
                    };
                    std::vector<VisibleRow> visible;
                    std::vector<RECT> baseRows;
                    for (size_t i = 0; i < options.size(); ++i) {
                        const RECT row = ui.LanguagePopupItemRect(width, height, i);
                        ++checks;
                        if (Empty(row)) continue;
                        if (!Positive(row) || !Inside(row, popup) || !Inside(row, width, height) ||
                            !foundAnchor) {
                            ++failures;
                            std::fwprintf(stderr, L"Invalid popup row: %ls, DPI %u, option %hs, index %zu, row [%ld,%ld,%ld,%ld], popup [%ld,%ld,%ld,%ld], button [%ld,%ld,%ld,%ld]\n",
                                          id.c_str(), dpi, selection.c_str(), i, row.left, row.top, row.right, row.bottom,
                                          popup.left, popup.top, popup.right, popup.bottom,
                                          anchor.left, anchor.top, anchor.right, anchor.bottom);
                        }
                        for (const RECT& previous : baseRows) {
                            ++checks;
                            if (Overlap(row, previous)) {
                                ++failures;
                                std::fwprintf(stderr, L"Overlapping popup rows: %ls, DPI %u, option %hs, index %zu, [%ld,%ld,%ld,%ld] and [%ld,%ld,%ld,%ld]\n",
                                              id.c_str(), dpi, selection.c_str(), i, row.left, row.top, row.right, row.bottom,
                                              previous.left, previous.top, previous.right, previous.bottom);
                            }
                        }
                        baseRows.push_back(row);
                        RECT scrolled = row;
                        ::OffsetRect(&scrolled, 0, -ui.languagePopupScroll_);
                        RECT clipped{};
                        if (IntersectRect(&clipped, &scrolled, &popup) && Positive(clipped)) {
                            visible.push_back({i, clipped, options[i].label, false});
                        }
                    }
                    ++checks;
                    if (baseRows.empty() && !options.empty()) {
                        ++failures;
                        std::fwprintf(stderr, L"No visible popup rows: %ls, DPI %u, option %hs\n",
                                      id.c_str(), dpi, selection.c_str());
                    }
                    ++checks;
                    if (activeIndex < options.size() &&
                        std::none_of(visible.begin(), visible.end(), [&](const VisibleRow& r) { return r.index == activeIndex; })) {
                        ++failures;
                        std::fwprintf(stderr, L"Selected row not painted at rest: %ls, DPI %u, option %hs, index %zu, scroll %d\n",
                                      id.c_str(), dpi, selection.c_str(), activeIndex, ui.languagePopupScroll_);
                    }
                    const std::wstring header = i18n::Tr(L"Choose interface language");
                    const RECT content{
                        popup.left + ui.S(4),
                        popup.top + ui.S(4),
                        popup.right - ui.S(4),
                        popup.bottom - ui.S(4)
                    };
                    auto paintRows = [&](int scroll, bool requireHeader) {
                        bool sawHeader = false;
                        size_t popupTextCount = 0;
                        std::vector<RECT> rowRects;
                        for (VisibleRow& row : visible) row.seen = false;
                        for (const VisibleRow& row : visible) {
                            if (Empty(row.rect)) continue;
                            ++checks;
                            if (!rowRects.empty() && Overlap(row.rect, rowRects.back())) {
                                ++failures;
                                std::fwprintf(stderr, L"Overlapping visible rows after scroll: %ls, DPI %u, option %hs, index %zu, scroll %d\n",
                                              id.c_str(), dpi, selection.c_str(), row.index, scroll);
                            }
                            rowRects.push_back(row.rect);
                        }
                        ++checks;
                        const auto visibleCount = std::count_if(visible.begin(), visible.end(), [](const VisibleRow& r) {
                            return !Empty(r.rect);
                        });
                        const bool fullList = activeIndex == 0 && scroll == 0 &&
                            visibleCount == static_cast<std::ptrdiff_t>(options.size());
                        if (fullList && rowRects.size() != options.size()) {
                            ++failures;
                            std::fwprintf(stderr, L"Scrolling popup shows only %zu/%zu rows at top: %ls, DPI %u, option %hs\n",
                                          rowRects.size(), options.size(), id.c_str(), dpi, selection.c_str());
                        }
                        ++checks;
                        if (rowRects.size() != visible.size()) {
                            ++failures;
                            std::fwprintf(stderr, L"Visible row count differs from audit: %ls, DPI %u, option %hs, expected %zu, got %zu, scroll %d\n",
                                          id.c_str(), dpi, selection.c_str(), visible.size(), rowRects.size(), scroll);
                        }
                        ui.PaintCanvas(dc, width, height, [&](std::wstring_view label,
                                         SettingsUI::TextBounds bounds, bool fits) {
                            ++checks;
                            if (!fits || bounds.x < -1 || bounds.y < -1 ||
                                bounds.x + bounds.width > width + 1 ||
                                bounds.y + bounds.height > height + 1) {
                                ++failures;
                                std::fwprintf(stderr, L"Language popup text does not fit: %ls, DPI %u, option %hs: %.*ls\n",
                                              id.c_str(), dpi, selection.c_str(), static_cast<int>(label.size()), label.data());
                            }
                            if (label == header) {
                                sawHeader = true;
                                ++popupTextCount;
                                ++checks;
                                const float tolerance = 1.0f;
                                if (bounds.x < static_cast<float>(popup.left) - tolerance ||
                                    bounds.y < static_cast<float>(popup.top) - tolerance ||
                                    bounds.x + bounds.width > static_cast<float>(popup.right) + tolerance ||
                                    bounds.y + bounds.height > static_cast<float>(popup.bottom) + tolerance) {
                                    ++failures;
                                    std::fwprintf(stderr, L"Popup header outside popup: %ls, DPI %u, option %hs\n",
                                                  id.c_str(), dpi, selection.c_str());
                                }
                                return;
                            }
                            const float textRight = std::min(bounds.x + bounds.width, static_cast<float>(popup.right));
                            const float textBottom = std::min(bounds.y + bounds.height, static_cast<float>(popup.bottom));
                            for (const RECT& rect : rowRects) {
                                const float tolerance = 1.0f;
                                const bool insideRow = bounds.x >= static_cast<float>(rect.left) - tolerance &&
                                    bounds.y >= static_cast<float>(rect.top) - tolerance &&
                                    textRight <= static_cast<float>(rect.right) + tolerance &&
                                    textBottom <= static_cast<float>(rect.bottom) + tolerance;
                                if (!insideRow) continue;
                                if (!locatedPopup) {
                                    const RECT measured{static_cast<LONG>(bounds.x), static_cast<LONG>(bounds.y),
                                                        static_cast<LONG>(bounds.x + bounds.width),
                                                        static_cast<LONG>(bounds.y + bounds.height)};
                                    RECT painted{};
                                    if (!IntersectRect(&painted, &measured, &rect)) {
                                        ++failures;
                                        std::fwprintf(stderr, L"Popup text painted outside its row: %ls, DPI %u, option %hs, scroll %d: %.*ls\n",
                                                      id.c_str(), dpi, selection.c_str(), scroll,
                                                      static_cast<int>(label.size()), label.data());
                                    }
                                }
                                ++popupTextCount;
                                ++checks;
                                for (VisibleRow& row : visible) {
                                    const bool localMatch = label == row.label &&
                                        bounds.x >= static_cast<float>(row.rect.left) - tolerance &&
                                        bounds.y >= static_cast<float>(row.rect.top) - tolerance &&
                                        textRight <= static_cast<float>(row.rect.right) + tolerance &&
                                        textBottom <= static_cast<float>(row.rect.bottom) + tolerance;
                                    if (localMatch) row.seen = true;
                                }
                                break;
                            }
                        });
                        ++checks;
                        if ((requireHeader && !sawHeader) || (popupTextCount == 0 && !rowRects.empty())) {
                            ++failures;
                            std::fwprintf(stderr, L"Popup text audit saw no header/option text: %ls, DPI %u, option %hs, header %d, popup texts %zu, scroll %d\n",
                                          id.c_str(), dpi, selection.c_str(), sawHeader, popupTextCount, scroll);
                        }
                        for (const VisibleRow& row : visible) {
                            ++checks;
                            if (!Empty(row.rect) && !row.seen) {
                                ++failures;
                                std::fwprintf(stderr, L"Visible option missing from paint audit: %ls, DPI %u, option %hs, index %zu, label %ls, scroll %d\n",
                                              id.c_str(), dpi, selection.c_str(), row.index, row.label.c_str(), scroll);
                            }
                        }
                    };
                    paintRows(ui.languagePopupScroll_, false);
                    // A pure off-screen paint control for scrolling: do not
                    // call WndProc/input or callback paths just to move it.
                    if (options.size() > 2) {
                        const std::vector<RECT> before = [&] {
                            std::vector<RECT> all;
                            for (size_t i = 0; i < options.size(); ++i) all.push_back(ui.LanguagePopupItemRect(width, height, i));
                            return all;
                        }();
                        ui.languagePopupScroll_ = ui.S(6);
                        for (size_t i = 0; i < options.size(); ++i) {
                            const RECT after = ui.LanguagePopupItemRect(width, height, i);
                            ++checks;
                            if (before[i].left != after.left || before[i].top != after.top ||
                                before[i].right != after.right || before[i].bottom != after.bottom) {
                                ++failures;
                                std::fwprintf(stderr, L"ItemRect changed with paint scroll: %ls, DPI %u, option %hs, index %zu\n",
                                              id.c_str(), dpi, selection.c_str(), i);
                            }
                        }
                        std::vector<VisibleRow> scrolledRows;
                        for (size_t i = 0; i < options.size(); ++i) {
                            if (Empty(before[i])) continue;
                            RECT moved = before[i];
                            ::OffsetRect(&moved, 0, -ui.languagePopupScroll_);
                            RECT got{};
                            if (IntersectRect(&got, &moved, &content) && Positive(got)) {
                                scrolledRows.push_back({i, got, options[i].label, false});
                            }
                        }
                        visible = std::move(scrolledRows);
                        paintRows(ui.languagePopupScroll_, false);
                        ui.languagePopupScroll_ = 0;
                    }
                    ++cases;
                    ui.languagePopupOpen_ = false;
                }
            }
        }

        // The extra items can legitimately be hidden/clipped by a scrolling
        // popup, but neither its surface nor a visible row can grow outside
        // the client. The deliberately long diagnostics above are independent:
        // a valid extra locale set must not regress the normal audit.
        if (negativeControl) {
            i18n::AddCatalog(L"zz-ExternalOne", {{L"__name", L"External One"}});
            i18n::AddCatalog(L"zz-ExternalTwo", {{L"__name", L"External Two"}});
            i18n::AddCatalog(L"zz-ExternalThree", {{L"__name", L"External Three"}});
            i18n::AddCatalog(L"zz-ExternalFour", {{L"__name", L"External Four"}});
            i18n::AddCatalog(L"zz-ExternalFive", {{L"__name", L"External Five"}});
            i18n::AddCatalog(L"zz-ExternalSix", {{L"__name", L"External Six"}});
        }
        for (const UINT dpi : {96u, 120u, 144u, 192u}) {
            ui.dpi_ = dpi;
            ui.currentCfg_.language = "auto";
            ui.activeTab_ = 0;
            ui.RebuildLayout();
            ui.languagePopupOpen_ = true;
            ui.languagePopupFocus_ = 0;
            ui.languagePopupHover_ = -1;
            const auto options = ui.LanguageOptions();
            const int width = ui.S(740), height = ui.S(640);
            const RECT popup = ui.LanguagePopupBounds(width, height);
            ++checks;
            if (!Positive(popup) || !Inside(popup, width, height)) {
                ++failures;
                std::fwprintf(stderr, L"External locale popup outside client: DPI %u, popup [%ld,%ld,%ld,%ld], client %dx%d\n",
                              dpi, popup.left, popup.top, popup.right, popup.bottom, width, height);
            }
            std::vector<RECT> rows;
            for (size_t i = 0; i < options.size(); ++i) {
                const RECT row = ui.LanguagePopupItemRect(width, height, i);
                if (Empty(row)) continue;
                rows.push_back(row);
                ++checks;
                if (!Positive(row) || !Inside(row, popup) || !Inside(row, width, height)) {
                    ++failures;
                    std::fwprintf(stderr, L"External locale row leaves popup/client: DPI %u, index %zu, row [%ld,%ld,%ld,%ld], popup [%ld,%ld,%ld,%ld], client %dx%d\n",
                                  dpi, i, row.left, row.top, row.right, row.bottom,
                                  popup.left, popup.top, popup.right, popup.bottom, width, height);
                }
            }
            for (size_t i = 1; i < rows.size(); ++i) {
                for (size_t j = 0; j < i; ++j) {
                    ++checks;
                    if (Overlap(rows[i], rows[j])) {
                        ++failures;
                        std::fwprintf(stderr, L"External locale rows overlap: DPI %u, %zu / %zu\n", dpi, i, j);
                    }
                }
            }
            ++cases;
            ui.languagePopupOpen_ = false;
        }
        if (negativeControl) {
            // Inject deliberately invalid translations only after the normal
            // loops so they cannot change their catalogs or initial UI state.
            // Keep the deliberately bad field in a separate catalog: overriding
            // Language in "de" also changes the language button in normal views.
            i18n::AddCatalog(L"zz-LayoutLongHeader", {{L"Choose interface language", std::wstring(700, L'W')}});
            i18n::AddCatalog(L"zz-LayoutLongLabel", {{L"__name", std::wstring(700, L'W')}});
            // A deliberately overlong catalog must be rejected by the audit;
            // this one should pass even when it shares a locale with other text.
            AuditText({96u, 120u, 144u, 192u}, cases, checks, failures);
        }
        // Popup contract and pure focus helper: no window, config save,
        // callbacks, or keyboard injection is needed for these checks.
        ui.dpi_ = 192;
        ui.currentCfg_.language = "fr";
        ui.activeTab_ = 0;
        ui.RebuildLayout();
        const int width = ui.S(740), height = ui.S(640);
        ui.languagePopupOpen_ = true;
        ui.languagePopupFocus_ = 3;
        ui.languagePopupHover_ = 0;
        ui.languagePopupScroll_ = 0;
        const auto options = ui.LanguageOptions();
        const std::vector<SettingsUI::LanguageOption> expected = [&] {
            std::vector<SettingsUI::LanguageOption> result{{"auto", i18n::Tr(L"System language")}};
            for (const auto& locale : i18n::languages) {
                result.push_back({Narrow(locale), i18n::LanguageName(locale)});
            }
            return result;
        }();
        ++checks;
        const bool sameOptions = options.size() == expected.size() &&
            std::equal(options.begin(), options.end(), expected.begin(),
                [](const SettingsUI::LanguageOption& a, const SettingsUI::LanguageOption& b) {
                    return a.id == b.id && a.label == b.label;
                }) && std::all_of(options.begin(), options.end(), [](const SettingsUI::LanguageOption& option) {
                    return !option.id.empty() && !option.label.empty();
                });
        if (!sameOptions) {
            ++failures;
            std::fwprintf(stderr, L"Language options mismatch: DPI %u, got %zu, expected %zu\n",
                          ui.dpi_, options.size(), expected.size());
        }
        const int count = static_cast<int>(options.size());
        ++checks;
        if (count < 9) {
            ++failures;
            std::fwprintf(stderr, L"Not enough options for wrap test: DPI %u, got %d\n", ui.dpi_, count);
        }
        ui.MoveLanguagePopupFocus(1);
        ++checks;
        if (ui.languagePopupFocus_ != 4 || ui.languagePopupHover_ != -1) {
            ++failures;
            std::fwprintf(stderr, L"Down focus/hover: DPI %u, focus %d, hover %d\n", ui.dpi_, ui.languagePopupFocus_, ui.languagePopupHover_);
        }
        ui.MoveLanguagePopupFocus(-2);
        ++checks;
        if (ui.languagePopupFocus_ != 2) {
            ++failures;
            std::fwprintf(stderr, L"Up focus: DPI %u, focus %d\n", ui.dpi_, ui.languagePopupFocus_);
        }
        ui.languagePopupFocus_ = count - 1;
        ui.MoveLanguagePopupFocus(1);
        ++checks;
        if (ui.languagePopupFocus_ != 0) {
            ++failures;
            std::fwprintf(stderr, L"Down wrap: DPI %u, focus %d, count %d\n", ui.dpi_, ui.languagePopupFocus_, count);
        }
        ui.MoveLanguagePopupFocus(-1);
        ++checks;
        if (ui.languagePopupFocus_ != count - 1) {
            ++failures;
            std::fwprintf(stderr, L"Up wrap: DPI %u, focus %d, count %d\n", ui.dpi_, ui.languagePopupFocus_, count);
        }
        ui.MoveLanguagePopupFocus(-(ui.languagePopupFocus_));
        ++checks;
        if (ui.languagePopupFocus_ != 0) {
            ++failures;
            std::fwprintf(stderr, L"Home focus: DPI %u, focus %d\n", ui.dpi_, ui.languagePopupFocus_);
        }
        ui.MoveLanguagePopupFocus(count - 1 - ui.languagePopupFocus_);
        ++checks;
        if (ui.languagePopupFocus_ != count - 1) {
            ++failures;
            std::fwprintf(stderr, L"End focus: DPI %u, focus %d, count %d\n", ui.dpi_, ui.languagePopupFocus_, count);
        }
        ++checks;
        if (!ui.languagePopupOpen_ || ui.currentCfg_.language != "fr" || ui.hwnd_ != nullptr) {
            ++failures;
            std::fwprintf(stderr, L"Focus helper changed popup/config/window state: DPI %u, open %d, language %hs\n",
                          ui.dpi_, ui.languagePopupOpen_, ui.currentCfg_.language.c_str());
        }
        ui.languagePopupOpen_ = false;
        SelectObject(dc, old);
        DeleteObject(bitmap);
        DeleteDC(dc);
        ReleaseDC(nullptr, screen);
        std::printf("Layout: %d views, %d text checks, %d failures\n", cases, checks, failures);
        return cases > 0 && checks > 0 && !failures ? 0 : 1;
    }
};
}

int main(int argc, char** argv) {
    bool embeddedOnly = false;
    bool negativeControl = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--embedded-only") embeddedOnly = true;
        else if (arg == "--negative-control") negativeControl = true;
    }
    return fc::SettingsLayoutTest::Run(embeddedOnly, negativeControl);
}
