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
        const int width = ui.S(740), height = ui.S(620);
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

    static int Run(bool embeddedOnly, bool negativeControl) {
        i18n::Init(embeddedOnly ? std::filesystem::path{} : std::filesystem::path(L"locales"));
        if (i18n::languages.size() < 8) return 1;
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
                    ui.currentUIAccess_ = state % 2 != 0;
                    ui.currentEnabled_ = state % 2 == 0;
                    ui.currentAutoStart_ = state % 2 != 0;
                    for (int tab = 0; tab < 3; ++tab) {
                        ui.activeTab_ = tab;
                        ui.RebuildLayout();
                        const int width = ui.S(740), height = ui.S(620);
                        std::vector<std::pair<SettingsUI::TextBounds, std::wstring>> seen;
                        // Left rail text columns: icon tabs start after the icon (x+38),
                        // while the icon-less rows (Effects, Language, bottom actions)
                        // keep the plain x+12 text edge.
                        std::vector<std::pair<std::wstring, SettingsUI::TextBounds>> plainLabels;
                        const std::vector<std::wstring> iconTabLabels{
                            fc::i18n::Tr(L"Appearance"), fc::i18n::Tr(L"Motion"), fc::i18n::Tr(L"Engine")};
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
                            if (std::find(plainRailLabels.begin(), plainRailLabels.end(), label) != plainRailLabels.end()) {
                                plainLabels.emplace_back(std::wstring(label), bounds);
                            }
                            if (std::find(iconTabLabels.begin(), iconTabLabels.end(), label) != iconTabLabels.end()) {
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
                        std::fwprintf(stderr, L"Missing selected language option: %hs, DPI %u, option %hs\n",
                                      id.c_str(), dpi, selection.c_str());
                    }
                    const int width = ui.S(740), height = ui.S(620);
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
                        std::fwprintf(stderr, L"Popup outside client or invalid: %hs, DPI %u, option %hs, bounds [%ld,%ld,%ld,%ld], button [%ld,%ld,%ld,%ld], compact %d, centered %d, right %d, client %dx%d\n",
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
                            std::fwprintf(stderr, L"Invalid popup row: %hs, DPI %u, option %hs, index %zu, row [%ld,%ld,%ld,%ld], popup [%ld,%ld,%ld,%ld], button [%ld,%ld,%ld,%ld]\n",
                                          id.c_str(), dpi, selection.c_str(), i, row.left, row.top, row.right, row.bottom,
                                          popup.left, popup.top, popup.right, popup.bottom,
                                          anchor.left, anchor.top, anchor.right, anchor.bottom);
                        }
                        for (const RECT& previous : baseRows) {
                            ++checks;
                            if (Overlap(row, previous)) {
                                ++failures;
                                std::fwprintf(stderr, L"Overlapping popup rows: %hs, DPI %u, option %hs, index %zu, [%ld,%ld,%ld,%ld] and [%ld,%ld,%ld,%ld]\n",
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
                        std::fwprintf(stderr, L"No visible popup rows: %hs, DPI %u, option %hs\n",
                                      id.c_str(), dpi, selection.c_str());
                    }
                    ++checks;
                    if (activeIndex < options.size() &&
                        std::none_of(visible.begin(), visible.end(), [&](const VisibleRow& r) { return r.index == activeIndex; })) {
                        ++failures;
                        std::fwprintf(stderr, L"Selected row not painted at rest: %hs, DPI %u, option %hs, index %zu, scroll %d\n",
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
                                std::fwprintf(stderr, L"Overlapping visible rows after scroll: %hs, DPI %u, option %hs, index %zu, scroll %d\n",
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
                            std::fwprintf(stderr, L"Scrolling popup shows only %zu/%zu rows at top: %hs, DPI %u, option %hs\n",
                                          rowRects.size(), options.size(), id.c_str(), dpi, selection.c_str());
                        }
                        ++checks;
                        if (rowRects.size() != visible.size()) {
                            ++failures;
                            std::fwprintf(stderr, L"Visible row count differs from audit: %hs, DPI %u, option %hs, expected %zu, got %zu, scroll %d\n",
                                          id.c_str(), dpi, selection.c_str(), visible.size(), rowRects.size(), scroll);
                        }
                        ui.PaintCanvas(dc, width, height, [&](std::wstring_view label,
                                         SettingsUI::TextBounds bounds, bool fits) {
                            ++checks;
                            if (!fits || bounds.x < -1 || bounds.y < -1 ||
                                bounds.x + bounds.width > width + 1 ||
                                bounds.y + bounds.height > height + 1) {
                                ++failures;
                                std::fwprintf(stderr, L"Language popup text does not fit: %hs, DPI %u, option %hs: %.*ls\n",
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
                                    std::fwprintf(stderr, L"Popup header outside popup: %hs, DPI %u, option %hs\n",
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
                                        std::fwprintf(stderr, L"Popup text painted outside its row: %hs, DPI %u, option %hs, scroll %d: %.*ls\n",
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
                            std::fwprintf(stderr, L"Popup text audit saw no header/option text: %hs, DPI %u, option %hs, header %d, popup texts %zu, scroll %d\n",
                                          id.c_str(), dpi, selection.c_str(), sawHeader, popupTextCount, scroll);
                        }
                        for (const VisibleRow& row : visible) {
                            ++checks;
                            if (!Empty(row.rect) && !row.seen) {
                                ++failures;
                                std::fwprintf(stderr, L"Visible option missing from paint audit: %hs, DPI %u, option %hs, index %zu, label %ls, scroll %d\n",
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
                                std::fwprintf(stderr, L"ItemRect changed with paint scroll: %hs, DPI %u, option %hs, index %zu\n",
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
            const int width = ui.S(740), height = ui.S(620);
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
        const int width = ui.S(740), height = ui.S(620);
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
            std::fwprintf(stderr, L"Focus helper changed popup/config/window state: DPI %u, open %d, language %s\n",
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
