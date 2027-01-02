#include "localization.h"
#include "caps_indicator.h"
#include "config.h"
#include "cursor_guard.h"
#include "fluent_menu.h"
#include "input_wake.h"
#include "motion_engine.h"
#include "pen_tracker.h"
#include "d3d_renderer.h"
#include "settings_ui.h"
#include "tray_ui.h"
#include "uiaccess_installer.h"

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='amd64' publicKeyToken='6595b64144ccf1df' language='*'\"")

#include <Windows.h>
#include <objbase.h>
#include <ole2.h>
#include <oleauto.h>
#include <bcrypt.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shldisp.h>
#include <exdisp.h>
#include <timeapi.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

#ifndef PROCESS_POWER_THROTTLING_EXECUTION_SPEED
#define PROCESS_POWER_THROTTLING_EXECUTION_SPEED 0x1
#endif

#ifndef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
#define PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION 0x4
#endif

namespace {

using namespace fc;

constexpr UINT WM_APP_UPDATE_TRAY      = WM_APP + 20;
constexpr UINT WM_APP_HW_STATUS        = WM_APP + 25;
constexpr UINT WM_APP_SAVE_STATUS      = WM_APP + 26;
constexpr UINT WM_APP_OPEN_SETTINGS    = WM_APP + 23;
constexpr UINT WM_APP_UPDATE_STATE     = WM_APP + 24;

struct HardwareCursorVisualKey {
    ThemePreset preset = ThemePreset::Mist;
    ThemePreset basePreset = ThemePreset::Mist;
    CursorStyle cursorStyle = CursorStyle::Skydive;
    TrailStyle trailStyle = TrailStyle::Comet;
    int arrowSizeTenths = 220;
    int arrowOpacityPct = 94;
    int glowStrengthPct = 18;
    int glowWidthPct = 100;
    int shadowOpacityPct = 30;
    int shadowBlurPct = 100;
    int scalePct = 100;
    bool capsLockA = false;
    std::string customColorHex;
    std::string customAccentHex;
    std::string customGlowColor2Hex;
    std::string customTrailHex;
    std::string customShadowHex;

    bool operator==(const HardwareCursorVisualKey& o) const {
        return preset == o.preset && basePreset == o.basePreset &&
               cursorStyle == o.cursorStyle &&
               trailStyle == o.trailStyle &&
               arrowSizeTenths == o.arrowSizeTenths &&
               arrowOpacityPct == o.arrowOpacityPct &&
               glowStrengthPct == o.glowStrengthPct &&
               glowWidthPct == o.glowWidthPct &&
               shadowOpacityPct == o.shadowOpacityPct &&
               shadowBlurPct == o.shadowBlurPct &&
               scalePct == o.scalePct &&
               capsLockA == o.capsLockA &&
               customColorHex == o.customColorHex &&
               customAccentHex == o.customAccentHex &&
               customGlowColor2Hex == o.customGlowColor2Hex &&
               customTrailHex == o.customTrailHex &&
               customShadowHex == o.customShadowHex;
    }
    bool operator!=(const HardwareCursorVisualKey& o) const { return !(*this == o); }
};

HardwareCursorVisualKey MakeHardwareCursorKey(const AppConfig& cfg, float effectiveScale, bool capsLockA = false) {
    HardwareCursorVisualKey k{};
    k.preset = cfg.preset;
    k.basePreset = cfg.basePreset;
    k.cursorStyle = cfg.cursorStyle;
    k.trailStyle = cfg.trailStyle;
    k.arrowSizeTenths = static_cast<int>(std::lround(cfg.arrowSize * 10.0f));
    k.arrowOpacityPct = static_cast<int>(std::lround(cfg.arrowOpacity * 100.0f));
    k.glowStrengthPct = static_cast<int>(std::lround(cfg.glowStrength * 100.0f));
    k.glowWidthPct = static_cast<int>(std::lround(cfg.glowWidth * 100.0f));
    k.shadowOpacityPct = static_cast<int>(std::lround(cfg.shadowOpacity * 100.0f));
    k.shadowBlurPct = static_cast<int>(std::lround(cfg.shadowBlur * 100.0f));
    k.scalePct = static_cast<int>(std::lround(effectiveScale * 100.0f));
    k.capsLockA = capsLockA;
    k.customColorHex = cfg.customColorHex;
    k.customAccentHex = cfg.customAccentHex;
    k.customGlowColor2Hex = cfg.customGlowColor2Hex;
    k.customTrailHex = cfg.customTrailHex;
    k.customShadowHex = cfg.customShadowHex;
    return k;
}

// Explicitly opt out of Windows 11 EcoQoS and Timer-Resolution Throttling.
// Without this, closing the last visible WS_EX_APPWINDOW (e.g. Settings) causes Win11 to
// ignore timeBeginPeriod(1) and throttle our render thread timer to 15.6ms (~64Hz stutter)!
void DisableProcessPowerThrottling() {
    PROCESS_POWER_THROTTLING_STATE pts{};
    pts.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    pts.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED |
                      PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
    pts.StateMask = 0;
    if (!SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pts, sizeof(pts))) {
        // Fallback for older Windows 10 builds that do not recognize IGNORE_TIMER_RESOLUTION
        pts.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
        pts.StateMask = 0;
        SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pts, sizeof(pts));
    }
}

bool ParseSemverTriplet(const std::string& raw, int out[3]) {
    out[0] = out[1] = out[2] = 0;
    size_t start = 0;
    while (start < raw.size() && (raw[start] == 'v' || raw[start] == 'V' || raw[start] == ' ')) ++start;
    int idx = 0;
    int val = 0;
    bool hasDigit = false;
    for (size_t i = start; i <= raw.size() && idx < 3; ++i) {
        char c = (i < raw.size()) ? raw[i] : '.';
        if (c >= '0' && c <= '9') {
            val = val * 10 + (c - '0');
            hasDigit = true;
        } else if (c == '.' || c == '-' || i == raw.size()) {
            if (!hasDigit) return false;
            out[idx++] = val;
            val = 0;
            hasDigit = false;
            if (c == '-') break;
        } else {
            break;
        }
    }
    return idx >= 2;
}

bool IsVersionNewer(const std::string& remoteTag, const std::string& localVer) {
    int r[3]{}, l[3]{};
    if (!ParseSemverTriplet(remoteTag, r) || !ParseSemverTriplet(localVer, l)) return false;
    for (int i = 0; i < 3; ++i) {
        if (r[i] != l[i]) return r[i] > l[i];
    }
    return false;
}

struct ReleaseAssetInfo {
    std::string tag;
    std::string installerUrl;
    std::string installerSha256Hex;
    std::string portableUrl;
    std::string portableSha256Hex;
    std::string checksumUrl;
    bool draft = false;
    bool prerelease = false;
};

std::wstring Utf8ToWideStr(const std::string& utf8) {
    if (utf8.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (len <= 1) return {};
    std::wstring out(static_cast<size_t>(len - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, out.data(), len);
    return out;
}

bool ExtractJsonStringNear(const std::string& json, size_t startPos, size_t endPos, const char* key, std::string& out) {
    out.clear();
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle, startPos);
    if (pos == std::string::npos || pos >= endPos) return false;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos || pos >= endPos) return false;
    ++pos;
    while (pos < endPos && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) ++pos;
    if (pos >= endPos || json[pos] != '"') return false;
    ++pos;
    std::string val;
    while (pos < endPos && json[pos] != '"') {
        if (json[pos] == '\\' && pos + 1 < endPos) {
            ++pos;
            if (json[pos] == '/' || json[pos] == '\\' || json[pos] == '"') val.push_back(json[pos]);
        } else {
            val.push_back(json[pos]);
        }
        ++pos;
    }
    if (pos >= endPos) return false;
    out = std::move(val);
    return !out.empty();
}

bool ExtractJsonBoolNear(const std::string& json, size_t startPos, size_t endPos, const char* key, bool& out) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle, startPos);
    if (pos == std::string::npos || pos >= endPos) return false;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos || pos >= endPos) return false;
    ++pos;
    while (pos < endPos && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) ++pos;
    if (json.compare(pos, 4, "true") == 0) { out = true; return true; }
    if (json.compare(pos, 5, "false") == 0) { out = false; return true; }
    return false;
}

bool HttpGetHttpsBytes(const std::wstring& url, size_t maxBytes, std::vector<uint8_t>& outBytes, const wchar_t* extraHeader = nullptr) {
    outBytes.clear();
    URL_COMPONENTSW uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256]{};
    wchar_t pathBuf[2048]{};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(hostBuf));
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(pathBuf));
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc) ||
        uc.nScheme != INTERNET_SCHEME_HTTPS || uc.dwHostNameLength == 0) {
        return false;
    }

    HINTERNET hSession = WinHttpOpen(
        L"FluidCursor-Updater/2.4",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (!hSession) return false;

    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));
    WinHttpSetTimeouts(hSession, 8000, 8000, 15000, 45000);

    HINTERNET hConnect = WinHttpConnect(hSession, hostBuf, uc.nPort ? uc.nPort : INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }

    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect, L"GET", pathBuf[0] ? pathBuf : L"/",
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    bool ok = false;
    if (WinHttpSendRequest(hRequest, extraHeader ? extraHeader : WINHTTP_NO_ADDITIONAL_HEADERS,
                           extraHeader ? static_cast<DWORD>(-1) : 0,
                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD statusCode = 0;
        DWORD statusSize = sizeof(statusCode);
        WinHttpQueryHeaders(
            hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
        if (statusCode == 200) {
            ok = true;
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                if (outBytes.size() + avail > maxBytes) {
                    ok = false;
                    break;
                }
                size_t prev = outBytes.size();
                outBytes.resize(prev + avail);
                DWORD read = 0;
                if (!WinHttpReadData(hRequest, outBytes.data() + prev, avail, &read) || read == 0) {
                    outBytes.resize(prev);
                    break;
                }
                outBytes.resize(prev + read);
            }
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok && !outBytes.empty();
}

bool ComputeSha256Hex(const uint8_t* data, size_t len, std::string& outHex) {
    outHex.clear();
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;
    DWORD objLen = 0, cbData = 0, hashLen = 0;
    bool ok = false;
    if (BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cbData, 0) == 0 &&
        BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLen), sizeof(hashLen), &cbData, 0) == 0 &&
        hashLen == 32) {
        std::vector<UCHAR> obj(objLen);
        std::vector<UCHAR> digest(hashLen);
        if (BCryptCreateHash(hAlg, &hHash, obj.data(), objLen, nullptr, 0, 0) == 0) {
            if (BCryptHashData(hHash, const_cast<PUCHAR>(data), static_cast<ULONG>(len), 0) == 0 &&
                BCryptFinishHash(hHash, digest.data(), hashLen, 0) == 0) {
                static constexpr char kHex[] = "0123456789abcdef";
                outHex.reserve(64);
                for (UCHAR b : digest) {
                    outHex.push_back(kHex[b >> 4]);
                    outHex.push_back(kHex[b & 0xF]);
                }
                ok = true;
            }
            BCryptDestroyHash(hHash);
        }
    }
    BCryptCloseAlgorithmProvider(hAlg, 0);
    return ok;
}

bool NormalizeSha256(const std::string& raw, std::string& outHex) {
    std::string s = raw;
    if (s.size() >= 7 && _strnicmp(s.c_str(), "sha256:", 7) == 0) {
        s = s.substr(7);
    }
    if (s.size() != 64) return false;
    for (char& c : s) {
        if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    outHex = std::move(s);
    return true;
}

bool FetchLatestGitHubReleaseInfo(ReleaseAssetInfo& out) {
    out = {};
    std::vector<uint8_t> raw;
    if (!HttpGetHttpsBytes(
            L"https://api.github.com/repos/lyfiiu/FluidCursor/releases/latest",
            1024 * 1024, raw, L"Accept: application/vnd.github+json\r\n")) {
        return false;
    }
    std::string body(reinterpret_cast<const char*>(raw.data()), raw.size());
    size_t assetsPos = body.find("\"assets\"");
    size_t headerEnd = (assetsPos != std::string::npos) ? assetsPos : body.size();
    if (!ExtractJsonStringNear(body, 0, headerEnd, "tag_name", out.tag)) return false;
    ExtractJsonBoolNear(body, 0, headerEnd, "draft", out.draft);
    ExtractJsonBoolNear(body, 0, headerEnd, "prerelease", out.prerelease);

    auto findAsset = [&](const char* assetName, std::string& outUrl, std::string& outDigest) {
        if (assetsPos == std::string::npos) return;
        std::string needle = std::string("\"name\":\"") + assetName + "\"";
        size_t pos = body.find(needle, assetsPos);
        if (pos == std::string::npos) {
            needle = std::string("\"name\": \"") + assetName + "\"";
            pos = body.find(needle, assetsPos);
        }
        if (pos == std::string::npos) return;
        size_t dlPos = body.find("\"browser_download_url\"", pos);
        size_t endLimit = (dlPos != std::string::npos) ? body.find('}', dlPos) : std::string::npos;
        if (endLimit == std::string::npos) {
            endLimit = (dlPos != std::string::npos) ? std::min(body.size(), dlPos + 512) : std::min(body.size(), pos + 4096);
        } else {
            endLimit = std::min(body.size(), endLimit + 1);
        }
        ExtractJsonStringNear(body, pos, endLimit, "browser_download_url", outUrl);
        std::string dig;
        if (ExtractJsonStringNear(body, pos, endLimit, "digest", dig)) {
            NormalizeSha256(dig, outDigest);
        }
    };

    findAsset("FluidCursor-win64-setup.exe", out.installerUrl, out.installerSha256Hex);
    findAsset("FluidCursor-win64-portable.zip", out.portableUrl, out.portableSha256Hex);
    std::string unusedDigest;
    findAsset("SHA256SUMS.txt", out.checksumUrl, unusedDigest);

    // Fallback: parse SHA256SUMS.txt if GitHub API omitted asset.digest
    if (((!out.installerUrl.empty() && out.installerSha256Hex.empty()) ||
         (!out.portableUrl.empty() && out.portableSha256Hex.empty())) &&
        !out.checksumUrl.empty()) {
        std::vector<uint8_t> sumBytes;
        if (HttpGetHttpsBytes(Utf8ToWideStr(out.checksumUrl), 65536, sumBytes)) {
            std::string sumTxt(reinterpret_cast<const char*>(sumBytes.data()), sumBytes.size());
            auto parseHashForFile = [&](const char* filename, std::string& dstHex) {
                if (!dstHex.empty()) return;
                std::istringstream iss(sumTxt);
                std::string line;
                while (std::getline(iss, line)) {
                    if (line.find(filename) == std::string::npos) continue;
                    std::istringstream ls(line);
                    std::string tok;
                    while (ls >> tok) {
                        if (NormalizeSha256(tok, dstHex)) break;
                    }
                    if (!dstHex.empty()) break;
                }
            };
            parseHashForFile("FluidCursor-win64-setup.exe", out.installerSha256Hex);
            parseHashForFile("FluidCursor-win64-portable.zip", out.portableSha256Hex);
        }
    }
    return true;
}

bool VerifyStagedExeProductName(const std::wstring& exePath) {
    DWORD handle = 0;
    DWORD sz = GetFileVersionInfoSizeW(exePath.c_str(), &handle);
    if (sz == 0) return false;
    std::vector<BYTE> buf(sz);
    if (!GetFileVersionInfoW(exePath.c_str(), 0, sz, buf.data())) return false;
    struct LangCp { WORD lang, cp; };
    LangCp* trans = nullptr;
    UINT transLen = 0;
    wchar_t subBlock[128]{};
    if (VerQueryValueW(buf.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&trans), &transLen) &&
        trans && transLen >= sizeof(LangCp)) {
        std::swprintf(subBlock, 128, L"\\StringFileInfo\\%04x%04x\\ProductName", trans[0].lang, trans[0].cp);
    } else {
        wcscpy_s(subBlock, L"\\StringFileInfo\\040904b0\\ProductName");
    }
    wchar_t* prod = nullptr;
    UINT prodLen = 0;
    if (!VerQueryValueW(buf.data(), subBlock, reinterpret_cast<void**>(&prod), &prodLen) || !prod) {
        return false;
    }
    // Inno Setup pads PE VersionInfo strings with trailing spaces to fill its fixed stub slots.
    std::wstring name(prod);
    while (!name.empty() && (name.back() == L' ' || name.back() == L'\t' || name.back() == L'\r' || name.back() == L'\n')) {
        name.pop_back();
    }
    return name == L"FluidCursor";
}

bool IsDirectoryWritable(const std::wstring& dir) {
    std::wstring probe = dir + L"\\.fc_write_probe_" + std::to_wstring(GetCurrentProcessId());
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

void CleanupStaleUpdateArtifacts(const std::wstring& exeDir) {
    namespace fs = std::filesystem;
    std::error_code ec;

    auto cleanPrefixedEntries = [&](const fs::path& dir, const wchar_t* prefix, bool filesOnly) {
        if (!fs::is_directory(dir, ec)) return;
        const size_t prefLen = wcslen(prefix);
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            std::wstring name = entry.path().filename().wstring();
            if (name.size() < prefLen || _wcsnicmp(name.c_str(), prefix, prefLen) != 0) continue;
            if (filesOnly) {
                if (entry.is_regular_file(ec)) fs::remove(entry.path(), ec);
            } else {
                if (entry.is_directory(ec)) fs::remove_all(entry.path(), ec);
            }
        }
    };

    wchar_t tempBuf[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, tempBuf) > 0) {
        fs::path tempDir(tempBuf);
        cleanPrefixedEntries(tempDir, L"FluidCursorUpdate-", false);
        cleanPrefixedEntries(tempDir, L"FluidCursor_uac_helper_", true);
        fs::remove(tempDir / L"FluidCursor_uninstaller.exe", ec);
    }

    if (!exeDir.empty() && IsDirectoryWritable(exeDir)) {
        fs::path appDir(exeDir);
        cleanPrefixedEntries(appDir, L".stage-", false);
        cleanPrefixedEntries(appDir, L".backup-", false);
    }
}

int RunApplyUpdateHelper(DWORD parentPid, const std::wstring& stageDir, const std::wstring& targetDir, bool preserveUIAccess) {
    namespace fs = std::filesystem;
    if (parentPid != 0) {
        HANDLE hParent = OpenProcess(SYNCHRONIZE, FALSE, parentPid);
        if (hParent) {
            WaitForSingleObject(hParent, 15000);
            CloseHandle(hParent);
        }
    }

    const fs::path srcRoot(stageDir);
    const fs::path dstRoot(targetDir);
    const fs::path srcExe = srcRoot / L"FluidCursor.exe";
    const fs::path dstExe = dstRoot / L"FluidCursor.exe";

    if (!fs::exists(srcExe) || !VerifyStagedExeProductName(srcExe.wstring())) {
        return 2;
    }

    // Wait for cursor guardian to release FluidCursor.exe mapping
    for (int attempt = 0; attempt < 40; ++attempt) {
        HANDLE h = CreateFileW(dstExe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            break;
        }
        Sleep(200);
    }

    const fs::path backupDir = dstRoot / (L".backup-" + std::to_wstring(GetTickCount64()));
    std::error_code ec;
    fs::create_directories(backupDir, ec);

    std::vector<std::pair<fs::path, fs::path>> backedUp;
    auto safeReplace = [&](const fs::path& src, const fs::path& dst) -> bool {
        if (fs::is_symlink(dst, ec)) return false;
        fs::create_directories(dst.parent_path(), ec);
        if (fs::exists(dst, ec)) {
            fs::path rel = fs::relative(dst, dstRoot, ec);
            fs::path bak = backupDir / rel;
            fs::create_directories(bak.parent_path(), ec);
            if (!CopyFileW(dst.c_str(), bak.c_str(), FALSE)) return false;
            backedUp.push_back({ dst, bak });
        }
        return CopyFileW(src.c_str(), dst.c_str(), FALSE) != FALSE;
    };

    bool ok = safeReplace(srcExe, dstExe);
    // Update locale catalogs while preserving user's config.json untouched!
    if (ok && fs::is_directory(srcRoot / L"locales", ec)) {
        for (const auto& entry : fs::directory_iterator(srcRoot / L"locales", ec)) {
            if (!entry.is_regular_file(ec) || entry.is_symlink(ec)) continue;
            if (entry.path().extension() != L".json") continue;
            if (!safeReplace(entry.path(), dstRoot / L"locales" / entry.path().filename())) {
                ok = false;
                break;
            }
        }
    }
    // Only seed config.json if the user does not already have one (existing config.json is strictly preserved!)
    if (ok && !fs::exists(dstRoot / L"config.json", ec) && fs::exists(srcRoot / L"config.json", ec)) {
        CopyFileW((srcRoot / L"config.json").c_str(), (dstRoot / L"config.json").c_str(), TRUE);
    }

    // Re-apply UIAccess manifest + local self-signed signature when upgrading a Program Files UIAccess install.
    if (ok && preserveUIAccess && UIAccessInstaller::IsPathInProgramFiles(dstExe.wstring())) {
        if (!UIAccessInstaller::ConfigureUIAccessInPlace(dstExe.wstring())) {
            ok = false;
        }
    }

    if (!ok) {
        for (const auto& [dst, bak] : backedUp) {
            CopyFileW(bak.c_str(), dst.c_str(), FALSE);
        }
        fs::remove_all(backupDir, ec);
        ShowFluentMessageBox(nullptr, L"FluidCursor update failed. Previous files have been restored.", L"FluidCursor", MB_OK | MB_ICONWARNING);
        return 3;
    }

    fs::remove_all(backupDir, ec);

    // Relaunch the newly updated FluidCursor.exe (non-elevated via explorer.exe when elevated/UIAccess)
    if (preserveUIAccess || UIAccessInstaller::IsProcessElevated()) {
        UIAccessInstaller::LaunchNonElevatedViaExplorer(dstExe.wstring(), false);
    } else {
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        std::wstring cmd = L"\"" + dstExe.wstring() + L"\"";
        if (CreateProcessW(dstExe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, dstRoot.c_str(), &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    return 0;
}

struct PendingSample {
    float x;
    float y;
    double t;
};

struct PendingClick {
    bool down;
    float x;
    float y;
    double t;
};

class AppController {
public:
    AppController() {
        LARGE_INTEGER freq{};
        QueryPerformanceFrequency(&freq);
        qpcFreq_ = static_cast<double>(freq.QuadPart);
    }

    double NowSec() const {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        return static_cast<double>(now.QuadPart) / qpcFreq_;
    }

    std::wstring GetExeDirectory() const {
        wchar_t buf[MAX_PATH]{};
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        std::wstring path(buf);
        size_t pos = path.find_last_of(L"\\/");
        return (pos == std::wstring::npos) ? L"." : path.substr(0, pos);
    }

    int Run(HINSTANCE hInstance, const std::wstring& previewOutPath, const std::wstring& shapesOutPath, const std::wstring& recoveryOutPath, bool openSettingsOnStart) {
        hInstance_ = hInstance;
        uiAccessActive_ = CursorGuard::IsCurrentProcessUIAccess();
        std::wstring cfgPath = ConfigManager::ResolveConfigPath(GetExeDirectory());
        configMgr_ = std::make_unique<ConfigManager>(cfgPath);
        configMgr_->Load();
        fc::i18n::Init(std::filesystem::path(GetExeDirectory()) / L"locales");
        fc::i18n::Select(configMgr_->Get().language);
        SetFluentThemeMode(static_cast<int>(configMgr_->Get().uiTheme));
        SetFluentDialogButtonLabels(
            fc::i18n::Tr(L"OK"), fc::i18n::Tr(L"Yes"),
            fc::i18n::Tr(L"No"), fc::i18n::Tr(L"Cancel"));

        // Offline GPU visual verification modes
        if (!previewOutPath.empty() || !shapesOutPath.empty() || !recoveryOutPath.empty()) {
            D3DRenderer renderer;
            if (!renderer.InitializeDeviceOnly()) return 2;
            bool ok = true;
            if (!previewOutPath.empty()) {
                ok = ok && renderer.RenderVerificationSheet(previewOutPath, configMgr_->Get());
            }
            if (!shapesOutPath.empty()) {
                ok = ok && renderer.RenderShapesShowcase(shapesOutPath, configMgr_->Get());
            }
            if (!recoveryOutPath.empty()) {
                ok = ok && renderer.RenderRecoveryShowcase(recoveryOutPath, configMgr_->Get());
            }
            renderer.Shutdown();
            return ok ? 0 : 3;
        }

        // Single-instance check: re-launching FluidCursor.exe when already running focuses/opens Settings!
        // (Acts as a zero-friction safety hatch if the user enabled "Hide Tray Icon".)
        HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\FluidCursor_SingleInstance_Mutex");
        if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
            if (mutex) CloseHandle(mutex);
            if (HWND existing = FindWindowW(L"FluidCursorHostWindowClass", nullptr)) {
                PostMessageW(existing, WM_APP_OPEN_SETTINGS, 0, 0);
            }
            return 0;
        }

        SetProcessShutdownParameters(0x3FF, SHUTDOWN_NORETRY);
        DisableProcessPowerThrottling();

        SpawnCursorGuardian();

        wakeEvent_ = CreateEventW(nullptr, FALSE, TRUE, nullptr);
        stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);

        if (!CreateHostWindow()) {
            CloseHandle(stopEvent_);
            CloseHandle(wakeEvent_);
            CloseHandle(mutex);
            return 1;
        }

        if (!tray_.Initialize(hostHwnd_, !configMgr_->Get().hideTrayIcon)) {
            DestroyWindow(hostHwnd_);
            CloseHandle(stopEvent_);
            CloseHandle(wakeEvent_);
            CloseHandle(mutex);
            return 1;
        }

        RegisterRawMouseInput();
        ApplyLiveWindowPolicies(configMgr_->Get(), true);

        running_.store(true, std::memory_order_release);
        renderThread_ = std::thread(&AppController::RenderThreadMain, this);

        // Consume one-shot post-UIAccess-install flags dropped by elevated installer before shell launch
        bool expectUIAccessNotice = false;
        {
            wchar_t tmpDir[MAX_PATH]{};
            if (GetTempPathW(MAX_PATH, tmpDir) > 0) {
                std::wstring flagPath = std::wstring(tmpDir) + L"FluidCursor_open_settings.flag";
                if (GetFileAttributesW(flagPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
                    DeleteFileW(flagPath.c_str());
                    openSettingsOnStart = true;
                }
                std::wstring expectPath = std::wstring(tmpDir) + L"FluidCursor_expect_uiaccess.flag";
                if (GetFileAttributesW(expectPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
                    DeleteFileW(expectPath.c_str());
                    expectUIAccessNotice = true;
                }
            }
        }

        // Best-effort cleanup of leftover temporary update/UAC helper artifacts from prior upgrades
        {
            std::wstring exeDirCopy = GetExeDirectory();
            std::thread([exeDirCopy]() {
                Sleep(3000);
                CleanupStaleUpdateArtifacts(exeDirCopy);
            }).detach();
        }

        if (openSettingsOnStart) {
            OpenSettingsWindow();
        }
        if (expectUIAccessNotice && !uiAccessActive_) {
            HWND parent = settingsUI_.IsOpen() ? settingsUI_.Handle() : hostHwnd_;
            std::wstring diag = fc::i18n::Tr(L"FluidCursor was signed and installed to Program Files, but Windows did not grant UIAccess permission on restart.");
            diag += L"\n\n";
            if (!UIAccessInstaller::IsUacLuaEnabled()) {
                diag += fc::i18n::Tr(L"Detected cause: Windows UAC (EnableLUA) is disabled in the registry. Windows does not grant TokenUIAccess while EnableLUA is 0.");
            } else if (UIAccessInstaller::IsProcessElevated()) {
                diag += fc::i18n::Tr(L"Detected cause: FluidCursor started with an elevated administrator token. Remove \"Run as administrator\" compatibility settings and launch normally.");
            } else {
                diag += fc::i18n::Tr(L"Check whether UAC is disabled, \"Run as administrator\" is checked on FluidCursor.exe, or Group Policy restricts UIAccess applications.");
            }
            ShowFluentMessageBox(parent, diag.c_str(), fc::i18n::Tr(L"System UI overlay did not activate"), MB_OK | MB_ICONWARNING);
        }

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (settingsUI_.IsOpen() && IsDialogMessageW(settingsUI_.Handle(), &msg)) {
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        settingsUI_.Close();
        capsIndicator_.Shutdown();

        running_.store(false, std::memory_order_release);
        SetEvent(stopEvent_);
        SetEvent(wakeEvent_);
        if (renderThread_.joinable()) {
            renderThread_.join();
        }

        UnregisterHotKey(hostHwnd_, HOTKEY_TOGGLE_ID);
        UnregisterHotKey(hostHwnd_, HOTKEY_SETTINGS_ID);
        tray_.Shutdown();
        DestroyWindow(hostHwnd_);
        CloseHandle(stopEvent_);
        CloseHandle(wakeEvent_);
        CloseHandle(mutex);

        CursorGuard::EmergencyRestoreSystemCursors();
        return 0;
    }

private:
    static bool TrySpawnGuardianViaExplorerShell(const wchar_t* exePath, const wchar_t* args) {
        IShellWindows* psw = nullptr;
        if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&psw))) || !psw) {
            return false;
        }
        bool launched = false;
        VARIANT vEmpty{};
        VariantInit(&vEmpty);
        long hwndDesk = 0;
        IDispatch* pDisp = nullptr;
        if (SUCCEEDED(psw->FindWindowSW(&vEmpty, &vEmpty, SWC_DESKTOP, &hwndDesk, SWFO_NEEDDISPATCH, &pDisp)) && pDisp) {
            IServiceProvider* psp = nullptr;
            if (SUCCEEDED(pDisp->QueryInterface(IID_PPV_ARGS(&psp))) && psp) {
                IShellBrowser* psb = nullptr;
                if (SUCCEEDED(psp->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&psb))) && psb) {
                    IShellView* psv = nullptr;
                    if (SUCCEEDED(psb->QueryActiveShellView(&psv)) && psv) {
                        IDispatch* pViewDisp = nullptr;
                        if (SUCCEEDED(psv->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARGS(&pViewDisp))) && pViewDisp) {
                            IShellFolderViewDual* psfvd = nullptr;
                            if (SUCCEEDED(pViewDisp->QueryInterface(IID_PPV_ARGS(&psfvd))) && psfvd) {
                                IDispatch* pAppDisp = nullptr;
                                if (SUCCEEDED(psfvd->get_Application(&pAppDisp)) && pAppDisp) {
                                    IShellDispatch2* psd = nullptr;
                                    if (SUCCEEDED(pAppDisp->QueryInterface(IID_PPV_ARGS(&psd))) && psd) {
                                        BSTR bFile = SysAllocString(exePath);
                                        VARIANT vArgs{}, vDir{}, vOp{}, vShow{};
                                        VariantInit(&vArgs); VariantInit(&vDir); VariantInit(&vOp); VariantInit(&vShow);
                                        vArgs.vt = VT_BSTR; vArgs.bstrVal = SysAllocString(args);
                                        vOp.vt = VT_BSTR;   vOp.bstrVal = SysAllocString(L"open");
                                        vShow.vt = VT_I4;   vShow.lVal = SW_HIDE;
                                        if (bFile && SUCCEEDED(psd->ShellExecute(bFile, vArgs, vDir, vOp, vShow))) {
                                            launched = true;
                                        }
                                        if (bFile) SysFreeString(bFile);
                                        VariantClear(&vArgs); VariantClear(&vDir); VariantClear(&vOp); VariantClear(&vShow);
                                        psd->Release();
                                    }
                                    pAppDisp->Release();
                                }
                                psfvd->Release();
                            }
                            pViewDisp->Release();
                        }
                        psv->Release();
                    }
                    psb->Release();
                }
                psp->Release();
            }
            pDisp->Release();
        }
        psw->Release();
        return launched;
    }

    void SpawnCursorGuardian() const {
        wchar_t exePath[MAX_PATH]{};
        if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) == 0) return;
        const DWORD selfPid = GetCurrentProcessId();
        const std::wstring args = L"--cursor-guardian " + std::to_wstring(selfPid);
        std::wstring cmdLine = L"\"";
        cmdLine += exePath;
        cmdLine += L"\" ";
        cmdLine += args;

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
        cmdBuf.push_back(L'\0');

        // Tier 1: Break away from any parent Windows Job Object (e.g. launcher/terminal/script)
        // so killing the parent's Job Object never kills --cursor-guardian before it restores cursors.
        const DWORD baseFlags = CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS | CREATE_NEW_PROCESS_GROUP;
        if (CreateProcessW(
                exePath,
                cmdBuf.data(),
                nullptr, nullptr, FALSE,
                baseFlags | CREATE_BREAKAWAY_FROM_JOB,
                nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            return;
        }

        // Tier 2: When inside a strict non-breakaway Job Object at medium integrity, ask the
        // desktop Explorer shell (IShellDispatch2) to launch the guardian outside our Job Object.
        BOOL inJob = FALSE;
        if (IsProcessInJob(GetCurrentProcess(), nullptr, &inJob) && inJob &&
            !uiAccessActive_ && !IsUserAnAdmin()) {
            if (TrySpawnGuardianViaExplorerShell(exePath, args.c_str())) {
                return;
            }
        }

        // Tier 3: Standard guardian launch fallback
        cmdBuf.assign(cmdLine.begin(), cmdLine.end());
        cmdBuf.push_back(L'\0');
        if (CreateProcessW(
                exePath,
                cmdBuf.data(),
                nullptr, nullptr, FALSE,
                baseFlags,
                nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }

    bool CreateHostWindow() {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = StaticHostWndProc;
        wc.hInstance = hInstance_;
        wc.lpszClassName = L"FluidCursorHostWindowClass";
        RegisterClassExW(&wc);

        hostHwnd_ = CreateWindowExW(
            0,
            wc.lpszClassName,
            L"FluidCursorHost",
            WS_OVERLAPPEDWINDOW,
            0, 0, 0, 0,
            nullptr, nullptr, hInstance_, this);
        if (hostHwnd_) {
            // Allow normal-IL re-launches to open Settings across UIPI when running with UIAccess
            ChangeWindowMessageFilterEx(hostHwnd_, WM_APP_OPEN_SETTINGS, MSGFLT_ALLOW, nullptr);
            ChangeWindowMessageFilterEx(hostHwnd_, WM_CLOSE, MSGFLT_ALLOW, nullptr);
        }
        return hostHwnd_ != nullptr;
    }

    void ApplyHotkeys(const AppConfig& cfg) {
        if (!hostHwnd_) return;
        UnregisterHotKey(hostHwnd_, HOTKEY_TOGGLE_ID);
        UnregisterHotKey(hostHwnd_, HOTKEY_SETTINGS_ID);
        toggleHotkeyConflict_ = false;
        settingsHotkeyConflict_ = false;
        if (!cfg.enableHotkeys) {
            settingsUI_.SetHotkeyConflicts(false, false);
            return;
        }

        UINT mods = 0, vk = 0;
        if (ConfigManager::ParseHotkeySpec(cfg.toggleHotkey, mods, vk)) {
            toggleHotkeyConflict_ = !RegisterHotKey(hostHwnd_, HOTKEY_TOGGLE_ID, mods, vk);
        }
        if (ConfigManager::ParseHotkeySpec(cfg.settingsHotkey, mods, vk)) {
            settingsHotkeyConflict_ = !RegisterHotKey(hostHwnd_, HOTKEY_SETTINGS_ID, mods, vk);
        }
        settingsUI_.SetHotkeyConflicts(toggleHotkeyConflict_, settingsHotkeyConflict_);
    }

    bool TryRegisterSingleHotkey(bool isSettingsHotkey, const std::string& newSpec) {
        if (!hostHwnd_) return true;
        UINT mods = 0, vk = 0;
        if (!ConfigManager::ParseHotkeySpec(newSpec, mods, vk)) return false;

        const int id = isSettingsHotkey ? HOTKEY_SETTINGS_ID : HOTKEY_TOGGLE_ID;
        UnregisterHotKey(hostHwnd_, id);
        const bool ok = (RegisterHotKey(hostHwnd_, id, mods, vk) != FALSE);
        if (!ok) {
            // Restore previous working hotkey so the user never loses their active shortcut
            AppConfig curCfg{};
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                curCfg = configMgr_->Get();
            }
            const std::string& prevSpec = isSettingsHotkey ? curCfg.settingsHotkey : curCfg.toggleHotkey;
            UINT pMods = 0, pVk = 0;
            if (ConfigManager::ParseHotkeySpec(prevSpec, pMods, pVk)) {
                RegisterHotKey(hostHwnd_, id, pMods, pVk);
            }
        }
        return ok;
    }

    void ApplyLiveWindowPolicies(const AppConfig& cfg, bool forceAll = false) {
        SetFluentThemeMode(static_cast<int>(cfg.uiTheme));
        const bool langChanged = forceAll || (cfg.language != appliedLang_);
        if (langChanged) {
            fc::i18n::Select(cfg.language);
            SetFluentDialogButtonLabels(
                fc::i18n::Tr(L"OK"), fc::i18n::Tr(L"Yes"),
                fc::i18n::Tr(L"No"), fc::i18n::Tr(L"Cancel"));
            appliedLang_ = cfg.language;
            capsIndicator_.RefreshLanguage();
        }

        const bool hotkeyChanged = forceAll ||
            (cfg.enableHotkeys != appliedEnableHotkeys_) ||
            (cfg.toggleHotkey != appliedToggleHotkey_) ||
            (cfg.settingsHotkey != appliedSettingsHotkey_);
        if (hotkeyChanged) {
            ApplyHotkeys(cfg);
            appliedEnableHotkeys_ = cfg.enableHotkeys;
            appliedToggleHotkey_ = cfg.toggleHotkey;
            appliedSettingsHotkey_ = cfg.settingsHotkey;
        }

        const bool en = userEnabled_.load(std::memory_order_acquire);
        const std::wstring tipLabel = cfg.FormatActivePresetLabel();
        const bool trayChanged = forceAll || langChanged ||
            (cfg.hideTrayIcon != appliedHideTray_) ||
            (en != appliedEnabled_) ||
            (tipLabel != appliedTrayTipLabel_);
        if (trayChanged) {
            ApplyTrayVisibility(cfg);
            appliedHideTray_ = cfg.hideTrayIcon;
            appliedEnabled_ = en;
            appliedTrayTipLabel_ = tipLabel;
        }

        const bool capsChanged = forceAll ||
            (cfg.capsLockIndicator != appliedCapsEnabled_) ||
            (cfg.capsLockIndicatorPos != appliedCapsPos_) ||
            (cfg.excludeFromCapture != appliedExcludeCap_);
        if (capsChanged) {
            capsIndicator_.Configure(hInstance_, cfg.capsLockIndicator, cfg.capsLockIndicatorPos, cfg.excludeFromCapture);
            appliedCapsEnabled_ = cfg.capsLockIndicator;
            appliedCapsPos_ = cfg.capsLockIndicatorPos;
            appliedExcludeCap_ = cfg.excludeFromCapture;
        }
    }

    void LaunchStagedUpdateAndExit() {
        StagedUpdateKind kind = StagedUpdateKind::None;
        std::wstring stageDir;
        std::wstring installerPath;
        bool needsElevation = false;
        bool preserveUIAccess = false;
        {
            std::lock_guard<std::mutex> lk(updateMutex_);
            kind = stagedUpdateKind_;
            stageDir = stagedUpdateDir_;
            installerPath = stagedInstallerPath_;
            needsElevation = stagedNeedsElevation_;
            preserveUIAccess = stagedPreserveUIAccess_;
        }
        const std::wstring targetDir = GetExeDirectory();
        HWND parent = settingsUI_.IsOpen() ? settingsUI_.Handle() : hostHwnd_;

        if (kind == StagedUpdateKind::SetupInstaller) {
            if (installerPath.empty() || GetFileAttributesW(installerPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
                tray_.updateState = UpdateState::Idle;
                return;
            }
            std::wstring mergeTasks;
            mergeTasks += TrayUI::IsAutoStartEnabled() ? L"autostart" : L"!autostart";
            mergeTasks += L",";
            mergeTasks += (uiAccessActive_ && UIAccessInstaller::IsPathInProgramFiles(targetDir)) ? L"uiaccess" : L"!uiaccess";

            std::wstring params =
                L"/SILENT /SUPPRESSMSGBOXES /NORESTART /SP- /CLOSEAPPLICATIONS "
                L"/DIR=\"" + targetDir + L"\" "
                L"/MERGETASKS=\"" + mergeTasks + L"\"";

            SHELLEXECUTEINFOW sei{};
            sei.cbSize = sizeof(sei);
            sei.hwnd = parent;
            sei.lpVerb = L"runas";
            sei.lpFile = installerPath.c_str();
            sei.lpParameters = params.c_str();
            sei.lpDirectory = stageDir.c_str();
            sei.nShow = SW_SHOWNORMAL;
            if (ShellExecuteExW(&sei)) {
                PostQuitMessage(0);
            }
            return;
        }

        if (kind != StagedUpdateKind::PortableZip || stageDir.empty()) return;
        const std::wstring stageExe = stageDir + L"\\FluidCursor.exe";
        if (GetFileAttributesW(stageExe.c_str()) == INVALID_FILE_ATTRIBUTES) {
            tray_.updateState = UpdateState::Idle;
            return;
        }
        std::wstring args = L"--apply-update " +
                            std::to_wstring(GetCurrentProcessId()) +
                            L" \"" + stageDir + L"\" \"" + targetDir + L"\"";
        if (preserveUIAccess) {
            args += L" --preserve-uiaccess";
        }
        if (needsElevation) {
            SHELLEXECUTEINFOW sei{};
            sei.cbSize = sizeof(sei);
            sei.hwnd = parent;
            sei.lpVerb = L"runas";
            sei.lpFile = stageExe.c_str();
            sei.lpParameters = args.c_str();
            sei.lpDirectory = stageDir.c_str();
            sei.nShow = SW_HIDE;
            if (ShellExecuteExW(&sei)) {
                PostQuitMessage(0);
            }
            return;
        }
        std::wstring cmd = L"\"" + stageExe + L"\" " + args;
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(stageExe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, stageDir.c_str(), &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            PostQuitMessage(0);
        }
    }

    void CheckForUpdatesAsync() {
        if (tray_.updateState == UpdateState::Ready) {
            LaunchStagedUpdateAndExit();
            return;
        }
        if (updateCheckInFlight_.exchange(true)) return;
        PostMessageW(hostHwnd_, WM_APP_UPDATE_STATE, static_cast<WPARAM>(UpdateState::Checking), 0);

        const std::wstring exeDir = GetExeDirectory();
        const bool installedBySetup = UIAccessInstaller::IsInstalledBySetup(exeDir);
        const bool needsElevation = installedBySetup || uiAccessActive_ || !IsDirectoryWritable(exeDir);
        const bool preserveUIAccess = uiAccessActive_ && UIAccessInstaller::IsPathInProgramFiles(exeDir);

        std::thread([this, exeDir, needsElevation, preserveUIAccess]() {
            auto resetIdle = [&]() {
                PostMessageW(hostHwnd_, WM_APP_UPDATE_STATE, static_cast<WPARAM>(UpdateState::Idle), 0);
                updateCheckInFlight_.store(false);
            };

            ReleaseAssetInfo rel{};
            bool ok = FetchLatestGitHubReleaseInfo(rel);
            HWND parent = settingsUI_.IsOpen() ? settingsUI_.Handle() : nullptr;
            if (!ok) {
                resetIdle();
                int ans = ShowFluentMessageBox(
                    parent,
                    fc::i18n::Tr(L"Could not connect to GitHub Releases. Check your network or proxy.\n\nOpen the releases page in your browser?"),
                    fc::i18n::Tr(L"Check for updates"),
                    MB_YESNO | MB_ICONINFORMATION);
                if (ans == IDYES) {
                    ShellExecuteW(nullptr, L"open", L"https://github.com/lyfiiu/FluidCursor/releases/latest", nullptr, nullptr, SW_SHOWNORMAL);
                }
                return;
            }

            if (rel.draft || rel.prerelease || !IsVersionNewer(rel.tag, kAppVersionA)) {
                resetIdle();
                std::wstring msg = std::wstring(fc::i18n::Tr(L"You have the latest version (v")) + kAppVersionW + L"）。";
                ShowFluentMessageBox(parent, msg.c_str(), fc::i18n::Tr(L"Check for updates"), MB_OK | MB_ICONINFORMATION);
                return;
            }

            const bool useInstaller = needsElevation && !rel.installerUrl.empty() && !rel.installerSha256Hex.empty();
            const bool usePortableZip = !useInstaller && !rel.portableUrl.empty() && !rel.portableSha256Hex.empty();
            std::wstring wTag = Utf8ToWideStr(rel.tag);

            if (useInstaller || usePortableZip) {
                std::wstring msg = std::wstring(fc::i18n::Tr(L"New version found ")) + wTag +
                                   fc::i18n::Tr(L" (current version v") + kAppVersionW +
                                   fc::i18n::Tr(L").\n\nDownload and install now (your config.json will be preserved)?\nClick No to open GitHub Releases instead.");
                int ans = ShowFluentMessageBox(parent, msg.c_str(), fc::i18n::Tr(L"New version available"), MB_YESNOCANCEL | MB_ICONINFORMATION);
                if (ans == IDNO) {
                    resetIdle();
                    ShellExecuteW(nullptr, L"open", L"https://github.com/lyfiiu/FluidCursor/releases/latest", nullptr, nullptr, SW_SHOWNORMAL);
                    return;
                }
                if (ans != IDYES) {
                    resetIdle();
                    return;
                }

                PostMessageW(hostHwnd_, WM_APP_UPDATE_STATE, static_cast<WPARAM>(UpdateState::Downloading), 0);

                namespace fs = std::filesystem;
                std::error_code ec;
                wchar_t tempBuf[MAX_PATH]{};
                fs::path stageRoot = (GetTempPathW(MAX_PATH, tempBuf) > 0) ? fs::path(tempBuf) : fs::path(exeDir);
                fs::path stageDir = stageRoot / (L"FluidCursorUpdate-" + std::to_wstring(GetTickCount64()));
                bool stagedOk = false;
                fs::path stagedInstaller;

                if (useInstaller) {
                    std::vector<uint8_t> exeBytes;
                    std::string actualSha;
                    bool verified = HttpGetHttpsBytes(Utf8ToWideStr(rel.installerUrl), 64u * 1024u * 1024u, exeBytes) &&
                                    ComputeSha256Hex(exeBytes.data(), exeBytes.size(), actualSha) &&
                                    actualSha == rel.installerSha256Hex;
                    if (verified) {
                        fs::create_directories(stageDir, ec);
                        stagedInstaller = stageDir / L"FluidCursor-win64-setup.exe";
                        std::ofstream ofs(stagedInstaller, std::ios::binary);
                        if (ofs.is_open()) {
                            ofs.write(reinterpret_cast<const char*>(exeBytes.data()), static_cast<std::streamsize>(exeBytes.size()));
                            ofs.close();
                            if (VerifyStagedExeProductName(stagedInstaller.wstring())) {
                                stagedOk = true;
                            }
                        }
                    }
                } else {
                    std::vector<uint8_t> zipBytes;
                    std::string actualSha;
                    bool verified = HttpGetHttpsBytes(Utf8ToWideStr(rel.portableUrl), 32u * 1024u * 1024u, zipBytes) &&
                                    ComputeSha256Hex(zipBytes.data(), zipBytes.size(), actualSha) &&
                                    actualSha == rel.portableSha256Hex;
                    if (verified) {
                        fs::create_directories(stageDir, ec);
                        fs::path zipPath = stageDir / L"release.zip";
                        std::ofstream ofs(zipPath, std::ios::binary);
                        if (ofs.is_open()) {
                            ofs.write(reinterpret_cast<const char*>(zipBytes.data()), static_cast<std::streamsize>(zipBytes.size()));
                            ofs.close();
                            // Extract via Windows built-in System32 tar.exe (zero .NET / PowerShell policy dependencies)
                            wchar_t sysDir[MAX_PATH]{};
                            GetSystemDirectoryW(sysDir, MAX_PATH);
                            std::wstring tarExe = std::wstring(sysDir) + L"\\tar.exe";
                            std::wstring cmd = L"\"" + tarExe + L"\" -xf \"" + zipPath.wstring() + L"\" -C \"" + stageDir.wstring() + L"\"";
                            STARTUPINFOW si{};
                            si.cb = sizeof(si);
                            PROCESS_INFORMATION pi{};
                            if (CreateProcessW(tarExe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, stageDir.c_str(), &si, &pi)) {
                                WaitForSingleObject(pi.hProcess, 30000);
                                DWORD exitCode = 1;
                                GetExitCodeProcess(pi.hProcess, &exitCode);
                                CloseHandle(pi.hThread);
                                CloseHandle(pi.hProcess);
                                fs::remove(zipPath, ec);
                                if (exitCode == 0 && VerifyStagedExeProductName((stageDir / L"FluidCursor.exe").wstring())) {
                                    stagedOk = true;
                                }
                            }
                        }
                    }
                }

                if (!stagedOk) {
                    fs::remove_all(stageDir, ec);
                    resetIdle();
                    int openAns = ShowFluentMessageBox(
                        parent,
                        fc::i18n::Tr(L"Update download or verification failed. Open GitHub Releases in your browser instead?"),
                        fc::i18n::Tr(L"Check for updates"),
                        MB_YESNO | MB_ICONWARNING);
                    if (openAns == IDYES) {
                        ShellExecuteW(nullptr, L"open", L"https://github.com/lyfiiu/FluidCursor/releases/latest", nullptr, nullptr, SW_SHOWNORMAL);
                    }
                    return;
                }

                {
                    std::lock_guard<std::mutex> lk(updateMutex_);
                    stagedUpdateKind_ = useInstaller ? StagedUpdateKind::SetupInstaller : StagedUpdateKind::PortableZip;
                    stagedUpdateDir_ = stageDir.wstring();
                    stagedInstallerPath_ = stagedInstaller.wstring();
                    stagedNeedsElevation_ = needsElevation;
                    stagedPreserveUIAccess_ = preserveUIAccess;
                }
                PostMessageW(hostHwnd_, WM_APP_UPDATE_STATE, static_cast<WPARAM>(UpdateState::Ready), 0);
                updateCheckInFlight_.store(false);

                // Automatically launch the verified upgrade now that the user confirmed download & install.
                // If elevation is cancelled, UpdateState::Ready stays in the tray menu for one-click retry.
                PostMessageW(hostHwnd_, WM_COMMAND, CMD_UPDATE_RESTART, 0);
                return;
            }

            resetIdle();
            std::wstring msg = std::wstring(fc::i18n::Tr(L"New version found ")) + wTag +
                               fc::i18n::Tr(L" (current version v") + kAppVersionW +
                               fc::i18n::Tr(L").\n\nOpen GitHub Releases to download it?");
            int ans = ShowFluentMessageBox(parent, msg.c_str(), fc::i18n::Tr(L"New version available"), MB_YESNO | MB_ICONINFORMATION);
            if (ans == IDYES) {
                ShellExecuteW(nullptr, L"open", L"https://github.com/lyfiiu/FluidCursor/releases/latest", nullptr, nullptr, SW_SHOWNORMAL);
            }
        }).detach();
    }

    void NotifyDisplayChanged() {
        displayDirty_.store(true, std::memory_order_seq_cst);
        if (wakeEvent_) {
            SetEvent(wakeEvent_);
        }
    }

    void RegisterRawMouseInput() {
        RAWINPUTDEVICE mouseRid{};
        mouseRid.usUsagePage = 0x01; // HID_USAGE_PAGE_GENERIC
        mouseRid.usUsage = 0x02;     // HID_USAGE_GENERIC_MOUSE
        mouseRid.dwFlags = RIDEV_INPUTSINK;
        mouseRid.hwndTarget = hostHwnd_;
        RegisterRawInputDevices(&mouseRid, 1, sizeof(mouseRid));

        // Separately subscribe to HID Digitizer & Pen tablets (#111: GAOMON / Wacom / Huion / Surface Pen)
        // so pen motion tracks smoothly at native report rate or gracefully restores the native cursor
        // whenever Windows Ink suppresses GetCursorPos updates during hover.
        RAWINPUTDEVICE penRids[2]{};
        penRids[0].usUsagePage = 0x0D; // HID_USAGE_PAGE_DIGITIZER
        penRids[0].usUsage = 0x01;     // External Digitizer (pen tablets)
        penRids[0].dwFlags = RIDEV_INPUTSINK;
        penRids[0].hwndTarget = hostHwnd_;
        penRids[1].usUsagePage = 0x0D; // HID_USAGE_PAGE_DIGITIZER
        penRids[1].usUsage = 0x02;     // Integrated / HID Pen
        penRids[1].dwFlags = RIDEV_INPUTSINK;
        penRids[1].hwndTarget = hostHwnd_;
        RegisterRawInputDevices(penRids, 2, sizeof(penRids[0]));
    }

    bool IsDigitizerPenDevice(HANDLE hDevice) {
        if (!hDevice) return false;
        for (size_t i = 0; i < hidPenCacheCount_; ++i) {
            if (hidPenCache_[i].hDevice == hDevice) {
                return hidPenCache_[i].isPen;
            }
        }
        RID_DEVICE_INFO di{};
        di.cbSize = sizeof(di);
        UINT sz = sizeof(di);
        bool isPen = false;
        if (GetRawInputDeviceInfoW(hDevice, RIDI_DEVICEINFO, &di, &sz) != static_cast<UINT>(-1)) {
            isPen = (di.dwType == RIM_TYPEHID) &&
                    (di.hid.usUsagePage == 0x0D) &&
                    (di.hid.usUsage == 0x01 || di.hid.usUsage == 0x02);
        }
        if (hidPenCacheCount_ >= hidPenCache_.size()) {
            hidPenCacheCount_ = 0;
        }
        hidPenCache_[hidPenCacheCount_++] = { hDevice, isPen };
        return isPen;
    }

    void HandleRawInput(HRAWINPUT hRaw) {
        UINT size = 0;
        if (GetRawInputData(hRaw, RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER)) != 0 || size == 0) {
            return;
        }
        alignas(RAWINPUT) BYTE stackBuf[64];
        BYTE* bufPtr = stackBuf;
        if (size > sizeof(stackBuf)) {
            if (size > rawBuf_.size()) rawBuf_.resize(size);
            bufPtr = rawBuf_.data();
        }
        if (GetRawInputData(hRaw, RID_INPUT, bufPtr, &size, sizeof(RAWINPUTHEADER)) != size) {
            return;
        }

        const auto* raw = reinterpret_cast<const RAWINPUT*>(bufPtr);
        if (raw->header.dwType == RIM_TYPEHID) {
            if (!IsDigitizerPenDevice(raw->header.hDevice)) return;
            POINT pt{};
            if (!GetCursorPos(&pt)) return;
            const size_t hidOff = offsetof(RAWINPUT, data.hid.bRawData);
            const size_t availBytes = (size > hidOff) ? (size - hidOff) : 0;
            const size_t reportBytes = std::min<size_t>(
                availBytes,
                static_cast<size_t>(raw->data.hid.dwSizeHid) * static_cast<size_t>(raw->data.hid.dwCount));
            const uint64_t hash = fc::HashRawHidBytes(raw->data.hid.bRawData, reportBytes);
            const ULONGLONG nowMs = GetTickCount64();
            const double now = NowSec();

            const fc::PenReportResult penRes = penTracker_.OnPenHidReport(pt, hash, nowMs);
            penFallbackUntilMs_.store(penTracker_.FallbackUntilMs(), std::memory_order_release);

            bool wake = penRes.wake;
            if (penRes.pushSample) {
                const bool tipDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
                std::lock_guard<std::mutex> lk(inputMutex_);
                pendingSamples_.push_back({ static_cast<float>(pt.x) + 0.5f, static_cast<float>(pt.y) + 0.5f, now });
                if (pendingSamples_.size() > 256) {
                    pendingSamples_.erase(pendingSamples_.begin(), pendingSamples_.begin() + 128);
                }
                if (tipDown != penTipDown_) {
                    penTipDown_ = tipDown;
                    pendingClicks_.push_back({ tipDown, static_cast<float>(pt.x) + 0.5f, static_cast<float>(pt.y) + 0.5f, now });
                }
                wake = true;
            } else if (penRes.fallbackActive) {
                penTipDown_ = false;
            }
            if (wake) {
                SetEvent(wakeEvent_);
            }
            return;
        }
        if (raw->header.dwType != RIM_TYPEMOUSE) return;

        const RAWMOUSE& m = raw->data.mouse;
        POINT pt{};
        if (!GetCursorPos(&pt)) return;
        double now = NowSec();
        const ULONGLONG nowMs = GetTickCount64();

        bool wake = fc::IsMiddleButtonEvent(m.usButtonFlags);
        if (penTracker_.OnMouseEvent(m.ulExtraInformation, m.lLastX, m.lLastY, m.usButtonFlags, nowMs)) {
            penTipDown_ = false;
            if (penFallbackUntilMs_.exchange(0, std::memory_order_acq_rel) != 0) {
                wake = true;
            }
        }
        {
            std::lock_guard<std::mutex> lk(inputMutex_);
            if (m.lLastX != 0 || m.lLastY != 0 || (m.usFlags & MOUSE_MOVE_ABSOLUTE) != 0) {
                pendingSamples_.push_back({ static_cast<float>(pt.x) + 0.5f, static_cast<float>(pt.y) + 0.5f, now });
                if (pendingSamples_.size() > 256) {
                    pendingSamples_.erase(pendingSamples_.begin(), pendingSamples_.begin() + 128);
                }
                wake = true;
            }
            if (m.usButtonFlags & (RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_DOWN)) {
                pendingClicks_.push_back({ true, static_cast<float>(pt.x) + 0.5f, static_cast<float>(pt.y) + 0.5f, now });
                wake = true;
            }
            if (m.usButtonFlags & (RI_MOUSE_LEFT_BUTTON_UP | RI_MOUSE_RIGHT_BUTTON_UP)) {
                pendingClicks_.push_back({ false, static_cast<float>(pt.x) + 0.5f, static_cast<float>(pt.y) + 0.5f, now });
                wake = true;
            }
        }
        if (fc::IsMiddleButtonEvent(m.usButtonFlags)) {
            // The app may install its pan cursor after our Raw Input message.
            // Arm a short, bounded poll; middle clicks are not click pulses.
            ULONGLONG untilMs = middleCursorPollUntilMs_.load(std::memory_order_relaxed);
            const ULONGLONG nextUntilMs = fc::ExtendMiddleCursorPollDeadline(untilMs, GetTickCount64());
            while (untilMs < nextUntilMs &&
                   !middleCursorPollUntilMs_.compare_exchange_weak(
                       untilMs, nextUntilMs, std::memory_order_release, std::memory_order_relaxed)) {
            }
        }
        if (wake) {
            // Signal even while the renderer is busy: an auto-reset wake arriving
            // before it waits would otherwise be lost.
            SetEvent(wakeEvent_);
        }
    }

    void ApplyTrayVisibility(const AppConfig& cfg) {
        bool en = userEnabled_.load(std::memory_order_acquire);
        tray_.SetVisible(!cfg.hideTrayIcon, en, cfg);
        if (!cfg.hideTrayIcon) {
            tray_.UpdateTooltip(en, cfg);
        }
    }

    void SyncSettingsWindow() {
        if (!settingsUI_.IsOpen()) return;
        AppConfig cfgCopy;
        bool saveFailed = false;
        bool autoPaused = false;
        {
            std::lock_guard<std::mutex> lk(configMutex_);
            cfgCopy = configMgr_->Get();
            saveFailed = configMgr_->LastSaveFailed();
            autoPaused = configMgr_->IsAutoSavePaused();
        }
        settingsUI_.SyncFromState(
            userEnabled_.load(std::memory_order_acquire),
            cfgCopy,
            TrayUI::IsAutoStartEnabled(),
            uiAccessActive_);
        settingsUI_.SetHotkeyConflicts(toggleHotkeyConflict_, settingsHotkeyConflict_);
        settingsUI_.SetConfigSaveState(saveFailed, autoPaused);
        settingsUI_.SetHardwareStatus(static_cast<HwPointerStatus>(hwStatus_.load(std::memory_order_acquire)));
    }

    void PromptToggleUIAccess() {
        HWND parent = settingsUI_.IsOpen() ? settingsUI_.Handle() : hostHwnd_;
        if (uiAccessActive_) {
            if (UIAccessInstaller::IsInstalledBySetup(GetExeDirectory())) {
                int ans = ShowFluentMessageBox(
                    parent,
                    fc::i18n::Tr(L"The system UI overlay (UIAccess) is active.\n\nClick Yes to disable UIAccess and remove its locally trusted self-signed certificate (FluidCursor stays installed; uninstall anytime from Windows Settings > Apps)."),
                    fc::i18n::Tr(L"Disable system UI overlay"),
                    MB_YESNO | MB_ICONQUESTION);
                if (ans == IDYES) {
                    if (UIAccessInstaller::LaunchElevatedDisableInPlace(parent)) {
                        PostQuitMessage(0);
                    }
                }
                return;
            }
            int ans = ShowFluentMessageBox(
                parent,
                fc::i18n::Tr(L"The system UI overlay (UIAccess) is active.\n\nClick Yes to uninstall Program Files\\FluidCursor and remove its locally trusted self-signed certificate."),
                fc::i18n::Tr(L"Uninstall system UI overlay"),
                MB_YESNO | MB_ICONQUESTION);
            if (ans == IDYES) {
                if (UIAccessInstaller::LaunchElevatedUninstall(parent)) {
                    PostQuitMessage(0);
                }
            }
        } else {
            if (!UIAccessInstaller::IsUacLuaEnabled()) {
                int cont = ShowFluentMessageBox(
                    parent,
                    fc::i18n::Tr(L"Windows UAC (EnableLUA) is currently disabled on this system. Windows refuses to grant UIAccess permission while EnableLUA is 0.\n\nEnable UAC (EnableLUA = 1) and reboot Windows first if you need system UI overlay. Continue anyway?"),
                    fc::i18n::Tr(L"UAC disabled"),
                    MB_YESNO | MB_ICONWARNING);
                if (cont != IDYES) return;
            }
            int ans = ShowFluentMessageBox(
                parent,
                (std::wstring(fc::i18n::Tr(L"Windows requires UIAccess permission to draw over Start, system controls and IME candidate windows.\n\n")) + fc::i18n::Tr(L"Click Yes to request administrator approval and do the following (no SDK required):\n") + fc::i18n::Tr(L"1. Update C:\\Program Files\\FluidCursor, preserve existing configuration or import portable settings.\n") + fc::i18n::Tr(L"2. Add a UIAccess manifest and create a locally trusted self-signed certificate.\n") + fc::i18n::Tr(L"3. Restart with system UI overlay (uninstall from Settings at any time).\n\nContinue?")).c_str(),
                fc::i18n::Tr(L"Enable system UI overlay (UIAccess)"),
                MB_YESNO | MB_ICONINFORMATION);
            if (ans == IDYES) {
                if (UIAccessInstaller::LaunchElevatedInstall(parent)) {
                    PostQuitMessage(0);
                }
            }
        }
    }

    void OpenSettingsWindow() {
        AppConfig cfgCopy;
        bool saveFailed = false;
        bool autoPaused = false;
        {
            std::lock_guard<std::mutex> lk(configMutex_);
            cfgCopy = configMgr_->Get();
            saveFailed = configMgr_->LastSaveFailed();
            autoPaused = configMgr_->IsAutoSavePaused();
        }

        SettingsCallbacks cb{};
        cb.onConfigChanged = [this](const AppConfig& nextCfg, bool saveToDisk) -> bool {
            bool savedOk = true;
            bool saveFailedNow = false;
            bool autoPausedNow = false;
            AppConfig clampedCopy;
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                savedOk = configMgr_->UpdateConfig(nextCfg, saveToDisk);
                clampedCopy = configMgr_->Get();
                saveFailedNow = configMgr_->LastSaveFailed();
                autoPausedNow = configMgr_->IsAutoSavePaused();
            }
            ApplyLiveWindowPolicies(clampedCopy);
            settingsUI_.SetConfigSaveState(saveFailedNow, autoPausedNow);
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            return savedOk;
        };
        cb.onRetrySave = [this](bool forceOverwrite) -> bool {
            bool ok = false;
            bool saveFailedNow = false;
            bool autoPausedNow = false;
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                ok = configMgr_->Save(forceOverwrite);
                saveFailedNow = configMgr_->LastSaveFailed();
                autoPausedNow = configMgr_->IsAutoSavePaused();
            }
            settingsUI_.SetConfigSaveState(saveFailedNow, autoPausedNow);
            return ok;
        };
        cb.onEnabledChanged = [this](bool nextEnabled) {
            userEnabled_.store(nextEnabled, std::memory_order_release);
            AppConfig cur;
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                cur = configMgr_->Get();
            }
            ApplyLiveWindowPolicies(cur);
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
        };
        cb.onOpenConfigFile = [this]() {
            HandleCommand(CMD_OPEN_CONFIG);
        };
        cb.onRestoreCursors = []() {
            CursorGuard::EmergencyRestoreSystemCursors();
        };
        cb.onAutoStartChanged = [this](bool en) {
            if (!TrayUI::SetAutoStartEnabled(en)) {
                // Read back real registry state so UI reverts cleanly if write failed
                SyncSettingsWindow();
            }
        };
        cb.onToggleUIAccess = [this]() {
            PromptToggleUIAccess();
        };
        cb.onCheckUpdates = [this]() {
            CheckForUpdatesAsync();
        };
        cb.onSettingsClosed = [this]() {
            // Re-assert non-throttled timer resolution after closing the last visible APPWINDOW
            DisableProcessPowerThrottling();
            SetEvent(wakeEvent_);
        };
        cb.onTryRegisterHotkey = [this](bool isSettings, const std::string& spec) {
            return TryRegisterSingleHotkey(isSettings, spec);
        };

        settingsUI_.ShowOrFocus(
            hInstance_,
            tray_.Icon(),
            userEnabled_.load(std::memory_order_acquire),
            cfgCopy,
            TrayUI::IsAutoStartEnabled(),
            uiAccessActive_,
            cb);
        settingsUI_.SetHotkeyConflicts(toggleHotkeyConflict_, settingsHotkeyConflict_);
        settingsUI_.SetConfigSaveState(saveFailed, autoPaused);
        settingsUI_.SetHardwareStatus(static_cast<HwPointerStatus>(hwStatus_.load(std::memory_order_acquire)));

        // Prompt clean redraw of overlay after Settings window opens
        configDirty_.store(true, std::memory_order_release);
        SetEvent(wakeEvent_);
    }

    void HandleCommand(UINT cmd) {
        bool needTraySync = false;
        bool openConfigFile = false;
        std::wstring cfgPathCopy;
        AppConfig cfgForTray{};

        switch (cmd) {
        case CMD_OPEN_SETTINGS:
            OpenSettingsWindow();
            return;

        case CMD_INSTALL_UIACCESS:
            PromptToggleUIAccess();
            return;

        case CMD_TOGGLE_ENABLE: {
            bool nextEn = !userEnabled_.load(std::memory_order_acquire);
            userEnabled_.store(nextEn, std::memory_order_release);
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                cfgForTray = configMgr_->Get();
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        }
        case CMD_STYLE_SKYDIVE:
        case CMD_STYLE_CLASSIC:
        case CMD_STYLE_OSU:
        case CMD_STYLE_DOT:
        case CMD_STYLE_PAPERPLANE:
        case CMD_STYLE_LIGHTNING:
        case CMD_STYLE_NATIVE:
        case CMD_STYLE_CUSTOMSKIN: {
            CursorStyle nextStyle = CursorStyle::Skydive;
            if (cmd == CMD_STYLE_CLASSIC) nextStyle = CursorStyle::Classic;
            else if (cmd == CMD_STYLE_OSU) nextStyle = CursorStyle::Osu;
            else if (cmd == CMD_STYLE_DOT) nextStyle = CursorStyle::Dot;
            else if (cmd == CMD_STYLE_PAPERPLANE) nextStyle = CursorStyle::PaperPlane;
            else if (cmd == CMD_STYLE_LIGHTNING) nextStyle = CursorStyle::Lightning;
            else if (cmd == CMD_STYLE_NATIVE) nextStyle = CursorStyle::Native;
            else if (cmd == CMD_STYLE_CUSTOMSKIN) nextStyle = CursorStyle::CustomSkin;
            bool needSkinSetup = false;
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->SetCursorStyle(nextStyle);
                cfgForTray = configMgr_->Get();
                needSkinSetup = (nextStyle == CursorStyle::CustomSkin && cfgForTray.customSkinPath.empty());
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            if (needSkinSetup) {
                OpenSettingsWindow();
            }
            break;
        }
        case CMD_TRAIL_COMET:
        case CMD_TRAIL_NEON:
        case CMD_TRAIL_BEADS:
        case CMD_TRAIL_MINIMAL:
        case CMD_TRAIL_FLUID: {
            TrailStyle nextTrail = TrailStyle::Comet;
            if (cmd == CMD_TRAIL_NEON) nextTrail = TrailStyle::Neon;
            else if (cmd == CMD_TRAIL_BEADS) nextTrail = TrailStyle::Beads;
            else if (cmd == CMD_TRAIL_MINIMAL) nextTrail = TrailStyle::Minimal;
            else if (cmd == CMD_TRAIL_FLUID) nextTrail = TrailStyle::Fluid;
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->SetTrailStyle(nextTrail);
                cfgForTray = configMgr_->Get();
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        }
        case CMD_MORPH_GROW:
        case CMD_MORPH_SPIN: {
            MorphAnimStyle nextMorph = (cmd == CMD_MORPH_SPIN) ? MorphAnimStyle::Spin : MorphAnimStyle::Grow;
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->SetMorphAnimation(nextMorph);
                cfgForTray = configMgr_->Get();
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        }
        case CMD_AUTOHIDE_OFF:
        case CMD_AUTOHIDE_2S:
        case CMD_AUTOHIDE_5S:
        case CMD_AUTOHIDE_10S: {
            float delaySec = 0.0f;
            if (cmd == CMD_AUTOHIDE_2S) delaySec = 2.0f;
            else if (cmd == CMD_AUTOHIDE_5S) delaySec = 5.0f;
            else if (cmd == CMD_AUTOHIDE_10S) delaySec = 10.0f;
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->SetAutoHideDelaySec(delaySec);
            }
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        }
        case CMD_TOGGLE_HARDWARE_CURSOR:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->Mutable().hardwareCursorMode = !configMgr_->Get().hardwareCursorMode;
                configMgr_->Save();
            }
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_AUTO_REMOTE_HW:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->Mutable().autoHardwareCursorInRemote = !configMgr_->Get().autoHardwareCursorInRemote;
                configMgr_->Save();
            }
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_ENABLE_TRAIL:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->Mutable().enableTrail = !configMgr_->Get().enableTrail;
                configMgr_->Mutable().SyncPresetFromValues();
                configMgr_->Save();
                cfgForTray = configMgr_->Get();
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_ENABLE_MORPH:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->Mutable().enableMorph = !configMgr_->Get().enableMorph;
                configMgr_->Mutable().SyncPresetFromValues();
                configMgr_->Save();
                cfgForTray = configMgr_->Get();
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_REAL_INVERT:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                auto& m = configMgr_->Mutable();
                if (m.invertMode == InvertMode::Off) {
                    m.invertMode = InvertMode::Color;
                } else if (m.invertMode == InvertMode::Color) {
                    m.invertMode = InvertMode::BW;
                } else {
                    m.invertMode = InvertMode::Off;
                }
                m.realInvertCursor = (m.invertMode != InvertMode::Off);
                if (m.realInvertCursor) m.rainbowCursor = false;
                m.SyncPresetFromValues();
                configMgr_->Save();
                cfgForTray = configMgr_->Get();
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_RAINBOW_CURSOR:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                auto& m = configMgr_->Mutable();
                m.rainbowCursor = !m.rainbowCursor;
                if (m.rainbowCursor) {
                    m.invertMode = InvertMode::Off;
                    m.realInvertCursor = false;
                }
                m.SyncPresetFromValues();
                configMgr_->Save();
                cfgForTray = configMgr_->Get();
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_BREATHING:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->Mutable().breathingEffect = !configMgr_->Get().breathingEffect;
                configMgr_->Mutable().SyncPresetFromValues();
                configMgr_->Save();
                cfgForTray = configMgr_->Get();
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_CAPSLOCK_OSD:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->Mutable().capsLockIndicator = !configMgr_->Get().capsLockIndicator;
                configMgr_->Save();
                cfgForTray = configMgr_->Get();
            }
            ApplyLiveWindowPolicies(cfgForTray);
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_PHYSICS_BLUR:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                if (!configMgr_->Get().enableTrail && !configMgr_->Get().enableMorph) break;
                configMgr_->Mutable().physicsMotionBlur = !configMgr_->Get().physicsMotionBlur;
                configMgr_->Mutable().SyncPresetFromValues();
                configMgr_->Save();
                cfgForTray = configMgr_->Get();
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_SHAKE_LOCATE:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->Mutable().shakeToLocate = !configMgr_->Get().shakeToLocate;
                configMgr_->Mutable().SyncPresetFromValues();
                configMgr_->Save();
                cfgForTray = configMgr_->Get();
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_EXCLUDE_CAPTURE:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->Mutable().excludeFromCapture = !configMgr_->Get().excludeFromCapture;
                configMgr_->Save();
                cfgForTray = configMgr_->Get();
            }
            ApplyLiveWindowPolicies(cfgForTray);
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_HOTKEYS:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->Mutable().enableHotkeys = !configMgr_->Get().enableHotkeys;
                configMgr_->Save();
                cfgForTray = configMgr_->Get();
            }
            ApplyLiveWindowPolicies(cfgForTray);
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_SPEED_COLORS:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                if (!configMgr_->Get().enableTrail) break;
                configMgr_->Mutable().speedColors = !configMgr_->Get().speedColors;
                configMgr_->Mutable().SyncPresetFromValues();
                configMgr_->Save();
                cfgForTray = configMgr_->Get();
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_SLASH_EFFECT:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                if (!configMgr_->Get().enableTrail) break;
                configMgr_->Mutable().slashEffect = !configMgr_->Get().slashEffect;
                configMgr_->Mutable().SyncPresetFromValues();
                configMgr_->Save();
                cfgForTray = configMgr_->Get();
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_SPARKS:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                if (!configMgr_->Get().enableTrail) break;
                configMgr_->Mutable().sparkParticles = !configMgr_->Get().sparkParticles;
                configMgr_->Mutable().SyncPresetFromValues();
                configMgr_->Save();
                cfgForTray = configMgr_->Get();
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_CHECK_UPDATES:
            CheckForUpdatesAsync();
            return;
        case CMD_UPDATE_RESTART:
            LaunchStagedUpdateAndExit();
            return;
        case CMD_TOGGLE_CLICK_PULSE:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->Mutable().clickPulse = !configMgr_->Get().clickPulse;
                configMgr_->Mutable().SyncPresetFromValues();
                configMgr_->Save();
                cfgForTray = configMgr_->Get();
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_FULLSCREEN:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->Mutable().pauseInFullscreen = !configMgr_->Get().pauseInFullscreen;
                configMgr_->Save();
            }
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_TOGGLE_HIDE_TRAY:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                configMgr_->Mutable().hideTrayIcon = !configMgr_->Get().hideTrayIcon;
                configMgr_->Save();
                cfgForTray = configMgr_->Get();
            }
            needTraySync = true;
            configDirty_.store(true, std::memory_order_release);
            SetEvent(wakeEvent_);
            break;
        case CMD_OPEN_CONFIG:
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                openConfigFile = configMgr_->EnsureFileExistsForOpen();
                if (openConfigFile) cfgPathCopy = configMgr_->Path();
            }
            break;
        case CMD_TOGGLE_AUTOSTART:
            TrayUI::SetAutoStartEnabled(!TrayUI::IsAutoStartEnabled());
            break;
        case CMD_RESTORE_CURSOR:
            CursorGuard::EmergencyRestoreSystemCursors();
            break;
        case CMD_EXIT:
            PostQuitMessage(0);
            break;
        default:
            if (cmd >= CMD_USER_PRESET_BASE && cmd <= CMD_USER_PRESET_MAX) {
                const size_t idx = static_cast<size_t>(cmd - CMD_USER_PRESET_BASE);
                bool applied = false;
                {
                    std::lock_guard<std::mutex> lk(configMutex_);
                    if (configMgr_->Mutable().ApplyUserPreset(idx)) {
                        configMgr_->Save();
                        cfgForTray = configMgr_->Get();
                        applied = true;
                    }
                }
                if (applied) {
                    needTraySync = true;
                    configDirty_.store(true, std::memory_order_release);
                    SetEvent(wakeEvent_);
                }
            }
            break;
        }

        if (needTraySync) {
            ApplyTrayVisibility(cfgForTray);
        }
        SyncSettingsWindow();
        if (openConfigFile && !cfgPathCopy.empty()) {
            const auto result = ShellExecuteW(nullptr, L"open", cfgPathCopy.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            openConfigFile = reinterpret_cast<INT_PTR>(result) > 32;
        }
        if (cmd == CMD_OPEN_CONFIG && !openConfigFile) {
            ShowFluentMessageBox(settingsUI_.Handle(), fc::i18n::Tr(L"Could not open config.json"),
                        L"FluidCursor", MB_OK | MB_ICONWARNING);
        }
    }

    static LRESULT CALLBACK StaticHostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        AppController* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            self = static_cast<AppController*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<AppController*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (self) return self->HostWndProc(hwnd, msg, wParam, lParam);
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    LRESULT HostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        switch (msg) {
        case WM_INPUT:
            HandleRawInput(reinterpret_cast<HRAWINPUT>(lParam));
            return 0;

        case WM_HOTKEY:
            if (wParam == HOTKEY_TOGGLE_ID) {
                HandleCommand(CMD_TOGGLE_ENABLE);
            } else if (wParam == HOTKEY_SETTINGS_ID) {
                OpenSettingsWindow();
            }
            return 0;

        case WM_TRAY_ICON:
            if (lParam == WM_LBUTTONDBLCLK) {
                OpenSettingsWindow();
            } else if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                AppConfig cfgCopy;
                {
                    std::lock_guard<std::mutex> lk(configMutex_);
                    cfgCopy = configMgr_->Get();
                }
                tray_.ShowContextMenu(
                    hwnd,
                    userEnabled_.load(std::memory_order_acquire),
                    cfgCopy,
                    uiAccessActive_,
                    [this](bool open) {
                        menuOpen_.store(open, std::memory_order_release);
                        SetEvent(wakeEvent_);
                    });
            }
            return 0;

        case WM_COMMAND:
            HandleCommand(LOWORD(wParam));
            return 0;

        case WM_APP_HW_STATUS:
            settingsUI_.SetHardwareStatus(static_cast<HwPointerStatus>(hwStatus_.load(std::memory_order_acquire)));
            return 0;

        case WM_APP_SAVE_STATUS: {
            bool failed, paused;
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                failed = configMgr_->LastSaveFailed();
                paused = configMgr_->IsAutoSavePaused();
            }
            settingsUI_.SetConfigSaveState(failed, paused);
            return 0;
        }

        case WM_APP_UPDATE_TRAY: {
            AppConfig cfgCopy;
            {
                std::lock_guard<std::mutex> lk(configMutex_);
                cfgCopy = configMgr_->Get();
            }
            ApplyLiveWindowPolicies(cfgCopy, true);
            SyncSettingsWindow();
            return 0;
        }

        case WM_APP_OPEN_SETTINGS:
            OpenSettingsWindow();
            return 0;

        case WM_APP_UPDATE_STATE:
            tray_.updateState = static_cast<UpdateState>(wParam);
            return 0;

        case WM_SETTINGCHANGE:
            if (wParam == SPI_SETWORKAREA ||
                (lParam && _wcsicmp(reinterpret_cast<const wchar_t*>(lParam), L"TraySettings") == 0)) {
                NotifyDisplayChanged();
            }
            return 0;

        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED:
            NotifyDisplayChanged();
            return 0;

        case WM_POWERBROADCAST:
            if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
                DisableProcessPowerThrottling();
                NotifyDisplayChanged();
            }
            return TRUE;

        case WM_QUERYENDSESSION:
        case WM_ENDSESSION:
            CursorGuard::EmergencyRestoreSystemCursors();
            if (msg == WM_ENDSESSION && wParam) {
                PostQuitMessage(0);
            }
            return TRUE;

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
    }

    static HANDLE CreateHighResFrameTimer() {
        HANDLE h = CreateWaitableTimerExW(
            nullptr, nullptr,
            CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
            TIMER_ALL_ACCESS);
        if (!h) {
            h = CreateWaitableTimerW(nullptr, FALSE, nullptr);
        }
        return h;
    }

    static void DrainThreadMessages() {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    // Unified message-pumping wait: keeps the render-thread-owned WS_EX_LAYERED overlay HWND
    // 100% responsive during VBlank pacing, idle sleep, and UAC/Lock screen without breaking timing.
    DWORD WaitHandlesWithMessagePump(const HANDLE* handles, DWORD count, DWORD timeoutMs) const {
        if (timeoutMs == 0) {
            DrainThreadMessages();
            return WaitForMultipleObjects(count, handles, FALSE, 0);
        }
        const double deadlineSec = NowSec() + static_cast<double>(timeoutMs) * 0.001;
        for (;;) {
            DrainThreadMessages();
            const double remSec = deadlineSec - NowSec();
            if (remSec <= 0.0) {
                return WaitForMultipleObjects(count, handles, FALSE, 0);
            }
            DWORD remMs = static_cast<DWORD>(std::ceil(remSec * 1000.0));
            if (remMs == 0) remMs = 1;
            DWORD res = MsgWaitForMultipleObjectsEx(
                count, handles, remMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if (res == WAIT_OBJECT_0 + count) {
                DrainThreadMessages();
                continue;
            }
            return res;
        }
    }

    void WaitBoundedSec(HANDLE timer, double seconds) const {
        const double clamped = std::clamp(seconds, 0.0005, 0.060);
        if (timer) {
            LARGE_INTEGER due{};
            due.QuadPart = -static_cast<LONGLONG>(clamped * 10000000.0);
            if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) {
                HANDLE waitHandles[2] = { stopEvent_, timer };
                WaitHandlesWithMessagePump(waitHandles, 2, static_cast<DWORD>(clamped * 1000.0) + 15);
                return;
            }
        }
        WaitHandlesWithMessagePump(&stopEvent_, 1, static_cast<DWORD>(std::max(1.0, clamped * 1000.0)));
    }

    double ComputeVBlankWaitSec(double fallbackIntervalSec) const {
        const double fallbackWait = std::max(0.001, fallbackIntervalSec - 0.0005);
        DWM_TIMING_INFO ti{};
        ti.cbSize = sizeof(ti);
        if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr, &ti)) && ti.qpcRefreshPeriod > 0) {
            const double periodSec = static_cast<double>(ti.qpcRefreshPeriod) / qpcFreq_;
            if (periodSec >= 0.002 && periodSec <= 0.050 &&
                std::abs(periodSec - fallbackIntervalSec) <= fallbackIntervalSec * 0.15) {
                LARGE_INTEGER nowQpc{};
                QueryPerformanceCounter(&nowQpc);
                const double safeLead = std::min(0.0022, periodSec * 0.34);

                LONGLONG nextVBlank = static_cast<LONGLONG>(ti.qpcVBlank);
                const LONGLONG periodTicks = static_cast<LONGLONG>(ti.qpcRefreshPeriod);
                const LONGLONG minTarget = nowQpc.QuadPart + static_cast<LONGLONG>(safeLead * qpcFreq_);
                if (nextVBlank <= minTarget) {
                    LONGLONG steps = (minTarget - nextVBlank) / periodTicks + 1;
                    nextVBlank += steps * periodTicks;
                }
                const double waitSec = (static_cast<double>(nextVBlank - nowQpc.QuadPart) / qpcFreq_) - safeLead;
                if (waitSec < 0.0003) {
                    return 0.0;
                }
                if (waitSec <= periodSec * 1.15) {
                    return waitSec;
                }
                return fallbackWait;
            }
        }
        return fallbackWait;
    }

    void RenderThreadMain() {
        // Initialize COM on the render thread so WIC PNG decoding for CustomSkin works on cold start
        struct ScopedComInit {
            bool initialized = false;
            ScopedComInit() {
                HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                initialized = SUCCEEDED(hr);
            }
            ~ScopedComInit() {
                if (initialized) CoUninitialize();
            }
        } comGuard;

        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        timeBeginPeriod(1);

        HANDLE frameTimer = CreateHighResFrameTimer();
        std::wstring cfgDir = GetExeDirectory();
        {
            std::lock_guard<std::mutex> lk(configMutex_);
            std::filesystem::path cfgP(configMgr_->Path());
            if (cfgP.has_parent_path()) {
                cfgDir = cfgP.parent_path().wstring();
            }
        }
        HANDLE cfgChangeHandle = FindFirstChangeNotificationW(
            cfgDir.c_str(), FALSE,
            FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME);
        if (cfgChangeHandle == INVALID_HANDLE_VALUE) {
            cfgChangeHandle = nullptr;
        }

        AppConfig activeCfg{};
        {
            std::lock_guard<std::mutex> lk(configMutex_);
            activeCfg = configMgr_->Get();
        }

        D3DRenderer renderer;
        CursorGuard cursorGuard;
        MotionEngine motion;
        BackdropSampler backdropSampler;
        backdropSampler.SetChangeCallback([this]() {
            backdropDirty_.store(true, std::memory_order_release);
            if (wakeEvent_) {
                SetEvent(wakeEvent_);
            }
        });

        if (!renderer.InitializeOverlayWindow(hInstance_, activeCfg.excludeFromCapture)) {
            if (cfgChangeHandle) FindCloseChangeNotification(cfgChangeHandle);
            if (frameTimer) CloseHandle(frameTimer);
            timeEndPeriod(1);
            return;
        }
        backdropSampler.SetExcludedWindows(renderer.GetOverlayWindows());
        size_t lastExcludedOverlayCount = renderer.GetOverlayWindows().size();
        HWND lastExcludedOverlayHwnd0 = renderer.GetOverlayWindows().empty() ? nullptr : renderer.GetOverlayWindows()[0];
        cursorGuard.SetMagInitProvider([&backdropSampler]() {
            return backdropSampler.EnsureMagInitialized();
        });
        cursorGuard.Initialize();

        POINT initPt{};
        if (!GetCursorPos(&initPt)) {
            initPt = { 0, 0 };
        }
        motion.Reset(
            static_cast<float>(initPt.x) + 0.5f,
            static_cast<float>(initPt.y) + 0.5f,
            NowSec(),
            renderer.GetDpiScaleAt(initPt));

        CursorControlMode prevMode = CursorControlMode::Suspended;
        CursorShape prevShape = CursorShape::Arrow;
        POINT lastSeenPt = initPt;
        bool needFinalStaticFrame = true;
        ULONGLONG lastHotReloadCheckMs = GetTickCount64();
        ULONGLONG cfgRetryAtMs = 0;
        bool pendingCfgSignal = false;
        ULONGLONG idleSinceMs = 0;
        bool idleTrimmed = false;
        int consecutiveSubmitFailures = 0;

        bool hasBuiltHwKey = false;
        HardwareCursorVisualKey builtHwKey{};
        HardwareCursorVisualKey pendingHwKey{};
        bool hwRebuildPending = false;
        ULONGLONG hwRebuildReadyMs = 0;
        ULONGLONG hwFallbackRetryAtMs = 0;
        bool prevPreferHardware = false;
        bool prevCapsKeyOn = false;

        std::vector<PendingSample> localSamples;
        std::vector<PendingClick> localClicks;
        localSamples.reserve(64);
        localClicks.reserve(16);

        MotionSnapshot frameSnap{};
        frameSnap.trail.reserve(MotionEngine::kMaxShaderTrailPoints);
        frameSnap.sparks.reserve(MotionEngine::kMaxSparks);

        auto sleepUntilWakeOrChange = [&](DWORD timeoutMs) {
            bool hasPending = configDirty_.load(std::memory_order_seq_cst) ||
                              displayDirty_.load(std::memory_order_seq_cst) ||
                              backdropDirty_.load(std::memory_order_seq_cst);
            if (!hasPending) {
                std::lock_guard<std::mutex> lk(inputMutex_);
                hasPending = !pendingSamples_.empty() || !pendingClicks_.empty();
            }
            if (hasPending) {
                return;
            }

            HANDLE waitHandles[3] = { stopEvent_, wakeEvent_, cfgChangeHandle };
            DWORD count = cfgChangeHandle ? 3u : 2u;
            DWORD res = WaitHandlesWithMessagePump(waitHandles, count, timeoutMs);

            if (cfgChangeHandle && res == WAIT_OBJECT_0 + 2) {
                pendingCfgSignal = true;
            }
        };

        while (running_.load(std::memory_order_acquire)) {
            DrainThreadMessages();

            if (displayDirty_.exchange(false, std::memory_order_acq_rel)) {
                renderer.RefreshMonitorCache();
                renderer.RefreshOverlayTopmost();
                backdropSampler.NotifyDisplayChanged();
                needFinalStaticFrame = true;
            }
            if (backdropDirty_.exchange(false, std::memory_order_acq_rel)) {
                needFinalStaticFrame = true;
            }

            ULONGLONG tickMs = GetTickCount64();
            bool cfgWasDirty = configDirty_.exchange(false, std::memory_order_acq_rel);
            bool cfgSignaled = pendingCfgSignal;
            pendingCfgSignal = false;
            if (!cfgSignaled && cfgChangeHandle && WaitForSingleObject(cfgChangeHandle, 0) == WAIT_OBJECT_0) {
                cfgSignaled = true;
            }
            if (cfgSignaled && cfgChangeHandle) {
                if (!FindNextChangeNotification(cfgChangeHandle)) {
                    FindCloseChangeNotification(cfgChangeHandle);
                    cfgChangeHandle = nullptr;
                }
            }
            const bool cfgRetryDue = (cfgRetryAtMs != 0 && tickMs >= cfgRetryAtMs);
            const bool fallbackPollDue = (!cfgChangeHandle && (tickMs - lastHotReloadCheckMs >= 2500));
            if (cfgWasDirty || cfgSignaled || cfgRetryDue || fallbackPollDue) {
                lastHotReloadCheckMs = tickMs;
                bool reloaded = false;
                bool pauseChanged = false;
                {
                    std::lock_guard<std::mutex> lk(configMutex_);
                    const bool wasPaused = configMgr_->IsAutoSavePaused();
                    reloaded = configMgr_->PollHotReload();
                    pauseChanged = wasPaused != configMgr_->IsAutoSavePaused();
                    if (cfgWasDirty || reloaded) {
                        activeCfg = configMgr_->Get();
                        needFinalStaticFrame = true;
                    }
                }
                if (reloaded) {
                    cfgRetryAtMs = 0;
                    PostMessageW(hostHwnd_, WM_APP_UPDATE_TRAY, 0, 0);
                } else if (pauseChanged || cfgSignaled) {
                    if (pauseChanged) PostMessageW(hostHwnd_, WM_APP_SAVE_STATUS, 0, 0);
                    cfgRetryAtMs = tickMs + 200;
                } else if (cfgRetryDue) {
                    cfgRetryAtMs = 0;
                }
            }

            POINT curPt{};
            bool desktopAccessible = (GetCursorPos(&curPt) != FALSE);
            if (!desktopAccessible) {
                curPt = lastSeenPt;
            } else if (renderer.EnsureMonitorCacheCurrent(curPt, tickMs)) {
                needFinalStaticFrame = true;
            }

            // Keep FluidCursor active even while our own tray context menu is open;
            // UIAccess and GW_HWNDPREV topmost lifting render cleanly above #32768 popup menus.
            // Yield cleanly to native OS cursors while an untracked Windows Ink pen/tablet is active (#111).
            const ULONGLONG penFbUntil = penFallbackUntilMs_.load(std::memory_order_acquire);
            const bool penUntrackedFallback = (penFbUntil != 0 && tickMs < penFbUntil);
            const bool effectiveEnabled = userEnabled_.load(std::memory_order_acquire) && !penUntrackedFallback;

            const bool capsCursorMode = activeCfg.capsLockIndicator &&
                                        (activeCfg.capsLockIndicatorPos == CapsLockPos::Cursor);
            const bool capsKeyOn = capsCursorMode && ((GetKeyState(VK_CAPITAL) & 1) != 0);
            if (capsKeyOn != prevCapsKeyOn) {
                prevCapsKeyOn = capsKeyOn;
                needFinalStaticFrame = true;
            }
            AppConfig renderCfg = activeCfg;
            if (capsKeyOn) {
                renderCfg.cursorStyle = CursorStyle::CapsA;
            }

            const bool inRemoteSession = cursorGuard.IsRemoteSessionActive(tickMs);
            const bool wantAutoRemote = activeCfg.autoHardwareCursorInRemote && inRemoteSession;
            const bool wantHideCursors = activeCfg.hideSystemArrow && (renderCfg.cursorStyle != CursorStyle::Native);
            // Note: on remote virtual displays (Apollo SudoVDA / GameViewer / MttVDD), keep DWM-composited
            // software overlay visible (suspend WDA_EXCLUDEFROMCAPTURE) rather than relying solely on DXGI
            // hardware cursor capture, which can drop hardware pointers on Windows 11 26300 + SudoVDA DDA.
            // Real-time background inversion always renders through the subpixel anti-aliased SDF
            // overlay (never 1-bit monochrome hardware XOR) so sharpness matches normal mode 100%.
            const bool preferHardware =
                (activeCfg.hardwareCursorMode || wantAutoRemote) &&
                !activeCfg.realInvertCursor &&
                !activeCfg.rainbowCursor &&
                (renderCfg.cursorStyle != CursorStyle::Native) &&
                (renderCfg.cursorStyle != CursorStyle::CustomSkin);
            // Always honor the user's explicit excludeFromCapture setting ("Hide cursor in screenshots").
            // excludeFromCapture defaults to false so remote virtual displays (Apollo SudoVDA / Parsec /
            // GameViewer) remain visible out of the box, without silently overriding explicit user opt-in
            // on PCs that happen to have a virtual display driver (ToDesk / Sunlogin / Parsec) installed.
            const bool effectiveExcludeFromCapture = activeCfg.excludeFromCapture;
            if (renderer.SetCaptureExclusion(effectiveExcludeFromCapture)) {
                needFinalStaticFrame = true;
            }

            if (effectiveEnabled && desktopAccessible && wantHideCursors && preferHardware) {
                // On local desktops, match the monitor's exact DPI so enabling 0ms hardware cursor
                // keeps the pointer the exact same size as software mode; in Parsec/RDP remote sessions,
                // apply remoteCursorScale to counteract client-side double-DPI scaling.
                const float effectiveScale = inRemoteSession
                    ? activeCfg.remoteCursorScale
                    : renderer.GetDpiScaleAt(curPt);
                const HardwareCursorVisualKey desiredKey = MakeHardwareCursorKey(activeCfg, effectiveScale, capsKeyOn);
                const bool needInitial = !hasBuiltHwKey || !cursorGuard.HasCustomHardwareCursors();
                const bool immediateTrigger = needInitial || !prevPreferHardware || (builtHwKey.capsLockA != capsKeyOn);

                if (needInitial || desiredKey != builtHwKey) {
                    if (immediateTrigger) {
                        if (!hwRebuildPending || desiredKey != pendingHwKey) {
                            pendingHwKey = desiredKey;
                            hwRebuildPending = true;
                            hwRebuildReadyMs = tickMs;
                        }
                    } else if (!hwRebuildPending || desiredKey != pendingHwKey) {
                        pendingHwKey = desiredKey;
                        hwRebuildPending = true;
                        hwRebuildReadyMs = tickMs + 150;
                    }
                } else {
                    hwRebuildPending = false;
                }

                if (hwRebuildPending && tickMs >= hwRebuildReadyMs) {
                    std::array<HCURSOR, CursorGuard::kSlotCount> newCursors{};
                    std::array<POINT, CursorGuard::kSlotCount> newHotspots{};
                    if (renderer.BuildCustomHardwareCursors(activeCfg, effectiveScale, newCursors, newHotspots, nullptr, nullptr, capsKeyOn)) {
                        cursorGuard.SetCustomHardwareCursors(newCursors, newHotspots);
                        builtHwKey = desiredKey;
                        hasBuiltHwKey = true;
                        hwRebuildPending = false;
                    } else {
                        hwRebuildReadyMs = tickMs + 300;
                    }
                }
            } else {
                hwRebuildPending = false;
            }
            prevPreferHardware = preferHardware;

            // Truly SW_HIDE all overlay HWNDs while paused, desktop-locked, or in a fullscreen game /
            // disabled process so Windows DWM DirectFlip / MPO / NVIDIA RTX HDR stay 100% active without
            // needing to exit FluidCursor; unhide overlay[0] BEFORE CursorGuard::Update on resume!
            const bool suspendOverlays =
                !effectiveEnabled ||
                !desktopAccessible ||
                cursorGuard.ShouldSuspendForForeground(
                    activeCfg.pauseInFullscreen,
                    activeCfg.disabledProcesses,
                    tickMs);
            renderer.SetOverlaySuspended(suspendOverlays);

            CursorGuardState guard = cursorGuard.Update(
                effectiveEnabled,
                wantHideCursors,
                activeCfg.pauseInFullscreen,
                desktopAccessible,
                curPt,
                renderer.GetOverlayWindows(),
                activeCfg.disabledProcesses,
                preferHardware);

            // Build or refresh custom hardware cursors lazily when a higher-band shell surface
            // (Alt+Tab / Task View / Start / Win11 Desktop right-click XAML context menu)
            // blocks our overlay even though the user did not enable full-time hardware cursor mode.
            if (guard.shellBandOccluded && tickMs >= hwFallbackRetryAtMs) {
                const float fallbackScale = inRemoteSession
                    ? activeCfg.remoteCursorScale
                    : renderer.GetDpiScaleAt(curPt);
                const HardwareCursorVisualKey desiredFallbackKey =
                    MakeHardwareCursorKey(activeCfg, fallbackScale, capsKeyOn);
                if (!cursorGuard.HasCustomHardwareCursors() || !hasBuiltHwKey ||
                    desiredFallbackKey != builtHwKey) {
                    std::array<HCURSOR, CursorGuard::kSlotCount> newCursors{};
                    std::array<POINT, CursorGuard::kSlotCount> newHotspots{};
                    if (renderer.BuildCustomHardwareCursors(activeCfg, fallbackScale, newCursors, newHotspots, nullptr, nullptr, capsKeyOn)) {
                        cursorGuard.SetCustomHardwareCursors(newCursors, newHotspots);
                        builtHwKey = desiredFallbackKey;
                        hasBuiltHwKey = true;
                        guard = cursorGuard.Update(
                            effectiveEnabled,
                            wantHideCursors,
                            activeCfg.pauseInFullscreen,
                            desktopAccessible,
                            curPt,
                            renderer.GetOverlayWindows(),
                            activeCfg.disabledProcesses,
                            preferHardware);
                    } else {
                        // Avoid re-baking all 16 hardware cursors every frame under GDI pressure.
                        hwFallbackRetryAtMs = tickMs + 1000;
                    }
                }
            }
            // Report the cursor actually installed, including fallback when creation failed.
            {
                HwPointerStatus nextHwStatus = HwPointerStatus::SoftwareNormal;
                if (activeCfg.hardwareCursorMode || wantAutoRemote) {
                    if (activeCfg.cursorStyle == CursorStyle::Native) {
                        nextHwStatus = HwPointerStatus::SoftwareBlockedNative;
                    } else if (activeCfg.cursorStyle == CursorStyle::CustomSkin) {
                        nextHwStatus = HwPointerStatus::SoftwareBlockedCustomSkin;
                    } else if (activeCfg.invertMode == InvertMode::Color) {
                        nextHwStatus = HwPointerStatus::SoftwareBlockedInvertColor;
                    } else if (activeCfg.invertMode == InvertMode::BW) {
                        nextHwStatus = HwPointerStatus::SoftwareBlockedInvertBW;
                    } else if (activeCfg.rainbowCursor) {
                        nextHwStatus = HwPointerStatus::SoftwareBlockedRainbow;
                    } else if (!guard.hardwareCursorActive && !guard.hardwareDeferredForAnimation) {
                        nextHwStatus = HwPointerStatus::SoftwareFallback;
                    } else {
                        // hardwareDeferredForAnimation: hardware mode stays armed; only the
                        // currently animated busy glyph is drawn by the live SDF overlay (#110).
                        nextHwStatus = inRemoteSession ? HwPointerStatus::HardwareRemote : HwPointerStatus::HardwareLocal;
                    }
                }
                const int prevHw = hwStatus_.exchange(static_cast<int>(nextHwStatus), std::memory_order_acq_rel);
                if (prevHw != static_cast<int>(nextHwStatus) && hostHwnd_) {
                    PostMessageW(hostHwnd_, WM_APP_HW_STATUS, 0, 0);
                }
            }

            const bool visible = (guard.mode != CursorControlMode::Suspended);
            const bool showCursorShape = (guard.mode == CursorControlMode::CustomCursorAndTrail);
            const bool wantBackdropInvert =
                effectiveEnabled &&
                desktopAccessible &&
                activeCfg.realInvertCursor &&
                renderCfg.cursorStyle != CursorStyle::Native &&
                renderCfg.cursorStyle != CursorStyle::CustomSkin;
            backdropSampler.SetEnabled(wantBackdropInvert);
            backdropSampler.SetPaused(!visible || !showCursorShape);

            if (guard.requestTopmostRefresh) {
                renderer.RefreshOverlayTopmost();
            }

            CursorShape effectiveShape = guard.shape;
            if (capsKeyOn && effectiveShape == CursorShape::IBeam) {
                effectiveShape = CursorShape::Arrow;
            }

            if (!visible) {
                localSamples.clear();
                localClicks.clear();
                {
                    std::lock_guard<std::mutex> lk(inputMutex_);
                    localSamples.swap(pendingSamples_);
                    localClicks.swap(pendingClicks_);
                }
                if (guard.mode != prevMode || effectiveShape != prevShape) {
                    prevMode = guard.mode;
                    prevShape = effectiveShape;
                    needFinalStaticFrame = true;
                    motion.Reset(
                        static_cast<float>(curPt.x) + 0.5f,
                        static_cast<float>(curPt.y) + 0.5f,
                        NowSec(),
                        renderer.GetDpiScaleAt(curPt),
                        effectiveShape);
                    lastSeenPt = curPt;
                }
                if (desktopAccessible) {
                    lastSeenPt = curPt;
                }
                if (needFinalStaticFrame) {
                    MotionSnapshot emptySnap{};
                    if (renderer.RenderFrame(emptySnap, activeCfg, false, false, true)) {
                        needFinalStaticFrame = false;
                    }
                    idleSinceMs = 0;
                    idleTrimmed = false;
                } else {
                    if (idleSinceMs == 0) idleSinceMs = tickMs;
                    else if (!idleTrimmed && (tickMs - idleSinceMs >= 5000)) {
                        renderer.TrimIdleMemory();
                        idleTrimmed = true;
                    }
                }

                if (!desktopAccessible) {
                    WaitHandlesWithMessagePump(&stopEvent_, 1, 120);
                } else if (!localSamples.empty() || !localClicks.empty()) {
                    WaitBoundedSec(frameTimer, 0.014);
                } else {
                    DWORD timeoutMs = 200u;
                    if (penUntrackedFallback) {
                        DWORD rem = (penFbUntil > tickMs) ? static_cast<DWORD>(penFbUntil - tickMs) : 1u;
                        timeoutMs = std::min(timeoutMs, std::max<DWORD>(1u, rem));
                    }
                    if (hwRebuildPending) {
                        DWORD rem = (hwRebuildReadyMs > tickMs) ? static_cast<DWORD>(hwRebuildReadyMs - tickMs) : 1u;
                        timeoutMs = std::min(timeoutMs, std::max<DWORD>(1u, rem));
                    }
                    if (cfgRetryAtMs != 0) {
                        DWORD rem = (cfgRetryAtMs > tickMs) ? static_cast<DWORD>(cfgRetryAtMs - tickMs) : 1u;
                        timeoutMs = std::min(timeoutMs, std::max<DWORD>(1u, rem));
                    }
                    sleepUntilWakeOrChange(timeoutMs);
                }
                continue;
            }

            localSamples.clear();
            localClicks.clear();
            {
                std::lock_guard<std::mutex> lk(inputMutex_);
                localSamples.swap(pendingSamples_);
                localClicks.swap(pendingClicks_);
            }

            double nowSec = NowSec();
            POINT latePt{};
            if (GetCursorPos(&latePt) != FALSE) {
                curPt = latePt;
            }

            const bool prevVisible = (prevMode != CursorControlMode::Suspended);
            if (guard.mode != prevMode || effectiveShape != prevShape) {
                prevMode = guard.mode;
                prevShape = effectiveShape;
                needFinalStaticFrame = true;
                if (!prevVisible) {
                    motion.Reset(
                        static_cast<float>(curPt.x) + 0.5f,
                        static_cast<float>(curPt.y) + 0.5f,
                        nowSec,
                        renderer.GetDpiScaleAt(curPt),
                        effectiveShape);
                    lastSeenPt = curPt;
                    // When resuming from Suspended (e.g. after screenshot overlay closes),
                    // proactively lift overlay topmost so the restored cursor is never hidden behind a window!
                    if (visible && !prevVisible) {
                        renderer.RefreshOverlayTopmost();
                    }
                }
            }

            for (const auto& s : localSamples) {
                motion.PushSample(s.x, s.y, s.t);
            }
            if (curPt.x != lastSeenPt.x || curPt.y != lastSeenPt.y) {
                motion.PushSample(static_cast<float>(curPt.x) + 0.5f, static_cast<float>(curPt.y) + 0.5f, nowSec);
                lastSeenPt = curPt;
                needFinalStaticFrame = true;
            }
            for (const auto& c : localClicks) {
                motion.OnMouseButton(c.down, c.x, c.y, c.t);
                needFinalStaticFrame = true;
            }

            float dpiScale = renderer.GetDpiScaleAt(curPt);
            motion.StepInto(nowSec, dpiScale, renderCfg, showCursorShape, effectiveShape, frameSnap);

            const bool animatedSkin =
                showCursorShape &&
                (renderCfg.cursorStyle == CursorStyle::CustomSkin) &&
                renderer.IsCustomSkinAnimated(effectiveShape);
            if (animatedSkin) {
                frameSnap.isIdle = false;
            }

            std::shared_ptr<const BackdropSnapshot> backdropSnap;
            const bool cursorVisibleOpacity = (frameSnap.masterOpacity > 0.002f);
            backdropSampler.SetPaused(!visible || !showCursorShape || !cursorVisibleOpacity);
            if (wantBackdropInvert && showCursorShape && cursorVisibleOpacity) {
                backdropSampler.UpdateHint(
                    curPt,
                    renderer.IsCaptureExclusionActive(),
                    !frameSnap.isIdle);
                backdropSnap = backdropSampler.GetSnapshot();
            }

            if (!frameSnap.isIdle || needFinalStaticFrame) {
                idleSinceMs = 0;
                idleTrimmed = false;
                const bool mustSubmit = frameSnap.isIdle || needFinalStaticFrame || (frameSnap.masterOpacity <= 0.002f);
                // The breathing cursor aura must only paint when our cursor is actually
                // displayed (software overlay or custom hardware cursor). During TrailOnly
                // with an app-owned cursor (e.g. screenshot crosshair), drawing it would
                // leave a phantom cursor on top of an app that hid/replaced its pointer.
                AppConfig frameCfg = renderCfg;
                if (!showCursorShape && !guard.hardwareCursorActive) {
                    frameCfg.breathingEffect = false;
                }
                bool submitted = renderer.RenderFrame(frameSnap, frameCfg, showCursorShape, true, mustSubmit, backdropSnap.get());
                const auto& curOverlays = renderer.GetOverlayWindows();
                HWND curHwnd0 = curOverlays.empty() ? nullptr : curOverlays[0];
                if (curOverlays.size() != lastExcludedOverlayCount || curHwnd0 != lastExcludedOverlayHwnd0) {
                    lastExcludedOverlayCount = curOverlays.size();
                    lastExcludedOverlayHwnd0 = curHwnd0;
                    backdropSampler.SetExcludedWindows(curOverlays);
                }
                if (submitted) {
                    needFinalStaticFrame = false;
                    consecutiveSubmitFailures = 0;
                } else if (showCursorShape && ++consecutiveSubmitFailures >= 3) {
                    // Overlay presentation failed persistently (e.g. post-screenshot desktop transition):
                    // immediately restore native Windows cursors so the user never loses their pointer!
                    cursorGuard.ForceRestoreNativeSlots();
                    consecutiveSubmitFailures = 0;
                }

                if (!frameSnap.isIdle) {
                    if (!submitted) {
                        WaitBoundedSec(frameTimer, 0.002);
                    } else {
                        const bool onlySlowRestAnim =
                            (activeCfg.breathingEffect || activeCfg.rainbowCursor || animatedSkin) &&
                            frameSnap.trail.empty() &&
                            frameSnap.sparks.empty() &&
                            frameSnap.morph <= 0.001f &&
                            frameSnap.clickPulse <= 0.001f &&
                            frameSnap.shapeBlend >= 0.999f &&
                            !IsAnimatedCursorShape(effectiveShape);
                        if (onlySlowRestAnim) {
                            WaitBoundedSec(frameTimer, 0.022);
                        } else {
                            const double intervalSec = 1.0 / static_cast<double>(std::max(renderer.GetRefreshHzAt(curPt), 30.0f));
                            const double waitSec = ComputeVBlankWaitSec(intervalSec);
                            if (waitSec > 0.0003) {
                                WaitBoundedSec(frameTimer, waitSec);
                            } else {
                                DrainThreadMessages();
                            }
                        }
                    }
                }
            } else {
                if (idleSinceMs == 0) {
                    idleSinceMs = tickMs;
                } else if (!idleTrimmed && (tickMs - idleSinceMs >= 5000)) {
                    renderer.TrimIdleMemory();
                    idleTrimmed = true;
                }

                DWORD timeoutMs = (cursorGuard.CurrentSlotMode() == HardwareSlotMode::CustomHardware) ? 1000u : 150u;
                if (capsCursorMode) {
                    timeoutMs = std::min<DWORD>(timeoutMs, 80u);
                }
                if (hwRebuildPending) {
                    DWORD rem = (hwRebuildReadyMs > tickMs) ? static_cast<DWORD>(hwRebuildReadyMs - tickMs) : 1u;
                    timeoutMs = std::min(timeoutMs, std::max<DWORD>(1u, rem));
                }
                if (frameSnap.nextAutoHideWakeSec > 0.0) {
                    DWORD ahMs = static_cast<DWORD>(std::ceil(frameSnap.nextAutoHideWakeSec * 1000.0));
                    timeoutMs = std::min(timeoutMs, std::max<DWORD>(1u, ahMs));
                }
                if (cfgRetryAtMs != 0) {
                    DWORD rem = (cfgRetryAtMs > tickMs) ? static_cast<DWORD>(cfgRetryAtMs - tickMs) : 1u;
                    timeoutMs = std::min(timeoutMs, std::max<DWORD>(1u, rem));
                }
                const ULONGLONG pollMs = fc::MiddleCursorFollowUpDelayMs(
                    tickMs, middleCursorPollUntilMs_.load(std::memory_order_acquire));
                if (pollMs != 0) {
                    timeoutMs = std::min(timeoutMs, static_cast<DWORD>(pollMs));
                }
                sleepUntilWakeOrChange(timeoutMs);
            }
        }

        cursorGuard.Shutdown();
        backdropSampler.Shutdown();
        renderer.Shutdown();
        if (cfgChangeHandle) FindCloseChangeNotification(cfgChangeHandle);
        if (frameTimer) CloseHandle(frameTimer);
        timeEndPeriod(1);
    }

    HINSTANCE hInstance_ = nullptr;
    HWND hostHwnd_ = nullptr;
    HANDLE wakeEvent_ = nullptr;
    HANDLE stopEvent_ = nullptr;
    double qpcFreq_ = 1.0;
    bool uiAccessActive_ = false;

    std::unique_ptr<ConfigManager> configMgr_;
    TrayUI tray_;
    SettingsUI settingsUI_;
    CapsLockIndicator capsIndicator_;

    // Cached live window policy snapshot so slider drags never redundantly reset language/hotkeys/tray
    std::string appliedLang_;
    bool appliedEnableHotkeys_ = true;
    std::string appliedToggleHotkey_;
    std::string appliedSettingsHotkey_;
    bool appliedHideTray_ = false;
    bool appliedEnabled_ = true;
    std::wstring appliedTrayTipLabel_;
    bool appliedCapsEnabled_ = false;
    CapsLockPos appliedCapsPos_ = CapsLockPos::BottomCenter;
    bool appliedExcludeCap_ = false;
    std::atomic<int> hwStatus_{ 0 };

    enum class StagedUpdateKind { None, PortableZip, SetupInstaller };

    std::mutex configMutex_;
    std::mutex inputMutex_;
    std::mutex updateMutex_;
    StagedUpdateKind stagedUpdateKind_ = StagedUpdateKind::None;
    std::wstring stagedUpdateDir_;
    std::wstring stagedInstallerPath_;
    bool stagedNeedsElevation_ = false;
    bool stagedPreserveUIAccess_ = false;
    bool toggleHotkeyConflict_ = false;
    bool settingsHotkeyConflict_ = false;

    std::vector<PendingSample> pendingSamples_;
    std::vector<PendingClick> pendingClicks_;
    std::vector<BYTE> rawBuf_;
    fc::PenInputTracker penTracker_;
    bool penTipDown_ = false;
    struct HidPenCacheEntry {
        HANDLE hDevice = nullptr;
        bool isPen = false;
    };
    std::array<HidPenCacheEntry, 16> hidPenCache_{};
    size_t hidPenCacheCount_ = 0;

    std::atomic<bool> running_{ false };
    std::atomic<bool> userEnabled_{ true };
    std::atomic<bool> menuOpen_{ false };
    std::atomic<bool> configDirty_{ false };
    std::atomic<bool> displayDirty_{ false };
    std::atomic<bool> backdropDirty_{ false };
    std::atomic<ULONGLONG> middleCursorPollUntilMs_{ 0 };
    std::atomic<ULONGLONG> penFallbackUntilMs_{ 0 };
    std::atomic<bool> updateCheckInFlight_{ false };

    std::thread renderThread_;
};

LONG WINAPI CrashHandler(EXCEPTION_POINTERS* ep) {
    fc::CursorGuard::EmergencyRestoreSystemCursors();
    if (ep && ep->ExceptionRecord) {
        wchar_t exePath[MAX_PATH]{};
        if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
            std::wstring logPath(exePath);
            size_t slash = logPath.find_last_of(L"\\/");
            logPath = (slash == std::wstring::npos ? L"." : logPath.substr(0, slash)) + L"\\FluidCursor_crash.log";
            std::ofstream ofs(logPath, std::ios::app);
            if (ofs.is_open()) {
                SYSTEMTIME st{};
                GetLocalTime(&st);
                char buf[256]{};
                std::snprintf(
                    buf, sizeof(buf),
                    "[%04u-%02u-%02u %02u:%02u:%02u] FluidCursor v%s crash: code=0x%08lX addr=%p\n",
                    st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
                    fc::kAppVersionA,
                    ep->ExceptionRecord->ExceptionCode,
                    ep->ExceptionRecord->ExceptionAddress);
                ofs << buf;
            }
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

DWORD TryParseGuardianParentPid(const wchar_t* p) {
    if (!p) return 0;
    while (*p == L' ' || *p == L'\t') ++p;
    // Skip argv[0] (quoted or unquoted) so exe paths containing spaces or tokens never confuse parsing
    if (*p == L'"') {
        ++p;
        while (*p && *p != L'"') ++p;
        if (*p == L'"') ++p;
    } else {
        while (*p && *p != L' ' && *p != L'\t') ++p;
    }
    constexpr wchar_t kFlag[] = L"--cursor-guardian";
    constexpr size_t kFlagLen = 17;
    while (*p) {
        while (*p == L' ' || *p == L'\t') ++p;
        if (!*p) break;
        const wchar_t* tokStart = p;
        if (*p == L'"') {
            ++p;
            while (*p && *p != L'"') ++p;
            if (*p == L'"') ++p;
        } else {
            while (*p && *p != L' ' && *p != L'\t') ++p;
        }
        const size_t tokLen = static_cast<size_t>(p - tokStart);
        if (tokLen == kFlagLen && wcsncmp(tokStart, kFlag, kFlagLen) == 0) {
            while (*p == L' ' || *p == L'\t') ++p;
            if (*p >= L'0' && *p <= L'9') {
                return static_cast<DWORD>(wcstoul(p, nullptr, 10));
            }
            return 0;
        }
    }
    return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    // Restrict delay-loaded system DLL resolution strictly to System32 (prevents portable-dir DLL hijacking)
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);

    // Ultra-lightweight guardian entry: runs BEFORE CommandLineToArgvW (shell32.dll) and CoInitializeEx
    // (ole32.dll) so the watchdog loads zero Shell/COM/D3D/GDI+ DLLs (~2 MB RAM instead of 56 MB Priv!).
    if (DWORD guardianParentPid = TryParseGuardianParentPid(GetCommandLineW()); guardianParentPid != 0) {
        HANDLE hParent = OpenProcess(SYNCHRONIZE, FALSE, guardianParentPid);
        if (hParent) {
            WaitForSingleObject(hParent, INFINITE);
            CloseHandle(hParent);
            SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0);
        } else if (GetLastError() != ERROR_ACCESS_DENIED) {
            // Parent already exited before guardian attached: restore immediately
            SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0);
        }
        return 0;
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    SetUnhandledExceptionFilter(CrashHandler);
    std::atexit(fc::CursorGuard::EmergencyRestoreSystemCursors);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    std::wstring previewPath;
    std::wstring shapesPath;
    std::wstring recoveryPath;
    std::wstring uiAccessSrcExe;
    std::wstring updateStageDir;
    std::wstring updateTargetDir;
    DWORD installerCallerPid = 0;
    DWORD updateParentPid = 0;
    bool openSettingsOnStart = false;
    bool runInstallUIAccess = false;
    bool runUninstallUIAccess = false;
    bool runDisableUIAccess = false;
    bool runConfigureUIAccessInPlace = false;
    bool runCleanupUIAccessCert = false;
    bool runApplyUpdate = false;
    bool applyUpdatePreserveUIAccess = false;

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            if (wcscmp(argv[i], L"--settings") == 0) {
                openSettingsOnStart = true;
            } else if (wcscmp(argv[i], L"--apply-update") == 0 && i + 3 < argc) {
                runApplyUpdate = true;
                updateParentPid = static_cast<DWORD>(wcstoul(argv[++i], nullptr, 10));
                updateStageDir = argv[++i];
                updateTargetDir = argv[++i];
            } else if (wcscmp(argv[i], L"--preserve-uiaccess") == 0) {
                applyUpdatePreserveUIAccess = true;
            } else if (wcscmp(argv[i], L"--configure-uiaccess") == 0) {
                runConfigureUIAccessInPlace = true;
                if (i + 1 < argc && argv[i + 1][0] != L'-') uiAccessSrcExe = argv[++i];
            } else if (wcscmp(argv[i], L"--cleanup-uiaccess-cert") == 0) {
                runCleanupUIAccessCert = true;
            } else if (wcscmp(argv[i], L"--disable-uiaccess") == 0) {
                runDisableUIAccess = true;
                if (i + 1 < argc && argv[i + 1][0] != L'-') uiAccessSrcExe = argv[++i];
                if (i + 1 < argc && argv[i + 1][0] != L'-') installerCallerPid = static_cast<DWORD>(wcstoul(argv[++i], nullptr, 10));
            } else if (wcscmp(argv[i], L"--install-uiaccess") == 0) {
                runInstallUIAccess = true;
                if (i + 1 < argc && argv[i + 1][0] != L'-') uiAccessSrcExe = argv[++i];
                if (i + 1 < argc && argv[i + 1][0] != L'-') installerCallerPid = static_cast<DWORD>(wcstoul(argv[++i], nullptr, 10));
            } else if (wcscmp(argv[i], L"--uninstall-uiaccess") == 0) {
                runUninstallUIAccess = true;
                if (i + 1 < argc && argv[i + 1][0] != L'-') installerCallerPid = static_cast<DWORD>(wcstoul(argv[++i], nullptr, 10));
            } else if (i + 1 < argc && wcscmp(argv[i], L"--render-preview") == 0) {
                previewPath = argv[++i];
            } else if (i + 1 < argc && wcscmp(argv[i], L"--render-shapes") == 0) {
                shapesPath = argv[++i];
            } else if (i + 1 < argc && wcscmp(argv[i], L"--render-recovery") == 0) {
                recoveryPath = argv[++i];
            }
        }
        LocalFree(argv);
    }

    if (runInstallUIAccess || runUninstallUIAccess || runDisableUIAccess) {
        fc::i18n::Init({});
        fc::i18n::Select("auto");
    }

    if (runApplyUpdate) {
        int rc = RunApplyUpdateHelper(updateParentPid, updateStageDir, updateTargetDir, applyUpdatePreserveUIAccess);
        CoUninitialize();
        return rc;
    }

    if (runConfigureUIAccessInPlace) {
        if (uiAccessSrcExe.empty()) {
            wchar_t selfBuf[MAX_PATH]{};
            GetModuleFileNameW(nullptr, selfBuf, MAX_PATH);
            uiAccessSrcExe = selfBuf;
        }
        bool ok = fc::UIAccessInstaller::ConfigureUIAccessInPlace(uiAccessSrcExe);
        CoUninitialize();
        return ok ? 0 : 1;
    }

    if (runCleanupUIAccessCert) {
        fc::UIAccessInstaller::CleanupLocalUIAccessCertAndCursors();
        CoUninitialize();
        return 0;
    }

    if (runDisableUIAccess) {
        int rc = fc::UIAccessInstaller::RunElevatedDisableInPlace(uiAccessSrcExe, installerCallerPid);
        CoUninitialize();
        return rc;
    }

    if (runInstallUIAccess) {
        int rc = fc::UIAccessInstaller::RunElevatedInstall(uiAccessSrcExe, installerCallerPid);
        CoUninitialize();
        return rc;
    }

    if (runUninstallUIAccess) {
        int rc = fc::UIAccessInstaller::RunElevatedUninstall(installerCallerPid);
        CoUninitialize();
        return rc;
    }

    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);

    AppController app;
    int exitCode = app.Run(hInstance, previewPath, shapesPath, recoveryPath, openSettingsOnStart);

    CoUninitialize();
    return exitCode;
}
