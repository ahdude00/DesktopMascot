#include "Tree.h"
#include "Sculpt.h"
#include "Util.h"

#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <atomic>
#include <cmath>
#include <thread>

namespace {

constexpr double kPi = 3.14159265358979323846;
// Ağaç birimleri: gövdenin yerdeki ortası (0,0), yukarı -y. Ölçek Gardi'ninkiyle aynı.
constexpr double kW = 250, kH = 346, kFoot = 12;
const QColor kOutline(0x25, 0x30, 0x3A);

QPen roundPen(const QColor& c, double w) { return QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin); }

void fillStroke(QPainter& p, const QPainterPath& path, const QBrush& fill, double w = 2.8)
{
    p.fillPath(path, fill);
    p.strokePath(path, roundPen(kOutline, w));
}

QPainterPath box(double x, double y, double w, double h, double r)
{
    QPainterPath p;
    p.addRoundedRect(QRectF(x, y, w, h), r, r);
    return p;
}

QPainterPath starPath(QPointF c, double r)
{
    QPainterPath p;
    for (int i = 0; i < 10; ++i) {
        const double a = -kPi / 2 + i * kPi / 5, rr = i % 2 ? r * .46 : r;
        const QPointF q = c + QPointF(std::cos(a) * rr, std::sin(a) * rr);
        i ? p.lineTo(q) : p.moveTo(q);
    }
    p.closeSubpath();
    return p;
}

struct Tier {
    double top, bottom, half; // tepe ve etek yüksekliği, etek yarı genişliği
};
const Tier kTiers[] = {{-150, -46, 92}, {-204, -100, 76}, {-250, -156, 58}, {-288, -208, 40}};

// Eteği dalgalı bir kat
QPainterPath tierPath(const Tier& t)
{
    QPainterPath p;
    p.moveTo(0, t.top);
    p.cubicTo(t.half * .22, t.top + (t.bottom - t.top) * .45, t.half * .55, t.bottom - 16, t.half, t.bottom - 6);
    const int n = 5;
    for (int i = 0; i < n; ++i) {
        const double x0 = t.half - 2 * t.half * i / n, x1 = t.half - 2 * t.half * (i + 1) / n;
        auto y = [&](double x) { return t.bottom - 6 + 10 * (1 - (x / t.half) * (x / t.half)); };
        p.quadTo((x0 + x1) / 2, std::max(y(x0), y(x1)) + 11, x1, y(x1));
    }
    p.cubicTo(-t.half * .55, t.bottom - 16, -t.half * .22, t.top + (t.bottom - t.top) * .45, 0, t.top);
    p.closeSubpath();
    return p;
}

const QColor kLights[] = {QColor(0xFF, 0x5B, 0x5B), QColor(0xFF, 0xD2, 0x4A), QColor(0x5F, 0xF3, 0xE7), QColor(0x6F, 0xA8, 0xFF),
                          QColor(0xFF, 0x8A, 0xD0)};
const QPointF kLamps[] = {{-62, -66}, {-34, -56}, {-4, -52}, {28, -56}, {58, -65}, {-46, -120}, {-18, -112}, {12, -111}, {42, -119},
                          {-32, -173}, {-6, -166}, {22, -169}, {-18, -222}, {8, -219}};

void bauble(QPainter& p, QPointF c, double r, const QColor& col)
{
    QRadialGradient g(c - QPointF(r * .35, r * .4), r * 1.7);
    g.setColorAt(0, col.lighter(165));
    g.setColorAt(.45, col);
    g.setColorAt(1, col.darker(170));
    QPainterPath b;
    b.addEllipse(c, r, r);
    p.fillPath(box(c.x() - 2, c.y() - r - 3, 4, 4, 1), QColor(0xE8, 0xC2, 0x5A));
    fillStroke(p, b, g, 2);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 190));
    p.drawEllipse(c - QPointF(r * .35, r * .4), r * .24, r * .18);
}

void gift(QPainter& p, double x, double w, double h, const QColor& col, const QColor& ribbon)
{
    QLinearGradient g(0, -h, 0, 0);
    g.setColorAt(0, col.lighter(118));
    g.setColorAt(1, col.darker(118));
    fillStroke(p, box(x, -h, w, h, 3), g, 2.6);
    p.fillRect(QRectF(x + w / 2 - 3.5, -h + 1, 7, h - 2), ribbon);
    fillStroke(p, box(x - 3, -h - 2, w + 6, 9, 3), col.lighter(112), 2.6);
    p.fillRect(QRectF(x + w / 2 - 3.5, -h - 1, 7, 7), ribbon);
    for (int s : {-1, 1}) {
        QPainterPath bow;
        bow.moveTo(x + w / 2, -h - 2);
        bow.cubicTo(x + w / 2 + s * 5, -h - 17, x + w / 2 + s * 18, -h - 13, x + w / 2, -h - 2);
        fillStroke(p, bow, ribbon, 2);
    }
}

} // namespace

// Pencere iş bitmeden kapanabilir; sonuç paylaşılan kutuda durur, iş parçacığı pencereye hiç dokunmaz.
struct Tree::Job {
    std::atomic<bool> ready{false};
    double dpr = 1;
    QImage img;
};

Tree::~Tree() = default;

void Tree::requestSculpt()
{
    m_job = std::make_shared<Job>();
    m_job->dpr = devicePixelRatioF();
    std::thread([job = m_job, res = m_S * m_job->dpr] {
        job->img = Sculpt::render(Sculpt::Part::Tree, res, true);
        job->ready = true;
    }).detach();
}

Tree::Tree()
    : QWidget(nullptr)
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool | Qt::NoDropShadowWindowHint
                   | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setWindowTitle(QStringLiteral("Gardi yılbaşı ağacı"));
    for (int i = 0; i < 9; ++i)
        m_flakes.push_back({rnd(-kW / 2 + 8, kW / 2 - 8), rnd(-kH + 14, 0), rnd(13, 26), rnd(1.8, 3.4), rnd(0, 6)});
}

void Tree::setCorner(int side)
{
    m_side = side < 0 ? -1 : 1;
    m_area = {};
}

void Tree::setMargin(double px)
{
    m_margin = px;
    m_area = {};
}

double Tree::feetX() const
{
    // Çok dar bir ekranda ya da ekran değişince dışarıda kalmasın
    const double in = kW / 2 * m_S + clampd(m_margin, -kW * .22 * m_S, std::max(0.0, m_area.width() - kW * m_S));
    return m_side < 0 ? m_area.left() + in : m_area.right() + 1 - in;
}

void Tree::place(double S)
{
    const QRect a = QGuiApplication::primaryScreen()->availableGeometry();
    if (a == m_area && S == m_S)
        return;
    m_area = a;
    if (S != m_S) {
        m_S = S;
        m_still = {};
        m_sculpted = false;
        setFixedSize(int(std::ceil(kW * S)), int(std::ceil(kH * S)));
    }
    move(int(std::lround(feetX() - width() / 2.0)), a.bottom() + 1 - height() + int(kFoot * S * .5));
}

void Tree::tick(double dt)
{
    if (!isVisible())
        return;
    m_checkT -= dt;
    if (m_checkT <= 0) {
        m_checkT = 1;
        place(m_S);
    }
    if (m_job && m_job->ready) {
        if (m_job->dpr == devicePixelRatioF()) {
            m_still = QPixmap(size() * m_job->dpr);
            m_still.setDevicePixelRatio(m_job->dpr);
            m_still.fill(Qt::transparent);
            QPainter p(&m_still);
            QImage img = m_job->img;
            img.setDevicePixelRatio(m_job->dpr);
            p.drawImage(QPointF(0, height() - kFoot * m_S + Sculpt::bounds(Sculpt::Part::Tree).top() * m_S), img);
            m_sculpted = true;
        }
        m_job.reset();
        update();
    }
    m_t += dt;
    m_sparkT = std::max(0.0, m_sparkT - dt);
    for (Flake& f : m_flakes) {
        f.y += f.v * dt;
        if (f.y > -4)
            f = {rnd(-kW / 2 + 8, kW / 2 - 8), -kH + 14, rnd(13, 26), rnd(1.8, 3.4), rnd(0, 6)};
    }
    if (m_fireT > 0) {
        m_fireT -= dt;
        m_nextBurst -= dt;
        if (m_nextBurst <= 0) {
            m_nextBurst = rnd(.35, .7);
            const QPointF c(rnd(-70, 70), rnd(-290, -190));
            const QColor col = kLights[int(rnd01() * 5) % 5];
            for (int i = 0; i < 26; ++i) {
                const double a = i * 2 * kPi / 26, v = rnd(55, 85);
                m_sparks.push_back({c, QPointF(std::cos(a) * v, std::sin(a) * v), 0, rnd(.7, 1.1), i % 4 ? col : QColor(Qt::white)});
            }
        }
    }
    for (Spark& s : m_sparks) {
        s.life += dt;
        s.p += s.v * dt;
        s.v *= std::exp(-dt * 1.4);
        s.v.ry() += 55 * dt;
    }
    m_sparks.erase(std::remove_if(m_sparks.begin(), m_sparks.end(), [](const Spark& s) { return s.life >= s.max; }), m_sparks.end());

    // Hep ekranda duran bir süs için saniyede 15 kare yeter; havai fişekte tam hız
    m_frame += dt;
    if (m_frame >= (m_sparks.empty() && m_sparkT <= 0 ? 1.0 / 15 : 0)) {
        m_frame = 0;
        update();
    }
}

void Tree::renderStill()
{
    const double dpr = devicePixelRatioF();
    m_still = QPixmap(size() * dpr);
    m_still.setDevicePixelRatio(dpr);
    m_still.fill(Qt::transparent);
    QPainter p(&m_still);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(width() / 2.0, height() - kFoot * m_S);
    p.scale(m_S, m_S);

    // Kar yığını
    QPainterPath snow;
    snow.moveTo(-118, 8);
    snow.cubicTo(-108, -12, -70, -10, -52, -9);
    snow.cubicTo(-20, -18, 22, -17, 50, -9);
    snow.cubicTo(76, -12, 108, -8, 118, 8);
    snow.closeSubpath();
    QLinearGradient sg(0, -16, 0, 8);
    sg.setColorAt(0, Qt::white);
    sg.setColorAt(1, QColor(0xC6, 0xD6, 0xE8));
    p.fillPath(snow, sg);

    // Gövde
    QLinearGradient trunk(-14, 0, 14, 0);
    trunk.setColorAt(0, QColor(0xA8, 0x6E, 0x42));
    trunk.setColorAt(1, QColor(0x6E, 0x42, 0x24));
    fillStroke(p, box(-13, -52, 26, 46, 4), trunk);

    int i = 0;
    for (const Tier& t : kTiers) {
        const QPainterPath path = tierPath(t);
        QLinearGradient g(-t.half, t.top, t.half, t.bottom);
        g.setColorAt(0, QColor(0x55, 0xB4, 0x6A));
        g.setColorAt(.5, QColor(0x2F, 0x8B, 0x50));
        g.setColorAt(1, QColor(0x17, 0x5B, 0x3A));
        p.fillPath(path, g);
        p.save();
        p.setClipPath(path);
        // Eteğin gölgesi ve sol üstten vuran ışık
        QLinearGradient low(0, t.bottom - 30, 0, t.bottom + 8);
        low.setColorAt(0, QColor(6, 40, 30, 0));
        low.setColorAt(1, QColor(6, 40, 30, 120));
        p.fillRect(QRectF(-100, t.bottom - 30, 200, 44), low);
        // Dallarda kar
        QPainterPath cap;
        cap.moveTo(-t.half - 4, t.bottom + 4);
        cap.cubicTo(-t.half * .7, t.bottom - 14, -t.half * .55, t.bottom - 26, -t.half * .38, t.bottom - 38);
        cap.cubicTo(-t.half * .42, t.bottom - 18, -t.half * .62, t.bottom - 4, -t.half - 4, t.bottom + 4);
        p.fillPath(cap, QColor(255, 255, 255, 225));
        p.restore();
        // Süs ipi
        QPainterPath tinsel;
        const double y = t.bottom - 16, h = t.half * .74;
        tinsel.moveTo(-h, y - 6);
        tinsel.quadTo(0, y + 17, h, y - 6);
        p.save();
        p.setClipPath(path);
        p.strokePath(tinsel, roundPen(QColor(0x9A, 0x6A, 0x10), 5.2));
        p.strokePath(tinsel, roundPen(i % 2 ? QColor(0xF3, 0xF6, 0xFB) : QColor(0xFF, 0xD2, 0x5C), 3));
        p.restore();
        p.strokePath(path, roundPen(kOutline, 2.8));
        ++i;
    }
    bauble(p, {-50, -84}, 7.5, QColor(0xE2, 0x3B, 0x47));
    bauble(p, {44, -88}, 7, QColor(0x3E, 0x7F, 0xE0));
    bauble(p, {4, -82}, 6.5, QColor(0xF0, 0xB4, 0x2B));
    bauble(p, {-30, -139}, 6.5, QColor(0x9B, 0x5D, 0xE0));
    bauble(p, {30, -142}, 7, QColor(0xE2, 0x3B, 0x47));
    bauble(p, {-14, -194}, 6, QColor(0x3E, 0x7F, 0xE0));
    bauble(p, {17, -196}, 5.5, QColor(0xF0, 0xB4, 0x2B));

    gift(p, -84, 42, 32, QColor(0xD8, 0x3A, 0x48), QColor(0xFF, 0xE0, 0x82));
    gift(p, 44, 36, 40, QColor(0x3B, 0x78, 0xD2), QColor(0xF4, 0xF7, 0xFB));
    gift(p, -36, 30, 20, QColor(0xF0, 0xB9, 0x3A), QColor(0xD8, 0x3A, 0x48));
}

void Tree::paintEvent(QPaintEvent*)
{
    if (m_still.isNull() || m_still.devicePixelRatio() != devicePixelRatioF()) {
        renderStill();
        m_sculpted = false;
        requestSculpt();
    }
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(), Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setRenderHint(QPainter::Antialiasing);
    p.drawPixmap(0, 0, m_still);
    p.translate(width() / 2.0, height() - kFoot * m_S);
    p.scale(m_S, m_S);
    p.setPen(Qt::NoPen);

    // Işıklar: normalde ağır ağır nefes alır, sparkle() ile tepeden aşağı koşar
    int i = 0;
    for (const QPointF& c : kLamps) {
        const double on = m_sparkT > 0 ? (std::sin(m_t * 11 + c.y() * .05) > 0 ? 1 : .15) : .55 + .45 * std::sin(m_t * 1.5 + i * 2.1);
        const QColor col = kLights[i % 5];
        QRadialGradient g(c, 15);
        QColor halo = col;
        halo.setAlphaF(float(.6 * on));
        g.setColorAt(0, halo);
        halo.setAlphaF(0);
        g.setColorAt(1, halo);
        p.setBrush(g);
        p.drawEllipse(c, 15, 15);
        p.setBrush(col.darker(int(190 - 90 * on)));
        p.drawEllipse(c, 3.6, 3.6);
        p.setBrush(QColor(255, 255, 255, int(220 * on)));
        p.drawEllipse(c - QPointF(.9, 1), 1.4, 1.4);
        ++i;
    }

    // Tepedeki yıldız
    const QPointF top(0, -292);
    const double glow = .6 + .4 * std::sin(m_t * 2);
    QRadialGradient sg(top, 36);
    sg.setColorAt(0, QColor(255, 226, 120, int(150 * glow)));
    sg.setColorAt(1, QColor(255, 226, 120, 0));
    p.setBrush(sg);
    p.drawEllipse(top, 36, 36);
    QLinearGradient gold(0, top.y() - 18, 0, top.y() + 16);
    gold.setColorAt(0, QColor(0xFF, 0xF1, 0xA8));
    gold.setColorAt(1, QColor(0xF2, 0xA5, 0x1E));
    if (!m_sculpted)
        fillStroke(p, starPath(top, 18), gold, 2.6);

    p.setPen(Qt::NoPen);
    for (const Flake& f : m_flakes) {
        const double a = std::min({1.0, (f.y + kH - 10) / 30, -f.y / 26});
        p.setBrush(QColor(255, 255, 255, int(235 * std::max(0.0, a))));
        p.drawEllipse(QPointF(f.x + std::sin(m_t * .9 + f.ph) * 7, f.y), f.r, f.r);
    }
    for (const Spark& s : m_sparks) {
        QColor c = s.c;
        c.setAlphaF(float(1 - s.life / s.max));
        p.setBrush(c);
        p.drawEllipse(s.p, 2.8, 2.8);
    }
}
