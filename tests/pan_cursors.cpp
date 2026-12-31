// cl /std:c++20 /EHsc /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX tests\pan_cursors.cpp user32.lib gdi32.lib dwmapi.lib advapi32.lib magnification.lib
#include "../src/cursor_guard.cpp"
#include <cstdio>

using fc::CursorShape;

struct ExpectEntry {
    int id;
    CursorShape expected;
    bool extra = false;
};

bool VerifyDll(const wchar_t* path, const ExpectEntry* entries, size_t count, const char* label, bool extraSizes = false) {
    HMODULE mod = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!mod) {
        std::printf("SKIP %s (not found)\n", label);
        return true;
    }
    int okCount = 0;
    for (size_t i = 0; i < count; ++i) {
        // Real Windows DPI and accessibility cursor sizes; inverse glyphs
        // also cover intermediate sizes where resampling changes the mask.
        std::vector<int> sizes{32, 40, 48, 64, 96};
        if (entries[i].extra || (extraSizes &&
            (entries[i].expected == CursorShape::ColResize ||
             entries[i].expected == CursorShape::RowResize ||
             entries[i].expected == CursorShape::VertText))) {
            sizes = {32,36,40,44,48,56,60,64,72,80,88,96,104,112,120,128,144,160,192,224,256};
            if (!entries[i].extra) {
                sizes.insert(sizes.begin(), {24,28});
            } else if (entries[i].expected == CursorShape::Copy ||
                       entries[i].expected == CursorShape::Alias) {
                sizes.insert(sizes.begin(), {16,20,24,28});
            }
        }
        for (int sz : sizes) {
            auto cur = static_cast<HCURSOR>(LoadImageW(mod, MAKEINTRESOURCEW(entries[i].id), IMAGE_CURSOR, sz, sz, 0));
            if (!cur) {
                std::printf("FAIL %s id=%d size=%d: missing resource\n", label, entries[i].id, sz);
                FreeLibrary(mod);
                return false;
            }
            auto detect = [](HCURSOR c) {
                auto grab = fc::MatchGrabCursor(c);
                return grab != CursorShape::Count ? grab : fc::MatchPanCursor(c);
            };
            CursorShape got = detect(cur);
            auto copy = static_cast<HCURSOR>(CopyIcon(cur));
            auto copied = copy ? detect(copy) : CursorShape::Count;
            if (copy) DestroyCursor(copy);
            DestroyCursor(cur);
            if (got != entries[i].expected || copied != entries[i].expected) {
                std::printf("FAIL %s id=%d sz=%d: expected=%d got=%d copy=%d\n",
                            label, entries[i].id, sz,
                            static_cast<int>(entries[i].expected), static_cast<int>(got), static_cast<int>(copied));
                FreeLibrary(mod);
                return false;
            }
            okCount += 2;
        }
    }
    FreeLibrary(mod);
    std::printf("PASS %s (%d size variants matched 100%%)\n", label, okCount);
    return true;
}

int wmain(int argc, wchar_t** argv) {
    // 1. Negative & synonym test: no standard Windows system cursor may ever be misclassified as a different shape
    struct SysCheck { LPCWSTR id; CursorShape selfShape; };
    for (auto sc : {
            SysCheck{IDC_ARROW, CursorShape::Arrow}, SysCheck{IDC_HAND, CursorShape::Hand},
            SysCheck{IDC_IBEAM, CursorShape::IBeam}, SysCheck{IDC_SIZEWE, CursorShape::ResizeH},
            SysCheck{IDC_SIZENS, CursorShape::ResizeV}, SysCheck{IDC_SIZENWSE, CursorShape::ResizeNWSE},
            SysCheck{IDC_SIZENESW, CursorShape::ResizeNESW}, SysCheck{IDC_CROSS, CursorShape::Cross},
            SysCheck{IDC_SIZEALL, CursorShape::MoveAll}, SysCheck{IDC_APPSTARTING, CursorShape::AppStarting},
            SysCheck{IDC_WAIT, CursorShape::Wait}, SysCheck{IDC_NO, CursorShape::No},
            SysCheck{IDC_HELP, CursorShape::Help}, SysCheck{IDC_UPARROW, CursorShape::UpArrow}}) {
        HCURSOR c = LoadCursorW(nullptr, sc.id);
        if (c) {
            CursorShape got = fc::MatchPanCursor(c);
            if (got != CursorShape::Count && got != sc.selfShape) {
                std::printf("FAIL negative test: system cursor %zu misclassified as %d!\n",
                            reinterpret_cast<size_t>(sc.id), static_cast<int>(got));
                return 1;
            }
        }
    }
    std::printf("PASS system cursors negative & synonym test\n");

    // 1b. Disk-loaded standard Windows Aero arrow must NEVER match RightArrow (even if live IDC_ARROW is hidden)
    {
        for (int sz : {32, 48, 64, 96}) {
            auto arrow = static_cast<HCURSOR>(LoadImageW(
                nullptr, L"C:\\Windows\\Cursors\\aero_arrow.cur", IMAGE_CURSOR, sz, sz, LR_LOADFROMFILE));
            if (arrow) {
                CursorShape got = fc::MatchPanCursor(arrow);
                DestroyCursor(arrow);
                if (got == CursorShape::RightArrow) {
                    std::printf("FAIL negative test: aero_arrow.cur sz=%d misclassified as RightArrow!\n", sz);
                    return 1;
                }
            }
        }
    }

    // A custom inverted brush/cross must remain native, even though its
    // AND/XOR encoding is the same as the browser's resize glyphs.
    BYTE andMask[128], xorMask[128]{};
    std::fill_n(andMask, sizeof(andMask), 0xff);
    for (int y = 3; y < 29; ++y) {
        for (int x = 3; x < 29; ++x) {
            if (x == 15 || y == 15 || (x-15)*(x-15)+(y-15)*(y-15) == 100)
                xorMask[y*4 + x/8] |= static_cast<BYTE>(0x80 >> (x%8));
        }
    }
    HCURSOR unknown = CreateCursor(GetModuleHandleW(nullptr), 15, 15, 32, 32, andMask, xorMask);
    if (!unknown) return 1;
    auto customShape = fc::MatchPanCursor(unknown);
    DestroyCursor(unknown);
    if (customShape != CursorShape::Count) {
        std::puts("FAIL unknown inverted cursor was replaced");
        return 1;
    }
    std::puts("PASS unknown inverted cursor remains native");

    static constexpr ExpectEntry kChrome[] = {
        { 50110, CursorShape::Alias   },
        { 50111, CursorShape::Cell    },
        { 50112, CursorShape::ColResize },
        { 50113, CursorShape::Copy    },
        { 50116, CursorShape::PanE    },
        { 50117, CursorShape::PanAll  },
        { 50118, CursorShape::PanH    },
        { 50119, CursorShape::PanV    },
        { 50120, CursorShape::PanN    },
        { 50121, CursorShape::PanNE   },
        { 50122, CursorShape::PanNW   },
        { 50123, CursorShape::PanS    },
        { 50124, CursorShape::PanSE   },
        { 50125, CursorShape::PanSW   },
        { 50126, CursorShape::PanW    },
        { 50127, CursorShape::RowResize },
        { 50128, CursorShape::VertText },
        { 50129, CursorShape::ZoomIn  },
        { 50130, CursorShape::ZoomOut }
    };
    static constexpr ExpectEntry kComctl[] = {
        { 104, CursorShape::Copy, true},
        { 105, CursorShape::Arrow, true},
        { 106, CursorShape::ColResize },
        { 107, CursorShape::ColResize },
        { 108, CursorShape::Hand      },
        { 109, CursorShape::PanV      },
        { 110, CursorShape::PanH      },
        { 111, CursorShape::PanAll    },
        { 112, CursorShape::PanN      },
        { 113, CursorShape::PanS      },
        { 114, CursorShape::PanE      },
        { 115, CursorShape::PanW      },
        { 116, CursorShape::PanNE     },
        { 117, CursorShape::PanNW     },
        { 118, CursorShape::PanSE     },
        { 119, CursorShape::PanSW     },
        { 135, CursorShape::RowResize }
    };
    static constexpr ExpectEntry kOle[] = {
        { 1, CursorShape::No },
        { 3, CursorShape::Copy, true}, { 4, CursorShape::Alias, true},
        { 6, CursorShape::Copy, true}, { 7, CursorShape::Alias, true}
    };

    static constexpr ExpectEntry kIEFrame[] = {
        {103, CursorShape::No, true}, {642, CursorShape::No, true}, {845, CursorShape::ZoomIn, true}, {846, CursorShape::ZoomOut, true}
    };
    static constexpr ExpectEntry kRichEdit[] = {
        {107, CursorShape::RightArrow}
    };
    bool ok = true;
    ok &= VerifyDll(L"C:\\Windows\\System32\\comctl32.dll", kComctl, std::size(kComctl), "comctl32.dll");
    ok &= VerifyDll(L"C:\\Windows\\System32\\ole32.dll", kOle, std::size(kOle), "ole32.dll");
    ok &= VerifyDll(L"C:\\Windows\\System32\\ieframe.dll", kIEFrame, std::size(kIEFrame), "ieframe.dll");
    ok &= VerifyDll(L"C:\\Windows\\System32\\msftedit.dll", kRichEdit, std::size(kRichEdit), "msftedit.dll");
    ok &= VerifyDll(L"C:\\Windows\\System32\\riched20.dll", kRichEdit, std::size(kRichEdit), "riched20.dll");
    if (argc >= 2) {
        ok &= VerifyDll(argv[1], kChrome, std::size(kChrome), "chrome.dll", true);
    }
    static constexpr ExpectEntry kWebView[] = {
        {60762, CursorShape::ColResize}, {60766, CursorShape::Cross, true},
        {60778, CursorShape::RowResize}, {60779, CursorShape::VertText},
        {60783, CursorShape::Count, true}, {60784, CursorShape::Count, true}
    };
    for (int i = 2; i < argc; ++i)
        ok &= VerifyDll(argv[i], kWebView, std::size(kWebView), "msedge.dll", true);
    return ok ? 0 : 2;
}
