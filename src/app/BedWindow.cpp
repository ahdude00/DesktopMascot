#include "BedWindow.h"
#include "Sculpt.h"
#include "Character.h"
#include "Dreams.h"
#include "Util.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

namespace {
// Pencere yatak birimlerinde duvar tarafında 195, ayak ucu tarafında 270 birim genişler (rüya bulutu
// ekranın ortasına doğru taşar); yukarıda 640 birim (bulut), aşağıda 20 birim.
constexpr double kWall = 195, kFoot = 270, kTop = 640, kBottom = 20;
// Rüya bulutunun ortası (yatak birimi) ve baştan buluta yükselen kabarcıklar
const QPointF kCloud(-40, -455);
const QPointF kTrail[] = {{8, -256}, {-6, -282}, {-20, -308}};
constexpr double kPi = 3.14159265358979323846;

const QColor kOutline(23, 34, 42);
const QColor kWood(0xC9, 0x8B, 0x5B), kWoodLo(0x9C, 0x65, 0x3D);
const QColor kBlanket(0x46, 0x6C, 0xD0), kBlanketLo(0x2B, 0x45, 0x93);
const QColor kStar(0xFF, 0xD8, 0x5C);

double smooth(double t) { return t * t * (3 - 2 * t); }

double easeOutBack(double t)
{
    const double c1 = 1.70158, c3 = c1 + 1, u = t - 1;
    return 1 + c3 * u * u * u + c1 * u * u;
}

QPainterPath roundRect(double x, double y, double w, double h, double r)
{
    QPainterPath p;
    p.addRoundedRect(QRectF(x, y, w, h), r, r);
    return p;
}

QLinearGradient vgrad(double y0, double y1, const QColor& a, const QColor& b)
{
    QLinearGradient g(0, y0, 0, y1);
    g.setColorAt(0, a);
    g.setColorAt(1, b);
    return g;
}

void fillStroke(QPainter& p, const QPainterPath& path, const QBrush& fill, double w = 3)
{
    p.fillPath(path, fill);
    QPen pen(kOutline, w);
    pen.setJoinStyle(Qt::RoundJoin);
    pen.setCapStyle(Qt::RoundCap);
    p.strokePath(path, pen);
}

QPainterPath starPath(QPointF c, double r)
{
    QPainterPath p;
    for (int i = 0; i < 10; ++i) {
        const double a = -kPi / 2 + i * kPi / 5, rr = i % 2 ? r * .45 : r;
        const QPointF q = c + QPointF(std::cos(a) * rr, std::sin(a) * rr);
        i ? p.lineTo(q) : p.moveTo(q);
    }
    p.closeSubpath();
    return p;
}
} // namespace

BedWindow::BedWindow(const Robot* robot)
    : m_robot(robot)
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool | Qt::NoDropShadowWindowHint
                   | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_NoSystemBackground);
    setWindowTitle(QStringLiteral("Gardi yatağı"));
    setMouseTracking(true);
}

void BedWindow::open(QPointF floor, int head, double S, Place place)
{
    m_place = place;
    m_floor = floor;
    m_head = head < 0 ? -1 : 1;
    m_S = S;
    setFixedSize(int(std::ceil((kWall + kFoot) * S)), int(std::ceil((kTop + kBottom) * S)));
    move(int(std::lround(floor.x() - originX() * S)), int(std::lround(floor.y() - kTop * S)));
    if (!isVisible()) {
        m_bedK = m_lie = m_blanket = 0;
        m_lyingT = m_robotIn = false;
        m_zs.clear();
        m_dreamOn = false;
        m_cloudK = 0;
        m_dreamWait = rnd(5, 9);
        show();
    }
    m_open = true;
}

void BedWindow::fold()
{
    m_open = false;
    m_lyingT = false;
    m_robotIn = false;
}

void BedWindow::setLying(bool on)
{
    m_lyingT = on;
}

QPointF BedWindow::standPoint() const
{
    return m_floor + QPointF(0, den() ? 0 : -78 * m_S);
}

QPointF BedWindow::aloft() const { return den() ? QPointF(-64, 132) : QPointF(); }

double BedWindow::originX() const
{
    return m_head > 0 ? kFoot : kWall;
}

QPointF BedWindow::toWidget(QPointF b) const
{
    return {(originX() + m_head * b.x()) * m_S, (kTop + b.y()) * m_S};
}

QPointF BedWindow::toBed(QPointF w) const
{
    return {(w.x() / m_S - originX()) * m_head, w.y() / m_S - kTop};
}

void BedWindow::tick(double dt)
{
    if (!isVisible())
        return;
    m_time += dt;
    m_pet.tick(dt);
    m_bedK = m_open ? std::min(1.0, m_bedK + dt / .45) : std::max(0.0, m_bedK - dt / .3);
    if (!m_open && m_bedK <= 0) {
        hide();
        return;
    }
    // Yatarken önce uzanır sonra yorganı çeker; kalkarken önce yorganı atar sonra doğrulur.
    if (m_lyingT) {
        m_lie = std::min(1.0, m_lie + dt / .55);
        if (m_lie >= 1)
            m_blanket = std::min(1.0, m_blanket + dt / .7);
    } else {
        m_blanket = std::max(0.0, m_blanket - dt / .3);
        if (m_blanket <= 0)
            m_lie = std::max(0.0, m_lie - dt / .45);
    }

    // Derin uykudayken ara ara rüya görür; uyanınca bulut söner.
    const bool canDream = m_robotIn && m_lie >= 1 && m_blanket > .9 && m_robot->mood() == Mood::Asleep;
    if (m_dreamOn) {
        m_dreamT += dt;
        if (!canDream || m_dreamT >= Dreams::kLength) {
            m_dreamOn = false;
            m_dreamWait = rnd(10, 20);
        }
    } else if (canDream) {
        m_dreamWait -= dt;
        if (m_dreamWait <= 0)
            startDream();
    } else {
        m_dreamWait = std::max(m_dreamWait, 4.0);
    }
    m_cloudK = m_dreamOn ? std::min(1.0, m_cloudK + dt / .5) : std::max(0.0, m_cloudK - dt / (canDream ? .5 : .25));
    if (m_cloudK > 0)
        m_dreamBot.update(dt);

    m_zT -= dt;
    if (m_robotIn && m_lie >= 1 && m_blanket > .6 && m_robot->mood() == Mood::Asleep && m_cloudK <= 0 && m_zT <= 0) {
        m_zT = 1.2;
        m_zs.push_back({30, -215, 0, 2.6, rnd(28, 36)});
    }
    for (Z& z : m_zs) {
        z.life += dt;
        z.x -= 16 * dt;
        z.y -= 42 * dt;
    }
    m_zs.erase(std::remove_if(m_zs.begin(), m_zs.end(), [](const Z& z) { return z.life >= z.max; }), m_zs.end());
    update();
}

void BedWindow::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(), Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setRenderHint(QPainter::Antialiasing);

    const double k = m_open ? easeOutBack(m_bedK) : smooth(m_bedK);
    if (k <= .001)
        return;
    if (den())
        paintDen(p, k);
    else
        paintBed(p, k);

    if (m_cloudK > 0 && m_dream >= 0)
        paintDream(p);

    // Zzz'ler yansıtılmadan, dünya koordinatında çizilir ki harfler ters dönmesin
    for (const Z& z : m_zs) {
        const double t = z.life / z.max;
        const double a = t < .2 ? t / .2 : 1 - (t - .2) / .8;
        QFont f = font();
        f.setBold(true);
        f.setPixelSize(std::max(1, int(z.size * (.7 + t * .7) * m_S)));
        QPainterPath path;
        path.addText(toWidget(QPointF(z.x, z.y) + aloft()), f, QStringLiteral("z"));
        p.setOpacity(a);
        QPen pen(kOutline, 3.5);
        pen.setJoinStyle(Qt::RoundJoin);
        p.strokePath(path, pen);
        p.fillPath(path, Qt::white);
        p.setOpacity(1);
    }
}

void BedWindow::startDream()
{
    if (m_bag.empty()) {
        for (int i = 0; i < Dreams::count(); ++i)
            m_bag.push_back(i);
        for (int i = int(m_bag.size()) - 1; i > 0; --i)
            std::swap(m_bag[i], m_bag[int(rnd01() * (i + 1)) % (i + 1)]);
        if (m_bag.size() > 1 && m_bag.back() == m_dream)
            std::swap(m_bag.front(), m_bag.back()); // döngü başında son rüya tekrar gelmesin
    }
    m_dream = m_bag.back();
    m_bag.pop_back();
    m_dreamT = 0;
    m_dreamOn = true;
    m_dreamBot.setCharacter(m_robot->character());
    m_dreamBot.setMood(Dreams::mood(m_dream), true);
}

// Baştan yükselen kabarcıklar ve içinde rüya sahnesi oynayan bulut. Yazılar ters dönmesin diye
// yatağın yansıtılmış koordinatları değil, pencere koordinatları kullanılır.
// Ağacın dibi: kıvrılmış uyuyan hayvan; yılbaşı ağacı yoksa arkasında kendi çamı
void BedWindow::paintDen(QPainter& p, double k) const
{
    p.save();
    p.translate(originX() * m_S, kTop * m_S);
    p.scale(m_S, m_S);
    if (m_place == Place::OwnPine) {
        p.save();
        p.translate(m_head * 34, 0);
        p.scale(.92 * k, .92 * k);
        Sculpt::sculptLater(p, Sculpt::Part::Pine);
        p.restore();
    }
    if (m_robotIn) {
        p.setPen(Qt::NoPen);
        QRadialGradient g(QPointF(0, 0), 118);
        g.setColorAt(0, QColor(10, 18, 34, 96));
        g.setColorAt(1, QColor(10, 18, 34, 0));
        p.save();
        p.scale(1, .10);
        p.setBrush(g);
        p.drawEllipse(QPointF(0, 0), 118, 118);
        p.restore();
        if (m_robot->character().animal()) {
            m_robot->paint(p, QPointF(0, 0), 1.0);
        } else { // uykudayken karakter değişti: Gardi de bir gece ağacın altında uzanır
            const double e = smooth(m_lie);
            p.translate(QPointF(m_head * -96, -46) * e);
            p.rotate(m_head * 90 * e);
            m_robot->paint(p, QPointF(0, 0), 1.0);
        }
    }
    p.restore();
}

void BedWindow::paintBed(QPainter& p, double k) const
{
    p.save();
    p.translate(originX() * m_S, kTop * m_S);
    p.scale(m_S * k * m_head, m_S * k);

    // Gölge ve ayaklar
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(15, 25, 35, 50));
    p.drawEllipse(QPointF(0, 0), 178, 8);
    for (double x : {-150.0, 136.0})
        fillStroke(p, roundRect(x, -24, 14, 24, 4), kWoodLo, 2.5);

    // Ayak ucu ve baş tahtası (tepesinde küçük bir ay)
    fillStroke(p, roundRect(-170, -104, 22, 104, 9), vgrad(-104, 0, kWood, kWoodLo));
    fillStroke(p, roundRect(146, -158, 26, 158, 10), vgrad(-158, 0, kWood, kWoodLo));
    {
        QPainterPath moon;
        moon.addEllipse(QPointF(159, -176), 15, 15);
        QPainterPath bite;
        bite.addEllipse(QPointF(166, -181), 12, 12);
        fillStroke(p, moon.subtracted(bite), kStar, 2.5);
    }

    // Karyola kenarı, şilte, yastık
    fillStroke(p, roundRect(-160, -50, 316, 30, 8), vgrad(-50, -20, kWood, kWoodLo));
    fillStroke(p, roundRect(-152, -82, 300, 38, 15), vgrad(-82, -44, Qt::white, QColor(0xDF, 0xE6, 0xEE)));
    fillStroke(p, roundRect(-34, -132, 168, 58, 26), vgrad(-132, -74, Qt::white, QColor(0xD8, 0xE2, 0xF0)));
    {
        QPainterPath crease;
        crease.moveTo(104, -122);
        crease.quadTo(118, -104, 106, -84);
        QPen pen(QColor(37, 48, 58, 60), 2.5);
        pen.setCapStyle(Qt::RoundCap);
        p.strokePath(crease, pen);
    }

    // Gardi: ayakta (şiltenin üstünde) duruştan sırt üstü yatışa döner
    const bool animal = m_robot->character().animal();
    if (m_robotIn && animal) { // kıvrılıp yatar; dönüşünü iskeleti yapar
        p.save();
        p.translate(-34 * smooth(m_lie), -78);
        p.scale(m_head * .8, .8);
        m_robot->paint(p, QPointF(0, 0), 1.0);
        p.restore();
    } else if (m_robotIn) {
        const double e = smooth(m_lie);
        const QPointF feet = QPointF(0, -78) * (1 - e) + QPointF(-140, -142) * e;
        p.save();
        p.translate(feet);
        p.rotate(90 * e);
        m_robot->paint(p, QPointF(0, 0), 1.0);
        p.restore();
    }

    // Yorgan: ayak ucunda rulo hâlinden boynuna kadar açılır
    {
        const double e = smooth(m_blanket);
        const double x0 = -150 + (-160 + 150) * e, y0 = -104 + ((animal ? -164 : -198) + 104) * e;
        const double x1 = -92 + (-28 + 92) * e, y1 = -76 + (-40 + 76) * e;
        const QPainterPath blanket = roundRect(x0, y0, x1 - x0, y1 - y0, 12 + 22 * e);
        p.fillPath(blanket, vgrad(y0, y1, kBlanket, kBlanketLo));
        p.save();
        p.setClipPath(blanket);
        p.fillRect(QRectF(x1 - 16, y0 - 2, 18, y1 - y0 + 4), QColor(0xEE, 0xF3, 0xFB)); // çarşafın kıvrımı
        const QPointF stars[] = {{.18, .22}, {.5, .14}, {.32, .55}, {.7, .45}, {.12, .8}, {.55, .82}};
        for (const QPointF& s : stars) {
            const QPointF c(x0 + s.x() * (x1 - x0 - 16), y0 + s.y() * (y1 - y0));
            p.fillPath(starPath(c, 6 + 2 * e), kStar);
        }
        p.restore();
        QPen pen(kOutline, 3);
        pen.setJoinStyle(Qt::RoundJoin);
        p.strokePath(blanket, pen);
    }
    p.restore();
}

void BedWindow::paintDream(QPainter& p)
{
    static const QPainterPath cloud = [] {
        QPainterPath c = roundRect(-170, -100, 340, 200, 90);
        const double puffs[][3] = {{-110, -92, 42}, {-40, -112, 50}, {40, -110, 48}, {115, -88, 40}, {-178, -5, 40},
                                   {178, 0, 40},    {-100, 92, 36},  {-20, 104, 40}, {70, 98, 38},   {140, 80, 30}};
        for (const auto& q : puffs) {
            QPainterPath b;
            b.addEllipse(QPointF(q[0], q[1]), q[2], q[2]);
            c = c.united(b);
        }
        return c;
    }();
    const QBrush cloudFill = vgrad(-150, 150, Qt::white, QColor(0xE6, 0xEF, 0xF8));

    for (int i = 0; i < 3; ++i) {
        const double k = std::clamp((m_cloudK - i * .2) / .3, 0.0, 1.0);
        if (k <= 0)
            continue;
        const QPointF c = toWidget(kTrail[i] + aloft());
        const double r = (7 + i * 4) * m_S * k;
        QPainterPath b;
        b.addEllipse(c, r, r);
        fillStroke(p, b, Qt::white, 2);
    }

    const double k = m_dreamOn ? easeOutBack(std::clamp((m_cloudK - .3) / .7, 0.0, 1.0)) : smooth(m_cloudK);
    if (k <= .001)
        return;
    p.save();
    p.translate(toWidget(kCloud + aloft() * .8));
    p.scale(m_S * k, m_S * k);
    p.fillPath(cloud, cloudFill);
    p.save();
    p.setClipPath(roundRect(-166, -96, 332, 140, 70));
    Dreams::paint(p, m_dream, m_dreamT, m_dreamBot);
    p.restore();
    QPen pen(kOutline, 3);
    pen.setJoinStyle(Qt::RoundJoin);
    p.strokePath(cloud, pen);
    QFont f = font();
    f.setPixelSize(21);
    f.setBold(true);
    p.setFont(f);
    p.setPen(kOutline);
    p.drawText(QRectF(-170, 46, 340, 40), Qt::AlignCenter, Dreams::caption(m_dream));
    p.restore();
}

// Yatarken kafası yastığın üstünde, yaklaşık x -56..96, y -216..-68 aralığındadır.
void BedWindow::mouseMoveEvent(QMouseEvent* e)
{
    const QPointF b = toBed(e->position());
    const bool onHead = den() ? std::abs(b.x()) < 130 && b.y() > -112 : b.x() > -60 && b.x() < 100 && b.y() > -220 && b.y() < -64;
    if (e->buttons() == Qt::NoButton && m_robotIn && m_lie >= 1 && onHead) {
        if (m_pet.move(e->globalPosition(), m_S))
            emit petted();
    } else {
        m_pet.leave();
    }
}

void BedWindow::leaveEvent(QEvent*)
{
    m_pet.leave();
}

void BedWindow::mousePressEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton)
        emit poked();
    else if (e->button() == Qt::RightButton)
        emit menuRequested(e->globalPosition().toPoint());
}
