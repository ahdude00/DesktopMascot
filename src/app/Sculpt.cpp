#include "Sculpt.h"

#include <QHash>
#include <QPainter>
#include <QVector>

#include <algorithm>
#include <atomic>
#include <cmath>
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
           RibbonW, RibbonR, BallR, BallB, BallY, BallP, MatCount };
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
void sculpt(QPainter& p, Part part)
{
    struct Entry {
        double res = 0;
        QImage img;
    };
    static auto& cache = *new QHash<int, QVector<Entry>>; // kapanıştaki yok edilme sırası dert olmasın diye bırakılır
    const double need = std::sqrt(std::abs(p.combinedTransform().determinant())) * 1.25; // ekran ölçeği dahil
    QVector<Entry>& all = cache[int(part)];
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
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(QRectF(bounds(part).topLeft(), QSizeF(best->img.size()) / best->res), best->img);
    p.restore();
}

} // namespace Sculpt
