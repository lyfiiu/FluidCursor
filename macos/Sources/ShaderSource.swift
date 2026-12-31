import Foundation

let kShaderSource = """
#include <metal_stdlib>
using namespace metal;

struct VOut {
    float4 pos [[position]];
};

vertex VOut vs_main(uint vid [[vertex_id]]) {
    float2 p;
    p.x = (vid == 1) ? 3.0f : -1.0f;
    p.y = (vid == 2) ? 3.0f : -1.0f;
    VOut o;
    o.pos = float4(p, 0.0f, 1.0f);
    return o;
}

inline float sat(float x) { return clamp(x, 0.0f, 1.0f); }
inline float3 sat(float3 x) { return clamp(x, 0.0f, 1.0f); }

inline float smin(float a, float b, float k) {
    if (k <= 1e-4f) return min(a, b);
    float h = max(k - abs(a - b), 0.0f) / k;
    return min(a, b) - h * h * k * 0.25f;
}

inline float smax(float a, float b, float k) {
    return -smin(-a, -b, k);
}

inline float sdSegment(float2 p, float2 a, float2 b) {
    float2 pa = p - a;
    float2 ba = b - a;
    float h = sat(dot(pa, ba) / max(dot(ba, ba), 1e-6f));
    return length(pa - ba * h);
}

inline float sdRoundedBox(float2 p, float2 b, float r) {
    float2 q = abs(p) - b + r;
    return min(max(q.x, q.y), 0.0f) + length(max(q, 0.0f)) - r;
}

inline float sdTriangle(float2 p, float2 p0, float2 p1, float2 p2) {
    float2 e0 = p1 - p0;
    float2 e1 = p2 - p1;
    float2 e2 = p0 - p2;

    float2 v0 = p - p0;
    float2 v1 = p - p1;
    float2 v2 = p - p2;

    float2 pq0 = v0 - e0 * sat(dot(v0, e0) / max(dot(e0, e0), 1e-6f));
    float2 pq1 = v1 - e1 * sat(dot(v1, e1) / max(dot(e1, e1), 1e-6f));
    float2 pq2 = v2 - e2 * sat(dot(v2, e2) / max(dot(e2, e2), 1e-6f));

    float crossArea = e0.x * e2.y - e0.y * e2.x;
    float s = (crossArea >= 0.0f) ? 1.0f : -1.0f;
    float2 d = min(
        min(float2(dot(pq0, pq0), s * (v0.x * e0.y - v0.y * e0.x)),
            float2(dot(pq1, pq1), s * (v1.x * e1.y - v1.y * e1.x))),
        float2(dot(pq2, pq2), s * (v2.x * e2.y - v2.y * e2.x)));

    float inside = (d.y > 0.0f) ? -1.0f : 1.0f;
    return sqrt(max(d.x, 0.0f)) * inside;
}

// 0a: Skydive rounded stemless dart (Grow & Spin morph modes)
inline float sdSkydiveDart(float2 rel, float L, float rHead, float angle, float morph, float curveSpin, bool growMode) {
    float ca = cos(angle);
    float sa = sin(angle);
    float2 fwd = float2(ca, sa);
    float2 side = float2(-sa, ca);
    float2 pLocal = float2(dot(rel, fwd), dot(rel, side));

    float baseTipR = L * 0.100f;
    float baseW = L * 0.435f;
    float midPulse = sin(sat(morph) * M_PI_F);
    float targetHeadR = rHead * (1.0f - 0.12f * midPulse);

    float rCorner, ax, backX, halfW, asym, notchVis;
    if (growMode) {
        float grow = 1.0f - sat(morph);
        float gTip = smoothstep(0.04f, 0.72f, grow);
        float gLen = pow(smoothstep(0.02f, 0.88f, grow), 0.82f);
        float gWing = pow(smoothstep(0.06f, 0.90f, grow), 0.92f);
        float gCorner = smoothstep(0.04f, 0.68f, grow);
        rCorner = mix(targetHeadR, baseTipR, gCorner);
        ax = mix(0.0f, -baseTipR, gTip);
        backX = mix(0.0f, -(L - baseTipR), gLen);
        halfW = mix(0.0f, max(baseW - baseTipR, 0.5f), gWing);
        asym = 0.0f;
        notchVis = smoothstep(0.32f, 0.92f, grow);
    } else {
        float mWing = smoothstep(0.06f, 0.80f, morph);
        float mLen = smoothstep(0.08f, 0.88f, morph);
        float mCorner = smoothstep(0.18f, 0.88f, morph);
        float mMerge = smoothstep(0.32f, 0.96f, morph);
        rCorner = mix(baseTipR, targetHeadR, mCorner);
        float pivotX = mix(-L * 0.40f, 0.0f, mMerge);
        ax = mix(-baseTipR, pivotX, mLen);
        backX = mix(-(L - baseTipR), pivotX, mLen);
        halfW = mix(max(baseW - baseTipR, 0.5f), 0.0f, pow(mWing, 0.85f));
        asym = clamp(curveSpin, -1.0f, 1.0f) * midPulse * 0.18f;
        notchVis = 1.0f - smoothstep(0.05f, 0.52f, morph);
    }

    float2 A = float2(ax, 0.0f);
    float dSeg = sdSegment(pLocal, A, float2(backX, 0.0f)) - rCorner;
    float dTri = dSeg;
    if (halfW > 0.15f && abs(ax - backX) > 0.15f) {
        float2 B = float2(backX + asym * L * 0.08f, max(halfW * (1.0f + asym), 0.0f));
        float2 C = float2(backX - asym * L * 0.08f, -max(halfW * (1.0f - asym), 0.0f));
        float triRaw = sdTriangle(pLocal, A, B, C) - rCorner;
        dTri = mix(dSeg, triRaw, smoothstep(0.15f, 1.0f, halfW));
    }
    if (notchVis > 0.001f) {
        float notchPush = (1.0f - notchVis) * L * 0.72f;
        float2 notchCenter = float2(-(L * 1.18f + notchPush), 0.0f);
        float dNotch = length(pLocal - notchCenter) - L * 0.39f;
        dTri = smax(dTri, -dNotch, L * 0.09f);
    }
    return dTri;
}

// 0b: Classic pointed arrow with refined short stem
inline float sdClassicArrow(float2 rel, float L, float rHead, float angle, float morph, float curveSpin, bool growMode) {
    float ca = cos(angle);
    float sa = sin(angle);
    float2 fwd = float2(ca, sa);
    float2 side = float2(-sa, ca);
    float2 pLocal = float2(dot(rel, fwd), dot(rel, side));

    float baseTipR = L * 0.055f;
    float headLen = L * 0.82f;
    float baseW = L * 0.385f;
    float midPulse = sin(sat(morph) * M_PI_F);
    float targetHeadR = rHead * (1.0f - 0.12f * midPulse);

    float rCorner, ax, backX, halfW, asym, stemVis;
    if (growMode) {
        float grow = 1.0f - sat(morph);
        float gTip = smoothstep(0.04f, 0.72f, grow);
        float gLen = pow(smoothstep(0.02f, 0.88f, grow), 0.82f);
        float gWing = pow(smoothstep(0.06f, 0.90f, grow), 0.92f);
        float gCorner = smoothstep(0.04f, 0.68f, grow);
        rCorner = mix(targetHeadR, baseTipR, gCorner);
        ax = mix(0.0f, -baseTipR, gTip);
        backX = mix(0.0f, -(headLen - baseTipR), gLen);
        halfW = mix(0.0f, max(baseW - baseTipR, 0.5f), gWing);
        asym = 0.0f;
        stemVis = smoothstep(0.36f, 0.94f, grow);
    } else {
        float mWing = smoothstep(0.06f, 0.78f, morph);
        float mLen = smoothstep(0.08f, 0.88f, morph);
        float mCorner = smoothstep(0.18f, 0.88f, morph);
        float mMerge = smoothstep(0.32f, 0.96f, morph);
        rCorner = mix(baseTipR, targetHeadR, mCorner);
        float pivotX = mix(-L * 0.38f, 0.0f, mMerge);
        ax = mix(-baseTipR, pivotX, mLen);
        backX = mix(-(headLen - baseTipR), pivotX, mLen);
        halfW = mix(max(baseW - baseTipR, 0.5f), 0.0f, pow(mWing, 0.85f));
        asym = clamp(curveSpin, -1.0f, 1.0f) * midPulse * 0.15f;
        stemVis = 1.0f - smoothstep(0.04f, 0.54f, morph);
    }

    float2 A = float2(ax, 0.0f);
    float dSeg = sdSegment(pLocal, A, float2(backX, 0.0f)) - rCorner;
    float dTri = dSeg;
    if (halfW > 0.15f && abs(ax - backX) > 0.15f) {
        float2 B = float2(backX, max(halfW * (1.0f + asym), 0.0f));
        float2 C = float2(backX, -max(halfW * (1.0f - asym), 0.0f));
        float triRaw = sdTriangle(pLocal, A, B, C) - rCorner;
        dTri = mix(dSeg, triRaw, smoothstep(0.15f, 1.0f, halfW));
    }
    if (stemVis > 0.01f) {
        float stemEnd = mix(backX, -(L * 1.12f), stemVis);
        float stemR = L * 0.088f * stemVis;
        float dStem = sdSegment(pLocal, float2(backX * 0.78f, 0.0f), float2(stemEnd, 0.0f)) - stemR;
        dTri = smin(dTri, dStem, 0.045f * L * stemVis);
    }
    return dTri;
}

// 0c: osu! luminous ring + center precision dot
inline float sdOsuCursor(float2 rel, float L, float rHead, float morph, bool growMode) {
    float dist = length(rel);
    float ringR = L * 0.40f;
    float ringT = L * 0.078f;
    float dRest = min(abs(dist - ringR) - ringT, dist - L * 0.105f);
    if (morph <= 0.001f) return dRest;
    float midPulse = sin(sat(morph) * M_PI_F);
    float targetHeadR = rHead * (1.0f - 0.12f * midPulse);
    float dBall = dist - targetHeadR;
    if (growMode) {
        float grow = 1.0f - sat(morph);
        float curR = mix(max(targetHeadR * 0.45f, L * 0.08f), ringR, smoothstep(0.06f, 0.92f, grow));
        float curT = mix(targetHeadR * 0.55f, ringT, smoothstep(0.08f, 0.92f, grow));
        float curDotR = mix(targetHeadR * 0.72f, L * 0.105f, smoothstep(0.08f, 0.90f, grow));
        float dGrown = min(abs(dist - curR) - curT, dist - curDotR);
        return mix(dGrown, dBall, smoothstep(0.68f, 0.98f, morph));
    }
    return mix(dRest, dBall, smoothstep(0.06f, 0.82f, morph));
}

// 0d: Minimalist floating orb
inline float sdDotCursor(float2 rel, float L, float rHead, float angle, float morph, bool growMode) {
    float restR = L * 0.26f;
    float midPulse = sin(sat(morph) * M_PI_F);
    float rCur = mix(restR, rHead * (1.0f - 0.10f * midPulse), smoothstep(0.05f, 0.85f, morph));
    if (growMode) return length(rel) - rCur;
    float ca = cos(angle);
    float sa = sin(angle);
    float2 pLocal = float2(dot(rel, float2(ca, sa)), dot(rel, float2(-sa, ca)));
    return sdSegment(pLocal, float2(0.0f, 0.0f), float2(-midPulse * L * 0.24f, 0.0f)) - rCur;
}

// 0e: Folded origami paper plane dart
inline float sdPaperPlane(float2 rel, float L, float rHead, float angle, float morph, float curveSpin, bool growMode) {
    float ca = cos(angle);
    float sa = sin(angle);
    float2 pLocal = float2(dot(rel, float2(ca, sa)), dot(rel, float2(-sa, ca)));

    float baseTipR = L * 0.018f;
    float midPulse = sin(sat(morph) * M_PI_F);
    float targetHeadR = rHead * (1.0f - 0.12f * midPulse);

    float rCorner, tipX, wingX, innerX, keelX, wingYPos, wingYNeg, innerYPos, innerYNeg;
    if (growMode) {
        float grow = 1.0f - sat(morph);
        float gTip = smoothstep(0.04f, 0.72f, grow);
        float gLen = pow(smoothstep(0.02f, 0.88f, grow), 0.82f);
        float gWing = pow(smoothstep(0.06f, 0.90f, grow), 0.92f);
        float gCorner = smoothstep(0.04f, 0.68f, grow);
        rCorner = mix(targetHeadR, baseTipR, gCorner);
        tipX = mix(0.0f, -baseTipR, gTip);
        wingX = mix(0.0f, -(L * 1.04f - baseTipR), gLen);
        innerX = mix(0.0f, -(L * 0.80f - baseTipR), gLen);
        keelX = mix(0.0f, -(L * 0.96f - baseTipR), gLen);
        float wY = mix(0.0f, max(L * 0.46f - baseTipR, 0.5f), gWing);
        float iY = mix(0.0f, max(L * 0.10f - baseTipR * 0.45f, 0.15f), gWing);
        wingYPos = wY; wingYNeg = wY; innerYPos = iY; innerYNeg = iY;
    } else {
        float mWing = smoothstep(0.06f, 0.80f, morph);
        float mLen = smoothstep(0.08f, 0.88f, morph);
        float mCorner = smoothstep(0.18f, 0.88f, morph);
        float mMerge = smoothstep(0.32f, 0.96f, morph);
        rCorner = mix(baseTipR, targetHeadR, mCorner);
        float pivotX = mix(-L * 0.42f, 0.0f, mMerge);
        tipX = mix(-baseTipR, pivotX, mLen);
        wingX = mix(-(L * 1.04f - baseTipR), pivotX, mLen);
        innerX = mix(-(L * 0.80f - baseTipR), pivotX, mLen);
        keelX = mix(-(L * 0.96f - baseTipR), pivotX, mLen);
        float wScale = 1.0f - pow(mWing, 0.85f);
        float asym = clamp(curveSpin, -1.0f, 1.0f) * midPulse * 0.16f;
        float baseWY = max(L * 0.46f - baseTipR, 0.5f) * wScale;
        float baseIY = max(L * 0.10f - baseTipR * 0.45f, 0.15f) * wScale;
        wingYPos = max(baseWY * (1.0f + asym), 0.0f);
        wingYNeg = max(baseWY * (1.0f - asym), 0.0f);
        innerYPos = max(baseIY * (1.0f + asym), 0.0f);
        innerYNeg = max(baseIY * (1.0f - asym), 0.0f);
    }

    float2 tipPt = float2(tipX, 0.0f);
    float2 keelPt = float2(keelX, 0.0f);
    float dSeg = sdSegment(pLocal, tipPt, keelPt) - rCorner;
    float maxWY = max(wingYPos, wingYNeg);
    float dBody = dSeg;
    if (maxWY > 0.15f && abs(tipX - wingX) > 0.15f) {
        float2 wL = float2(wingX, wingYPos);
        float2 iL = float2(innerX, innerYPos);
        float2 iR = float2(innerX, -innerYNeg);
        float2 wR = float2(wingX, -wingYNeg);
        float d1 = sdTriangle(pLocal, tipPt, wL, iL);
        float d2 = sdTriangle(pLocal, tipPt, iL, keelPt);
        float d3 = sdTriangle(pLocal, tipPt, keelPt, iR);
        float d4 = sdTriangle(pLocal, tipPt, iR, wR);
        float dPlane = min(min(d1, d2), min(d3, d4)) - rCorner;
        dBody = mix(dSeg, dPlane, smoothstep(0.15f, 1.0f, maxWY));
    }
    return dBody;
}

// 0f: Sharp electric zig-zag lightning bolt pointer
inline float sdLightningBolt(float2 rel, float L, float rHead, float angle, float morph, float curveSpin, bool growMode) {
    float ca = cos(angle);
    float sa = sin(angle);
    float2 pLocal = float2(dot(rel, float2(ca, sa)), dot(rel, float2(-sa, ca)));

    float baseTipR = L * 0.016f;
    float midPulse = sin(sat(morph) * M_PI_F);
    float targetHeadR = rHead * (1.0f - 0.12f * midPulse);

    float rCorner, lenScale, wScale, pivotX, asym;
    if (growMode) {
        float grow = 1.0f - sat(morph);
        rCorner = mix(targetHeadR, baseTipR, smoothstep(0.04f, 0.68f, grow));
        lenScale = pow(smoothstep(0.02f, 0.88f, grow), 0.82f);
        wScale = pow(smoothstep(0.06f, 0.90f, grow), 0.90f);
        pivotX = 0.0f;
        asym = 0.0f;
    } else {
        float mWing = smoothstep(0.06f, 0.80f, morph);
        float mLen = smoothstep(0.08f, 0.88f, morph);
        float mCorner = smoothstep(0.18f, 0.88f, morph);
        float mMerge = smoothstep(0.32f, 0.96f, morph);
        rCorner = mix(baseTipR, targetHeadR, mCorner);
        lenScale = 1.0f - mLen;
        wScale = 1.0f - pow(mWing, 0.85f);
        pivotX = mix(-L * 0.44f, 0.0f, mMerge);
        asym = clamp(curveSpin, -1.0f, 1.0f) * midPulse * 0.14f;
    }

    float tipX = mix(pivotX, -baseTipR, lenScale);
    float tailX = mix(pivotX, -(L * 1.06f - baseTipR), lenScale);
    float dSeg = sdSegment(pLocal, float2(tipX, 0.0f), float2(tailX, 0.0f)) - rCorner;

    float maxW = (L * 0.27f) * wScale;
    float dBody = dSeg;
    if (maxW > 0.15f && abs(tipX - tailX) > 0.15f) {
        float2 p0 = float2(tipX, 0.0f);
        float2 p1 = float2(mix(pivotX, -(L * 0.56f - baseTipR), lenScale), max((L * 0.27f - baseTipR) * wScale * (1.0f + asym), 0.0f));
        float2 p4 = float2(mix(pivotX, -(L * 0.58f - baseTipR), lenScale), -max((L * 0.04f) * wScale, 0.0f));
        float2 p2 = float2(mix(pivotX, -(L * 0.46f - baseTipR), lenScale), max((L * 0.04f) * wScale, 0.0f));
        float2 p5 = float2(mix(pivotX, -(L * 0.50f - baseTipR), lenScale), -max((L * 0.27f - baseTipR) * wScale * (1.0f - asym), 0.0f));
        float2 p3 = float2(tailX, (L * 0.02f) * wScale);
        float dBolt = min(sdTriangle(pLocal, p0, p1, p4), sdTriangle(pLocal, p3, p5, p2)) - rCorner;
        dBody = mix(dSeg, dBolt, smoothstep(0.15f, 1.0f, maxW));
    }
    return dBody;
}

inline float sdArrowStyle(float2 rel, float L, float rHead, float angle, float morph, float curveSpin, int cursorStyle, bool growMode) {
    if (cursorStyle == 1) return sdClassicArrow(rel, L, rHead, angle, morph, curveSpin, growMode);
    if (cursorStyle == 2) return sdOsuCursor(rel, L, rHead, morph, growMode);
    if (cursorStyle == 3) return sdDotCursor(rel, L, rHead, angle, morph, growMode);
    if (cursorStyle == 4) return sdPaperPlane(rel, L, rHead, angle, morph, curveSpin, growMode);
    if (cursorStyle == 5) return sdLightningBolt(rel, L, rHead, angle, morph, curveSpin, growMode);
    return sdSkydiveDart(rel, L, rHead, angle, morph, curveSpin, growMode);
}

// 1: V5 upright pointing hand with soft rounded palm base
inline float sdHandShape(float2 rel, float L) {
    float dIndex  = sdSegment(rel, float2(0.0f, 0.105f * L), float2(0.0f, 0.58f * L)) - 0.100f * L;
    float dMiddle = sdSegment(rel, float2(0.195f * L, 0.35f * L), float2(0.195f * L, 0.62f * L)) - 0.095f * L;
    float dRing   = sdSegment(rel, float2(0.380f * L, 0.40f * L), float2(0.380f * L, 0.65f * L)) - 0.090f * L;
    float dPinky  = sdSegment(rel, float2(0.545f * L, 0.48f * L), float2(0.545f * L, 0.70f * L)) - 0.082f * L;
    float dFingers = min(min(dIndex, dMiddle), min(dRing, dPinky));
    float dPalm = sdRoundedBox(rel - float2(0.245f * L, 0.72f * L), float2(0.355f * L, 0.235f * L), 0.225f * L);
    float dThumb = sdSegment(rel, float2(-0.02f * L, 0.76f * L), float2(-0.23f * L, 0.54f * L)) - 0.095f * L;
    return smin(smin(dFingers, dPalm, 0.055f * L), dThumb, 0.065f * L);
}

// 2: Smooth morphing I-Beam
inline float sdIBeamShape(float2 rel, float L, float rHead, float morph) {
    float close = smoothstep(0.0f, 0.96f, morph);
    float halfH = 0.48f * L * (1.0f - close);
    float serifW = 0.20f * L * (1.0f - smoothstep(0.0f, 0.68f, morph));
    float thick = mix(0.056f * L, rHead, smoothstep(0.12f, 0.96f, morph));
    float dStem = sdSegment(rel, float2(0.0f, -halfH), float2(0.0f, halfH)) - thick;
    float dTop  = sdSegment(rel, float2(-serifW, -halfH), float2(serifW, -halfH)) - (thick * 0.92f);
    float dBot  = sdSegment(rel, float2(-serifW,  halfH), float2(serifW,  halfH)) - (thick * 0.92f);
    return smin(dStem, min(dTop, dBot), 0.075f * L * (1.0f - close));
}

// 3..6: Double-headed resize arrow
inline float sdResizeAxisShape(float2 rel, float L, float axisAngle) {
    float ca = cos(-axisAngle);
    float sa = sin(-axisAngle);
    float2 p = float2(rel.x * ca - rel.y * sa, rel.x * sa + rel.y * ca);
    float2 q = float2(abs(p.x), p.y);
    float dShaft = sdSegment(q, float2(0.0f, 0.0f), float2(0.36f * L, 0.0f)) - 0.058f * L;
    float tipR = 0.052f * L;
    float dHead = sdTriangle(q, float2(0.50f * L - tipR, 0.0f), float2(0.24f * L, 0.195f * L), float2(0.24f * L, -0.195f * L)) - tipR;
    return smin(dShaft, dHead, 0.038f * L);
}

// 7: Precision rounded crosshair
inline float sdCrossShape(float2 rel, float L) {
    float arm = 0.46f * L;
    float r = 0.056f * L;
    return smin(sdSegment(rel, float2(-arm, 0.0f), float2(arm, 0.0f)) - r,
                sdSegment(rel, float2(0.0f, -arm), float2(0.0f, arm)) - r, 0.045f * L);
}

// 8..9: Open / closed grabbing hand with continuous finger curl
inline float sdGrabShape(float2 rel, float L, float grip) {
    float2 p = rel / max(L, 1.0f);
    float palm = sdRoundedBox(p - float2(0.025f, 0.110f), float2(0.330f, 0.260f), 0.205f);
    float index = sdSegment(p, float2(-0.222f, 0.012f), mix(float2(-0.337f, -0.448f), float2(-0.234f, -0.224f), grip)) - 0.084f;
    float middle = sdSegment(p, float2(-0.057f, -0.030f), mix(float2(-0.105f, -0.556f), float2(-0.063f, -0.267f), grip)) - 0.086f;
    float ring = sdSegment(p, float2(0.106f, -0.025f), mix(float2(0.132f, -0.485f), float2(0.106f, -0.236f), grip)) - 0.081f;
    float little = sdSegment(p, float2(0.252f, 0.051f), mix(float2(0.360f, -0.321f), float2(0.260f, -0.187f), grip)) - 0.074f;
    float hand = smin(palm, min(min(index, middle), min(ring, little)), 0.058f);
    float tuck = smoothstep(0.08f, 0.93f, grip);
    float thumb = sdSegment(p, float2(-0.175f, 0.219f), mix(float2(-0.523f, -0.123f), float2(-0.102f, 0.032f), tuck)) - 0.095f;
    hand = smin(hand, thumb, 0.078f);
    return hand * L;
}

inline float evalSingleShape(int shapeId, float2 rel, float L, float rHead, float angle, float morph, float curveSpin, int cursorStyle, bool growMode) {
    if (shapeId == 0) return sdArrowStyle(rel, L, rHead, angle, morph, curveSpin, cursorStyle, growMode);
    if (shapeId == 2) return sdIBeamShape(rel, L, rHead, morph);
    float dRest = 1e6f;
    if (shapeId == 1) dRest = sdHandShape(rel, L);
    else if (shapeId == 3) dRest = sdResizeAxisShape(rel, L, 0.0f);
    else if (shapeId == 4) dRest = sdResizeAxisShape(rel, L, M_PI_F * 0.5f);
    else if (shapeId == 5) dRest = sdResizeAxisShape(rel, L, M_PI_F * 0.25f);
    else if (shapeId == 6) dRest = sdResizeAxisShape(rel, L, -M_PI_F * 0.25f);
    else if (shapeId == 7) dRest = sdCrossShape(rel, L);
    else if (shapeId == 8) dRest = sdGrabShape(rel, L, 0.0f);
    else dRest = sdGrabShape(rel, L, 1.0f);
    if (morph <= 0.001f) return dRest;
    float targetHeadR = rHead * (1.0f - 0.12f * sin(sat(morph) * M_PI_F));
    return mix(dRest, length(rel) - targetHeadR, smoothstep(0.04f, 0.86f, morph));
}

inline float evalUnifiedCursorSDF(float2 rel, float L, float rHead, float angle, float morph,
                                  int prevShape, int currShape, float shapeBlend,
                                  float curveSpin, int cursorStyle, bool growMode) {
    if (prevShape == currShape || shapeBlend >= 0.999f) {
        return evalSingleShape(currShape, rel, L, rHead, angle, morph, curveSpin, cursorStyle, growMode);
    }
    if ((prevShape == 8 && currShape == 9) || (prevShape == 9 && currShape == 8)) {
        float grip = (currShape == 9) ? shapeBlend : (1.0f - shapeBlend);
        float dRest = sdGrabShape(rel, L, grip);
        if (morph <= 0.001f) return dRest;
        float targetHeadR = rHead * (1.0f - 0.12f * sin(sat(morph) * M_PI_F));
        return mix(dRest, length(rel) - targetHeadR, smoothstep(0.04f, 0.86f, morph));
    }
    float d0 = evalSingleShape(prevShape, rel, L, rHead, angle, morph, curveSpin, cursorStyle, growMode);
    float d1 = evalSingleShape(currShape, rel, L, rHead, angle, morph, curveSpin, cursorStyle, growMode);
    return mix(d0, d1, shapeBlend);
}

inline void selectRibbonHalo(float d, float alpha, float arc, float phase, float tt, float heat,
                             float3 edgeEnd, float3 edgeStart, float3 hot,
                             thread float &bestD, thread float &bestAlpha, thread float &bestArc,
                             thread float &bestPhase, thread float3 &bestEdge) {
    const float kTie = 1e-5f;
    const float3 edge = mix(mix(edgeEnd, edgeStart, tt), hot, sat(heat * 0.45f));
    const float delta = d - bestD;
    if (delta > kTie) return;
    if (delta < -kTie) {
        bestD = d;
        bestAlpha = alpha;
        bestArc = arc;
        bestPhase = phase;
        bestEdge = edge;
        return;
    }
    const float w = 0.5f + delta * 50000.0f;
    bestAlpha = mix(bestAlpha, alpha, w);
    bestArc = mix(bestArc, arc, w);
    bestPhase = mix(bestPhase, phase, w);
    bestEdge = mix(bestEdge, edge, w);
    bestD += delta * 0.5f;
}

// Uniform layout (see Renderer.swift):
// 0..79 header, 80..591 trail nodes (128*4), 592 particleCount, 593..784 particles (48*4)
fragment float4 fs_main(float4 pos [[position]],
                        constant float *u [[buffer(0)]],
                        texture2d<float> skinTex [[texture(0)]]) {
    float masterOpacity = sat(u[62]);
    if (masterOpacity <= 0.002f) {
        return float4(0.0f);
    }

    float2 origin = float2(u[0], u[1]);
    float2 head = float2(u[4], u[5]);
    float morph = sat(u[6]);
    float angle = u[7];
    float scale = u[10];
    float showCursor = u[11];
    float trailPeakOpacity = u[13];
    float glowBoost = u[14];
    int trailCount = int(u[15]);
    float4 arrowFill = float4(u[16], u[17], u[18], u[19]);
    float4 arrowRim = float4(u[20], u[21], u[22], u[23]);
    float4 arrowShadow = float4(u[24], u[25], u[26], u[27]);
    float4 trailCore = float4(u[28], u[29], u[30], u[31]);
    float4 trailEdge = float4(u[32], u[33], u[34], u[35]);
    float4 trailCoreEnd = float4(u[36], u[37], u[38], u[39]);
    float4 trailEdgeEnd = float4(u[40], u[41], u[42], u[43]);
    float glowMode = u[44];
    float speedNorm = clamp(u[46], 0.0f, 1.5f);
    float speedTint = max(u[47], 0.0f);
    float4 trailHot = float4(u[48], u[49], u[50], u[51]);
    float slashStrength = sat(u[52]);
    float stopFlash = u[53];

    int cursorStyle = int(round(u[54]));
    int trailStyle = int(round(u[55]));
    bool growMode = (u[56] < 0.5f);
    float timeSec = u[57];
    int prevShape = int(round(u[58]));
    int currShape = int(round(u[59]));
    float shapeBlend = sat(u[60]);
    float curveSpin = u[61];
    float breathWave = sat(u[63]);
    float glowWidth = clamp(u[64] > 0.01f ? u[64] : 1.0f, 0.30f, 3.00f);
    float clickPulse = u[65];
    float2 clickPosPx = (float2(u[66], u[67]) - origin) * scale;
    float4 glow2Color = float4(u[68], u[69], u[70], u[71]);
    bool hasGlowGrad = (glow2Color.a > 0.5f);
    float2 skinOffsetPx = float2(u[72], u[73]) * scale;
    bool hasCustomSkin = (u[74] > 0.5f);
    float skinAspect = max(u[75], 0.1f);
    float2 skinHotNorm = float2(u[76], u[77]);
    float realInvertFlag = u[78];

    float heat = sat(speedNorm) * sat(speedTint);
    float dpi = scale;
    float sharp = clamp(max(u[45], 0.05f) / 0.5f, 0.5f, 2.0f);
    float2 headPx = (head - origin) * scale;
    float2 rel = pos.xy - headPx;
    float cursorSize = u[8] * u[12] * scale;
    float rHead = u[9] * scale;

    float ca = cos(angle);
    float sa = sin(angle);
    float2 fwd = float2(ca, sa);

    bool drawSdfCursor = (showCursor > 0.5f) && !hasCustomSkin && (cursorStyle != 6);
    float arrowCenterStyle = (cursorStyle == 2 || cursorStyle == 3) ? 0.0f : 1.0f;
    float arrowFactor = mix((prevShape == 0) ? arrowCenterStyle : 0.0f,
                            (currShape == 0) ? arrowCenterStyle : 0.0f, shapeBlend);
    float textFactor = mix((prevShape == 2) ? 1.0f : 0.0f, (currShape == 2) ? 1.0f : 0.0f, shapeBlend);

    float dCursor = 1e6f;
    float dShadow = 1e6f;
    float breathMargin = (breathWave > 0.001f) ? (12.0f * dpi) : 0.0f;
    float glowExtraMargin = max(0.0f, glowWidth - 1.0f) * 6.5f * dpi;
    float maxCursorR = cursorSize * 1.55f + 10.0f * dpi + breathMargin + glowExtraMargin;
    bool nearHead = (drawSdfCursor || breathWave > 0.005f) && (dot(rel, rel) <= maxCursorR * maxCursorR);
    float cursorPresence = (showCursor > 0.5f) ? (1.0f - smoothstep(0.08f, 0.85f + 0.14f * textFactor, morph)) : 0.0f;
    float rimPresence = drawSdfCursor ? (1.0f - smoothstep(0.04f, 0.62f + 0.32f * textFactor, morph)) : 0.0f;

    if (nearHead) {
        dCursor = evalUnifiedCursorSDF(rel, cursorSize, rHead, angle, morph,
                                       prevShape, currShape, shapeBlend, curveSpin, cursorStyle, growMode);
        if (drawSdfCursor && cursorPresence > 0.005f && dCursor < 6.65f * dpi) {
            dShadow = evalUnifiedCursorSDF(rel - float2(0.0f, 1.35f * dpi), cursorSize, rHead, angle, morph,
                                           prevShape, currShape, shapeBlend, curveSpin, cursorStyle, growMode);
        }
    }

    // 2. Trail evaluation (Comet / Neon / Beads / Minimal / Fluid)
    // Halo color and coverage are selected by nearest surface, not maximum coverage.
    float trailCoreAlpha = 0.0f;
    float trailGlowAlpha = 0.0f;
    float dTrailNear = 1e6f;
    float trailNearAlpha = 0.0f;
    float trailArcGrad = 0.0f;
    float fluidPhase = 0.0f;
    float trailGlowDist = 1e6f;
    float trailGlowSurfaceAlpha = 0.0f;
    float trailGlowPeak = 0.0f;
    float trailGlowWSum = 0.0f;
    float trailGlowWArc = 0.0f;
    float trailGlowWCos = 0.0f;
    float trailGlowWSin = 0.0f;
    float3 trailGlowWEdge = float3(0.0f);
    float3 trailGlowWCore = float3(0.0f);
    float refA = (trailCount >= 1) ? max(u[80 + 3], 1e-4f) : 1.0f;
    float3 winCore = trailCore.rgb;
    float3 winEdge = trailEdge.rgb;
    float bladeAlpha = 0.0f;
    float3 bladeColor = trailHot.rgb;

    float aaTrail = max(0.55f, 0.55f * dpi) * sharp;
    float glowScale = (trailStyle == 1) ? 2.15f : ((trailStyle == 4) ? 2.35f : ((trailStyle == 3) ? 0.85f : 1.35f));
    float glowRadius = max(3.2f * dpi, rHead * glowScale) * (1.0f + glowMode * 0.65f) * (1.0f + heat * 0.22f) * glowWidth;

    float headInset = (drawSdfCursor)
        ? (1.0f - smoothstep(0.18f, 0.78f, morph)) * (cursorSize * 0.38f) * arrowFactor
        : 0.0f;
    float headRadScale = (drawSdfCursor)
        ? mix(0.55f, 1.0f, smoothstep(0.08f, 0.58f, morph))
        : 1.0f;

    if (trailCount >= 2) {
        if (trailStyle == 2) {
            // osu! luminous beads
            int nBeads = min(trailCount, 128);
            for (int i = 0; i < nBeads; ++i) {
                int ia = 80 + 4 * i;
                float2 nd = (float2(u[ia], u[ia + 1]) - origin) * scale;
                float nr = u[ia + 2] * scale * 1.05f;
                float na = u[ia + 3];
                float maxR = nr + glowRadius + aaTrail;
                float2 dp = pos.xy - nd;
                if (abs(dp.x) > maxR || abs(dp.y) > maxR) continue;
                float dBead = length(dp) - nr;
                float covA = (1.0f - smoothstep(-aaTrail * 0.5f, aaTrail * 1.1f, dBead)) * na;
                float tt = sat(na / refA);
                if (covA > trailCoreAlpha) {
                    trailCoreAlpha = covA;
                    winCore = mix(trailCoreEnd.rgb, trailCore.rgb, tt);
                    winCore = mix(winCore, trailHot.rgb, sat(heat * 0.5f));
                }
                float gCov = exp(-max(dBead, 0.0f) / max(glowRadius * 0.52f, 1.0f)) * (1.0f - smoothstep(0.0f, glowRadius, dBead));
                float gA = gCov * na;
                if (gA > trailGlowAlpha) {
                    trailGlowAlpha = gA;
                    winEdge = mix(trailEdgeEnd.rgb, trailEdge.rgb, tt);
                    winEdge = mix(winEdge, trailHot.rgb, sat(heat * 0.45f));
                    trailArcGrad = float(i) / max(float(nBeads - 1), 1.0f);
                }
                if (i < 3 && dBead < dTrailNear) {
                    dTrailNear = dBead;
                    trailNearAlpha = na;
                }
            }
        } else {
            int segCount = min(trailCount - 1, 127);
            float invSeg = 1.0f / max(float(segCount), 1.0f);
            float fluidPad = (trailStyle == 4) ? (rHead * 0.45f) : 0.0f;
            for (int i = 0; i < segCount; ++i) {
                int ia = 80 + 4 * i;
                int ib = ia + 4;
                float2 nA = (float2(u[ia], u[ia + 1]) - origin) * scale;
                float2 nB = (float2(u[ib], u[ib + 1]) - origin) * scale;
                float nAr = u[ia + 2] * scale;
                float nBr = u[ib + 2] * scale;
                float nAa = u[ia + 3];
                float nBa = u[ib + 3];

                if (i == 0 && headInset > 0.01f) {
                    if (growMode) {
                        nAr *= headRadScale;
                        float2 seg0 = nB - nA;
                        float seg0Len = length(seg0);
                        if (seg0Len > 1e-4f) {
                            float2 tDir = seg0 / seg0Len;
                            float bodyOverlap = sat(dot(tDir, -fwd));
                            nA += tDir * min(headInset * bodyOverlap, seg0Len * 0.85f);
                        }
                    } else {
                        nA -= fwd * headInset;
                        nAr *= headRadScale;
                        if (segCount > 1) nB -= fwd * (headInset * 0.35f);
                    }
                }

                float maxR = max(nAr, nBr) + glowRadius + aaTrail + fluidPad;
                float2 segMin = min(nA, nB) - maxR;
                float2 segMax = max(nA, nB) + maxR;
                if (pos.x < segMin.x || pos.x > segMax.x || pos.y < segMin.y || pos.y > segMax.y) continue;

                float2 ba = nB - nA;
                float2 pa = pos.xy - nA;
                float h = sat(dot(pa, ba) / max(dot(ba, ba), 1e-5f));
                float rSeg = mix(nAr, nBr, h);
                float aSeg = mix(nAa, nBa, h);
                float dRaw = length(pa - ba * h);

                const float sArc = (float(i) + h) * invSeg;
                float phase = 0.0f;
                if (trailStyle == 4) {
                    const float wave = sin(sArc * 16.0f - timeSec * 7.5f + dRaw * 0.14f / max(dpi, 0.5f));
                    rSeg *= (1.0f + 0.24f * wave * (1.0f - sArc * 0.35f));
                    phase = sArc * 5.2f - timeSec * 2.8f + wave * 0.65f;
                }

                float dSeg = dRaw - rSeg;
                float tt = sat(aSeg / refA);
                selectRibbonHalo(dSeg, aSeg, sArc, phase, tt, heat,
                                 trailEdgeEnd.rgb, trailEdge.rgb, trailHot.rgb,
                                 trailGlowDist, trailGlowSurfaceAlpha, trailArcGrad, fluidPhase, winEdge);
                if (slashStrength > 0.002f) {
                    float rBlade = max(0.7f * dpi, rSeg * 0.28f);
                    float bladeCov = 1.0f - smoothstep(-0.45f * dpi, 0.85f * dpi, dRaw - rBlade);
                    float bA = bladeCov * aSeg * (0.55f + 0.45f * aSeg);
                    if (bA > bladeAlpha) {
                        bladeAlpha = bA;
                        float tb = sat(aSeg / refA);
                        bladeColor = mix(mix(trailCoreEnd.rgb, trailCore.rgb, tb), trailHot.rgb, sat(heat * 0.6f));
                    }
                }

                float covA = (1.0f - smoothstep(-aaTrail * 0.55f, aaTrail * 0.95f, dSeg)) * aSeg;
                if (covA > trailCoreAlpha) {
                    trailCoreAlpha = covA;
                    winCore = mix(mix(trailCoreEnd.rgb, trailCore.rgb, tt), trailHot.rgb, sat(heat * 0.5f));
                }
                // Glow coverage is the union over every candidate: at a
                // self-crossing the nearest surface may be a faded branch
                // while another branch is bright. The nearest surface still
                // supplies arc/phase for the colour.
                if (dSeg < glowRadius) {
                    float gPeak = exp(-max(dSeg, 0.0f) / max(glowRadius * 0.48f, 1.0f)) *
                                  (1.0f - smoothstep(0.0f, glowRadius, dSeg)) * aSeg;
                    trailGlowPeak = max(trailGlowPeak, gPeak);
                    // Colour is coverage-weighted over candidates: the nearest
                    // surface alone switches branches across a self-crossing
                    // and leaves a hard hue seam.
                    trailGlowWSum += gPeak;
                    if (hasGlowGrad) trailGlowWArc += gPeak * sArc;
                    if (trailStyle == 4) {
                        trailGlowWCos += gPeak * cos(phase);
                        trailGlowWSin += gPeak * sin(phase);
                    }
                    // winEdge/winCore previously came from the nearest branch's
                    // per-node colour; weight them by coverage too so macOS
                    // matches the Windows coverage-weighted hue at a crossing.
                    float3 candEdge = mix(mix(trailEdgeEnd.rgb, trailEdge.rgb, tt), trailHot.rgb, sat(heat * 0.45f));
                    float3 candCore = mix(mix(trailCoreEnd.rgb, trailCore.rgb, tt), trailHot.rgb, sat(heat * 0.5f));
                    trailGlowWEdge += gPeak * candEdge;
                    trailGlowWCore += gPeak * candCore;
                }

                if (i < 5 && dSeg < dTrailNear) {
                    dTrailNear = dSeg;
                    trailNearAlpha = aSeg;
                }
            }
        }
        if (trailStyle != 2 && trailGlowDist < glowRadius) {
            // Decide coverage after selection so tile ranges cannot change its peak.
            float gCov = exp(-max(trailGlowDist, 0.0f) / max(glowRadius * 0.48f, 1.0f)) * (1.0f - smoothstep(0.0f, glowRadius, trailGlowDist));
            trailGlowAlpha = gCov * trailGlowSurfaceAlpha;
        }
        if (trailStyle != 2) {
            trailGlowAlpha = max(trailGlowAlpha, trailGlowPeak);
            if (trailGlowWSum > 1e-8f) {
                winEdge = trailGlowWEdge / trailGlowWSum;
                winCore = trailGlowWCore / trailGlowWSum;
                if (hasGlowGrad)
                    trailArcGrad = trailGlowWArc / trailGlowWSum;
                // Keep the nearest phase when equal-coverage opposite phases
                // cancel to a zero resultant.
                if (trailStyle == 4 &&
                    sqrt(trailGlowWCos * trailGlowWCos + trailGlowWSin * trailGlowWSin) >
                        1e-3f * trailGlowWSum)
                    fluidPhase = atan2(trailGlowWSin, trailGlowWCos);
            }
        }
    }

    if (hasGlowGrad && (trailGlowAlpha > 0.0005f || trailCoreAlpha > 0.0005f)) {
        float gMix = sat(trailArcGrad);
        winEdge = mix(winEdge, glow2Color.rgb, gMix);
        winCore = mix(winCore, mix(winCore, glow2Color.rgb, 0.42f), gMix * 0.52f);
    }
    if (trailStyle == 4 && (trailGlowAlpha > 0.0005f || trailCoreAlpha > 0.0005f)) {
        float3 irid = 0.56f + 0.44f * cos(fluidPhase + float3(0.0f, 2.094f, 4.188f));
        winCore = mix(winCore, irid, 0.78f);
        winEdge = mix(winEdge, sat(irid * 1.15f), 0.85f);
    }

    float meltStrength = sin(sat(morph) * M_PI_F) * step(0.02f, trailNearAlpha) * (1.0f - textFactor);
    float dFused = (drawSdfCursor && trailStyle != 2 && meltStrength > 0.01f && dTrailNear < 1e5f)
        ? smin(dCursor, dTrailNear, meltStrength * rHead * 0.38f)
        : dCursor;

    float aaCursor = max(0.5f, 0.55f * dpi) * sharp;
    float cursorCov = drawSdfCursor ? (1.0f - smoothstep(-aaCursor * 0.45f, aaCursor * 0.85f, dFused)) : 0.0f;

    float cursorMeltMask = drawSdfCursor ? (1.0f - smoothstep(0.72f, 0.96f, morph)) : 0.0f;
    float cursorBodyA = cursorCov * mix(trailPeakOpacity, arrowFill.a, cursorPresence) * cursorMeltMask;
    float trailBodyA = trailCoreAlpha * trailPeakOpacity * (1.0f + heat * 0.12f);
    float bodyA = sat(max(trailBodyA, cursorBodyA));

    float gradT = sat((rel.y + cursorSize * 0.35f) / max(cursorSize * 1.1f, 1.0f));
    float3 restGradRGB = sat(mix(arrowFill.rgb * 1.04f, arrowFill.rgb * 0.91f, gradT));
    if (cursorStyle == 4 && arrowFactor > 0.05f && cursorPresence > 0.02f) {
        float sidePos = dot(rel, float2(-sa, ca));
        float foldShade = mix(0.81f, 1.03f, smoothstep(-0.75f * dpi, 0.75f * dpi, sidePos));
        restGradRGB = sat(mix(restGradRGB, restGradRGB * foldShade, arrowFactor * cursorPresence));
    }
    if (cursorStyle == 5 && arrowFactor > 0.05f && cursorPresence > 0.02f) {
        float coreHot = smoothstep(-0.5f * dpi, -2.6f * dpi, dCursor);
        restGradRGB = sat(mix(restGradRGB, mix(restGradRGB, float3(1.0f), 0.58f), coreHot * arrowFactor * cursorPresence));
    }
    if (breathWave > 0.005f && cursorPresence > 0.02f) {
        float3 breathTint = mix(trailCore.rgb, float3(1.0f), 0.42f);
        restGradRGB = sat(mix(restGradRGB, breathTint, 0.22f * breathWave * cursorPresence));
    }
    float3 bodyRGB = mix(winCore, restGradRGB, sat(cursorCov * cursorPresence));

    float3 outRGB = float3(0.0f);
    float outA = 0.0f;

    // Layer A: Trail outer halo
    float glowAlphaBoost = mix(0.65f, 1.0f, sat((glowWidth - 0.30f) / 0.70f)) * (1.0f + 0.55f * max(0.0f, glowWidth - 1.0f));
    float haloBoost = (trailStyle == 1 || trailStyle == 4) ? (0.60f + glowBoost * 0.95f) : (0.38f + glowBoost * 0.85f);
    float trailHaloA = sat(trailGlowAlpha * trailEdge.a * haloBoost * (1.0f + glowMode * 0.45f) * (1.0f + heat * 0.45f) * mix(1.0f, glowAlphaBoost, 0.55f));
    if (trailHaloA > 0.0005f) {
        outRGB = winEdge * trailHaloA;
        outA = trailHaloA;
    }

    // Layer B: Drop shadow + breathing / outer glow aura
    float cursorGlowGradT = (hasGlowGrad && nearHead)
        ? sat(0.5f + (rel.x * 0.65f + rel.y * 0.76f) / max(cursorSize * 1.15f, 1.0f))
        : 0.0f;
    if (nearHead && cursorPresence > 0.005f) {
        float outsideMask = drawSdfCursor ? 1.0f : smoothstep(-0.20f * dpi, 0.65f * dpi, dCursor);
        if (drawSdfCursor && dShadow < 1e5f) {
            float shadowBlur = 2.6f * dpi;
            float shadowCov = exp(-max(dShadow + 0.3f * dpi, 0.0f) / max(shadowBlur * 0.45f, 1.0f)) *
                              (1.0f - smoothstep(-0.4f * dpi, shadowBlur * 1.4f, dShadow));
            float sA = shadowCov * arrowShadow.a * cursorPresence;
            if (sA > 0.0005f) {
                float3 shCol = hasGlowGrad ? mix(arrowShadow.rgb, glow2Color.rgb * 0.55f, cursorGlowGradT * 0.65f) : arrowShadow.rgb;
                outRGB = shCol * sA + outRGB * (1.0f - sA);
                outA = sA + outA * (1.0f - sA);
            }
        }
        float auraR = (5.0f * glowWidth + 9.0f * breathWave) * dpi;
        float auraFade = cursorPresence * (0.22f + glowBoost * 0.85f);
        float breathAuraBase = breathWave * 0.50f * cursorPresence;
        if ((drawSdfCursor || breathWave > 0.005f) && (auraFade > 0.01f || breathAuraBase > 0.005f) && dFused < auraR) {
            float auraCov = exp(-max(dFused, 0.0f) / max(auraR * 0.45f, 1.0f)) * (1.0f - smoothstep(0.0f, auraR, dFused));
            float baseAuraEdgeA = (glowWidth > 1.05f) ? max(trailEdge.a, 0.32f) : trailEdge.a;
            float baseAuraA = drawSdfCursor ? sat(baseAuraEdgeA * auraFade * 0.42f * glowAlphaBoost) : 0.0f;
            float aA = sat(auraCov * (baseAuraA + breathAuraBase) * outsideMask);
            if (aA > 0.0005f) {
                float3 auraCol = mix(winEdge, trailCore.rgb, 0.48f * breathWave);
                if (hasGlowGrad) auraCol = mix(auraCol, glow2Color.rgb, cursorGlowGradT);
                outRGB = auraCol * aA + outRGB * (1.0f - aA);
                outA = aA + outA * (1.0f - aA);
            }
        }
    }

    // Layer C: Unified body
    if (bodyA > 0.0005f) {
        outRGB = bodyRGB * bodyA + outRGB * (1.0f - bodyA);
        outA = bodyA + outA * (1.0f - bodyA);
    }

    // Custom Skin texture composite (when cursorStyle == customskin)
    if (hasCustomSkin && showCursor > 0.5f && cursorPresence > 0.005f) {
        float targetSz = cursorSize * 1.45f;
        float drawW = (skinAspect >= 1.0f) ? targetSz : targetSz * skinAspect;
        float drawH = (skinAspect >= 1.0f) ? targetSz / skinAspect : targetSz;
        float2 skinOrigin = headPx + skinOffsetPx - float2(skinHotNorm.x * drawW, skinHotNorm.y * drawH);
        float2 uv = (pos.xy - skinOrigin) / max(float2(drawW, drawH), float2(1.0f));
        if (uv.x >= 0.0f && uv.x <= 1.0f && uv.y >= 0.0f && uv.y <= 1.0f) {
            constexpr sampler skinSamp(mag_filter::linear, min_filter::linear, address::clamp_to_edge);
            float4 s = skinTex.sample(skinSamp, uv) * cursorPresence;
            outRGB = s.rgb + outRGB * (1.0f - s.a);
            outA = s.a + outA * (1.0f - s.a);
        }
    }

    // High-speed slash blade + head flare
    if (slashStrength > 0.002f) {
        float slashA = sat(bladeAlpha * slashStrength * 1.25f);
        if (slashA > 0.002f) {
            outRGB += bladeColor * slashA;
            outA = sat(outA + slashA);
        }
        float al = dot(rel, fwd);
        float pe = dot(rel, float2(-sa, ca));
        float flashR = max(rHead * 1.15f, 1.0f);
        float fe = exp(-(al * al) / (2.0f * flashR * flashR * 1.8f) - (pe * pe) / (2.0f * flashR * flashR * 0.22f));
        float flash = fe * slashStrength * 1.05f;
        if (flash > 0.002f) {
            outRGB += trailHot.rgb * flash * 0.72f;
            outA = sat(outA + flash * 0.75f);
        }
    }

    // Layer D: Contrast rim + PaperPlane fold crease
    if (drawSdfCursor && nearHead && rimPresence > 0.005f) {
        if (cursorStyle == 4 && arrowFactor > 0.05f && dCursor < -0.15f * dpi) {
            float2 pLoc = float2(dot(rel, fwd), dot(rel, float2(-sa, ca)));
            float dCrease = sdSegment(pLoc, float2(-cursorSize * 0.04f, 0.0f), float2(-cursorSize * 0.94f, 0.0f));
            float creaseW = max(0.45f * dpi, cursorSize * 0.022f);
            float creaseMask = (1.0f - smoothstep(creaseW * 0.45f, creaseW + aaCursor * 0.75f, dCrease)) *
                               smoothstep(0.0f, -aaCursor * 0.9f, dCursor);
            float creaseA = creaseMask * arrowRim.a * 0.54f * rimPresence * arrowFactor;
            if (creaseA > 0.0005f) {
                outRGB = arrowRim.rgb * creaseA + outRGB * (1.0f - creaseA);
                outA = creaseA + outA * (1.0f - creaseA);
            }
        }
        float rimWidth = (0.85f + 0.22f * realInvertFlag) * dpi * sharp;
        float outerExt = (0.20f * realInvertFlag + max(0.0f, glowWidth - 1.0f) * 0.45f) * dpi;
        float rimMask = smoothstep(-rimWidth - aaCursor, -rimWidth * 0.28f, dCursor) *
                        (1.0f - smoothstep(-aaCursor * 0.30f, aaCursor * 0.72f + outerExt, dCursor));
        float rimA = rimMask * max(arrowRim.a, realInvertFlag * 0.96f) * rimPresence;
        if (rimA > 0.0005f) {
            float3 rimCol = hasGlowGrad ? mix(arrowRim.rgb, glow2Color.rgb, cursorGlowGradT) : arrowRim.rgb;
            if (realInvertFlag > 0.5f && !hasGlowGrad) rimCol = float3(1.0f);
            outRGB = rimCol * rimA + outRGB * (1.0f - rimA);
            outA = rimA + outA * (1.0f - rimA);
        }
    }

    // Layer E: Tactile click ripple ring
    if (clickPulse > 0.001f && clickPulse < 0.999f) {
        float ease = 1.0f - pow(1.0f - clickPulse, 3.0f);
        float ringR = mix(cursorSize * 0.22f, cursorSize * 1.15f, ease);
        float ringDist = abs(length(pos.xy - clickPosPx) - ringR) - (0.75f * dpi);
        float ringCov = 1.0f - smoothstep(-0.6f * dpi, 0.9f * dpi, ringDist);
        float ringA = ringCov * (1.0f - clickPulse) * (1.0f - clickPulse) * 0.34f;
        if (ringA > 0.0005f) {
            outRGB = trailCore.rgb * ringA + outRGB * (1.0f - ringA);
            outA = ringA + outA * (1.0f - ringA);
        }
    }

    // Spark particles
    int particleCount = int(u[592]);
    if (particleCount > 0) {
        float sparkA = 0.0f;
        int pLoop = min(particleCount, 48);
        for (int i = 0; i < pLoop; ++i) {
            int b = 593 + 4 * i;
            float2 pp = (float2(u[b], u[b + 1]) - origin) * scale;
            float pr = max(u[b + 2] * scale, 0.6f * dpi);
            float pa = u[b + 3];
            float cov = 1.0f - smoothstep(pr * 0.45f, pr * 1.35f, length(pos.xy - pp));
            sparkA = max(sparkA, cov * pa);
        }
        if (sparkA > 0.002f) {
            outRGB += mix(trailCore.rgb, trailHot.rgb, 0.6f) * sparkA * 1.05f;
            outA = sat(outA + sparkA * 0.95f);
        }
    }

    // Hard-stop flash ring
    if (stopFlash > 0.001f && stopFlash < 0.999f) {
        float ease = 1.0f - pow(1.0f - stopFlash, 3.0f);
        float fade = (1.0f - stopFlash) * (1.0f - stopFlash);
        float rNow = length(rel);
        float ringR = mix(rHead * 0.9f, rHead * 6.5f, ease);
        float ring = 1.0f - smoothstep(-0.7f * dpi, 1.3f * dpi, abs(rNow - ringR) - max(1.1f * dpi, 0.9f));
        float bloom = exp(-rNow / max(rHead * 1.3f, 1.0f));
        float fA = sat((ring * 0.5f + bloom * 0.85f) * fade);
        if (fA > 0.002f) {
            outRGB += trailHot.rgb * fA;
            outA = sat(outA + fA);
        }
    }

    outRGB *= masterOpacity;
    outA = sat(outA * masterOpacity);
    outRGB = clamp(outRGB, float3(0.0f), float3(outA));
    return float4(outRGB, outA);
}
"""
