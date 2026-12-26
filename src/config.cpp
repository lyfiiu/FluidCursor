#include "localization.h"
#include "config.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iomanip>

namespace fc {

namespace {

std::string Trim(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::string ToLower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

int HexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

bool ParseHexRGB(const std::string& raw, float& r, float& g, float& b) {
    std::string s = Trim(raw);
    if (!s.empty() && s[0] == '#') s.erase(s.begin());
    if (s.size() == 3) {
        int h0 = HexVal(s[0]), h1 = HexVal(s[1]), h2 = HexVal(s[2]);
        if (h0 < 0 || h1 < 0 || h2 < 0) return false;
        r = static_cast<float>(h0 * 17) / 255.0f;
        g = static_cast<float>(h1 * 17) / 255.0f;
        b = static_cast<float>(h2 * 17) / 255.0f;
        return true;
    }
    if (s.size() == 6 || s.size() == 8) {
        int d[6];
        for (int i = 0; i < 6; ++i) {
            d[i] = HexVal(s[static_cast<size_t>(i)]);
            if (d[i] < 0) return false;
        }
        r = static_cast<float>((d[0] << 4) | d[1]) / 255.0f;
        g = static_cast<float>((d[2] << 4) | d[3]) / 255.0f;
        b = static_cast<float>((d[4] << 4) | d[5]) / 255.0f;
        return true;
    }
    return false;
}

std::string EscapeJsonString(const std::string& raw) {
    std::string out;
    out.reserve(raw.size() + 8);
    for (char c : raw) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out.push_back(c);
    }
    return out;
}

bool ExtractJsonString(const std::string& json, const std::string& key, std::string& out) {
    std::string pat = "\"" + key + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    size_t q1 = json.find('"', pos + 1);
    if (q1 == std::string::npos) return false;
    std::string decoded;
    for (size_t i = q1 + 1; i < json.size(); ++i) {
        char c = json[i];
        if (c == '"') {
            out = std::move(decoded);
            return true;
        }
        if (c == '\\' && i + 1 < json.size()) {
            char n = json[++i];
            if (n == '\\' || n == '"' || n == '/') decoded.push_back(n);
            else if (n == 'n') decoded.push_back('\n');
            else if (n == 'r') decoded.push_back('\r');
            else if (n == 't') decoded.push_back('\t');
            else decoded.push_back(n);
        } else {
            decoded.push_back(c);
        }
    }
    return false;
}

bool ExtractJsonFloat(const std::string& json, const std::string& key, float& out) {
    std::string pat = "\"" + key + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    size_t end = pos;
    while (end < json.size() &&
           (std::isdigit(static_cast<unsigned char>(json[end])) ||
            json[end] == '.' || json[end] == '-' || json[end] == '+')) {
        ++end;
    }
    if (end == pos) return false;
    try {
        out = std::stof(json.substr(pos, end - pos));
        return std::isfinite(out);
    } catch (...) {
        return false;
    }
}

bool ExtractJsonInt(const std::string& json, const std::string& key, int& out) {
    float f = 0.0f;
    if (!ExtractJsonFloat(json, key, f)) return false;
    out = static_cast<int>(std::lround(f));
    return true;
}

bool ExtractJsonBool(const std::string& json, const std::string& key, bool& out) {
    std::string pat = "\"" + key + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (json.compare(pos, 4, "true") == 0) {
        out = true;
        return true;
    }
    if (json.compare(pos, 5, "false") == 0) {
        out = false;
        return true;
    }
    return false;
}

bool ExtractJsonStringArray(const std::string& json, const std::string& key, std::vector<std::string>& out) {
    std::string pat = "\"" + key + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    size_t lb = json.find('[', pos + 1);
    if (lb == std::string::npos) return false;
    size_t rb = json.find(']', lb + 1);
    if (rb == std::string::npos) return false;

    out.clear();
    size_t cur = lb + 1;
    while (cur < rb) {
        size_t q1 = json.find('"', cur);
        if (q1 == std::string::npos || q1 >= rb) break;
        size_t q2 = json.find('"', q1 + 1);
        if (q2 == std::string::npos || q2 >= rb) break;
        std::string item = Trim(json.substr(q1 + 1, q2 - q1 - 1));
        if (!item.empty()) out.push_back(item);
        cur = q2 + 1;
    }
    return true;
}

bool GetFileLastWriteTime(const std::wstring& path, FILETIME& ft) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
        return false;
    }
    ft = data.ftLastWriteTime;
    return true;
}

std::wstring NormalizeDirPath(std::wstring p) {
    for (wchar_t& c : p) {
        if (c == L'/') c = L'\\';
        else c = static_cast<wchar_t>(std::towlower(c));
    }
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    return p;
}

bool IsPathUnderPrefix(const std::wstring& dir, const std::wstring& prefix) {
    if (prefix.empty() || dir.size() < prefix.size()) return false;
    if (dir.compare(0, prefix.size(), prefix) != 0) return false;
    return dir.size() == prefix.size() || dir[prefix.size()] == L'\\';
}

bool IsUnderProgramFilesDir(const std::wstring& dir) {
    const std::wstring normDir = NormalizeDirPath(dir);
    auto checkEnv = [&](const wchar_t* varName) {
        wchar_t buf[MAX_PATH]{};
        DWORD n = GetEnvironmentVariableW(varName, buf, MAX_PATH);
        if (n == 0 || n >= MAX_PATH) return false;
        return IsPathUnderPrefix(normDir, NormalizeDirPath(buf));
    };
    return checkEnv(L"ProgramFiles") || checkEnv(L"ProgramFiles(x86)") || checkEnv(L"ProgramW6432");
}

bool IsDirectoryWritable(const std::wstring& dir) {
    if (dir.empty()) return false;
    std::wstring probe = dir + L"\\.fc_write_probe_" + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    HANDLE h = CreateFileW(
        probe.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,
        nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

bool IsPortableModeRequested(const std::wstring& exeDir) {
    wchar_t envBuf[32]{};
    DWORD n = GetEnvironmentVariableW(L"FLUIDCURSOR_PORTABLE", envBuf, 32);
    if (n > 0 && n < 32 && wcscmp(envBuf, L"1") == 0) return true;
    std::wstring flagPath = exeDir + L"\\portable.flag";
    DWORD attr = GetFileAttributesW(flagPath.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

} // namespace

const wchar_t* PresetDisplayName(ThemePreset preset) {
    switch (preset) {
    case ThemePreset::Mist:     return fc::i18n::Tr(L"Minimal Silver");
    case ThemePreset::Skydive:  return fc::i18n::Tr(L"Ice Blue");
    case ThemePreset::Pure:     return fc::i18n::Tr(L"Neon Fluid");
    case ThemePreset::Obsidian: return fc::i18n::Tr(L"Obsidian");
    case ThemePreset::Invert:   return fc::i18n::Tr(L"Adaptive B/W");
    case ThemePreset::Custom:   return fc::i18n::Tr(L"Custom");
    }
    return fc::i18n::Tr(L"Minimal Silver");
}

const wchar_t* PresetShortSubtitle(ThemePreset preset) {
    switch (preset) {
    case ThemePreset::Mist:     return fc::i18n::Tr(L"Clean Comet");
    case ThemePreset::Skydive:  return fc::i18n::Tr(L"Full Effects");
    case ThemePreset::Pure:     return fc::i18n::Tr(L"Paper Plane");
    case ThemePreset::Obsidian: return fc::i18n::Tr(L"Light Office");
    case ThemePreset::Invert:   return fc::i18n::Tr(L"Universal Contrast");
    case ThemePreset::Custom:   return fc::i18n::Tr(L"Manual");
    }
    return fc::i18n::Tr(L"Manual");
}

std::string PresetKeyName(ThemePreset preset) {
    switch (preset) {
    case ThemePreset::Mist:     return "mist";
    case ThemePreset::Skydive:  return "skydive";
    case ThemePreset::Obsidian: return "obsidian";
    case ThemePreset::Pure:     return "fluid";
    case ThemePreset::Invert:   return "invert";
    case ThemePreset::Custom:   return "custom";
    }
    return "mist";
}

ThemePreset ParsePresetKey(const std::string& key) {
    std::string k = ToLower(Trim(key));
    if (k == "skydive") return ThemePreset::Skydive;
    if (k == "obsidian") return ThemePreset::Obsidian;
    if (k == "pure" || k == "fluid" || k == "neon") return ThemePreset::Pure;
    if (k == "invert" || k == "adaptive") return ThemePreset::Invert;
    if (k == "custom") return ThemePreset::Custom;
    return ThemePreset::Mist;
}

const wchar_t* CursorStyleDisplayName(CursorStyle style) {
    switch (style) {
    case CursorStyle::Skydive:    return fc::i18n::Tr(L"Skydive Rounded");
    case CursorStyle::Classic:    return fc::i18n::Tr(L"Classic Arrow");
    case CursorStyle::Osu:        return fc::i18n::Tr(L"osu! Ring");
    case CursorStyle::Dot:        return fc::i18n::Tr(L"Minimal Dot");
    case CursorStyle::PaperPlane: return fc::i18n::Tr(L"Paper Plane");
    case CursorStyle::Lightning:  return fc::i18n::Tr(L"Lightning Bolt");
    case CursorStyle::Native:     return fc::i18n::Tr(L"Native Cursor");
    case CursorStyle::CustomSkin: return fc::i18n::Tr(L"Custom Skin");
    }
    return fc::i18n::Tr(L"Skydive Rounded");
}

std::string CursorStyleKeyName(CursorStyle style) {
    switch (style) {
    case CursorStyle::Skydive:    return "skydive";
    case CursorStyle::Classic:    return "classic";
    case CursorStyle::Osu:        return "osu";
    case CursorStyle::Dot:        return "dot";
    case CursorStyle::PaperPlane: return "paperplane";
    case CursorStyle::Lightning:  return "lightning";
    case CursorStyle::Native:     return "native";
    case CursorStyle::CustomSkin: return "customskin";
    }
    return "skydive";
}

CursorStyle ParseCursorStyleKey(const std::string& key) {
    std::string k = ToLower(Trim(key));
    if (k == "classic") return CursorStyle::Classic;
    if (k == "osu") return CursorStyle::Osu;
    if (k == "dot") return CursorStyle::Dot;
    if (k == "paperplane" || k == "paper_plane" || k == "plane") return CursorStyle::PaperPlane;
    if (k == "lightning" || k == "bolt" || k == "flash") return CursorStyle::Lightning;
    if (k == "native" || k == "system") return CursorStyle::Native;
    if (k == "customskin" || k == "custom_skin" || k == "skin") return CursorStyle::CustomSkin;
    return CursorStyle::Skydive;
}

const wchar_t* TrailStyleDisplayName(TrailStyle style) {
    switch (style) {
    case TrailStyle::Comet:   return fc::i18n::Tr(L"Liquid Comet");
    case TrailStyle::Neon:    return fc::i18n::Tr(L"Neon Ribbon");
    case TrailStyle::Beads:   return fc::i18n::Tr(L"osu! Bead Trail");
    case TrailStyle::Minimal: return fc::i18n::Tr(L"Fine Line");
    case TrailStyle::Fluid:   return fc::i18n::Tr(L"Iridescent Fluid");
    }
    return fc::i18n::Tr(L"Liquid Comet");
}

std::string TrailStyleKeyName(TrailStyle style) {
    switch (style) {
    case TrailStyle::Comet:   return "comet";
    case TrailStyle::Neon:    return "neon";
    case TrailStyle::Beads:   return "beads";
    case TrailStyle::Minimal: return "minimal";
    case TrailStyle::Fluid:   return "fluid";
    }
    return "comet";
}

TrailStyle ParseTrailStyleKey(const std::string& key) {
    std::string k = ToLower(Trim(key));
    if (k == "neon") return TrailStyle::Neon;
    if (k == "beads" || k == "osu") return TrailStyle::Beads;
    if (k == "minimal") return TrailStyle::Minimal;
    if (k == "fluid") return TrailStyle::Fluid;
    return TrailStyle::Comet;
}

const wchar_t* MorphAnimStyleDisplayName(MorphAnimStyle style) {
    switch (style) {
    case MorphAnimStyle::Grow: return fc::i18n::Tr(L"Stretch (keep orientation)");
    case MorphAnimStyle::Spin: return fc::i18n::Tr(L"Arc Return (classic spin)");
    }
    return fc::i18n::Tr(L"Stretch (keep orientation)");
}

std::string MorphAnimStyleKeyName(MorphAnimStyle style) {
    switch (style) {
    case MorphAnimStyle::Grow: return "grow";
    case MorphAnimStyle::Spin: return "spin";
    }
    return "grow";
}

MorphAnimStyle ParseMorphAnimStyleKey(const std::string& key) {
    std::string k = ToLower(Trim(key));
    if (k == "spin" || k == "rotate" || k == "classic") return MorphAnimStyle::Spin;
    return MorphAnimStyle::Grow;
}

ThemeColors AppConfig::ResolveTheme() const {
    ThemeColors t{};
    switch (preset) {
    case ThemePreset::Mist:
        t.arrowFill   = { 0.89f, 0.91f, 0.95f, arrowOpacity };
        t.arrowRim    = { 0.20f, 0.23f, 0.30f, 0.56f };
        t.arrowShadow = { 0.04f, 0.05f, 0.08f, 0.32f };
        t.trailCore   = { 0.66f, 0.70f, 0.76f, 1.0f };
        t.trailEdge   = { 0.16f, 0.19f, 0.25f, 0.22f };
        t.trailAlphaScale = 1.0f;
        t.glowBoost = glowStrength;
        break;

    case ThemePreset::Skydive:
        t.arrowFill   = { 0.95f, 0.98f, 1.00f, arrowOpacity };
        t.arrowRim    = { 0.28f, 0.64f, 0.98f, 0.82f };
        t.arrowShadow = { 0.18f, 0.56f, 0.98f, 0.42f };
        t.trailCore   = { 0.72f, 0.89f, 1.00f, 1.0f };
        t.trailEdge   = { 0.22f, 0.62f, 1.00f, 0.48f };
        t.trailAlphaScale = 1.25f;
        t.glowBoost = std::max(glowStrength, 0.42f);
        break;

    case ThemePreset::Obsidian:
        t.arrowFill   = { 0.12f, 0.13f, 0.17f, std::min(1.0f, arrowOpacity + 0.05f) };
        t.arrowRim    = { 0.99f, 0.99f, 1.00f, 0.97f };
        t.arrowShadow = { 0.02f, 0.03f, 0.06f, 0.36f };
        t.trailCore   = { 0.24f, 0.27f, 0.34f, 1.0f };
        t.trailEdge   = { 0.94f, 0.96f, 1.00f, 0.42f };
        t.trailAlphaScale = 1.15f;
        t.glowBoost = glowStrength * 0.6f;
        break;

    case ThemePreset::Pure:
        // Vibrant neon-violet & cyan iridescent preset (used with Fluid trail & PaperPlane)
        t.arrowFill   = { 0.96f, 0.95f, 1.00f, arrowOpacity };
        t.arrowRim    = { 0.49f, 0.36f, 1.00f, 0.86f };
        t.arrowShadow = { 0.38f, 0.24f, 0.92f, 0.44f };
        t.trailCore   = { 0.40f, 0.91f, 0.98f, 1.0f };
        t.trailEdge   = { 0.49f, 0.36f, 1.00f, 0.56f };
        t.trailAlphaScale = 1.25f;
        t.glowBoost = std::max(glowStrength, 0.48f);
        break;

    case ThemePreset::Invert:
        // Dual-polarity frosted high-contrast palette: crisp dark translucent fill + pure white rim
        // + dark outer shadow + luminous core / dark edge trail, legible on both pure #000 and #FFF.
        t.arrowFill   = { 0.18f, 0.21f, 0.27f, std::min(0.86f, arrowOpacity) };
        t.arrowRim    = { 1.00f, 1.00f, 1.00f, 0.98f };
        t.arrowShadow = { 0.02f, 0.02f, 0.04f, 0.56f };
        t.trailCore   = { 0.92f, 0.95f, 1.00f, 1.0f };
        t.trailEdge   = { 0.08f, 0.10f, 0.15f, 0.62f };
        t.trailAlphaScale = 1.12f;
        t.glowBoost = std::max(glowStrength, 0.30f);
        break;

    case ThemePreset::Custom: {
        float cr = 0.89f, cg = 0.91f, cb = 0.95f;
        float ar = 0.28f, ag = 0.64f, ab = 0.98f;
        ParseHexRGB(customColorHex, cr, cg, cb);
        ParseHexRGB(customAccentHex, ar, ag, ab);

        float tr = cr * 0.65f + ar * 0.35f;
        float tg = cg * 0.65f + ag * 0.35f;
        float tb = cb * 0.65f + ab * 0.35f;
        if (!customTrailHex.empty()) {
            ParseHexRGB(customTrailHex, tr, tg, tb);
        }

        const float fillLuma   = 0.2126f * cr + 0.7152f * cg + 0.0722f * cb;
        const float accentLuma = 0.2126f * ar + 0.7152f * ag + 0.0722f * ab;
        const float trailLuma  = 0.2126f * tr + 0.7152f * tg + 0.0722f * tb;

        if (fillLuma < 0.30f && accentLuma > 0.88f && trailLuma > 0.75f) {
            // Dual-polarity contrast continuity (e.g. customized starting from Invert preset)
            t.arrowFill   = { cr, cg, cb, std::min(0.86f, arrowOpacity) };
            t.arrowRim    = { ar, ag, ab, 0.98f };
            t.arrowShadow = { 0.02f, 0.02f, 0.04f, 0.56f };
            t.trailCore   = { tr, tg, tb, 1.0f };
            t.trailEdge   = { 0.08f, 0.10f, 0.15f, 0.62f };
            t.trailAlphaScale = 1.12f;
            t.glowBoost = std::max(glowStrength, 0.28f);
        } else if (fillLuma < 0.25f && accentLuma > 0.85f) {
            // Dark-ink high-contrast continuity (e.g. customized starting from Obsidian preset)
            t.arrowFill   = { cr, cg, cb, std::min(1.0f, arrowOpacity + 0.05f) };
            t.arrowRim    = { ar, ag, ab, 0.97f };
            t.arrowShadow = { 0.02f, 0.03f, 0.06f, 0.36f };
            t.trailCore   = { tr, tg, tb, 1.0f };
            t.trailEdge   = { ar, ag, ab, 0.42f };
            t.trailAlphaScale = 1.15f;
            t.glowBoost = glowStrength * 0.65f;
        } else if (fillLuma > 0.75f && accentLuma < 0.45f) {
            // Frosted mist continuity (e.g. customized starting from Mist preset)
            t.arrowFill   = { cr, cg, cb, arrowOpacity };
            t.arrowRim    = { ar, ag, ab, 0.58f };
            t.arrowShadow = { 0.04f, 0.05f, 0.08f, 0.32f };
            t.trailCore   = { tr, tg, tb, 1.0f };
            t.trailEdge   = { ar * 0.6f, ag * 0.6f, ab * 0.6f, 0.24f };
            t.trailAlphaScale = 1.0f;
            t.glowBoost = glowStrength;
        } else {
            float rimR = ar, rimG = ag, rimB = ab, rimA = 0.82f;
            if (fillLuma < 0.25f) {
                rimR = std::max(ar, 0.85f);
                rimG = std::max(ag, 0.85f);
                rimB = std::max(ab, 0.85f);
                rimA = 0.88f;
            }
            t.arrowFill   = { cr, cg, cb, arrowOpacity };
            t.arrowRim    = { rimR, rimG, rimB, rimA };
            t.arrowShadow = { ar * 0.45f, ag * 0.45f, ab * 0.45f, 0.38f };
            t.trailCore   = { tr, tg, tb, 1.0f };
            t.trailEdge   = { ar, ag, ab, 0.48f };
            t.trailAlphaScale = 1.20f;
            t.glowBoost = std::max(glowStrength, 0.32f);
        }
        break;
    }
    }

    if (trailStyle == TrailStyle::Neon) {
        t.glowBoost = std::clamp(t.glowBoost + 0.55f, 0.55f, 1.0f);
        t.trailAlphaScale = std::min(t.trailAlphaScale * 1.18f, 1.6f);
        t.trailEdge.a = std::max(t.trailEdge.a, 0.58f);
    } else if (trailStyle == TrailStyle::Fluid) {
        t.glowBoost = std::clamp(t.glowBoost + 0.50f, 0.52f, 1.0f);
        t.trailAlphaScale = std::min(t.trailAlphaScale * 1.22f, 1.65f);
        t.trailEdge.a = std::max(t.trailEdge.a, 0.54f);
    } else if (trailStyle == TrailStyle::Minimal) {
        t.glowBoost *= 0.45f;
        t.trailAlphaScale *= 0.85f;
    }

    float g2r = 0.0f, g2g = 0.0f, g2b = 0.0f;
    if (!customGlowColor2Hex.empty() && ParseHexRGB(customGlowColor2Hex, g2r, g2g, g2b)) {
        t.glowColor2 = { g2r, g2g, g2b, 1.0f };
    } else {
        t.glowColor2 = { 0.0f, 0.0f, 0.0f, 0.0f };
    }

    return t;
}

namespace {

bool SameHex(const std::string& a, const std::string& b) {
    float ar = 0, ag = 0, ab = 0, br = 0, bg = 0, bb = 0;
    if (!ParseHexRGB(a, ar, ag, ab) || !ParseHexRGB(b, br, bg, bb)) {
        return ToLower(Trim(a)) == ToLower(Trim(b));
    }
    return std::abs(ar - br) < 0.015f && std::abs(ag - bg) < 0.015f && std::abs(ab - bb) < 0.015f;
}

bool NearF(float a, float b, float eps = 0.55f) {
    return std::abs(a - b) <= eps;
}

AppConfig MakePresetTemplate(ThemePreset p) {
    AppConfig t{};
    t.preset = p;
    switch (p) {
    case ThemePreset::Mist:
        t.cursorStyle      = CursorStyle::Skydive;
        t.trailStyle       = TrailStyle::Comet;
        t.morphAnimation   = MorphAnimStyle::Grow;
        t.realInvertCursor = false;
        t.speedColors      = false;
        t.slashEffect      = false;
        t.sparkParticles   = false;
        t.physicsMotionBlur = false;
        t.clickPulse       = true;
        t.arrowSize        = 22.0f;
        t.trailWidth       = 10.5f;
        t.trailDurationMs  = 175.0f;
        t.trailOpacity     = 0.42f;
        t.glowStrength     = 0.16f;
        t.morphStartSpeed  = 240.0f;
        t.morphInMs        = 75.0f;
        t.morphOutMs       = 135.0f;
        t.maxTrailNodes    = 48;
        t.customColorHex   = "#E3E8F2";
        t.customAccentHex  = "#4B5568";
        t.customTrailHex   = "#A8B2C2";
        break;

    case ThemePreset::Skydive:
        t.cursorStyle      = CursorStyle::Skydive;
        t.trailStyle       = TrailStyle::Comet;
        t.morphAnimation   = MorphAnimStyle::Grow;
        t.realInvertCursor = false;
        t.speedColors      = true;
        t.slashEffect      = true;
        t.sparkParticles   = true;
        t.physicsMotionBlur = false;
        t.clickPulse       = true;
        t.arrowSize        = 22.0f;
        t.trailWidth       = 11.0f;
        t.trailDurationMs  = 185.0f;
        t.trailOpacity     = 0.48f;
        t.glowStrength     = 0.42f;
        t.morphStartSpeed  = 220.0f;
        t.morphInMs        = 70.0f;
        t.morphOutMs       = 135.0f;
        t.maxTrailNodes    = 64;
        t.customColorHex   = "#F2FAFF";
        t.customAccentHex  = "#47A3FA";
        t.customTrailHex   = "#B8E3FF";
        break;

    case ThemePreset::Pure:
        t.cursorStyle      = CursorStyle::PaperPlane;
        t.trailStyle       = TrailStyle::Fluid;
        t.morphAnimation   = MorphAnimStyle::Spin;
        t.realInvertCursor = false;
        t.speedColors      = true;
        t.slashEffect      = true;
        t.sparkParticles   = true;
        t.physicsMotionBlur = false;
        t.clickPulse       = true;
        t.arrowSize        = 24.0f;
        t.trailWidth       = 13.0f;
        t.trailDurationMs  = 210.0f;
        t.trailOpacity     = 0.56f;
        t.glowStrength     = 0.50f;
        t.morphStartSpeed  = 200.0f;
        t.morphInMs        = 65.0f;
        t.morphOutMs       = 145.0f;
        t.maxTrailNodes    = 80;
        t.customColorHex   = "#F5F3FF";
        t.customAccentHex  = "#7C5CFF";
        t.customTrailHex   = "#67E8F9";
        break;

    case ThemePreset::Obsidian:
        t.cursorStyle      = CursorStyle::Classic;
        t.trailStyle       = TrailStyle::Minimal;
        t.morphAnimation   = MorphAnimStyle::Grow;
        t.realInvertCursor = false;
        t.speedColors      = false;
        t.slashEffect      = false;
        t.sparkParticles   = false;
        t.physicsMotionBlur = false;
        t.clickPulse       = true;
        t.arrowSize        = 22.0f;
        t.trailWidth       = 8.0f;
        t.trailDurationMs  = 145.0f;
        t.trailOpacity     = 0.46f;
        t.glowStrength     = 0.14f;
        t.morphStartSpeed  = 260.0f;
        t.morphInMs        = 70.0f;
        t.morphOutMs       = 125.0f;
        t.maxTrailNodes    = 48;
        t.customColorHex   = "#1E222B";
        t.customAccentHex  = "#FFFFFF";
        t.customTrailHex   = "#3D4454";
        break;

    case ThemePreset::Invert:
        t.cursorStyle      = CursorStyle::Skydive;
        t.trailStyle       = TrailStyle::Minimal;
        t.morphAnimation   = MorphAnimStyle::Spin;
        t.realInvertCursor = true;
        t.speedColors      = false;
        t.slashEffect      = false;
        t.sparkParticles   = false;
        t.physicsMotionBlur = false;
        t.clickPulse       = true;
        t.arrowSize        = 22.0f;
        t.trailWidth       = 16.0f;
        t.trailDurationMs  = 145.0f;
        t.trailOpacity     = 0.46f;
        t.glowStrength     = 0.14f;
        t.morphStartSpeed  = 260.0f;
        t.morphInMs        = 70.0f;
        t.morphOutMs       = 125.0f;
        t.maxTrailNodes    = 48;
        t.customColorHex   = "#1E222B";
        t.customAccentHex  = "#FFFFFF";
        t.customTrailHex   = "#3D4454";
        break;

    case ThemePreset::Custom:
        break;
    }
    return t;
}

bool MatchesPresetTemplate(const AppConfig& cfg, ThemePreset p) {
    const AppConfig ref = MakePresetTemplate(p);
    return cfg.cursorStyle == ref.cursorStyle &&
           cfg.trailStyle == ref.trailStyle &&
           cfg.morphAnimation == ref.morphAnimation &&
           cfg.enableTrail == ref.enableTrail &&
           cfg.enableMorph == ref.enableMorph &&
           cfg.realInvertCursor == ref.realInvertCursor &&
           cfg.breathingEffect == ref.breathingEffect &&
           cfg.speedColors == ref.speedColors &&
           cfg.slashEffect == ref.slashEffect &&
           cfg.sparkParticles == ref.sparkParticles &&
           cfg.physicsMotionBlur == ref.physicsMotionBlur &&
           cfg.clickPulse == ref.clickPulse &&
           NearF(cfg.arrowSize, ref.arrowSize, 0.4f) &&
           NearF(cfg.glowWidth, ref.glowWidth, 0.04f) &&
           NearF(cfg.trailWidth, ref.trailWidth, 0.55f) &&
           NearF(cfg.trailDurationMs, ref.trailDurationMs, 3.0f) &&
           NearF(cfg.trailOpacity, ref.trailOpacity, 0.015f) &&
           NearF(cfg.morphStartSpeed, ref.morphStartSpeed, 6.0f) &&
           NearF(cfg.morphInMs, ref.morphInMs, 3.0f) &&
           NearF(cfg.morphOutMs, ref.morphOutMs, 3.0f) &&
           cfg.maxTrailNodes == ref.maxTrailNodes &&
           SameHex(cfg.customColorHex, ref.customColorHex) &&
           SameHex(cfg.customAccentHex, ref.customAccentHex) &&
           SameHex(cfg.customGlowColor2Hex, ref.customGlowColor2Hex) &&
           SameHex(cfg.customTrailHex, ref.customTrailHex);
}

} // namespace

void AppConfig::ApplyPreset(ThemePreset p) {
    if (p == ThemePreset::Custom) {
        preset = ThemePreset::Custom;
        return;
    }
    const AppConfig ref = MakePresetTemplate(p);
    preset            = p;
    cursorStyle       = ref.cursorStyle;
    trailStyle        = ref.trailStyle;
    morphAnimation    = ref.morphAnimation;
    enableTrail       = ref.enableTrail;
    enableMorph       = ref.enableMorph;
    realInvertCursor  = ref.realInvertCursor;
    breathingEffect   = ref.breathingEffect;
    speedColors       = ref.speedColors;
    slashEffect       = ref.slashEffect;
    sparkParticles    = ref.sparkParticles;
    physicsMotionBlur = ref.physicsMotionBlur;
    clickPulse        = ref.clickPulse;
    arrowSize         = ref.arrowSize;
    trailWidth        = ref.trailWidth;
    trailDurationMs   = ref.trailDurationMs;
    trailOpacity      = ref.trailOpacity;
    glowStrength      = ref.glowStrength;
    glowWidth         = ref.glowWidth;
    morphStartSpeed   = ref.morphStartSpeed;
    morphInMs         = ref.morphInMs;
    morphOutMs        = ref.morphOutMs;
    maxTrailNodes     = ref.maxTrailNodes;
    customColorHex    = ref.customColorHex;
    customAccentHex   = ref.customAccentHex;
    customGlowColor2Hex = ref.customGlowColor2Hex;
    customTrailHex    = ref.customTrailHex;
}

ThemePreset AppConfig::DetectMatchingPreset() const {
    static constexpr ThemePreset kBuiltins[] = {
        ThemePreset::Skydive,
        ThemePreset::Mist,
        ThemePreset::Pure,
        ThemePreset::Obsidian,
        ThemePreset::Invert
    };
    for (ThemePreset p : kBuiltins) {
        if (MatchesPresetTemplate(*this, p)) {
            return p;
        }
    }
    return ThemePreset::Custom;
}

void AppConfig::SyncPresetFromValues() {
    preset = DetectMatchingPreset();
}

ConfigManager::ConfigManager(const std::wstring& path) : path_(path) {}

std::wstring ConfigManager::GetAppDataDirectory() {
    wchar_t buf[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
    std::wstring base;
    if (n > 0 && n < MAX_PATH) {
        base = buf;
    } else {
        n = GetEnvironmentVariableW(L"USERPROFILE", buf, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            base = std::wstring(buf) + L"\\AppData\\Roaming";
        }
    }
    if (base.empty()) return {};
    std::wstring dir = base + L"\\FluidCursor";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::wstring ConfigManager::ResolveConfigPath(const std::wstring& exeDir) {
    const std::wstring exeCfg = exeDir + L"\\config.json";
    const bool inProgramFiles = IsUnderProgramFilesDir(exeDir);
    const bool portable = !inProgramFiles && (IsPortableModeRequested(exeDir) || IsDirectoryWritable(exeDir));
    if (portable) {
        return exeCfg;
    }

    const std::wstring appDataDir = GetAppDataDirectory();
    if (appDataDir.empty()) {
        return exeCfg;
    }
    const std::wstring userCfg = appDataDir + L"\\config.json";
    // One-time seamless migration when moving from Program Files / read-only dir to %APPDATA%
    if (GetFileAttributesW(userCfg.c_str()) == INVALID_FILE_ATTRIBUTES &&
        GetFileAttributesW(exeCfg.c_str()) != INVALID_FILE_ATTRIBUTES) {
        CopyFileW(exeCfg.c_str(), userCfg.c_str(), TRUE);
    }
    return userCfg;
}

void ConfigManager::TouchWriteTime() {
    if (GetFileLastWriteTime(path_, lastWriteTime_)) {
        hasWriteTime_ = true;
    }
}

bool ConfigManager::Load() {
    std::ifstream ifs(path_);
    if (!ifs.is_open()) {
        // A locked or unreadable file is not an invitation to truncate it.
        if (GetFileAttributesW(path_.c_str()) == INVALID_FILE_ATTRIBUTES &&
            GetLastError() == ERROR_FILE_NOT_FOUND) {
            Save();
            TouchWriteTime();
        }
        return false;
    }
    std::stringstream ss;
    ss << ifs.rdbuf();
    std::string content = ss.str();

    std::string sVal;
    config_.language = "auto";
    if (ExtractJsonString(content, "language", sVal)) {
        const std::wstring id(sVal.begin(), sVal.end());
        if (fc::i18n::ValidLocaleId(id)) config_.language = sVal;
    }
    if (ExtractJsonString(content, "preset", sVal)) {
        config_.preset = ParsePresetKey(sVal);
    }
    if (ExtractJsonString(content, "cursorStyle", sVal)) {
        config_.cursorStyle = ParseCursorStyleKey(sVal);
    }
    if (ExtractJsonString(content, "trailStyle", sVal)) {
        config_.trailStyle = ParseTrailStyleKey(sVal);
    }
    if (ExtractJsonString(content, "morphAnimation", sVal) ||
        ExtractJsonString(content, "recoveryStyle", sVal)) {
        config_.morphAnimation = ParseMorphAnimStyleKey(sVal);
    } else {
        bool legacyKeepOrient = false;
        if (ExtractJsonBool(content, "keepArrowOrientation", legacyKeepOrient)) {
            config_.morphAnimation = legacyKeepOrient ? MorphAnimStyle::Grow : MorphAnimStyle::Spin;
        } else {
            config_.morphAnimation = MorphAnimStyle::Grow;
        }
    }
    ExtractJsonFloat(content, "arrowSize", config_.arrowSize);
    ExtractJsonFloat(content, "trailWidth", config_.trailWidth);
    ExtractJsonFloat(content, "trailDurationMs", config_.trailDurationMs);
    ExtractJsonFloat(content, "trailOpacity", config_.trailOpacity);
    ExtractJsonBool(content, "speedColors", config_.speedColors);
    ExtractJsonFloat(content, "arrowOpacity", config_.arrowOpacity);
    ExtractJsonFloat(content, "morphStartSpeed", config_.morphStartSpeed);
    ExtractJsonFloat(content, "morphFullSpeed", config_.morphFullSpeed);
    ExtractJsonBool(content, "slashEffect", config_.slashEffect);
    ExtractJsonFloat(content, "morphInMs", config_.morphInMs);
    ExtractJsonFloat(content, "morphOutMs", config_.morphOutMs);
    ExtractJsonBool(content, "enableTrail", config_.enableTrail);
    ExtractJsonBool(content, "enableMorph", config_.enableMorph);
    if (!ExtractJsonBool(content, "realInvertCursor", config_.realInvertCursor)) {
        config_.realInvertCursor = (config_.preset == ThemePreset::Invert);
    }
    ExtractJsonBool(content, "breathingEffect", config_.breathingEffect);
    ExtractJsonBool(content, "pauseInFullscreen", config_.pauseInFullscreen);
    ExtractJsonBool(content, "clickPulse", config_.clickPulse);
    ExtractJsonBool(content, "physicsMotionBlur", config_.physicsMotionBlur);
    ExtractJsonBool(content, "shakeToLocate", config_.shakeToLocate);
    ExtractJsonBool(content, "cpuRendering", config_.cpuRendering);
    ExtractJsonBool(content, "gpuAcceleration", config_.gpuAcceleration);
    ExtractJsonBool(content, "excludeFromCapture", config_.excludeFromCapture);
    ExtractJsonBool(content, "hardwareCursorMode", config_.hardwareCursorMode);
    ExtractJsonBool(content, "autoHardwareCursorInRemote", config_.autoHardwareCursorInRemote);
    ExtractJsonFloat(content, "remoteCursorScale", config_.remoteCursorScale);
    ExtractJsonBool(content, "enableHotkeys", config_.enableHotkeys);
    ExtractJsonString(content, "toggleHotkey", config_.toggleHotkey);
    ExtractJsonString(content, "settingsHotkey", config_.settingsHotkey);
    ExtractJsonBool(content, "hideTrayIcon", config_.hideTrayIcon);
    ExtractJsonFloat(content, "glowStrength", config_.glowStrength);
    ExtractJsonFloat(content, "glowWidth", config_.glowWidth);
    ExtractJsonBool(content, "sparkParticles", config_.sparkParticles);
    ExtractJsonFloat(content, "autoHideDelaySec", config_.autoHideDelaySec);
    ExtractJsonInt(content, "maxTrailNodes", config_.maxTrailNodes);
    ExtractJsonStringArray(content, "disabledProcesses", config_.disabledProcesses);

    ExtractJsonString(content, "customSkinPath", config_.customSkinPath);
    ExtractJsonFloat(content, "customSkinOffsetX", config_.customSkinOffsetX);
    ExtractJsonFloat(content, "customSkinOffsetY", config_.customSkinOffsetY);
    const bool hasCustomColor = ExtractJsonString(content, "customColor", config_.customColorHex);
    const bool hasCustomAccent = ExtractJsonString(content, "customAccent", config_.customAccentHex);
    if (!ExtractJsonString(content, "customGlowColor2", config_.customGlowColor2Hex)) {
        config_.customGlowColor2Hex.clear();
    }
    const bool hasCustomTrail = ExtractJsonString(content, "customTrailColor", config_.customTrailHex);
    if (config_.preset != ThemePreset::Custom && (!hasCustomColor || !hasCustomAccent || !hasCustomTrail || config_.customTrailHex.empty())) {
        const AppConfig tpl = MakePresetTemplate(config_.preset);
        if (!hasCustomColor) config_.customColorHex = tpl.customColorHex;
        if (!hasCustomAccent) config_.customAccentHex = tpl.customAccentHex;
        if (!hasCustomTrail || config_.customTrailHex.empty()) config_.customTrailHex = tpl.customTrailHex;
    }

    // Always-on core fusion & directional recovery behaviors (options removed from UI per v1.5)
    config_.hideSystemArrow = true;
    config_.directionalRecovery = true;

    ClampConfig(config_);
    TouchWriteTime();
    return true;
}

void ConfigManager::ClampConfig(AppConfig& cfg) {
    if (!cfg.gpuAcceleration) cfg.cpuRendering = true;
    cfg.arrowSize        = std::clamp(cfg.arrowSize, 12.0f, 56.0f);
    cfg.trailWidth       = std::clamp(cfg.trailWidth, 3.0f, 32.0f);
    cfg.trailDurationMs  = std::clamp(cfg.trailDurationMs, 60.0f, 600.0f);
    cfg.trailOpacity     = std::clamp(cfg.trailOpacity, 0.05f, 1.0f);
    cfg.arrowOpacity     = std::clamp(cfg.arrowOpacity, 0.2f, 1.0f);
    cfg.morphStartSpeed  = std::clamp(cfg.morphStartSpeed, 40.0f, 1200.0f);
    cfg.morphFullSpeed   = std::clamp(cfg.morphFullSpeed, cfg.morphStartSpeed + 120.0f, 4000.0f);
    cfg.morphInMs        = std::clamp(cfg.morphInMs, 15.0f, 300.0f);
    cfg.morphOutMs       = std::clamp(cfg.morphOutMs, 30.0f, 500.0f);
    cfg.glowStrength     = std::clamp(cfg.glowStrength, 0.0f, 1.0f);
    cfg.glowWidth        = std::clamp(cfg.glowWidth, 0.30f, 3.00f);
    cfg.autoHideDelaySec = std::clamp(cfg.autoHideDelaySec, 0.0f, 300.0f);
    cfg.maxTrailNodes    = std::clamp(cfg.maxTrailNodes, 12, 128);
    cfg.remoteCursorScale = std::clamp(cfg.remoteCursorScale, 0.20f, 2.50f);
    cfg.customSkinOffsetX = std::clamp(cfg.customSkinOffsetX, -60.0f, 60.0f);
    cfg.customSkinOffsetY = std::clamp(cfg.customSkinOffsetY, -60.0f, 60.0f);
    cfg.hideSystemArrow = true;
    cfg.directionalRecovery = true;
}

bool ConfigManager::ParseHotkeySpec(const std::string& spec, UINT& outMods, UINT& outVk) {
    outMods = 0;
    outVk = 0;
    std::string trimmed = Trim(spec);
    if (trimmed.empty()) return false;
    std::string low = ToLower(trimmed);
    if (low == "none" || low == "off" || low == "disabled") return false;

    std::stringstream ss(trimmed);
    std::string tok;
    while (std::getline(ss, tok, '+')) {
        std::string t = ToLower(Trim(tok));
        if (t.empty()) continue;
        if (t == "ctrl" || t == "control") {
            outMods |= MOD_CONTROL;
        } else if (t == "alt") {
            outMods |= MOD_ALT;
        } else if (t == "shift") {
            outMods |= MOD_SHIFT;
        } else if (t == "win" || t == "meta" || t == "super") {
            outMods |= MOD_WIN;
        } else if (t.size() == 1 && ((t[0] >= 'a' && t[0] <= 'z') || (t[0] >= '0' && t[0] <= '9'))) {
            outVk = static_cast<UINT>(std::toupper(static_cast<unsigned char>(t[0])));
        } else if (t.size() >= 2 && t[0] == 'f') {
            try {
                int fnum = std::stoi(t.substr(1));
                if (fnum >= 1 && fnum <= 24) {
                    outVk = static_cast<UINT>(VK_F1 + (fnum - 1));
                }
            } catch (...) {}
        }
    }
    if (outVk == 0) return false;
    outMods |= MOD_NOREPEAT;
    return true;
}

COLORREF ConfigManager::ParseHexToColorRef(const std::string& hex, COLORREF fallback) {
    float r = 0, g = 0, b = 0;
    if (!ParseHexRGB(hex, r, g, b)) return fallback;
    BYTE rb = static_cast<BYTE>(std::clamp(std::lround(r * 255.0f), 0L, 255L));
    BYTE gb = static_cast<BYTE>(std::clamp(std::lround(g * 255.0f), 0L, 255L));
    BYTE bb = static_cast<BYTE>(std::clamp(std::lround(b * 255.0f), 0L, 255L));
    return RGB(rb, gb, bb);
}

std::string ConfigManager::ColorRefToHex(COLORREF color) {
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "#%02X%02X%02X",
                  static_cast<unsigned>(GetRValue(color)),
                  static_cast<unsigned>(GetGValue(color)),
                  static_cast<unsigned>(GetBValue(color)));
    return std::string(buf);
}

bool ConfigManager::Save() const {
    auto writeAtomic = [&](const std::wstring& dstPath) -> bool {
        const std::wstring tmpPath = dstPath + L".tmp." + std::to_wstring(GetCurrentProcessId());
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        ofs << std::fixed << std::setprecision(2);
        ofs << "{\n";
        ofs << "  \"language\": \"" << config_.language << "\",\n";
        ofs << "  \"preset\": \"" << PresetKeyName(config_.preset) << "\",\n";
        ofs << "  \"cursorStyle\": \"" << CursorStyleKeyName(config_.cursorStyle) << "\",\n";
        ofs << "  \"trailStyle\": \"" << TrailStyleKeyName(config_.trailStyle) << "\",\n";
        ofs << "  \"morphAnimation\": \"" << MorphAnimStyleKeyName(config_.morphAnimation) << "\",\n";
        ofs << "  \"arrowSize\": " << config_.arrowSize << ",\n";
        ofs << "  \"trailWidth\": " << config_.trailWidth << ",\n";
        ofs << "  \"trailDurationMs\": " << config_.trailDurationMs << ",\n";
        ofs << "  \"trailOpacity\": " << config_.trailOpacity << ",\n";
        ofs << "  \"speedColors\": " << (config_.speedColors ? "true" : "false") << ",\n";
        ofs << "  \"arrowOpacity\": " << config_.arrowOpacity << ",\n";
        ofs << "  \"morphStartSpeed\": " << config_.morphStartSpeed << ",\n";
        ofs << "  \"morphFullSpeed\": " << config_.morphFullSpeed << ",\n";
        ofs << "  \"slashEffect\": " << (config_.slashEffect ? "true" : "false") << ",\n";
        ofs << "  \"morphInMs\": " << config_.morphInMs << ",\n";
        ofs << "  \"morphOutMs\": " << config_.morphOutMs << ",\n";
        ofs << "  \"enableTrail\": " << (config_.enableTrail ? "true" : "false") << ",\n";
        ofs << "  \"enableMorph\": " << (config_.enableMorph ? "true" : "false") << ",\n";
        ofs << "  \"realInvertCursor\": " << (config_.realInvertCursor ? "true" : "false") << ",\n";
        ofs << "  \"breathingEffect\": " << (config_.breathingEffect ? "true" : "false") << ",\n";
        ofs << "  \"pauseInFullscreen\": " << (config_.pauseInFullscreen ? "true" : "false") << ",\n";
        ofs << "  \"clickPulse\": " << (config_.clickPulse ? "true" : "false") << ",\n";
        ofs << "  \"physicsMotionBlur\": " << (config_.physicsMotionBlur ? "true" : "false") << ",\n";
        ofs << "  \"shakeToLocate\": " << (config_.shakeToLocate ? "true" : "false") << ",\n";
        ofs << "  \"cpuRendering\": " << (config_.cpuRendering ? "true" : "false") << ",\n";
        ofs << "  \"gpuAcceleration\": " << (config_.gpuAcceleration ? "true" : "false") << ",\n";
        ofs << "  \"excludeFromCapture\": " << (config_.excludeFromCapture ? "true" : "false") << ",\n";
        ofs << "  \"hardwareCursorMode\": " << (config_.hardwareCursorMode ? "true" : "false") << ",\n";
        ofs << "  \"autoHardwareCursorInRemote\": " << (config_.autoHardwareCursorInRemote ? "true" : "false") << ",\n";
        ofs << "  \"remoteCursorScale\": " << config_.remoteCursorScale << ",\n";
        ofs << "  \"enableHotkeys\": " << (config_.enableHotkeys ? "true" : "false") << ",\n";
        ofs << "  \"toggleHotkey\": \"" << config_.toggleHotkey << "\",\n";
        ofs << "  \"settingsHotkey\": \"" << config_.settingsHotkey << "\",\n";
        ofs << "  \"hideTrayIcon\": " << (config_.hideTrayIcon ? "true" : "false") << ",\n";
        ofs << "  \"glowStrength\": " << config_.glowStrength << ",\n";
        ofs << "  \"glowWidth\": " << config_.glowWidth << ",\n";
        ofs << "  \"sparkParticles\": " << (config_.sparkParticles ? "true" : "false") << ",\n";
        ofs << "  \"autoHideDelaySec\": " << config_.autoHideDelaySec << ",\n";
        ofs << "  \"maxTrailNodes\": " << config_.maxTrailNodes << ",\n";
        ofs << "  \"disabledProcesses\": [";
        for (size_t i = 0; i < config_.disabledProcesses.size(); ++i) {
            if (i > 0) ofs << ", ";
            ofs << "\"" << config_.disabledProcesses[i] << "\"";
        }
        ofs << "],\n";
        ofs << "  \"customColor\": \"" << EscapeJsonString(config_.customColorHex) << "\",\n";
        ofs << "  \"customAccent\": \"" << EscapeJsonString(config_.customAccentHex) << "\",\n";
        ofs << "  \"customGlowColor2\": \"" << EscapeJsonString(config_.customGlowColor2Hex) << "\",\n";
        ofs << "  \"customTrailColor\": \"" << EscapeJsonString(config_.customTrailHex) << "\",\n";
        ofs << "  \"customSkinPath\": \"" << EscapeJsonString(config_.customSkinPath) << "\",\n";
        ofs << "  \"customSkinOffsetX\": " << config_.customSkinOffsetX << ",\n";
        ofs << "  \"customSkinOffsetY\": " << config_.customSkinOffsetY << "\n";
        ofs << "}\n";
        ofs.flush();
        const bool good = ofs.good();
        ofs.close();
        if (!good) {
            DeleteFileW(tmpPath.c_str());
            return false;
        }
        if (!MoveFileExW(tmpPath.c_str(), dstPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(tmpPath.c_str());
            return false;
        }
        return true;
    };

    if (writeAtomic(path_)) {
        return true;
    }
    const std::wstring appDataDir = GetAppDataDirectory();
    if (!appDataDir.empty()) {
        const std::wstring fallbackPath = appDataDir + L"\\config.json";
        if (fallbackPath != path_ && writeAtomic(fallbackPath)) {
            path_ = fallbackPath;
            return true;
        }
    }
    return false;
}

bool ConfigManager::PollHotReload() {
    FILETIME ft{};
    if (!GetFileLastWriteTime(path_, ft)) return false;
    if (!hasWriteTime_ || CompareFileTime(&ft, &lastWriteTime_) != 0) {
        if (Load()) {
            lastWriteTime_ = ft;
            hasWriteTime_ = true;
            return true;
        }
    }
    return false;
}

void ConfigManager::SetPreset(ThemePreset preset) {
    config_.ApplyPreset(preset);
    ClampConfig(config_);
    Save();
    TouchWriteTime();
}

void ConfigManager::SetCursorStyle(CursorStyle style) {
    config_.cursorStyle = style;
    config_.SyncPresetFromValues();
    Save();
    TouchWriteTime();
}

void ConfigManager::SetTrailStyle(TrailStyle style) {
    config_.trailStyle = style;
    config_.SyncPresetFromValues();
    Save();
    TouchWriteTime();
}

void ConfigManager::SetMorphAnimation(MorphAnimStyle style) {
    config_.morphAnimation = style;
    config_.SyncPresetFromValues();
    Save();
    TouchWriteTime();
}

void ConfigManager::SetAutoHideDelaySec(float sec) {
    config_.autoHideDelaySec = std::clamp(sec, 0.0f, 300.0f);
    Save();
    TouchWriteTime();
}

void ConfigManager::UpdateConfig(const AppConfig& cfg, bool saveToDisk) {
    config_ = cfg;
    ClampConfig(config_);
    if (saveToDisk) {
        Save();
        TouchWriteTime();
    }
}

void ConfigManager::ResetToDefaults() {
    auto lang = config_.language;
    config_ = AppConfig{};
    config_.language = std::move(lang);
    ClampConfig(config_);
    Save();
    TouchWriteTime();
}

} // namespace fc
