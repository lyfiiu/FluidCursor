#include "custom_skin.h"
#include "config.h"

#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <fstream>

using Microsoft::WRL::ComPtr;

namespace fc {

namespace {

std::wstring ToLowerW(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

uint32_t ReadU32LE(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

bool ExtractHIconToFrame(HICON hIcon, float durationSec, SkinFrame& outFrame) {
    if (!hIcon) return false;

    ICONINFO ii{};
    if (!GetIconInfo(hIcon, &ii)) return false;

    BITMAP bm{};
    bool monochrome = (ii.hbmColor == nullptr);
    int w = 0, h = 0;
    if (ii.hbmColor && GetObjectW(ii.hbmColor, sizeof(bm), &bm) > 0) {
        w = bm.bmWidth;
        h = bm.bmHeight;
    } else if (ii.hbmMask && GetObjectW(ii.hbmMask, sizeof(bm), &bm) > 0) {
        w = bm.bmWidth;
        h = monochrome ? (bm.bmHeight / 2) : bm.bmHeight;
    }
    const int hotX = static_cast<int>(ii.xHotspot);
    const int hotY = static_cast<int>(ii.yHotspot);
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    if (ii.hbmMask) DeleteObject(ii.hbmMask);

    if (w <= 0 || h <= 0 || w > 512 || h > 512) return false;

    // Render cursor onto both pure-black and pure-white 32bpp DIBs to recover exact
    // premultiplied alpha for 32-bit ARGB, 24-bit masked, and 1-bit monochrome cursors.
    HDC screenDC = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(screenDC);
    if (!memDC) {
        if (screenDC) ReleaseDC(nullptr, screenDC);
        return false;
    }

    auto renderOnBg = [&](uint32_t fillBgr, std::vector<uint8_t>& outPixels) -> bool {
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP dib = CreateDIBSection(memDC, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dib || !bits) {
            if (dib) DeleteObject(dib);
            return false;
        }
        HGDIOBJ old = SelectObject(memDC, dib);
        auto* px = static_cast<uint32_t*>(bits);
        std::fill(px, px + static_cast<size_t>(w) * static_cast<size_t>(h), fillBgr);
        DrawIconEx(memDC, 0, 0, hIcon, w, h, 0, nullptr, DI_NORMAL);
        GdiFlush();
        outPixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
        std::memcpy(outPixels.data(), bits, outPixels.size());
        SelectObject(memDC, old);
        DeleteObject(dib);
        return true;
    };

    std::vector<uint8_t> onBlack, onWhite;
    const bool ok = renderOnBg(0x00000000u, onBlack) && renderOnBg(0x00FFFFFFu, onWhite);
    DeleteDC(memDC);
    if (screenDC) ReleaseDC(nullptr, screenDC);
    if (!ok) return false;

    outFrame.width = w;
    outFrame.height = h;
    outFrame.hotX = std::clamp(hotX, 0, w - 1);
    outFrame.hotY = std::clamp(hotY, 0, h - 1);
    outFrame.durationSec = std::max(durationSec, 1.0f / 60.0f);
    outFrame.premulBgra.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0u);

    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    bool anyOpaque = false;
    for (size_t i = 0; i < n; ++i) {
        const int bB = onBlack[i * 4 + 0];
        const int gB = onBlack[i * 4 + 1];
        const int rB = onBlack[i * 4 + 2];
        const int bW = onWhite[i * 4 + 0];
        const int gW = onWhite[i * 4 + 1];
        const int rW = onWhite[i * 4 + 2];

        // On white bg: C_w = C_premul + (1 - a) * 255; on black bg: C_b = C_premul
        // Therefore 1 - a = (C_w - C_b) / 255 -> a = 255 - (C_w - C_b).
        const int aB = 255 - (bW - bB);
        const int aG = 255 - (gW - gB);
        const int aR = 255 - (rW - rB);
        int a = std::clamp((aB + aG + aR + 1) / 3, 0, 255);
        // Handle XOR-inverted monochrome pixels where onBlack==255 and onWhite==0 (a > 255 before clamp)
        if (bW < bB && gW < gB && rW < rB) {
            a = 255;
            outFrame.premulBgra[i * 4 + 0] = 240;
            outFrame.premulBgra[i * 4 + 1] = 244;
            outFrame.premulBgra[i * 4 + 2] = 250;
            outFrame.premulBgra[i * 4 + 3] = 255;
            anyOpaque = true;
            continue;
        }
        if (a <= 0) continue;
        anyOpaque = true;
        outFrame.premulBgra[i * 4 + 0] = static_cast<uint8_t>(std::clamp(bB, 0, a));
        outFrame.premulBgra[i * 4 + 1] = static_cast<uint8_t>(std::clamp(gB, 0, a));
        outFrame.premulBgra[i * 4 + 2] = static_cast<uint8_t>(std::clamp(rB, 0, a));
        outFrame.premulBgra[i * 4 + 3] = static_cast<uint8_t>(a);
    }

    return anyOpaque;
}

bool DecodeCurBytesToFrame(const uint8_t* data, size_t len, float durationSec, SkinFrame& outFrame) {
    if (!data || len < 22) return false;
    const uint16_t type = static_cast<uint16_t>(data[2] | (data[3] << 8));
    const uint16_t count = static_cast<uint16_t>(data[4] | (data[5] << 8));
    if ((type != 1 && type != 2) || count == 0) return false;
    if (6u + static_cast<size_t>(count) * 16u > len) return false;

    // Pick highest-resolution entry (preferring 48..128px for crisp high-DPI rendering)
    int bestIdx = -1;
    int bestScore = -1;
    for (int i = 0; i < count; ++i) {
        const uint8_t* ent = data + 6u + static_cast<size_t>(i) * 16u;
        int w = (ent[0] == 0) ? 256 : static_cast<int>(ent[0]);
        uint32_t bytesInRes = ReadU32LE(ent + 8);
        uint32_t imgOff = ReadU32LE(ent + 12);
        if (imgOff + bytesInRes > len || bytesInRes < 16) continue;
        int score = (w <= 128) ? (1000 + w) : (500 + (256 - w));
        if (score > bestScore) {
            bestScore = score;
            bestIdx = i;
        }
    }
    if (bestIdx < 0) return false;

    const uint8_t* ent = data + 6u + static_cast<size_t>(bestIdx) * 16u;
    const uint16_t hotX = static_cast<uint16_t>(ent[4] | (ent[5] << 8));
    const uint16_t hotY = static_cast<uint16_t>(ent[6] | (ent[7] << 8));
    const uint32_t bytesInRes = ReadU32LE(ent + 8);
    const uint32_t imgOff = ReadU32LE(ent + 12);

    // Build RT_CURSOR resource buffer: 4-byte (hotX, hotY) prefix + image payload
    std::vector<uint8_t> resBuf(4u + bytesInRes);
    resBuf[0] = static_cast<uint8_t>(hotX & 0xFF);
    resBuf[1] = static_cast<uint8_t>((hotX >> 8) & 0xFF);
    resBuf[2] = static_cast<uint8_t>(hotY & 0xFF);
    resBuf[3] = static_cast<uint8_t>((hotY >> 8) & 0xFF);
    std::memcpy(resBuf.data() + 4u, data + imgOff, bytesInRes);

    HICON hIcon = CreateIconFromResourceEx(
        resBuf.data(),
        static_cast<DWORD>(resBuf.size()),
        FALSE,
        0x00030000,
        0, 0,
        LR_DEFAULTCOLOR);
    if (!hIcon) return false;

    const bool ok = ExtractHIconToFrame(hIcon, durationSec, outFrame);
    DestroyIcon(hIcon);
    return ok;
}

// Match standard Windows / Bibata / W11-CC cursor pack filenames to CursorShape slots
int MatchFilenameToSlot(const std::wstring& stemLower) {
    auto has = [&](const wchar_t* kw) { return stemLower.find(kw) != std::wstring::npos; };
    if (has(L"appstarting") || has(L"working") || has(L"background") || has(L"progress") || has(L"left_ptr_watch"))
        return static_cast<int>(CursorShape::AppStarting);
    if (has(L"wait") || has(L"busy") || has(L"watch") || has(L"loading"))
        return static_cast<int>(CursorShape::Wait);
    if (has(L"link") || has(L"hand") || has(L"pointer") && !has(L"normal") && !has(L"default"))
        return static_cast<int>(CursorShape::Hand);
    if (has(L"ibeam") || has(L"beam") || has(L"text") || has(L"xterm"))
        return static_cast<int>(CursorShape::IBeam);
    if (has(L"nwse") || has(L"dgn1") || has(L"diag1") || has(L"fdiag") || has(L"bd_double_arrow"))
        return static_cast<int>(CursorShape::ResizeNWSE);
    if (has(L"nesw") || has(L"dgn2") || has(L"diag2") || has(L"bdiag") || has(L"fd_double_arrow"))
        return static_cast<int>(CursorShape::ResizeNESW);
    if (has(L"sizewe") || has(L"horz") || has(L"horiz") || has(L"ew") || has(L"sb_h_double_arrow"))
        return static_cast<int>(CursorShape::ResizeH);
    if (has(L"sizens") || has(L"vert") || has(L"ns") || has(L"sb_v_double_arrow"))
        return static_cast<int>(CursorShape::ResizeV);
    if (has(L"sizeall") || has(L"move") || has(L"fleur"))
        return static_cast<int>(CursorShape::MoveAll);
    if (has(L"cross") || has(L"precision") || has(L"tcross"))
        return static_cast<int>(CursorShape::Cross);
    if (has(L"unavail") || has(L"no") && (stemLower == L"no" || has(L"not-allowed") || has(L"forbidden") || has(L"crossed")))
        return static_cast<int>(CursorShape::No);
    if (has(L"help") || has(L"question"))
        return static_cast<int>(CursorShape::Help);
    if (has(L"uparrow") || has(L"alternate") || has(L"alt") || has(L"up"))
        return static_cast<int>(CursorShape::UpArrow);
    if (has(L"rightarrow") || has(L"right_ptr") || has(L"margin"))
        return static_cast<int>(CursorShape::RightArrow);
    if (has(L"pin") || has(L"location"))
        return static_cast<int>(CursorShape::Pin);
    if (has(L"person") || has(L"user"))
        return static_cast<int>(CursorShape::Person);
    if (has(L"normal") || has(L"arrow") || has(L"default") || has(L"left_ptr") || has(L"cursor"))
        return static_cast<int>(CursorShape::Arrow);
    return -1;
}

} // namespace

void CustomSkinManager::Clear() {
    loaded_ = false;
    loadedPath_.clear();
    fallbackSlot_ = {};
    for (auto& s : slots_) s = {};
}

bool CustomSkinManager::LoadCurFile(const std::wstring& filePath, SkinSlot& outSlot) {
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(ifs)), {});
    if (bytes.size() < 22) return false;

    SkinFrame frame{};
    if (!DecodeCurBytesToFrame(bytes.data(), bytes.size(), 0.05f, frame)) {
        // Fallback to LoadImageW if raw header parsing rejects an unusual .cur variant
        HCURSOR hCur = static_cast<HCURSOR>(LoadImageW(nullptr, filePath.c_str(), IMAGE_CURSOR, 0, 0, LR_LOADFROMFILE));
        if (!hCur) return false;
        bool ok = ExtractHIconToFrame(hCur, 0.05f, frame);
        DestroyCursor(hCur);
        if (!ok) return false;
    }

    outSlot.frames.clear();
    outSlot.frames.push_back(std::move(frame));
    outSlot.totalDurationSec = outSlot.frames[0].durationSec;
    return true;
}

bool CustomSkinManager::LoadAniFile(const std::wstring& filePath, SkinSlot& outSlot) {
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(ifs)), {});
    if (data.size() < 24 || std::memcmp(data.data(), "RIFF", 4) != 0 || std::memcmp(data.data() + 8, "ACON", 4) != 0) {
        return false;
    }

    uint32_t defaultJiffies = 6;
    std::vector<uint32_t> rates;
    std::vector<uint32_t> seq;
    std::vector<SkinFrame> rawFrames;

    size_t pos = 12;
    while (pos + 8 <= data.size()) {
        const char* id = reinterpret_cast<const char*>(data.data() + pos);
        uint32_t sz = ReadU32LE(data.data() + pos + 4);
        size_t body = pos + 8;
        if (body + sz > data.size()) break;

        if (std::memcmp(id, "anih", 4) == 0 && sz >= 36) {
            uint32_t jif = ReadU32LE(data.data() + body + 28);
            if (jif > 0 && jif <= 600) defaultJiffies = jif;
        } else if (std::memcmp(id, "rate", 4) == 0 && sz >= 4) {
            size_t cnt = sz / 4;
            rates.resize(cnt);
            for (size_t i = 0; i < cnt; ++i) rates[i] = ReadU32LE(data.data() + body + i * 4);
        } else if (std::memcmp(id, "seq ", 4) == 0 && sz >= 4) {
            size_t cnt = sz / 4;
            seq.resize(cnt);
            for (size_t i = 0; i < cnt; ++i) seq[i] = ReadU32LE(data.data() + body + i * 4);
        } else if (std::memcmp(id, "LIST", 4) == 0 && sz >= 4 && std::memcmp(data.data() + body, "fram", 4) == 0) {
            size_t sub = body + 4;
            size_t subEnd = body + sz;
            while (sub + 8 <= subEnd) {
                const char* sid = reinterpret_cast<const char*>(data.data() + sub);
                uint32_t ssz = ReadU32LE(data.data() + sub + 4);
                size_t sbody = sub + 8;
                if (sbody + ssz > subEnd) break;
                if (std::memcmp(sid, "icon", 4) == 0 && ssz >= 22) {
                    SkinFrame f{};
                    if (DecodeCurBytesToFrame(data.data() + sbody, ssz, static_cast<float>(defaultJiffies) / 60.0f, f)) {
                        rawFrames.push_back(std::move(f));
                    }
                }
                sub = sbody + ((ssz + 1u) & ~1u);
            }
        }
        pos = body + ((sz + 1u) & ~1u);
    }

    if (rawFrames.empty()) return false;

    outSlot.frames.clear();
    outSlot.totalDurationSec = 0.0f;
    const size_t stepCount = seq.empty() ? rawFrames.size() : seq.size();
    for (size_t i = 0; i < stepCount; ++i) {
        size_t idx = seq.empty() ? i : static_cast<size_t>(seq[i]);
        if (idx >= rawFrames.size()) idx = 0;
        SkinFrame f = rawFrames[idx];
        uint32_t jif = (i < rates.size() && rates[i] > 0) ? rates[i] : defaultJiffies;
        f.durationSec = std::clamp(static_cast<float>(jif) / 60.0f, 1.0f / 60.0f, 5.0f);
        outSlot.totalDurationSec += f.durationSec;
        outSlot.frames.push_back(std::move(f));
    }
    return !outSlot.frames.empty();
}

bool CustomSkinManager::LoadPngFile(const std::wstring& filePath, SkinSlot& outSlot) {
    struct LocalComGuard {
        bool needUninit = false;
        ~LocalComGuard() {
            if (needUninit) CoUninitialize();
        }
    } comGuard;

    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (hr == CO_E_NOTINITIALIZED) {
        HRESULT initHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(initHr)) {
            comGuard.needUninit = true;
        }
        if (SUCCEEDED(initHr) || initHr == RPC_E_CHANGED_MODE) {
            hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
        }
    }
    if (FAILED(hr)) return false;

    ComPtr<IWICBitmapDecoder> decoder;
    hr = factory->CreateDecoderFromFilename(filePath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(hr)) return false;

    ComPtr<IWICBitmapFrameDecode> frame;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr)) return false;

    UINT w = 0, h = 0;
    if (FAILED(frame->GetSize(&w, &h)) || w == 0 || h == 0 || w > 512 || h > 512) return false;

    ComPtr<IWICFormatConverter> conv;
    hr = factory->CreateFormatConverter(&conv);
    if (FAILED(hr)) return false;
    hr = conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) return false;

    SkinFrame sf{};
    sf.width = static_cast<int>(w);
    sf.height = static_cast<int>(h);
    sf.durationSec = 0.05f;
    sf.premulBgra.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
    hr = conv->CopyPixels(nullptr, w * 4u, static_cast<UINT>(sf.premulBgra.size()), sf.premulBgra.data());
    if (FAILED(hr)) return false;

    // Auto-detect tip hotspot: pick the top-most opaque pixel (ties broken left-most)
    int bestX = 0, bestY = 0;
    bool found = false;
    for (int y = 0; y < sf.height && !found; ++y) {
        for (int x = 0; x < sf.width; ++x) {
            if (sf.premulBgra[(static_cast<size_t>(y) * sf.width + x) * 4u + 3u] >= 128) {
                bestX = x;
                bestY = y;
                found = true;
                break;
            }
        }
    }
    sf.hotX = bestX;
    sf.hotY = bestY;

    outSlot.frames.clear();
    outSlot.frames.push_back(std::move(sf));
    outSlot.totalDurationSec = 0.05f;
    return true;
}

bool CustomSkinManager::LoadSingleFile(const std::wstring& filePath, SkinSlot& outSlot) {
    std::filesystem::path p(filePath);
    std::wstring ext = ToLowerW(p.extension().wstring());
    if (ext == L".cur" || ext == L".ico") return LoadCurFile(filePath, outSlot);
    if (ext == L".ani") return LoadAniFile(filePath, outSlot);
    if (ext == L".png") return LoadPngFile(filePath, outSlot);
    return false;
}

bool CustomSkinManager::LoadFromPath(const std::wstring& path) {
    if (path.empty()) {
        Clear();
        return false;
    }
    if (loaded_ && path == loadedPath_) {
        return true;
    }
    Clear();

    std::error_code ec;
    std::filesystem::path fp(path);
    if (!std::filesystem::exists(fp, ec) && fp.is_relative()) {
        // Resolve relative skin paths against executable directory and %APPDATA%\FluidCursor
        // so cold-start autostart (where CWD is C:\Windows\System32) still finds the skin.
        wchar_t exeBuf[MAX_PATH]{};
        if (GetModuleFileNameW(nullptr, exeBuf, MAX_PATH) > 0) {
            std::filesystem::path exeCand = std::filesystem::path(exeBuf).parent_path() / fp;
            if (std::filesystem::exists(exeCand, ec)) {
                fp = std::move(exeCand);
            }
        }
        if (!std::filesystem::exists(fp, ec)) {
            const std::wstring appDir = ConfigManager::GetAppDataDirectory();
            if (!appDir.empty()) {
                std::filesystem::path appCand = std::filesystem::path(appDir) / fp;
                if (std::filesystem::exists(appCand, ec)) {
                    fp = std::move(appCand);
                }
            }
        }
    }
    if (!std::filesystem::exists(fp, ec)) return false;

    std::filesystem::path scanDir;
    if (std::filesystem::is_regular_file(fp, ec)) {
        if (!LoadSingleFile(fp.wstring(), fallbackSlot_)) {
            return false;
        }
        slots_[0] = fallbackSlot_;
        scanDir = fp.parent_path();
    } else if (std::filesystem::is_directory(fp, ec)) {
        scanDir = fp;
    } else {
        return false;
    }

    // Scan sibling cursor pack files (Bibata / W11-CC / standard Windows cursor directories)
    if (!scanDir.empty() && std::filesystem::is_directory(scanDir, ec)) {
        for (const auto& entry : std::filesystem::directory_iterator(scanDir, ec)) {
            if (ec || !entry.is_regular_file(ec)) continue;
            std::wstring ext = ToLowerW(entry.path().extension().wstring());
            if (ext != L".cur" && ext != L".ani" && ext != L".png") continue;
            int slotIdx = MatchFilenameToSlot(ToLowerW(entry.path().stem().wstring()));
            if (slotIdx < 0 || slotIdx >= static_cast<int>(kSlotCount)) continue;
            if (!slots_[static_cast<size_t>(slotIdx)].frames.empty()) continue;
            SkinSlot loadedSlot{};
            if (LoadSingleFile(entry.path().wstring(), loadedSlot)) {
                slots_[static_cast<size_t>(slotIdx)] = std::move(loadedSlot);
            }
        }
    }

    if (fallbackSlot_.frames.empty()) {
        if (!slots_[0].frames.empty()) {
            fallbackSlot_ = slots_[0];
        } else {
            for (const auto& s : slots_) {
                if (!s.frames.empty()) {
                    fallbackSlot_ = s;
                    break;
                }
            }
        }
    }

    if (fallbackSlot_.frames.empty()) return false;
    loaded_ = true;
    loadedPath_ = path;
    return true;
}

bool CustomSkinManager::IsAnimated(CursorShape shape) const {
    if (!loaded_) return false;
    size_t idx = static_cast<size_t>(shape);
    const SkinSlot& slot = (idx < kSlotCount && !slots_[idx].frames.empty()) ? slots_[idx] : fallbackSlot_;
    return slot.frames.size() > 1;
}

const SkinFrame* CustomSkinManager::SampleFrame(CursorShape shape, double timeSec) const {
    if (!loaded_) return nullptr;
    size_t idx = static_cast<size_t>(shape);
    const SkinSlot& slot = (idx < kSlotCount && !slots_[idx].frames.empty()) ? slots_[idx] : fallbackSlot_;
    if (slot.frames.empty()) return nullptr;
    if (slot.frames.size() == 1 || slot.totalDurationSec <= 1e-4f) {
        return &slot.frames[0];
    }
    const double total = static_cast<double>(slot.totalDurationSec);
    const double t = std::fmod(std::max(0.0, timeSec), total);
    float acc = 0.0f;
    for (const auto& f : slot.frames) {
        acc += f.durationSec;
        if (t <= static_cast<double>(acc)) return &f;
    }
    return &slot.frames.back();
}

void CustomSkinManager::CompositeFrame(
    const RasterTarget& target,
    const SkinFrame& frame,
    float headX,
    float headY,
    float targetSizePx,
    float opacity) {

    if (!target.bgra || frame.width <= 0 || frame.height <= 0 || opacity <= 0.002f) return;

    const float maxSide = static_cast<float>(std::max(frame.width, frame.height));
    const float scale = std::clamp((targetSizePx * 1.38f) / std::max(maxSide, 1.0f), 0.25f, 4.0f);
    const float dstW = static_cast<float>(frame.width) * scale;
    const float dstH = static_cast<float>(frame.height) * scale;
    const float dstLeft = (headX - target.originX) - (static_cast<float>(frame.hotX) + 0.5f) * scale;
    const float dstTop  = (headY - target.originY) - (static_cast<float>(frame.hotY) + 0.5f) * scale;

    const int rx0 = (target.clipW > 0 && target.clipH > 0) ? std::clamp(target.clipX, 0, target.width) : 0;
    const int ry0 = (target.clipW > 0 && target.clipH > 0) ? std::clamp(target.clipY, 0, target.height) : 0;
    const int rx1 = (target.clipW > 0 && target.clipH > 0) ? std::clamp(target.clipX + target.clipW, rx0, target.width) : target.width;
    const int ry1 = (target.clipW > 0 && target.clipH > 0) ? std::clamp(target.clipY + target.clipH, ry0, target.height) : target.height;

    const int x0 = std::max(rx0, static_cast<int>(std::floor(dstLeft)));
    const int y0 = std::max(ry0, static_cast<int>(std::floor(dstTop)));
    const int x1 = std::min(rx1, static_cast<int>(std::ceil(dstLeft + dstW)));
    const int y1 = std::min(ry1, static_cast<int>(std::ceil(dstTop + dstH)));
    if (x0 >= x1 || y0 >= y1) return;

    const float invScale = 1.0f / scale;
    const float op = std::clamp(opacity, 0.0f, 1.0f);
    const int sw = frame.width;
    const int sh = frame.height;
    const uint8_t* src = frame.premulBgra.data();

    for (int y = y0; y < y1; ++y) {
        const float fy = ((static_cast<float>(y) + 0.5f) - dstTop) * invScale - 0.5f;
        const int sy0 = static_cast<int>(std::floor(fy));
        const int sy1 = sy0 + 1;
        const float ty = fy - static_cast<float>(sy0);
        uint8_t* dstRow = target.bgra + static_cast<size_t>(y) * target.strideBytes;

        for (int x = x0; x < x1; ++x) {
            const float fx = ((static_cast<float>(x) + 0.5f) - dstLeft) * invScale - 0.5f;
            const int sx0 = static_cast<int>(std::floor(fx));
            const int sx1 = sx0 + 1;
            const float tx = fx - static_cast<float>(sx0);

            auto sample = [&](int sx, int sy, float& b, float& g, float& r, float& a) {
                if (sx < 0 || sy < 0 || sx >= sw || sy >= sh) {
                    b = g = r = a = 0.0f;
                    return;
                }
                const uint8_t* p = src + (static_cast<size_t>(sy) * sw + sx) * 4u;
                b = static_cast<float>(p[0]);
                g = static_cast<float>(p[1]);
                r = static_cast<float>(p[2]);
                a = static_cast<float>(p[3]);
            };

            float b00, g00, r00, a00, b10, g10, r10, a10;
            float b01, g01, r01, a01, b11, g11, r11, a11;
            sample(sx0, sy0, b00, g00, r00, a00);
            sample(sx1, sy0, b10, g10, r10, a10);
            sample(sx0, sy1, b01, g01, r01, a01);
            sample(sx1, sy1, b11, g11, r11, a11);

            const float w00 = (1.0f - tx) * (1.0f - ty);
            const float w10 = tx * (1.0f - ty);
            const float w01 = (1.0f - tx) * ty;
            const float w11 = tx * ty;

            const float sa = (a00 * w00 + a10 * w10 + a01 * w01 + a11 * w11) * (op / 255.0f);
            if (sa <= 0.002f) continue;
            const float sb = (b00 * w00 + b10 * w10 + b01 * w01 + b11 * w11) * (op / 255.0f);
            const float sg = (g00 * w00 + g10 * w10 + g01 * w01 + g11 * w11) * (op / 255.0f);
            const float sr = (r00 * w00 + r10 * w10 + r01 * w01 + r11 * w11) * (op / 255.0f);

            uint8_t* dp = dstRow + static_cast<size_t>(x) * 4u;
            const float invSa = 1.0f - sa;
            const float db = static_cast<float>(dp[0]) / 255.0f;
            const float dg = static_cast<float>(dp[1]) / 255.0f;
            const float dr = static_cast<float>(dp[2]) / 255.0f;
            const float da = static_cast<float>(dp[3]) / 255.0f;

            const float outA = std::clamp(sa + da * invSa, 0.0f, 1.0f);
            const float outB = std::clamp(sb + db * invSa, 0.0f, outA);
            const float outG = std::clamp(sg + dg * invSa, 0.0f, outA);
            const float outR = std::clamp(sr + dr * invSa, 0.0f, outA);

            dp[0] = static_cast<uint8_t>(std::lround(outB * 255.0f));
            dp[1] = static_cast<uint8_t>(std::lround(outG * 255.0f));
            dp[2] = static_cast<uint8_t>(std::lround(outR * 255.0f));
            dp[3] = static_cast<uint8_t>(std::lround(outA * 255.0f));
        }
    }
}

} // namespace fc
