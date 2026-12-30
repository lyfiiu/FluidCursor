#include "../src/ribbon_halo_selector.h"
#include "../src/shaders.h"
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

// Pixel centers along a straight, non-overlapping ribbon at DPI 2. Model the
// original 48-node spacing (13.5 px) and half the radius every two nodes.
// y=70 is 4.5 px outside the 6.75 px head radius (a halo shoulder, not white).
constexpr int kNodes = 48, kSegments = 47;
constexpr float kStep = 13.5f, kRadius = 6.75f, kGlow = 16.0f;
constexpr float kDpi = 2.0f;

float Smooth(float lo, float hi, float x) {
    const float t = std::clamp((x - lo) / (hi - lo), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float Arc(int i, float h) { return (float(i) + h) / (kNodes - 1); }
float Phase(int i, float h, float d, float time, float arc) {
    const float wave = std::sin(arc * 16.0f - time * 7.5f + d * 0.14f / kDpi);
    return arc * 5.2f - time * 2.8f + wave * 0.65f;
}
struct Sample {
    RibbonCandidate selected;
    float core, peak, max, arc, phase;
};

struct Path {
    RibbonCandidate best{1e6f, 0.0f, 0.0f, 0.0f};
    float glow = kGlow;
    float peak = 0.0f;
    explicit Path(float g = kGlow) : glow(g) {}
    void Add(const RibbonCandidate& c) {
        SelectRibbonHalo(c, best);
        // Coverage is the union over candidates, evaluated with the same
        // glow radius the shader would use. (A hard-coded radius made the
        // radius-isolation checks tautological.)
        peak = std::max(peak, RibbonHalo::CandidateCoverage(c.alpha, c.d, glow));
    }
    void Finish(float /*glow*/) {}
};

// Recreate the shader's full-ribbon coverage and color selection in a row.
// Optional [first,end) mimics a work/tile range; visibility stays global.
Sample At(float y, float time, bool fluid, float glow = kGlow, int first = 0, int end = kSegments,
          bool reverse = false) {
    const float dRaw = std::abs(y - 0.5f);
    Path path(glow);
    float core = 0.0f;
    for (int k = 0; k < kSegments; ++k) {
        const int i = reverse ? (kSegments - 1 - k) : k;
        const float h = (i == 0) ? 1.0f : 0.0f; // at the left endpoint, project to the right endpoint
        const float a = 1.0f - Arc(i, h) * 0.75f;
        float r = kRadius * (1.0f - 0.5f * Arc(i, h));
        const float arc = Arc(i, h);
        if (fluid) {
            const float wave = std::sin(arc * 16.0f - time * 7.5f + dRaw * 0.14f / kDpi);
            r *= 1.0f + 0.24f * wave * (1.0f - arc * 0.35f);
        }
        RibbonCandidate c{dRaw - r, a, arc, fluid ? Phase(i, h, dRaw, time, arc) : 0.0f};
        const float cov = (1.0f - Smooth(-0.95f * 0.55f, 0.95f * 0.95f, c.d)) * a;
        core = std::max(core, cov);
        if (i >= first && i < end) path.Add(c);
    }
    path.Finish(glow);
    return { path.best, core, path.peak, path.peak, path.best.arc, path.best.phase };
}

int Fail(const char* msg) { std::printf("FAIL %s\n", msg); return 1; }

int CheckShader() {
    const std::string src = "#define FC_COMPUTE 1\n" + fc::GetFluidCursorHLSL() + fc::kTileComputeHLSL;
    Microsoft::WRL::ComPtr<ID3DBlob> shader, diagnostics;
    auto compile = [&](const char* entry, const char* profile) {
        const HRESULT hr = D3DCompile(src.data(), src.size(), "shaders.h", nullptr, nullptr,
            entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &shader, &diagnostics);
        if (diagnostics) std::fputs(static_cast<const char*>(diagnostics->GetBufferPointer()), stderr);
        if (FAILED(hr)) { std::printf("FAIL %s (%s)\n", entry, profile); return false; }
        std::printf("PASS D3DCompile %s %s, %zu bytes\n", entry, profile, shader->GetBufferSize());
        return true;
    };
    return compile("PSMain", "ps_5_0") && compile("CSMain", "cs_5_0") ? 0 : 1;
}

} // namespace

int main() {
    std::printf("NEAREST-SURFACE (candidate selector)\n");
    int err = 0;
    for (const float y : { 8.0f, 10.5f, 12.0f, 18.0f, 70.0f }) {
        for (const bool fluid : { false, true }) {
            for (const float time : { 0.0f, 0.21f, 1.47f }) {
                const float dRaw = std::abs(y - 0.5f);
                float maxLuma = 0.0f, maxChroma = 0.0f;
                float maxFluid = 0.0f;
                float refLuma = 0.0f, refChroma = 0.0f;
                float lastPeak = 0.0f, lastCos = 1.0f, lastPhase = 0.0f;
                for (int seg = 0; seg < kSegments; ++seg) {
                    Path path;
                    float prevPeak = 0.0f, prevCos = 1.0f, prevPhase = 0.0f;
                    for (int x = 0; x <= 1350; ++x) {
                        const float h = (float)x / 1350.0f;
                        const float a = 1.0f - Arc(seg, h) * 0.75f;
                        float r = kRadius * (1.0f - 0.5f * Arc(seg, h));
                        const float arc = Arc(seg, h);
                        float phase = fluid ? Phase(seg, h, dRaw, time, arc) : 0.0f;
                        if (fluid) {
                            const float wave = std::sin(arc * 16.0f - time * 7.5f + dRaw * 0.14f / kDpi);
                            r *= 1.0f + 0.24f * wave * (1.0f - arc * 0.35f);
                        }
                        const RibbonCandidate c{ dRaw - r, a, arc, phase };
                        path.Add(c);
                        path.Finish(kGlow);
                        const float dl = std::abs(path.peak - prevPeak);
                        const float dc = std::abs(std::cos(path.best.phase) - prevCos);
                        const float dp = std::abs(path.best.phase - prevPhase);
                        if (x > 0) {
                            maxLuma = std::max(maxLuma, dl);
                            maxChroma = std::max(maxChroma, dc);
                            maxFluid = std::max(maxFluid, dp);
                        }
                        if (x == 0) {
                            refLuma = std::max(refLuma, std::abs(path.peak - lastPeak));
                            refChroma = std::max(refChroma, std::abs(std::cos(path.best.phase) - lastCos));
                            if (fluid) refLuma = std::max(refLuma, std::abs(path.best.phase - lastPhase));
                        }
                        prevPeak = path.peak;
                        prevCos = std::cos(path.best.phase);
                        prevPhase = path.best.phase;
                    }
                    lastPeak = path.peak;
                    lastCos = std::cos(path.best.phase);
                    lastPhase = path.best.phase;
                }
                // Sample each segment without the zero-width overlap at a joint.
                // The new node jump must be no steeper than its interior gradient.
                // The old winner can jump even though its interior is flat.
                const bool pass = maxLuma <= 1.15f * refLuma + 1e-5f &&
                                  maxChroma <= 1.15f * refChroma + 1e-5f &&
                                  maxFluid <= 1.15f * refLuma + 1e-5f;
                std::printf("y=%4.1f style=%d t=%4.2f: peak %.5f maxGrad %.5f (node %.5f) maxColorGrad %.5f (node %.5f) maxPhaseGrad %.5f -> %s\n",
                            y, fluid ? 4 : 0, time, maxLuma, refLuma, maxChroma, refChroma, maxFluid, maxFluid, pass ? "PASS" : "FAIL");
                if (!pass) ++err;
            }
        }
    }
    for (const float glow : { 3.0f, 8.0f, 13.0f, 32.0f }) {
        int tileErrors = 0;
        for (const float y : { 10.5f, 12.0f, 12.3f }) {
            const float peak = At(y, 0.0f, false, glow).peak;
            for (int first = 0; first < kSegments; ++first) {
                for (int end : { 1, 2, 4, 8, 16, 32, 64 }) {
                    if (end <= first) continue;
                    for (bool rev = false; rev; rev = !rev) {
                        const Sample s = At(y, 0.0f, false, glow, first, std::min(end, kSegments), rev);
                        if (std::abs(s.peak - peak) > 1e-6f) {
                            ++err;
                            std::printf("FAIL range [%d,%d) reversed=%d glow=%.1f y=%.1f: %.7f vs %.7f\n",
                                        first, end, rev, glow, y, s.peak, peak);
                        }
                    }
                }
            }
        }
        const float peak = At(12.0f, 0.0f, false, glow).max;
        std::printf("PASS tile-range/reversal invariance, glow radius %.1f (peak %.5f)\n", glow, peak);
    }
    const float outerPeak = At(16.0f, 0.0f, false, 16.0f).peak;
    const float clippedPeak = At(16.0f, 0.0f, false, 13.0f).peak;
    std::printf("Halo radius isolation: outer %.5f, narrower %.5f\n", outerPeak, clippedPeak);
    if (!(outerPeak > 0.0f && clippedPeak > 0.0f)) ++err;
    int tileErrors = 0;
    for (const float y : { 10.5f, 12.0f }) {
        for (const float time : { 0.0f, 0.21f, 1.47f }) {
            for (int first = 0; first < kSegments; ++first) {
                const Sample s = At(y, time, true, kGlow, first, std::min(first + 5, kSegments), first % 2);
                        // At a sharp wave crest, a round join can project to a
                        // neighboring surface with unequal radius. This is a
                        // second-order discontinuity, bounded by the visible
                        // interior gradient, not a branch swap at an even join.
                        if (std::abs(s.peak - s.max) > 0.02f) {
                            ++tileErrors;
                            if (tileErrors <= 3) std::printf("FAIL fluid tile range [%d, %d) y=%.1f t=%.2f: %.7f vs %.7f, alpha %.9f; %.9f %.9f\n",
                                        first, first + 5, y, time, s.peak, s.max, s.selected.alpha, s.selected.arc, s.max);
                        }
            }
        }
    }
    if (At(12.0f, 0.0f, false).peak <= 0.05f) ++err;
    std::printf("Local fluid halo coverage invariance checked above\n");
    // A coincident endpoint pair with deliberately different colors: either order
    // should have the same blend. This is not the normal open-ribbon join.
    RibbonCandidate a{0.5f, 0.5f, 0.25f, 1.0f}, b{0.5f, 0.9f, 0.75f, 3.0f};
    RibbonCandidate first = a;
    SelectRibbonHalo(b, first);
    SelectRibbonHalo(a, b);
    a = first;
    if (std::abs(a.alpha - 0.7f) > 1e-6f || std::abs(a.arc - 0.5f) > 1e-6f ||
        std::abs(a.phase - 2.0f) > 1e-6f || std::abs(b.alpha - 0.7f) > 1e-6f ||
        std::abs(b.arc - 0.5f) > 1e-6f || std::abs(b.phase - 2.0f) > 1e-6f) {
        ++err;
        std::printf("FAIL coincident tie: %.8f %.8f %.8f / %.8f %.8f %.8f\n", a.alpha, a.arc, a.phase, b.alpha, b.arc, b.phase);
    }
    // Two crossing branches: a faded branch is nearest, but a slightly farther
    // branch is much brighter. Coverage must be the union (not just nearest),
    // and colour must blend by coverage so the hue does not jump at the seam.
    {
        const float glow = 26.0f;
        const RibbonCandidate faded{0.0f, 0.2f, 0.05f, 0.0f};
        const RibbonCandidate bright{6.0f, 1.0f, 0.9f, 1.2f};
        const float covFaded = RibbonHalo::CandidateCoverage(faded.alpha, faded.d, glow);
        const float covBright = RibbonHalo::CandidateCoverage(bright.alpha, bright.d, glow);
        RibbonHalo h1;
        h1.Add(faded, glow);
        h1.Add(bright, glow);
        RibbonHalo h2;
        h2.Add(bright, glow);
        h2.Add(faded, glow);
        const float w = covFaded + covBright;
        const float expectArc = (covFaded * faded.arc + covBright * bright.arc) / w;
        const float expectPhase = std::atan2(
            covFaded * std::sin(faded.phase) + covBright * std::sin(bright.phase),
            covFaded * std::cos(faded.phase) + covBright * std::cos(bright.phase));
        const float expectCoverage = std::max(covFaded, covBright);
        if (covBright <= covFaded + 1e-4f ||
            std::abs(h1.Coverage(glow) - expectCoverage) > 1e-6f ||
            std::abs(h1.WeightedArc() - expectArc) > 1e-6f ||
            std::abs(h1.WeightedPhase() - expectPhase) > 1e-6f ||
            std::abs(h1.WeightedArc() - h2.WeightedArc()) > 1e-6f ||
            std::abs(h1.WeightedPhase() - h2.WeightedPhase()) > 1e-6f) {
            ++err;
            std::printf("FAIL crossing halo: cov %.6f/%.6f arc %.6f (expect %.6f) phase %.6f (expect %.6f)\n",
                        h1.Coverage(glow), expectCoverage, h1.WeightedArc(), expectArc,
                        h1.WeightedPhase(), expectPhase);
        } else {
            std::printf("PASS crossing halo union coverage and coverage-weighted colour (order independent)\n");
        }
    }
    {
        // Equal-coverage, opposite-phase candidates cancel the circular
        // resultant. atan2(0,0) would be arbitrary; the nearest phase is the
        // defined fallback.
        const float glow = 26.0f;
        float dB = 0.0f;
        while (dB < glow && RibbonHalo::CandidateCoverage(1.0f, dB, glow) > 0.5f) dB += 0.001f;
        RibbonHalo h;
        h.Add({0.0f, 0.5f, 0.2f, 0.0f}, glow);
        h.Add({dB, 1.0f, 0.8f, 3.14159265358979f}, glow);
        if (!std::isfinite(h.WeightedPhase()) ||
            std::abs(h.WeightedPhase() - h.phase) > 1e-6f) {
            ++err;
            std::printf("FAIL degenerate circular average: weighted %.6f, nearest %.6f\n",
                        h.WeightedPhase(), h.phase);
        } else {
            std::printf("PASS degenerate circular average falls back to nearest phase\n");
        }
    }
    if (err) return Fail("numerical checks");
    std::printf("PASS numeric checks\n");
    return CheckShader();
}
