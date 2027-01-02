#include "cursor_guard.h"
#include "cursor_visibility.h"

#include <dwmapi.h>
#include <magnification.h>
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstring>
#include <cwctype>

#pragma comment(lib, "Magnification.lib")

namespace fc {

namespace {

// Standard Win32 OEM cursor resource IDs for SetSystemCursor (now 11 unified shapes including Wait/AppStarting!)
struct SlotSpec {
    DWORD ocrId;
    LPCWSTR idcId;
    CursorShape shape;
};

static const SlotSpec kSlots[] = {
    { 32512, IDC_ARROW,                CursorShape::Arrow       }, // OCR_NORMAL
    { 32649, IDC_HAND,                 CursorShape::Hand        }, // OCR_HAND
    { 32513, IDC_IBEAM,                CursorShape::IBeam       }, // OCR_IBEAM
    { 32644, IDC_SIZEWE,               CursorShape::ResizeH     }, // OCR_SIZEWE
    { 32645, IDC_SIZENS,               CursorShape::ResizeV     }, // OCR_SIZENS
    { 32642, IDC_SIZENWSE,             CursorShape::ResizeNWSE  }, // OCR_SIZENWSE
    { 32643, IDC_SIZENESW,             CursorShape::ResizeNESW  }, // OCR_SIZENESW
    { 32515, IDC_CROSS,                CursorShape::Cross       }, // OCR_CROSS
    { 32646, IDC_SIZEALL,              CursorShape::MoveAll     }, // OCR_SIZEALL
    { 32650, IDC_APPSTARTING,          CursorShape::AppStarting }, // OCR_APPSTARTING
    { 32514, IDC_WAIT,                 CursorShape::Wait        }, // OCR_WAIT
    { 32648, IDC_NO,                   CursorShape::No          }, // OCR_NO
    { 32651, IDC_HELP,                 CursorShape::Help        }, // Help (32651)
    { 32516, IDC_UPARROW,              CursorShape::UpArrow     }, // OCR_UP
    { 32671, MAKEINTRESOURCEW(32671),  CursorShape::Pin         }, // Pin (Win10/11)
    { 32672, MAKEINTRESOURCEW(32672),  CursorShape::Person      }  // Person (Win10/11)
};
static_assert(std::size(kSlots) == static_cast<size_t>(CursorShape::Grab));

// The render thread normally owns this override. The emergency entry point
// can also run on the UI thread. Never show a cursor we did not suppress.
GrabCursorOverride grabOverride;

void RestoreGrabCursor() {
    grabOverride.RestoreExclusive([] {
        return MagShowSystemCursor(TRUE) != FALSE;
    });
}

// Inspect the visible glyph, not its owning window or resource ID. The same
// hand may arrive in a larger transparent bitmap or with inverted colors.
struct GrabFeatures {
    uint64_t silhouette = 0;
    uint64_t interior = 0;
    int aspect = 0;
    uint32_t smallKey = 0;
};

GrabFeatures MeasureGrab(DWORD* pixels, int w, int h, int hotX, int hotY) {
    // Drawing on both black and white lets us distinguish transparent pixels
    // from actual black ink for monochrome, masked and alpha cursors alike.
    auto luminance = [](DWORD p) {
        return (int(p & 255) + 2 * int((p >> 8) & 255) + int((p >> 16) & 255)) / 4;
    };
    int left = w, top = h, right = 0, bottom = 0;
    for (int i = 0; i < w * h; ++i) {
        const int black = luminance(pixels[i]);
        const int white = luminance(pixels[i + w * h]);
        const int transmission = white - black;
        pixels[i] = 0;
        if (transmission > 127 || transmission < 0) continue;
        pixels[i] = (black + white >= 255) ? 2 : 1;
        left = std::min(left, i % w);
        right = std::max(right, i % w);
        top = std::min(top, i / w);
        bottom = std::max(bottom, i / w);
    }
    const int width = right - left + 1, height = bottom - top + 1;
    if (width < 6 || height < 6 || hotX < left || hotX > right ||
        hotY < top || hotY > bottom) return {};

    GrabFeatures result{};
    // At small sizes a one-pixel finger gap may disappear entirely. Keep
    // an exact FNV-1a key of the cropped, palette-independent pixel classes.
    if (width <= 16 && height <= 16) {
        uint32_t key = (2166136261u ^ (width * 256 + height)) * 16777619u;
        DWORD outline = 0;
        for (int y = top; y <= bottom; ++y) {
            for (int x = left; x <= right; ++x) {
                const DWORD p = pixels[y * w + x];
                if (p && !outline) outline = p;
                key = (key ^ (!p ? 0u : p == outline ? 1u : 2u)) * 16777619u;
            }
        }
        result.smallKey = key;
    }
    if (width < 9 || height < 9) return result;

    // Pool a 32x32 normalized sampling grid into 8x8 cells. The outer mask
    // locates the thumb and knuckles. Interior contrast captures finger gaps.
    int light[64]{}, dark[64]{};
    int palmBalance = 0;
    for (int y = 0; y < 32; ++y) {
        const int row = (top + (2 * y + 1) * height / 64) * w + left;
        for (int x = 0; x < 32; ++x) {
            const DWORD p = pixels[row + (2 * x + 1) * width / 64];
            if (!p) continue;
            const int cell = (y / 4) * 8 + x / 4;
            if (p == 2) ++light[cell];
            else ++dark[cell];
            if (x >= 10 && x < 22 && y >= 16 && y < 24)
                palmBalance += p == 2 ? 1 : -1;
        }
    }
    // A circular brush and a closed hand can have nearly identical outlines.
    // Require a solid palm and separated fingers above it before matching.
    if (std::abs(palmBalance) < 54) return result;
    const DWORD fill = palmBalance > 0 ? 2 : 1;
    if (pixels[(top + height / 2) * w + left + width / 2] != fill &&
        pixels[(top + height * 5 / 8) * w + left + width / 2] != fill) return result;
    int fingers = 0;
    for (int y = top; y < top + height * 2 / 5 && fingers < 3; ++y) {
        int runs = 0;
        bool inside = false;
        for (int x = left; x <= right; ++x) {
            const bool next = pixels[y * w + x] == fill;
            if (next && !inside) ++runs;
            inside = next;
        }
        fingers = std::max(fingers, runs);
    }
    if (fingers < (height < 15 ? 2 : 3)) return result;
    result.aspect = 100 * width / height;
    for (int i = 0; i < 64; ++i) {
        if (light[i] + dark[i] >= 8) result.silhouette |= 1ULL << i;
        if ((palmBalance >= 0 ? light[i] : dark[i]) >= 8) result.interior |= 1ULL << i;
    }
    return result;
}

GrabFeatures ReadGrabFeatures(HCURSOR cursor) {
    ICONINFO info{};
    if (!GetIconInfo(cursor, &info)) return {};
    BITMAP mask{};
    if (info.hbmMask) {
        GetObjectW(info.hbmMask, sizeof(mask), &mask);
        DeleteObject(info.hbmMask);
    }
    const bool monochrome = !info.hbmColor;
    const int width = mask.bmWidth, height = monochrome ? mask.bmHeight / 2 : mask.bmHeight;
    if (info.hbmColor) DeleteObject(info.hbmColor);
    if (info.fIcon || width < 9 || height < 9 || width > 256 || height > 256) return {};
    // Undo Windows' enlargement of square color resources. Monochrome
    // cursors can lose their single-pixel finger gaps if rescaled again.
    const bool scaled = !monochrome && width == height && width > 32;
    const int w = scaled ? 32 : width;
    const int h = scaled ? 32 : height;

    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -2 * h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return {};
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = bitmap ? SelectObject(dc, bitmap) : nullptr;
    GrabFeatures features{};
    if (old && bits) {
        auto pixels = static_cast<DWORD*>(bits);
        std::fill_n(pixels, w * h, 0u);
        std::fill_n(pixels + w * h, w * h, 0xffffffu);
        if (DrawIconEx(dc, 0, 0, cursor, w, h, 0, nullptr, DI_NORMAL) &&
            DrawIconEx(dc, 0, h, cursor, w, h, 0, nullptr, DI_NORMAL) && GdiFlush()) {
            features = MeasureGrab(pixels, w, h, MulDiv(info.xHotspot, w, width), MulDiv(info.yHotspot, h, height));
        }
    }
    if (old) SelectObject(dc, old);
    if (bitmap) DeleteObject(bitmap);
    DeleteDC(dc);
    return features;
}

uint64_t MirrorCells(uint64_t cells) {
    // Reverse bits within each of the eight rows for left-handed variants.
    constexpr uint64_t a = 0x5555555555555555ULL, b = 0x3333333333333333ULL, c = 0x0f0f0f0f0f0f0f0fULL;
    cells = ((cells >> 1) & a) | ((cells & a) << 1);
    cells = ((cells >> 2) & b) | ((cells & b) << 2);
    return ((cells >> 4) & c) | ((cells & c) << 4);
}

CursorShape MatchGrabCursor(HCURSOR cursor) {
    const GrabFeatures glyph = ReadGrabFeatures(cursor);
    if (glyph.smallKey) {
        // Downsampled 16..27 px resources that lose distinguishing detail.
        // Only exact pixel-class matches bypass the normal geometry checks.
        static constexpr uint32_t smallOpen[] = {
            0xebac08ae, 0x08246a93, 0x4c6da6a2, 0x35a3b480, 0x12c590e4, // Chromium
            0x703fd1fa, 0x857691cf, 0xaa905687, 0xe13fa840, 0x54586182, 0x2276e3f6, 0x0f3422be, // Windows
            0xa6374cee, // Windows Photos (Lightbox.dll #129)
            0x3938f6ab, 0xe9902f22, 0xc78566e2, 0x4f0e852f, 0x6cc5f305, // Monochrome
            0x386a8b1f, 0x091b6322, 0x8d77159d, 0x9078cfe5,
        };
        static constexpr uint32_t smallClosed[] = {
            0x16e15e5e, 0x9eb4e68e, 0x3e121ab5, 0x94aa215d, // Chromium
            0x0e8bba89, 0xd8ff074f, 0x8b112a57, 0xd2ed5d55,
            0x0c8fffa4, 0x4302f12c, 0xc9e43fbe, 0xca62be22, 0x981f3dac, // Windows
            0x724e16b5, 0x0b5a98ef, 0xf6eb9e64, // Windows Photos (Lightbox.dll #130)
            0x3a49cbe2, 0xda61d39a, 0x4e99e0c7, 0xbd6e4f86, 0x2e8fec8d,
        };
        for (auto key : smallOpen) if (glyph.smallKey == key) return CursorShape::Grab;
        for (auto key : smallClosed) if (glyph.smallKey == key) return CursorShape::Grabbing;
    }
    if (!glyph.aspect) return CursorShape::Count;
    // Coarse silhouette, fill and width/height (%) from the cursor families.
    // Include low-DPI variants where downsampling removes a finger gap.
    static constexpr GrabFeatures open[] = {
        {0x3c7c7efffcfc7c30ULL, 0x183c7e7ff8383410ULL, 100}, // Chromium
        {0x7c7efffffcfcfe7cULL, 0x387c7efff8787c10ULL, 100},
        {0x3c7c7efffffc7c38ULL, 0x183c7e7e7cfc3400ULL, 100},
        {0x78fcfefffcfcfc38ULL, 0x307cfefaf8f83810ULL, 75},  // Qt
        {0x7c7efefffcfc7e18ULL, 0x387c7efcfcfc3400ULL, 85},  // Windows pan
        {0x7c7c7efffffe7e38ULL, 0x383c7e7efcbc3e00ULL, 100}, // Monochrome open hand
        {0x7c7e7e7ffffe7e3eULL, 0x00383e7a782c2a00ULL, 100},
        {0x787cfefffefc7e10ULL, 0x387c7c7ab8b43400ULL, 100},
        {0x3c3c7e7ffffe7e18ULL, 0x003c3e7e7d7c3a08ULL, 100},
        {0x7c7cfefffffc7e38ULL, 0x387c7cfefc343400ULL, 100},
        {0x3c3c7ffffffefe3eULL, 0x183c3e7ffcfc3a00ULL, 100},
        {0x383c7e7ffefc3e10ULL, 0x00383c7a78343400ULL, 100},
    };
    static constexpr GrabFeatures closed[] = {
        {0x3e7e7ffffffe7e3cULL, 0x1c3c7e7ffe7c3c00ULL, 100}, // Chromium
        {0x3c7e7efffffe7e3cULL, 0x001c3e7e7e3c3c18ULL, 100},
        {0x3c7e7f7ffefe7c10ULL, 0x003c7e7e7c7c2000ULL, 100},
        {0x3e7efffffffe7e08ULL, 0x003e7f7ffe2c2c00ULL, 108},
        {0x3e7f7fffffffff7eULL, 0x1c3e7f7ffffe2e28ULL, 100},
        {0x3c7effffffff7e3cULL, 0x187c7efffffc3c04ULL, 100}, // Qt
        {0x7c7cfefffffc7c38ULL, 0x387c7e7efcfc3c00ULL, 106}, // Windows pan
        {0x7cfefefffffefe38ULL, 0x787c7efefcfc7c00ULL, 100},
        {0x387cfefffffcfc38ULL, 0x1078fcfefaf83810ULL, 94},  // Windows Photos (Lightbox.dll #130)
        {0x387cfefffffcfc38ULL, 0x307cfcfefbf83810ULL, 100},
        {0x787cfefefffcfc78ULL, 0x307cfcfefbf8f800ULL, 106},
        {0x70fcfefefff8f838ULL, 0x3078fcfefaf8f810ULL, 100},
    };
    const uint64_t mirrorOuter = MirrorCells(glyph.silhouette), mirrorInner = MirrorCells(glyph.interior);
    auto distance = [&](const auto& family) {
        int best = 128;
        for (const auto& ref : family) {
            int normal = std::popcount(glyph.silhouette ^ ref.silhouette) + std::popcount(glyph.interior ^ ref.interior);
            int mirrored = std::popcount(mirrorOuter ^ ref.silhouette) + std::popcount(mirrorInner ^ ref.interior);
            best = std::min(best, std::min(normal, mirrored) + std::abs(glyph.aspect - ref.aspect) / 3);
        }
        return best;
    };
    // Mirror-symmetric pan/scroll indicators can look like Qt's fist.
    if (glyph.silhouette == mirrorOuter && glyph.interior == mirrorInner) return CursorShape::Count;
    const int opened = distance(open), folded = distance(closed);
    // Prefer the original pointer over a weak or ambiguous match. Allow
    // at most ten differing cells across the two masks including aspect cost.
    if (std::min(opened, folded) > 10 || opened == folded) return CursorShape::Count;
    return opened < folded ? CursorShape::Grab : CursorShape::Grabbing;
}

struct PanFeatures {
    uint64_t silhouette = 0;
    uint64_t dark = 0;
    uint64_t light = 0;
    int aspect = 0;
    bool inverted = false;
    uint64_t inverseKey = 0;
    uint64_t normalKey = 0;
    CursorShape oleBadgeHint = CursorShape::Count;
};

// Size- and OS-invariant structural detector for Windows OLE / ComCtl32 drag-and-drop
// Copy ('[+]' box) and Alias ('[↗]' shortcut box) cursors (ole32.dll #3/#4/#6/#7,
// comctl32.dll #104) across every DPI scaling factor and Win10/Win11 bitmap variant (#99).
// Operates on raw un-resampled cursor pixels (0=transparent, 1=dark, 2=light) so scaling
// never shifts thin 1px badge borders or '+' arms across fixed 8x8 sampling cells.
CursorShape DetectOleDragBadge(const DWORD* pixels, int stride, int left, int top, int cw, int ch) {
    const int aspect = (ch > 0) ? (100 * cw / ch) : 0;
    if (cw < 8 || ch < 12 || aspect < 48 || aspect > 82) return CursorShape::Count;

    auto at = [&](int rx, int ry) -> DWORD {
        if (rx < 0 || ry < 0 || rx >= cw || ry >= ch) return 0;
        return pixels[(top + ry) * stride + (left + rx)];
    };

    // 1. Verify top-left arrow tip exists and upper-right quadrant is clean transparent space.
    bool hasTopLeftTip = false;
    for (int y = 0; y < std::min(4, ch); ++y) {
        for (int x = 0; x < std::min(4, cw); ++x) {
            if (at(x, y) != 0) { hasTopLeftTip = true; break; }
        }
        if (hasTopLeftTip) break;
    }
    if (!hasTopLeftTip) return CursorShape::Count;

    int topRightInk = 0;
    for (int y = 0; y < std::max(1, ch / 4); ++y) {
        for (int x = (cw * 2) / 3; x < cw; ++x) {
            if (at(x, y) != 0) ++topRightInk;
        }
    }
    if (topRightInk > 1) return CursorShape::Count;

    // 2. Locate the bottom-right solid dark-framed square badge [bx0..bx1] x [by0..by1].
    //    Supports both crisp Win10/classic square frames (ole32 #6/#7) and rounded-corner +
    //    1px drop-shadow frames (Win11 ole32 #3/#4) at every scaling size 16..128px.
    const int minSide = std::max(5, (cw * 24) / 100);
    const int maxSide = std::min(cw - 1, (cw * 82) / 100);
    int bestBx0 = -1, bestBy0 = -1, bestBx1 = -1, bestBy1 = -1;
    int bestArea = 0;

    if (maxSide >= minSide) {
        const int xMinStart = std::max(1, cw / 5);
        const int yMinStart = std::max(4, ch / 2 - 2);
        const int edgeSlack = std::max(2, ch / 12);
        for (int by1 = ch - 1; by1 >= std::max(yMinStart + minSide - 1, ch - 1 - edgeSlack); --by1) {
            for (int bx1 = cw - 1; bx1 >= std::max(xMinStart + minSide - 1, cw - 1 - edgeSlack); --bx1) {
                for (int bh = minSide; bh <= maxSide && by1 - bh + 1 >= yMinStart; ++bh) {
                    const int by0 = by1 - bh + 1;
                    const int sqTol = std::max(2, bh / 5);
                    for (int bw = std::max(minSide, bh - sqTol); bw <= std::min(maxSide, bh + sqTol); ++bw) {
                        const int bx0 = bx1 - bw + 1;
                        if (bx0 < xMinStart) continue;

                        // Verify all 4 borders of the square badge frame are dark ink.
                        // Allow 1 missing corner pixel on rounded Win11 badges (bw >= 6)
                        // or up to 2 on large interpolated bitmaps (bw >= 20).
                        int topDark = 0, botDark = 0, leftDark = 0, rightDark = 0;
                        for (int x = bx0; x <= bx1; ++x) {
                            if (at(x, by0) == 1) ++topDark;
                            if (at(x, by1) == 1) ++botDark;
                        }
                        for (int y = by0; y <= by1; ++y) {
                            if (at(bx0, y) == 1) ++leftDark;
                            if (at(bx1, y) == 1) ++rightDark;
                        }
                        const int allowW = (bw >= 12) ? 2 : (bw >= 6 ? 1 : 0);
                        const int allowH = (bh >= 12) ? 2 : (bh >= 6 ? 1 : 0);
                        if (topDark < bw - allowW || botDark < bw - allowW ||
                            leftDark < bh - allowH || rightDark < bh - allowH) {
                            continue;
                        }

                        // Require genuine opaque badge interior (rejects dashed/transparent rectangles like ole2/ole5).
                        const int ix0 = bx0 + 1, iy0 = by0 + 1;
                        const int ix1 = bx1 - 1, iy1 = by1 - 1;
                        const int iw = ix1 - ix0 + 1;
                        const int ih = iy1 - iy0 + 1;
                        if (iw < 3 || ih < 3) continue;

                        int inDark = 0, inLight = 0, inTrans = 0;
                        for (int y = iy0; y <= iy1; ++y) {
                            for (int x = ix0; x <= ix1; ++x) {
                                const DWORD p = at(x, y);
                                if (p == 1) ++inDark;
                                else if (p == 2) ++inLight;
                                else ++inTrans;
                            }
                        }
                        const int inTotal = iw * ih;
                        if (inTrans > inTotal / 8) continue;
                        if (inDark < 2 || inLight < 3) continue;
                        if (inDark > (inTotal * 80) / 100) continue;

                        const int area = bw * bh;
                        if (area > bestArea) {
                            bestArea = area;
                            bestBx0 = bx0; bestBy0 = by0; bestBx1 = bx1; bestBy1 = by1;
                        }
                    }
                }
            }
        }
    }

    if (bestArea > 0) {
        // 3. Inspect the badge interior [ix0..ix1] x [iy0..iy1] to separate '[+]' (Copy) from '[↗]' (Alias).
        // Trim any multi-pixel scaled outer frame borders so 2x/3x/4x DPI thick frames never pollute interior checks.
        int ix0 = bestBx0 + 1, iy0 = bestBy0 + 1;
        int ix1 = bestBx1 - 1, iy1 = bestBy1 - 1;
        auto rowMostlyDark = [&](int y) {
            int d = 0, n = ix1 - ix0 + 1;
            for (int x = ix0; x <= ix1; ++x) if (at(x, y) == 1) ++d;
            return d * 4 >= n * 3;
        };
        auto colMostlyDark = [&](int x) {
            int d = 0, n = iy1 - iy0 + 1;
            for (int y = iy0; y <= iy1; ++y) if (at(x, y) == 1) ++d;
            return d * 4 >= n * 3;
        };
        while (iy1 - iy0 >= 4 && rowMostlyDark(iy0)) ++iy0;
        while (iy1 - iy0 >= 4 && rowMostlyDark(iy1)) --iy1;
        while (ix1 - ix0 >= 4 && colMostlyDark(ix0)) ++ix0;
        while (ix1 - ix0 >= 4 && colMostlyDark(ix1)) --ix1;

        const int iw = ix1 - ix0 + 1;
        const int ih = iy1 - iy0 + 1;
        if (iw < 3 || ih < 3) return CursorShape::Count;

        // Trim transparent/light outer margin inside the badge to isolate the dark glyph bounding box [gx0..gx1] x [gy0..gy1].
        // Ignore the 4 corner bevel pixels of rounded badge frames (e.g. Win11 ole32 #3/#4 scaled to 37..94px,
        // where rounded frame corners intrude 1-2px into the interior's 4 corners without belonging to the glyph).
        const int cornerSkip = (iw >= 6 && ih >= 6) ? (iw >= 14 ? 2 : 1) : 0;
        auto isInteriorGlyphDark = [&](int rx, int ry) -> bool {
            if (at(ix0 + rx, iy0 + ry) != 1) return false;
            if (cornerSkip > 0) {
                const bool nearL = (rx < cornerSkip);
                const bool nearR = (rx >= iw - cornerSkip);
                const bool nearT = (ry < cornerSkip);
                const bool nearB = (ry >= ih - cornerSkip);
                if ((nearL || nearR) && (nearT || nearB)) return false;
            }
            return true;
        };
        int gx0 = iw, gy0 = ih, gx1 = -1, gy1 = -1;
        int darkCount = 0;
        for (int ry = 0; ry < ih; ++ry) {
            for (int rx = 0; rx < iw; ++rx) {
                if (isInteriorGlyphDark(rx, ry)) {
                    ++darkCount;
                    gx0 = std::min(gx0, rx); gx1 = std::max(gx1, rx);
                    gy0 = std::min(gy0, ry); gy1 = std::max(gy1, ry);
                }
            }
        }
        if (darkCount < 2 || gx1 < gx0 || gy1 < gy0) return CursorShape::Count;

        const int gw = gx1 - gx0 + 1;
        const int gh = gy1 - gy0 + 1;

        // Find the peak horizontal bar row and peak vertical bar column inside the glyph bbox.
        int bestRow = 0, maxRowDark = 0;
        for (int y = 0; y < gh; ++y) {
            int d = 0;
            for (int x = 0; x < gw; ++x) if (isInteriorGlyphDark(gx0 + x, gy0 + y)) ++d;
            if (d > maxRowDark) { maxRowDark = d; bestRow = y; }
        }
        int bestCol = 0, maxColDark = 0;
        for (int x = 0; x < gw; ++x) {
            int d = 0;
            for (int y = 0; y < gh; ++y) if (isInteriorGlyphDark(gx0 + x, gy0 + y)) ++d;
            if (d > maxColDark) { maxColDark = d; bestCol = x; }
        }

        // Compute weighted center of all rows matching >= 60% of maxRowDark (handles 2px-thick bars cleanly).
        int hBarMin = gh, hBarMax = -1;
        for (int y = 0; y < gh; ++y) {
            int d = 0;
            for (int x = 0; x < gw; ++x) if (isInteriorGlyphDark(gx0 + x, gy0 + y)) ++d;
            if (d * 5 >= maxRowDark * 3) { hBarMin = std::min(hBarMin, y); hBarMax = std::max(hBarMax, y); }
        }
        int vBarMin = gw, vBarMax = -1;
        for (int x = 0; x < gw; ++x) {
            int d = 0;
            for (int y = 0; y < gh; ++y) if (isInteriorGlyphDark(gx0 + x, gy0 + y)) ++d;
            if (d * 5 >= maxColDark * 3) { vBarMin = std::min(vBarMin, x); vBarMax = std::max(vBarMax, x); }
        }

        // Verify all 4 corners of the glyph bbox are LIGHT (non-dark) — '+' has empty corners,
        // whereas '↗' (shortcut arrow) has dark ink at the top-right corner (and often bottom-left).
        const bool gTL = !isInteriorGlyphDark(gx0, gy0);
        const bool gTR = !isInteriorGlyphDark(gx1, gy0);
        const bool gBL = !isInteriorGlyphDark(gx0, gy1);
        const bool gBR = !isInteriorGlyphDark(gx1, gy1);

        // Count dark pixels strictly outside the cross bands [vBarMin..vBarMax] U [hBarMin..hBarMax].
        int offCrossDark = 0;
        for (int y = 0; y < gh; ++y) {
            const bool inH = (y >= hBarMin && y <= hBarMax);
            for (int x = 0; x < gw; ++x) {
                const bool inV = (x >= vBarMin && x <= vBarMax);
                if (!inH && !inV && isInteriorGlyphDark(gx0 + x, gy0 + y)) ++offCrossDark;
            }
        }

        // Compute horizontal center-of-mass of dark ink in the top half vs bottom half of the glyph
        // plus top-row width vs peak-row width.
        //   '+' (Copy):  narrow top stem widening into a wider horizontal bar (topRowDark < maxRowDark)
        //                with zero diagonal top-right->bottom-left skew (topMeanX - botMeanX <= 0.12*gw).
        //   '↗' (Alias): arrowhead mass concentrated toward top-right and shaft toward bottom-left
        //                (topMeanX > botMeanX), often with widest dark row at the top.
        int topRowDark = 0;
        for (int x = 0; x < gw; ++x) if (isInteriorGlyphDark(gx0 + x, gy0)) ++topRowDark;

        const int splitY = gh / 2;
        double topSumX = 0.0, botSumX = 0.0;
        int topN = 0, botN = 0;
        for (int y = 0; y < gh; ++y) {
            for (int x = 0; x < gw; ++x) {
                if (!isInteriorGlyphDark(gx0 + x, gy0 + y)) continue;
                if (y < splitY) { topSumX += x; ++topN; }
                else if (y >= gh - splitY) { botSumX += x; ++botN; }
            }
        }
        const double topMeanX = (topN > 0) ? (topSumX / topN) : (0.5 * (gw - 1));
        const double botMeanX = (botN > 0) ? (botSumX / botN) : (0.5 * (gw - 1));
        const double diagSkew = (gw > 0) ? ((topMeanX - botMeanX) / static_cast<double>(gw)) : 0.0;

        const bool barCenteredH = (hBarMin > 0 && hBarMax < gh - 1) || (gh <= 3 && bestRow == gh / 2);
        const bool barCenteredV = (vBarMin > 0 && vBarMax < gw - 1) || (gw <= 3 && bestCol == gw / 2);
        const bool strongArms = (maxRowDark * 4 >= gw * 3) && (maxColDark * 4 >= gh * 3) &&
                                (gw >= 3 && gh >= 3) &&
                                (hBarMax - hBarMin + 1 <= std::max(2, (gh + 1) / 2)) &&
                                (vBarMax - vBarMin + 1 <= std::max(2, (gw + 1) / 2));

        // Strict full-cross match OR resampled small-badge '+' match (narrow top stem widening
        // into a wider horizontal cross bar with near-zero diagonal top-right->bottom-left skew).
        // Unlike '↗' (Alias), whose widest arrowhead sits at the top-right (topRowDark ~= maxRowDark
        // and diagSkew > +0.15), a resampled '+' always widens below its top row (topRowDark < maxRowDark)
        // and has symmetric top/bottom horizontal centers (diagSkew <= 0.12).
        const bool strictCross =
            gTL && gTR && gBL && gBR && barCenteredH && barCenteredV && strongArms &&
            offCrossDark <= std::max(1, darkCount / 8);
        const bool resampledPlus =
            gw >= 3 && gh >= 3 &&
            topRowDark < maxRowDark &&
            maxRowDark * 4 >= gw * 3 &&
            maxColDark * 2 >= gh &&
            diagSkew <= 0.12 &&
            diagSkew >= -0.25 &&
            offCrossDark <= std::max(2, darkCount / 4);

        if (strictCross || resampledPlus) {
            return CursorShape::Copy;
        }

        // Alias / shortcut arrow inside the square badge (ole32 #4/#7):
        // Evaluate quadrants inside the glyph's own bounding box [gx0..gx1] x [gy0..gy1]
        // plus positive top-right -> bottom-left diagonal skew.
        int gqTL = 0, gqTR = 0, gqBL = 0, gqBR = 0;
        for (int y = 0; y < gh; ++y) {
            for (int x = 0; x < gw; ++x) {
                if (at(ix0 + gx0 + x, iy0 + gy0 + y) != 1) continue;
                const bool rightHalf = (2 * x >= gw);
                const bool bottomHalf = (2 * y >= gh);
                if (!bottomHalf && !rightHalf) ++gqTL;
                else if (!bottomHalf && rightHalf) ++gqTR;
                else if (bottomHalf && !rightHalf) ++gqBL;
                else ++gqBR;
            }
        }
        if (darkCount >= 3 && (diagSkew > 0.10 || !gTR || gqTR > gqTL || gqTR > gqBR)) {
            return CursorShape::Alias;
        }
        return CursorShape::Count;
    }

    // 4. Fallback for unboxed floating '+' drag-copy cursors (e.g. comctl32.dll #104 at arbitrary DPI sizes):
    //    Find the connected dark component anchored at the bottom-right corner and verify it is
    //    disconnected from the arrow body and forms a clean pure-dark '+' cross.
    int seedX = -1, seedY = -1;
    for (int y = ch - 1; y >= ch / 2 && seedX < 0; --y) {
        for (int x = cw - 1; x >= cw / 2; --x) {
            if (at(x, y) == 1) { seedX = x; seedY = y; break; }
        }
    }
    if (seedX >= 0) {
        std::vector<uint8_t> vis(static_cast<size_t>(cw) * static_cast<size_t>(ch), 0u);
        std::vector<int> q;
        q.reserve(64);
        vis[static_cast<size_t>(seedY) * cw + seedX] = 1u;
        q.push_back(seedY * cw + seedX);
        int gx0 = seedX, gy0 = seedY, gx1 = seedX, gy1 = seedY;
        int darkCount = 0;
        bool touchesLight = false;
        for (size_t qi = 0; qi < q.size(); ++qi) {
            const int cur = q[qi];
            const int cx = cur % cw;
            const int cy = cur / cw;
            ++darkCount;
            gx0 = std::min(gx0, cx); gx1 = std::max(gx1, cx);
            gy0 = std::min(gy0, cy); gy1 = std::max(gy1, cy);
            static constexpr int kDx[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
            static constexpr int kDy[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
            for (int k = 0; k < 8; ++k) {
                const int nx = cx + kDx[k];
                const int ny = cy + kDy[k];
                if (nx < 0 || ny < 0 || nx >= cw || ny >= ch) continue;
                const DWORD np = at(nx, ny);
                if (np == 2) { touchesLight = true; continue; }
                if (np == 1) {
                    const size_t idx = static_cast<size_t>(ny) * cw + nx;
                    if (!vis[idx]) {
                        vis[idx] = 1u;
                        q.push_back(ny * cw + nx);
                    }
                }
            }
        }
        const int gw = gx1 - gx0 + 1;
        const int gh = gy1 - gy0 + 1;
        if (!touchesLight && darkCount >= 5 &&
            gx0 >= cw / 2 && gy0 >= (ch * 3) / 5 &&
            gw >= 3 && gh >= 3 && std::abs(gw - gh) <= std::max(2, gw / 4)) {
            int maxRowDark = 0, maxColDark = 0;
            for (int y = 0; y < gh; ++y) {
                int d = 0;
                for (int x = 0; x < gw; ++x) if (vis[static_cast<size_t>(gy0 + y) * cw + (gx0 + x)]) ++d;
                maxRowDark = std::max(maxRowDark, d);
            }
            for (int x = 0; x < gw; ++x) {
                int d = 0;
                for (int y = 0; y < gh; ++y) if (vis[static_cast<size_t>(gy0 + y) * cw + (gx0 + x)]) ++d;
                maxColDark = std::max(maxColDark, d);
            }
            int hBarMin = gh, hBarMax = -1, vBarMin = gw, vBarMax = -1;
            for (int y = 0; y < gh; ++y) {
                int d = 0;
                for (int x = 0; x < gw; ++x) if (vis[static_cast<size_t>(gy0 + y) * cw + (gx0 + x)]) ++d;
                if (d * 4 >= maxRowDark * 3) { hBarMin = std::min(hBarMin, y); hBarMax = std::max(hBarMax, y); }
            }
            for (int x = 0; x < gw; ++x) {
                int d = 0;
                for (int y = 0; y < gh; ++y) if (vis[static_cast<size_t>(gy0 + y) * cw + (gx0 + x)]) ++d;
                if (d * 4 >= maxColDark * 3) { vBarMin = std::min(vBarMin, x); vBarMax = std::max(vBarMax, x); }
            }
            int offCrossDark = 0;
            for (int y = 0; y < gh; ++y) {
                const bool inH = (y >= hBarMin && y <= hBarMax);
                for (int x = 0; x < gw; ++x) {
                    const bool inV = (x >= vBarMin && x <= vBarMax);
                    if (!inH && !inV && vis[static_cast<size_t>(gy0 + y) * cw + (gx0 + x)]) ++offCrossDark;
                }
            }
            const bool cornersEmpty =
                !vis[static_cast<size_t>(gy0) * cw + gx0] &&
                !vis[static_cast<size_t>(gy0) * cw + gx1] &&
                !vis[static_cast<size_t>(gy1) * cw + gx0] &&
                !vis[static_cast<size_t>(gy1) * cw + gx1];
            if (cornersEmpty && offCrossDark == 0 &&
                maxRowDark == gw && maxColDark == gh &&
                hBarMin > 0 && hBarMax < gh - 1 &&
                vBarMin > 0 && vBarMax < gw - 1) {
                return CursorShape::Copy;
            }
        }
    }

    return CursorShape::Count;
}

uint64_t TransposeCells(uint64_t cells) {
    uint64_t t = 0;
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            if (cells & (1ULL << (y * 8 + x))) {
                t |= 1ULL << (x * 8 + y);
            }
        }
    }
    return t;
}

PanFeatures ReadPanFeatures(HCURSOR cursor) {
    ICONINFO info{};
    if (!GetIconInfo(cursor, &info)) return {};
    BITMAP mask{};
    if (info.hbmMask) {
        GetObjectW(info.hbmMask, sizeof(mask), &mask);
        DeleteObject(info.hbmMask);
    }
    const bool monochrome = !info.hbmColor;
    const int width = mask.bmWidth, height = monochrome ? mask.bmHeight / 2 : mask.bmHeight;
    if (info.hbmColor) DeleteObject(info.hbmColor);
    if (info.fIcon || width < 9 || height < 9 || width > 256 || height > 256) return {};
    const bool scaled = !monochrome && width == height && width > 32;
    const int w = scaled ? 32 : width;
    const int h = scaled ? 32 : height;

    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -2 * h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return {};
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = bitmap ? SelectObject(dc, bitmap) : nullptr;
    PanFeatures out{};
    if (old && bits) {
        auto* pixels = static_cast<DWORD*>(bits);
        std::fill_n(pixels, w * h, 0u);
        std::fill_n(pixels + w * h, w * h, 0xffffffu);
        if (DrawIconEx(dc, 0, 0, cursor, w, h, 0, nullptr, DI_NORMAL) &&
            DrawIconEx(dc, 0, h, cursor, w, h, 0, nullptr, DI_NORMAL) && GdiFlush()) {
            auto lum = [](DWORD p) {
                return (int(p & 255) + 2 * int((p >> 8) & 255) + int((p >> 16) & 255)) / 4;
            };
            // Monochrome AND/XOR cursors can invert the background: white over
            // black and black over white. The normal silhouette detector must
            // not interpret those as ordinary opaque pixels. Only accept a
            // cursor made entirely of transparent and inverting pixels here.
            bool pureInverse = monochrome;
            bool hasInverse = false;
            for (int i = 0; i < w * h && pureInverse; ++i) {
                const int bk = lum(pixels[i]);
                const int wh = lum(pixels[i + w * h]);
                if (bk == 255 && wh == 0) hasInverse = true;
                else if (bk != 0 || wh != 255) pureInverse = false;
            }
            pureInverse = pureInverse && hasInverse;
            int left = w, top = h, right = -1, bottom = -1;
            for (int i = 0; i < w * h; ++i) {
                const int bk = lum(pixels[i]);
                const int wh = lum(pixels[i + w * h]);
                const int tr = wh - bk;
                if (tr > 127 || (tr < 0 && !pureInverse)) { pixels[i] = 0; continue; }
                pixels[i] = pureInverse ? 1 : (bk + wh >= 255) ? 2 : 1; // 1=dark, 2=light
                left = std::min(left, i % w);
                right = std::max(right, i % w);
                top = std::min(top, i / w);
                bottom = std::max(bottom, i / w);
            }
            const int cw = right - left + 1;
            const int ch = bottom - top + 1;
            if ((cw >= 5 && ch >= 5) || (pureInverse && cw >= 2 && ch >= 2)) {
                out.inverted = pureInverse;
                int cTot[64]{}, cDark[64]{}, cLight[64]{};
                if (!pureInverse) out.normalKey = 14695981039346656037ULL;
                for (int y = 0; y < 32; ++y) {
                    const int row = (top + (2 * y + 1) * ch / 64) * w + left;
                    for (int x = 0; x < 32; ++x) {
                        const DWORD p = pixels[row + (2 * x + 1) * cw / 64];
                        if (!pureInverse) out.normalKey = (out.normalKey ^ p) * 1099511628211ULL;
                        if (!p) continue;
                        const int cell = (y / 4) * 8 + x / 4;
                        ++cTot[cell];
                        if (p == 1) ++cDark[cell];
                        else if (p == 2) ++cLight[cell];
                    }
                }
                for (int i = 0; i < 64; ++i) {
                    if (cTot[i] >= 6) out.silhouette |= 1ULL << i;
                    if (cDark[i] >= 3) out.dark |= 1ULL << i;
                    if (cLight[i] >= 3) out.light |= 1ULL << i;
                }
                out.aspect = 100 * cw / ch;
                if (!pureInverse) {
                    if (scaled && out.aspect >= 48 && out.aspect <= 82 && width <= 128 && height <= 128) {
                        // Color OLE drag cursors (e.g. ole32 #3/#4) at >32px can lose thin 1px
                        // badge borders or distort the 5x5 '+' interior when downsampled to 32x32;
                        // run structural detection at native dimensions first.
                        BITMAPINFO nbi{};
                        nbi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                        nbi.bmiHeader.biWidth = width;
                        nbi.bmiHeader.biHeight = -2 * height;
                        nbi.bmiHeader.biPlanes = 1;
                        nbi.bmiHeader.biBitCount = 32;
                        void* nbits = nullptr;
                        HBITMAP nbmp = CreateDIBSection(dc, &nbi, DIB_RGB_COLORS, &nbits, nullptr, 0);
                        if (nbmp && nbits) {
                            HGDIOBJ nold = SelectObject(dc, nbmp);
                            auto* npx = static_cast<DWORD*>(nbits);
                            std::fill_n(npx, width * height, 0u);
                            std::fill_n(npx + width * height, width * height, 0xffffffu);
                            if (DrawIconEx(dc, 0, 0, cursor, width, height, 0, nullptr, DI_NORMAL) &&
                                DrawIconEx(dc, 0, height, cursor, width, height, 0, nullptr, DI_NORMAL) && GdiFlush()) {
                                int nl = width, nt = height, nr = -1, nb = -1;
                                for (int i = 0; i < width * height; ++i) {
                                    const int bk = lum(npx[i]);
                                    const int wh = lum(npx[i + width * height]);
                                    const int tr = wh - bk;
                                    if (tr > 127 || tr < 0) { npx[i] = 0; continue; }
                                    npx[i] = (bk + wh >= 255) ? 2 : 1;
                                    nl = std::min(nl, i % width);
                                    nr = std::max(nr, i % width);
                                    nt = std::min(nt, i / width);
                                    nb = std::max(nb, i / width);
                                }
                                if (nr >= nl && nb >= nt) {
                                    out.oleBadgeHint = DetectOleDragBadge(npx, width, nl, nt, nr - nl + 1, nb - nt + 1);
                                }
                            }
                            SelectObject(dc, nold);
                            DeleteObject(nbmp);
                        }
                    }
                    if (out.oleBadgeHint == CursorShape::Count) {
                        out.oleBadgeHint = DetectOleDragBadge(pixels, w, left, top, cw, ch);
                    }
                }
                if (pureInverse) {
                    // Exact fingerprint of the normalized 16x16 inverse mask.
                    // Independent of resource IDs and transparent padding.
                    out.inverseKey = 14695981039346656037ULL;
                    for (int y = 0; y < 16; ++y) {
                        for (int x = 0; x < 16; ++x) {
                            const DWORD px = pixels[(top + (2*y+1)*ch/32)*w + left + (2*x+1)*cw/32];
                            out.inverseKey = (out.inverseKey ^ (px ? 1ULL : 0ULL)) * 1099511628211ULL;
                        }
                    }
                }
            }
        }
    }
    if (old) SelectObject(dc, old);
    if (bitmap) DeleteObject(bitmap);
    DeleteDC(dc);
    return out;
}

// Exact normalized 32x32 black/light/transparent fingerprints from
// Windows comctl32, OLE drag/drop, IEFrame and WebView2 cursor resources.
// Resampling variants are deliberately enumerated instead of widening fuzzy
// tolerances: unrelated application cursors retain their original appearance.
CursorShape MatchKnownNormalCursor(const PanFeatures& f) {
    static constexpr uint64_t arrow[] = {
        0x091a6cb7be341568ULL, 0x20b9f84f89d3f398ULL, 0x2f84eefe4ad19173ULL,
        0x3c02ce86e1e615a4ULL, 0x3cfec340404a25bfULL, 0x5524ecb1de32d9caULL,
        0x609932cfccdb29e6ULL, 0x7b950f81f2b135eaULL, 0x9b6fe5fd7d9d1dd1ULL,
        0xc2587f639e6b76b4ULL, 0xc6335fc7d9b5af35ULL, 0xd5c3737bd11500eeULL,
        0xdc9438758e46051dULL, 0xfd03eb77e0c677f4ULL,
    };
    if (f.aspect >= 48 && f.aspect <= 55)
        for (auto key : arrow) if (f.normalKey == key) return CursorShape::Arrow;
    static constexpr uint64_t cross[] = {
        0x15698a1203f38a65ULL, 0x7472c611c349067dULL, 0x7d7662d222b253f2ULL,
        0xa7f6e693a44d52ebULL, 0xde537221287e609dULL, 0xfdea975af683da05ULL,
    };
    if (f.aspect >= 98 && f.aspect <= 102)
        for (auto key : cross) if (f.normalKey == key) return CursorShape::Cross;
    static constexpr uint64_t blocked[] = {
        0x01556dd22cd006ddULL, 0x07b1031c44b16e25ULL, 0x0d1cf316decb062dULL,
        0x158456b6c8c3c05dULL, 0x17069db63b3bfc2dULL, 0x1ca32047e7a211dcULL,
        0x20d13e0fed466d76ULL, 0x2a8eeab36d40b4dbULL, 0x397fdb2ba1a578fdULL,
        0x4d44355fc3bc1130ULL, 0x5ebccbdbde073304ULL, 0x6f882575acd601fdULL,
        0x796ddd42d42fff51ULL, 0x7a7726ce0c32bbe9ULL, 0x7f3cd8544a9794edULL,
        0x890b5fb81679014dULL, 0x8b25e11df34085edULL, 0x8df507c69050a62dULL,
        0x93dde243da6e4acdULL, 0x98d5269961943c09ULL, 0x9aa323af4f707f0fULL,
        0xaa274f528d17e719ULL, 0xb49c80100e6e1f47ULL, 0xd55354d3a006b3bdULL,
        0xe3d5819a09aa715dULL,
    };
    if (f.aspect >= 98 && f.aspect <= 135)
        for (auto key : blocked) if (f.normalKey == key) return CursorShape::No;
    static constexpr uint64_t zoomIn[] = {
        0x01ed516860de0544ULL, 0x03fb945a2cfb2dddULL, 0x1af47616d67afaecULL,
        0x1fe7e4e041d4be31ULL, 0x2139eac84f78cf88ULL, 0x300e7cf256844a08ULL,
        0x3f78cad0df2025eeULL, 0x42a8ed8027d9c8b8ULL, 0x44bdc3a6fdbb8b10ULL,
        0x4e31fb02747b49c9ULL, 0x5f59407bbf5834d8ULL, 0x62d737b24b29b8ebULL,
        0x86d6c2c85f1cb328ULL, 0x96307aa5c5b6c349ULL, 0xca2bc985841c05faULL,
        0xd1d120bbf0d87826ULL, 0xe6c38531386bd8d7ULL, 0xedb53cc4722ce765ULL,
        0xf3d6e1bce34b0525ULL, 0xf4a56d9e36084d5dULL, 0xf613c9105f2a0c5aULL,
    };
    if (f.aspect >= 84 && f.aspect <= 92)
        for (auto key : zoomIn) if (f.normalKey == key) return CursorShape::ZoomIn;
    static constexpr uint64_t zoomOut[] = {
        0x035c62637746172cULL, 0x0b907ddabe1ee9adULL, 0x1316f927af6629daULL,
        0x14100a8792d25420ULL, 0x47b4bde220316801ULL, 0x49136ed020217aa7ULL,
        0x4f5c5d592177a9bfULL, 0x5248fda3a79033f8ULL, 0x67e90303b109de5bULL,
        0x7b6e12349de32c0fULL, 0x7dcb8e6103940f16ULL, 0xaa0062616d1a128aULL,
        0xace13e56644f0bfdULL, 0xafb60bc55a7b88caULL, 0xc6e0b45c26b4f407ULL,
        0xcd5d4b3bdad25a47ULL, 0xe29d0d829698a743ULL, 0xe615e13b7bfd3e8eULL,
        0xe79e2797b6a26496ULL, 0xea000cb585cbe628ULL, 0xfecdff80300dced4ULL,
    };
    if (f.aspect >= 84 && f.aspect <= 92)
        for (auto key : zoomOut) if (f.normalKey == key) return CursorShape::ZoomOut;
    static constexpr uint64_t copy[] = {
        0x155eb8468b6589d0ULL, 0x174972d69c3b0887ULL, 0x1a2b2548d3188e96ULL,
        0x1a7c48fe80813f13ULL, 0x1c46d152b4c9f069ULL, 0x2a2cb66838e0523bULL,
        0x2c880583578620c7ULL, 0x310fe064dba8f456ULL, 0x33307849d113ce5eULL,
        0x3869692ab0dd0924ULL, 0x45d7adb189cc5eacULL, 0x4ac51e7a0257e6b9ULL,
        0x56e25fd06954e45eULL, 0x5b36885085669b02ULL, 0x5fab99a75dae0e78ULL,
        0x61341dfa12c3610bULL, 0x65d097b8985b29d3ULL, 0x695589c597ba8c8aULL,
        0x6a44d54ac478e1edULL, 0x7d078afa73e18e1dULL, 0x7fc28563b116a980ULL,
        0x8692154e93d7d95aULL, 0x95642fc1737ad90eULL, 0x956bc49117a5c43fULL,
        0x9595215f57e9e6acULL, 0x987b92f3b347a19aULL, 0x998fd35cd715cb1eULL,
        0xa69734769f24fbdaULL, 0xae376c7c4b0e09e9ULL, 0xb1566f0ee39f656eULL,
        0xb61665b93cd0372fULL, 0xb94068069f08c75dULL, 0xbb0ca2c7503fffa7ULL,
        0xbbf0be09a0583272ULL, 0xc20b8339cad026e2ULL, 0xc61cc6429aadf456ULL,
        0xcde3b4e7bfac7f29ULL, 0xd1b454de82e2e845ULL, 0xd44d984b8c4d0d2dULL,
        0xdf7f42b57fe8f70aULL, 0xdf941a69f9146c40ULL, 0xe479a6f73dbda665ULL,
        // Small-size (16/20/24/28px) ole32.dll #3/#6 & comctl32.dll #104 copy cursors (#95)
        0xb0cb8d5652f7814bULL, 0x01f9a75d7494e982ULL, 0x341b50e875321355ULL,
        0x7e9a53e81f1f7b53ULL, 0x5db386cdadc013a1ULL, 0x37889854c8fabf76ULL,
        0x314398fa86026ac5ULL, 0x80f057db7bbff1daULL,
        0x9825ee02c87938b9ULL, 0xc51821805d128864ULL, 0x2e8f93ed11ebed74ULL,
        0x0f7f6c5ab37acd82ULL,
    };
    if (f.aspect >= 60 && f.aspect <= 72)
        for (auto key : copy) if (f.normalKey == key) return CursorShape::Copy;
    static constexpr uint64_t alias[] = {
        0x00e3fa73cdca3ce3ULL, 0x1ab3719c603e4ce3ULL, 0x244b4275cdfa0085ULL,
        // Small-size (16/20/24/28px) ole32.dll #4 & #7 shortcut/alias cursors
        0xab569e739ec4c157ULL, 0x38a547d4415c601eULL, 0x4b2506fb2c7cc8beULL,
        0xa8616767b8a6b727ULL, 0xdfae6d93bda36999ULL, 0x9bee147fb38f0074ULL,
        0x4da8ec449c36ba0fULL, 0x2f366bd914ddc00aULL,
        0x2a81090fe73e1094ULL, 0x3116a60ea2e4beb5ULL, 0x3479dcb112531056ULL,
        0x40ed6cd085a89179ULL, 0x4f8fbbb41478e1afULL, 0x68ae8f7e9433eb96ULL,
        0x71fbd6da10c47245ULL, 0x81d955621e6856dcULL, 0x858ab6ed462dbd79ULL,
        0x8a5bb3a766442827ULL, 0x8f52358e9fdf3374ULL, 0x9177d7a28d6c70aaULL,
        0x94ab33c0d75f050cULL, 0x9d9949baf4e7f646ULL, 0xa03658895669e99eULL,
        0xa13a153e8dfa2814ULL, 0xa289bf03e5b621fcULL, 0xa6f1acad727fb7bcULL,
        0xacdd65896a2a81e0ULL, 0xaf0a08f2d018151aULL, 0xb1ce17e0cc9f3a8bULL,
        0xb3d48de738f759dbULL, 0xbbea1a39fb64ca30ULL, 0xbff5cfcf48bbc3aaULL,
        0xc5bfc0ab661db892ULL, 0xd185fb15f3b34ef6ULL, 0xd3307293b9953c93ULL,
        0xdeaaacefa051fbdeULL, 0xdfd7d207366784f6ULL, 0xe13f216729f85571ULL,
        0xfb3fc25c8e8b9dc7ULL,
    };
    if (f.aspect >= 60 && f.aspect <= 72)
        for (auto key : alias) if (f.normalKey == key) return CursorShape::Alias;
    // Windows RichEdit / Notepad / WordPad right-pointing line-selection margin arrow (msftedit.dll & riched20.dll #107)
    static constexpr uint64_t rightArrow[] = {
        0x0329df9d62e02634ULL, 0x2196ce3cbf6c5d3aULL,
        0x5f1d85b8c88e91ccULL, 0xab5e505e0553c535ULL,
    };
    if (f.aspect >= 45 && f.aspect <= 75)
        for (auto key : rightArrow) if (f.normalKey == key) return CursorShape::RightArrow;
    return CursorShape::Count;
}

// Recognizes middle-click autoscroll / pan cursors from Chromium (Chrome/Edge/Electron/VS Code)
// and native Windows comctl32 without misclassifying system cursors, brushes, or grab hands.
CursorShape MatchPanCursor(HCURSOR cursor) {
    const PanFeatures f = ReadPanFeatures(cursor);
    if (f.inverted) {
        // Chromium col_resize.cur, row_resize.cur and vertical_text.cur, as
        // rendered by Win32 at common cursor sizes (24..256 px). Match exact
        // normalized masks + aspect ranges; unknown XOR cursors fail open.
        static constexpr uint64_t column[] = {
            0x00476fa90358de4dULL, 0x1701a84ee312d625ULL, 0x22118e75380a689dULL,
            0x2f489a0443446477ULL, 0x4cfbc6c5b06e1025ULL, 0x928bb9466f2f21f1ULL,
            0xa4751877510e9739ULL, 0xb1517e50640da9b7ULL, 0xb8823c9ed61ccc42ULL,
            0xbd480822e3b01fbdULL, 0xf1f0bb5c0387cf89ULL, 0xfa5bfc2308ae8f01ULL,
            0xfabb9f1520e5f515ULL
        };
        static constexpr uint64_t row[] = {
            0x09b6f1acf5ca82b9ULL, 0x0a53d67711ada820ULL, 0x0d0c8bd1a09b3829ULL,
            0x15bd936ce1bf7adfULL, 0x1706d2f8ba880345ULL, 0x40a10594e94f8431ULL,
            0x78affc3e20618385ULL, 0xa2f7852d1e3bda9dULL, 0xb1f4ebaad618ac8bULL,
            0xb702c24e8e1ca819ULL, 0xc61731bc65ee1d55ULL, 0xe6a1a1380321d9c7ULL,
            0xf597f7097f4f0e67ULL
        };
        static constexpr uint64_t verticalText[] = {
            0x6c55f6e3e5713625ULL, 0x8117fbd8742fed25ULL, 0x89135ebb23c24205ULL,
            0xa793b7bc7dfeccefULL, 0xf41e0868ecb12e25ULL
        };
        if (f.aspect >= 115 && f.aspect <= 135)
            for (auto key : column) if (f.inverseKey == key) return CursorShape::ColResize;
        if (f.aspect >= 75 && f.aspect <= 90)
            for (auto key : row) if (f.inverseKey == key) return CursorShape::RowResize;
        if (f.aspect >= 230 && f.aspect <= 290)
            for (auto key : verticalText) if (f.inverseKey == key) return CursorShape::VertText;
        return CursorShape::Count;
    }
    // WebView2 selection-box and text-selection glyphs are NOT vertical
    // text cursors. Until their own shapes exist, leave them native.
    static constexpr uint64_t unsupportedSelection[] = {
        0x11ec8b7730baf4d6ULL, 0x1997722847f27de9ULL, 0x1d1ced5c51dff13dULL,
        0x33c2536e1e7a9ca1ULL, 0x3e7b5cbd64a9743dULL, 0x42b8131334cce6ebULL,
        0x5412fa9a6592b4b1ULL, 0x543b26ad2f7b2859ULL, 0x6b5826214e37fd09ULL,
        0x6ed7936ec6367670ULL, 0x7296f9d1a42e1571ULL, 0x7511fa485f0e72cdULL,
        0x9354f6bd6391dd49ULL, 0x94747431b2c89f23ULL, 0x9d423e019ebd40d5ULL,
        0xa631881999c2d4e5ULL, 0xb1c82d798f94a611ULL, 0xc10d908ae23f7e91ULL,
        0xd0e1abf2b734fc49ULL,
    };
    for (auto key : unsupportedSelection)
        if (f.normalKey == key) return CursorShape::Count;
    const auto exact = MatchKnownNormalCursor(f);
    if (exact != CursorShape::Count) return exact;
    if (f.oleBadgeHint != CursorShape::Count) return f.oleBadgeHint;
    if (!f.aspect || !f.silhouette || !f.dark) return CursorShape::Count;

    // Recognize outlined spreadsheet Cell '+' cursors (including slimmer web cursors such as
    // WPS Web / kdocs.cn, Feishu, and Tencent Sheets) BEFORE fuzzy resize matching, so a slim
    // symmetric white-filled '+' can never be misclassified as ColResize (<-|->).
    {
        const uint64_t tSil = TransposeCells(f.silhouette);
        const uint64_t tDark = TransposeCells(f.dark);
        const bool emptyCorners = (f.silhouette & 0xc3c300000000c3c3ULL) == 0ULL;
        const bool solidCross   = (f.silhouette & 0x0018187e7e181800ULL) == 0x0018187e7e181800ULL;
        const bool reachesVert  = (f.silhouette & 0x1800000000000000ULL) != 0ULL &&
                                  (f.silhouette & 0x0000000000000018ULL) != 0ULL;
        const bool reachesHorz  = (f.silhouette & 0x0000008080000000ULL) != 0ULL &&
                                  (f.silhouette & 0x0000000101000000ULL) != 0ULL;
        const bool symmetric90  = (std::popcount(f.silhouette ^ tSil) <= 4) &&
                                  (std::popcount(f.dark ^ tDark) <= 4);
        const bool hasWhiteBody = (std::popcount(f.light) >= 6) &&
                                  ((f.light & 0x0000001818000000ULL) != 0ULL);
        if (f.aspect >= 88 && f.aspect <= 112 &&
            emptyCorners && solidCross && reachesVert && reachesHorz &&
            symmetric90 && hasWhiteBody) {
            return CursorShape::Cell;
        }
    }

    struct PanRef {
        uint64_t sil;
        uint64_t dark;
        int aspect;
        CursorShape shape;
        int maxDist;
    };
    static constexpr PanRef kRefs[] = {
        // Chromium / Chrome / Edge / Electron / VS Code pan cursors
        { 0x3c7effffffff7e3cULL, 0x7edb99ffff99db7eULL, 100, CursorShape::PanAll, 14 },
        { 0x3c7effffffff7e3cULL, 0x7ec381ffff81c37eULL, 100, CursorShape::PanH,   14 },
        { 0x3c7effffffff7e3cULL, 0x7edb99999999db7eULL, 100, CursorShape::PanV,   14 },
        { 0x3c7e7e3cffffff3cULL, 0x183c3c00007e3c18ULL,  76, CursorShape::PanN,   16 },
        { 0x0f0fcffff8f8fcfcULL, 0x040e0fc6e0f0f878ULL, 100, CursorShape::PanNE,  16 },
        { 0x7076ffffffff7670ULL, 0x002066e7e7662000ULL, 130, CursorShape::PanE,   16 },
        { 0xfcfcf8f8ffcf0f0fULL, 0x78f8f0e0c60f0e04ULL, 100, CursorShape::PanSE,  16 },
        { 0x3cffffff3c7e7e3cULL, 0x183c7e00003c3c18ULL,  76, CursorShape::PanS,   16 },
        { 0x3f3f1f1ffff3f0f0ULL, 0x1e1f0f0763f07020ULL, 100, CursorShape::PanSW,  16 },
        { 0x0e6effffffff6e0eULL, 0x000466e7e7660400ULL, 130, CursorShape::PanW,   16 },
        { 0xf0f0f3ff1f1f3f3fULL, 0x2070f063070f1f1eULL, 100, CursorShape::PanNW,  16 },

        // Native Windows comctl32 middle-click autoscroll cursors
        { 0x183c66dbdb663c18ULL, 0x183c42dbdb423c18ULL, 100, CursorShape::PanAll, 12 },
        { 0x187eff1818ff7e18ULL, 0x187e7e18187e7e18ULL,  61, CursorShape::PanV,   12 },
        { 0x246666ffff666624ULL, 0x006666ffff666600ULL, 162, CursorShape::PanH,   12 },
        { 0x183c18ffff7e3c18ULL, 0x18181800ff7e3c18ULL, 100, CursorShape::PanN,   11 },
        { 0x183c7effff183c18ULL, 0x183c7eff00181818ULL, 100, CursorShape::PanS,   11 },
        { 0x18387affff7a3818ULL, 0x103070f7f7703010ULL, 100, CursorShape::PanE,   11 },
        { 0x181c5effff5e1c18ULL, 0x080c0eefef0e0c08ULL, 100, CursorShape::PanW,   11 },
        { 0x86cfeff6f8fcfeffULL, 0x06c7e7f0f8fcfefeULL, 100, CursorShape::PanNE,  16 },
        { 0x61f3f76f1f3f7fffULL, 0x60e3e70f1f3f7f7fULL, 100, CursorShape::PanNW,  16 },
        { 0xfffefcf8f6efcf86ULL, 0xfefefcf8f0e7c706ULL, 100, CursorShape::PanSE,  16 },
        { 0xff7f3f1f6ff7f361ULL, 0x7f7f3f1f0fe7e360ULL, 100, CursorShape::PanSW,  16 },

        // Browser (Chrome/Edge/Electron) & Windows edge-case cursors:
        // Nearest-neighbor selection separates ZoomIn ('+') vs ZoomOut ('-') and PanAll/H/V cleanly across all DPI scales.
        { 0x80403e3f3f3f3f1eULL, 0xc0e07e2d3f3f2d1eULL, 100, CursorShape::ZoomIn,    12 },
        { 0x80403e3f3f3f3f1eULL, 0xc0e07e213f3f211eULL, 100, CursorShape::ZoomOut,   12 },
        { 0x3c3cffffffff3c3cULL, 0x3c34f7e781f7343cULL, 100, CursorShape::Cell,      12 },
        { 0x30381f3f1f4ff761ULL, 0x30391f3d31096741ULL,  71, CursorShape::Copy,      14 },
        { 0x30191f3f1f7ff3e0ULL, 0x38391f79112de7e1ULL,  68, CursorShape::Alias,     14 },
        { 0x18185affff5a1818ULL, 0x181818ffff181818ULL, 100, CursorShape::ColResize,  8 },
        { 0x18187effff7e1818ULL, 0x181818ffff181818ULL, 100, CursorShape::ColResize,  8 },
        { 0x1c1c1effff5e1c1cULL, 0x1c1c1cffff5e1c1cULL, 100, CursorShape::ColResize,  5 },
        { 0x183c3cffff3c3c18ULL, 0x181818ffff181818ULL, 100, CursorShape::RowResize,  8 },
        { 0x181c18ffffff3c18ULL, 0x181c18ffffff1c18ULL, 100, CursorShape::RowResize,  5 },
        { 0xff313131313131ffULL, 0xff313131313131ffULL,  77, CursorShape::VertText,  12 },
        { 0xbd818181818181bdULL, 0xbd818181818181bdULL,  52, CursorShape::VertText,  12 },
        { 0x181818ffff181818ULL, 0x0018187e7e181800ULL, 100, CursorShape::Cross,      10 },
        { 0x7cfcfeffff7c0c0cULL, 0x7c848285ff7c1c0cULL,  77, CursorShape::Hand,       12 },
        { 0x3c7ef3fbdfcf7e3cULL, 0x3c7ef3fbdfcf7e3cULL, 100, CursorShape::No,         10 },
        // Right-pointing line-selection margin arrows (Word / WPS / RichEdit / Notepad / VS Code / Scintilla)
        { 0x068edcfffef8f0c0ULL, 0x068af4af868cb0e0ULL,  60, CursorShape::RightArrow, 12 },
        { 0x0edcfffffcf8e080ULL, 0x8efe8f838698e0c0ULL,  63, CursorShape::RightArrow, 14 },
        { 0x1cdcf8fffcf8e080ULL, 0x18fc8f828498e080ULL,  65, CursorShape::RightArrow, 14 }
    };

    const bool hasHorzArrows = std::popcount(f.silhouette & 0x0000420000420000ULL) >= 3;
    const bool hasVertArrows = std::popcount(f.silhouette & 0x0024000000002400ULL) >= 3;
    const bool hasTopRightTip = (f.silhouette & 0x00000000000000C0ULL) != 0ULL &&
                                (f.silhouette & 0x0000000000000003ULL) == 0ULL &&
                                f.aspect >= 45 && f.aspect <= 82;
    int bestDist = 999;
    CursorShape bestShape = CursorShape::Count;
    for (const auto& ref : kRefs) {
        if (ref.shape == CursorShape::ColResize && !hasHorzArrows) continue;
        if (ref.shape == CursorShape::RowResize && !hasVertArrows) continue;
        if (ref.shape == CursorShape::RightArrow && !hasTopRightTip) continue;
        const int dSil = std::popcount(f.silhouette ^ ref.sil);
        const int dDark = std::popcount(f.dark ^ ref.dark);
        const int dAsp = std::abs(f.aspect - ref.aspect) / 6;
        const int total = dSil + dDark + dAsp;
        if (total <= ref.maxDist && total < bestDist) {
            bestDist = total;
            bestShape = ref.shape;
        }
    }
    return bestShape;
}

bool IsWindowCloaked(HWND hwnd) {
    DWORD cloaked = 0;
    HRESULT hr = DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    return SUCCEEDED(hr) && cloaked != 0;
}

bool IsOwnOverlay(HWND hwnd, const std::vector<HWND>& overlays) {
    for (HWND o : overlays) {
        if (o == hwnd) return true;
    }
    return false;
}

struct TokenPrivilegeInfo {
    bool elevated = false;
    bool uiAccess = false;
    DWORD integrityRid = SECURITY_MANDATORY_MEDIUM_RID;
};

TokenPrivilegeInfo QueryTokenPrivileges(HANDLE hProc) {
    TokenPrivilegeInfo info{};
    HANDLE hToken = nullptr;
    if (!OpenProcessToken(hProc, TOKEN_QUERY, &hToken)) {
        return info;
    }

    TOKEN_ELEVATION elev{};
    DWORD retLen = 0;
    if (GetTokenInformation(hToken, TokenElevation, &elev, sizeof(elev), &retLen)) {
        info.elevated = (elev.TokenIsElevated != 0);
    }

    DWORD uiAccess = 0;
    if (GetTokenInformation(hToken, TokenUIAccess, &uiAccess, sizeof(uiAccess), &retLen)) {
        info.uiAccess = (uiAccess != 0);
    }

    BYTE ilBuf[256]{};
    if (GetTokenInformation(hToken, TokenIntegrityLevel, ilBuf, sizeof(ilBuf), &retLen)) {
        auto* til = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(ilBuf);
        if (til && til->Label.Sid) {
            UCHAR subAuthCount = *GetSidSubAuthorityCount(til->Label.Sid);
            if (subAuthCount > 0) {
                info.integrityRid = *GetSidSubAuthority(til->Label.Sid, subAuthCount - 1);
            }
        }
    }

    CloseHandle(hToken);
    return info;
}

bool EqualsIgnoreCase(const wchar_t* a, const wchar_t* b) {
    return _wcsicmp(a, b) == 0;
}

// Windows 10/11 Z-Order Band IDs (returned by user32!GetWindowBand)
constexpr DWORD kZbidDefault                = 0;
constexpr DWORD kZbidDesktop                = 1;
constexpr DWORD kZbidUIAccess               = 2;
constexpr DWORD kZbidImmersiveBackground    = 12;
constexpr DWORD kZbidGenuineWindows         = 14;
constexpr DWORD kZbidImmersiveRestricted    = 15;
constexpr DWORD kZbidLock                   = 17;
constexpr DWORD kZbidAboveLockUX            = 18;

// Returns true when `targetBand` sits strictly above `selfBand` in Windows' visual Z-band hierarchy.
bool IsBandAboveSelf(DWORD targetBand, DWORD selfBand) {
    if (targetBand == kZbidDefault || targetBand == selfBand) return false;
    if (targetBand == kZbidImmersiveBackground) return false; // sits below standard desktop

    if (selfBand == kZbidDesktop || selfBand == kZbidDefault) {
        // Every non-desktop, non-background band (UIAccess, Immersive Notification / OpenWith,
        // Shell Flyouts, System Tools, Lock, etc.) renders strictly above ZBID_DESKTOP.
        return true;
    }

    if (selfBand == kZbidUIAccess) {
        // ZBID_UIACCESS (2) sits at the top of the user-desktop band hierarchy, strictly above
        // ZBID_SYSTEM_TOOLS (16), ZBID_IMMERSIVE_SEARCH (13), and ZBID_ABOVELOCK_UX (18).
        // Only ZBID_LOCK (17) and explicit security processes sit above it; any unexpected
        // higher band is still caught by the ground-truth GW_HWNDPREV DWM Z-order walk.
        return targetBand == kZbidLock;
    }

    return targetBand > selfBand;
}

bool IsSecuritySystemProcessName(const wchar_t* exeName) {
    static const wchar_t* kSecProcs[] = {
        L"LockApp.exe",
        L"CredentialUIBroker.exe",
        L"ConsentUI.exe",
        L"SmartScreen.exe",
        L"UserAccountBroker.exe",
        L"ScreenClippingHost.exe"
    };
    for (const wchar_t* k : kSecProcs) {
        if (EqualsIgnoreCase(exeName, k)) return true;
    }
    return false;
}

// Inspects whether an HCURSOR is a 32x32 monochrome all-transparent clone of one of our
// CreateTransparentCursorSlots() cursors (slot 0 sentinel hotspot (17, 19), slots 1..15 (i, 0), AND=0xFF, XOR=0x00).
bool ProbeTransparentSlotClone(HCURSOR hCur, size_t slotCount, size_t& outSlotIdx) {
    if (!hCur) return false;
    ICONINFO ii{};
    if (!GetIconInfo(hCur, &ii)) return false;

    bool matched = false;
    size_t candidateIdx = slotCount;
    if (ii.xHotspot == 17 && ii.yHotspot == 19) {
        candidateIdx = 0;
    } else if (ii.yHotspot == 0 && ii.xHotspot > 0 && ii.xHotspot < slotCount) {
        candidateIdx = static_cast<size_t>(ii.xHotspot);
    }

    if (!ii.fIcon && ii.hbmColor == nullptr && ii.hbmMask != nullptr && candidateIdx < slotCount) {
        BITMAP bm{};
        if (GetObjectW(ii.hbmMask, sizeof(bm), &bm) == sizeof(bm) &&
            bm.bmWidth == 32 && bm.bmHeight == 64 && bm.bmBitsPixel == 1) {
            BYTE bits[256]{};
            if (GetBitmapBits(ii.hbmMask, sizeof(bits), bits) == sizeof(bits)) {
                bool allTransparent = true;
                for (int i = 0; i < 128; ++i) {
                    if (bits[i] != 0xFF || bits[i + 128] != 0x00) {
                        allTransparent = false;
                        break;
                    }
                }
                if (allTransparent) {
                    outSlotIdx = candidateIdx;
                    matched = true;
                }
            }
        }
    }

    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    return matched;
}

// Chromium's window class is shared with Electron games. Only exempt browser
// executables, even for popup video windows that have no browser chrome.
bool IsBrowserProcessName(const wchar_t* name) {
    static constexpr const wchar_t* browsers[] = {
        L"chrome.exe", L"msedge.exe", L"firefox.exe", L"brave.exe", L"chromium.exe",
        L"vivaldi.exe", L"opera.exe", L"arc.exe", L"zen.exe", L"waterfox.exe",
        L"360se.exe", L"360chrome.exe", L"360chromex.exe", L"qqbrowser.exe",
        L"sogouexplorer.exe", L"maxthon.exe", L"floorp.exe"
    };
    for (const auto* browser : browsers) {
        if (EqualsIgnoreCase(name, browser)) return true;
    }
    return false;
}

bool IsCollapsedAutoHideTaskbarStrip(HWND hwnd) {
    wchar_t cls[64]{};
    if (GetClassNameW(hwnd, cls, 64) <= 0) return false;
    if (!EqualsIgnoreCase(cls, L"Shell_TrayWnd") && !EqualsIgnoreCase(cls, L"Shell_SecondaryTrayWnd")) {
        return false;
    }
    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) return false;
    return (rc.right - rc.left <= 4) || (rc.bottom - rc.top <= 4);
}

bool IsTaskbarThumbnail(HWND hwnd) {
    wchar_t cls[64]{};
    return GetClassNameW(hwnd, cls, 64) > 0 && EqualsIgnoreCase(cls, L"TaskListThumbnailWnd");
}

bool IsNonOccludingTooltip(HWND hwnd) {
    wchar_t cls[64]{};
    if (GetClassNameW(hwnd, cls, 64) <= 0) return false;
    return EqualsIgnoreCase(cls, L"tooltips_class32") ||
           EqualsIgnoreCase(cls, L"SysShadow") ||
           EqualsIgnoreCase(cls, L"SysDragImage");
}

// Some screenshot / media apps hide the pointer with SetCursor(blank) instead of
// ShowCursor(FALSE), so GetCursorInfo still reports CURSOR_SHOWING with a non-null
// HCURSOR. Inspect the bitmap: a fully transparent cursor has no visible ink and
// no inverting AND mask, and must make our overlay suspend like a hidden cursor.
bool IsBlankCursor(HCURSOR hCur) {
    if (!hCur) return false;
    ICONINFO ii{};
    if (!GetIconInfo(hCur, &ii)) return false;

    bool blank = false;
    if (ii.hbmColor) {
        BITMAP bm{};
        if (GetObjectW(ii.hbmColor, sizeof(bm), &bm) == sizeof(bm) &&
            bm.bmBitsPixel == 32 && bm.bmWidth > 0 && bm.bmHeight > 0) {
            const size_t count = static_cast<size_t>(bm.bmWidth) * static_cast<size_t>(bm.bmHeight);
            std::vector<DWORD> bits(count);
            if (GetBitmapBits(ii.hbmColor, static_cast<LONG>(count * sizeof(DWORD)), bits.data()) ==
                static_cast<LONG>(count * sizeof(DWORD))) {
                // Require BOTH alpha == 0 and RGB == 0 so legacy 32bpp RGB+mask cursors
                // (whose alpha channel is zero while RGB holds visible ink) are never hidden.
                blank = true;
                for (DWORD px : bits) {
                    if (px != 0u) { blank = false; break; }
                }
            }
        }
    } else if (ii.hbmMask) {
        BITMAP bm{};
        if (GetObjectW(ii.hbmMask, sizeof(bm), &bm) == sizeof(bm) &&
            bm.bmWidth > 0 && bm.bmHeight >= 2 && (bm.bmHeight % 2) == 0 && bm.bmWidthBytes > 0) {
            // Monochrome cursor hbmMask stores AND plane (top half) + XOR plane (bottom half);
            // GetBitmapBits uses WORD-aligned row stride bm.bmWidthBytes.
            const size_t halfH = static_cast<size_t>(bm.bmHeight / 2);
            const size_t stride = static_cast<size_t>(bm.bmWidthBytes);
            const size_t planeBytes = stride * halfH;
            std::vector<BYTE> bits(planeBytes * 2u);
            if (GetBitmapBits(ii.hbmMask, static_cast<LONG>(bits.size()), bits.data()) ==
                static_cast<LONG>(bits.size())) {
                blank = true;
                const int fullBytes = bm.bmWidth / 8;
                const int remBits = bm.bmWidth % 8;
                const BYTE tailMask = remBits ? static_cast<BYTE>(0xFFu << (8 - remBits)) : 0u;
                for (size_t y = 0; y < halfH && blank; ++y) {
                    const BYTE* andRow = bits.data() + y * stride;
                    const BYTE* xorRow = bits.data() + planeBytes + y * stride;
                    for (int bx = 0; bx < fullBytes; ++bx) {
                        if (andRow[bx] != 0xFFu || xorRow[bx] != 0u) { blank = false; break; }
                    }
                    if (blank && remBits) {
                        if ((andRow[fullBytes] & tailMask) != tailMask || (xorRow[fullBytes] & tailMask) != 0u) {
                            blank = false;
                        }
                    }
                }
            }
        }
    }

    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    return blank;
}

bool QueryProcessBaseName(HWND hwnd, std::wstring& outName) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0) return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    wchar_t path[1024]{};
    DWORD length = static_cast<DWORD>(std::size(path));
    const BOOL found = QueryFullProcessImageNameW(process, 0, path, &length);
    CloseHandle(process);
    if (!found || length == 0) return false;
    const wchar_t* slash = wcsrchr(path, L'\\');
    outName = slash ? (slash + 1) : path;
    return !outName.empty();
}

} // namespace

CursorGuard::CursorGuard() = default;

CursorGuard::~CursorGuard() {
    Shutdown();
}

bool CursorGuard::IsCurrentProcessUIAccess() {
    return QueryTokenPrivileges(GetCurrentProcess()).uiAccess;
}

bool CursorGuard::CreateTransparentCursorSlots() {
    // Give each slot its own unique transparent 32x32 cursor object so Windows maintains
    // a distinct shared HCURSOR handle per slot, enabling exact 1:1 shape identification!
    BYTE andMask[128];
    BYTE xorMask[128];
    std::memset(andMask, 0xFF, sizeof(andMask));
    std::memset(xorMask, 0x00, sizeof(xorMask));

    for (size_t i = 0; i < kSlotCount; ++i) {
        // Use a non-zero sentinel hotspot (17, 19) for slot 0 (standard Arrow hotspot is (0, 0))
        // so in-place SPI_SETCURSORS resets are reliably detected even when HCURSOR handle value is reused.
        const int hotX = (i == 0) ? 17 : static_cast<int>(i);
        const int hotY = (i == 0) ? 19 : 0;
        transparentCursors_[i] = CreateCursor(
            GetModuleHandleW(nullptr),
            hotX, hotY,
            32, 32,
            andMask, xorMask);
        if (!transparentCursors_[i]) return false;
    }
    return true;
}

bool CursorGuard::Initialize() {
    if (initialized_) return true;

    // Start from clean Windows cursors so we capture genuine native originals
    EmergencyRestoreSystemCursors();

    auto selfPriv = QueryTokenPrivileges(GetCurrentProcess());
    selfElevated_ = selfPriv.elevated;
    selfUIAccess_ = selfPriv.uiAccess;
    selfOverlayBand_ = selfUIAccess_ ? kZbidUIAccess : kZbidDesktop;
    selfBandQueried_ = false;
    cachedParsecHwnd_ = nullptr;
    lastRemoteCheckMs_ = 0;
    cachedRemoteActive_ = false;

    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        getWindowBand_ = reinterpret_cast<GetWindowBandFn>(GetProcAddress(hUser32, "GetWindowBand"));
    }

    slotActive_.fill(false);
    slotModified_.fill(false);
    slotMode_ = HardwareSlotMode::Native;
    for (size_t i = 0; i < kSlotCount; ++i) {
        HCURSOR shared = LoadCursorW(nullptr, kSlots[i].idcId);
        sharedHandles_[i] = shared;
        if (shared) {
            HCURSOR copy = static_cast<HCURSOR>(CopyIcon(shared));
            if (copy) {
                savedCursors_[i] = copy;
                slotActive_[i] = true;
            }
        }
    }

    if (!CreateTransparentCursorSlots()) {
        return false;
    }
    initialized_ = true;
    return true;
}

void CursorGuard::Shutdown() {
    slotMode_ = HardwareSlotMode::Native;
    selfBandQueried_ = false;
    lastRestoreAttemptMs_ = 0;
    cachedParsecHwnd_ = nullptr;
    lastRemoteCheckMs_ = 0;
    cachedRemoteActive_ = false;
    EmergencyRestoreSystemCursors();
    if (magInitialized_) {
        if (magOwnedLocally_) {
            MagUninitialize();
        }
        magInitialized_ = false;
        magOwnedLocally_ = false;
        grabOverride.ResetIfCanRelease();
    }
    grabCacheUntil_ = retryMagAfter_ = 0;

    for (size_t i = 0; i < kSlotCount; ++i) {
        if (transparentCursors_[i]) {
            DestroyCursor(transparentCursors_[i]);
            transparentCursors_[i] = nullptr;
        }
        if (customHardwareCursors_[i]) {
            DestroyCursor(customHardwareCursors_[i]);
            customHardwareCursors_[i] = nullptr;
        }
        if (savedCursors_[i]) {
            DestroyCursor(savedCursors_[i]);
            savedCursors_[i] = nullptr;
        }
        sharedHandles_[i] = nullptr;
    }
    hasCustomHardwareCursors_ = false;
    slotActive_.fill(false);
    slotModified_.fill(false);
    initialized_ = false;
}

void CursorGuard::EmergencyRestoreSystemCursors() {
    RestoreGrabCursor();
    SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0);
}

void CursorGuard::ForceRestoreNativeSlots() {
    ApplySlotMode(HardwareSlotMode::Native, true);
}

void CursorGuard::SetCustomHardwareCursors(
    const std::array<HCURSOR, kSlotCount>& cursors,
    const std::array<POINT, kSlotCount>& hotspots) {
    // Reject partial/invalid sets so existing valid hardware cursors are never overwritten with nulls
    for (size_t i = 0; i < kSlotCount; ++i) {
        if (!cursors[i]) {
            for (HCURSOR h : cursors) {
                if (h) DestroyCursor(h);
            }
            return;
        }
    }

    for (size_t i = 0; i < kSlotCount; ++i) {
        if (customHardwareCursors_[i]) {
            DestroyCursor(customHardwareCursors_[i]);
        }
        customHardwareCursors_[i] = cursors[i];
    }
    customSlot0Hotspot_ = hotspots[0];
    hasCustomHardwareCursors_ = true;

    // If CustomHardware is currently active, immediately push the refreshed 16 cursor slots
    if (initialized_ && slotMode_ == HardwareSlotMode::CustomHardware) {
        ApplySlotMode(HardwareSlotMode::CustomHardware, true);
    }
}

bool CursorGuard::IsRemoteSessionActive(ULONGLONG nowMs) {
    if (GetSystemMetrics(SM_REMOTESESSION) != 0 || GetSystemMetrics(SM_REMOTECONTROL) != 0) {
        cachedRemoteActive_ = true;
        return true;
    }

    // O(1) fast path: verify cached Parsec window handle + class prefix (prevents HWND reuse spoofing)
    if (cachedParsecHwnd_) {
        if (IsWindow(cachedParsecHwnd_)) {
            wchar_t cls[48]{};
            int len = GetClassNameW(cachedParsecHwnd_, cls, 48);
            if (len >= 18 && wcsncmp(cls, L"ParsecMinFrameRate", 18) == 0) {
                cachedRemoteActive_ = true;
                return true;
            }
        }
        // Cached Parsec HWND vanished or was recycled: immediately rescan once so window recreation
        // never falsely drops out of remote hardware cursor mode.
        cachedParsecHwnd_ = nullptr;
        lastRemoteCheckMs_ = 0;
    }

    if (lastRemoteCheckMs_ != 0 && (nowMs - lastRemoteCheckMs_ < 2500)) {
        return cachedRemoteActive_;
    }
    lastRemoteCheckMs_ = nowMs;

    HWND foundParsec = nullptr;
    EnumWindows([](HWND hwnd, LPARAM lParam) -> BOOL {
        wchar_t cls[48]{};
        int len = GetClassNameW(hwnd, cls, 48);
        if (len >= 18 && wcsncmp(cls, L"ParsecMinFrameRate", 18) == 0) {
            *reinterpret_cast<HWND*>(lParam) = hwnd;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&foundParsec));

    cachedParsecHwnd_ = foundParsec;
    cachedRemoteActive_ = (foundParsec != nullptr);
    return cachedRemoteActive_;
}

void CursorGuard::ApplySlotMode(HardwareSlotMode targetMode, bool forceReinstall) {
    if (targetMode != HardwareSlotMode::Transparent) {
        RestoreGrabCursor();
    }
    if (!initialized_) return;

    if (targetMode == HardwareSlotMode::CustomHardware && !hasCustomHardwareCursors_) {
        targetMode = HardwareSlotMode::Native;
    }

    constexpr size_t hand = static_cast<size_t>(CursorShape::Hand);
    bool repairHand = false;
    // Self-heal if Windows or another app externally called SPI_SETCURSORS while we armed non-native slots.
    // Verify both shared handle identity and slot 0's non-zero sentinel hotspot every 120ms so shell
    // flyouts or grouped taskbar popups that drop cached HCURSOR overrides recover immediately.
    if (!forceReinstall && targetMode != HardwareSlotMode::Native &&
        slotMode_ == targetMode && slotModified_[0]) {
        HCURSOR curArrow = LoadCursorW(nullptr, kSlots[0].idcId);
        bool resetDetected = (curArrow && curArrow != sharedHandles_[0]);
        const ULONGLONG nowMs = GetTickCount64();
        if (!resetDetected && curArrow && (nowMs - lastSlotVerifyMs_ >= 120)) {
            lastSlotVerifyMs_ = nowMs;
            ICONINFO ii{};
            if (GetIconInfo(curArrow, &ii)) {
                if (ii.hbmMask) DeleteObject(ii.hbmMask);
                if (ii.hbmColor) DeleteObject(ii.hbmColor);
                const DWORD expectX = (targetMode == HardwareSlotMode::CustomHardware)
                    ? static_cast<DWORD>(customSlot0Hotspot_.x)
                    : 17u;
                const DWORD expectY = (targetMode == HardwareSlotMode::CustomHardware)
                    ? static_cast<DWORD>(customSlot0Hotspot_.y)
                    : 19u;
                if (ii.xHotspot != expectX || ii.yHotspot != expectY) {
                    resetDetected = true;
                }
            }
            // OCR_HAND can be restored independently, even in place. Check its
            // actual mask rather than assuming a healthy arrow covers all slots.
            if (!resetDetected && targetMode == HardwareSlotMode::Transparent && slotActive_[hand]) {
                HCURSOR current = LoadCursorW(nullptr, kSlots[hand].idcId);
                repairHand = current && (!slotModified_[hand] || current != sharedHandles_[hand] ||
                                         !IsBlankCursor(current));
            }
        }
        if (resetDetected) {
            slotModified_.fill(false);
            slotMode_ = HardwareSlotMode::Native;
            lastSlotVerifyMs_ = nowMs;
        }
    }

    if (!forceReinstall && !repairHand && slotMode_ == targetMode) return;

    if (targetMode == HardwareSlotMode::Transparent || targetMode == HardwareSlotMode::CustomHardware) {
        // RAII guard: keep Win11 CURSOR_CREATION_SCALING_NONE active around CopyIcon in CustomHardware
        // mode so copied system cursor handles never inherit thread-default DPI scaling.
        struct ScopedCursorCreationScalingNone {
            using Fn = UINT(WINAPI*)(UINT);
            Fn fn = nullptr;
            UINT prev = 0;
            explicit ScopedCursorCreationScalingNone(bool active) {
                if (!active) return;
                static const Fn cachedFn = []() -> Fn {
                    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
                    return hUser32
                        ? reinterpret_cast<Fn>(GetProcAddress(hUser32, "SetThreadCursorCreationScaling"))
                        : nullptr;
                }();
                fn = cachedFn;
                if (fn) prev = fn(1u /* CURSOR_CREATION_SCALING_NONE */);
            }
            ~ScopedCursorCreationScalingNone() {
                if (fn && prev != 0) fn(prev);
            }
        } scalingGuard(targetMode == HardwareSlotMode::CustomHardware);

        const auto& srcArray = (targetMode == HardwareSlotMode::CustomHardware)
            ? customHardwareCursors_
            : transparentCursors_;
        const bool modeChanging = (slotMode_ != targetMode) || forceReinstall;
        bool anyApplied = false;
        for (size_t i = 0; i < kSlotCount; ++i) {
            if (!slotActive_[i] || !srcArray[i]) continue;
            if (modeChanging || !slotModified_[i] || (repairHand && i == hand)) {
                HCURSOR copy = static_cast<HCURSOR>(CopyIcon(srcArray[i]));
                if (copy) {
                    if (SetSystemCursor(copy, kSlots[i].ocrId)) {
                        slotModified_[i] = true;
                    } else {
                        DestroyCursor(copy);
                    }
                }
            }
            if (slotModified_[i]) {
                sharedHandles_[i] = LoadCursorW(nullptr, kSlots[i].idcId);
                anyApplied = true;
            }
        }
        slotMode_ = anyApplied ? targetMode : HardwareSlotMode::Native;
        if (anyApplied) {
            lastRestoreAttemptMs_ = 0;
            lastSlotVerifyMs_ = GetTickCount64();
        }
    } else {
        // Restore Native Windows system cursors.
        // Prefer SPI_SETCURSORS first so Windows 10/11 Ease of Access enlarged/colored vector pointers
        // reload cleanly at full resolution instead of falling back to flattened 32x32 CopyIcon bitmaps!
        ULONGLONG nowMs = GetTickCount64();
        if (lastRestoreAttemptMs_ != 0 && (nowMs - lastRestoreAttemptMs_ < 40)) {
            return;
        }
        lastRestoreAttemptMs_ = nowMs;

        bool anyModified = false;
        for (size_t i = 0; i < kSlotCount; ++i) {
            if (slotModified_[i]) { anyModified = true; break; }
        }

        bool anyStillModified = false;
        if (anyModified) {
            if (SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0) != FALSE) {
                slotModified_.fill(false);
            } else {
                for (size_t i = 0; i < kSlotCount; ++i) {
                    if (!slotModified_[i]) continue;
                    bool slotRestored = false;
                    if (savedCursors_[i]) {
                        HCURSOR copy = static_cast<HCURSOR>(CopyIcon(savedCursors_[i]));
                        if (copy) {
                            if (SetSystemCursor(copy, kSlots[i].ocrId)) {
                                slotRestored = true;
                            } else {
                                DestroyCursor(copy);
                            }
                        }
                    }
                    if (slotRestored) {
                        slotModified_[i] = false;
                    } else {
                        anyStillModified = true;
                    }
                }
            }
            for (size_t i = 0; i < kSlotCount; ++i) {
                if (slotActive_[i]) {
                    sharedHandles_[i] = LoadCursorW(nullptr, kSlots[i].idcId);
                }
            }
        }

        if (!anyStillModified) {
            slotMode_ = HardwareSlotMode::Native;
            lastRestoreAttemptMs_ = 0;
        }
    }
}

bool CursorGuard::MatchTransparentSlotClone(HCURSOR hCur, ULONGLONG now, CursorShape& outShape) {
    if (!hCur) return false;
    if (hCur != blankCheckCursor_ || now >= blankCheckUntil_) {
        blankCheckCursor_ = hCur;
        blankCheckUntil_ = now + 1000;
        size_t slotIdx = 0;
        if (ProbeTransparentSlotClone(hCur, kSlotCount, slotIdx)) {
            cachedBlankSlot_ = kSlots[slotIdx].shape;
        } else {
            cachedBlankSlot_ = CursorShape::Count;
        }
    }
    if (cachedBlankSlot_ == CursorShape::Count) return false;
    outShape = cachedBlankSlot_;
    return true;
}

bool CursorGuard::TryAppCursor(HCURSOR cursor, ULONGLONG now, CursorShape& shape) {
    if (!cursor || !initialized_ || now < retryMagAfter_) return false;
    // Cache misses as well as hits, but expire them in case Windows reuses handles.
    if (cursor != grabCursor_ || now >= grabCacheUntil_) {
        grabCursor_ = cursor;
        grabCacheUntil_ = now + 1000;
        cachedGrab_ = MatchGrabCursor(cursor);
        if (cachedGrab_ == CursorShape::Count) {
            cachedGrab_ = MatchPanCursor(cursor);
        }
    }
    if (cachedGrab_ == CursorShape::Count) return false;

    // An application-owned HCURSOR cannot be hidden via SetSystemCursor. This
    // temporary override leaves GetCursorInfo intact for the next frame.
    const bool overrideOwned = grabOverride.HideIfNeeded([&]() {
        if (!magInitialized_) {
            if (magInitProvider_) {
                magInitialized_ = magInitProvider_();
                magOwnedLocally_ = false;
            } else {
                magInitialized_ = (MagInitialize() != FALSE);
                magOwnedLocally_ = magInitialized_;
            }
        }
        if (!magInitialized_ || !MagShowSystemCursor(FALSE)) {
            retryMagAfter_ = now + 2000;
            return false;
        }
        return true;
    });
    if (!overrideOwned) return false;
    shape = cachedGrab_;
    // Some applications keep the open hand set for the entire drag.
    const int primary = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
    if (shape == CursorShape::Grab && (GetAsyncKeyState(primary) & 0x8000)) {
        shape = CursorShape::Grabbing;
    }
    return true;
}

bool CursorGuard::DetectShapeFromHandle(HCURSOR hCur, CursorShape& outShape) const {
    if (!hCur) return false;
    for (size_t i = 0; i < kSlotCount; ++i) {
        if (!slotModified_[i]) continue;
        if ((sharedHandles_[i] && hCur == sharedHandles_[i]) ||
            hCur == LoadCursorW(nullptr, kSlots[i].idcId)) {
            outShape = kSlots[i].shape;
            return true;
        }
    }
    return false;
}

bool CursorGuard::IsFullscreenAppActive(HWND fg) const {
    // Pure local Win32 check (zero Explorer/Shell RPC like SHQueryUserNotificationState,
    // which can block when installers refresh Shell icons or Explorer is busy).
    if (!fg || !IsWindowVisible(fg) || IsIconic(fg)) return false;

    wchar_t cls[64]{};
    GetClassNameW(fg, cls, 64);
    if (IsShellUiWindowClass(cls)) {
        return false;
    }

    LONG_PTR style = GetWindowLongPtrW(fg, GWL_STYLE);
    if ((style & WS_CAPTION) != 0) {
        return false;
    }

    // Maximized desktop apps with custom titlebars (e.g. Electron / Codex / WinUI) often strip
    // WS_CAPTION while keeping WS_THICKFRAME / WS_MAXIMIZEBOX and using SW_MAXIMIZE.
    // True exclusive or borderless fullscreen games never use maximized resizable desktop frames.
    const bool zoomed = (IsZoomed(fg) != FALSE);
    if (zoomed && ((style & WS_THICKFRAME) != 0 || (style & WS_MAXIMIZEBOX) != 0)) {
        return false;
    }

    RECT wr{};
    if (FAILED(DwmGetWindowAttribute(fg, DWMWA_EXTENDED_FRAME_BOUNDS, &wr, sizeof(wr)))) {
        if (!GetWindowRect(fg, &wr)) return false;
    }
    HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return false;

    // If a non-auto-hide taskbar exists and this zoomed window stays inside the work area, it is maximized, not fullscreen.
    const bool hasTaskbarMargin =
        (mi.rcWork.left != mi.rcMonitor.left) ||
        (mi.rcWork.top != mi.rcMonitor.top) ||
        (mi.rcWork.right != mi.rcMonitor.right) ||
        (mi.rcWork.bottom != mi.rcMonitor.bottom);
    if (zoomed && hasTaskbarMargin &&
        wr.left >= mi.rcWork.left - 2 &&
        wr.top >= mi.rcWork.top - 2 &&
        wr.right <= mi.rcWork.right + 2 &&
        wr.bottom <= mi.rcWork.bottom + 2) {
        return false;
    }

    if (wr.left <= mi.rcMonitor.left + 1 &&
        wr.top <= mi.rcMonitor.top + 1 &&
        wr.right >= mi.rcMonitor.right - 1 &&
        wr.bottom >= mi.rcMonitor.bottom - 1) {
        if (IsWindowCloaked(fg)) return false;
        std::wstring baseName;
        if (!QueryProcessBaseName(fg, baseName)) return true;
        if (IsBrowserProcessName(baseName.c_str())) return false;
        if (IsShellHostProcessName(baseName)) return false;
        if (IsDesktopPetProcessName(baseName)) return false;
        // Fullscreen video players (PotPlayer / VLC / mpv / MPC-HC / Bilibili / Windows Media Player)
        // are media viewers, not 3D games — do not trigger "pause in fullscreen games".
        static const wchar_t* kMediaPlayers[] = {
            L"PotPlayerMini64.exe", L"PotPlayerMini.exe", L"PotPlayer64.exe", L"PotPlayer.exe",
            L"mpv.exe", L"vlc.exe",
            L"mpc-hc64.exe", L"mpc-hc.exe", L"mpc-be64.exe", L"mpc-be.exe",
            L"Bilibili.exe", L"kodi.exe", L"Video.UI.exe",
            L"Microsoft.Media.Player.exe", L"MediaPlayer.exe"
        };
        for (const wchar_t* mp : kMediaPlayers) {
            if (_wcsicmp(baseName.c_str(), mp) == 0) return false;
        }
        // Desktop organizer hosts (e.g. Coodesker) are desktop layers, never fullscreen games.
        if (_wcsicmp(baseName.c_str(), L"Coodesker.exe") == 0 ||
            _wcsicmp(baseName.c_str(), L"Coodesker64.exe") == 0) {
            return false;
        }
        return true;
    }
    return false;
}

bool CursorGuard::IsDisabledProcessForeground(
    HWND fg,
    const std::vector<std::string>& disabledProcesses) const {
    if (disabledProcesses.empty() || !fg || !IsWindowVisible(fg) || IsIconic(fg)) {
        return false;
    }
    std::wstring baseName;
    if (!QueryProcessBaseName(fg, baseName)) return false;

    std::wstring baseNoExt = baseName;
    if (baseNoExt.size() > 4 && _wcsicmp(baseNoExt.c_str() + baseNoExt.size() - 4, L".exe") == 0) {
        baseNoExt.resize(baseNoExt.size() - 4);
    }
    for (const auto& entry : disabledProcesses) {
        if (entry.empty()) continue;
        int wlen = MultiByteToWideChar(CP_UTF8, 0, entry.c_str(), -1, nullptr, 0);
        if (wlen <= 1) continue;
        std::wstring target(static_cast<size_t>(wlen - 1), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, entry.c_str(), -1, target.data(), wlen);
        if (_wcsicmp(baseName.c_str(), target.c_str()) == 0 ||
            _wcsicmp(baseNoExt.c_str(), target.c_str()) == 0) {
            return true;
        }
    }
    return false;
}

// Returns true ONLY when Windows strictly forbids our overlay from sitting above this window:
//  - Strictly higher Z-Order Band (authoritative user32!GetWindowBand)
//  - Security/Lock/UAC dialog process
//  - Elevated/UIAccess topmost process when FluidCursor itself lacks matching privilege
// NOTE: Does NOT blindly blacklist same-band ZBID_DESKTOP windows like Shell_TrayWnd (Win11 Taskbar),
// ApplicationFrameWindow (Win11 Settings/Store/Terminal), or TopLevelWindowForOverflowXamlIsland!
bool CursorGuard::IsStrictlyUnliftableWindow(
    HWND hitHwnd, HWND rootHwnd, DWORD selfBand, bool* outShellBandAbove) const {
    if (outShellBandAbove) *outShellBandAbove = false;
    HWND bandTarget = rootHwnd ? rootHwnd : hitHwnd;
    if (!bandTarget) return false;

    // Distinguish strictly higher-band shell UI (Alt+Tab / Task View / Start)
    // from security / lock / elevated surfaces. Only shell UI may receive the
    // custom hardware cursor fallback.
    auto shellSurfaceAbove = [&](HWND hwnd) {
        if (!outShellBandAbove) return;
        wchar_t cls[64]{};
        std::wstring exe;
        *outShellBandAbove = *outShellBandAbove ||
            (GetClassNameW(hwnd, cls, 64) > 0 && IsShellUiWindowClass(cls)) ||
            (QueryProcessBaseName(hwnd, exe) && IsShellHostProcessName(exe));
    };

    // 1. Authoritative kernel Z-Order Band comparison
    bool bandVerifiedSafe = false;
    if (getWindowBand_) {
        DWORD targetBand = 0;
        if (getWindowBand_(bandTarget, &targetBand)) {
            if (IsBandAboveSelf(targetBand, selfBand)) {
                shellSurfaceAbove(bandTarget);
                return true;
            }
            bandVerifiedSafe = true;
        }
        if (hitHwnd && hitHwnd != bandTarget) {
            DWORD hitBand = 0;
            if (getWindowBand_(hitHwnd, &hitBand) && IsBandAboveSelf(hitBand, selfBand)) {
                shellSurfaceAbove(hitHwnd);
                return true;
            }
        }
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(bandTarget, &pid);
    if (pid == 0 || pid == GetCurrentProcessId()) {
        return false;
    }

    // Check topmost style BEFORE OpenProcess: a non-topmost elevated window (e.g. Coodesker
    // desktop fences or elevated desktop tools) sits strictly below our WS_EX_TOPMOST overlay!
    LONG_PTR exStyle = GetWindowLongPtrW(bandTarget, GWL_EXSTYLE);
    bool targetIsTopmost = (exStyle & WS_EX_TOPMOST) != 0;

    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) {
        if (!targetIsTopmost) return false;
        // When UIAccess is active and GetWindowBand already verified targetBand <= ZBID_UIACCESS
        // (e.g. Win11 SearchHost / AppContainer / WeChat IME), let the live GW_HWNDPREV lift decide.
        if (selfUIAccess_ && bandVerifiedSafe) return false;
        return (GetLastError() == ERROR_ACCESS_DENIED);
    }

    bool unliftable = false;
    auto priv = QueryTokenPrivileges(hProc);

    if (targetIsTopmost &&
        ((!selfElevated_ && !selfUIAccess_ && priv.elevated) ||
         (!selfUIAccess_ && priv.uiAccess) ||
         (!selfElevated_ && !selfUIAccess_ && priv.integrityRid >= SECURITY_MANDATORY_HIGH_RID))) {
        unliftable = true;
    }

    if (!unliftable) {
        wchar_t pathBuf[MAX_PATH]{};
        DWORD pathLen = MAX_PATH;
        if (QueryFullProcessImageNameW(hProc, 0, pathBuf, &pathLen) && pathLen > 0) {
            const wchar_t* slash = wcsrchr(pathBuf, L'\\');
            const wchar_t* exeName = slash ? (slash + 1) : pathBuf;
            if (IsSecuritySystemProcessName(exeName)) {
                unliftable = true;
            }
        }
    }

    CloseHandle(hProc);
    return unliftable;
}

bool CursorGuard::IsPointOccludedAboveOverlays(
    POINT pt,
    const std::vector<HWND>& overlayWindows,
    bool& outRequestTopmost,
    bool& outHardOccluded,
    bool& outShellBandOccluded) {

    outRequestTopmost = false;
    outHardOccluded = false;
    outShellBandOccluded = false;

    if (!selfBandQueried_ && !overlayWindows.empty() && getWindowBand_) {
        DWORD queried = 0;
        if (getWindowBand_(overlayWindows[0], &queried) && queried != kZbidDefault) {
            selfOverlayBand_ = queried;
            selfBandQueried_ = true;
        }
    }

    // Fast path: check window directly under cursor for hung-app safety or strictly higher OS band
    HWND hit = WindowFromPoint(pt);
    if (hit) {
        HWND hitRoot = GetAncestor(hit, GA_ROOT);
        if (!hitRoot) hitRoot = hit;
        if (!IsOwnOverlay(hitRoot, overlayWindows)) {
            if (IsHungAppWindow(hitRoot)) {
                return true;
            }
            if (hitRoot != cachedHitRoot_) {
                cachedHitRoot_ = hitRoot;
                cachedHitUnliftable_ = IsStrictlyUnliftableWindow(
                    hit, hitRoot, selfOverlayBand_, &cachedHitShellBand_);
                lastZOrderPollMs_ = 0; // re-verify live Z-order immediately on top-level window transition
            }
            if (cachedHitUnliftable_) {
                outHardOccluded = true;
                outShellBandOccluded = cachedHitShellBand_;
                return true;
            }
        }
    }

    const ULONGLONG nowMs = GetTickCount64();
    if (nowMs - lastZOrderPollMs_ < 64) {
        outShellBandOccluded = cachedZOrderShellBand_;
        return cachedZOrderOccluded_;
    }
    lastZOrderPollMs_ = nowMs;
    cachedZOrderOccluded_ = false;
    cachedZOrderShellBand_ = false;

    if (overlayWindows.empty()) return false;

    HWND targetOverlay = nullptr;
    for (HWND o : overlayWindows) {
        RECT r{};
        if (GetWindowRect(o, &r) && PtInRect(&r, pt)) {
            targetOverlay = o;
            break;
        }
    }
    // Account for the intentional 1px anti-MPO / auto-hide taskbar edge inset so touching the
    // outermost screen pixel does not flash back to the native cursor.
    if (!targetOverlay) {
        for (HWND o : overlayWindows) {
            RECT r{};
            if (GetWindowRect(o, &r)) {
                if (pt.x >= r.left - 2 && pt.x <= r.right + 2 &&
                    pt.y >= r.top - 2 && pt.y <= r.bottom + 2) {
                    targetOverlay = o;
                    break;
                }
            }
        }
    }
    // Single movable UpdateLayeredWindow overlay: cursor may have jumped away from the previous frame's
    // dirty rect or the overlay may be in its 1x1 transparent blank state. As long as pt lies on a real
    // monitor and overlayWindows[0] is a valid visible window, use it as the DWM Z-order anchor.
    if (!targetOverlay && !overlayWindows.empty() &&
        IsWindow(overlayWindows[0]) &&
        MonitorFromPoint(pt, MONITOR_DEFAULTTONULL) != nullptr) {
        targetOverlay = overlayWindows[0];
    }
    // Never suppress the native cursor on an unattached monitor or a hidden overlay.
    if (!targetOverlay || !IsWindowVisible(targetOverlay) || IsIconic(targetOverlay) ||
        IsWindowCloaked(targetOverlay)) {
        cachedZOrderOccluded_ = true;
        return true;
    }

    // Ground-truth DWM compositor Z-order walk: ONLY yield if a visible, non-cloaked window
    // covering `pt` is ACTUALLY sitting above `targetOverlay` AND cannot be lifted over!
    int inspected = 0;
    for (HWND w = GetWindow(targetOverlay, GW_HWNDPREV);
         w != nullptr && inspected < 256;
         w = GetWindow(w, GW_HWNDPREV), ++inspected) {

        if (IsOwnOverlay(w, overlayWindows)) continue;
        if (!IsWindowVisible(w) || IsIconic(w)) continue;

        RECT wr{};
        if (!GetWindowRect(w, &wr)) continue;
        if (wr.right - wr.left <= 2 || wr.bottom - wr.top <= 2) continue;
        if (!PtInRect(&wr, pt)) continue;

        // A thumbnail may use a transparent layered host while Peek is animating.
        const bool thumbnail = IsTaskbarThumbnail(w);
        LONG_PTR exStyle = GetWindowLongPtrW(w, GWL_EXSTYLE);
        if (!thumbnail && (exStyle & WS_EX_TRANSPARENT) && (exStyle & WS_EX_LAYERED)) continue;

        if (IsWindowCloaked(w)) continue;

        // Never fight the 2px collapsed auto-hide taskbar trigger strip or transient hover tooltips
        if (IsCollapsedAutoHideTaskbarStrip(w) || IsNonOccludingTooltip(w)) {
            continue;
        }

        bool bandAboveShell = false;
        if (!IsStrictlyUnliftableWindow(w, w, selfOverlayBand_, &bandAboveShell)) {
            // Same-band topmost popup (clicked Taskbar, TaskListThumbnailWnd, SearchHost,
            // WeChat IME, Tray Overflow, Desktop / Explorer XAML & classic context menus):
            // lift our overlay synchronously above it!
            wchar_t popupCls[64]{};
            std::wstring popupExe;
            const bool isShellPopup =
                thumbnail ||
                (GetClassNameW(w, popupCls, 64) > 0 &&
                 (EqualsIgnoreCase(popupCls, L"#32768") ||
                  EqualsIgnoreCase(popupCls, L"TaskListOverlayWnd") ||
                  EqualsIgnoreCase(popupCls, L"Windows.UI.Core.CoreWindow") ||
                  EqualsIgnoreCase(popupCls, L"ControlCenterWindow") ||
                  EqualsIgnoreCase(popupCls, L"MultitaskingViewFrame") ||
                  EqualsIgnoreCase(popupCls, L"TaskSwitcherWnd") ||
                  EqualsIgnoreCase(popupCls, L"TaskSwitcherOverlayWnd") ||
                  EqualsIgnoreCase(popupCls, L"NotifyIconOverflowWindow") ||
                  EqualsIgnoreCase(popupCls, L"Xaml_WindowedPopupClass") ||
                  EqualsIgnoreCase(popupCls, L"XamlExplorerHostIslandWindow") ||
                  EqualsIgnoreCase(popupCls, L"TopLevelWindowForOverflowXamlIsland") ||
                  EqualsIgnoreCase(popupCls, L"PopupHost") ||
                  EqualsIgnoreCase(popupCls, L"Microsoft.UI.Content.PopupWindowSiteBridge") ||
                  EqualsIgnoreCase(popupCls, L"Windows.UI.Composition.DesktopWindowContentBridge") ||
                  EqualsIgnoreCase(popupCls, L"Shell_TrayWnd") ||
                  EqualsIgnoreCase(popupCls, L"Shell_SecondaryTrayWnd"))) ||
                (QueryProcessBaseName(w, popupExe) && IsShellHostProcessName(popupExe));
            const int maxLiftAttempts = (selfOverlayBand_ == kZbidUIAccess)
                ? (isShellPopup ? 12 : 4)
                : (isShellPopup ? 8 : 3);
            const ULONGLONG liftCooldownMs = (selfOverlayBand_ == kZbidUIAccess)
                ? (isShellPopup ? 30 : 80)
                : (isShellPopup ? 35 : 90);

            if (w != lastLiftAttemptHwnd_) {
                lastLiftAttemptHwnd_ = w;
                liftAttemptsForHwnd_ = 0;
                lastLiftAttemptMs_ = 0;
            }
            if (liftAttemptsForHwnd_ == 0 || (nowMs - lastLiftAttemptMs_ >= liftCooldownMs)) {
                ++liftAttemptsForHwnd_;
                lastLiftAttemptMs_ = nowMs;
                outRequestTopmost = true;
                lastZOrderPollMs_ = 0;
                if (liftAttemptsForHwnd_ <= maxLiftAttempts) {
                    return false;
                }
            }
            if (liftAttemptsForHwnd_ <= maxLiftAttempts && (nowMs - lastLiftAttemptMs_ < liftCooldownMs)) {
                return false;
            }
            // If an Explorer / Shell popup (e.g. Win11 Desktop right-click XAML context menu or
            // classic #32768 menu) still sits above our overlay after exhausting topmost lifts,
            // classify it as shell-band occlusion so FluidCursor keeps its custom hardware pointer
            // instead of reverting to the native Windows system arrow.
            if (isShellPopup) {
                bandAboveShell = true;
                outShellBandOccluded = true;
            }
        } else {
            outHardOccluded = true;
            outShellBandOccluded = bandAboveShell;
        }

        cachedZOrderOccluded_ = true;
        cachedZOrderShellBand_ = bandAboveShell;
        return true;
    }

    // No visible window above our overlay at `pt`: reset stubborn-lift tracker
    lastLiftAttemptHwnd_ = nullptr;
    liftAttemptsForHwnd_ = 0;
    return false;
}

bool CursorGuard::ShouldSuspendForForeground(
    bool pauseInFullscreen,
    const std::vector<std::string>& disabledProcesses,
    ULONGLONG nowMs) {
    if (!pauseInFullscreen && disabledProcesses.empty()) {
        cachedFullscreen_ = false;
        return false;
    }
    HWND foreground = GetForegroundWindow();
    if (foreground != lastForeground_ || nowMs - lastFullscreenCheckMs_ >= 250) {
        lastForeground_ = foreground;
        lastFullscreenCheckMs_ = nowMs;
        cachedFullscreen_ =
            (pauseInFullscreen && IsFullscreenAppActive(foreground)) ||
            IsDisabledProcessForeground(foreground, disabledProcesses);
    }
    return cachedFullscreen_;
}

CursorGuardState CursorGuard::Update(
    bool userEnabled,
    bool wantHideSystemCursors,
    bool pauseInFullscreen,
    bool desktopAccessible,
    POINT cursorPt,
    const std::vector<HWND>& overlayWindows,
    const std::vector<std::string>& disabledProcesses,
    bool preferHardwareCursor) {

    CursorGuardState result{};
    result.mode = CursorControlMode::Suspended;
    result.shape = CursorShape::Arrow;

    if (!desktopAccessible) {
        ApplySlotMode(HardwareSlotMode::Native);
        return result;
    }

    if (!userEnabled || overlayWindows.empty()) {
        ApplySlotMode(HardwareSlotMode::Native);
        return result;
    }

    const ULONGLONG nowMs = GetTickCount64();
    if (ShouldSuspendForForeground(pauseInFullscreen, disabledProcesses, nowMs)) {
        ApplySlotMode(HardwareSlotMode::Native);
        return result;
    }

    const bool wantCustomHw = wantHideSystemCursors && preferHardwareCursor && hasCustomHardwareCursors_;

    CURSORINFO ci{};
    ci.cbSize = sizeof(ci);
    const bool cursorInfoOk = GetCursorInfo(&ci) != FALSE;
    const bool showing = (ci.flags & CURSOR_SHOWING) != 0;
    const bool systemSuppressed = (ci.flags & CURSOR_SUPPRESSED) != 0;

    // Even when a player has hidden its pointer, check the normal overlay
    // safety conditions before retaining any transparent cursor slots.
    bool shellBandOccluded = false;
    if (cursorInfoOk && !systemSuppressed) {
        bool requestTopmost = false;
        bool hardOccluded = false;
        bool rawOccluded = IsPointOccludedAboveOverlays(
            cursorPt, overlayWindows, requestTopmost, hardOccluded, shellBandOccluded);
        result.requestTopmostRefresh = requestTopmost;
        if (rawOccluded != occludedState_) {
            if (hardOccluded) {
                occludedState_ = rawOccluded;
                lastOcclusionChangeMs_ = nowMs;
            } else {
                const ULONGLONG debounceMs = rawOccluded ? 55 : 40;
                if (nowMs - lastOcclusionChangeMs_ >= debounceMs) {
                    occludedState_ = rawOccluded;
                    lastOcclusionChangeMs_ = nowMs;
                }
            }
        } else {
            lastOcclusionChangeMs_ = nowMs;
        }
        result.shellBandOccluded = shellBandOccluded;
    }

    // Strictly higher-band shell UI (e.g. Alt+Tab / Task View / Start on a non-UIAccess
    // install) cannot be covered by our layered overlay, but DWM draws the hardware
    // cursor above every band. Keep our custom cursor visible there without exposing
    // the native arrow. Also fall back when an Explorer/Shell context menu stubbornly
    // remains above even a UIAccess overlay after exhausting lift attempts.
    if (ShouldFallbackToHardwareCursor(cursorInfoOk, wantHideSystemCursors,
                                       hasCustomHardwareCursors_, shellBandOccluded,
                                       systemSuppressed, selfUIAccess_) ||
        (cursorInfoOk && !systemSuppressed && wantHideSystemCursors &&
         hasCustomHardwareCursors_ && occludedState_ && shellBandOccluded)) {
        RestoreGrabCursor();
        ApplySlotMode(HardwareSlotMode::CustomHardware);
        result.shellBandOccluded = true;
        result.hardwareCursorActive = (slotMode_ == HardwareSlotMode::CustomHardware);
        return result;
    }

    if (wantCustomHw) {
        if (!cursorInfoOk || systemSuppressed) {
            ApplySlotMode(HardwareSlotMode::Native);
            return result;
        }
        // A baked hardware slot is a single still frame, so the native Wait / AppStarting
        // spin would freeze there forever (#110). Hand those animated shapes back to the
        // live SDF overlay (full cursor + trail), exactly as software mode draws them, and
        // re-arm the custom hardware pointer as soon as the app shows a static shape again.
        CursorShape detected = CursorShape::Arrow;
        bool detectedStandard = showing && ci.hCursor && DetectShapeFromHandle(ci.hCursor, detected);
        // While deferring we install transparent slots; apps that cached a cursor handle
        // before the swap report a transparent clone instead of the standard resource, so
        // recognise those too (same helper the software path uses) and keep deferring.
        if (!detectedStandard && showing && ci.hCursor) {
            CursorShape cloneShape = CursorShape::Arrow;
            if (MatchTransparentSlotClone(ci.hCursor, nowMs, cloneShape)) {
                detectedStandard = true;
                detected = cloneShape;
            }
        }
        if (detectedStandard &&
            ShouldDeferHardwareCursorToOverlay(cursorInfoOk, showing, ci.hCursor != nullptr,
                                               occludedState_, IsAnimatedCursorShape(detected))) {
            RestoreGrabCursor();
            ApplySlotMode(HardwareSlotMode::Transparent);
            result.mode = CursorControlMode::CustomCursorAndTrail;
            result.shape = detected;
            result.hardwareCursorActive = false;
            result.hardwareDeferredForAnimation =
                (slotMode_ == HardwareSlotMode::Transparent);
            // If the transparent slots could not be installed the native busy cursor stays
            // visible and we are simply back in trail-only mode for this frame.
            if (!result.hardwareDeferredForAnimation) {
                ApplySlotMode(HardwareSlotMode::CustomHardware);
                result.hardwareCursorActive = (slotMode_ == HardwareSlotMode::CustomHardware);
                result.mode = CursorControlMode::TrailOnly;
                return result;
            }
            return result;
        }
        // Physical 0.0ms hardware cursor mode:
        //  - NEVER invoke MagShowSystemCursor(FALSE) so remote sessions never lose cursor.
        //  - Arm CustomHardware BEFORE occlusion early return so moving over taskbar/Start menu/elevated windows
        //    keeps our custom hardware cursor visible without flashing back to the native white arrow.
        RestoreGrabCursor();
        ApplySlotMode(HardwareSlotMode::CustomHardware);
        result.hardwareCursorActive = (slotMode_ == HardwareSlotMode::CustomHardware);

        if (!showing || !ci.hCursor || occludedState_) {
            return result; // Hide overlay trail while keeping hardware cursor armed
        }
        if (DetectShapeFromHandle(ci.hCursor, detected)) {
            result.shape = detected;
        }
        result.mode = CursorControlMode::TrailOnly;
        return result;
    }

    switch (DecideCursorVisibility(cursorInfoOk, showing, ci.hCursor != nullptr,
                                   systemSuppressed,
                                   occludedState_, wantHideSystemCursors)) {
    case CursorVisibilityAction::RestoreAndSuspend:
        ApplySlotMode(HardwareSlotMode::Native);
        // Self-heal if a screenshot overlay or transient desktop switch left a transparent slot stuck!
        if (slotMode_ == HardwareSlotMode::Native && cursorInfoOk && showing && ci.hCursor) {
            CursorShape stuckSlot = CursorShape::Arrow;
            if (MatchTransparentSlotClone(ci.hCursor, nowMs, stuckSlot) &&
                (nowMs - lastEmergencyRestoreMs_ >= 120)) {
                lastEmergencyRestoreMs_ = nowMs;
                SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0);
                blankCheckUntil_ = 0;
            }
        }
        return result;
    case CursorVisibilityAction::RetainAndSuspend:
        // No cursor or trail is rendered, but leave existing transparent
        // standard slots installed so transient app cursor hides never flash the native arrow.
        RestoreGrabCursor();
        return result;
    case CursorVisibilityAction::RestoreAndTrail:
        ApplySlotMode(HardwareSlotMode::Native);
        result.mode = CursorControlMode::TrailOnly;
        return result;
    case CursorVisibilityAction::HideAndDetect:
        break;
    }

    // Hide all 16 standard system slots (including IDC_WAIT / IDC_APPSTARTING!)
    // so our unified SDF renderer draws every shape & animated spinner smoothly!
    ApplySlotMode(HardwareSlotMode::Transparent);

    CursorShape detected = CursorShape::Arrow;
    const bool standard = DetectShapeFromHandle(ci.hCursor, detected);
    const bool transparentClone = !standard && MatchTransparentSlotClone(ci.hCursor, nowMs, detected);
    // A blank application-owned cursor means the app hid the pointer with
    // SetCursor(blank) rather than ShowCursor(FALSE). Follow that hide instead
    // of drawing our own cursor on top of a screenshot or player overlay.
    if (!standard && !transparentClone) {
        if (ci.hCursor != blankAppCheckCursor_ || nowMs >= blankAppCheckUntil_) {
            blankAppCheckCursor_ = ci.hCursor;
            blankAppCheckUntil_ = nowMs + 1000;
            cachedBlankApp_ = IsBlankCursor(ci.hCursor);
        }
        if (cachedBlankApp_) {
            RestoreGrabCursor();
            return result;
        }
    }
    const bool appShape = !standard && !transparentClone && TryAppCursor(ci.hCursor, nowMs, detected);
    if (appShape) {
        lastAppCursorMs_ = nowMs;
    }
    // Keep Magnification override only for a brief 180ms grace window after returning to a standard
    // cursor (prevents Chromium's 1-frame arrow flash between pan icons), then release it so
    // MagShowSystemCursor(FALSE) never lingers globally across screenshots or other apps.
    const bool appGraceExpired =
        grabOverride.IsHidden() && !appShape && (nowMs - lastAppCursorMs_ >= 180);
    if (ShouldAttemptGrabRestore(standard, transparentClone, appShape,
                                 grabOverride.HasRestorePending()) || appGraceExpired) {
        RestoreGrabCursor();
    }
    if (standard || transparentClone || appShape) {
        result.mode = CursorControlMode::CustomCursorAndTrail;
        result.shape = detected;
        return result;
    }

    // Unrecognized custom application cursor (e.g. Photoshop brush):
    // OS still shows the genuine custom cursor; we render trail only when fast-moving.
    result.mode = CursorControlMode::TrailOnly;
    result.shape = CursorShape::Arrow;
    return result;
}

} // namespace fc
