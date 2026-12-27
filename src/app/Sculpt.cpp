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
           RibbonW, RibbonR, BallR, BallB, BallY, BallP, Ginger, Choco, Icing, CandyG, Skin, Hide, Antler, Sack, GlowY, Mane, Nose, Eye, Belt, Moss, Navy,
           Felt, Coal, Silk, Violet, Khaki, Berry, Night, Sky, Tan, Linen, Bone, PetalP, PetalW, PetalL, Vine, Mint, MatCount };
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
        {rgb(0xE9DCC6), .92f, .12f, 0, .5f, .35f}, // Mane
        {rgb(0xE8836C), .45f, .6f, 0, 0, .4f},     // Nose
        {rgb(0x140D0A), .08f, 1.0f, 0, 0, 0},      // Eye
        {rgb(0x1C1D24), .38f, .8f, 0, 0, 0},       // Belt
        {rgb(0x5C7A3A), .95f, .1f, 0, .5f, .25f},  // Moss
        {rgb(0x1B2750), .30f, 1.0f, 0, .1f, .12f}, // Navy
        {rgb(0x51648A), .90f, .2f, 0, .6f, .08f},  // Felt
        {rgb(0x2B2C38), .85f, .3f, 0, .7f, 0},     // Coal
        {rgb(0x23232E), .34f, .9f, 0, .5f, 0},     // Silk
        {rgb(0x7046E0), .26f, 1.0f, 0, 0, .12f},   // Violet
        {rgb(0xDCC189), .85f, .2f, 0, .35f, .18f}, // Khaki
        {rgb(0x941A3A), .90f, .15f, 0, .7f, .15f}, // Berry
        {rgb(0x2C49BE), .85f, .2f, 0, .6f, .12f},  // Night
        {rgb(0xA9CDF7), .85f, .2f, 0, .5f, .30f},  // Sky
        {rgb(0xB06A32), .70f, .4f, 0, .3f, .06f},  // Tan
        {rgb(0xFBFAF6), .85f, .2f, 0, .4f, .30f},  // Linen
        {rgb(0xF1E4CA), .40f, .7f, 0, 0, .30f},    // Bone
        {rgb(0xFF6FA6), .60f, .4f, 0, .4f, .45f},  // PetalP
        {rgb(0xFFFFFF), .60f, .4f, 0, .4f, .45f},  // PetalW
        {rgb(0xA584F7), .60f, .4f, 0, .4f, .45f},  // PetalL
        {rgb(0x3FA552), .60f, .4f, 0, .3f, .20f},  // Vine
        {rgb(0x25BFA0), .30f, .9f, 0, 0, .15f},    // Mint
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
constexpr float kHatTipX = float(kHatTip[0]), kHatTipY = float(kHatTip[1]);
Spine makeSpine()
{
    Spine o{};
    for (int i = 0; i <= kSpineN; ++i) {
        const float u = float(i) / float(kSpineN), v = 1 - u;
        const float a = v * v * v, b = 3 * v * v * u, c = 3 * v * u * u, e = u * u * u;
        o.at[i] = {b * -5 + c * 36 + e * kHatTipX, a * 2 + b * -44 + c * -64 + e * (kHatTipY - 5), 0};
        o.r[i] = 33.5f * std::pow(1 - u, .80f) + 4.6f * u;
    }
    return o;
}

Hit santa(V3 p, bool fine) // tabanın ortası (0,0)
{
    static const Spine s = makeSpine();
    const V3 q{p.x, p.y, p.z * 1.05f};
    float d = 1e9f;
    for (int i = 0; i < kSpineN; ++i)
        d = smin(d, capsule(q, s.at[i], s.at[i + 1], s.r[i], s.r[i + 1]), 4);
    d = std::max(d, p.y - 5);
    if (d > 6 && std::abs(p.y - 4) > 22)
        return {d - 2, Red};
    // Kumaş devrildiği yerde, omurgaya dik birkaç yumuşak kat yapar
    const float along = p.x * .80f + p.y * .25f, turn = sstep(-20, -40, p.y);
    d += (std::sin(along * .30f + std::sin(p.y * .10f) * .8f) * .55f * turn + std::sin(p.x * .13f + 1) * .35f) * sstep(4, -14, p.y) + (fine ? noise(p * 1.1f) * .10f : 0);
    Hit h{d * .85f, Red};
    // Beyaz kenar başın yuvarlağını izler: uçları aşağı iner
    const V3 f{p.x, p.y - 3 - p.x * p.x * .0052f, p.z};
    const bool close = fine && std::abs(f.y) < 12;
    const float tube = 8.0f + (close ? noise(p * .22f) * .7f + noise(p * .6f) * .55f + noise(p * 1.6f) * .35f : 0);
    add(h, len2(len2(f.x, f.z) - 34.5f, f.y * .96f) * .9f - tube * .9f, Fur);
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

Hit fir(V3 p, bool fine, bool dressed)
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
    // Dibinde kar yığını; süssüz çamın altında yosun
    if (p.y > -40)
        add(h, (ellipsoid(p - V3{0, dressed ? 12.f : 15.f, 0}, {116, 22, 62}) + (fine ? noise(p * .06f) * 3 + noise(p * .4f) * .5f : 0)) * .8f, dressed ? SnowM : Moss);
    if (!dressed)
        return h;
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
Hit tree(V3 p, bool fine) { return fir(p, fine, true); }
Hit pine(V3 p, bool fine) { return fir(p, fine, false); }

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

// Noel Baba'nın yüzü burnu +x'e bakacak biçimde yontulur, sonra biraz bize döndürülür
void santaHead(Hit& h, V3 p, bool fine)
{
    const float ca = .60f, sa = .80f;
    const V3 q{p.x * ca + p.z * sa, p.y, -p.x * sa + p.z * ca}, m{q.x, q.y, std::abs(q.z)};
    if (len(p - V3{-4, 0, 0}) > 46) {
        add(h, len(p - V3{-4, 0, 0}) - 36, Fur);
        return;
    }
    float face = ellipsoid(q - V3{0, 0, 0}, {11.5f, 12.5f, 11.5f});
    face = smin(face, sphere(m - V3{7.2f, 1.8f, 5.2f}, 4.6f), 3); // elmacık kemikleri
    add(h, face, Skin);
    add(h, ellipsoid(q - V3{12.8f, .8f, 0}, {4.2f, 3.4f, 3.7f}), Nose);
    add(h, ellipsoid(m - V3{10.2f, -2.8f, 4.6f}, {1.6f, 2.1f, 1.8f}), Eye);
    const float strand = fine ? noise(q * V3{.7f, .22f, .7f}) * .9f + noise(q * V3{1.6f, .5f, 1.6f}) * .4f : 0;
    add(h, capsule(m, {11.3f, -7.2f, 2.8f}, {9, -6.4f, 7.4f}, 1.35f, .9f) + strand * .3f, Fur); // kaşlar
    float beard = smin(ellipsoid(q - V3{5.5f, 11.5f, 0}, {8.5f, 9.5f, 10.5f}), ellipsoid(q - V3{8, 21, 0}, {6.5f, 11, 7.2f}), 6);
    beard = smin(beard, capsule(m, {1, -3, 10.6f}, {3, 9, 9.6f}, 3, 4.6f), 4); // favoriler
    add(h, (beard + strand) * .8f, Fur);
    add(h, (smin(capsule(m, {13, 5.6f, 1.6f}, {10.4f, 8.6f, 7.6f}, 2.9f, 1.3f), 1e3f, 1) + strand * .4f) * .85f, Fur); // bıyık
    add(h, (ellipsoid(q - V3{-6, 2, 0}, {7.5f, 11, 10.5f}) + strand) * .8f, Fur);                                      // ensesi
    // Şapka: arkaya devrilir
    const V3 t{q.x * .97f + q.y * .24f, q.y * .97f - q.x * .24f, q.z};
    float cap = smin(capsule(q, {-1, -11, 0}, {-4, -20, 0}, 10.6f, 7.4f), capsule(q, {-4, -20, 0}, {-16, -21, -4}, 7.4f, 4.6f), 4);
    cap = smin(cap, capsule(q, {-16, -21, -4}, {-24, -10, -6}, 4.6f, 2.8f), 3);
    add(h, cap + (fine ? std::sin(q.x * .55f + q.y * .3f) * .35f : 0), Red);
    add(h, torusY(t - V3{0, -11.6f, 0}, 10.0f, 2.8f) + (fine ? noise(q * .7f) * .7f + noise(q * 1.7f) * .3f : 0), Fur);
    add(h, sphere(q - V3{-25, -6, -6}, 4.7f) + (fine ? noise(q * .8f) * .6f : 0), Fur);
}

// Noel Baba ve kızağı, sağa bakar; kızağın altı y = 0
Hit sleigh(V3 p, bool fine)
{
    const V3 m{p.x, p.y, std::abs(p.z)};
    // Yandan görünüşü: arkası yüksek, önü kıvrımlı; sonra derinlik verilir ve içi oyulur
    float side = box({p.x + 2, p.y + 25, 0}, {38, 11, 20}, 9);
    side = smin(side, capsule({p.x, p.y, 0}, {-36, -28, 0}, {-50, -62, 0}, 13, 6), 14);
    side = smin(side, capsule({p.x, p.y, 0}, {34, -26, 0}, {52, -46, 0}, 11, 5), 14);
    float tub = smax(side, m.z - 21, 5);
    tub = smax(tub, -box(p - V3{2, -44, 0}, {31, 18, 16}, 9), 3);
    Hit h{tub, GiftR};
    add(h, len2(std::abs(side + .4f) - .2f, m.z - 19.5f) - 1.7f, Gold); // kenar fitili
    add(h, std::abs(len2(p.x + 55, p.y + 66) - 5) - 1.9f + std::max(0.f, m.z - 19), Gold);
    add(h, std::abs(len2(p.x - 57, p.y + 51) - 4.4f) - 1.8f + std::max(0.f, m.z - 19), Gold);
    if (m.z > 16 && side < 4) { // yan panelde altın kıvrımlar
        const float u = std::abs(p.x + 1) - 14, v = p.y + 24;
        float curl = std::abs(len2(u, v) - 6.2f);
        if (u < 0 && v < 1)
            curl = std::min(curl, 1e3f);
        curl = std::min(curl, len2(std::abs(u - 12) - 2.2f, v + 1) - .6f);
        curl = std::min(curl, len2(p.x + 1, v) - 2.4f);
        add(h, len2(std::max(curl, 0.f), m.z - 21) - 1.1f, Gold);
    }
    // Altın kızaklar, önde geniş bir kıvrımla biter
    float run = capsule(m, {-50, -3, 15}, {44, -3, 15}, 2.1f, 2.1f);
    run = smin(run, capsule(m, {-50, -3, 15}, {-60, -8, 15}, 2.1f, 1.8f), 3);
    run = smin(run, capsule(m, {44, -3, 15}, {62, -10, 15}, 2.1f, 2.1f), 4);
    run = smin(run, capsule(m, {62, -10, 15}, {70, -24, 15}, 2.1f, 2), 5);
    run = smin(run, capsule(m, {70, -24, 15}, {64, -35, 15}, 2, 1.8f), 4);
    run = std::min(run, sphere(m - V3{60, -33, 15}, 3.2f));
    for (float x : {-34.f, 0.f, 32.f})
        run = std::min(run, capsule(m, {x - 3, -3, 15}, {x, -16, 14}, 1.7f, 1.7f));
    add(h, run, Gold);
    // Çuval ve içinden taşan hediyeler
    float sack = smin(ellipsoid(p - V3{-27, -58, 0}, {19, 23, 17}), torusY(p - V3{-28, -80, 0}, 11, 3.4f), 6);
    sack += fine ? noise(p * .13f) * 1.6f + std::sin(std::atan2(p.x + 27, p.z) * 9) * .6f * sstep(-50, -78, p.y) + noise(p * 1.4f) * .15f : 0;
    add(h, sack * .82f, Sack);
    const auto pack = [&](V3 c, float s, float a, int body, int ribbon) {
        const V3 o = p - c;
        const V3 q{o.x * std::cos(a) + o.y * std::sin(a), -o.x * std::sin(a) + o.y * std::cos(a), o.z};
        add(h, box(q, {s, s, s}, 1.2f), body);
        if (std::min(std::abs(q.x), std::abs(q.z)) < 1.7f)
            add(h, box(q, {s + .7f, s + .7f, s + .7f}, 1.2f), ribbon);
        for (float k : {-1.f, 1.f})
            add(h, len2(len2((q.x - k * 3) * .8f, q.y + s + 2.6f) - 2.4f, q.z) - 1, ribbon);
    };
    pack({-37, -88, 5}, 7.5f, -.25f, GiftB, RibbonW);
    pack({-19, -87, 7}, 6.5f, .3f, GiftY, RibbonR);
    pack({-28, -96, -5}, 7, .1f, CandyG, RibbonY);
    // Noel Baba: oturan, tok bir gövde; koyu kemeri, kürklü etekleri var
    float coat = smin(ellipsoid(p - V3{10, -52, 0}, {18.5f, 19, 16}), ellipsoid(p - V3{8, -67, 0}, {14, 13, 15}), 8);
    coat += fine ? noise(p * .12f) * .9f + noise(p * 1.2f) * .12f : 0;
    add(h, coat * .9f, Red);
    add(h, smax(coat - 1.4f, std::abs(p.y + 49 + (p.x - 10) * .10f) - 2.9f, 1), Belt);
    {
        const V3 b = p - V3{25.4f, -50.5f, 9.4f};
        const V3 q{b.x * .55f - b.z * .83f, b.y, b.x * .83f + b.z * .55f};
        add(h, std::max(std::abs(rect2(q.x, q.y, 3.6f, 3.4f, 1)) - 1, std::abs(q.z) - 1.6f), Gold);
    }
    add(h, smax(coat - 1.7f, std::abs(p.z - 10 + (p.x - 24) * 1.2f) - 2.6f, 1) + (fine ? noise(p * .8f) * .5f : 0), Fur); // önünün kürkü
    // Öbür kolu dizginleri tutar; beri kolu ayrı parçadır
    add(h, smin(capsule(p, {8, -70, -13}, {24, -60, -15}, 7, 6), capsule(p, {24, -60, -15}, {37, -63, -9}, 6, 5), 3), Red);
    add(h, capsule(p, {36, -63, -9}, {39, -63.6f, -8}, 6.2f, 6.2f) + (fine ? noise(p * .8f) * .5f : 0), Fur);
    add(h, ellipsoid(p - V3{45, -65, -7}, {5.4f, 4.6f, 4.6f}), Belt);
    santaHead(h, p - V3{13, -88, 2}, fine);
    return h;
}

Hit santaArm(V3 p, bool fine) // omuz (0,0), el +x yönünde
{
    float arm = smin(capsule(p, {0, 0, 0}, {15, 5, 5}, 7.6f, 6.4f), capsule(p, {15, 5, 5}, {29, 1, 2}, 6.4f, 5.2f), 4);
    arm += fine ? noise(p * .2f) * .7f + noise(p * 1.2f) * .12f : 0;
    Hit h{arm * .9f, Red};
    add(h, capsule(p, {28, 1.2f, 2}, {31, .4f, 2}, 6.6f, 6.6f) + (fine ? noise(p * .8f) * .5f + noise(p * 1.8f) * .25f : 0), Fur);
    add(h, smin(ellipsoid(p - V3{38, -1.5f, 2}, {6.2f, 5, 4.6f}), capsule(p, {36, -3, 5}, {39, -8.5f, 5}, 2.2f, 1.9f), 2), Belt);
    return h;
}

// Ren geyiği, sağa bakar; bacakları ayrı parçalardır
Hit deer(V3 p, bool fine)
{
    const V3 m{p.x, p.y, std::abs(p.z)};
    const float coat = fine ? noise(p * V3{.16f, .55f, .55f}) * .45f + noise(p * V3{.5f, 1.5f, 1.5f}) * .16f : 0;
    float d = capsule(p, {-22, -61, 0}, {16, -59, 0}, 12.6f, 13.4f);
    d = smin(d, ellipsoid(p - V3{-25, -61, 0}, {13, 13.5f, 11.5f}), 6); // sağrı
    d = smin(d, ellipsoid(p - V3{18, -58, 0}, {12.5f, 16, 12}), 6);     // göğüs
    d = smax(d, -ellipsoid(p - V3{-9, -40, 0}, {15, 9, 30}), 7);        // çekik karın
    d = smin(d, capsule(p, {22, -66, 0}, {38, -91, 0}, 10.5f, 6.8f), 9);
    float face = smin(ellipsoid(p - V3{42, -96, 0}, {8.6f, 7.4f, 6.6f}), capsule(p, {45, -95, 0}, {59, -88.5f, 0}, 5.6f, 4.2f), 5);
    d = smin(d, face, 4) + coat;
    const float edge = coat * 3;
    Hit h{d * .88f, p.x > 55 + edge ? int(Mane) : int(Hide)};
    // Boynundan göğsüne sarkan açık renk yele, ayna gibi sağrısı ve kuyruğu
    float mane = smin(capsule(p, {31, -78, 0}, {27, -60, 0}, 7.6f, 9.4f), ellipsoid(p - V3{25, -52, 0}, {7, 9, 7}), 5);
    mane += fine ? noise(p * V3{.8f, .20f, .8f}) * 1.5f + noise(p * V3{1.8f, .5f, 1.8f}) * .5f : 0;
    add(h, mane * .72f, Mane);
    add(h, (ellipsoid(p - V3{-37, -63, 0}, {5, 8, 7}) + coat) * .85f, Mane);
    add(h, (capsule(p, {-37, -70, 0}, {-44, -64, 0}, 3.6f, 2.4f) + coat) * .85f, Mane);
    // Kulaklar, göz, burun
    add(h, ellipsoid(V3{(m.x - 32) * .86f + (m.y + 102) * .5f, (m.y + 102) * .86f - (m.x - 32) * .5f, m.z - 9}, {7.4f, 3, 2.2f}), Hide);
    add(h, ellipsoid(m - V3{46.6f, -97.6f, 5.5f}, {2, 1.9f, 1.6f}), Eye);
    add(h, ellipsoid(m - V3{61.6f, -89.6f, 0}, {2.7f, 2.9f, 3.3f}), Eye);
    // Dallı boynuzlar: önce arkaya, sonra öne ve yukarı kıvrılır
    const auto horn = [&](V3 a, V3 b, float ra, float rb) { return capsule(m, a, b, ra, rb); };
    float a = smin(horn({38, -101, 3}, {27, -114, 8}, 2.4f, 2.1f), horn({27, -114, 8}, {22, -130, 13}, 2.1f, 1.8f), 2);
    a = smin(a, horn({22, -130, 13}, {29, -146, 15}, 1.8f, 1.3f), 2);
    a = smin(a, horn({29, -146, 15}, {38, -154, 14}, 1.3f, .8f), 1.5f);
    a = smin(a, horn({23, -128, 13}, {13, -140, 15}, 1.5f, .8f), 1.5f);
    a = smin(a, horn({25, -138, 14}, {36, -140, 17}, 1.4f, .8f), 1.5f);
    a = smin(a, horn({35, -104, 4}, {46, -113, 6}, 1.8f, 1.2f), 1.5f);
    a = smin(a, horn({46, -113, 6}, {54, -114, 5}, 1.3f, .8f), 1.5f);
    a = smin(a, horn({43, -111, 5}, {46, -121, 7}, 1.2f, .8f), 1.5f);
    add(h, (a + (fine ? noise(p * .9f) * .2f : 0)) * .9f, Antler);
    // Kırmızı koşum, altın çıngıraklar, yuları
    add(h, smax(d - 1.1f, std::abs(p.x - 4 + (p.y + 60) * .06f) - 2.6f, .5f), GiftR);
    const float strap = std::abs((p.x - 21) * .40f - (p.y + 65) * .92f);
    add(h, smax(std::min(d, mane) - 1.3f, std::max(strap - 2.4f, -74 - p.y), .8f), GiftR);
    for (float z : {-7.f, 0.f, 7.f})
        add(h, sphere(p - V3{36 - std::abs(z) * .35f, -58 - std::abs(z) * .2f, z}, 2.9f), Gold);
    add(h, sphere(m - V3{5, -58, 14.6f}, 2.6f), Gold);
    add(h, smax(face + coat - 1, std::abs((p.x - 52) * .9f + (p.y + 92) * .42f) - 1.2f, .5f), GiftR);
    return h;
}

Hit deerFore(V3 p, bool fine) // omuz (0,0), diz (1,24)
{
    return {smin(ellipsoid(p - V3{0, 2, 0}, {7.6f, 11, 6}), capsule(p, {0, 6, 0}, {1, 24, 0}, 4.6f, 3.1f), 4) + (fine ? noise(p * V3{.5f, .16f, .5f}) * .35f : 0), Hide};
}
Hit deerHind(V3 p, bool fine) // kalça (0,0), topuk (-7,27)
{
    float d = smin(ellipsoid(p - V3{1, 3, 0}, {10.5f, 14, 7}), capsule(p, {3, 10, 0}, {-7, 27, 0}, 5.4f, 3), 5);
    return {d + (fine ? noise(p * V3{.5f, .16f, .5f}) * .35f : 0), Hide};
}
Hit deerShin(V3 p, bool) // dizden tırnağa
{
    Hit h{smin(capsule(p, {0, 0, 0}, {.5f, 19, 0}, 3, 2.1f), sphere(p - V3{.8f, 20, 0}, 2.7f), 2), Hide};
    add(h, smax(capsule(p, {1.4f, 22, 0}, {3.2f, 26, 0}, 2.8f, 3.3f), p.y - 27, 1), Belt);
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

// Açılıştaki yumurtalar; dibi (0,0)
float eggShape(V3 p)
{
    const V3 q = p - V3{0, -66, 0};
    return ellipsoid(q, {57, q.y < 0 ? 86.f : 66.f, 57});
}
Hit capsuleEgg(V3 p, bool) // Gardi'ninki: panelli kabuk, ortasında ışık halkası, önünde lamba
{
    const float egg = eggShape(p), lamp = len2(p.x, p.y + 56);
    float d = egg;
    for (float seam : {-128.f, -22.f})
        d += 1.1f * (1 - sstep(0, 1.1f, std::abs(p.y - seam)));
    if (p.y > -90 && p.y < -22) // dikey ek yerleri
        d += 1 - sstep(0, 1.1f, std::abs(std::fmod(std::atan2(p.x, p.z) + 7.33f, 1.047f) - .5235f) * 50);
    Hit h{d, p.y < -128 || p.y > -22 ? int(Orange) : int(Shell)};
    add(h, smax(std::abs(p.y + 96) - 5.5f, egg - 1.6f, 1), Joint);
    add(h, smax(std::abs(p.y + 96) - 2.1f, egg - 2.4f, .5f), Screen);
    if (p.z > 0) {
        add(h, len2(std::abs(lamp - 13), egg) - 2, Steel);
        add(h, std::max(lamp - 12, egg - .6f), Joint);
    }
    return h;
}
Hit pawEgg(V3 p, bool fine) // porsuğunki: tepesinde beyaz örtü, önünde pati izi
{
    const float d = eggShape(p) + (fine ? noise(p * .5f) * .10f : 0);
    Hit h{d, p.y < -92 + 7 * std::sin(p.x * .075f + .6f) + p.x * .10f ? int(White) : int(Navy)};
    if (p.z <= 0)
        return h;
    float paw = ellipsoid({p.x, p.y + 48, 0}, {12.5f, 10, 10});
    for (int i = 0; i < 4; ++i) {
        const float a = -.75f + float(i) * .5f;
        paw = std::min(paw, ellipsoid({p.x - 21 * std::sin(a), p.y + 48 + 19 * std::cos(a), 0}, {4.6f, 6.2f, 5}));
    }
    add(h, smax(d - 1, paw, 1), White);
    return h;
}

// ---------------------------------------------------------------- giysiler. Şapkaların tabanı (0,0), önü +z

// Başlığın gövdesi: tabanı r0, tepesi r1, köşeleri k kadar yuvarlak
inline float crownShape(V3 p, float r0, float r1, float h, float k)
{
    const float r = mixf(r0, r1, clamp01(-p.y / h));
    return smax(len2(p.x, p.z) - r, std::abs(p.y + h * .5f) - h * .5f, k);
}
// Kenarlık: yarıçapı R olan ince disk; lift(p) her noktadaki yüksekliği
inline float brimShape(V3 p, float R, float lift, float thick) { return smax(len2(p.x, p.z) - R, std::abs(p.y - lift) - thick, 2.4f) * .8f; }
// Merkezi (0,0) olan beş köşeli yıldız, içi eksi
float star2(float x, float y, float r)
{
    const float seg = 6.2831853f / 5, a = std::atan2(x, -y), rr = len2(x, y);
    const float m = std::abs(std::fmod(a + seg * 10.5f, seg) - seg * .5f);
    return rr * std::cos(m) * .62f + rr * std::sin(m) * .95f - r * .62f;
}
// Yan yana kapsüllerden kıvrımlı bir boru
template <int N>
float bent(V3 p, const V3 (&at)[N], const float (&r)[N], float k)
{
    float d = 1e9f;
    for (int i = 0; i + 1 < N; ++i)
        d = smin(d, capsule(p, at[i], at[i + 1], r[i], r[i + 1]), k);
    return d;
}

Hit fedora(V3 p, bool fine)
{
    const float weave = fine ? noise(p * 1.3f) * .10f : 0;
    float d = crownShape({p.x, p.y, p.z * .94f}, 34, 29, 39, 9);
    d = smax(d, -ellipsoid(p - V3{0, -43, -2}, {8.5f, 10, 27}), 6); // tepesindeki çukur
    for (float s : {-1.f, 1.f})                                       // önünden iki parmakla sıkılmış
        d = smax(d, -ellipsoid(p - V3{s * 25, -35, 25}, {11, 15, 13}), 8);
    Hit h{(d + weave) * .85f, Felt};
    const float band = smax(d - 1.2f, std::abs(p.y + 7) - 5.2f, 1);
    add(h, band * .85f, Berry);
    add(h, (brimShape(p, 57, 2 + p.z * .085f - p.x * p.x * .0026f, 1.5f) + weave) * .9f, Felt);
    // Kurdelesine iliştirilmiş tüy
    const V3 f = p - V3{26, -6, 25};
    const float along = -f.y * .94f + f.x * .34f, across = f.x * .94f + f.y * .34f;
    add(h, ellipsoid({across, along - 17, f.z}, {5.2f, 18, 2.2f}) * .8f, std::abs(across) < .8f ? int(Linen) : along > 23 ? int(Mint) : int(GiftY));
    return h;
}

Hit chef(V3 p, bool fine)
{
    const float ang = std::atan2(p.x, p.z);
    float puff = ellipsoid(p - V3{0, -45, 0}, {31, 20, 31});
    for (int i = 0; i < 8; ++i) {
        const float a = float(i) * .7854f + .39f;
        puff = smin(puff, sphere(p - V3{27 * std::sin(a), -42 - 3 * std::sin(float(i) * 2.4f), 27 * std::cos(a)}, 15.5f), 8);
    }
    puff = smin(puff, crownShape(p + V3{0, 14, 0}, 31, 33, 22, 5), 7);
    puff += std::sin(ang * 22) * .55f * sstep(-40, -24, p.y); // büzgüler
    Hit h{puff * .85f + (fine ? noise(p * .5f) * .15f : 0), Linen};
    add(h, crownShape(p - V3{0, 3, 0}, 34.5f, 35, 21, 2.5f), Linen);
    return h;
}

Hit pirate(V3 p, bool fine)
{
    const float felt = fine ? noise(p * 1.2f) * .12f : 0, u = p.x / 64, ax = std::abs(p.x);
    Hit h{(ellipsoid(p - V3{0, -2, 0}, {36, 40, 32}) + felt) * .9f, Coal};
    h.d = std::max(h.d, p.y - 5);
    // Önde ve arkada yukarı kalkmış geniş kanat; uçları yana sivrilir
    const float top = -47 + 38 * std::pow(clamp01(ax / 64), 1.7f) - 4 * std::cos(p.x * .12f), low = 5 - 13 * u * u;
    const float bulge = 37 * std::sqrt(std::max(0.f, 1 - .93f * u * u)) + (p.y + 20) * -.10f;
    for (float s : {1.f, -1.f}) {
        const float hi = s > 0 ? top : top + 6;
        const float face = std::abs(p.z * s - bulge) - 2.2f, cut = std::max({hi - p.y, p.y - low, ax - 64});
        add(h, (smax(face, cut, 1.6f) + felt) * .62f, Coal);
        add(h, (len2(std::max(std::abs(hi - p.y), 0.f), p.z * s - bulge) - 2.6f + std::max(0.f, ax - 63)) * .55f, Gold); // sırma
    }
    if (p.z > 10) { // kuru kafa ve çapraz kemikler
        const V3 k = p - V3{0, -23, 38};
        for (float s : {-1.f, 1.f}) {
            float bone = capsule(k, {-15 * s, 9.5f, -1.5f}, {15 * s, -5.5f, 1}, 2.2f, 2.2f);
            for (float e : {-1.f, 1.f})
                bone = std::min(bone, std::min(sphere(k - V3{15 * s * e, e > 0 ? -7.8f : 11.8f, -1.5f}, 3), sphere(k - V3{17.5f * s * e, e > 0 ? -4 : 8.f, -2}, 3)));
            add(h, bone, Bone);
        }
        float skull = smin(ellipsoid(k - V3{0, -2, 0}, {9.6f, 8.8f, 6.5f}), box(k - V3{0, 6, 1}, {5.4f, 4, 4}, 2), 3);
        add(h, skull, Bone);
        const float holes = std::min(sphere({std::abs(k.x) - 3.9f, k.y + 1, k.z - 6}, 3), sphere(k - V3{0, 4, 6.5f}, 1.5f));
        add(h, smax(skull - .5f, holes, .4f), Eye);
    }
    return h;
}

Hit explorer(V3 p, bool fine)
{
    const float ang = std::atan2(p.x, p.z), rad = len2(p.x, p.z), cloth = fine ? noise(p * V3{2, 2, 2}) * .10f : 0;
    float d = ellipsoid(p - V3{0, -4, 0}, {35, 37, 38});
    d += .8f * (1 - sstep(0, 1.6f, std::abs(std::fmod(ang + 6.2831853f, 1.0472f) - .5236f) * rad)); // dikişler
    d = smax(d, p.y - 2, 2);
    Hit h{(d + cloth) * .9f, Khaki};
    add(h, (brimShape(p, 56, -3 + 11 * std::pow(rad / 56, 2.4f), 1.8f) + cloth) * .8f, Khaki);
    add(h, smax(d - 1.6f, std::abs(p.y + 8) - 4.6f, 1), Trunk); // kösele kuşak
    add(h, ellipsoid(p - V3{0, -41, 0}, {6, 3.4f, 6}), Khaki);
    add(h, box(p - V3{0, -8, 37}, {6.4f, 6, 3}, 1.5f), Gold);
    return h;
}

Hit beret(V3 p, bool fine)
{
    const float ca = .966f, sa = .259f; // bir yana yatık
    const V3 q{(p.x - 7) * ca + (p.y + 15) * sa, -(p.x - 7) * sa + (p.y + 15) * ca, p.z};
    float d = ellipsoid(q, {48, 14.5f, 43});
    d += std::sin(std::atan2(q.x, q.z) * 9) * .35f * sstep(22, 44, len2(q.x, q.z)) + (fine ? noise(p * 1.5f) * .14f : 0);
    Hit h{smin(d, crownShape(p - V3{0, 2, 0}, 33, 33, 9, 2), 4) * .85f, Berry};
    add(h, len2(len2(p.x, p.z) - 33, p.y - 1) - 3.4f, Silk);
    add(h, capsule(q, {0, -13, 0}, {3, -21, 0}, 2.4f, 1.8f), Berry);
    return h;
}

Hit crown(V3 p, bool)
{
    const float ang = std::atan2(p.x, p.z), rad = len2(p.x, p.z), R = 33 - p.y * .10f;
    const float seg = 6.2831853f / 8, a = std::fmod(ang + 6.2831853f + seg * .5f, seg) - seg * .5f; // sekiz sivri uç
    const float top = -13 - 19 * std::pow(clamp01(1 - std::abs(a) / (seg * .5f)), 1.15f);
    Hit h{smax(std::abs(rad - R) - 2, std::max(p.y - 4, (top - p.y) * .72f), 1.4f) * .8f, Gold};
    add(h, len2(rad - R, p.y - 1.5f) - 3.6f, Gold);
    add(h, len2(rad - R, p.y + 8.5f) - 1.5f, Gold);
    const int i = int(std::floor((ang + 6.2831853f + seg * .5f) / seg));
    const float cx = std::sin(a) * rad, cz = std::cos(a) * rad;
    add(h, sphere({cx, p.y + 35, cz - 36.5f}, 4), Gold);
    add(h, ellipsoid({cx, p.y + 15, cz - 35.5f}, {3.6f, 5, 2.6f}), i % 2 ? int(BallB) : int(BallR));
    return h;
}

Hit wizard(V3 p, bool fine)
{
    static const V3 at[] = {{0, 2, 0}, {-2, -18, 0}, {-3, -36, 0}, {1, -52, 0}, {11, -65, 0}, {25, -69, 0}};
    static const float r[] = {34, 25.5f, 18, 11.5f, 6.5f, 2.2f};
    const float ang = std::atan2(p.x, p.z);
    float d = std::max(bent(p, at, r, 7), p.y - 3);
    d += std::sin(p.y * .33f + p.x * .16f + ang) * .55f * sstep(-10, -34, p.y) + (fine ? noise(p * 1.2f) * .12f : 0);
    int m = Night;
    if (d < 2) { // yıldızlar kumaşın üstünde: açı ve yükseklikle
        static const float stars[][3] = {{-.52f, -20, 5.6f}, {.50f, -25, 6.4f}, {-.18f, -39, 4.6f}, {1.7f, -23, 6}, {-1.75f, -24, 6.2f}, {-1.35f, -40, 4.2f}, {2.7f, -22, 6}, {-2.6f, -30, 5}, {.75f, -46, 3.4f}};
        for (const auto& s : stars)
            if (star2((ang - s[0]) * (36 + p.y * .48f), p.y - s[1], s[2]) < 0)
                m = Gold;
    }
    Hit h{d * .8f, m};
    add(h, smax(d - 1.2f, std::abs(p.y + 5) - 4, 1) * .85f, Violet);
    add(h, (brimShape(p, 58, 3 + 3 * std::sin(ang * 3 + .8f) * sstep(34, 58, len2(p.x, p.z)), 1.6f)) * .85f, Night);
    return h;
}

Hit captain(V3 p, bool fine)
{
    const V3 q{p.x, p.y + 23 + p.z * .20f, p.z}; // tepesi önde yüksek
    float top = ellipsoid(q, {47, 12.5f, 45});
    Hit h{smin(top, crownShape(p, 33, 36, 20, 3), 8) * .85f + (fine ? noise(p * .9f) * .1f : 0), Linen};
    add(h, crownShape(p - V3{0, 2, 0}, 35, 36, 15, 2), Navy);
    add(h, len2(len2(p.x, p.z) - 35.5f, p.y + 1.5f) - 1.5f, Gold);
    // Siperlik: alnının önünde aşağı eğik
    const V3 s{p.x, p.y - 1 - (p.z - 26) * .42f - p.x * p.x * .003f, p.z - 14};
    add(h, smax(smax(len2(s.x, s.z * 1.02f) - 42, std::abs(s.y) - 1.7f, 2), 18 - p.z, 1) * .75f, Silk);
    // Altın çapa
    const V3 k = p - V3{0, -12, 37};
    if (std::abs(k.z) < 12) {
        float a = capsule(k, {0, -8, -1}, {0, 7, 1}, 1.5f, 1.5f);
        a = std::min(a, len2(len2(k.x, k.y + 10.5f) - 2.6f, k.z + 1) - 1.2f);
        a = std::min(a, capsule(k, {-4.6f, -5, 0}, {4.6f, -5, 0}, 1.3f, 1.3f));
        a = std::min(a, std::max(len2(len2(k.x, k.y - 1) - 7, k.z - .5f) - 1.5f, 1 - k.y));
        add(h, a, Gold);
    }
    return h;
}

Hit topHat(V3 p, bool)
{
    const float flare = 31 + 5.5f * std::pow(clamp01((-p.y - 14) / 48), 2.f);
    const float d = smax(len2(p.x, p.z) - flare, std::abs(p.y + 31) - 31, 3);
    Hit h{d * .9f, Silk};
    add(h, smax(d - 1.3f, std::abs(p.y + 9) - 7, 1), Violet);
    const float rad = len2(p.x, p.z), lift = 2 - .0052f * p.x * p.x * sstep(20, 52, std::abs(p.x)) + p.z * p.z * .0012f;
    add(h, brimShape(p, 52, lift, 1.9f), Silk);
    add(h, (len2(rad - 51, p.y - lift) - 2.4f) * .8f, Silk);
    // Fiyongu
    const V3 b = p - V3{31, -10, 13};
    const V3 t{b.x * .42f - b.z * .91f, b.y, b.x * .91f + b.z * .42f};
    for (float s : {-1.f, 1.f})
        add(h, ellipsoid(t - V3{s * 6, 0, 2}, {6, 5.5f, 2.8f}), Violet);
    add(h, sphere(t - V3{0, 0, 3.5f}, 2.7f), Violet);
    return h;
}

Hit wreath(V3 p, bool)
{
    const float ang = std::atan2(p.x, p.z), rad = len2(p.x, p.z), y = p.y - p.x * p.x * .0035f + 2;
    Hit h{(len2(rad - 38, y - 1.6f * std::sin(ang * 7)) - 2.6f) * .8f, Vine};
    // Halkayı n dilime böler; dilimin ortası +z'ye bakar. next: en yakın komşu dilim
    const auto around = [&](int n, float shift, bool next, int* index) {
        const float seg = 6.2831853f / float(n), u = ang + 6.2831853f + shift;
        float a = std::fmod(u + seg * .5f, seg) - seg * .5f;
        int k = int(std::floor((u + seg * .5f) / seg));
        if (next) {
            k += a > 0 ? 1 : -1;
            a += a > 0 ? -seg : seg;
        }
        *index = (k + n) % n;
        return V3{std::sin(a) * rad, y, std::cos(a) * rad - 41};
    };
    int i = 0;
    for (const bool next : {false, true}) {
        const V3 leaf = around(18, .17f, next, &i);
        const float tip = i % 2 ? 1.f : -1.f;
        add(h, ellipsoid({leaf.x + leaf.y * .22f * tip, leaf.y - 6 * tip, leaf.z}, {4.4f, 8.5f, 2.6f}) * .75f, Vine);
    }
    const V3 f = around(9, 0, false, &i);
    const float size = i % 3 == 0 ? 1.18f : 1;
    const V3 q = V3{f.x, f.y + (i % 2 ? 1.5f : -2), f.z - 2} * (1 / size);
    const float fa = std::atan2(q.x, -q.y), fr = len2(q.x, q.y), seg = 6.2831853f / 5, pa = std::abs(std::fmod(fa + 6.2831853f, seg) - seg * .5f);
    const V3 petal{std::sin(pa) * fr, std::cos(pa) * fr - 6.4f, q.z - fr * .12f};
    static const int hue[] = {PetalP, PetalW, GiftY, PetalL, PetalP, PetalW, PetalP, GiftY, PetalL};
    add(h, ellipsoid(petal, {4.6f, 5.6f, 2.4f}) * size * .85f, hue[i]);
    add(h, ellipsoid(q - V3{0, 0, 1.6f}, {3.4f, 3.4f, 2.6f}) * size, hue[i] == GiftY ? int(Tan) : int(GlowY));
    return h;
}

Hit cowboy(V3 p, bool fine)
{
    const float hide = fine ? noise(p * .7f) * .12f : 0;
    float d = crownShape({p.x, p.y, p.z * .9f}, 32, 27, 44, 10);
    d = smax(d, -ellipsoid(p - V3{0, -50, 0}, {8, 13, 26}), 7);
    for (float s : {-1.f, 1.f})
        d = smax(d, -ellipsoid(p - V3{s * 31, -34, 12}, {9, 13, 18}), 9);
    Hit h{(d + hide) * .85f, Tan};
    add(h, smax(d - 1.3f, std::abs(p.y + 6.5f) - 4, 1) * .85f, Trunk);
    const float ax = std::abs(p.x), curl = 20 * std::pow(clamp01((ax - 26) / 42), 1.6f);
    add(h, (smax(len2(p.x * .82f, p.z) - 52, std::abs(p.y - 3 + curl - p.z * .10f) - 1.8f, 2.4f) + hide) * .62f, Tan);
    add(h, ellipsoid(p - V3{0, -6.5f, 36.5f}, {5, 5, 2.4f}), Steel);
    add(h, sphere(p - V3{0, -6.5f, 38.5f}, 1.8f), BallB);
    return h;
}

Hit viking(V3 p, bool)
{
    const float ang = std::atan2(p.x, p.z), rad = len2(p.x, p.z);
    const float d = smax(ellipsoid(p - V3{0, -2, 0}, {35, 38, 35}), p.y - 3, 2);
    Hit h{d, Steel};
    add(h, smax(d - 2, std::abs(p.y + 2) - 4.6f, 1.4f), Gold);
    add(h, smax(smax(d - 1.6f, std::min(std::abs(p.x), std::abs(p.z)) - 3.6f, 1.4f), p.y, 1), Gold);
    const float seg = 6.2831853f / 12, a = std::fmod(ang + 6.2831853f + seg * .5f, seg) - seg * .5f;
    add(h, sphere({std::sin(a) * rad, p.y + 2, std::cos(a) * rad - 37}, 1.9f), Steel);
    static const V3 at[] = {{30, -14, 0}, {43, -19, 0}, {54, -30, 0}, {57, -45, 0}, {51, -59, 0}};
    static const float r[] = {8.6f, 8, 6.4f, 4.2f, 1.4f};
    const V3 m{std::abs(p.x), p.y, p.z};
    const float horn = bent(m, at, r, 3);
    add(h, horn + std::sin(p.y * .9f + m.x * .5f) * .18f, m.x > 52 && p.y < -47 ? int(Trunk) : int(Bone));
    add(h, capsule(m, {33, -15, 0}, {38, -17, 0}, 9.8f, 9.4f), Gold);
    return h;
}

Hit partyCone(V3 p, bool)
{
    const float r = 27 * clamp01((p.y + 62) / 62) + 1.4f, ang = std::atan2(p.x, p.z);
    const float d = smax((len2(p.x, p.z) - r) * .9f, std::max(p.y - 2, -64 - p.y), 1.5f);
    const float swirl = std::fmod(ang * 3 / 6.2831853f + p.y * .055f + 40, 1.f) * 3;
    Hit h{d * .9f, swirl < 1 ? int(PetalP) : swirl < 2 ? int(GiftY) : int(Mint)};
    const V3 t = p - V3{0, -62, 0};
    if (len(t) > 24) {
        add(h, len(t) - 12, Violet);
    } else { // tepesinde püskül
        const V3 n = norm(t);
        const float spikes = std::sin(n.x * 11 + 1) * std::sin(n.y * 11) * std::sin(n.z * 11 + 2);
        add(h, (sphere(t, 8.2f) - spikes * 3) * .55f, Violet);
    }
    const float edge = std::abs(std::fmod(ang + 6.2831853f, .5236f) - .2618f) * 27;
    add(h, ellipsoid({edge, p.y - 1, len2(p.x, p.z) - 27.5f}, {4.4f, 3.6f, 2.8f}), Linen); // fırfırı
    return h;
}

Hit nightcap(V3 p, bool fine)
{
    static const V3 at[] = {{0, 2, 0}, {0, -18, 0}, {7, -36, 1}, {22, -44, 3}, {39, -40, 5}, {52, -26, 6}, {59, -10, 6}, {float(kNightTip[0]), float(kNightTip[1]) - 4, 6}};
    static const float r[] = {34, 28, 21, 16, 12, 8.8f, 6, 3.6f};
    float d = std::max(bent(p, at, r, 8), p.y - 5);
    // Boyunca giden yol: çizgiler ve katlar buna göre
    float along = 0, best = 1e9f, sum = 0;
    for (int i = 0; i + 1 < 8; ++i) {
        const V3 ba = at[i + 1] - at[i];
        const float u = clamp01(dot(p - at[i], ba) / dot(ba, ba)), q = len(p - at[i] - ba * u);
        if (q < best) {
            best = q;
            along = sum + u * len(ba);
        }
        sum += len(ba);
    }
    d += (std::sin(along * .55f + std::sin(p.x * .2f) * .6f) * .5f * sstep(14, 36, along) + (fine ? noise(p * 1.2f) * .12f : 0));
    Hit h{d * .8f, std::fmod(along + 200, 17.f) < 8.5f ? int(Night) : int(Sky)};
    const V3 f{p.x, p.y - 3 - p.x * p.x * .0052f, p.z};
    const float ribs = fine ? std::sin(std::atan2(p.x, p.z) * 40) * .4f : 0;
    add(h, (len2(len2(f.x, f.z) - 34.5f, f.y * .82f) - 7.4f + ribs) * .85f, Linen);
    return h;
}

Hit phones(V3 p, bool) // Gardi'nin kafasının koordinatlarında: turuncu kulaklarını örter
{
    Hit h{1e9f, Coal};
    const float arc = std::abs(rect2(p.x, p.y + 59, 81, 63, 58)) - 3.2f;
    add(h, smax(smax(arc, std::abs(p.z) - 8.5f, 3), p.y + 66, 2), Violet);
    add(h, smax(smax(std::abs(rect2(p.x, p.y + 59, 78, 60, 55)) - 2.6f, std::abs(p.z) - 6.5f, 3), std::abs(p.x) - 40, 3), Coal); // tepesindeki minder
    const V3 e{std::abs(p.x), p.y + 58, p.z};
    add(h, box(e - V3{72, 0, 0}, {6.5f, 25.5f, 23}, 6), Coal);           // yumuşak yastık
    add(h, box(e - V3{82.5f, 0, 0}, {7.5f, 23, 20.5f}, 7), Violet);
    add(h, box(e - V3{88, 0, 0}, {3.6f, 14.5f, 13}, 3.2f), Shell);
    add(h, box(e - V3{81, -24, 0}, {4, 7, 7}, 2.5f), Steel);
    return h;
}
Hit phonesSide(V3 p, bool) // kulağın ortası (0,0), bandı başın üstünden aşar
{
    const V3 q{p.x + p.y * .10f, p.y, p.z};
    Hit h{smax(smax(std::abs(rect2(q.z, q.y - 4, 30, 30, 26)) - 2.4f, std::abs(q.x) - 5.6f, 2.6f), q.y + 6, 2), Violet};
    const auto disk = [&](float r, float z, float half, float k) { return smax(len2(p.x, p.y) - r, std::abs(p.z - z) - half, k); };
    add(h, disk(14.5f, 27, 4, 4), Coal);
    add(h, disk(12.6f, 32, 4, 4), Violet);
    add(h, disk(6.6f, 36.5f, 2, 1.6f), Shell);
    return h;
}

Hit bongo(V3 p, bool) // iki küçük davul, dipleri y=0
{
    Hit h{box(p - V3{0, -20, 0}, {8, 5, 6}, 2), Trunk};
    const float r = 16.5f + (p.x > 0 ? 1.5f : 0);
    const V3 q{std::abs(p.x) - 18.5f, p.y + 17, p.z};
    const float rad = len2(q.x, q.z), wall = rad - r + (q.y + 17) * .10f;
    add(h, smax(wall, std::abs(q.y) - 17, 2) * .95f, p.x > 0 ? int(Orange) : int(Mint));
    for (float y : {-15.f, 12.f})
        add(h, len2(rad - r + (y + 17) * .10f, q.y - y) - 1.9f, Gold);
    add(h, smax(rad - r + 1.4f, std::abs(q.y + 17) - 2.2f, 1.4f), Mane);
    return h;
}

// Gözlükler Gardi'nin kafasının koordinatlarında, camın önünde durur; camları canlı çizilir
float temples(V3 p, float x, float r) // sapları kulağa gider
{
    const V3 m{std::abs(p.x), p.y, p.z};
    return capsule(m, {x, -70, 43}, {70, -66, 24}, r, r * .8f);
}
Hit glassesRound(V3 p, bool)
{
    const V3 m{std::abs(p.x), p.y, p.z};
    float d = len2(len2(m.x - 25, m.y + 66) - 21.5f, m.z - 47) - 2.3f;
    d = std::min(d, capsule(m, {0, -73, 49}, {5, -70, 47.5f}, 2, 1.8f)); // burnunun üstündeki köprü
    return {std::min(d, temples(p, 46, 2)), Gold};
}
Hit glassesThick(V3 p, bool)
{
    const V3 m{std::abs(p.x), p.y, p.z};
    const float ring = rect2(m.x - 26, m.y + 66 + m.x * .06f, 24.5f, 20.5f, 11);
    float d = smax(std::abs(ring + 2.2f) - 2.9f, std::abs(m.z - 47) - 2.8f, 2.2f);
    d = std::min(d, box(p - V3{0, -71, 47}, {5, 3, 2.6f}, 2));
    return {std::min(d, temples(p, 49, 3)), MugRed};
}
Hit monocle(V3 p, bool)
{
    const V3 c = p - V3{25, -66, 47};
    Hit h{len2(len2(c.x, c.y) - 21.5f, c.z) - 2.6f, Gold};
    add(h, sphere(c - V3{19.5f, 12, 0}, 3), Gold);
    // Zinciri kulağına sarkar
    const float u = clamp01((c.x - 20) / 27), sag = 13 + 24 * u - 34 * u * u;
    const V3 k{c.x - 20 - 27 * u, c.y - sag, c.z + 16 * u};
    add(h, (len(k) - 1.5f - .6f * std::sin(u * 48)) * .55f, Gold);
    return h;
}

// Şapkalar hafif yukarıdan görünür; yandan görünüşünde önü -x'e bakar (hayvanlar için), deg bakışın açısı
V3 above(V3 p)
{
    const float ca = .982f, sa = .189f;
    return {p.x, p.y * ca - p.z * sa, p.y * sa + p.z * ca};
}
template <Hit (*M)(V3, bool)>
Hit front(V3 p, bool fine) { return M(above(p), fine); }
template <Hit (*M)(V3, bool), int Deg = 90>
Hit side(V3 p, bool fine)
{
    static const float c = std::cos(float(Deg) * .0174533f), s = std::sin(float(Deg) * .0174533f);
    const V3 q = above(p);
    return M({q.x * c + q.z * s, q.y, q.z * c - q.x * s}, fine);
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
        {santa, {-48, -72, 116, 94}, 60, 1.4f},
        {pompom, {-13, -13, 26, 26}, 30, 1.4f},
        {desk, {-56, -24, 112, 26}, 50, 1.4f},
        {laptop, {-35, -55, 70, 40}, 40, 1.4f},
        {mug, {-17, -26, 44, 35}, 40, 1.6f},
        {snowball, {-34, -34, 68, 68}, 50, 1.6f},
        {tree, {-125, -334, 250, 346}, 150, 1.2f},
        {pine, {-125, -318, 250, 330}, 150, 1.2f},
        {house, {-86, -138, 172, 150}, 120, 1.2f},
        {signPost, {-54, -108, 104, 120}, 60, 1.3f},
        {sleigh, {-66, -118, 144, 122}, 60, 1.1f},
        {santaArm, {-11, -13, 60, 28}, 30, 1.1f},
        {deer, {-50, -160, 120, 122}, 50, 1.1f},
        {deerFore, {-10, -12, 21, 42}, 30, 0},
        {deerHind, {-14, -14, 30, 46}, 30, 0},
        {deerShin, {-5, -5, 14, 35}, 30, 0},
        {present, {-26, -52, 52, 56}, 50, 1.4f},
        {capsuleEgg, {-62, -156, 124, 160}, 80, 1.4f},
        {pawEgg, {-62, -156, 124, 160}, 80, 1.4f},
        {phones, {-96, -127, 192, 100}, 50, 1.4f},
        {phonesSide, {-18, -36, 36, 54}, 60, 1.6f},
        {nightcap, {-48, -68, 122, 90}, 60, 1.4f},
        {front<partyCone>, {-36, -78, 72, 92}, 60, 1.4f},
        {front<bongo>, {-40, -46, 80, 52}, 50, 1.4f},
        {glassesRound, {-76, -94, 152, 56}, 60, .8f},
        {glassesThick, {-76, -94, 152, 56}, 60, .8f},
        {monocle, {-2, -94, 78, 56}, 60, .8f},
        {front<fedora>, {-61, -54, 122, 80}, 90, 1.4f},
        {front<chef>, {-48, -72, 96, 88}, 90, 1.4f},
        {front<pirate>, {-70, -60, 140, 76}, 90, 1.4f},
        {front<explorer>, {-60, -54, 120, 82}, 90, 1.4f},
        {front<beret>, {-52, -46, 112, 60}, 90, 1.4f},
        {front<crown>, {-46, -52, 92, 70}, 90, 1.4f},
        {front<wizard>, {-64, -84, 128, 108}, 90, 1.4f},
        {front<captain>, {-54, -52, 108, 80}, 90, 1.4f},
        {front<topHat>, {-58, -76, 116, 96}, 90, 1.4f},
        {front<wreath>, {-58, -32, 116, 64}, 90, 1.4f},
        {front<cowboy>, {-72, -62, 144, 86}, 90, 1.4f},
        {front<viking>, {-64, -68, 128, 84}, 90, 1.4f},
        {side<fedora, 60>, {-61, -54, 122, 80}, 90, 1.8f},
        {side<chef>, {-48, -72, 96, 88}, 90, 1.8f},
        {side<pirate, 40>, {-70, -60, 140, 76}, 90, 1.8f},
        {side<explorer>, {-60, -54, 120, 82}, 90, 1.8f},
        {side<beret>, {-52, -46, 112, 60}, 90, 1.8f},
        {side<crown>, {-46, -52, 92, 70}, 90, 1.8f},
        {side<wizard>, {-64, -84, 128, 108}, 90, 1.8f},
        {side<captain>, {-66, -56, 116, 86}, 90, 1.8f},
        {side<topHat>, {-58, -76, 116, 96}, 90, 1.8f},
        {side<wreath>, {-58, -32, 116, 64}, 90, 1.8f},
        {side<cowboy>, {-72, -62, 144, 86}, 90, 1.8f},
        {side<viking, 38>, {-64, -68, 128, 84}, 90, 1.8f},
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
        albedo = mix(albedo * (1 + noise(p * .12f) * .3f), rgb(0xF2F7FD), part == Part::Pine ? 0 : s);
    } else if (mat == Wood || mat == Trunk) {
        albedo = albedo * (1 + .22f * std::sin(p.x * .35f + noise(p * V3{.05f, .5f, .3f}) * 5));
    } else if (mat == Hide) { // sırtı koyu, karnı açık; tüyleri uçlarda ağarır
        const float under = sstep(.05f, .85f, n.y), streak = noise(p * V3{.10f, .45f, .45f}) * .22f;
        albedo = mix(albedo * (.92f + streak), rgb(0xCDB594), under * .55f);
        if (part != Part::Deer) // bacaklar aşağı doğru koyulaşır
            albedo = albedo * mixf(1, .62f, sstep(6, 26, p.y + (part == Part::DeerShin ? 24 : 0)));
    } else if (mat == Skin) { // yanakları al al
        const V3 a = p - V3{23.5f, -85.5f, 7}, b = p - V3{15, -85.5f, 15}, q = len(a) < len(b) ? a : b;
        albedo = mix(albedo, rgb(0xE8705F), .55f * sstep(8, 1, len(q)));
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
        if (part == Part::Tree || part == Part::Pine) { // koni + dipteki hediyeler: dışında kalan ışın boşuna yürümesin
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
                const int step = part == Part::Tree || part == Part::Pine ? 2 : 1;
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

// Bu ölçek için yeterli bir kopya var mı; yoksa arka planda yontar
static bool ensure(Part part, double need)
{
    struct Job {
        std::atomic<bool> ready{false};
        Entry e;
    };
    static auto& jobs = *new QHash<int, std::shared_ptr<Job>>;
    QVector<Entry>& all = cached(part);
    const auto enough = [&] { return std::any_of(all.cbegin(), all.cend(), [&](const Entry& e) { return e.res >= need * .98; }); };
    if (enough())
        return true;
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
    return enough();
}

bool warm(Part part, double res) { return ensure(part, res) || !cached(part).isEmpty(); }

bool sculptLater(QPainter& p, Part part)
{
    if (needed(p) < .02) // belirirken henüz görünmeyecek kadar küçük
        return true;
    if (ensure(part, needed(p))) {
        sculpt(p, part);
        return true;
    }
    const QVector<Entry>& all = cached(part);
    if (all.isEmpty())
        return false;
    // Ekran ölçeği büyüdü: yenisi hazır olana kadar eldekinin en iyisi
    print(p, part, *std::max_element(all.cbegin(), all.cend(), [](const Entry& a, const Entry& b) { return a.res < b.res; }));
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
