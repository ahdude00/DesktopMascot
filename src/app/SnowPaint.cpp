#include "SnowPaint.h"
#include "Util.h"

#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <algorithm>
#include <array>
#include <cmath>
#include <random>
#include <vector>

namespace SnowPaint {
namespace {

constexpr double kPi = 3.14159265358979323846;

double soft(double v)
{
    v = clampd(v, 0, 1);
    return v * v * (3 - 2 * v);
}

// Kendini yineleyen gürültü döşemesi: ince tanecikler ve onların yumuşak öbekleri
constexpr int kTile = 256;
struct Grain {
    std::vector<float> fine, clump, row; // row: tek boyutlu gürültü için rastgele sayılar
    Grain()
        : fine(kTile * kTile)
        , clump(kTile * kTile)
        , row(kTile)
    {
        std::mt19937 gen(7);
        std::uniform_real_distribution<float> u(0, 1);
        for (float& v : fine)
            v = u(gen);
        for (float& v : row)
            v = u(gen);
        // İki yönde kutu ortalaması, üç kez: yaklaşık Gauss
        clump = fine;
        std::vector<float> tmp(clump.size());
        for (int pass = 0; pass < 3; ++pass)
            for (int dir = 0; dir < 2; ++dir) {
                for (int y = 0; y < kTile; ++y)
                    for (int x = 0; x < kTile; ++x) {
                        float s = 0;
                        for (int k = -2; k <= 2; ++k)
                            s += dir ? clump[size_t(((y + k) & 255) * kTile + x)] : clump[size_t(y * kTile + ((x + k) & 255))];
                        tmp[size_t(y * kTile + x)] = s / 5;
                    }
                clump.swap(tmp);
            }
    }
};
const Grain& grain()
{
    static const Grain g;
    return g;
}

double noise1(double x, int seed, int octaves)
{
    const std::vector<float>& t = grain().row;
    double sum = 0, amp = 1;
    for (int k = 0; k < octaves; ++k) {
        const double f = std::floor(x), u = soft(x - f);
        const int i = int(f) + seed * 37 + k * 71;
        sum += amp * (double(t[size_t(i & 255)]) * (1 - u) + double(t[size_t((i + 1) & 255)]) * u - .5);
        amp *= .5;
        x *= 2.03;
    }
    return sum;
}

double density(const QPainter& p) { return p.device() ? p.device()->devicePixelRatioF() : 1; }

// Bir kez üretilip saklanan küçük resimler
enum class Kind { Dot, Close, Crystal, Puff, Frost };
template <typename Make>
const QPixmap& stored(Kind kind, int which, double dpr, Make make)
{
    static auto& all = *new QHash<int, QPixmap>;
    const int key = int(kind) + 8 * (which & 255) + 2048 * int(dpr * 100);
    auto it = all.find(key);
    if (it == all.end())
        it = all.insert(key, QPixmap::fromImage(make()));
    return *it;
}

} // namespace

void drift(QPainter& p, const QRectF& clip, const Drift& d)
{
    const QTransform dev = p.deviceTransform();
    const double res = std::max(.25, dev.m11());
    const auto X = [&](double x) { return dev.m11() * x + dev.dx(); };
    const int x0 = int(std::floor(X(std::max(d.x0, clip.left())))), x1 = int(std::ceil(X(std::min(d.x1, clip.right()))));
    if (x1 <= x0)
        return;
    // Sütun sütun: üst yüzey, alt kenar, eğim, kıvrım. Eğim komşulardan bulunduğu için iki yandan taşar.
    const int pad = std::max(2, int(std::ceil(4 * res))), n = x1 - x0 + 2 * pad;
    std::vector<double> rise(size_t(n), 0), base(size_t(n), 0);
    double peak = 0, top = 1e9, bottom = -1e9;
    for (int i = 0; i < n; ++i) {
        const double x = (x0 - pad + i + .5 - dev.dx()) / dev.m11();
        base[size_t(i)] = d.base(x);
        rise[size_t(i)] = x < d.x0 || x > d.x1 ? 0 : std::max(0.0, d.rise(x));
        if (rise[size_t(i)] > .3) {
            peak = std::max(peak, rise[size_t(i)]);
            top = std::min(top, base[size_t(i)] - rise[size_t(i)]);
            bottom = std::max(bottom, base[size_t(i)]);
        }
    }
    if (peak < .4)
        return;
    const auto Y = [&](double y) { return dev.m22() * y + dev.dy(); };
    const int y0 = int(std::floor(Y(std::max(top - 2, clip.top())))), y1 = int(std::ceil(Y(std::min(bottom + d.lip * 1.8 + 6, clip.bottom()))));
    if (y1 <= y0)
        return;

    // Derinliğe göre sönen iki eğri, tablo olarak
    static const auto fade = [] {
        std::array<std::pair<float, float>, 512> t{};
        for (size_t i = 0; i < t.size(); ++i) {
            const double v = double(i) / 8;
            t[i] = {float(std::exp(-v / 5)), float(std::exp(-v / 1.4))};
        }
        return t;
    }();
    const Grain& g = grain();
    const unsigned sparkBelow = unsigned(d.glitter * 65536);
    QImage img(x1 - x0, y1 - y0, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    std::vector<quint32*> rows(size_t(y1 - y0));
    for (int y = 0; y < y1 - y0; ++y)
        rows[size_t(y)] = reinterpret_cast<quint32*>(img.scanLine(y));
    for (int cx = 0; cx < x1 - x0; ++cx) {
        const size_t i = size_t(cx + pad);
        const double h = rise[i];
        if (h < .3)
            continue;
        const double x = (x0 + cx + .5 - dev.dx()) / dev.m11(), step = pad / res;
        const double here = base[i] - h, prev = base[i - size_t(pad)] - rise[i - size_t(pad)], next = base[i + size_t(pad)] - rise[i + size_t(pad)];
        const float slope = float(clampd((next - prev) / (2 * step), -1.6, 1.6)), bend = float(clampd(-(next + prev - 2 * here) / (step * step), -.2, .2));
        // Kenardan sarkan yumuşak dudak
        const double lip = d.lip * clampd(.5 + noise1(x * .055, d.seed + 50, 2) * 1.9, 0, 1.7) * std::min(1.0, h / 3);
        const double under = base[i] + lip;
        const float thick = float(std::max(1.0, h + lip));
        const float alphaX = float(std::min(1.0, h / 1.2));
        const int gx = int(std::floor(x * res)) & 255;
        for (int cy = 0; cy < y1 - y0; ++cy) {
            const double y = (y0 + cy + .5 - dev.dy()) / dev.m22();
            const float depth = float(y - here);
            if (depth < -1.5f)
                continue;
            const double below = y - under;
            quint32& out = rows[size_t(cy)][cx];
            if (below > 6)
                break;
            const float cover = std::clamp(float(depth * res) + .5f, 0.f, 1.f) * std::clamp(float(-below * res) + .5f, 0.f, 1.f) * alphaX;
            // Arkasındaki yüzeye düşen gölge ve üst kenarda, beyaz sayfada bile seçilsin diye ince mavi bir iz
            float shade = 0;
            if (below > -1 && h > 1)
                shade = .30f * float(1 - below / 6) * float(1 - std::max(0.0, below) / 6);
            else if (depth < .6f)
                shade = .34f * (1 - std::clamp(-depth / 1.5f, 0.f, 1.f)) * alphaX;
            float r = 0, gr = 0, b = 0;
            if (cover > 0) {
                const std::pair<float, float>& f = fade[size_t(std::clamp(int(depth * 8), 0, 511))];
                // Yüzeyde eğim, derinde bize dönük yüz aydınlanır
                const float nx = slope * f.first, ny = .35f + .65f * f.first, lit = (nx * -.45f + ny * .9f) / std::sqrt(nx * nx + ny * ny);
                const float u = std::clamp(depth / thick, 0.f, 1.f);
                float light = .62f + .36f * lit + .12f * f.second - .30f * u * std::sqrt(u);
                light -= std::clamp(bend * 3.4f, -.05f, .20f) * (.4f + .6f * f.first);
                const int gy = int(std::floor(y * res)) & 255;
                const float fine = g.fine[size_t(gy * kTile + gx)];
                light += (fine - .5f) * .035f + (g.clump[size_t(gy * kTile + gx)] - .5f) * .26f;
                const float k = std::clamp((light - .52f) * 2.35f, 0.f, 1.f);
                r = .60f + (.985f - .60f) * k;
                gr = .74f + (.995f - .74f) * k;
                b = .90f + (1.f - .90f) * k;
                if (depth > 1 && depth < 9) { // ışıldayan buz tanecikleri
                    const int hx = int(std::floor(x * res / 2)), hy = int(std::floor(y * res / 2));
                    unsigned q = unsigned(hx) * 374761393u + unsigned(hy) * 668265263u;
                    q = (q ^ (q >> 13)) * 1274126177u;
                    if (((q >> 8) & 0xffff) < sparkBelow)
                        r = gr = b = 1;
                }
            }
            const float back = shade * (1 - cover), a = cover + back;
            if (a < .004f)
                continue;
            const auto q = [](float v) { return quint32(std::clamp(int(v * 255 + .5f), 0, 255)); };
            const quint32 qa = q(a);
            out = (qa << 24) | (std::min(q(r * cover + .16f * back), qa) << 16) | (std::min(q(gr * cover + .26f * back), qa) << 8) | std::min(q(b * cover + .42f * back), qa);
        }
    }
    p.save();
    p.setTransform(QTransform());
    p.setTransform(p.deviceTransform().inverted());
    p.drawImage(QPointF(x0, y0), img);
    p.restore();
}

// ---------------------------------------------------------------- taneler

void dot(QPainter& p, QPointF at, double r, double alpha, Dot kind)
{
    const bool close = kind == Dot::Near;
    const double dpr = density(p);
    const int step = close ? int(std::lround(r)) : int(std::lround(r * 4)); // birkaç boy yeter
    const double size = close ? step : step / 4.0, reach = size * (close ? 2.1 : 2.8) + 1;
    const QPixmap& pix = stored(close ? Kind::Close : Kind::Dot, step, dpr, [&] {
        const int n = std::max(3, int(std::ceil(2 * reach * dpr)));
        QImage img(n, n, QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < n; ++y) {
            auto* out = reinterpret_cast<quint32*>(img.scanLine(y));
            for (int x = 0; x < n; ++x) {
                const double q = std::hypot(x + .5 - n / 2.0, y + .5 - n / 2.0) / dpr / size;
                const double white = close ? std::exp(-std::pow(q, 2.3)) : std::exp(-std::pow(q, 3));
                // Mavimsi hâlesi sayesinde beyaz sayfanın üstünde de belli belirsiz seçilir
                const double halo = close ? .10 * std::exp(-std::pow(q / 1.5, 4)) * (1 - white) : .30 * std::exp(-std::pow(q / 1.7, 3)) * (1 - white);
                const auto c = [](double v) { return quint32(std::clamp(int(v * 255 + .5), 0, 255)); };
                const quint32 a = c(white + halo);
                out[x] = (a << 24) | (std::min(c(white + .42 * halo), a) << 16) | (std::min(c(white + .56 * halo), a) << 8) | std::min(c(white + .76 * halo), a);
            }
        }
        return img;
    });
    p.setOpacity(alpha);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawPixmap(QRectF(at.x() - reach, at.y() - reach, 2 * reach, 2 * reach), pix, QRectF(pix.rect()));
    p.setOpacity(1);
}

void streak(QPainter& p, QPointF at, QPointF along, double r, double alpha)
{
    const auto line = [&](double w, const QColor& c, double k) { p.strokePath([&] {
        QPainterPath path(at - along * .5 * k);
        path.lineTo(at + along * .5 * k);
        return path; }(), QPen(c, w, Qt::SolidLine, Qt::RoundCap)); };
    line(r * 2.2, QColor(120, 155, 195, int(46 * alpha)), 1);
    line(r * 1.5, QColor(255, 255, 255, int(120 * alpha)), .85);
    line(r * .9, QColor(255, 255, 255, int(235 * alpha)), .5);
}

void crystal(QPainter& p, QPointF at, double r, double alpha, double turn, double squash, int design)
{
    design = ((design % 4) + 4) % 4;
    const double dpr = density(p);
    constexpr double kR = 12; // resim bu yarıçapta saklanır
    const QPixmap& pix = stored(Kind::Crystal, design, dpr, [&] {
        const int n = int(std::ceil(2 * (kR + 3) * dpr));
        QImage img(n, n, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter g(&img);
        g.setRenderHint(QPainter::Antialiasing);
        g.scale(dpr, dpr);
        g.translate(kR + 3, kR + 3);
        QPainterPath arm; // tek kol; altı kez döndürülür
        arm.moveTo(0, 0);
        arm.lineTo(0, -kR);
        const auto twig = [&](double y, double l, double a) {
            for (int s : {-1, 1}) {
                arm.moveTo(0, -kR * y);
                arm.lineTo(s * std::sin(a) * kR * l, -kR * y - std::cos(a) * kR * l);
            }
        };
        switch (design) {
        case 0: twig(.42, .32, 1.02); twig(.68, .24, 1.02); break;
        case 1: twig(.30, .24, 1.05); twig(.50, .30, 1.05); twig(.72, .20, 1.05); break;
        case 2: twig(.60, .38, 1.05); break;
        default: twig(.36, .18, 1.05); twig(.80, .22, .9); break;
        }
        if (design == 2 || design == 3) { // ortasında altıgen levha
            const double a = design == 2 ? .34 : .24;
            arm.moveTo(0, -kR * a);
            arm.lineTo(std::sin(kPi / 3) * kR * a, -std::cos(kPi / 3) * kR * a);
        }
        QPainterPath all;
        for (int i = 0; i < 6; ++i)
            all.addPath(QTransform().rotate(60 * i).map(arm));
        g.strokePath(all, QPen(QColor(110, 150, 200, 60), 2.9, Qt::SolidLine, Qt::RoundCap));
        g.strokePath(all, QPen(QColor(255, 255, 255, 90), 2.0, Qt::SolidLine, Qt::RoundCap));
        g.strokePath(all, QPen(QColor(255, 255, 255, 250), 1.05, Qt::SolidLine, Qt::RoundCap));
        return img;
    });
    p.save();
    p.setOpacity(alpha);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.translate(at);
    p.scale(r / kR, r / kR * squash);
    p.rotate(turn);
    p.drawPixmap(QRectF(-kR - 3, -kR - 3, 2 * kR + 6, 2 * kR + 6), pix, QRectF(pix.rect()));
    p.restore();
}

void glint(QPainter& p, QPointF at, double size, double alpha)
{
    QPainterPath star;
    for (int i = 0; i < 8; ++i) {
        const double a = i * kPi / 4, r = i % 2 ? size * .16 : (i % 4 ? size * .7 : size);
        const QPointF q = at + QPointF(std::sin(a) * r, -std::cos(a) * r);
        i ? star.lineTo(q) : star.moveTo(q);
    }
    star.closeSubpath();
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(120, 190, 255, int(90 * alpha)));
    p.drawEllipse(at, size * .42, size * .42);
    p.fillPath(star, QColor(255, 255, 255, int(255 * alpha)));
}

void puff(QPainter& p, QPointF at, double rx, double ry, double alpha)
{
    static const QPixmap& pix = stored(Kind::Puff, 0, 1, [] {
        QImage img(64, 64, QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) {
                const double q = std::hypot(x - 31.5, y - 31.5) / 32;
                const int a = int(255 * std::pow(std::max(0.0, 1 - q * q), 2.2));
                img.setPixel(x, y, qRgba(a, a, a, a));
            }
        return img;
    });
    p.setOpacity(alpha);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawPixmap(QRectF(at.x() - rx, at.y() - ry, 2 * rx, 2 * ry), pix, QRectF(pix.rect()));
    p.setOpacity(1);
}

void icicle(QPainter& p, QPointF top, double w, double len)
{
    if (len < 2)
        return;
    QPainterPath path;
    path.moveTo(top + QPointF(-w / 2, -1));
    path.cubicTo(top + QPointF(-w * .42, len * .35), top + QPointF(-w * .12, len * .6), top + QPointF(0, len));
    path.cubicTo(top + QPointF(w * .2, len * .6), top + QPointF(w * .36, len * .3), top + QPointF(w / 2, -1));
    path.closeSubpath();
    QLinearGradient g(top.x() - w / 2, 0, top.x() + w / 2, 0);
    g.setColorAt(0, QColor(0xF4, 0xFB, 0xFF, 235));
    g.setColorAt(.45, QColor(0xB9, 0xDD, 0xF8, 215));
    g.setColorAt(1, QColor(0x86, 0xB4, 0xE0, 225));
    p.fillPath(path, g);
    p.strokePath(path, QPen(QColor(0x5E, 0x8A, 0xBA, 170), .9));
    p.setPen(QPen(QColor(255, 255, 255, 210), 1));
    p.drawLine(top + QPointF(-w * .16, 1), top + QPointF(-w * .06, len * .5));
}

// ---------------------------------------------------------------- ayaz

namespace {

constexpr int kStrip = 520; // ayaz şeridi bu kadar pikselde bir yinelenir

// Eğrelti otu gibi dallanan bir buz çiçeği
void fern(QPainter& p, QPointF at, double angle, double len, double w, int level, std::mt19937& gen)
{
    std::uniform_real_distribution<double> u(0, 1);
    const int steps = std::max(3, int(len / 2.6));
    const double curl = (u(gen) - .5) * .09;
    QPointF q = at;
    double a = angle;
    for (int i = 0; i < steps; ++i) {
        const double k = 1 - double(i) / steps;
        const QPointF next = q + QPointF(std::sin(a), -std::cos(a)) * (len / steps);
        p.setPen(QPen(QColor(255, 255, 255, int(60 + 150 * k)), w * (.35 + .65 * k), Qt::SolidLine, Qt::RoundCap));
        p.drawLine(q, next);
        if (level > 0 && i > 0)
            for (int s : {-1, 1})
                if (u(gen) < .92)
                    fern(p, next, a + s * (.86 + .2 * u(gen)), len * (.16 + .26 * k) * (.7 + .5 * u(gen)), w * .62, level - 1, gen);
        q = next;
        a += curl;
    }
}

const QPixmap& frostStrip(double dpr)
{
    return stored(Kind::Frost, 0, dpr, [dpr] {
        QImage img(int(kStrip * dpr), int(kFrostDepth * dpr), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(dpr, dpr);
        for (int copy : {-1, 0, 1}) { // uçları birbirini tutsun
            std::mt19937 gen(21);
            std::uniform_real_distribution<double> u(0, 1);
            p.save();
            p.translate(copy * kStrip, kFrostDepth);
            for (double x = 0; x < kStrip; x += 9 + 13 * u(gen)) {
                const double big = std::pow(u(gen), 2.2);
                fern(p, {x, 1}, (u(gen) - .5) * 1.5, 7 + 24 * big, .75 + .45 * big, 2, gen);
            }
            p.restore();
        }
        // Camın kenarı buğulu
        p.setCompositionMode(QPainter::CompositionMode_DestinationOver);
        QLinearGradient g(0, kFrostDepth, 0, kFrostDepth - 15);
        g.setColorAt(0, QColor(226, 240, 255, 150));
        g.setColorAt(.4, QColor(226, 240, 255, 60));
        g.setColorAt(1, QColor(226, 240, 255, 0));
        p.fillRect(QRectF(0, 0, kStrip, kFrostDepth), g);
        return img;
    });
}

} // namespace

void frost(QPainter& p, const QRectF& w, const QRectF& clip, double k, int seed)
{
    const double dpr = density(p);
    const QPixmap& strip = frostStrip(dpr);
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const double deep = kFrostDepth * (.35 + .65 * k);
    // Dört kenar: şerit, kökü kenarda olacak biçimde döndürülür
    const auto edge = [&](QPointF from, double angle, double length, double depth, int shift, double alpha) {
        QTransform t;
        t.translate(from.x(), from.y());
        t.rotate(angle);
        const QRectF part = t.inverted().mapRect(clip).intersected(QRectF(0, -depth, length, depth));
        if (part.isEmpty())
            return;
        p.save();
        p.setTransform(t, true);
        p.setClipRect(part, Qt::IntersectClip);
        p.setOpacity(k * alpha);
        for (double x = -(shift % kStrip); x < part.right(); x += kStrip)
            if (x + kStrip > part.left())
                p.drawPixmap(QRectF(x, -depth, kStrip, depth), strip, QRectF(strip.rect()));
        p.restore();
    };
    edge(w.bottomLeft(), 0, w.width(), deep, seed * 97, .9);
    edge(w.topLeft(), 90, w.height(), deep * .85, seed * 53, .8);
    edge(w.bottomRight(), -90, w.height(), deep * .62, seed * 31, .7); // kaydırma çubuğu okunsun
    edge(w.topRight(), 180, w.width(), deep * .5, seed * 11, .6);
    p.restore();
}

} // namespace SnowPaint
