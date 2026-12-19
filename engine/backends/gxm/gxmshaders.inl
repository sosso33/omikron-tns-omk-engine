// SPDX-License-Identifier: GPL-3.0-or-later
// THE GXM BACKEND'S SHADERS, in Cg for Sony's runtime compiler (libshacccg,
// `gxmrender.cpp`'s `compileCg`). Each is the GLES backend's program of the
// same name transcribed (`backends/gles/glesrender.cpp`: `kSceneVert`,
// `sceneFragSpecial`, `kPresentLightVert` / `kPresentLightFrag`) - keep the
// two in step by hand; the arithmetic is the same, the picture is the same.
//
// Conventions: a uniform matrix is FOUR ROWS (`float4 uMvp[4]`, each a dot),
// so no row/column-major question arises; NDC Y points UP (the viewport's
// negative Y scale puts +1 at the target's top row) and depth runs 0..1
// (`setView` folds GL's -1..1 into the third row). Variants of the scene's
// fragment stage are chosen by `#define`s written before the source.
#pragma once

namespace omk::gxmsh {

// THE SCENE, vertex stage - `kSceneVert` (a posed body: `kPosedVert`)
constexpr const char* kSceneVert = R"(
// THE OPEN SKY a wet floor's corner carries in its phase (`encodeOpenSky`: a
// floor's -2 - open, a wall's -6 - open, under the tie's -8192 shift)
float wallOf(float ph) { ph = ph < -4096.0 ? ph + 8192.0 : ph; return ph <= -5.5 ? 1.0 : 0.0; }
float openSky(float ph) {
    ph = ph < -4096.0 ? ph + 8192.0 : ph;
    return ph <= -5.5 ? saturate(-6.0 - ph) : ph <= -1.5 ? saturate(-2.0 - ph) : 1.0;
}
float waveAt(float i, float4 w[8]) {
    float b = floor(i / 4.0);
    float c = i - b * 4.0;
    float4 v = w[(int)b];
    return c < 1.0 ? v.x : c < 2.0 ? v.y : c < 3.0 ? v.z : v.w;
}
void main(float3 aPos : POSITION, float2 aUV : TEXCOORD0, float3 aCol : TEXCOORD1, float aPhase : TEXCOORD2,
          uniform float4 uMvp[4], uniform float4 uTexSize, uniform float4 uWave[8], uniform float4 uEye,
          out float4 oPos : POSITION, out float2 vUV : TEXCOORD0, out float3 vCol : TEXCOORD1,
          out float vDepth : TEXCOORD2, out float4 vToEye : TEXCOORD3, out float4 vWorld : TEXCOORD4,
          out float3 vBodyN : TEXCOORD5)
{
    vUV = aUV / uTexSize.xy;   // uTexSize.z: the shimmer's clock
    vWorld = float4(aPos.x, aPos.z, openSky(aPhase), wallOf(aPhase));
    vBodyN = float3(0.0, 0.0, 0.0);
    vToEye = float4(uEye.xyz - aPos, aPos.y);   // the mist's: the eye ray, and the world's height in w
    // A TIE LOSER (`bakeDepthTie`) carries its phase moved down by 8192
    float ph = aPhase;
    float tie = 0.0;
    if (ph < -4096.0) { ph += 8192.0; tie = 1.0; }
    float wave = 0.0;
    if (ph >= 0.0) {
        // ((int(clock) >> 2) + int(phase)) & 31, in floats as GLES does it
        float i = fmod(floor(floor(uTexSize.z) / 4.0) + floor(ph), 32.0);
        wave = waveAt(i, uWave);
    }
    vCol = aCol + float3(wave, wave, wave);
    float4 p = float4(aPos, 1.0);
    oPos = float4(dot(uMvp[0], p), dot(uMvp[1], p), dot(uMvp[2], p), dot(uMvp[3], p));
    // ...drawn back by GLES's band: two 16-bit steps of WINDOW depth (GL's
    // 4/65535 of NDC is 2/65535 of its window; libgxm's NDC is its window)
    oPos.z += tie * (2.0 / 65535.0) * oPos.w;
    vDepth = oPos.w;   // row 3 is f . (world - eye): the view depth the fog reads
}
)";

// THE REMASTER SURFACES' HELPERS (`WATER`, `todo/gxm.md` G5) - GLES's
// `kRipplesGlsl`, `kDustGlsl`, `kVeilGlsl`, `kPuddleGlsl`, `kTrickleGlsl`,
// `kStreakGlsl` in Cg (`glesrender_remaster_shaders.inl`): keep in step
constexpr const char* kWaterCg = R"(
static const float kRippleLight = 0.13;
float3 rippleHash(float2 p) {
    float3 p3 = frac(float3(p.x, p.y, p.x) * float3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yxz + 33.33);
    return frac((p3.xxy + p3.yzz) * p3.zyx);
}
float3 ripples(float2 p, float clock, float rain) {
    const float cell = 48.0;
    float2 base = floor(p / cell);
    float3 g = float3(0.0, 0.0, 0.0);
    for (int i = -1; i <= 1; ++i)
        for (int j = -1; j <= 1; ++j) {
            float2 cc = base + float2((float)i, (float)j);
            float3 h = rippleHash(cc);
            if (h.z > rain) continue;
            float life = frac(clock / 64.0 + h.z * 4.0);
            float2 d = p - (cc + 0.15 + 0.7 * h.xy) * cell;
            float r = length(d);
            float rx = (r - life * (24.0 + 24.0 * frac(h.z * 13.0))) / 3.0;
            if (abs(rx) < 1.0) {
                float a = (1.0 - life) * (1.0 - life) * smoothstep(0.0, 0.1, life);
                float u = 1.0 - rx * rx;
                g.z += u * u * a;
                g.xy += d / max(r, 0.001) * (-4.0 * rx * u) * a * 0.5;
            }
        }
    return g;
}
float dustHash(float3 p) {
    p = frac(p * 0.3183099 + float3(0.1, 0.2, 0.3));
    p *= 17.0;
    return frac(p.x * p.y * p.z * (p.x + p.y + p.z));
}
float dustNoise(float3 q) {
    float3 i = floor(q), f = frac(q);
    f = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(lerp(dustHash(i), dustHash(i + float3(1.0, 0.0, 0.0)), f.x),
                     lerp(dustHash(i + float3(0.0, 1.0, 0.0)), dustHash(i + float3(1.0, 1.0, 0.0)), f.x), f.y),
                lerp(lerp(dustHash(i + float3(0.0, 0.0, 1.0)), dustHash(i + float3(1.0, 0.0, 1.0)), f.x),
                     lerp(dustHash(i + float3(0.0, 1.0, 1.0)), dustHash(i + float3(1.0, 1.0, 1.0)), f.x), f.y), f.z);
}
float dustCloud(float3 p) {
    float g = dustNoise(p * float3(0.0012, 0.004, 0.004));
    return g * g * 2.2;
}
float dustAmount(float3 e, float3 w, float4 dust) {
    float3 drift = float3(dust.y, 0.0, dust.z);
    float d = length(w - e);
    float3 nearP = e + (w - e) * min(1.0, 250.0 / max(d, 1.0));
    float n = 0.1 + (dustCloud(nearP + drift) + dustCloud(lerp(e, w, 0.5) + drift) + dustCloud(w + drift)) / 3.0 * 1.6;
    return 1.0 - exp(-dust.x * n * (d + 300.0) / dust.w);
}
static const float kVeilFirst = 500.0;
static const float kVeilStep = 700.0;
static const float kVeilSlant = 0.577;
static const float kVeilAcross = 0.008;
static const float kVeilAlong = 0.0007;
static const float kVeilLow = 0.5;
static const float kVeilHigh = 0.85;
static const float kVeilMax = 0.85;
float veilAmount(float3 e, float3 w, float4 veil, float gust) {
    float d = length(w - e);
    if (d < kVeilFirst) return 0.0;
    float3 dir = (w - e) / d;
    float sum = 0.0;
    // (fixed counts, no data-dependent `break`: each step weighted 0 past the
    // surface instead - the same sum)
    for (int k = 0; k < 3; ++k) {
        float tk = kVeilFirst + (float)k * kVeilStep;
        float3 p = e + dir * min(tk, d);
        float3 q = float3((p.x + kVeilSlant * p.y + gust * (p.y - e.y)) * kVeilAcross, (p.y - veil.y) * kVeilAlong,
                          p.z * kVeilAcross);
        sum += tk > d ? 0.0 : smoothstep(kVeilLow, kVeilHigh, dustNoise(q));
    }
    return veil.x * (1.0 - exp(-d / veil.z)) * sum / 3.0 * kVeilMax;
}
static const float kPuddleBroad = 0.004;
static const float kPuddleFine = 0.011;
static const float kPuddleFineShare = 0.3;
static const float kPuddleDry = 0.52;
static const float kPuddleFull = 0.68;
static const float2 kPuddleFilm = float2(0.5, 1.8);
static const float2 kPuddleMirror = float2(0.5, 2.2);
static const float2 kPuddleRipples = float2(0.6, 1.6);
static const float kPuddleFresnel = 0.18;
float puddleMask(float2 xz) {
    float n = dustNoise(float3(xz.x * kPuddleBroad, 0.0, xz.y * kPuddleBroad)) * (1.0 - kPuddleFineShare) +
              dustNoise(float3(xz.x * kPuddleFine, 3.7, xz.y * kPuddleFine)) * kPuddleFineShare;
    return smoothstep(kPuddleDry, kPuddleFull, n);
}
static const float kWetBodyDark = 0.3;
static const float kWetBodySat = 0.35;
static const float kWetBodySheen = 0.75;
static const float kWetBodyRim = 5.0;
static const float kWetBodyRimFilm = 0.25;
static const float kWetBodySky = 1.0;
static const float kWetBodySkyPower = 16.0;
static const float kWetBodyBeadScale = 48.0;
static const float kWetBodyBeadLo = 0.5;
static const float kWetBodyBeadHi = 0.8;
static const float kWetWallFilm = 0.6;
static const float kTrickleAcross0 = 0.83;
static const float kTrickleAcross1 = 0.56;
static const float kTrickleSpan = 5.0;
static const float kTrickleShare = 0.45;
static const float kTrickleWidth = 0.12;
static const float kTrickleLength = 40.0;
static const float kTrickleRate = 0.0625;
static const float kTrickleDark = 0.35;
static const float kTrickleRuns = 0.5;
static const float kTrickleMeander = 0.04;
static const float kTrickleWave = 0.07;
static const float kTrickleFar = 900.0;
static const float kTrickleLight = 0.22;
float2 trickles(float3 w, float clock, float rain) {
    float u = (w.x * kTrickleAcross0 + w.z * kTrickleAcross1) / kTrickleSpan;
    float col = floor(u);
    float3 h = rippleHash(float2(col, 17.0));
    if (h.z > kTrickleShare * rain) return float2(0.0, 0.0);
    float speed = kTrickleRate * (1.0 + floor(h.y * 2.0));
    float v = w.y / kTrickleLength - clock * speed + h.x * 7.0;
    if (rippleHash(float2(col, floor(v))).x > kTrickleRuns) return float2(0.0, 0.0);
    float f = frac(v);
    float centre = 0.3 + 0.4 * h.x + kTrickleMeander * sin(w.y * kTrickleWave + h.y * 6.28);
    float line = 1.0 - smoothstep(kTrickleWidth * 0.5, kTrickleWidth, abs(frac(u) - centre));
    float bead = smoothstep(0.82, 0.93, f) * (1.0 - smoothstep(0.93, 0.97, f));
    float trail = smoothstep(0.1, 0.93, f) * (1.0 - smoothstep(0.93, 0.97, f));
    return line * float2(trail, bead);
}
static const float kStreakLong = 0.30;
static const float kStreakWide = 0.035;
static const float kStreakGain = 1.2;
static const float kStreakIMax = 1.5;
static const float kStreakFar = 4000.0;
static const float kStreakFilmFull = 0.22;
static const float2 kStreakPuddle = float2(0.6, 1.4);
float3 streakOf(float3 w, float3 e, float4 posA, float4 colourI) {
    float3 l = posA.xyz - w;
    float dl = length(l);
    if (dl <= 1.0 || dl > kStreakFar || l.y >= 0.0) return float3(0.0, 0.0, 0.0);
    l /= dl;
    float3 v = normalize(e - w);
    float2 tv = v.xz;
    float tl = length(tv);
    if (tl < 1e-3) return float3(0.0, 0.0, 0.0);
    float3 tt = float3(tv.x / tl, 0.0, tv.y / tl), bb = float3(-tt.z, 0.0, tt.x);
    float3 h = normalize(l + v);
    float hn = -h.y;
    if (hn <= 1e-3) return float3(0.0, 0.0, 0.0);
    float sx = dot(h, tt) / hn, sy = dot(h, bb) / hn;
    float sv = exp(-(sx * sx / (kStreakLong * kStreakLong) + sy * sy / (kStreakWide * kStreakWide)));
    float fall = 1.0 - smoothstep(0.6 * kStreakFar, kStreakFar, dl);
    return colourI.rgb * min(colourI.a, kStreakIMax) * (sv * fall);
}
)";

// THE BODY POSED HERE (`kPosedVert`, GLES's; `todo/gxm.md` G3): `aPos` the
// REST corner, `aSlot` its mesh's slot, four rows of `uPose` a slot (three
// used), and LIT by the posed normal with `vertexlight.cpp`'s law. `uLightInfo`:
// the count, from black, the grey it starts from; `uLightTint` the body light.
constexpr const char* kPosedVert = R"(
// THE OPEN SKY a wet floor's corner carries in its phase (`encodeOpenSky`: a
// floor's -2 - open, a wall's -6 - open, under the tie's -8192 shift)
float wallOf(float ph) { ph = ph < -4096.0 ? ph + 8192.0 : ph; return ph <= -5.5 ? 1.0 : 0.0; }
float openSky(float ph) {
    ph = ph < -4096.0 ? ph + 8192.0 : ph;
    return ph <= -5.5 ? saturate(-6.0 - ph) : ph <= -1.5 ? saturate(-2.0 - ph) : 1.0;
}
float waveAt(float i, float4 w[8]) {
    float b = floor(i / 4.0);
    float c = i - b * 4.0;
    float4 v = w[(int)b];
    return c < 1.0 ? v.x : c < 2.0 ? v.y : c < 3.0 ? v.z : v.w;
}
void main(float3 aPos : POSITION, float2 aUV : TEXCOORD0, float3 aCol : TEXCOORD1, float aPhase : TEXCOORD2,
          float aSlot : TEXCOORD3, float3 aNormal : TEXCOORD4,
          uniform float4 uMvp[4], uniform float4 uTexSize, uniform float4 uWave[8], uniform float4 uPose[128],
          uniform float4 uLight[16], uniform float4 uLightInfo, uniform float4 uLightTint, uniform float4 uEye,
          out float4 oPos : POSITION, out float2 vUV : TEXCOORD0, out float3 vCol : TEXCOORD1,
          out float vDepth : TEXCOORD2, out float4 vToEye : TEXCOORD3, out float4 vWorld : TEXCOORD4,
          out float3 vBodyN : TEXCOORD5)
{
    vUV = aUV / uTexSize.xy;
    float wave = 0.0;
    if (aPhase >= 0.0) {
        float i = fmod(floor(floor(uTexSize.z) / 4.0) + floor(aPhase), 32.0);
        wave = waveAt(i, uWave);
    }
    int s = (int)floor(aSlot + 0.5) * 4;   // floor first: the compiler's int() rounds (GLES's note)
    float3 nrm = float3(dot(uPose[s].xyz, aNormal), dot(uPose[s + 1].xyz, aNormal), dot(uPose[s + 2].xyz, aNormal));
    float3 lit = (uLightInfo.y > 0.5 ? uLightInfo.zzz : aCol) * uLightTint.rgb;
    for (int i = 0; i < 8; ++i) {
        if ((float)i >= uLightInfo.x) break;
        float t = -dot(nrm, uLight[2 * i].xyz);
        float ti = clamp(t < 0.0 ? ceil(t) : floor(t), 0.0, 255.0);
        float3 a = floor(ti * uLight[2 * i + 1].rgb / 256.0) / 255.0;
        lit = min(lit + a, float3(1.0, 1.0, 1.0));
    }
    vCol = aCol * uLightTint.rgb + float3(wave, wave, wave);
    if (uLightInfo.x > 0.5 || uLightInfo.y > 0.5) vCol = lit + float3(wave, wave, wave);
    float3 wp = float3(dot(uPose[s].xyz, aPos) + uPose[s].w, dot(uPose[s + 1].xyz, aPos) + uPose[s + 1].w,
                       dot(uPose[s + 2].xyz, aPos) + uPose[s + 2].w);
    float4 p = float4(wp, 1.0);
    oPos = float4(dot(uMvp[0], p), dot(uMvp[1], p), dot(uMvp[2], p), dot(uMvp[3], p));
    vDepth = oPos.w;
    vToEye = float4(uEye.xyz - wp, wp.y);
    vWorld = float4(wp.x, wp.z, openSky(aPhase), wallOf(aPhase));
    vBodyN = nrm;
}
)";

// THE SCENE, fragment stage - `sceneFragSpecial` with the grey bank as a
// third choice: CUTOUT (a discard on the colour key, then the alpha
// divided out), FOG (linear, as the engine's), GREY (ops 150/151's rule)
constexpr const char* kSceneFrag = R"(
#ifdef WATER
WATER_GLSL
#endif
float4 main(float2 vUV : TEXCOORD0, float3 vCol : TEXCOORD1, float vDepth : TEXCOORD2, float4 vToEye : TEXCOORD3,
            float4 vWorld : TEXCOORD4, float3 vBodyN : TEXCOORD5, float2 fragXY : WPOS,
            uniform sampler2D uTex : TEXUNIT0, uniform sampler2D uEmis : TEXUNIT1, uniform sampler2D uRefl : TEXUNIT2,
            uniform float4 uFog, uniform float4 uFogColour, uniform float4 uMist
#ifdef WATER
            , uniform float4 uWaterA, uniform float4 uWaterB, uniform float4 uReflA, uniform float4 uReflBox,
            uniform float4 uDust, uniform float4 uDustColour, uniform float4 uVeil, uniform float4 uVeilColour,
            uniform float4 uStreakN, uniform float4 uStreak[32]
#endif
            ) : COLOR
{
#ifdef WATER
    // the REFLECTION's pass discards what lies below the water (Y down)
    if (uWaterB.z > 0.5 && vToEye.w > uWaterB.w) discard;
#endif
    float4 t = tex2D(uTex, vUV);
#ifdef CUTOUT
    if (t.a < 0.5) discard;
    t.rgb /= t.a;
#endif
    float3 shade = vCol;
#ifdef GREY
    float lum = floor((dot(floor(saturate(shade) * 255.0 + 0.5), float3(299.0, 587.0, 114.0)) + 0.5) / 1000.0);
    shade = float3(lum, lum, lum) / 255.0;
#endif
    float3 c = saturate(t.rgb * shade);
#ifdef WATER
    // uWaterA: water, wet (film / cover / how wet), snow, wet body;
    // uWaterB: rain, the ripples' clock, clip, clip Y
    float wetIn = uWaterA.y;
    if (uWaterA.w > 0.5 && wetIn > 0.0 && dot(vBodyN, vBodyN) > 1e-6) {
        float wetLum = dot(c, float3(0.299, 0.587, 0.114));
        c = max(lerp(float3(wetLum, wetLum, wetLum), c, 1.0 + kWetBodySat * wetIn), 0.0) * (1.0 - kWetBodyDark * wetIn);
        float3 nB = normalize(vBodyN), ve = normalize(vToEye.xyz);
        float bead = smoothstep(kWetBodyBeadLo, kWetBodyBeadHi, dustNoise(float3(vUV * kWetBodyBeadScale, 0.5)));
        float rim = pow(1.0 - abs(dot(nB, ve)), kWetBodyRim) * lerp(kWetBodyRimFilm, 1.0, bead);
        float sky = pow(max(-reflect(-ve, nB).y, 0.0), kWetBodySkyPower) * kWetBodySky * bead;
        c = saturate(c + kWetBodySheen * wetIn * (rim + sky) * shade);
    }
    if (uWaterA.z > 0.5 && wetIn > 0.0)
        c = lerp(c, saturate(c / max(t.rgb, float3(0.04, 0.04, 0.04)) * 0.9), wetIn * vWorld.z *
                 saturate((1.0 - dot(t.rgb, float3(0.299, 0.587, 0.114))) * 1.4));
#endif
#ifdef FOG
    c = lerp(uFogColour.rgb, c, saturate((uFog.y - vDepth) / (uFog.y - uFog.x)));
#endif
#ifdef MIST
    // THE MIST (`View::mist`, the remaster's A4 - GLES's `waterVariant` rule):
    // a height fog thickest at the ground (Y DOWN), the ray's mean density
    {
        float H = max(uMist.z, 1.0);
        float h0 = max(uMist.y - (vToEye.w + vToEye.y), 0.0), h1 = max(uMist.y - vToEye.w, 0.0);
        float dist = length(vToEye.xyz);
        float mean = abs(h1 - h0) > 1.0 ? H * (exp(-h0 / H) - exp(-h1 / H)) / (h1 - h0) : exp(-h0 / H);
        c = lerp(c, uFogColour.rgb, 1.0 - exp(-uMist.x * dist * mean / 1500.0));
    }
#endif
#ifdef WATER
    {
        float3 wp = float3(vWorld.x, vToEye.w, vWorld.y);
        float mistable = uFog.z;   // not one of the fog's exclusions
        if (uDust.x > 0.0 && mistable > 0.5) c = lerp(c, uDustColour.rgb, dustAmount(wp + vToEye.xyz, wp, uDust));
        float open = vWorld.z;
        bool wall = vWorld.w > 0.5;
        float wetF = uWaterA.z > 0.5 || uWaterA.w > 0.5 ? 0.0 : uWaterA.y;
        float pud = 0.0;
        if (wetF > 0.0 && !wall) pud = puddleMask(vWorld.xy) * uVeil.w;
        float wetHere = wetF > 0.0 ? open * lerp(kPuddleMirror.x, kPuddleMirror.y, pud) : 1.0;
        c *= 1.0 - wetF * open * (wall ? kWetWallFilm : lerp(kPuddleFilm.x, kPuddleFilm.y, pud));
        float3 rip = float3(0.0, 0.0, 0.0);
        if (wetF > 0.0 && uWaterB.x > 0.0 && open > 0.0 && wall) {
            float nearT = 1.0 - smoothstep(kTrickleFar * 0.6, kTrickleFar, length(vToEye.xyz));
            float2 tr = trickles(wp, uWaterB.y, uWaterB.x) * open * nearT;
            c = c * (1.0 - kTrickleDark * tr.x) + kTrickleLight * tr.y;
        } else if (wetF > 0.0 && uWaterB.x > 0.0 && open > 0.0) {
            rip = ripples(vWorld.xy, uWaterB.y, uWaterB.x) * open * lerp(kPuddleRipples.x, kPuddleRipples.y, pud);
            c += kRippleLight * rip.z;
        }
        if (wetF > 0.0 && !wall && open > 0.0 && uStreakN.y > 0.0) {
            float3 st = float3(0.0, 0.0, 0.0);
            for (int i = 0; i < 16; ++i)
                if ((float)i < uStreakN.x) st += streakOf(wp, wp + vToEye.xyz, uStreak[2 * i], uStreak[2 * i + 1]);
            c += st * (kStreakGain * uStreakN.y * min(wetF / kStreakFilmFull, 1.0) * open *
                       lerp(kStreakPuddle.x, kStreakPuddle.y, pud));
        }
        if (uWaterA.x > 0.0) {
            float ct = abs(normalize(vToEye.xyz).y);
            float f = max(0.02 + 0.98 * pow(1.0 - ct, 5.0), kPuddleFresnel * pud);
            float2 at = fragXY + rip.xy * 0.02 * (0.5 / uReflA.y);
            c += tex2D(uRefl, clamp(at * uReflA.xy + uReflA.zw, uReflBox.xy, uReflBox.zw)).rgb * uWaterA.x * f * wetHere;
        }
        if (uVeil.x > 0.0 && mistable > 0.5)
            c = lerp(c, uVeilColour.rgb, veilAmount(wp + vToEye.xyz, wp, uVeil, uVeilColour.w));
    }
#endif
#ifdef BLOOM
    return float4(c, tex2D(uEmis, vUV).r);   // the light map in alpha: the glow's source
#else
    return float4(c, 0.0);                   // no light here
#endif
}
)";

// A FULL-SCREEN QUAD's vertex stage - the present's, the clear's: `aPos` 0..1
// over the destination rectangle `uDst` (x, y, w, h in NDC); `vPx` the
// picture's pixel, top-left origin, and `vCell` the dither cell
constexpr const char* kQuadVert = R"(
void main(float2 aPos : POSITION, uniform float4 uDst, uniform float4 uPic,
          out float4 oPos : POSITION, out float2 vTex : TEXCOORD0, out float2 vCell : TEXCOORD1)
{
    float2 px = float2(aPos.x, 1.0 - aPos.y) * uPic.xy;   // uPic: picture w, h, texture w, h
    vTex = px / uPic.zw;
    vCell = px / 4.0;
    oPos = float4(uDst.x + aPos.x * uDst.z, uDst.y + aPos.y * uDst.w, 0.5, 1.0);
}
)";

// THE PRESENT, the world's dithered picture - `kPresentLightFrag`: the 4x4
// offsets from their own texture (`kOffsetBias` added), one rounding to 565,
// the 565 expanded as the original's device did
// ...with the REMASTER's post pass folded in (`kPostFrag`'s final mode and
// `kPresentGradeFrag`, GLES's - keep in step): BLOOM the glow screen-blended,
// GRADE the city's LUT strip, each its result rounded to 8 bits as GLES's
// target would hold it; DITHER the 565 rounding (else a plain copy)
constexpr const char* kPresentFrag = R"(
float3 graded(float3 c, sampler2D lut, float n) {
    c = saturate(c);
    float bs = c.b * (n - 1.0);
    float b0 = floor(bs);
    float b1 = min(b0 + 1.0, n - 1.0);
    float t = bs - b0;
    float2 inv = float2(1.0 / (n * n), 1.0 / n);
    float2 rg = c.rg * (n - 1.0) + 0.5;
    float3 a = tex2D(lut, (float2(b0 * n, 0.0) + rg) * inv).rgb;
    float3 b = tex2D(lut, (float2(b1 * n, 0.0) + rg) * inv).rgb;
    return lerp(a, b, t);
}
float4 main(float2 vTex : TEXCOORD0, float2 vCell : TEXCOORD1,
            uniform sampler2D uPic : TEXUNIT0, uniform sampler2D uOffset : TEXUNIT1,
            uniform sampler2D uLut : TEXUNIT2, uniform sampler2D uGlow : TEXUNIT3, uniform float4 uPost) : COLOR
{
    float3 c = tex2D(uPic, vTex).rgb;
#ifdef BLOOM
    {
        float3 g = min(tex2D(uGlow, vTex).rgb * uPost.x, float3(1.0, 1.0, 1.0));
        c = 1.0 - (1.0 - c) * (1.0 - g);
        c = floor(c * 255.0 + 0.5) / 255.0;
    }
#endif
#ifdef GRADE
    c = floor(graded(c, uLut, uPost.y) * 255.0 + 0.5) / 255.0;
#endif
#ifndef DITHER
    return float4(c, 1.0);
#else
    float3 v = saturate(c + tex2D(uOffset, vCell).rgb - 8.0 / 255.0);
    float3 n = floor(v * float3(31.0, 63.0, 31.0) + 0.5);
    return float4((n * float3(8.0, 4.0, 8.0) + floor(n * float3(0.25, 0.0625, 0.25))) / 255.0, 1.0);
#endif
}
)";

// THE GLOW (`kPostFrag`'s modes 0 and 1, GLES's): DOWN, the frame's light
// (`rgb * a`, the light map the scene wrote) at a quarter size from four taps;
// BLUR, 21 taps of sigma 4 along `uDir`. The glow images are RGBA8, linear.
constexpr const char* kGlowDownFrag = R"(
float4 main(float2 vTex : TEXCOORD0, float2 vCell : TEXCOORD1, uniform sampler2D uSrc : TEXUNIT0,
            uniform float4 uSrcInv) : COLOR
{
    float3 acc = float3(0.0, 0.0, 0.0);
    for (int j = -1; j <= 1; j += 2)
        for (int i = -1; i <= 1; i += 2) {
            float4 t = tex2D(uSrc, vTex + float2((float)i, (float)j) * uSrcInv.xy);
            acc += t.rgb * t.a;
        }
    return float4(acc * 0.25, 1.0);
}
)";
constexpr const char* kGlowBlurFrag = R"(
float4 main(float2 vTex : TEXCOORD0, float2 vCell : TEXCOORD1, uniform sampler2D uSrc : TEXUNIT0,
            uniform float4 uSrcInv) : COLOR
{
    float3 acc = float3(0.0, 0.0, 0.0);
    float wsum = 0.0;
    for (int k = -10; k <= 10; ++k) {
        float w = exp(-(float)(k * k) / 32.0);
        acc += tex2D(uSrc, vTex + uSrcInv.zw * uSrcInv.xy * (float)k).rgb * w;
        wsum += w;
    }
    return float4(acc / wsum, 1.0);
}
)";

// ...the plain copy: a 565 surface the CPU composed, or the world undithered
constexpr const char* kCopyFrag = R"(
float4 main(float2 vTex : TEXCOORD0, float2 vCell : TEXCOORD1, uniform sampler2D uPic : TEXUNIT0) : COLOR
{
    return float4(tex2D(uPic, vTex).rgb, 1.0);
}
)";

// THE INTERFACE AS AN OVERLAY (`kOverlayFrag`, GLES's; `todo/gxm.md` G2): the
// CPU's frame C with the world's pixels left as the KEY (0xF81F), M how much
// of the world shows through; the blend (ONE, SRC_ALPHA) makes `C + world * M`
// over the world already presented. The colour fade over everything.
constexpr const char* kOverlayFrag = R"(
float4 main(float2 vTex : TEXCOORD0, float2 vCell : TEXCOORD1, uniform sampler2D uPic : TEXUNIT0,
            uniform sampler2D uMask : TEXUNIT1, uniform float4 uFade) : COLOR
{
    float3 c = tex2D(uPic, vTex).rgb;
    float3 k = floor(c * float3(31.0, 63.0, 31.0) + 0.5);
    float4 o = float4(c, tex2D(uMask, vTex).r);
    if (k.r > 30.5 && k.g < 0.5 && k.b > 30.5) o = float4(0.0, 0.0, 0.0, 1.0);
    return float4(o.rgb * (1.0 - uFade.a) + uFade.rgb * uFade.a, o.a * (1.0 - uFade.a));
}
)";

// THE CLEAR: libgxm has no clear command, so a quad in the colour
constexpr const char* kClearFrag = R"(
float4 main(float2 vTex : TEXCOORD0, float2 vCell : TEXCOORD1, uniform float4 uColour) : COLOR
{
    return uColour;
}
)";

}  // namespace omk::gxmsh
