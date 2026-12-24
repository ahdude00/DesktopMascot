#include "Sculpt.h"

#include <QHash>
#include <QPainter>
#include <QVector>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <thread>
#include <vector>

namespace Sculpt {
namespace {

struct V3 {
    float x = 0, y = 0, z = 0;
};
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline V3 operator*(V3 a, V3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float len(V3 a) { return std::sqrt(dot(a, a)); }
inline float len2(float x, float y) { return std::sqrt(x * x + y * y); }
inline V3 norm(V3 a) { return a * (1 / std::max(1e-6f, len(a))); }
inline float clamp01(float v) { return std::clamp(v, 0.f, 1.f); }
inline float mixf(float a, float b, float k) { return a + (b - a) * k; }
inline V3 mix(V3 a, V3 b, float k) { return a + (b - a) * k; }
inline float sstep(float a, float b, float v)
{
    const float t = clamp01((v - a) / (b - a));
    return t * t * (3 - 2 * t);
}
// sRGB renk -> doğrusal ışık
inline V3 rgb(int hex)
{
    const auto f = [](int v) { return std::pow(float(v) / 255.f, 2.2f); };
    return {f((hex >> 16) & 255), f((hex >> 8) & 255), f(hex & 255)};
}

// ---------------------------------------------------------------- gürültü

inline float hash(int x, int y, int z)
{
    unsigned h = unsigned(x) * 374761393u + unsigned(y) * 668265263u + unsigned(z) * 2147483647u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xffff) / 65535.f;
}
float noise(V3 p)
{
    const float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
    const int x = int(fx), y = int(fy), z = int(fz);
    const auto s = [](float t) { return t * t * (3 - 2 * t); };
    const float u = s(p.x - fx), v = s(p.y - fy), w = s(p.z - fz);
    const auto row = [&](int yy, int zz) { return mixf(hash(x, yy, zz), hash(x + 1, yy, zz), u); };
    return mixf(mixf(row(y, z), row(y + 1, z), v), mixf(row(y, z + 1), row(y + 1, z + 1), v), w) * 2 - 1;
}

// ---------------------------------------------------------------- temel şekiller

inline float sphere(V3 p, float r) { return len(p) - r; }
inline float ellipsoid(V3 p, V3 r)
{
    const float k0 = len({p.x / r.x, p.y / r.y, p.z / r.z}), k1 = len({p.x / (r.x * r.x), p.y / (r.y * r.y), p.z / (r.z * r.z)});
    return k1 < 1e-6f ? -std::min({r.x, r.y, r.z}) : k0 * (k0 - 1) / k1;
}
inline float box(V3 p, V3 h, float r) // h: yarı boyutlar, r: köşe yuvarlaklığı
{
    const V3 q{std::abs(p.x) - h.x + r, std::abs(p.y) - h.y + r, std::abs(p.z) - h.z + r};
    return len({std::max(q.x, 0.f), std::max(q.y, 0.f), std::max(q.z, 0.f)}) + std::min(std::max({q.x, q.y, q.z}), 0.f) - r;
}
inline float rect2(float x, float y, float hx, float hy, float r)
{
    const float qx = std::abs(x) - hx + r, qy = std::abs(y) - hy + r;
    return len2(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
}
inline float capsule(V3 p, V3 a, V3 b, float ra, float rb) // uçları farklı kalınlıkta
{
    const V3 pa = p - a, ba = b - a;
    const float h = clamp01(dot(pa, ba) / dot(ba, ba));
    return len(pa - ba * h) - mixf(ra, rb, h);
}
inline float cylY(V3 p, float r, float h, float round)
{
    const float dx = len2(p.x, p.z) - r + round, dy = std::abs(p.y) - h + round;
    return std::min(std::max(dx, dy), 0.f) + len2(std::max(dx, 0.f), std::max(dy, 0.f)) - round;
}
inline float torusY(V3 p, float R, float r) { return len2(len2(p.x, p.z) - R, p.y) - r; }
inline float smin(float a, float b, float k)
{
    const float h = std::max(k - std::abs(a - b), 0.f) / k;
    return std::min(a, b) - h * h * k * .25f;
}
inline float smax(float a, float b, float k) { return -smin(-a, -b, k); }

// ---------------------------------------------------------------- malzemeler

enum Mat { Shell, Orange, Joint, Screen, Red, Fur, White, Wood, Steel, MugRed, Coffee, SnowM, Leaf, Gold, Trunk, GiftR, GiftB, GiftY, RibbonY,
           RibbonW, RibbonR, BallR, BallB, BallY, BallP, Ginger, Choco, Icing, CandyG, Skin, Hide, Antler, Sack, GlowY, MatCount };
struct Material {
    V3 col;
    float rough, spec, metal, sheen, soft; // soft: ışığın yüzeyin içine yayılması (kar, tüy, plastik)
};
const Material& material(int m)
{
    static const Material t[MatCount] = {
        {rgb(0xFBFCFE), .30f, 1.0f, 0, 0, .30f},   // Shell
        {rgb(0xFF8F08), .28f, 1.0f, 0, 0, .22f},   // Orange
        {rgb(0x36424E), .42f, .7f, 0, 0, 0},       // Joint
        {rgb(0x0B1226), .10f, 1.0f, 0, 0, 0},      // Screen
        {rgb(0xC4161F), .85f, .25f, 0, .5f, .15f}, // Red
        {rgb(0xF7F9FC), .95f, .10f, 0, .5f, .55f}, // Fur
        {rgb(0xFFFFFF), .5f, .5f, 0, 0, .3f},      // White
        {rgb(0xC07A44), .45f, .7f, 0, 0, .05f},    // Wood
        {rgb(0x66768A), .32f, 1.0f, .55f, 0, 0},   // Steel
        {rgb(0xCF2B3B), .22f, 1.0f, 0, 0, .12f},   // MugRed
        {rgb(0x3B1D0E), .12f, 1.0f, 0, 0, 0},      // Coffee
        {rgb(0xF4F8FD), .80f, .25f, 0, .25f, .6f}, // SnowM
        {rgb(0x238A48), .75f, .35f, 0, .25f, .15f}, // Leaf
        {rgb(0xF4B32A), .24f, 1.0f, .8f, 0, 0},    // Gold
        {rgb(0x7A4A28), .8f, .2f, 0, 0, 0},        // Trunk
        {rgb(0xD22B3B), .34f, .9f, 0, 0, .08f},    // GiftR
        {rgb(0x2D6CD0), .34f, .9f, 0, 0, .08f},    // GiftB
        {rgb(0xF0B232), .34f, .9f, 0, 0, .08f},    // GiftY
        {rgb(0xFFDF7E), .25f, 1.0f, .3f, 0, .1f},  // RibbonY
        {rgb(0xF5F8FC), .25f, 1.0f, 0, 0, .1f},    // RibbonW
        {rgb(0xD22B3B), .25f, 1.0f, 0, 0, .1f},    // RibbonR
        {rgb(0xE0283A), .12f, 1.0f, .55f, 0, 0},   // BallR
        {rgb(0x2F6FE0), .12f, 1.0f, .55f, 0, 0},   // BallB
        {rgb(0xF3B225), .12f, 1.0f, .55f, 0, 0},   // BallY
        {rgb(0x8E4FE0), .12f, 1.0f, .55f, 0, 0},   // BallP
        {rgb(0xB9682E), .75f, .35f, 0, .1f, .12f}, // Ginger
        {rgb(0x5E3118), .50f, .7f, 0, 0, .05f},    // Choco
        {rgb(0xFFFDF8), .45f, .7f, 0, .1f, .55f},  // Icing
        {rgb(0x2FB45A), .16f, 1.0f, 0, 0, .3f},    // CandyG
        {rgb(0xF3B189), .55f, .4f, 0, 0, .35f},    // Skin
        {rgb(0x9A6236), .80f, .3f, 0, .4f, .12f},  // Hide
        {rgb(0xCBA878), .60f, .4f, 0, 0, .1f},     // Antler
        {rgb(0x8C5A33), .90f, .15f, 0, .4f, .08f}, // Sack
        {rgb(0xFFC94D), .30f, .8f, 0, 0, .8f},     // GlowY
    };
    return t[m];
}

struct Hit {
    float d;
    int m;
};
inline void add(Hit& h, float d, int m)
{
    if (d < h.d)
        h = {d, m};
}

// ---------------------------------------------------------------- parçalar (y aşağı, z izleyiciye doğru)

Hit head(V3 p, bool)
{
    const V3 q = p - V3{0, -59, 0};
    float shell = box(q, {70, 57, 50}, 47);
    // Ekranın oturduğu yuva: kenarı yumuşak pahlı
    const float hole2 = rect2(p.x, p.y + 60, 58, 45, 33);
    shell = smax(shell, -std::max(hole2, 38 - p.z), 5);
    // Ön ve arka kabuğun birleştiği ince ek yeri
    shell += .9f * (1 - sstep(0, 1.1f, std::abs(p.z + 4)));
    Hit h{shell, Shell};
    const float bulge = 4 * (1 - clamp01((p.x * p.x) / (62 * 62.f) + (p.y + 60) * (p.y + 60) / (50 * 50.f)));
    add(h, std::max(rect2(p.x, p.y + 60, 56.5f, 43.5f, 32), std::abs(p.z - 34 - bulge) - 6) - .6f, Screen);
    const V3 e{std::abs(p.x) - 72.5f, p.y + 59, p.z};
    float ear = box(e, {10, 22.5f, 19}, 8.5f);
    const float gy = std::abs(p.y + 57) < 9 ? std::abs(std::fmod(p.y + 57 + 60, 6.f) - 3) : 3;
    ear += .9f * (1 - sstep(.3f, 1.4f, 3 - gy)) * sstep(3, 6, e.x) * (gy < 3 ? 1 : 0);
    add(h, ear, Orange);
    add(h, box(p - V3{0, -117, 0}, {10, 5, 10}, 4), Joint); // antenin tabanı
    return h;
}

Hit body(V3 p, bool)
{
    const V3 q = p - V3{0, -49, 0};
    float shell = box(q, {42, 33, 33}, 27);
    const float seam = p.y + 25.5f + p.x * p.x * .0052f; // karın kapağının ek yeri
    shell += 1.1f * (1 - sstep(0, 1.2f, std::abs(seam)));
    Hit h{shell, Shell};
    const float lamp = len2(p.x, p.y + 52);
    add(h, len2(std::abs(lamp - 8.4f), p.z - 32.6f) - 2.2f, Steel);
    add(h, std::max(lamp - 8, std::abs(p.z - 30) - 2.6f), Joint);
    add(h, cylY(p - V3{0, -84, 0}, 15, 9, 3), Joint); // boyun
    return h;
}

Hit boot(V3 p, bool)
{
    float d = smin(box(p, {15.5f, 9, 13}, 8.5f), ellipsoid(p - V3{0, 2.5f, 8}, {15.5f, 7.5f, 12}), 5);
    d = smax(d, p.y - 8.8f, 1.5f);
    d += .8f * (1 - sstep(0, .9f, std::abs(p.y - 4.2f)));
    return {d, p.y > 4.2f ? int(Joint) : int(Orange)};
}

Hit arm(V3 p, bool) // omuz (0,0), bilek aşağıda
{
    Hit h{capsule(p, {0, 0, 0}, {0, 17, 0}, 7.4f, 6.4f), Shell};
    add(h, torusY(p - V3{0, 14.5f, 0}, 5.6f, 2.5f), Joint);
    return h;
}

Hit mitt(V3 p, bool) // bileğin 24 birim altı merkez; başparmak -x yönünde
{
    float d = ellipsoid(p, {9.3f, 9.2f, 8.4f});
    d = smin(d, capsule(p, {-6, -1, 3}, {-10, -6, 4}, 3.6f, 3.0f), 3);
    return {d, Orange};
}

// Şapkanın omurgası: kübik bir Bezier boyunca incelen on iki parça
constexpr int kSpineN = 12;
struct Spine {
    V3 at[kSpineN + 1];
    float r[kSpineN + 1];
};
Spine makeSpine()
{
    Spine o{};
    for (int i = 0; i <= kSpineN; ++i) {
        const float u = float(i) / float(kSpineN), v = 1 - u;
        const float a = v * v * v, b = 3 * v * v * u, c = 3 * v * u * u, e = u * u * u;
        o.at[i] = {a * 0 + b * -8 + c * 44 + e * 60, a * 4 + b * -50 + c * -66 + e * -27, 0};
        o.r[i] = 45 * std::pow(1 - u, .92f) + 5.5f * u + 7 * u * v;
    }
    return o;
}

Hit santa(V3 p, bool fine) // tabanın ortası (0,0)
{
    static const Spine s = makeSpine();
    const V3 q{p.x, p.y, p.z * 1.05f};
    float d = 1e9f;
    for (int i = 0; i < kSpineN; ++i)
        d = smin(d, capsule(q, s.at[i], s.at[i + 1], s.r[i], s.r[i + 1]), 5);
    d = std::max(d, p.y - 5);
    if (d > 6 && std::abs(p.y - 2) > 24)
        return {d - 2, Red};
    const float fold = std::sin(p.x * .16f + p.y * .23f + std::sin(p.y * .09f) * 2) * .7f + std::sin(p.x * .31f - p.y * .11f) * .3f;
    d += fold * sstep(4, -18, p.y) + (fine ? noise(p * .9f) * .22f : 0);
    Hit h{d * .8f, Red};
    const V3 f{p.x, p.y - 2 - p.x * p.x * .0018f, p.z};
    const bool close = fine && std::abs(f.y) < 14;
    const float tube = 10.2f + (close ? noise(p * .16f) * 1.6f + noise(p * .45f) * 1.0f + noise(p * 1.3f) * .55f : 0);
    add(h, torusY({f.x * .98f, f.y, f.z * 1.02f}, 44, tube) * .75f, Fur);
    return h;
}

Hit pompom(V3 p, bool fine) { return {(sphere(p, 9.6f) + (fine ? noise(p * .5f) * .8f + noise(p * 1.4f) * .5f : 0)) * .75f, Fur}; }
Hit ballPart(V3 p, bool) { return {sphere(p, 7.6f), Orange}; }

Hit desk(V3 p, bool)
{
    const float grain = std::sin(p.z * 1.1f + std::sin(p.x * .08f) * 3) * .12f;
    Hit h{box(p - V3{0, -15.5f, 0}, {52, 4.5f, 22}, 3) + grain, Wood};
    for (float s : {-1.f, 1.f})
        add(h, capsule(p, {s * 38, -12, 14}, {s * 42, -2, 16}, 3.6f, 2.8f), Trunk);
    return h;
}

Hit laptop(V3 p, bool) // kapağının arkası bize dönük
{
    const V3 q{p.x, p.y + 35, p.z - (p.y + 35) * .18f};
    Hit h{box(q, {31, 16, 2.2f}, 2), Steel};
    add(h, box(p - V3{0, -20.5f, -8}, {31, 1.6f, 14}, 1.4f), Steel);
    return h;
}

Hit mug(V3 p, bool)
{
    float cup = cylY(p - V3{0, -8.5f, 0}, 13, 13.5f, 3);
    cup = smax(cup, -cylY(p - V3{0, -14, 0}, 10.6f, 13, 1), 1);
    const V3 t = p - V3{14, -8.5f, 0};
    const float ring = len2(len2(t.x, t.y) - 7, t.z) - 2.4f;
    Hit h{smin(cup, std::max(ring, 12 - p.x), 2), MugRed};
    add(h, cylY(p - V3{0, -12, 0}, 11, 7, .5f), Coffee);
    return h;
}

Hit snowball(V3 p, bool fine) { return {(sphere(p, 30) + (fine ? noise(p * .11f) * 1.1f + noise(p * .5f) * .35f + noise(p * 1.7f) * .16f : 0)) * .85f, SnowM}; }

struct Bauble {
    V3 c;
    float r;
    int m;
};

Hit tree(V3 p, bool fine)
{
    // Hafif yukarıdan bakış: katların derinliği görünsün
    const float ca = .985f, sa = .173f;
    p = {p.x, p.y * ca + p.z * sa, -p.y * sa + p.z * ca};
    struct Tier {
        float top, bottom, r;
    };
    static const Tier tiers[] = {{-168, -48, 88}, {-216, -104, 71}, {-258, -160, 54}, {-296, -212, 37}};
    Hit h{1e9f, Leaf};
    const float ang = std::atan2(p.x, p.z), rad = len2(p.x, p.z);
    float leaf = 1e9f, snowBand = 1e9f;
    for (const Tier& t : tiers) {
        if (p.y < t.top - 14 || p.y > t.bottom + 22) {
            leaf = std::min(leaf, std::max({t.top - 12 - p.y, p.y - t.bottom - 18, 4.f}));
            continue;
        }
        const float k = (p.y - t.top) / (t.bottom - t.top);
        const float scallop = std::abs(std::sin(ang * 5 + t.r)) * 7;
        const float edge = t.r * std::pow(clamp01(k), .82f);
        const float slope = .72f;
        float d = std::max((rad - edge) * slope, p.y - t.bottom - scallop + (rad / t.r) * 4);
        leaf = smin(leaf, d, 4);
        snowBand = std::min(snowBand, std::abs(p.y - t.bottom + 6 - scallop));
    }
    if (fine && leaf < 6) { // ibreler: gövdeden dışa ve aşağı akan kabartma
        const float needles = noise({ang * 13, p.y * .11f + rad * .08f, rad * .1f}) * 2.4f + noise({ang * 36, p.y * .34f, rad * .22f}) * 1.3f;
        leaf += needles * sstep(6, 2.2f, leaf); // yalnızca yüzeyde
    }
    add(h, leaf * .62f, Leaf);
    if (p.y > -60)
        add(h, cylY(p - V3{0, -26, 0}, 13 + (fine ? noise(p * .3f) : 0), 28, 3), Trunk);
    // Kar yığını
    if (p.y > -40)
        add(h, (ellipsoid(p - V3{0, 12, 0}, {116, 22, 62}) + (fine ? noise(p * .06f) * 3 + noise(p * .4f) * .5f : 0)) * .8f, SnowM);
    if (h.d > 26) // uzaktaki ışın için süslere tek tek bakmaya değmez: en çok bu kadar yakındırlar
        return {h.d - 16, h.m};
    // Süsler
    static const Bauble baubles[] = {{{-46, -74, 62}, 8.2f, BallR}, {{40, -76, 64}, 7.8f, BallB}, {{-4, -66, 80}, 8.6f, BallY},
                                     {{66, -58, 42}, 7, BallP},     {{-68, -56, 40}, 6.8f, BallB}, {{-27, -128, 55}, 7.4f, BallP},
                                     {{26, -126, 57}, 7.8f, BallR}, {{52, -112, 32}, 6.4f, BallY}, {{-52, -112, 30}, 6.2f, BallR},
                                     {{-14, -182, 42}, 6.6f, BallB}, {{16, -180, 42}, 6.6f, BallY}, {{0, -230, 27}, 5.6f, BallR}};
    for (const Bauble& b : baubles) {
        const V3 q = p - b.c;
        if (std::abs(q.y) > b.r + 6 + h.d || std::abs(q.x) > b.r + 2 + h.d)
            continue;
        add(h, sphere(q, b.r), b.m);
        add(h, cylY(q - V3{0, -b.r - 1, 0}, 2.1f, 1.8f, .5f), Gold);
    }
    // Zincir süs: her katı saran, aşağı sarkan altın boncuklar
    static const float garland[][2] = {{-84, 62}, {-138, 47}, {-190, 33}, {-238, 20}};
    for (const auto& g : garland) {
        if (std::abs(p.y - g[0]) > 14 + h.d)
            continue;
        const float beads = 1.9f + .7f * std::sin(ang * g[1] * .9f);
        add(h, len2(rad - g[1] - 6.5f, p.y - g[0] - 7 * std::cos(ang * 3)) - beads - .8f, Gold);
    }
    // Yıldız
    if (p.y < -270) {
        const V3 q = p - V3{0, -304, 0};
        const float a = std::atan2(q.x, -q.y), seg = 6.2831853f / 5;
        const float m = std::abs(std::fmod(a + seg * 10.5f, seg) - seg * .5f), rr = len2(q.x, q.y);
        const float edge = rr * std::cos(m) * .62f + rr * std::sin(m) * .95f - 11.2f;
        add(h, std::max(edge, std::abs(q.z) * 1.2f - 6 + rr * .28f) * .7f, Gold);
    }
    // Hediyeler
    const auto gift = [&](V3 c, V3 s, int m, int ribbon) {
        const V3 q = p - c;
        const float cube = box(q, s, 2);
        if (cube > 14 + std::max(h.d, 0.f))
            return;
        add(h, cube, m);
        add(h, box(q - V3{0, -s.y + 2, 0}, {s.x + 1.8f, 4, s.z + 1.8f}, 1.6f), m);
        if (std::abs(q.x) < 3.4f || std::abs(q.z) < 3.4f)
            add(h, box(q, {s.x + 2.3f, s.y + 2.4f, s.z + 2.3f}, 2) , ribbon);
        for (float k : {-1.f, 1.f})
            add(h, len2(len2((q.x - k * 6) * .8f, q.y + s.y + 6) - 4.4f, q.z) - 2, ribbon);
    };
    if (p.y < -52 - h.d)
        return h;
    gift({-62, -12, 66}, {21, 16, 16}, GiftR, RibbonY);
    gift({62, -14, 64}, {18, 19, 15}, GiftB, RibbonW);
    gift({-20, -6, 78}, {15, 10, 13}, GiftY, RibbonR);
    return h;
}

using Map = Hit (*)(V3, bool fine); // fine: tüy, ibre gibi ince kabartmalar; gölge ve kuytu için gerekmez
// Çizgili şeker bastonu: tabanı (0,0), sapı yukarıda dir yönüne kıvrılır
void candyCane(Hit& h, V3 p, float height, float dir, float r)
{
    const float R = height * .19f;
    float d = capsule(p, {0, 0, 0}, {0, -height + R, 0}, r, r);
    const float x = p.x - dir * R, y = p.y + height - R;
    const float hook = y > 0 ? 1e9f : len2(len2(x, y) - R, p.z) - r;
    const V3 tip = p - V3{dir * 2 * R, -height + R + r * .6f, 0};
    float along = -p.y;
    if (hook < d) {
        d = hook;
        along = height - R + std::atan2(-y, -x * dir) * R;
    }
    d = std::min(d, sphere(tip, r));
    add(h, d, std::fmod(along + p.x * .5f + p.z * .6f + 200, r * 3.2f) < r * 1.6f ? int(GiftR) : int(Icing));
}

// Kurabiye ev, tabanın ortası (0,0). Pencerelerin ışığı ve bacanın dumanı canlı çizilir.
Hit house(V3 p, bool fine)
{
    const float ca = .985f, sa = .173f; // ağaç gibi hafif yukarıdan
    p = {p.x, p.y * ca + p.z * sa, -p.y * sa + p.z * ca};
    Hit h{1e9f, Ginger};
    const float ax = std::abs(p.x);
    // Duvarlar ve üçgen alınlık
    float wall = box(p - V3{0, -32, 0}, {41, 32, 30}, 2);
    wall = std::min(wall, std::max({ax * .68f - (p.y + 104) * .73f, p.y + 60, std::abs(p.z) - 30}));
    if (fine && wall < 3)
        wall += noise(p * .35f) * .35f + noise(p * 1.1f) * .18f;
    add(h, wall * .9f, Ginger);
    // Çatı: iki eğik levha, üstünde kalın krema; kenarından sarkar
    {
        const V3 a{0, -108, 0}, b{60, -52, 0};
        const V3 q{ax, p.y, 0};
        const V3 ba = b - a, pa = q - a;
        const float u = clamp01(dot(pa, ba) / dot(ba, ba)), slab = len(pa - ba * u), over = std::abs(p.z) - 38;
        add(h, smax(slab - 4.5f, over, 2), Choco);
        const float drip = 4.5f + 3.2f * std::abs(std::sin(u * 13 + (p.z > 0 ? 0 : 1)));
        const V3 up = q - V3{2.8f, -5.2f, 0} - a;
        const float u2 = clamp01(dot(up, ba) / dot(ba, ba)), top = len(up - ba * u2) - 5.2f;
        add(h, smax(top, over - 2.5f, 3), Icing);
        // Ön kenardan sarkan krema
        add(h, len2(std::max(0.f, slab - drip), p.z - 39) - 2.4f, Icing);
        // Çatı kenarındaki şekerler
        for (int i = 0; i < 5; ++i) {
            const V3 c = a + ba * (.12f + .19f * float(i));
            static const int cols[] = {GiftR, CandyG, GiftY, GiftB, BallP};
            const int k = p.x < 0 ? i : 4 - i;
            add(h, ellipsoid(V3{ax, p.y, p.z} - V3{c.x + 1, c.y - 1, 42}, {4.6f, 4.6f, 3.6f}), cols[k]);
        }
    }
    // Baca
    add(h, box(p - V3{27, -96, -6}, {8, 18, 8}, 1.5f), Ginger);
    add(h, ellipsoid(p - V3{27, -114, -6}, {11, 5, 11}), Icing);
    // Kapı
    {
        const float door = std::min(rect2(p.x, p.y + 15, 10.5f, 15, 1), len2(p.x, p.y + 29) - 10.5f);
        add(h, std::max(door, std::abs(p.z - 30) - 2.2f), Choco);
        add(h, len2(std::abs(door) - .2f, p.z - 31.5f) - 1.7f, Icing);
        add(h, sphere(p - V3{6, -16, 33.5f}, 1.9f), Gold);
    }
    // Pencereler: iki yanda kare, alınlıkta yuvarlak
    {
        const float win = rect2(ax - 26.5f, p.y + 38, 8, 9, 1.5f);
        add(h, std::max(win, std::abs(p.z - 30) - 1.4f), GlowY);
        add(h, len2(std::abs(win), p.z - 31.4f) - 1.5f, Icing);
        add(h, std::max({win, std::min(std::abs(ax - 26.5f), std::abs(p.y + 38)) - .9f, std::abs(p.z - 31.4f) - 1}), Icing);
        const float eye = len2(p.x, p.y + 73) - 8;
        add(h, std::max(eye, std::abs(p.z - 30) - 1.4f), GlowY);
        add(h, len2(std::abs(eye), p.z - 31.4f) - 1.6f, Icing);
    }
    // Duvarın dibine sıkılmış krema ve kar
    add(h, box(p - V3{0, -1, 0}, {45, 3, 34}, 3) + (fine ? std::sin(p.x * .7f) * .5f : 0), Icing);
    add(h, (ellipsoid(p - V3{0, 13, 0}, {81, 21, 56}) + (fine ? noise(p * .07f) * 2.4f : 0)) * .8f, SnowM);
    // Kapının iki yanında şeker bastonları, önünde şekerlemeler
    candyCane(h, V3{ax, p.y, p.z} - V3{59, -4, 30}, 46, -1, 4);
    static const struct { V3 c; float r; int m; } drops[] = {{{-24, -7, 46}, 5, CandyG}, {{-35, -6, 44}, 4.4f, GiftY}, {{25, -7, 46}, 5, GiftR}, {{36, -6, 44}, 4.4f, BallP}};
    for (const auto& d : drops)
        add(h, smax(ellipsoid(p - d.c, {d.r, d.r * 1.1f, d.r}), p.y + 2.5f, 1), d.m);
    return h;
}

// Geri sayım tabelası, direğin dibi (0,0); yazısı canlı çizilir
Hit signPost(V3 p, bool fine)
{
    const float grain = fine ? noise(p * V3{.06f, .5f, .4f}) * .5f : 0;
    Hit h{capsule(p, {0, 4, 0}, {0, -92, 0}, 4.6f, 4.2f) + grain, Trunk};
    float board = box(p - V3{0, -66, 7}, {41, 23, 3.6f}, 3) + grain * .6f;
    board += .8f * (1 - sstep(0, 1.2f, std::abs(p.y + 66))); // iki tahta
    add(h, board, Wood);
    for (float s : {-1.f, 1.f})
        add(h, sphere(p - V3{s * 34, -80, 10.6f}, 1.7f), Steel);
    // Üstünde kar, köşesinde dal ve çoban püskülü
    add(h, (ellipsoid(p - V3{0, -89, 6}, {42, 6 + 1.6f * std::sin(p.x * .16f), 8}) + (fine ? noise(p * .2f) : 0)) * .8f, SnowM);
    add(h, ellipsoid(p - V3{0, -96, 0}, {8, 5, 8}), SnowM);
    for (float a : {.5f, 2.5f}) {
        const V3 q = p - V3{-40, -87, 12};
        const V3 r{q.x * std::cos(a) + q.y * std::sin(a), -q.x * std::sin(a) + q.y * std::cos(a), q.z};
        add(h, ellipsoid(r - V3{7, 0, 0}, {8, 3.8f + 1.1f * std::sin(r.x * 1.3f), 1.8f}), CandyG);
    }
    add(h, std::min(sphere(p - V3{-41, -88, 15}, 3), std::min(sphere(p - V3{-36, -87, 15}, 2.8f), sphere(p - V3{-39, -83, 15}, 2.8f))), GiftR);
    add(h, (ellipsoid(p - V3{0, 9, 0}, {34, 14, 24}) + (fine ? noise(p * .1f) * 1.6f : 0)) * .8f, SnowM);
    return h;
}

// Noel Baba ve kızağı, sağa bakar; kızağın altı y = 0
Hit sleigh(V3 p, bool fine)
{
    const V3 m{p.x, p.y, std::abs(p.z)};
    float tub = box(p - V3{-2, -28, 0}, {42, 13, 19}, 9);
    tub = smin(tub, box(p - V3{-38, -44, 0}, {7, 24, 19}, 6), 14);
    tub = smin(tub, capsule(V3{p.x, p.y, p.z * .5f}, {38, -30, 0}, {52, -48, 0}, 9, 5), 12);
    tub = smax(tub, -box(p - V3{-2, -46, 0}, {30, 17, 14}, 8), 3);
    Hit h{tub, GiftR};
    add(h, len2(std::abs(tub) - .1f, p.y + 41 + (p.x < -20 ? (p.x + 20) * .9f : p.x > 30 ? (p.x - 30) * .4f : 0)) - 1.7f, Gold);
    // Altın kızaklar
    float run = capsule(m, {-46, -3, 15}, {42, -3, 15}, 2.2f, 2.2f);
    run = smin(run, capsule(m, {42, -3, 15}, {58, -12, 15}, 2.2f, 2.2f), 4);
    run = smin(run, capsule(m, {58, -12, 15}, {60, -27, 15}, 2.2f, 2), 4);
    run = std::min(run, sphere(m - V3{57, -29, 15}, 3.2f));
    for (float x : {-28.f, 2.f, 28.f})
        run = std::min(run, capsule(m, {x, -3, 15}, {x, -17, 13}, 1.8f, 1.8f));
    add(h, run, Gold);
    // Çuval ve içinden taşan hediyeler
    float sack = ellipsoid(p - V3{-22, -58, 0}, {19, 22, 16});
    sack += fine ? noise(p * .16f) * 1.6f + std::sin(std::atan2(p.x + 22, p.z) * 7) * .5f : 0;
    add(h, sack * .85f, Sack);
    const auto pack = [&](V3 c, float s, int a, int b) {
        const V3 q = p - c;
        add(h, box(q, {s, s, s}, 1.4f), a);
        if (std::min(std::abs(q.x), std::abs(q.z)) < 1.8f)
            add(h, box(q, {s + .8f, s + .8f, s + .8f}, 1.4f), b);
    };
    pack({-30, -82, 4}, 7, GiftB, RibbonW);
    pack({-15, -81, 6}, 6, GiftY, RibbonR);
    pack({-22, -90, -4}, 6, CandyG, RibbonY);
    // Noel Baba
    float coat = ellipsoid(p - V3{13, -54, 0}, {17, 19, 15});
    coat = smin(coat, capsule(m, {14, -62, 11}, {33, -57, 9}, 6.5f, 5.4f), 4);
    add(h, coat, Red);
    add(h, sphere(m - V3{38, -57, 8.5f}, 5), Joint);
    add(h, capsule(m, {30, -58, 9.2f}, {33, -57.5f, 9}, 6.4f, 6.4f), Fur);
    add(h, sphere(p - V3{17, -80, 0}, 11), Skin);
    add(h, sphere(p - V3{29.6f, -79, 0}, 3.4f), Skin);
    add(h, sphere(m - V3{26.6f, -82.5f, 5.4f}, 1.6f), Joint);
    float beard = smin(ellipsoid(p - V3{20, -71, 0}, {10, 11, 11}), ellipsoid(m - V3{26, -76.5f, 3.5f}, {5, 2.8f, 4}), 2);
    beard += fine ? noise(p * .7f) * .8f : 0;
    add(h, beard * .85f, Fur);
    add(h, capsule(p, {14, -90, 0}, {-3, -103, 0}, 10, 3), Red);
    const V3 q = p - V3{16.5f, -88, 0};
    add(h, torusY({q.x * .97f + q.y * .2f, q.y * .97f - q.x * .2f, q.z}, 9.6f, 3) + (fine ? noise(p * .8f) * .6f : 0), Fur);
    add(h, sphere(p - V3{-6, -101, 0}, 4.6f) + (fine ? noise(p * .8f) * .6f : 0), Fur);
    return h;
}

// Geyik, sağa bakar; ayakları ayrı parçadır, gövdesi y = -38'de bacaklara bağlanır
Hit deer(V3 p, bool fine)
{
    const V3 m{p.x, p.y, std::abs(p.z)};
    float d = capsule(p, {-19, -48, 0}, {17, -50, 0}, 12, 12.5f);
    d = smin(d, capsule(p, {20, -53, 0}, {31, -77, 0}, 9, 6.6f), 8);
    d = smin(d, capsule(p, {32, -81, 0}, {48, -77, 0}, 7.6f, 5), 5);
    d += fine ? noise(p * V3{.25f, .6f, .6f}) * .55f : 0;
    Hit h{d * .9f, p.y > -44 && std::abs(p.x) < 26 ? int(Antler) : int(Hide)};
    add(h, capsule(m, {28, -87, 5}, {19, -93, 11}, 3.2f, 1.4f), Hide); // kulaklar
    add(h, sphere(m - V3{38, -84, 5.4f}, 1.7f), Joint);
    add(h, sphere(p - V3{53, -78, 0}, 3.4f), Joint);
    // Boynuzlar
    float a = capsule(m, {31, -88, 3}, {24, -103, 9}, 1.9f, 1.6f);
    a = std::min(a, capsule(m, {24, -103, 9}, {30, -118, 12}, 1.6f, 1.1f));
    a = std::min(a, capsule(m, {27, -97, 6}, {39, -107, 9}, 1.5f, 1));
    a = std::min(a, capsule(m, {24, -103, 9}, {13, -112, 12}, 1.5f, 1));
    add(h, a, Antler);
    add(h, ellipsoid(p - V3{-33, -53, 0}, {5.5f, 4, 4}), Fur); // kuyruk
    // Kırmızı koşum ve altın çıngırak
    add(h, std::max(d - 1.1f, std::abs(p.x - 6) - 3), GiftR);
    const V3 n = p - V3{25, -63, 0};
    add(h, std::max(d - 1.1f, std::abs(n.x * .45f + n.y * -.9f) - 2.6f), GiftR);
    add(h, sphere(p - V3{33, -58, 0}, 3.6f), Gold);
    return h;
}

Hit deerLeg(V3 p, bool) // üst ucu (0,0)
{
    Hit h{smin(capsule(p, {0, 0, 0}, {-2, 17, 0}, 5, 3), capsule(p, {-2, 17, 0}, {1, 34, 0}, 3, 2.3f), 3), Hide};
    add(h, capsule(p, {1, 34, 0}, {2.5f, 38, 0}, 2.9f, 3.1f), Joint);
    return h;
}

Hit present(V3 p, bool) // tabanın ortası (0,0)
{
    const V3 q = p - V3{0, -16, 0};
    Hit h{box(q, {19, 16, 16}, 2), GiftR};
    add(h, box(q - V3{0, -13, 0}, {21, 4.4f, 18}, 1.8f), GiftR);
    if (std::abs(q.x) < 4 || std::abs(q.z) < 4)
        add(h, box(q, {21.7f, 18, 18.6f}, 2), RibbonY);
    for (float k : {-1.f, 1.f})
        add(h, len2(len2((q.x - k * 8) * .78f, q.y + 24) - 5.6f, q.z) - 2.3f, RibbonY);
    add(h, sphere(q - V3{0, -20, 0}, 3.6f), RibbonY);
    return h;
}

struct Def {
    Map map;
    QRectF bounds;
    float zFar;
    float outline; // dış çizgi kalınlığı, birim
};
const Def& def(Part p)
{
    static const Def d[] = {
        {head, {-88, -126, 176, 129}, 70, 1.4f},
        {head, {-62, -108, 124, 96}, 70, 0}, // cam: kafanın ekran yüzeyindeki yansıma
        {body, {-46, -97, 92, 86}, 60, 1.4f},
        {boot, {-19, -13, 38, 25}, 40, 1.4f},
        {arm, {-11, -11, 22, 40}, 30, 1.4f},
        {mitt, {-17, -13, 30, 26}, 30, 1.4f},
        {ballPart, {-10, -10, 20, 20}, 30, 1.4f},
        {santa, {-60, -86, 130, 108}, 80, 1.4f},
        {pompom, {-13, -13, 26, 26}, 30, 1.4f},
        {desk, {-56, -24, 112, 26}, 50, 1.4f},
        {laptop, {-35, -55, 70, 40}, 40, 1.4f},
        {mug, {-17, -26, 44, 35}, 40, 1.6f},
        {snowball, {-34, -34, 68, 68}, 50, 1.6f},
        {tree, {-125, -334, 250, 346}, 150, 1.2f},
        {house, {-86, -138, 172, 150}, 120, 1.2f},
        {signPost, {-54, -108, 104, 120}, 60, 1.3f},
        {sleigh, {-52, -110, 118, 114}, 60, 1.3f},
        {deer, {-42, -124, 102, 92}, 50, 1.3f},
        {deerLeg, {-9, -8, 20, 52}, 30, 1.3f},
        {present, {-26, -52, 52, 56}, 50, 1.4f},
    };
    return d[int(p)];
}

// ---------------------------------------------------------------- ışık

const V3 kKey = norm({-.55f, -.78f, .72f});
const V3 kRim = norm({.85f, -.25f, -.45f});

// Stüdyo: sol üstte büyük yumuşak kutu, sağda ince şerit ışık, altta kardan seken soğuk ışık
V3 studio(V3 d, float rough)
{
    const float up = clamp01(-d.y * .5f + .5f);
    V3 c = mix({.20f, .25f, .34f}, {.62f, .70f, .82f}, up);
    const float blur = .10f + rough * .8f;
    const float sx = d.x + .52f, sy = d.y + .62f;
    const float softbox = sstep(blur, -blur * .4f, std::max(std::abs(sx) - .30f, std::abs(sy) - .22f)) * (d.z > -.2f ? 1.f : .2f);
    c = c + V3{1, .97f, .92f} * (3.4f * softbox / (1 + rough * 2.4f));
    const float strip = sstep(blur, -blur * .3f, std::max(std::abs(d.x - .80f) - .07f, std::abs(d.y + .05f) - .55f));
    c = c + V3{.80f, .92f, 1} * (1.5f * strip / (1 + rough * 2));
    return c;
}

template <typename F>
V3 normalAt(F map, V3 p, float e)
{
    const V3 a{1, -1, -1}, b{-1, -1, 1}, c{-1, 1, -1}, d{1, 1, 1};
    return norm(a * map(p + a * e, true).d + b * map(p + b * e, true).d + c * map(p + c * e, true).d + d * map(p + d * e, true).d);
}

V3 shade(const Def& def, Part part, V3 p, V3 n, int mat)
{
    const Material& m = material(mat);
    const V3 v{0, 0, 1};
    const auto map = [&](V3 q) {
        float d = def.map(q, false).d;
        if (part == Part::Body) // kafa gövdeye gölge düşürür
            d = std::min(d, box(q - V3{0, -146, 0}, {66, 56, 46}, 44));
        return d;
    };
    const float base = std::min(0.f, map(p)); // kaba şekil, kabartmalı yüzeyin biraz üstünde kalabilir
    // Yumuşak gölge
    float sh = 1, t = 1.2f;
    for (int i = 0; i < 14 && t < 80; ++i) {
        const float d = map(p + n * .6f + kKey * t) - base;
        sh = std::min(sh, 7 * d / t);
        if (sh < .01f)
            break;
        t += std::clamp(d, 1.f, 9.f);
    }
    sh = clamp01(sh);
    sh = sh * sh * (3 - 2 * sh);
    // Kuytular
    float occ = 0, w = 1;
    for (int i = 1; i <= 5; ++i) {
        const float h = 1.6f * float(i * i) * .55f + .6f;
        occ += (h - map(p + n * h) + base) * w / h;
        w *= .72f;
    }
    const float ao = clamp01(1 - occ * .36f);

    V3 albedo = m.col;
    if (mat == Leaf) {
        // Dalların üstünde tutan kar, uçlara doğru açılan yeşil
        const float s = sstep(.30f, .62f, -n.y * .55f + noise(p * .055f) * .75f + noise(p * .16f) * .2f);
        albedo = mix(albedo * (1 + noise(p * .12f) * .3f), rgb(0xF2F7FD), s);
    } else if (mat == Wood || mat == Trunk) {
        albedo = albedo * (1 + .22f * std::sin(p.x * .35f + noise(p * V3{.05f, .5f, .3f}) * 5));
    } else if (mat == Shell) {
        albedo = albedo * (1 - .10f * sstep(-10, 40, -n.z * 30)); // yana dönen yüzeyler hafif koyu
    }

    const float ndl = dot(n, kKey), wrap = clamp01((ndl + m.soft) / (1 + m.soft));
    const float lit = wrap * mixf(1, sh, 1 - m.soft * .35f);
    const V3 key = V3{1, .965f, .91f} * (2.5f * lit);
    const float up = clamp01(-n.y * .5f + .5f);
    const V3 sky = mix({.34f, .40f, .52f}, {.80f, .88f, 1.0f}, up) * (.95f * ao);
    const float fres0 = mixf(.04f, .75f, m.metal), ndv = clamp01(n.z);
    const float fres = fres0 + (1 - fres0) * std::pow(1 - ndv, 5.f) * (1 - m.rough * .7f);
    V3 c = albedo * (key + sky) * (.40f * (1 - m.metal * .75f));
    // Işık ince yerlerden içeri sızar: gölge sınırı sıcaklaşır
    c = c + albedo * V3{1, .55f, .38f} * (m.soft * .22f * clamp01(.5f - std::abs(ndl)) * (mat == SnowM || mat == Fur ? 0.f : 1.f));

    // GGX parlaması
    const V3 hv = norm(kKey + v);
    const float ndh = clamp01(dot(n, hv)), a = std::max(.05f, m.rough * m.rough), a2 = a * a;
    const float q = ndh * ndh * (a2 - 1) + 1, D = a2 / (3.14159f * q * q);
    const V3 tintS = mix({1, 1, 1}, albedo * 1.6f, m.metal);
    c = c + tintS * (std::min(D, 14.f) * .09f * m.spec * clamp01(ndl) * sh);
    // Stüdyo yansıması
    const V3 r{2 * n.z * n.x, 2 * n.z * n.y, 2 * n.z * n.z - 1};
    c = c + tintS * studio(r, m.rough) * (fres * m.spec * mixf(.6f, 1, ao) * mixf(1, .55f, m.rough));
    if (mat == SnowM || mat == Fur)
        c = c * 1.28f + V3{.05f, .07f, .10f}; // kar kendi içinde defalarca yansıtır: gölgesi bile aydınlık ve mavimsi
    // Kumaş ve karda havlı kenar, arkadan vuran soğuk kenar ışığı
    c = c + albedo * (m.sheen * std::pow(1 - ndv, 2.5f) * .8f);
    c = c + V3{.55f, .78f, 1.0f} * (std::pow(1 - ndv, 3.f) * clamp01(dot(n, kRim) + .35f) * .55f * ao);
    return c;
}

// Filmsel ton eğrisi (ACES yaklaşımı) ve sRGB
float tone(float x)
{
    x = std::max(0.f, x * 1.12f);
    x = (x * (2.51f * x + .03f)) / (x * (2.43f * x + .59f) + .14f);
    return std::pow(clamp01(x), 1 / 2.2f);
}

} // namespace

QRectF bounds(Part part)
{
    return def(part).bounds;
}

QImage render(Part part, double res, bool background)
{
    const Def& d = def(part);
    const int w = int(std::ceil(d.bounds.width() * res)), h = int(std::ceil(d.bounds.height() * res));
    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    uchar* const bits = img.bits();
    const qsizetype stride = img.bytesPerLine();
    const float px = float(1 / res), x0 = float(d.bounds.left()), y0 = float(d.bounds.top());
    const bool glass = part == Part::Glass;

    struct Sample {
        float r = 0, g = 0, b = 0, a = 0;
        int id = -1;      // malzeme; -1 boş, -2 dış çizgi
        float nx = 0, ny = 0, z = 0;
    };
    const auto trace = [&](float sx, float sy) {
        Sample out;
        float z = d.zFar, nearest = 1e9f;
        if (part == Part::Tree) { // koni + dipteki hediyeler: dışında kalan ışın boşuna yürümesin
            const float R = 22 + (sy + 334) * .30f;
            if (sy < -58 && std::abs(sx) > R)
                return out;
            if (sy < -70)
                z = std::sqrt(std::max(0.f, R * R - sx * sx)) + 24 + 14;
        }
        Hit hit{1e9f, 0};
        bool found = false;
        for (int i = 0; i < 90 && z > -d.zFar * .6f; ++i) {
            hit = d.map({sx, sy, z}, true);
            nearest = std::min(nearest, hit.d);
            if (hit.d < .06f) {
                found = true;
                break;
            }
            z -= std::max(hit.d * .95f, .12f);
        }
        if (glass) {
            // Yalnızca ekranın kendisindeki yansıma: siyah camın üstüne eklenecek saydam ışık
            if (!found || hit.m != Screen)
                return out;
            const V3 n = normalAt(d.map, {sx, sy, z}, .4f);
            const V3 nn = norm({n.x + sx * .0062f, n.y + (sy + 60) * .0075f, n.z}); // hafif bombeli cam
            const V3 r{2 * nn.z * nn.x, 2 * nn.z * nn.y, 2 * nn.z * nn.z - 1};
            const V3 e = studio(r, .02f);
            const float k = clamp01((e.x - .55f) * .052f + .10f * std::pow(1 - clamp01(nn.z), 1.5f));
            out = {k, k, k, k, hit.m, nn.x, nn.y, z};
        } else if (found) {
            const V3 p{sx, sy, z}, n = normalAt(d.map, p, .22f);
            const V3 c = shade(d, part, p, n, hit.m);
            // Ton eğrisi renkleri soldurur; doygunluk geri verilir
            const float cr = tone(c.x), cg = tone(c.y), cb = tone(c.z), lum = cr * .3f + cg * .59f + cb * .11f;
            const auto sat = [&](float v) { return clamp01(lum + (v - lum) * 1.14f); };
            out = {sat(cr), sat(cg), sat(cb), 1, hit.m, n.x, n.y, z};
        } else if (nearest < d.outline) { // ince, yumuşak dış çizgi: açık zeminde de seçilsin
            out = {.125f, .165f, .215f, 1, -2, 0, 0, 0};
        }
        return out;
    };
    // Önce piksel başına tek örnek; komşusundan farklı olan pikseller (kenarlar) sonra sekiz örnekle yumuşatılır
    std::vector<Sample> grid(size_t(w) * size_t(h));
    const auto parallel = [&](const auto& row) {
        std::atomic<int> next{0};
        const auto work = [&] {
            for (int y; (y = next.fetch_add(1)) < h;)
                row(y);
        };
        const unsigned cores = std::clamp(std::thread::hardware_concurrency(), 1u, 8u), n = background ? std::max(1u, cores / 2) : cores;
        std::vector<std::thread> pool;
        for (unsigned i = 1; i < n; ++i)
            pool.emplace_back(work);
        work();
        for (std::thread& t : pool)
            t.join();
    };
    parallel([&](int y) {
        for (int x = 0; x < w; ++x)
            grid[size_t(y) * size_t(w) + size_t(x)] = trace(x0 + (float(x) + .5f) * px, y0 + (float(y) + .5f) * px);
    });
    parallel([&](int y) {
        auto* out = reinterpret_cast<quint32*>(bits + y * stride);
        for (int x = 0; x < w; ++x) {
            Sample s = grid[size_t(y) * size_t(w) + size_t(x)];
            bool edge = false;
            static const int around[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
            for (const auto& a : around) {
                const int u = x + a[0], v = y + a[1];
                if (u < 0 || v < 0 || u >= w || v >= h)
                    continue;
                const Sample& o = grid[size_t(v) * size_t(w) + size_t(u)];
                edge = edge || o.id != s.id || (s.id >= 0 && (std::abs(o.nx - s.nx) + std::abs(o.ny - s.ny) > .28f || std::abs(o.z - s.z) > 3 * px + 1));
            }
            if (edge) {
                static const float at[8][2] = {{.06f, .44f}, {.19f, .81f}, {.31f, .19f}, {.44f, .69f}, {.56f, .06f}, {.69f, .94f}, {.81f, .31f}, {.94f, .56f}};
                Sample sum;
                const int step = part == Part::Tree ? 2 : 1;
                const float share = float(step) / 8;
                for (int k = 0; k < 8; k += step) {
                    const auto& o = at[k];
                    const Sample q = trace(x0 + (float(x) + o[0]) * px, y0 + (float(y) + o[1]) * px);
                    sum.r += q.r * share;
                    sum.g += q.g * share;
                    sum.b += q.b * share;
                    sum.a += q.a * share;
                }
                s = sum;
            }
            const auto q = [](float v) { return quint32(std::clamp(int(v * 255 + .5f), 0, 255)); };
            const quint32 a = q(s.a);
            out[x] = (a << 24) | (std::min(q(s.r), a) << 16) | (std::min(q(s.g), a) << 8) | std::min(q(s.b), a);
        }
    });
    return img;
}

// Yontulmuş (Sculpt) bir parçayı birim koordinatlarına basar. Her parça ilk gerektiğinde, o anki ölçekten biraz
// büyük üretilir; daha küçük boylar ondan yumuşakça küçültülür.
namespace {
struct Entry {
    double res = 0;
    QImage img;
};
QVector<Entry>& cached(Part part)
{
    static auto& cache = *new QHash<int, QVector<Entry>>; // kapanıştaki yok edilme sırası dert olmasın diye bırakılır
    return cache[int(part)];
}
void print(QPainter& p, Part part, const Entry& e)
{
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(QRectF(bounds(part).topLeft(), QSizeF(e.img.size()) / e.res), e.img);
    p.restore();
}
double needed(const QPainter& p) { return std::sqrt(std::abs(p.combinedTransform().determinant())) * 1.25; } // ekran ölçeği dahil
} // namespace

bool sculptLater(QPainter& p, Part part)
{
    struct Job {
        std::atomic<bool> ready{false};
        Entry e;
    };
    static auto& jobs = *new QHash<int, std::shared_ptr<Job>>;
    const double need = needed(p);
    QVector<Entry>& all = cached(part);
    const auto enough = [&] { return std::any_of(all.cbegin(), all.cend(), [&](const Entry& e) { return e.res >= need * .98; }); };
    if (!enough()) {
        std::shared_ptr<Job>& job = jobs[int(part)];
        if (!job) {
            job = std::make_shared<Job>();
            job->e.res = need * 1.12;
            std::thread([job, part] {
                job->e.img = render(part, job->e.res, true);
                job->ready = true;
            }).detach();
        }
        if (job->ready) {
            all.append(job->e);
            job.reset();
        }
        if (all.isEmpty())
            return false;
        if (!enough()) { // ekran ölçeği büyüdü: yenisi hazır olana kadar eldekinin en iyisi
            print(p, part, *std::max_element(all.cbegin(), all.cend(), [](const Entry& a, const Entry& b) { return a.res < b.res; }));
            return true;
        }
    }
    sculpt(p, part);
    return true;
}

void sculpt(QPainter& p, Part part)
{
    const double need = needed(p);
    QVector<Entry>& all = cached(part);
    const Entry* best = nullptr;
    for (const Entry& e : std::as_const(all))
        if (e.res >= need * .98 && (!best || e.res < best->res))
            best = &e;
    if (!best || best->res > need * 2.1) {
        Entry e;
        if (best) {
            e.res = need * 1.05;
            const double k = e.res / best->res;
            e.img = best->img.scaled((QSizeF(best->img.size()) * k).toSize(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            e.res = e.img.width() / bounds(part).width();
        } else {
            e.res = need * 1.12;
            e.img = render(part, e.res);
        }
        all.append(e);
        best = &all.last();
    }
    print(p, part, *best);
}

} // namespace Sculpt
