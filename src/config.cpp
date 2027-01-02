#include "localization.h"
#include "config.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <unordered_set>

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
    for (unsigned char uc : raw) {
        char c = static_cast<char>(uc);
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\b') out += "\\b";
        else if (c == '\f') out += "\\f";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (uc < 0x20) {
            char buf[8]{};
            std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(uc));
            out += buf;
        } else {
            out.push_back(c);
        }
    }
    return out;
}

void AppendUtf8CodePoint(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

// Strict RFC-8259 JSON DOM for safe atomic config parsing & unknown-field preservation.
struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool b = false;
    double num = 0.0;
    std::string str;
    std::vector<JsonValue> arr;
    std::vector<std::pair<std::string, JsonValue>> obj;
    std::string rawLiteral;

    const JsonValue* Find(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        for (const auto& [k, v] : obj) {
            if (k == key) return &v;
        }
        return nullptr;
    }
};

class StrictJsonParser {
public:
    explicit StrictJsonParser(const std::string& src) : s_(src) {
        // Strip optional UTF-8 BOM written by Windows editors (e.g. Notepad)
        if (s_.size() >= 3 &&
            static_cast<unsigned char>(s_[0]) == 0xEF &&
            static_cast<unsigned char>(s_[1]) == 0xBB &&
            static_cast<unsigned char>(s_[2]) == 0xBF) {
            pos_ = 3;
        }
    }

    bool ParseRootObject(JsonValue& out) {
        SkipWs();
        if (!ParseValue(out, 0) || out.type != JsonValue::Type::Object) return false;
        SkipWs();
        return pos_ == s_.size();
    }

private:
    static constexpr int kMaxDepth = 48;

    void SkipWs() {
        while (pos_ < s_.size()) {
            unsigned char c = static_cast<unsigned char>(s_[pos_]);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos_;
            else break;
        }
    }

    bool ParseHex4(uint32_t& out) {
        if (pos_ + 4 > s_.size()) return false;
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            int h = HexVal(s_[pos_++]);
            if (h < 0) return false;
            v = (v << 4) | static_cast<uint32_t>(h);
        }
        out = v;
        return true;
    }

    bool ParseString(std::string& out) {
        if (pos_ >= s_.size() || s_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < s_.size()) {
            unsigned char uc = static_cast<unsigned char>(s_[pos_++]);
            if (uc == '"') return true;
            if (uc < 0x20) return false; // Unescaped control character
            if (uc == '\\') {
                if (pos_ >= s_.size()) return false;
                char esc = s_[pos_++];
                switch (esc) {
                case '"':  out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/'); break;
                case 'b':  out.push_back('\b'); break;
                case 'f':  out.push_back('\f'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!ParseHex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (pos_ + 2 > s_.size() || s_[pos_] != '\\' || s_[pos_ + 1] != 'u') return false;
                        pos_ += 2;
                        uint32_t low = 0;
                        if (!ParseHex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
                        cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return false;
                    }
                    AppendUtf8CodePoint(out, cp);
                    break;
                }
                default:
                    return false;
                }
            } else {
                out.push_back(static_cast<char>(uc));
            }
        }
        return false; // Unterminated string
    }

    bool ParseNumber(double& out) {
        size_t start = pos_;
        if (pos_ < s_.size() && s_[pos_] == '-') ++pos_;
        if (pos_ >= s_.size()) return false;
        if (s_[pos_] == '0') {
            ++pos_;
        } else if (s_[pos_] >= '1' && s_[pos_] <= '9') {
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        } else {
            return false;
        }
        if (pos_ < s_.size() && s_[pos_] == '.') {
            ++pos_;
            if (pos_ >= s_.size() || s_[pos_] < '0' || s_[pos_] > '9') return false;
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
            if (pos_ >= s_.size() || s_[pos_] < '0' || s_[pos_] > '9') return false;
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        }
        try {
            double v = std::stod(s_.substr(start, pos_ - start));
            if (!std::isfinite(v)) return false;
            out = v;
            return true;
        } catch (...) {
            return false;
        }
    }

    bool ParseValue(JsonValue& out, int depth) {
        if (depth > kMaxDepth) return false;
        SkipWs();
        if (pos_ >= s_.size()) return false;
        const size_t valStart = pos_;
        char c = s_[pos_];
        if (c == '"') {
            out.type = JsonValue::Type::String;
            if (!ParseString(out.str)) return false;
        } else if (c == '{') {
            out.type = JsonValue::Type::Object;
            ++pos_;
            SkipWs();
            if (pos_ < s_.size() && s_[pos_] == '}') {
                ++pos_;
            } else {
                while (true) {
                    SkipWs();
                    std::string key;
                    if (!ParseString(key)) return false;
                    SkipWs();
                    if (pos_ >= s_.size() || s_[pos_] != ':') return false;
                    ++pos_;
                    JsonValue val{};
                    if (!ParseValue(val, depth + 1)) return false;
                    // Last key wins if duplicated in hand-edited JSON
                    bool replaced = false;
                    for (auto& kv : out.obj) {
                        if (kv.first == key) {
                            kv.second = std::move(val);
                            replaced = true;
                            break;
                        }
                    }
                    if (!replaced) {
                        out.obj.emplace_back(std::move(key), std::move(val));
                    }
                    SkipWs();
                    if (pos_ >= s_.size()) return false;
                    if (s_[pos_] == ',') {
                        ++pos_;
                        continue;
                    }
                    if (s_[pos_] == '}') {
                        ++pos_;
                        break;
                    }
                    return false;
                }
            }
        } else if (c == '[') {
            out.type = JsonValue::Type::Array;
            ++pos_;
            SkipWs();
            if (pos_ < s_.size() && s_[pos_] == ']') {
                ++pos_;
            } else {
                while (true) {
                    JsonValue elem{};
                    if (!ParseValue(elem, depth + 1)) return false;
                    out.arr.push_back(std::move(elem));
                    SkipWs();
                    if (pos_ >= s_.size()) return false;
                    if (s_[pos_] == ',') {
                        ++pos_;
                        continue;
                    }
                    if (s_[pos_] == ']') {
                        ++pos_;
                        break;
                    }
                    return false;
                }
            }
        } else if (s_.compare(pos_, 4, "true") == 0) {
            out.type = JsonValue::Type::Bool;
            out.b = true;
            pos_ += 4;
        } else if (s_.compare(pos_, 5, "false") == 0) {
            out.type = JsonValue::Type::Bool;
            out.b = false;
            pos_ += 5;
        } else if (s_.compare(pos_, 4, "null") == 0) {
            out.type = JsonValue::Type::Null;
            pos_ += 4;
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            out.type = JsonValue::Type::Number;
            if (!ParseNumber(out.num)) return false;
        } else {
            return false;
        }
        out.rawLiteral = s_.substr(valStart, pos_ - valStart);
        return true;
    }

    const std::string& s_;
    size_t pos_ = 0;
};

bool GetJsonString(const JsonValue& obj, const std::string& key, std::string& out) {
    const JsonValue* v = obj.Find(key);
    if (!v || v->type != JsonValue::Type::String) return false;
    out = v->str;
    return true;
}

bool GetJsonBool(const JsonValue& obj, const std::string& key, bool& out) {
    const JsonValue* v = obj.Find(key);
    if (!v || v->type != JsonValue::Type::Bool) return false;
    out = v->b;
    return true;
}

bool GetJsonFloat(const JsonValue& obj, const std::string& key, float& out) {
    const JsonValue* v = obj.Find(key);
    if (!v || v->type != JsonValue::Type::Number || !std::isfinite(v->num)) return false;
    out = static_cast<float>(v->num);
    return true;
}

bool GetJsonInt(const JsonValue& obj, const std::string& key, int& out) {
    const JsonValue* v = obj.Find(key);
    if (!v || v->type != JsonValue::Type::Number || !std::isfinite(v->num)) return false;
    out = static_cast<int>(std::lround(v->num));
    return true;
}

bool GetJsonStringArray(const JsonValue& obj, const std::string& key, std::vector<std::string>& out) {
    const JsonValue* v = obj.Find(key);
    if (!v || v->type != JsonValue::Type::Array) return false;
    out.clear();
    for (const auto& elem : v->arr) {
        if (elem.type == JsonValue::Type::String) {
            std::string item = Trim(elem.str);
            if (!item.empty()) out.push_back(std::move(item));
        }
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

struct SpecialKeyEntry {
    UINT vk;
    const char* name;
    const char* lower;
    const char* alias;
};

constexpr SpecialKeyEntry kSpecialKeys[] = {
    { VK_SPACE,  "Space",    "space",    nullptr },
    { VK_INSERT, "Insert",   "insert",   "ins" },
    { VK_DELETE, "Delete",   "delete",   "del" },
    { VK_HOME,   "Home",     "home",     nullptr },
    { VK_END,    "End",      "end",      nullptr },
    { VK_PRIOR,  "PageUp",   "pageup",   "pgup" },
    { VK_NEXT,   "PageDown", "pagedown", "pgdn" },
    { VK_UP,     "Up",       "up",       nullptr },
    { VK_DOWN,   "Down",     "down",     nullptr },
    { VK_LEFT,   "Left",     "left",     nullptr },
    { VK_RIGHT,  "Right",    "right",    nullptr },
    { VK_OEM_3,  "`",        "`",        "tilde" }
};

// Strict enum parsing: returns false for any string the config format never wrote, so Load() can
// ignore an unknown key instead of silently substituting a different enum member.
bool TryParseInvertModeKey(const std::string& raw, InvertMode& out) {
    std::string k = ToLower(Trim(raw));
    if (k == "off" || k == "false" || k == "none") { out = InvertMode::Off; return true; }
    if (k == "bw" || k == "monochrome" || k == "blackwhite" || k == "mono") { out = InvertMode::BW; return true; }
    if (k == "color" || k == "rgb" || k == "full" || k == "on" || k == "true") { out = InvertMode::Color; return true; }
    return false;
}

const char* InvertModeKeyName(InvertMode m) {
    switch (m) {
    case InvertMode::Color: return "color";
    case InvertMode::BW:    return "bw";
    default:                return "off";
    }
}

// Exact stored-hex comparison used for preset/profile identity: requires a 6- or 8-digit hex
// literal (no 3-digit shorthand) and compares every 8-bit channel, including alpha. A 6-digit
// colour is opaque (alpha 0xFF); "#47A3FA00" therefore differs from "#47A3FA".
bool ParseHexRGBAExact(const std::string& raw, int& r, int& g, int& b, int& a) {
    std::string s = Trim(raw);
    if (!s.empty() && s[0] == '#') s.erase(s.begin());
    if (s.size() != 6 && s.size() != 8) return false;
    int d[8];
    for (size_t i = 0; i < s.size(); ++i) {
        d[i] = HexVal(s[i]);
        if (d[i] < 0) return false;
    }
    r = (d[0] << 4) | d[1];
    g = (d[2] << 4) | d[3];
    b = (d[4] << 4) | d[5];
    a = (s.size() == 8) ? ((d[6] << 4) | d[7]) : 0xFF;
    return true;
}

bool SameHex(const std::string& a, const std::string& b) {
    int ar = 0, ag = 0, ab = 0, aa = 0, br = 0, bg = 0, bb = 0, ba = 0;
    if (!ParseHexRGBAExact(a, ar, ag, ab, aa) || !ParseHexRGBAExact(b, br, bg, bb, ba)) {
        return ToLower(Trim(a)) == ToLower(Trim(b));
    }
    return ar == br && ag == bg && ab == bb && aa == ba;
}

// Allow floating point round-off, but distinguish even a single slider step.
bool NearF(float a, float b) {
    return std::abs(a - b) <= 1e-4f;
}

// Single source of truth for all built-in preset visual & motion parameters.
// Every built-in preset's HEX colors match ResolveTheme() 1:1 so editing any non-color
// field never shifts the rendered pointer/glow/trail colors.
AppConfig MakePresetTemplate(ThemePreset p) {
    AppConfig t{};
    t.preset = p;
    t.basePreset = (p == ThemePreset::Custom) ? ThemePreset::Invert : p;
    t.enableTrail = true;
    t.enableMorph = true;
    t.breathingEffect = false;
    t.shakeToLocate = false;
    t.shakeMaxScale = 2.6f;
    t.arrowOpacity = 0.94f;
    t.glowWidth = 1.0f;
    t.shadowOpacity = 0.30f;
    t.shadowBlur = 1.0f;
    t.clickPulseStrength = 1.0f;
    t.morphFullSpeed = 1050.0f;
    t.customGlowColor2Hex = "";
    t.customShadowHex = "";
    t.customClickColorHex = "";
    switch (p) {
    case ThemePreset::Mist:
        t.cursorStyle       = CursorStyle::Skydive;
        t.trailStyle        = TrailStyle::Comet;
        t.morphAnimation    = MorphAnimStyle::Grow;
        t.realInvertCursor  = false;
        t.speedColors       = false;
        t.slashEffect       = false;
        t.sparkParticles    = false;
        t.physicsMotionBlur = false;
        t.clickPulse        = true;
        t.arrowSize         = 22.0f;
        t.trailWidth        = 10.5f;
        t.trailDurationMs   = 175.0f;
        t.trailOpacity      = 0.42f;
        t.glowStrength      = 0.16f;
        t.morphStartSpeed   = 240.0f;
        t.morphFullSpeed    = 1050.0f;
        t.morphInMs         = 75.0f;
        t.morphOutMs        = 135.0f;
        t.maxTrailNodes     = 48;
        t.customColorHex    = "#E3E8F2";
        t.customAccentHex   = "#333B4D";
        t.customTrailHex    = "#A8B2C2";
        break;

    case ThemePreset::Skydive:
        t.cursorStyle       = CursorStyle::Skydive;
        t.trailStyle        = TrailStyle::Comet;
        t.morphAnimation    = MorphAnimStyle::Grow;
        t.realInvertCursor  = false;
        t.speedColors       = true;
        t.slashEffect       = true;
        t.sparkParticles    = true;
        t.physicsMotionBlur = false;
        t.clickPulse        = true;
        t.arrowSize         = 22.0f;
        t.trailWidth        = 11.0f;
        t.trailDurationMs   = 185.0f;
        t.trailOpacity      = 0.48f;
        t.glowStrength      = 0.42f;
        t.morphStartSpeed   = 220.0f;
        t.morphFullSpeed    = 1050.0f;
        t.morphInMs         = 70.0f;
        t.morphOutMs        = 135.0f;
        t.maxTrailNodes     = 64;
        t.customColorHex    = "#F2FAFF";
        t.customAccentHex   = "#47A3FA";
        t.customTrailHex    = "#B8E3FF";
        break;

    case ThemePreset::Pure:
        t.cursorStyle       = CursorStyle::PaperPlane;
        t.trailStyle        = TrailStyle::Fluid;
        t.morphAnimation    = MorphAnimStyle::Spin;
        t.realInvertCursor  = false;
        t.speedColors       = true;
        t.slashEffect       = true;
        t.sparkParticles    = true;
        t.physicsMotionBlur = false;
        t.clickPulse        = true;
        t.arrowSize         = 24.0f;
        t.trailWidth        = 13.0f;
        t.trailDurationMs   = 210.0f;
        t.trailOpacity      = 0.56f;
        t.glowStrength      = 0.50f;
        t.morphStartSpeed   = 200.0f;
        t.morphFullSpeed    = 1050.0f;
        t.morphInMs         = 65.0f;
        t.morphOutMs        = 145.0f;
        t.maxTrailNodes     = 80;
        t.customColorHex    = "#F5F3FF";
        t.customAccentHex   = "#7D5CFF";
        t.customTrailHex    = "#66E8FA";
        break;

    case ThemePreset::Obsidian:
        t.cursorStyle       = CursorStyle::Classic;
        t.trailStyle        = TrailStyle::Minimal;
        t.morphAnimation    = MorphAnimStyle::Grow;
        t.realInvertCursor  = false;
        t.speedColors       = false;
        t.slashEffect       = false;
        t.sparkParticles    = false;
        t.physicsMotionBlur = false;
        t.clickPulse        = true;
        t.arrowSize         = 22.0f;
        t.trailWidth        = 8.0f;
        t.trailDurationMs   = 145.0f;
        t.trailOpacity      = 0.46f;
        t.glowStrength      = 0.14f;
        t.morphStartSpeed   = 260.0f;
        t.morphFullSpeed    = 1050.0f;
        t.morphInMs         = 70.0f;
        t.morphOutMs        = 125.0f;
        t.maxTrailNodes     = 48;
        t.customColorHex    = "#1F212B";
        t.customAccentHex   = "#FCFCFF";
        t.customTrailHex    = "#3D4557";
        break;

    case ThemePreset::Invert:
        t.cursorStyle       = CursorStyle::Skydive;
        t.trailStyle        = TrailStyle::Minimal;
        t.morphAnimation    = MorphAnimStyle::Spin;
        t.realInvertCursor  = true;
        t.speedColors       = false;
        t.slashEffect       = false;
        t.sparkParticles    = false;
        t.physicsMotionBlur = false;
        t.clickPulse        = true;
        t.arrowSize         = 22.0f;
        t.trailWidth        = 16.0f;
        t.trailDurationMs   = 145.0f;
        t.trailOpacity      = 0.46f;
        t.glowStrength      = 0.14f;
        t.morphStartSpeed   = 260.0f;
        t.morphFullSpeed    = 1050.0f;
        t.morphInMs         = 70.0f;
        t.morphOutMs        = 125.0f;
        t.maxTrailNodes     = 48;
        t.customColorHex    = "#2E3645";
        t.customAccentHex   = "#FFFFFF";
        t.customTrailHex    = "#EBF2FF";
        break;

    case ThemePreset::Custom:
        break;
    }
    t.invertMode = t.realInvertCursor ? InvertMode::Color : InvertMode::Off;
    t.rainbowCursor = false;
    return t;
}

// Pre-v2.6 configs carry no "basePreset" and still store the built-in colours of their own version
// (Mist accent "#4B5568", Pure "#7C5CFF"/"#67E8F9", Obsidian and Invert "#1E222B"/"#FFFFFF"/
// "#3D4454"). ResolveTheme() has always rendered the current template, so upgrading without this
// migration leaves the values one hex away from the template: DetectMatchingPreset() reports Custom
// and the tray label degrades to "<preset> · Edited" while the colours visibly jump.
// Only an exact match with the old default is rewritten, so a colour the user picked is never lost.
struct LegacyPresetHexes {
    ThemePreset preset;
    const char* color;
    const char* accent;
    const char* trail;
};

bool MigrateLegacyPresetHexes(ThemePreset identity, std::string& color, std::string& accent,
                              std::string& trail) {
    static constexpr LegacyPresetHexes kLegacy[] = {
        {ThemePreset::Mist,     "#E3E8F2", "#4B5568", "#A8B2C2"},
        {ThemePreset::Skydive,  "#F2FAFF", "#47A3FA", "#B8E3FF"},
        {ThemePreset::Pure,     "#F5F3FF", "#7C5CFF", "#67E8F9"},
        {ThemePreset::Obsidian, "#1E222B", "#FFFFFF", "#3D4454"},
        {ThemePreset::Invert,   "#1E222B", "#FFFFFF", "#3D4454"},
    };
    if (identity == ThemePreset::Custom) return false;
    const AppConfig current = MakePresetTemplate(identity);
    for (const auto& legacy : kLegacy) {
        if (legacy.preset != identity) continue;
        bool changed = false;
        auto migrate = [&](std::string& value, const char* oldHex, const std::string& newHex) {
            if (SameHex(value, newHex) || !SameHex(value, oldHex)) return;
            value = newHex;
            changed = true;
        };
        migrate(color, legacy.color, current.customColorHex);
        migrate(accent, legacy.accent, current.customAccentHex);
        migrate(trail, legacy.trail, current.customTrailHex);
        return changed;
    }
    return false;
}

// Both built-ins and personal profiles carry the same visual and motion settings.
// A built-in look must not forget an imported skin or the user's hotspot.
template <class Target, class Source>
void CopyAppearance(Target& dst, const Source& src, bool includeSkin) {
    dst.basePreset = src.basePreset;
    dst.cursorStyle = src.cursorStyle;
    dst.trailStyle = src.trailStyle;
    dst.morphAnimation = src.morphAnimation;
    dst.enableTrail = src.enableTrail;
    dst.enableMorph = src.enableMorph;
    dst.invertMode = src.invertMode;
    dst.realInvertCursor = src.invertMode != InvertMode::Off;
    dst.rainbowCursor = src.rainbowCursor && !dst.realInvertCursor;
    dst.breathingEffect = src.breathingEffect;
    dst.speedColors = src.speedColors;
    dst.slashEffect = src.slashEffect;
    dst.sparkParticles = src.sparkParticles;
    dst.physicsMotionBlur = src.physicsMotionBlur;
    dst.clickPulse = src.clickPulse;
    dst.clickPulseStrength = src.clickPulseStrength;
    dst.shakeToLocate = src.shakeToLocate;
    dst.shakeMaxScale = src.shakeMaxScale;
    dst.arrowSize = src.arrowSize;
    dst.arrowOpacity = src.arrowOpacity;
    dst.glowStrength = src.glowStrength;
    dst.glowWidth = src.glowWidth;
    dst.shadowOpacity = src.shadowOpacity;
    dst.shadowBlur = src.shadowBlur;
    dst.trailWidth = src.trailWidth;
    dst.trailDurationMs = src.trailDurationMs;
    dst.trailOpacity = src.trailOpacity;
    dst.morphStartSpeed = src.morphStartSpeed;
    dst.morphFullSpeed = src.morphFullSpeed;
    dst.morphInMs = src.morphInMs;
    dst.morphOutMs = src.morphOutMs;
    dst.maxTrailNodes = src.maxTrailNodes;
    dst.customColorHex = src.customColorHex;
    dst.customAccentHex = src.customAccentHex;
    dst.customGlowColor2Hex = src.customGlowColor2Hex;
    dst.customTrailHex = src.customTrailHex;
    dst.customShadowHex = src.customShadowHex;
    dst.customClickColorHex = src.customClickColorHex;
    if (!includeSkin) return;
    dst.customSkinPath = src.customSkinPath;
    dst.customSkinOffsetX = src.customSkinOffsetX;
    dst.customSkinOffsetY = src.customSkinOffsetY;
}

// Preset identity is the visual style only. Behaviour toggles (enableTrail, enableMorph,
// breathingEffect, physicsMotionBlur, clickPulse, shakeToLocate) are deliberately NOT compared:
// turning the trail / morph / click feedback off must not stop the current look from being
// recognised as the built-in preset (or the saved user preset) it still looks like.
bool MatchesPresetTemplate(const AppConfig& cfg, ThemePreset p) {
    const AppConfig ref = MakePresetTemplate(p);
    return cfg.cursorStyle == ref.cursorStyle &&
           cfg.trailStyle == ref.trailStyle &&
           cfg.morphAnimation == ref.morphAnimation &&
           cfg.realInvertCursor == ref.realInvertCursor &&
           cfg.invertMode == ref.invertMode &&
           cfg.rainbowCursor == ref.rainbowCursor &&
           cfg.speedColors == ref.speedColors &&
           cfg.slashEffect == ref.slashEffect &&
           cfg.sparkParticles == ref.sparkParticles &&
           NearF(cfg.shakeMaxScale, ref.shakeMaxScale) &&
           NearF(cfg.clickPulseStrength, ref.clickPulseStrength) &&
           NearF(cfg.arrowSize, ref.arrowSize) &&
           NearF(cfg.arrowOpacity, ref.arrowOpacity) &&
           NearF(cfg.glowStrength, ref.glowStrength) &&
           NearF(cfg.glowWidth, ref.glowWidth) &&
           NearF(cfg.shadowOpacity, ref.shadowOpacity) &&
           NearF(cfg.shadowBlur, ref.shadowBlur) &&
           NearF(cfg.trailWidth, ref.trailWidth) &&
           NearF(cfg.trailDurationMs, ref.trailDurationMs) &&
           NearF(cfg.trailOpacity, ref.trailOpacity) &&
           NearF(cfg.morphStartSpeed, ref.morphStartSpeed) &&
           NearF(cfg.morphFullSpeed, ref.morphFullSpeed) &&
           NearF(cfg.morphInMs, ref.morphInMs) &&
           NearF(cfg.morphOutMs, ref.morphOutMs) &&
           cfg.maxTrailNodes == ref.maxTrailNodes &&
           SameHex(cfg.customColorHex, ref.customColorHex) &&
           SameHex(cfg.customAccentHex, ref.customAccentHex) &&
           SameHex(cfg.customGlowColor2Hex, ref.customGlowColor2Hex) &&
           SameHex(cfg.customTrailHex, ref.customTrailHex) &&
           SameHex(cfg.customShadowHex, ref.customShadowHex) &&
           SameHex(cfg.customClickColorHex, ref.customClickColorHex);
}

const std::unordered_set<std::string>& KnownTopLevelKeys() {
    static const std::unordered_set<std::string> kKeys = {
        "language", "preset", "basePreset", "cursorStyle", "trailStyle",
        "morphAnimation", "recoveryStyle", "keepArrowOrientation",
        "arrowSize", "trailWidth", "trailDurationMs", "trailOpacity",
        "speedColors", "arrowOpacity", "morphStartSpeed", "morphFullSpeed",
        "slashEffect", "morphInMs", "morphOutMs",
        "enableTrail", "enableMorph", "realInvertCursor", "invertMode",
        "rainbowCursor", "breathingEffect", "pauseInFullscreen", "clickPulse", "clickPulseStrength",
        "physicsMotionBlur", "shakeToLocate", "shakeMaxScale", "cpuRendering", "gpuAcceleration",
        "excludeFromCapture", "hardwareCursorMode", "autoHardwareCursorInRemote",
        "remoteCursorScale", "enableHotkeys", "toggleHotkey", "settingsHotkey",
        "hideTrayIcon", "capsLockIndicator", "capsLockIndicatorPos",
        "glowStrength", "glowWidth", "shadowOpacity", "shadowBlur",
        "sparkParticles", "autoHideDelaySec",
        "maxTrailNodes", "disabledProcesses",
        "autoSaveConfig", "uiTheme",
        "customColor", "customAccent", "customGlowColor2", "customTrailColor", "customShadowColor", "customClickColor",
        "customSkinPath", "customSkinOffsetX", "customSkinOffsetY",
        "savedProfile", "userPresets"
    };
    return kKeys;
}

} // namespace

const wchar_t* PresetDisplayName(ThemePreset preset) {
    switch (preset) {
    case ThemePreset::Mist:     return fc::i18n::Tr(L"Minimal Silver");
    case ThemePreset::Skydive:  return fc::i18n::Tr(L"Ice Blue");
    case ThemePreset::Pure:     return fc::i18n::Tr(L"Neon Fluid");
    case ThemePreset::Obsidian: return fc::i18n::Tr(L"Obsidian");
    case ThemePreset::Invert:   return fc::i18n::Tr(L"Adaptive Invert");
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

namespace {
bool TryParsePresetKey(const std::string& key, ThemePreset& out) {
    std::string k = ToLower(Trim(key));
    if (k == "mist") { out = ThemePreset::Mist; return true; }
    if (k == "skydive") { out = ThemePreset::Skydive; return true; }
    if (k == "obsidian") { out = ThemePreset::Obsidian; return true; }
    if (k == "pure" || k == "fluid" || k == "neon") { out = ThemePreset::Pure; return true; }
    if (k == "invert" || k == "adaptive") { out = ThemePreset::Invert; return true; }
    if (k == "custom") { out = ThemePreset::Custom; return true; }
    return false;
}
} // namespace

ThemePreset ParsePresetKey(const std::string& key) {
    ThemePreset p = ThemePreset::Mist;
    TryParsePresetKey(key, p);
    return p;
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

namespace {
bool TryParseCursorStyleKey(const std::string& key, CursorStyle& out) {
    std::string k = ToLower(Trim(key));
    if (k == "skydive") { out = CursorStyle::Skydive; return true; }
    if (k == "classic") { out = CursorStyle::Classic; return true; }
    if (k == "osu") { out = CursorStyle::Osu; return true; }
    if (k == "dot") { out = CursorStyle::Dot; return true; }
    if (k == "paperplane" || k == "paper_plane" || k == "plane") { out = CursorStyle::PaperPlane; return true; }
    if (k == "lightning" || k == "bolt" || k == "flash") { out = CursorStyle::Lightning; return true; }
    if (k == "native" || k == "system") { out = CursorStyle::Native; return true; }
    if (k == "customskin" || k == "custom_skin" || k == "skin") { out = CursorStyle::CustomSkin; return true; }
    return false;
}
} // namespace

CursorStyle ParseCursorStyleKey(const std::string& key) {
    CursorStyle s = CursorStyle::Skydive;
    TryParseCursorStyleKey(key, s);
    return s;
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

namespace {
bool TryParseTrailStyleKey(const std::string& key, TrailStyle& out) {
    std::string k = ToLower(Trim(key));
    if (k == "comet") { out = TrailStyle::Comet; return true; }
    if (k == "neon") { out = TrailStyle::Neon; return true; }
    if (k == "beads" || k == "osu") { out = TrailStyle::Beads; return true; }
    if (k == "minimal") { out = TrailStyle::Minimal; return true; }
    if (k == "fluid") { out = TrailStyle::Fluid; return true; }
    return false;
}
} // namespace

TrailStyle ParseTrailStyleKey(const std::string& key) {
    TrailStyle s = TrailStyle::Comet;
    TryParseTrailStyleKey(key, s);
    return s;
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

namespace {
bool TryParseMorphAnimStyleKey(const std::string& key, MorphAnimStyle& out) {
    std::string k = ToLower(Trim(key));
    if (k == "grow" || k == "stretch") { out = MorphAnimStyle::Grow; return true; }
    if (k == "spin" || k == "rotate" || k == "classic") { out = MorphAnimStyle::Spin; return true; }
    return false;
}
} // namespace

MorphAnimStyle ParseMorphAnimStyleKey(const std::string& key) {
    MorphAnimStyle s = MorphAnimStyle::Grow;
    TryParseMorphAnimStyleKey(key, s);
    return s;
}

const wchar_t* CapsLockPosDisplayName(CapsLockPos pos) {
    switch (pos) {
    case CapsLockPos::Corner: return fc::i18n::Tr(L"Bottom-right");
    case CapsLockPos::Cursor: return fc::i18n::Tr(L"Cursor becomes A");
    default:                  return fc::i18n::Tr(L"Bottom-center");
    }
}

std::string CapsLockPosKeyName(CapsLockPos pos) {
    switch (pos) {
    case CapsLockPos::Corner: return "corner";
    case CapsLockPos::Cursor: return "cursor";
    default:                  return "bottom-center";
    }
}

namespace {
bool TryParseCapsLockPosKey(const std::string& key, CapsLockPos& out) {
    std::string k = ToLower(Trim(key));
    if (k == "bottom-center" || k == "bottomcenter" || k == "bottom_center") { out = CapsLockPos::BottomCenter; return true; }
    if (k == "corner" || k == "bottom-right" || k == "bottomright") { out = CapsLockPos::Corner; return true; }
    if (k == "cursor" || k == "follow" || k == "pointer") { out = CapsLockPos::Cursor; return true; }
    return false;
}
} // namespace

CapsLockPos ParseCapsLockPosKey(const std::string& key) {
    CapsLockPos p = CapsLockPos::BottomCenter;
    TryParseCapsLockPosKey(key, p);
    return p;
}

const wchar_t* UiThemeModeDisplayName(UiThemeMode mode) {
    switch (mode) {
    case UiThemeMode::Light: return fc::i18n::Tr(L"Light");
    case UiThemeMode::Dark:  return fc::i18n::Tr(L"Dark");
    default:                 return fc::i18n::Tr(L"Follow system");
    }
}

std::string UiThemeModeKeyName(UiThemeMode mode) {
    switch (mode) {
    case UiThemeMode::Light: return "light";
    case UiThemeMode::Dark:  return "dark";
    default:                 return "system";
    }
}

namespace {
bool TryParseUiThemeModeKey(const std::string& key, UiThemeMode& out) {
    std::string k = ToLower(Trim(key));
    if (k == "system" || k == "auto") { out = UiThemeMode::System; return true; }
    if (k == "light") { out = UiThemeMode::Light; return true; }
    if (k == "dark") { out = UiThemeMode::Dark; return true; }
    return false;
}
} // namespace

UiThemeMode ParseUiThemeModeKey(const std::string& key) {
    UiThemeMode m = UiThemeMode::System;
    TryParseUiThemeModeKey(key, m);
    return m;
}

ThemeColors AppConfig::ResolveTheme() const {
    // Always resolve visual coefficients from the preserved basePreset and explicit HEX colors,
    // independent of whether `preset` display label flipped to Custom!
    const ThemePreset effectiveBase =
        (basePreset != ThemePreset::Custom) ? basePreset
                                            : ((preset != ThemePreset::Custom) ? preset : ThemePreset::Invert);
    const AppConfig tpl = MakePresetTemplate(effectiveBase);

    float cr = 0.89f, cg = 0.91f, cb = 0.95f;
    float ar = 0.28f, ag = 0.64f, ab = 0.98f;
    float tr = 0.66f, tg = 0.70f, tb = 0.76f;
    ParseHexRGB(tpl.customColorHex, cr, cg, cb);
    ParseHexRGB(tpl.customAccentHex, ar, ag, ab);
    ParseHexRGB(tpl.customTrailHex, tr, tg, tb);

    if (!customColorHex.empty())  ParseHexRGB(customColorHex, cr, cg, cb);
    if (!customAccentHex.empty()) ParseHexRGB(customAccentHex, ar, ag, ab);
    if (!customTrailHex.empty()) {
        ParseHexRGB(customTrailHex, tr, tg, tb);
    } else if (basePreset == ThemePreset::Custom) {
        tr = cr * 0.65f + ar * 0.35f;
        tg = cg * 0.65f + ag * 0.35f;
        tb = cb * 0.65f + ab * 0.35f;
    }

    const float fillLuma   = 0.2126f * cr + 0.7152f * cg + 0.0722f * cb;
    const float accentLuma = 0.2126f * ar + 0.7152f * ag + 0.0722f * ab;
    const float trailLuma  = 0.2126f * tr + 0.7152f * tg + 0.0722f * tb;

    ThemeColors t{};
    switch (effectiveBase) {
    case ThemePreset::Mist:
        t.arrowFill       = { cr, cg, cb, arrowOpacity };
        t.arrowRim        = { ar, ag, ab, 0.56f };
        t.arrowShadow     = { 0.04f, 0.05f, 0.08f, 0.32f };
        t.trailCore       = { tr, tg, tb, 1.0f };
        t.trailEdge       = { ar * 0.80f, ag * 0.82f, ab * 0.83f, 0.22f };
        t.trailAlphaScale = 1.0f;
        t.glowBoost       = glowStrength;
        break;

    case ThemePreset::Skydive:
        t.arrowFill       = { cr, cg, cb, arrowOpacity };
        t.arrowRim        = { ar, ag, ab, 0.82f };
        t.arrowShadow     = { ar * 0.64f, ag * 0.88f, ab, 0.42f };
        t.trailCore       = { tr, tg, tb, 1.0f };
        t.trailEdge       = { ar * 0.79f, ag * 0.97f, ab, 0.48f };
        t.trailAlphaScale = 1.25f;
        t.glowBoost       = std::max(glowStrength, 0.42f);
        break;

    case ThemePreset::Obsidian:
        t.arrowFill       = { cr, cg, cb, std::min(1.0f, arrowOpacity + 0.05f) };
        t.arrowRim        = { ar, ag, ab, 0.97f };
        t.arrowShadow     = { 0.02f, 0.03f, 0.06f, 0.36f };
        t.trailCore       = { tr, tg, tb, 1.0f };
        t.trailEdge       = { ar * 0.95f, ag * 0.97f, ab, 0.42f };
        t.trailAlphaScale = 1.15f;
        t.glowBoost       = glowStrength * 0.6f;
        break;

    case ThemePreset::Pure:
        t.arrowFill       = { cr, cg, cb, arrowOpacity };
        t.arrowRim        = { ar, ag, ab, 0.86f };
        t.arrowShadow     = { ar * 0.78f, ag * 0.67f, ab * 0.92f, 0.44f };
        t.trailCore       = { tr, tg, tb, 1.0f };
        t.trailEdge       = { ar, ag, ab, 0.56f };
        t.trailAlphaScale = 1.25f;
        t.glowBoost       = std::max(glowStrength, 0.48f);
        break;

    case ThemePreset::Invert:
    default: {
        // Keep dual-polarity heavy contrast ONLY when real-time invert is active OR the user
        // retains Invert's dark-fill / white-rim / light-trail palette. When switching to Fixed
        // color or Rainbow with light/custom colors (#87), restore v2.5.2's soft luminous glow!
        const bool useDualPolarityInvert =
            (invertMode != InvertMode::Off) ||
            (fillLuma < 0.30f && accentLuma > 0.88f && trailLuma > 0.75f);
        if (useDualPolarityInvert) {
            t.arrowFill       = { cr, cg, cb, std::min(0.86f, arrowOpacity) };
            t.arrowRim        = { ar, ag, ab, 0.98f };
            t.arrowShadow     = { 0.02f, 0.02f, 0.04f, 0.42f };
            t.trailCore       = { tr, tg, tb, 1.0f };
            if (trailLuma > 0.65f && accentLuma > 0.85f) {
                t.trailEdge   = { 0.08f, 0.10f, 0.15f, 0.62f };
            } else {
                t.trailEdge   = { ar, ag, ab, 0.48f };
            }
            t.trailAlphaScale = 1.12f;
            t.glowBoost       = std::max(glowStrength, 0.30f);
        } else {
            float rimR = ar, rimG = ag, rimB = ab, rimA = 0.82f;
            if (fillLuma < 0.25f) {
                rimR = std::max(ar, 0.85f);
                rimG = std::max(ag, 0.85f);
                rimB = std::max(ab, 0.85f);
                rimA = 0.88f;
            }
            t.arrowFill       = { cr, cg, cb, arrowOpacity };
            t.arrowRim        = { rimR, rimG, rimB, rimA };
            t.arrowShadow     = { ar * 0.45f, ag * 0.45f, ab * 0.45f, 0.28f };
            t.trailCore       = { tr, tg, tb, 1.0f };
            t.trailEdge       = { ar, ag, ab, 0.48f };
            t.trailAlphaScale = 1.20f;
            t.glowBoost       = std::max(glowStrength, 0.32f);
        }
        break;
    }
    }

    // Apply user-configurable drop shadow opacity & optional custom shadow color.
    // Default shadowOpacity = 0.30 preserves each mode's clean non-muddy balance
    // (0.28 accent-tinted on fixed pointers, 0.42 dual-polarity on invert),
    // 0.0 disables shadow completely, and higher values scale smoothly up to 1.0.
    const float clampedShadowAlpha = std::clamp(shadowOpacity, 0.0f, 1.0f);
    float shR = 0.0f, shG = 0.0f, shB = 0.0f;
    if (!customShadowHex.empty() && ParseHexRGB(customShadowHex, shR, shG, shB)) {
        t.arrowShadow = { shR, shG, shB, clampedShadowAlpha };
    } else if (clampedShadowAlpha <= 0.001f) {
        t.arrowShadow.a = 0.0f;
    } else if (clampedShadowAlpha <= 0.30f) {
        t.arrowShadow.a = t.arrowShadow.a * (clampedShadowAlpha / 0.30f);
    } else {
        const float u = (clampedShadowAlpha - 0.30f) / 0.70f;
        t.arrowShadow.a = t.arrowShadow.a + (1.0f - t.arrowShadow.a) * u;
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

    const float clickStr = std::clamp(clickPulseStrength, 0.30f, 2.50f);
    float ccr = 0.0f, ccg = 0.0f, ccb = 0.0f;
    if (!customClickColorHex.empty() && ParseHexRGB(customClickColorHex, ccr, ccg, ccb)) {
        t.clickColor = { ccr, ccg, ccb, clickStr };
    } else {
        t.clickColor = { t.trailCore.r, t.trailCore.g, t.trailCore.b, clickStr };
    }

    return t;
}

void AppConfig::ApplyPreset(ThemePreset p) {
    if (p == ThemePreset::Custom) {
        preset = ThemePreset::Custom;
        return;
    }
    preset = p;
    CopyAppearance(*this, MakePresetTemplate(p), false);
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
    if (preset != ThemePreset::Custom) {
        basePreset = preset;
    }
}

std::wstring AppConfig::FormatActivePresetLabel() const {
    const int userIdx = FindMatchingUserPreset();
    if (userIdx >= 0 && static_cast<size_t>(userIdx) < userPresets.size()) {
        const std::string& nm = userPresets[static_cast<size_t>(userIdx)].name;
        if (!nm.empty()) {
            int len = MultiByteToWideChar(CP_UTF8, 0, nm.c_str(), -1, nullptr, 0);
            if (len > 1) {
                std::wstring out(static_cast<size_t>(len - 1), L'\0');
                MultiByteToWideChar(CP_UTF8, 0, nm.c_str(), -1, out.data(), len);
                return out;
            }
        }
    }
    const ThemePreset matched = DetectMatchingPreset();
    if (matched != ThemePreset::Custom) {
        return PresetDisplayName(matched);
    }
    // No legacy "<built-in name> · Edited" suffix any more: the tooltip shows the matched user
    // preset, then the matched built-in, and otherwise plain "Custom".
    return fc::i18n::Tr(L"Custom");
}

// Same rule as MatchesPresetTemplate(): a saved preset is identified by its visual style, so
// changing a behaviour toggle alone must not stop the app from matching its own saved preset.
bool AppConfig::ProfileMatchesAppearance(const SavedProfile& a, const SavedProfile& b) {
    return a.valid && b.valid &&
           a.basePreset == b.basePreset &&
           a.cursorStyle == b.cursorStyle &&
           a.trailStyle == b.trailStyle &&
           a.morphAnimation == b.morphAnimation &&
           a.realInvertCursor == b.realInvertCursor &&
           a.invertMode == b.invertMode &&
           a.rainbowCursor == b.rainbowCursor &&
           a.speedColors == b.speedColors &&
           a.slashEffect == b.slashEffect &&
           a.sparkParticles == b.sparkParticles &&
           NearF(a.shakeMaxScale, b.shakeMaxScale) &&
           NearF(a.clickPulseStrength, b.clickPulseStrength) &&
           NearF(a.arrowSize, b.arrowSize) &&
           NearF(a.arrowOpacity, b.arrowOpacity) &&
           NearF(a.glowStrength, b.glowStrength) &&
           NearF(a.glowWidth, b.glowWidth) &&
           NearF(a.shadowOpacity, b.shadowOpacity) &&
           NearF(a.shadowBlur, b.shadowBlur) &&
           NearF(a.trailWidth, b.trailWidth) &&
           NearF(a.trailDurationMs, b.trailDurationMs) &&
           NearF(a.trailOpacity, b.trailOpacity) &&
           NearF(a.morphStartSpeed, b.morphStartSpeed) &&
           NearF(a.morphFullSpeed, b.morphFullSpeed) &&
           NearF(a.morphInMs, b.morphInMs) &&
           NearF(a.morphOutMs, b.morphOutMs) &&
           a.maxTrailNodes == b.maxTrailNodes &&
           SameHex(a.customColorHex, b.customColorHex) &&
           SameHex(a.customAccentHex, b.customAccentHex) &&
           SameHex(a.customGlowColor2Hex, b.customGlowColor2Hex) &&
           SameHex(a.customTrailHex, b.customTrailHex) &&
           SameHex(a.customShadowHex, b.customShadowHex) &&
           SameHex(a.customClickColorHex, b.customClickColorHex) &&
           a.customSkinPath == b.customSkinPath &&
           NearF(a.customSkinOffsetX, b.customSkinOffsetX) &&
           NearF(a.customSkinOffsetY, b.customSkinOffsetY);
}

SavedProfile AppConfig::CurrentProfile() const {
    SavedProfile profile{};
    profile.valid = true;
    CopyAppearance(profile, *this, true);
    return profile;
}

void AppConfig::SaveCurrentToProfile() {
    savedProfile = CurrentProfile();
}

bool AppConfig::ApplySavedProfile() {
    if (!savedProfile.valid) return false;
    CopyAppearance(*this, savedProfile, true);
    // N3 (legacy single-profile path): re-derive the display label only. SyncPresetFromValues()
    // would rewrite basePreset to the detected template, making CurrentProfile() != savedProfile
    // immediately after a successful apply. Keeping the profile's own basePreset preserves
    // "ApplySavedProfile() && CurrentProfile() == savedProfile" (tests/config_and_skin.cpp).
    preset = DetectMatchingPreset();
    return true;
}

void AppConfig::ClearSavedProfile() {
    savedProfile = SavedProfile{};
}

int AppConfig::FindMatchingUserPreset() const {
    const SavedProfile cur = CurrentProfile();
    for (size_t i = 0; i < userPresets.size(); ++i) {
        if (ProfileMatchesAppearance(cur, userPresets[i])) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int AppConfig::SaveOrUpdateUserPreset(const std::string& rawName) {
    std::string trimmed = Trim(rawName);
    if (trimmed.empty()) {
        trimmed = "Preset " + std::to_string(userPresets.size() + 1);
    }
    if (trimmed.size() > 48) {
        trimmed.resize(48);
    }
    SavedProfile p = CurrentProfile();
    p.name = trimmed;
    for (size_t i = 0; i < userPresets.size(); ++i) {
        if (userPresets[i].name == trimmed) {
            userPresets[i] = p;
            if (i == 0) savedProfile = p;
            return static_cast<int>(i);
        }
    }
    if (userPresets.size() >= kMaxUserPresets) {
        // The list is full and this is a NEW name: refuse instead of silently overwriting an
        // existing preset. Nothing is modified; -1 tells the caller the save did not happen.
        return -1;
    }
    userPresets.push_back(std::move(p));
    if (userPresets.size() == 1) savedProfile = userPresets[0];
    return static_cast<int>(userPresets.size() - 1);
}

bool AppConfig::ApplyUserPreset(size_t index) {
    if (index >= userPresets.size() || !userPresets[index].valid) return false;
    CopyAppearance(*this, userPresets[index], true);
    // N3: apply must stay self-consistent. SyncPresetFromValues() would overwrite basePreset with
    // the detected built-in template whenever the fields happen to match one, so a preset saved
    // with basePreset=Mist but Skydive fields would stop matching itself the moment it is applied
    // (FindMatchingUserPreset() == -1). Re-derive only the display label and keep the record's
    // own basePreset, which is what ProfileMatchesAppearance() compares.
    preset = DetectMatchingPreset();
    return true;
}

bool AppConfig::DeleteUserPreset(size_t index) {
    if (index >= userPresets.size()) return false;
    userPresets.erase(userPresets.begin() + static_cast<ptrdiff_t>(index));
    if (userPresets.empty()) {
        savedProfile = SavedProfile{};
    } else if (index == 0) {
        savedProfile = userPresets[0];
    }
    return true;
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

bool ConfigManager::EnsureFileExistsForOpen() {
    const DWORD attrs = GetFileAttributesW(path_.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES) {
        // File already exists (even if malformed): NEVER overwrite before user opens it!
        return (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
    }
    if (GetLastError() == ERROR_FILE_NOT_FOUND) {
        return Save(true);
    }
    return false;
}

bool ConfigManager::Load() {
    std::ifstream ifs(path_, std::ios::binary);
    if (!ifs.is_open()) {
        if (GetFileAttributesW(path_.c_str()) == INVALID_FILE_ATTRIBUTES &&
            GetLastError() == ERROR_FILE_NOT_FOUND) {
            Save(true);
        }
        return false;
    }
    std::stringstream ss;
    ss << ifs.rdbuf();
    std::string rawContent = ss.str();

    JsonValue root{};
    StrictJsonParser parser(rawContent);
    if (!parser.ParseRootObject(root)) {
        // Strict rejection: preserve last valid in-memory config & savedProfile,
        // and pause automatic write-back so we never overwrite a half-written/edited file.
        autoSavePaused_ = true;
        return false;
    }

    // Parse completely into a fresh default candidate so cold-start and hot-reload behave identically.
    AppConfig cand{};
    std::string sVal;
    cand.language = "auto";
    if (GetJsonString(root, "language", sVal)) {
        const std::wstring id(sVal.begin(), sVal.end());
        if (fc::i18n::ValidLocaleId(id)) cand.language = sVal;
    }

    const bool hasPreset = GetJsonString(root, "preset", sVal);
    if (hasPreset) {
        ThemePreset parsed = ThemePreset::Invert;
        if (TryParsePresetKey(sVal, parsed)) cand.preset = parsed;
    }
    std::string baseStr;
    const bool hasBasePreset = GetJsonString(root, "basePreset", baseStr);
    if (hasBasePreset) {
        ThemePreset bp = ThemePreset::Invert;
        if (TryParsePresetKey(baseStr, bp) && bp != ThemePreset::Custom) cand.basePreset = bp;
    } else if (hasPreset && cand.preset != ThemePreset::Custom) {
        cand.basePreset = cand.preset;
    }

    if (GetJsonString(root, "cursorStyle", sVal)) {
        CursorStyle parsed = CursorStyle::Skydive;
        if (TryParseCursorStyleKey(sVal, parsed)) cand.cursorStyle = parsed;
    }
    if (GetJsonString(root, "trailStyle", sVal)) {
        TrailStyle parsed = TrailStyle::Minimal;
        if (TryParseTrailStyleKey(sVal, parsed)) cand.trailStyle = parsed;
    }
    if (GetJsonString(root, "morphAnimation", sVal) ||
        GetJsonString(root, "recoveryStyle", sVal)) {
        MorphAnimStyle parsed = MorphAnimStyle::Spin;
        if (TryParseMorphAnimStyleKey(sVal, parsed)) cand.morphAnimation = parsed;
    } else {
        bool legacyKeepOrient = true;
        if (GetJsonBool(root, "keepArrowOrientation", legacyKeepOrient)) {
            cand.morphAnimation = legacyKeepOrient ? MorphAnimStyle::Grow : MorphAnimStyle::Spin;
        } else {
            cand.morphAnimation = MorphAnimStyle::Grow;
        }
    }

    GetJsonFloat(root, "arrowSize", cand.arrowSize);
    GetJsonFloat(root, "trailWidth", cand.trailWidth);
    GetJsonFloat(root, "trailDurationMs", cand.trailDurationMs);
    GetJsonFloat(root, "trailOpacity", cand.trailOpacity);
    GetJsonBool(root, "speedColors", cand.speedColors);
    GetJsonFloat(root, "arrowOpacity", cand.arrowOpacity);
    GetJsonFloat(root, "morphStartSpeed", cand.morphStartSpeed);
    if (!GetJsonFloat(root, "morphFullSpeed", cand.morphFullSpeed)) {
        cand.morphFullSpeed = std::max(cand.morphStartSpeed + 480.0f, 1050.0f);
    }
    GetJsonBool(root, "slashEffect", cand.slashEffect);
    GetJsonFloat(root, "morphInMs", cand.morphInMs);
    GetJsonFloat(root, "morphOutMs", cand.morphOutMs);
    GetJsonBool(root, "enableTrail", cand.enableTrail);
    GetJsonBool(root, "enableMorph", cand.enableMorph);

    bool hasRealInvert = GetJsonBool(root, "realInvertCursor", cand.realInvertCursor);
    if (!hasRealInvert) {
        cand.realInvertCursor = (cand.preset == ThemePreset::Invert);
    }
    std::string invertModeStr;
    // An unknown enum string is treated exactly as if the key were absent.
    InvertMode parsedInvert = InvertMode::Off;
    if (GetJsonString(root, "invertMode", invertModeStr) && TryParseInvertModeKey(invertModeStr, parsedInvert)) {
        cand.invertMode = parsedInvert;
        cand.realInvertCursor = (cand.invertMode != InvertMode::Off);
    } else {
        cand.invertMode = cand.realInvertCursor ? InvertMode::Color : InvertMode::Off;
    }
    GetJsonBool(root, "rainbowCursor", cand.rainbowCursor);
    if (cand.realInvertCursor) {
        cand.rainbowCursor = false;
    }

    GetJsonBool(root, "breathingEffect", cand.breathingEffect);
    GetJsonBool(root, "pauseInFullscreen", cand.pauseInFullscreen);
    GetJsonBool(root, "clickPulse", cand.clickPulse);
    GetJsonFloat(root, "clickPulseStrength", cand.clickPulseStrength);
    GetJsonBool(root, "physicsMotionBlur", cand.physicsMotionBlur);
    GetJsonBool(root, "shakeToLocate", cand.shakeToLocate);
    GetJsonFloat(root, "shakeMaxScale", cand.shakeMaxScale);
    GetJsonBool(root, "cpuRendering", cand.cpuRendering);
    GetJsonBool(root, "gpuAcceleration", cand.gpuAcceleration);
    GetJsonBool(root, "excludeFromCapture", cand.excludeFromCapture);
    GetJsonBool(root, "hardwareCursorMode", cand.hardwareCursorMode);
    GetJsonBool(root, "autoHardwareCursorInRemote", cand.autoHardwareCursorInRemote);
    GetJsonFloat(root, "remoteCursorScale", cand.remoteCursorScale);
    GetJsonBool(root, "enableHotkeys", cand.enableHotkeys);
    GetJsonString(root, "toggleHotkey", cand.toggleHotkey);
    GetJsonString(root, "settingsHotkey", cand.settingsHotkey);
    GetJsonBool(root, "hideTrayIcon", cand.hideTrayIcon);
    GetJsonBool(root, "capsLockIndicator", cand.capsLockIndicator);
    if (GetJsonString(root, "capsLockIndicatorPos", sVal)) {
        CapsLockPos parsed = CapsLockPos::BottomCenter;
        if (TryParseCapsLockPosKey(sVal, parsed)) cand.capsLockIndicatorPos = parsed;
    }
    GetJsonFloat(root, "glowStrength", cand.glowStrength);
    GetJsonFloat(root, "glowWidth", cand.glowWidth);
    GetJsonFloat(root, "shadowOpacity", cand.shadowOpacity);
    GetJsonFloat(root, "shadowBlur", cand.shadowBlur);
    GetJsonBool(root, "sparkParticles", cand.sparkParticles);
    GetJsonFloat(root, "autoHideDelaySec", cand.autoHideDelaySec);
    GetJsonInt(root, "maxTrailNodes", cand.maxTrailNodes);
    GetJsonStringArray(root, "disabledProcesses", cand.disabledProcesses);
    GetJsonBool(root, "autoSaveConfig", cand.autoSaveConfig);
    if (GetJsonString(root, "uiTheme", sVal)) {
        UiThemeMode parsed = UiThemeMode::System;
        if (TryParseUiThemeModeKey(sVal, parsed)) cand.uiTheme = parsed;
    }

    GetJsonString(root, "customSkinPath", cand.customSkinPath);
    GetJsonFloat(root, "customSkinOffsetX", cand.customSkinOffsetX);
    GetJsonFloat(root, "customSkinOffsetY", cand.customSkinOffsetY);

    const bool hasCustomColor  = GetJsonString(root, "customColor", cand.customColorHex);
    const bool hasCustomAccent = GetJsonString(root, "customAccent", cand.customAccentHex);
    if (!GetJsonString(root, "customGlowColor2", cand.customGlowColor2Hex)) {
        cand.customGlowColor2Hex.clear();
    }
    const bool hasCustomTrail = GetJsonString(root, "customTrailColor", cand.customTrailHex);
    if (!GetJsonString(root, "customShadowColor", cand.customShadowHex)) {
        cand.customShadowHex.clear();
    }
    if (!GetJsonString(root, "customClickColor", cand.customClickColorHex)) {
        cand.customClickColorHex.clear();
    }

    // Seamless migration of the legacy built-in colours (see MigrateLegacyPresetHexes) so an upgrade
    // never changes the rendered look. This is not limited to pre-v2.6 files: v2.6/v2.7 already wrote
    // "basePreset" but only migrated the Invert pair (and only when the key was absent), so a config
    // upgraded and re-saved by those versions still carries the v2.5.x colours. The identity is the
    // stored base preset; older files fall back to the stored preset. MigrateLegacyPresetHexes() is a
    // no-op for Custom, and only exact matches with an old default are rewritten.
    MigrateLegacyPresetHexes(hasBasePreset ? cand.basePreset : cand.preset,
                             cand.customColorHex, cand.customAccentHex, cand.customTrailHex);
    if (cand.preset != ThemePreset::Custom && (!hasCustomColor || !hasCustomAccent || !hasCustomTrail || cand.customTrailHex.empty())) {
        const AppConfig tpl = MakePresetTemplate(cand.preset);
        if (!hasCustomColor)  cand.customColorHex  = tpl.customColorHex;
        if (!hasCustomAccent) cand.customAccentHex = tpl.customAccentHex;
        if (!hasCustomTrail || cand.customTrailHex.empty()) cand.customTrailHex = tpl.customTrailHex;
    }

    // A profile object is valid only when it actually carries at least one known appearance field
    // with a readable value. `{}`, `{"name":"x"}`, `{"valid":true}` or objects with only unknown
    // keys are ignored instead of becoming a valid "all defaults" profile.
    // `fallbackIdentity` is used for records that carry no "basePreset" of their own (pre-v2.6
    // files): such a record is a snapshot of the file's preset, so that preset is its legacy identity.
    auto parseProfileObj = [&](const JsonValue& spObj, bool& sawAppearanceField,
                               ThemePreset fallbackIdentity) -> SavedProfile {
        SavedProfile sp{};
        sawAppearanceField = false;
        bool hasProfileBasePreset = false;
        std::string spStr;
        // A non-empty name is a bookkeeping attribute, not an appearance: keep it, but it alone
        // does not make the profile valid.
        if (!GetJsonString(spObj, "name", sp.name)) sp.name.clear();
        if (GetJsonString(spObj, "basePreset", spStr)) {
            ThemePreset bp = ThemePreset::Invert;
            if (TryParsePresetKey(spStr, bp)) {
                sp.basePreset = (bp != ThemePreset::Custom) ? bp : ThemePreset::Invert;
                sawAppearanceField = true;
                hasProfileBasePreset = true;
            }
        }
        if (GetJsonString(spObj, "cursorStyle", spStr)) {
            CursorStyle v = CursorStyle::Skydive;
            if (TryParseCursorStyleKey(spStr, v)) { sp.cursorStyle = v; sawAppearanceField = true; }
        }
        if (GetJsonString(spObj, "trailStyle", spStr)) {
            TrailStyle v = TrailStyle::Minimal;
            if (TryParseTrailStyleKey(spStr, v)) { sp.trailStyle = v; sawAppearanceField = true; }
        }
        if (GetJsonString(spObj, "morphAnimation", spStr)) {
            MorphAnimStyle v = MorphAnimStyle::Spin;
            if (TryParseMorphAnimStyleKey(spStr, v)) { sp.morphAnimation = v; sawAppearanceField = true; }
        }
        sawAppearanceField |= GetJsonBool(spObj, "enableTrail", sp.enableTrail);
        sawAppearanceField |= GetJsonBool(spObj, "enableMorph", sp.enableMorph);
        const bool hasRealInvert = GetJsonBool(spObj, "realInvertCursor", sp.realInvertCursor);
        sawAppearanceField |= hasRealInvert;
        InvertMode parsedInvertMode = InvertMode::Off;
        if (GetJsonString(spObj, "invertMode", spStr) && TryParseInvertModeKey(spStr, parsedInvertMode)) {
            sp.invertMode = parsedInvertMode;
            sp.realInvertCursor = (sp.invertMode != InvertMode::Off);
            sawAppearanceField = true;
        } else {
            sp.invertMode = sp.realInvertCursor ? InvertMode::Color : InvertMode::Off;
        }
        sawAppearanceField |= GetJsonBool(spObj, "rainbowCursor", sp.rainbowCursor);
        if (sp.realInvertCursor) sp.rainbowCursor = false;
        sawAppearanceField |= GetJsonBool(spObj, "breathingEffect", sp.breathingEffect);
        sawAppearanceField |= GetJsonBool(spObj, "speedColors", sp.speedColors);
        sawAppearanceField |= GetJsonBool(spObj, "slashEffect", sp.slashEffect);
        sawAppearanceField |= GetJsonBool(spObj, "sparkParticles", sp.sparkParticles);
        sawAppearanceField |= GetJsonBool(spObj, "physicsMotionBlur", sp.physicsMotionBlur);
        sawAppearanceField |= GetJsonBool(spObj, "clickPulse", sp.clickPulse);
        sawAppearanceField |= GetJsonFloat(spObj, "clickPulseStrength", sp.clickPulseStrength);
        sawAppearanceField |= GetJsonBool(spObj, "shakeToLocate", sp.shakeToLocate);
        sawAppearanceField |= GetJsonFloat(spObj, "shakeMaxScale", sp.shakeMaxScale);
        sawAppearanceField |= GetJsonFloat(spObj, "arrowSize", sp.arrowSize);
        sawAppearanceField |= GetJsonFloat(spObj, "arrowOpacity", sp.arrowOpacity);
        sawAppearanceField |= GetJsonFloat(spObj, "glowStrength", sp.glowStrength);
        sawAppearanceField |= GetJsonFloat(spObj, "glowWidth", sp.glowWidth);
        sawAppearanceField |= GetJsonFloat(spObj, "shadowOpacity", sp.shadowOpacity);
        sawAppearanceField |= GetJsonFloat(spObj, "shadowBlur", sp.shadowBlur);
        sawAppearanceField |= GetJsonFloat(spObj, "trailWidth", sp.trailWidth);
        sawAppearanceField |= GetJsonFloat(spObj, "trailDurationMs", sp.trailDurationMs);
        sawAppearanceField |= GetJsonFloat(spObj, "trailOpacity", sp.trailOpacity);
        sawAppearanceField |= GetJsonFloat(spObj, "morphStartSpeed", sp.morphStartSpeed);
        if (!GetJsonFloat(spObj, "morphFullSpeed", sp.morphFullSpeed)) {
            sp.morphFullSpeed = std::max(sp.morphStartSpeed + 480.0f, 1050.0f);
        } else {
            sawAppearanceField = true;
        }
        sawAppearanceField |= GetJsonFloat(spObj, "morphInMs", sp.morphInMs);
        sawAppearanceField |= GetJsonFloat(spObj, "morphOutMs", sp.morphOutMs);
        sawAppearanceField |= GetJsonInt(spObj, "maxTrailNodes", sp.maxTrailNodes);
        std::string hex;
        if (GetJsonString(spObj, "customColor", hex)) { sp.customColorHex = hex; sawAppearanceField = true; }
        if (GetJsonString(spObj, "customAccent", hex)) { sp.customAccentHex = hex; sawAppearanceField = true; }
        if (GetJsonString(spObj, "customGlowColor2", hex)) { sp.customGlowColor2Hex = hex; sawAppearanceField = true; }
        else sp.customGlowColor2Hex.clear();
        if (GetJsonString(spObj, "customTrailColor", hex)) { sp.customTrailHex = hex; sawAppearanceField = true; }
        if (GetJsonString(spObj, "customShadowColor", hex)) { sp.customShadowHex = hex; sawAppearanceField = true; }
        else sp.customShadowHex.clear();
        if (GetJsonString(spObj, "customClickColor", hex)) { sp.customClickColorHex = hex; sawAppearanceField = true; }
        else sp.customClickColorHex.clear();
        if (GetJsonString(spObj, "customSkinPath", hex)) { sp.customSkinPath = hex; sawAppearanceField = true; }
        sawAppearanceField |= GetJsonFloat(spObj, "customSkinOffsetX", sp.customSkinOffsetX);
        sawAppearanceField |= GetJsonFloat(spObj, "customSkinOffsetY", sp.customSkinOffsetY);
        sp.valid = sawAppearanceField;
        // Same migration as the root config, per record and against its own base preset.
        MigrateLegacyPresetHexes(hasProfileBasePreset ? sp.basePreset : fallbackIdentity,
                                 sp.customColorHex, sp.customAccentHex, sp.customTrailHex);
        return sp;
    };

    const JsonValue* spNode = root.Find("savedProfile");
    const bool hasSavedProfileObj = spNode && spNode->type == JsonValue::Type::Object;
    const JsonValue* upNode = root.Find("userPresets");
    const bool hasUserPresetsArr = upNode && upNode->type == JsonValue::Type::Array;

    cand.savedProfile = SavedProfile{};
    if (hasSavedProfileObj) {
        bool savedHasFields = false;
        cand.savedProfile = parseProfileObj(*spNode, savedHasFields, cand.preset);
    }
    cand.userPresets.clear();
    if (hasUserPresetsArr) {
        for (const auto& elem : upNode->arr) {
            if (elem.type != JsonValue::Type::Object) continue;
            if (cand.userPresets.size() >= kMaxUserPresets) break;
            bool elemHasFields = false;
            SavedProfile sp = parseProfileObj(elem, elemHasFields, cand.preset);
            // Empty / name-only entries are not presets: drop them instead of counting them.
            if (!sp.valid) continue;
            if (sp.name.empty()) {
                sp.name = "Preset " + std::to_string(cand.userPresets.size() + 1);
            }
            cand.userPresets.push_back(std::move(sp));
        }
    }
    if (!hasUserPresetsArr && cand.savedProfile.valid) {
        // Seamless one-time migration from legacy single savedProfile -> userPresets[0]
        SavedProfile migrated = cand.savedProfile;
        if (migrated.name.empty()) migrated.name = "Preset 1";
        cand.userPresets.push_back(std::move(migrated));
    }
    // userPresets is the single source of truth for saved looks; `savedProfile` is only the legacy
    // compatibility mirror of userPresets[0] (or empty when there are no user presets). A stale
    // savedProfile that disagrees with userPresets[0] is discarded instead of surviving in parallel.
    cand.savedProfile = cand.userPresets.empty() ? SavedProfile{} : cand.userPresets[0];

    // Capture any unrecognized top-level fields so Save() preserves them verbatim.
    std::vector<std::pair<std::string, std::string>> unknowns;
    const auto& known = KnownTopLevelKeys();
    for (const auto& [k, v] : root.obj) {
        if (known.find(k) == known.end() && !v.rawLiteral.empty()) {
            unknowns.emplace_back(k, v.rawLiteral);
        }
    }

    cand.hideSystemArrow = true;
    cand.directionalRecovery = true;
    ClampConfig(cand);
    // The stored values are the identity, never the stored label: a hand-edited or legacy file whose
    // "preset" disagrees with its fields must not keep that stale label forever, otherwise the tray
    // shows a preset the user is not actually using. SyncPresetFromValues() keeps basePreset when the
    // result is Custom, which is what the "<base> · Edited" label renders.
    cand.SyncPresetFromValues();

    config_ = std::move(cand);
    unknownTopFields_ = std::move(unknowns);
    autoSavePaused_ = false;
    lastSaveFailed_ = false;
    hotReloadFailCount_ = 0;
    hasFailedWriteTime_ = false;
    TouchWriteTime();
    return true;
}

void ConfigManager::ClampConfig(AppConfig& cfg) {
    if (!cfg.gpuAcceleration) cfg.cpuRendering = true;
    if (static_cast<int>(cfg.cursorStyle) < 0 || static_cast<int>(cfg.cursorStyle) > static_cast<int>(CursorStyle::CustomSkin)) {
        cfg.cursorStyle = CursorStyle::Skydive;
    }
    auto clampParam = [](float v, ParamId pid) {
        const auto& r = kParamRanges[static_cast<int>(pid)];
        return std::clamp(v, r.minVal, r.maxVal);
    };
    // NaN and +/-Inf pass straight through std::clamp and would be serialized as `nan`/`inf`, tokens
    // the strict JSON reader rejects on the next start (the whole config would be discarded).
    // Replace any non-finite value with the field's factory default before clamping.
    const AppConfig appDefaults{};
    const SavedProfile profileDefaults{};
    auto finiteOr = [](float v, float fallback) { return std::isfinite(v) ? v : fallback; };
    cfg.arrowSize         = clampParam(finiteOr(cfg.arrowSize, appDefaults.arrowSize), ParamId::ArrowSize);
    cfg.trailWidth        = clampParam(finiteOr(cfg.trailWidth, appDefaults.trailWidth), ParamId::TrailWidth);
    cfg.trailDurationMs   = clampParam(finiteOr(cfg.trailDurationMs, appDefaults.trailDurationMs), ParamId::TrailDurationMs);
    cfg.trailOpacity      = std::clamp(finiteOr(cfg.trailOpacity, appDefaults.trailOpacity), 0.05f, 1.0f);
    cfg.arrowOpacity      = std::clamp(finiteOr(cfg.arrowOpacity, appDefaults.arrowOpacity), 0.2f, 1.0f);
    cfg.morphStartSpeed   = clampParam(finiteOr(cfg.morphStartSpeed, appDefaults.morphStartSpeed), ParamId::MorphStartSpeed);
    cfg.morphFullSpeed    = std::clamp(finiteOr(cfg.morphFullSpeed, appDefaults.morphFullSpeed), cfg.morphStartSpeed + 120.0f,
                                       kParamRanges[static_cast<int>(ParamId::MorphFullSpeed)].maxVal);
    cfg.morphInMs         = clampParam(finiteOr(cfg.morphInMs, appDefaults.morphInMs), ParamId::MorphInMs);
    cfg.morphOutMs        = clampParam(finiteOr(cfg.morphOutMs, appDefaults.morphOutMs), ParamId::MorphOutMs);
    cfg.glowStrength      = std::clamp(finiteOr(cfg.glowStrength, appDefaults.glowStrength), 0.0f, 1.0f);
    cfg.glowWidth         = std::clamp(finiteOr(cfg.glowWidth, appDefaults.glowWidth), 0.30f, 3.00f);
    cfg.shadowOpacity     = std::clamp(finiteOr(cfg.shadowOpacity, appDefaults.shadowOpacity), 0.0f, 1.0f);
    cfg.shadowBlur        = std::clamp(finiteOr(cfg.shadowBlur, appDefaults.shadowBlur), 0.40f, 2.50f);
    cfg.clickPulseStrength = std::clamp(finiteOr(cfg.clickPulseStrength, appDefaults.clickPulseStrength), 0.30f, 2.50f);
    cfg.autoHideDelaySec  = clampParam(finiteOr(cfg.autoHideDelaySec, appDefaults.autoHideDelaySec), ParamId::AutoHideDelaySec);
    cfg.maxTrailNodes     = std::clamp(cfg.maxTrailNodes, 12, 128);
    cfg.remoteCursorScale = std::clamp(finiteOr(cfg.remoteCursorScale, appDefaults.remoteCursorScale), 0.20f, 2.50f);
    cfg.customSkinOffsetX = clampParam(finiteOr(cfg.customSkinOffsetX, appDefaults.customSkinOffsetX), ParamId::CustomSkinOffsetX);
    cfg.customSkinOffsetY = clampParam(finiteOr(cfg.customSkinOffsetY, appDefaults.customSkinOffsetY), ParamId::CustomSkinOffsetY);
    cfg.shakeMaxScale     = clampParam(finiteOr(cfg.shakeMaxScale, appDefaults.shakeMaxScale), ParamId::ShakeMaxScale);
    cfg.realInvertCursor  = (cfg.invertMode != InvertMode::Off);
    if (cfg.realInvertCursor) {
        cfg.rainbowCursor = false;
    }
    if (cfg.basePreset == ThemePreset::Custom) {
        cfg.basePreset = ThemePreset::Invert;
    }
    auto clampProfile = [&](SavedProfile& sp) {
        if (!sp.valid) return;
        if (sp.basePreset == ThemePreset::Custom) sp.basePreset = ThemePreset::Invert;
        sp.arrowSize         = clampParam(finiteOr(sp.arrowSize, profileDefaults.arrowSize), ParamId::ArrowSize);
        sp.arrowOpacity      = std::clamp(finiteOr(sp.arrowOpacity, profileDefaults.arrowOpacity), 0.2f, 1.0f);
        sp.glowStrength      = std::clamp(finiteOr(sp.glowStrength, profileDefaults.glowStrength), 0.0f, 1.0f);
        sp.glowWidth         = std::clamp(finiteOr(sp.glowWidth, profileDefaults.glowWidth), 0.30f, 3.00f);
        sp.shadowOpacity     = std::clamp(finiteOr(sp.shadowOpacity, profileDefaults.shadowOpacity), 0.0f, 1.0f);
        sp.shadowBlur        = std::clamp(finiteOr(sp.shadowBlur, profileDefaults.shadowBlur), 0.40f, 2.50f);
        sp.clickPulseStrength = std::clamp(finiteOr(sp.clickPulseStrength, profileDefaults.clickPulseStrength), 0.30f, 2.50f);
        sp.trailWidth        = clampParam(finiteOr(sp.trailWidth, profileDefaults.trailWidth), ParamId::TrailWidth);
        sp.trailDurationMs   = clampParam(finiteOr(sp.trailDurationMs, profileDefaults.trailDurationMs), ParamId::TrailDurationMs);
        sp.trailOpacity      = std::clamp(finiteOr(sp.trailOpacity, profileDefaults.trailOpacity), 0.05f, 1.0f);
        sp.morphStartSpeed   = clampParam(finiteOr(sp.morphStartSpeed, profileDefaults.morphStartSpeed), ParamId::MorphStartSpeed);
        sp.morphFullSpeed    = std::clamp(finiteOr(sp.morphFullSpeed, profileDefaults.morphFullSpeed), sp.morphStartSpeed + 120.0f,
                                          kParamRanges[static_cast<int>(ParamId::MorphFullSpeed)].maxVal);
        sp.morphInMs         = clampParam(finiteOr(sp.morphInMs, profileDefaults.morphInMs), ParamId::MorphInMs);
        sp.morphOutMs        = clampParam(finiteOr(sp.morphOutMs, profileDefaults.morphOutMs), ParamId::MorphOutMs);
        sp.maxTrailNodes     = std::clamp(sp.maxTrailNodes, 12, 128);
        sp.customSkinOffsetX = clampParam(finiteOr(sp.customSkinOffsetX, profileDefaults.customSkinOffsetX), ParamId::CustomSkinOffsetX);
        sp.customSkinOffsetY = clampParam(finiteOr(sp.customSkinOffsetY, profileDefaults.customSkinOffsetY), ParamId::CustomSkinOffsetY);
        sp.shakeMaxScale     = clampParam(finiteOr(sp.shakeMaxScale, profileDefaults.shakeMaxScale), ParamId::ShakeMaxScale);
        sp.realInvertCursor  = (sp.invertMode != InvertMode::Off);
        if (sp.realInvertCursor) sp.rainbowCursor = false;
    };
    clampProfile(cfg.savedProfile);
    for (auto& up : cfg.userPresets) {
        clampProfile(up);
    }
    cfg.hideSystemArrow = true;
    cfg.directionalRecovery = true;
}

std::string ConfigManager::VkToHotkeyName(UINT vk) {
    if (vk >= 'A' && vk <= 'Z') return std::string(1, static_cast<char>(vk));
    if (vk >= '0' && vk <= '9') return std::string(1, static_cast<char>(vk));
    if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(static_cast<int>(vk - VK_F1 + 1));
    for (const auto& entry : kSpecialKeys) {
        if (entry.vk == vk) return entry.name;
    }
    return {};
}

bool ConfigManager::ParseHotkeySpec(const std::string& spec, UINT& outMods, UINT& outVk) {
    outMods = 0;
    outVk = 0;
    std::string trimmed = Trim(spec);
    if (trimmed.empty()) return false;
    std::string low = ToLower(trimmed);
    if (low == "none" || low == "off" || low == "disabled") return false;

    size_t start = 0;
    int primaryCount = 0;
    while (true) {
        size_t plus = trimmed.find('+', start);
        std::string rawTok = (plus == std::string::npos) ? trimmed.substr(start) : trimmed.substr(start, plus - start);
        std::string t = ToLower(Trim(rawTok));
        if (t.empty()) return false; // Reject empty segments like "Ctrl++M" or leading/trailing "+"

        if (t == "ctrl" || t == "control") {
            outMods |= MOD_CONTROL;
        } else if (t == "alt") {
            outMods |= MOD_ALT;
        } else if (t == "shift") {
            outMods |= MOD_SHIFT;
        } else if (t == "win" || t == "meta" || t == "super") {
            outMods |= MOD_WIN;
        } else {
            UINT vk = 0;
            if (t.size() == 1 && ((t[0] >= 'a' && t[0] <= 'z') || (t[0] >= '0' && t[0] <= '9'))) {
                vk = static_cast<UINT>(std::toupper(static_cast<unsigned char>(t[0])));
            } else if (t.size() >= 2 && t[0] == 'f') {
                bool allDigits = true;
                for (size_t i = 1; i < t.size(); ++i) {
                    if (t[i] < '0' || t[i] > '9') { allDigits = false; break; }
                }
                if (allDigits) {
                    try {
                        int fnum = std::stoi(t.substr(1));
                        if (fnum >= 1 && fnum <= 24) {
                            vk = static_cast<UINT>(VK_F1 + (fnum - 1));
                        }
                    } catch (...) {}
                }
            } else {
                for (const auto& entry : kSpecialKeys) {
                    if (t == entry.lower || (entry.alias && t == entry.alias)) {
                        vk = entry.vk;
                        break;
                    }
                }
            }
            if (vk == 0) return false; // Strictly reject typos like "Crtl+M"!
            if (++primaryCount > 1) return false;
            outVk = vk;
        }

        if (plus == std::string::npos) break;
        start = plus + 1;
    }

    if (outVk == 0) return false;
    const bool isFn = (outVk >= VK_F1 && outVk <= VK_F24);
    if (outMods == 0 && !isFn) return false; // Require at least one modifier for non-F keys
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

bool ConfigManager::Save(bool forceOverwrite) {
    if (autoSavePaused_ && !forceOverwrite) {
        lastSaveFailed_ = true;
        return false;
    }

    auto writeAtomic = [&](const std::wstring& dstPath) -> bool {
        const std::wstring tmpPath = dstPath + L".tmp." + std::to_wstring(GetCurrentProcessId());
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        ofs << std::fixed << std::setprecision(2);
        ofs << "{\n";
        ofs << "  \"language\": \"" << EscapeJsonString(config_.language) << "\",\n";
        ofs << "  \"preset\": \"" << PresetKeyName(config_.preset) << "\",\n";
        ofs << "  \"basePreset\": \"" << PresetKeyName(config_.basePreset) << "\",\n";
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
        ofs << "  \"realInvertCursor\": " << ((config_.invertMode != InvertMode::Off) ? "true" : "false") << ",\n";
        ofs << "  \"invertMode\": \"" << InvertModeKeyName(config_.invertMode) << "\",\n";
        ofs << "  \"rainbowCursor\": " << (config_.rainbowCursor ? "true" : "false") << ",\n";
        ofs << "  \"breathingEffect\": " << (config_.breathingEffect ? "true" : "false") << ",\n";
        ofs << "  \"pauseInFullscreen\": " << (config_.pauseInFullscreen ? "true" : "false") << ",\n";
        ofs << "  \"clickPulse\": " << (config_.clickPulse ? "true" : "false") << ",\n";
        ofs << "  \"clickPulseStrength\": " << config_.clickPulseStrength << ",\n";
        ofs << "  \"physicsMotionBlur\": " << (config_.physicsMotionBlur ? "true" : "false") << ",\n";
        ofs << "  \"shakeToLocate\": " << (config_.shakeToLocate ? "true" : "false") << ",\n";
        ofs << "  \"shakeMaxScale\": " << config_.shakeMaxScale << ",\n";
        ofs << "  \"cpuRendering\": " << (config_.cpuRendering ? "true" : "false") << ",\n";
        ofs << "  \"gpuAcceleration\": " << (config_.gpuAcceleration ? "true" : "false") << ",\n";
        ofs << "  \"excludeFromCapture\": " << (config_.excludeFromCapture ? "true" : "false") << ",\n";
        ofs << "  \"hardwareCursorMode\": " << (config_.hardwareCursorMode ? "true" : "false") << ",\n";
        ofs << "  \"autoHardwareCursorInRemote\": " << (config_.autoHardwareCursorInRemote ? "true" : "false") << ",\n";
        ofs << "  \"remoteCursorScale\": " << config_.remoteCursorScale << ",\n";
        ofs << "  \"enableHotkeys\": " << (config_.enableHotkeys ? "true" : "false") << ",\n";
        ofs << "  \"toggleHotkey\": \"" << EscapeJsonString(config_.toggleHotkey) << "\",\n";
        ofs << "  \"settingsHotkey\": \"" << EscapeJsonString(config_.settingsHotkey) << "\",\n";
        ofs << "  \"hideTrayIcon\": " << (config_.hideTrayIcon ? "true" : "false") << ",\n";
        ofs << "  \"capsLockIndicator\": " << (config_.capsLockIndicator ? "true" : "false") << ",\n";
        ofs << "  \"capsLockIndicatorPos\": \"" << CapsLockPosKeyName(config_.capsLockIndicatorPos) << "\",\n";
        ofs << "  \"glowStrength\": " << config_.glowStrength << ",\n";
        ofs << "  \"glowWidth\": " << config_.glowWidth << ",\n";
        ofs << "  \"shadowOpacity\": " << config_.shadowOpacity << ",\n";
        ofs << "  \"shadowBlur\": " << config_.shadowBlur << ",\n";
        ofs << "  \"sparkParticles\": " << (config_.sparkParticles ? "true" : "false") << ",\n";
        ofs << "  \"autoHideDelaySec\": " << config_.autoHideDelaySec << ",\n";
        ofs << "  \"maxTrailNodes\": " << config_.maxTrailNodes << ",\n";
        ofs << "  \"disabledProcesses\": [";
        for (size_t i = 0; i < config_.disabledProcesses.size(); ++i) {
            if (i > 0) ofs << ", ";
            ofs << "\"" << EscapeJsonString(config_.disabledProcesses[i]) << "\"";
        }
        ofs << "],\n";
        ofs << "  \"autoSaveConfig\": " << (config_.autoSaveConfig ? "true" : "false") << ",\n";
        ofs << "  \"uiTheme\": \"" << UiThemeModeKeyName(config_.uiTheme) << "\",\n";
        ofs << "  \"customColor\": \"" << EscapeJsonString(config_.customColorHex) << "\",\n";
        ofs << "  \"customAccent\": \"" << EscapeJsonString(config_.customAccentHex) << "\",\n";
        ofs << "  \"customGlowColor2\": \"" << EscapeJsonString(config_.customGlowColor2Hex) << "\",\n";
        ofs << "  \"customTrailColor\": \"" << EscapeJsonString(config_.customTrailHex) << "\",\n";
        ofs << "  \"customShadowColor\": \"" << EscapeJsonString(config_.customShadowHex) << "\",\n";
        ofs << "  \"customClickColor\": \"" << EscapeJsonString(config_.customClickColorHex) << "\",\n";
        ofs << "  \"customSkinPath\": \"" << EscapeJsonString(config_.customSkinPath) << "\",\n";
        ofs << "  \"customSkinOffsetX\": " << config_.customSkinOffsetX << ",\n";
        ofs << "  \"customSkinOffsetY\": " << config_.customSkinOffsetY;
        auto writeProfileBody = [&](const SavedProfile& sp, const char* ind, bool includeName) {
            if (includeName) {
                ofs << ind << "\"name\": \"" << EscapeJsonString(sp.name) << "\",\n";
            }
            ofs << ind << "\"basePreset\": \"" << PresetKeyName(sp.basePreset) << "\",\n";
            ofs << ind << "\"cursorStyle\": \"" << CursorStyleKeyName(sp.cursorStyle) << "\",\n";
            ofs << ind << "\"trailStyle\": \"" << TrailStyleKeyName(sp.trailStyle) << "\",\n";
            ofs << ind << "\"morphAnimation\": \"" << MorphAnimStyleKeyName(sp.morphAnimation) << "\",\n";
            ofs << ind << "\"enableTrail\": " << (sp.enableTrail ? "true" : "false") << ",\n";
            ofs << ind << "\"enableMorph\": " << (sp.enableMorph ? "true" : "false") << ",\n";
            ofs << ind << "\"realInvertCursor\": " << ((sp.invertMode != InvertMode::Off) ? "true" : "false") << ",\n";
            ofs << ind << "\"invertMode\": \"" << InvertModeKeyName(sp.invertMode) << "\",\n";
            ofs << ind << "\"rainbowCursor\": " << (sp.rainbowCursor ? "true" : "false") << ",\n";
            ofs << ind << "\"breathingEffect\": " << (sp.breathingEffect ? "true" : "false") << ",\n";
            ofs << ind << "\"speedColors\": " << (sp.speedColors ? "true" : "false") << ",\n";
            ofs << ind << "\"slashEffect\": " << (sp.slashEffect ? "true" : "false") << ",\n";
            ofs << ind << "\"sparkParticles\": " << (sp.sparkParticles ? "true" : "false") << ",\n";
            ofs << ind << "\"physicsMotionBlur\": " << (sp.physicsMotionBlur ? "true" : "false") << ",\n";
            ofs << ind << "\"clickPulse\": " << (sp.clickPulse ? "true" : "false") << ",\n";
            ofs << ind << "\"clickPulseStrength\": " << sp.clickPulseStrength << ",\n";
            ofs << ind << "\"shakeToLocate\": " << (sp.shakeToLocate ? "true" : "false") << ",\n";
            ofs << ind << "\"shakeMaxScale\": " << sp.shakeMaxScale << ",\n";
            ofs << ind << "\"arrowSize\": " << sp.arrowSize << ",\n";
            ofs << ind << "\"arrowOpacity\": " << sp.arrowOpacity << ",\n";
            ofs << ind << "\"glowStrength\": " << sp.glowStrength << ",\n";
            ofs << ind << "\"glowWidth\": " << sp.glowWidth << ",\n";
            ofs << ind << "\"shadowOpacity\": " << sp.shadowOpacity << ",\n";
            ofs << ind << "\"shadowBlur\": " << sp.shadowBlur << ",\n";
            ofs << ind << "\"trailWidth\": " << sp.trailWidth << ",\n";
            ofs << ind << "\"trailDurationMs\": " << sp.trailDurationMs << ",\n";
            ofs << ind << "\"trailOpacity\": " << sp.trailOpacity << ",\n";
            ofs << ind << "\"morphStartSpeed\": " << sp.morphStartSpeed << ",\n";
            ofs << ind << "\"morphFullSpeed\": " << sp.morphFullSpeed << ",\n";
            ofs << ind << "\"morphInMs\": " << sp.morphInMs << ",\n";
            ofs << ind << "\"morphOutMs\": " << sp.morphOutMs << ",\n";
            ofs << ind << "\"maxTrailNodes\": " << sp.maxTrailNodes << ",\n";
            ofs << ind << "\"customColor\": \"" << EscapeJsonString(sp.customColorHex) << "\",\n";
            ofs << ind << "\"customAccent\": \"" << EscapeJsonString(sp.customAccentHex) << "\",\n";
            ofs << ind << "\"customGlowColor2\": \"" << EscapeJsonString(sp.customGlowColor2Hex) << "\",\n";
            ofs << ind << "\"customTrailColor\": \"" << EscapeJsonString(sp.customTrailHex) << "\",\n";
            ofs << ind << "\"customShadowColor\": \"" << EscapeJsonString(sp.customShadowHex) << "\",\n";
            ofs << ind << "\"customClickColor\": \"" << EscapeJsonString(sp.customClickColorHex) << "\",\n";
            ofs << ind << "\"customSkinPath\": \"" << EscapeJsonString(sp.customSkinPath) << "\",\n";
            ofs << ind << "\"customSkinOffsetX\": " << sp.customSkinOffsetX << ",\n";
            ofs << ind << "\"customSkinOffsetY\": " << sp.customSkinOffsetY << "\n";
        };
        if (config_.savedProfile.valid) {
            ofs << ",\n  \"savedProfile\": {\n";
            writeProfileBody(config_.savedProfile, "    ", false);
            ofs << "  }";
        }
        if (!config_.userPresets.empty()) {
            ofs << ",\n  \"userPresets\": [\n";
            for (size_t i = 0; i < config_.userPresets.size(); ++i) {
                ofs << "    {\n";
                writeProfileBody(config_.userPresets[i], "      ", true);
                ofs << "    }" << (i + 1 < config_.userPresets.size() ? ",\n" : "\n");
            }
            ofs << "  ]";
        }
        for (const auto& [uk, uv] : unknownTopFields_) {
            ofs << ",\n  \"" << EscapeJsonString(uk) << "\": " << uv;
        }
        ofs << "\n}\n";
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

    // ResolveConfigPath chooses portable vs installed storage once. A transient
    // write failure must not replace a different installation's config in AppData.
    lastSaveFailed_ = !writeAtomic(path_);
    if (lastSaveFailed_) return false;
    autoSavePaused_ = false;
    hotReloadFailCount_ = 0;
    hasFailedWriteTime_ = false;
    TouchWriteTime(); // Includes tray writes and explicit retries, not just panel edits.
    return true;
}

bool ConfigManager::PollHotReload() {
    FILETIME ft{};
    if (!GetFileLastWriteTime(path_, ft)) return false;

    const bool changedFromLastGood = (!hasWriteTime_ || CompareFileTime(&ft, &lastWriteTime_) != 0);
    if (!changedFromLastGood) return false;

    // If this exact broken file timestamp already failed 3 brief retries, wait until the user edits it again.
    if (hasFailedWriteTime_ && CompareFileTime(&ft, &failedWriteTime_) == 0 && hotReloadFailCount_ >= 3) {
        return false;
    }

    if (Load()) {
        lastWriteTime_ = ft;
        hasWriteTime_ = true;
        return true;
    }

    if (!hasFailedWriteTime_ || CompareFileTime(&ft, &failedWriteTime_) != 0) {
        failedWriteTime_ = ft;
        hasFailedWriteTime_ = true;
        hotReloadFailCount_ = 1;
    } else {
        ++hotReloadFailCount_;
    }
    return false;
}

bool ConfigManager::SetPreset(ThemePreset preset) {
    config_.ApplyPreset(preset);
    ClampConfig(config_);
    return Save();
}

bool ConfigManager::SetCursorStyle(CursorStyle style) {
    config_.cursorStyle = style;
    config_.SyncPresetFromValues();
    return Save();
}

bool ConfigManager::SetTrailStyle(TrailStyle style) {
    if (!config_.enableTrail) return true; // Subordinate trail choice is ignored while trail is disabled
    config_.trailStyle = style;
    config_.SyncPresetFromValues();
    return Save();
}

bool ConfigManager::SetMorphAnimation(MorphAnimStyle style) {
    if (!config_.enableMorph) return true; // Subordinate morph choice is ignored while morph is disabled
    config_.morphAnimation = style;
    config_.SyncPresetFromValues();
    return Save();
}

bool ConfigManager::SetAutoHideDelaySec(float sec) {
    config_.autoHideDelaySec = std::clamp(sec, 0.0f, kParamRanges[static_cast<int>(ParamId::AutoHideDelaySec)].maxVal);
    return Save();
}

bool ConfigManager::UpdateConfig(const AppConfig& cfg, bool saveToDisk, bool forceOverwrite) {
    config_ = cfg;
    ClampConfig(config_);
    return !saveToDisk || Save(forceOverwrite);
}

void AppConfig::RestoreDefaults() {
    AppConfig defaults;
    defaults.language = std::move(language);
    defaults.autoSaveConfig = autoSaveConfig;
    defaults.uiTheme = uiTheme;
    defaults.savedProfile = std::move(savedProfile);
    defaults.userPresets = std::move(userPresets);
    *this = std::move(defaults);
}

bool ConfigManager::ResetToDefaults() {
    config_.RestoreDefaults();
    ClampConfig(config_);
    return Save();
}

} // namespace fc
