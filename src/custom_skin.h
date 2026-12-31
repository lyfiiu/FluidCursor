#pragma once

#include "cursor_guard.h"
#include "sdf_rasterizer.h"

#include <Windows.h>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace fc {

struct SkinFrame {
    int width = 0;
    int height = 0;
    int hotX = 0;
    int hotY = 0;
    float durationSec = 0.05f;
    std::vector<uint8_t> premulBgra; // width * height * 4 premultiplied BGRA
};

struct SkinSlot {
    std::vector<SkinFrame> frames;
    float totalDurationSec = 0.0f;
};

// Loads user-supplied .cur, .ani (animated RIFF ACON), or .png cursor skins.
// When given a single file inside a cursor-pack folder (e.g. Bibata / W11-CC),
// automatically discovers sibling cursor files for all 16 standard Windows shapes.
class CustomSkinManager {
public:
    static constexpr size_t kSlotCount = CursorGuard::kSlotCount;

    bool LoadFromPath(const std::wstring& path);
    void Clear();

    bool IsLoaded() const { return loaded_; }
    const std::wstring& LoadedPath() const { return loadedPath_; }
    bool IsAnimated(CursorShape shape) const;

    // timeSec is the unwrapped wall clock: frames wrap on the skin's own total
    // duration, so this clock must not be wrapped by the shader animation period.
    const SkinFrame* SampleFrame(CursorShape shape, double timeSec) const;

    // Premultiplied bilinear composite of a skin frame onto a 32bpp BGRA RasterTarget.
    static void CompositeFrame(
        const RasterTarget& target,
        const SkinFrame& frame,
        float headX,
        float headY,
        float targetSizePx,
        float opacity);

private:
    bool LoadSingleFile(const std::wstring& filePath, SkinSlot& outSlot);
    bool LoadCurFile(const std::wstring& filePath, SkinSlot& outSlot);
    bool LoadAniFile(const std::wstring& filePath, SkinSlot& outSlot);
    bool LoadPngFile(const std::wstring& filePath, SkinSlot& outSlot);

    bool loaded_ = false;
    std::wstring loadedPath_;
    SkinSlot fallbackSlot_{};
    std::array<SkinSlot, kSlotCount> slots_{};
};

} // namespace fc
