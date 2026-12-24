#include "Robot.h"
#include "Util.h"

#include <QFont>
#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QTransform>
#include <cmath>

namespace {

constexpr double kPi = 3.14159265358979323846;

const QColor kShell(0xF6, 0xF8, 0xFA);
const QColor kShellLo(0xD5, 0xDE, 0xE5);
const QColor kOutline(0x25, 0x30, 0x3A);
const QColor kJoint(0x3B, 0x47, 0x52);
const QColor kScreenHi(0x1A, 0x25, 0x40);
const QColor kScreenLo(0x0A, 0x10, 0x1C);
const QColor kAccent(0xFF, 0xB0, 0x2E);
const QColor kAccentLo(0xE5, 0x8A, 0x00);
const RGB kBlush{255, 134, 174};
const RGB kAcc{255, 176, 46};
const RGB kLedOff{62, 98, 110};

QPainterPath roundRect(double x, double y, double w, double h, double r)
{
    r = std::max(0.0, std::min({r, w / 2, h / 2}));
    QPainterPath p;
    p.addRoundedRect(QRectF(x, y, w, h), r, r);
    return p;
}

QPainterPath heartPath(double cx, double cy, double s)
{
    QPainterPath p;
    p.moveTo(cx, cy + s * .9);
    p.cubicTo(cx - s * 1.6, cy - s * .1, cx - s * .9, cy - s * 1.3, cx, cy - s * .45);
    p.cubicTo(cx + s * .9, cy - s * 1.3, cx + s * 1.6, cy - s * .1, cx, cy + s * .9);
    p.closeSubpath();
    return p;
}

QPen roundPen(const QColor& c, double w)
{
    return QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
}

void fillStroke(QPainter& p, const QPainterPath& path, const QBrush& fill, double w = 3)
{
    p.fillPath(path, fill);
    p.strokePath(path, roundPen(kOutline, w));
}

QLinearGradient vgrad(double y0, double y1, const QColor& a, const QColor& b)
{
    QLinearGradient g(0, y0, 0, y1);
    g.setColorAt(0, a);
    g.setColorAt(1, b);
    return g;
}

// Ekran ışığı: Canvas'taki shadowBlur yerine şeklin etrafına geniş, saydam kalemlerle hale çizilir.
const double kHaloW[3] = {9, 6, 3};
const double kHaloA[3] = {.07, .10, .16};

void glowFill(QPainter& p, const QPainterPath& path, const RGB& col, double alpha)
{
    for (int i = 0; i < 3; ++i)
        p.strokePath(path, roundPen(col.toColor(kHaloA[i] * alpha), kHaloW[i]));
    p.fillPath(path, col.toColor(alpha));
}

void glowStroke(QPainter& p, const QPainterPath& path, const RGB& col, double w, double alpha)
{
    for (int i = 0; i < 3; ++i)
        p.strokePath(path, roundPen(col.toColor(kHaloA[i] * alpha), w + kHaloW[i] - 1));
    p.strokePath(path, roundPen(col.toColor(alpha), w));
}

void radialGlow(QPainter& p, QPointF c, double r, const RGB& col, double alpha)
{
    if (alpha <= .01)
        return;
    QRadialGradient g(c, r);
    g.setColorAt(0, col.toColor(alpha));
    g.setColorAt(1, col.toColor(0));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawEllipse(c, r, r);
}

QPainterPath textPath(const QString& text, double pixelSize, double x, double y, bool centered)
{
    QFont font(QStringLiteral("Segoe UI"));
    font.setWeight(QFont::Black);
    font.setPixelSize(std::max(1, int(std::lround(pixelSize))));
    if (centered)
        x -= QFontMetricsF(font).horizontalAdvance(text) / 2;
    QPainterPath path;
    path.addText(x, y, font, text);
    return path;
}

void ap(double& a, double b, double k) { a += (b - a) * k; }
void ap(RGB& a, const RGB& b, double k) { ap(a.r, b.r, k); ap(a.g, b.g, k); ap(a.b, b.b, k); }
void ap(EyeParams& a, const EyeParams& b, double k)
{
    ap(a.lidT, b.lidT, k); ap(a.lidB, b.lidB, k); ap(a.curve, b.curve, k);
    ap(a.slant, b.slant, k); ap(a.s, b.s, k); ap(a.sy, b.sy, k);
}

} // namespace

QColor RGB::toColor(double alpha) const
{
    QColor c(int(clampd(r, 0, 255)), int(clampd(g, 0, 255)), int(clampd(b, 0, 255)));
    c.setAlphaF(float(clampd(alpha, 0, 1)));
    return c;
}

RGB mix(const RGB& a, const RGB& b, double k)
{
    return {a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k};
}

void approach(FaceParams& p, const FaceParams& t, double k)
{
    ap(p.eyeW, t.eyeW, k); ap(p.eyeH, t.eyeH, k); ap(p.eyeR, t.eyeR, k);
    ap(p.L, t.L, k); ap(p.R, t.R, k);
    ap(p.mouthCurve, t.mouthCurve, k); ap(p.mouthOpen, t.mouthOpen, k);
    ap(p.mouthW, t.mouthW, k); ap(p.mouthA, t.mouthA, k);
    ap(p.blush, t.blush, k); ap(p.tilt, t.tilt, k); ap(p.armL, t.armL, k); ap(p.armR, t.armR, k);
    ap(p.eyeCol, t.eyeCol, k); ap(p.tint, t.tint, k); ap(p.tintCol, t.tintCol, k);
    ap(p.dim, t.dim, k); ap(p.lookX, t.lookX, k); ap(p.lookY, t.lookY, k); ap(p.lookLock, t.lookLock, k);
    ap(p.bob, t.bob, k); ap(p.breath, t.breath, k); ap(p.jiggle, t.jiggle, k);
    ap(p.wobble, t.wobble, k); ap(p.glyphA, t.glyphA, k);
}

Robot::Robot(Mood mood)
    : m_time(rnd(0, 10)), m_nextBlink(rnd(1, 4))
{
    m_mood = Mood::Count; // setMood'un erken dönmemesi için
    setMood(mood, true);
}

void Robot::setMood(Mood mood, bool instant)
{
    if (m_mood == mood)
        return;
    m_mood = mood;
    const MoodDef& d = moodDef(mood);
    m_target = d.p;
    if (!d.glyph.isNull())
        m_glyph = d.glyph;
    if (instant) {
        m_shapeL = m_shapeR = d.shape;
        m_p = m_target;
        m_pendShape.reset();
    } else if (d.shape != m_shapeL) {
        // Göz şekli göz kırpmanın tam kapalı anında değişir, böylece atlama görünmez.
        m_pendShape = d.shape;
        m_blinkPh = 0;
    } else {
        m_pendShape.reset();
    }
}

void Robot::aim(QPointF target, QPointF head, bool active, double dt)
{
    if (active) {
        m_lookIn = {clampd((target.x() - head.x()) / 260, -1, 1), clampd((target.y() - head.y()) / 220, -1, 1)};
        m_sacT = rnd(.4, 1.2);
        return;
    }
    // İmleç durunca kendi kendine etrafa bakar.
    m_sacT -= dt;
    if (m_sacT <= 0) {
        m_sacT = rnd(.8, 2.4);
        const bool center = rnd01() < .35;
        m_lookIn = center ? QPointF() : QPointF(rnd(-1, 1), rnd(-.5, .6));
    }
}

void Robot::spawn(Emit type)
{
    switch (type) {
    case Emit::Z:
        m_parts.push_back({type, 56, -200, 16, -28, 0, 2.4, rnd(15, 21), 0});
        break;
    case Emit::Heart:
        m_parts.push_back({type, rnd(-34, 34), -214, rnd(-14, 14), -50, 0, 1.8, 0, 0});
        break;
    case Emit::Tear:
        m_parts.push_back({type, 0, 0, 0, 0, 0, 1.5, 0, rnd01() < .5 ? -1 : 1});
        break;
    case Emit::None:
        break;
    }
}

void Robot::update(double dt)
{
    m_time += dt;
    const MoodDef& d = moodDef(m_mood);
    if (m_mood == Mood::Sleepy)
        m_target.mouthOpen = std::sin(m_time * .8) > .9 ? .75 : .15; // ara ara esner

    FaceParams target = m_target;
    if (pet > .01) {
        // Okşanırken keyiften gözler kısılır (kalp gözlerde kısılmaz), yanaklar kızarır.
        if (m_shapeL == EyeShape::Rect) {
            target.L.lidB = target.R.lidB = std::max(target.L.lidB, .5 * pet);
            target.L.curve = target.R.curve = std::max(target.L.curve, pet);
        }
        target.blush = std::max(target.blush, .9 * pet);
        target.mouthCurve = std::max(target.mouthCurve, pet);
    }
    if (deskGaze > .01) {
        target.lookX += (std::sin(m_time * 1.1) * .25 - target.lookX) * deskGaze; // satır satır okur
        target.lookY += (.85 - target.lookY) * deskGaze;
        target.lookLock = std::max(target.lookLock, .9 * deskGaze);
    }
    approach(m_p, target, 1 - std::exp(-dt * 9));

    if (!d.noBlink) {
        m_nextBlink -= dt;
        if (m_nextBlink <= 0) {
            if (m_blinkPh < 0)
                m_blinkPh = 0;
            m_nextBlink = rnd(2, 6);
            m_dbl = rnd01() < .18;
        }
    }
    if (m_blinkPh >= 0) {
        m_blinkPh += dt / .17;
        if (m_blinkPh >= .4 && m_pendShape) {
            m_shapeL = m_shapeR = *m_pendShape;
            m_pendShape.reset();
        }
        if (m_blinkPh >= 1) {
            m_blinkPh = -1;
            if (m_dbl) {
                m_dbl = false;
                m_blinkPh = 0;
            }
        }
    }

    const double lk = m_p.lookLock;
    const QPointF want(m_lookIn.x() * (1 - lk) + m_p.lookX * lk, m_lookIn.y() * (1 - lk) + m_p.lookY * lk);
    m_look += (want - m_look) * (1 - std::exp(-dt * 14));

    // Anten: sönümlü yay, gövdenin yatay ivmesiyle sallanır.
    const double axc = clampd(ax, -30000, 30000);
    ax = 0;
    m_antV += (-120 * m_antA - 9 * m_antV - axc * .0009) * dt;
    m_antA = clampd(m_antA + m_antV * dt, -1.1, 1.1);

    // Ezilme-uzama yayı
    m_sqV += (-260 * m_sq - 16 * m_sqV) * dt;
    m_sq = clampd(m_sq + m_sqV * dt, -.3, .4);

    if (m_waveT > 0)
        m_waveT -= dt;
    m_ledOn += (ledTarget - m_ledOn) * (1 - std::exp(-dt * 6));

    if (d.emitter != Emit::None) {
        m_emitT -= dt;
        if (m_emitT <= 0) {
            spawn(d.emitter);
            m_emitT = d.emitter == Emit::Heart ? .45 : d.emitter == Emit::Z ? 1.1 : 1.6;
        }
    }
    for (Particle& q : m_parts) {
        q.life += dt;
        q.x += q.vx * dt;
        q.y += q.vy * dt;
    }
    m_parts.erase(std::remove_if(m_parts.begin(), m_parts.end(), [](const Particle& q) { return q.life >= q.max; }),
                  m_parts.end());
}

double Robot::blinkAmount() const
{
    const double b = m_blinkPh;
    return b < 0 ? 0 : b < .4 ? b / .4 : 1 - (b - .4) / .6;
}

void Robot::paint(QPainter& p, QPointF feet, double S) const
{
    const FaceParams& f = m_p;
    const double t = m_time;
    const double br = std::sin(t * f.breath);
    const double sq = m_sq + stretch;
    const double sx = 1 + sq * .7, sy = (1 - sq) * (1 + br * .012 * f.bob);

    double jx = 0, jy = 0;
    if (f.jiggle > .02) {
        if (m_mood == Mood::Angry)
            jx = std::sin(t * 55) * 1.8 * f.jiggle;
        else
            jy = -std::abs(std::sin(t * 15)) * 5 * f.jiggle;
    }

    p.save();
    p.translate(feet);
    p.scale(S, S);
    p.translate(jx, jy);
    p.rotate(lean);
    p.scale(sx, sy);

    const double w = walking, ph = walkPh;
    paintFeet(p, std::max(0.0, std::sin(ph)) * 7 * w, std::max(0.0, -std::sin(ph)) * 7 * w);
    p.translate(0, -std::abs(std::sin(ph)) * 3 * w);

    double aL, aR;
    armAngles(aL, aR);
    const double headY = -84 + std::sin(t * f.breath - .8) * 1.3 * f.bob;
    const double headRot = f.tilt + m_look.x() * 3 + std::sin(t * 4.2) * 13 * f.wobble + std::sin(t * 3.1) * 7 * pet;
    double lenL = 30, lenR = 30;
    if (earCup > .001) {
        // Kollar kulak modüllerinin dışına uzanır: omuzdan kulağa açı ve uzunluk
        const QTransform head = QTransform().translate(0, headY).rotate(headRot);
        for (int s : {-1, 1}) {
            const QPointF v = head.map(QPointF(s * 90, -44)) - QPointF(s * 38, -66); // avucun alt ucu
            const double a = std::atan2(s * v.x(), v.y()) * 180 / kPi, len = std::hypot(v.x(), v.y()) - 6;
            double& ang = s < 0 ? aL : aR;
            double& l = s < 0 ? lenL : lenR;
            ang += (a - ang) * earCup;
            l += (len - l) * earCup;
        }
    }
    const bool armsFront = earCup > .5; // eller kulaktayken kollar kafanın önünden geçer
    const bool atDesk = desk > .5 && !armsFront; // yazarken kollar gövdenin önünde, ekranın arkasında
    if (!armsFront && !atDesk) {
        paintArm(p, -1, aL, lenL);
        paintArm(p, 1, aR, lenR);
    }
    paintBody(p);
    p.fillPath(roundRect(-15, -92, 30, 16, 6), kJoint); // boyun
    if (atDesk) {
        paintArm(p, -1, aL, lenL);
        paintArm(p, 1, aR, lenR);
    }
    if (desk > .01)
        paintDesk(p);

    p.save();
    p.translate(0, headY);
    p.rotate(headRot);
    paintHead(p);
    if (hat > .01)
        paintHat(p);
    p.restore();
    if (armsFront) {
        paintArm(p, -1, aL, lenL);
        paintArm(p, 1, aR, lenR);
        // Avuçlar kulak modüllerinin dış kenarını sarar, önü açık: sesi toplar gibi
        p.save();
        p.translate(0, headY);
        p.rotate(headRot);
        p.setOpacity(std::min(1.0, (earCup - .5) * 3));
        for (int s : {-1, 1}) {
            QPainterPath palm;
            palm.moveTo(s * 70, -92);
            palm.quadTo(s * 108, -64, s * 78, -30);
            palm.quadTo(s * 92, -62, s * 70, -92);
            palm.closeSubpath();
            p.fillPath(palm, vgrad(-92, -30, kAccent, kAccentLo));
            p.strokePath(palm, roundPen(kOutline, 2.8));
            p.setPen(roundPen(QColor(37, 48, 58, 110), 2));
            for (double y : {-72.0, -60.0, -48.0})
                p.drawLine(QPointF(s * 92, y), QPointF(s * 99, y + 2)); // avucun dışında ses dalgaları
        }
        p.restore();
    }

    if (held != Held::None) {
        const double a = aR * kPi / 180;
        paintHeld(p, QPointF(38 + 30 * std::sin(a), -66 + 30 * std::cos(a)));
    }
    if (fx)
        paintFx(p);
    p.restore();
}

// Ayaklarının önünde alçak bir masa; dizüstünün arkası sana, ekranı Gardi'ye dönük
void Robot::paintDesk(QPainter& p) const
{
    const double k = clampd(desk, 0, 1), c1 = 1.70158, u = k - 1;
    const double pop = 1 + (c1 + 1) * u * u * u + c1 * u * u; // easeOutBack
    p.save();
    p.scale(pop, pop);
    p.setOpacity(std::min(1.0, k * 2));
    for (int s : {-1, 1})
        fillStroke(p, roundRect(s * 40 - 4, -14, 8, 14, 3), QColor(0x9C, 0x65, 0x3D), 2.5);
    fillStroke(p, roundRect(-52, -20, 104, 9, 4), vgrad(-20, -11, QColor(0xD9, 0xA0, 0x6E), QColor(0xC9, 0x8B, 0x5B)), 2.8);
    // Ekranın ışığı gövdeye vurur
    radialGlow(p, QPointF(0, -50), 34, RGB{95, 243, 231}, .22 + .05 * std::sin(m_time * 5));
    fillStroke(p, roundRect(-31, -51, 62, 32, 5), vgrad(-51, -19, QColor(0x6B, 0x7A, 0x8A), QColor(0x46, 0x52, 0x60)), 2.8);
    const double on = .65 + .35 * std::sin(m_time * 2.2);
    p.fillPath(heartPath(0, -35, 5.5), RGB{95, 243, 231}.toColor(on));
    p.restore();
}

// Kafanın koordinatlarında: kenarı kafanın tepesine oturan, ucu rüzgârda sallanan mor cadı şapkası
void Robot::paintHat(QPainter& p) const
{
    const double k = clampd(hat, 0, 1), c1 = 1.70158, u = k - 1;
    const double pop = 1 + (c1 + 1) * u * u * u + c1 * u * u; // easeOutBack
    const double flop = std::sin(m_time * 6.5) * 6;            // uç sallanır
    p.save();
    p.translate(0, -110);
    p.scale(pop, pop);
    p.setOpacity(std::min(1.0, k * 2));
    const QColor hatCol(0x6B, 0x3F, 0xB5), hatLo(0x4A, 0x2A, 0x86), band(0x2E, 0x1C, 0x55);
    QPainterPath cone;
    cone.moveTo(-50, -2);
    cone.quadTo(-34, -60, -4, -92);
    cone.quadTo(14 + flop * .4, -112, 46 + flop, -116 + std::abs(flop) * .5); // bükük uç
    cone.quadTo(22 + flop * .4, -96, 20, -70);
    cone.quadTo(28, -30, 50, -2);
    cone.closeSubpath();
    fillStroke(p, cone, vgrad(-116, 0, hatCol, hatLo), 3);
    p.save();
    p.setClipPath(cone);
    p.fillRect(QRectF(-60, -26, 120, 14), band);
    p.restore();
    // Tokası ve yıldızı
    fillStroke(p, roundRect(-9, -27, 18, 16, 3), QColor(0xFF, 0xC8, 0x2E), 2.2);
    QPainterPath star;
    for (int i = 0; i < 10; ++i) {
        const double a = -kPi / 2 + i * kPi / 5, rr = i % 2 ? 3.6 : 8;
        const QPointF q(-8 + std::cos(a) * rr, -56 + std::sin(a) * rr);
        i ? star.lineTo(q) : star.moveTo(q);
    }
    star.closeSubpath();
    p.fillPath(star, QColor(0xFF, 0xE0, 0x6A));
    // Kenar
    QPainterPath brim;
    brim.addEllipse(QPointF(0, 0), 86, 13);
    fillStroke(p, brim, vgrad(-13, 13, hatCol, hatLo), 3);
    p.restore();
}

void Robot::paintHeld(QPainter& p, QPointF hand) const
{
    p.save();
    p.translate(hand);
    if (held == Held::Cocktail) {
        // Uzun pipetli, şemsiyeli, limonlu tropikal kokteyl; el bardağın gövdesini tutar
        QPainterPath glass;
        glass.moveTo(-15, -34);
        glass.lineTo(15, -34);
        glass.quadTo(13, -6, 3, -2);
        glass.lineTo(3, 10);
        glass.lineTo(10, 14);
        glass.lineTo(-10, 14);
        glass.lineTo(-3, 10);
        glass.lineTo(-3, -2);
        glass.quadTo(-13, -6, -15, -34);
        QPainterPath drink;
        drink.moveTo(-13.5, -26);
        drink.lineTo(13.5, -26);
        drink.quadTo(12, -7, 0, -4);
        drink.quadTo(-12, -7, -13.5, -26);
        p.setPen(roundPen(QColor(0xE8, 0x3E, 0x6C), 3));
        p.drawLine(QPointF(4, -20), QPointF(14, -62)); // pipet
        p.drawLine(QPointF(14, -62), QPointF(22, -66));
        p.fillPath(drink, vgrad(-26, -4, QColor(0xFF, 0xB3, 0x3B), QColor(0xFF, 0x5E, 0x5E)));
        p.fillPath(glass, QColor(255, 255, 255, 70));
        p.strokePath(glass, roundPen(kOutline, 2.5));
        QPainterPath lemon;
        lemon.addEllipse(QPointF(-14, -34), 8, 8);
        fillStroke(p, lemon, QColor(0xFF, 0xE0, 0x4A), 2);
        p.setPen(roundPen(QColor(0xE0, 0xB0, 0x10), 1.4));
        for (int i = 0; i < 3; ++i) {
            const double a = i * kPi / 3;
            p.drawLine(QPointF(-14 - 6 * std::cos(a), -34 - 6 * std::sin(a)), QPointF(-14 + 6 * std::cos(a), -34 + 6 * std::sin(a)));
        }
        p.setPen(roundPen(kOutline, 2));
        p.drawLine(QPointF(-4, -30), QPointF(-9, -56)); // kâğıt şemsiye
        QPainterPath umb;
        umb.moveTo(-24, -52);
        umb.quadTo(-12, -72, 6, -60);
        umb.closeSubpath();
        fillStroke(p, umb, QColor(0x4F, 0xC3, 0xF7), 2);
    } else if (held == Held::Flowers && !bouquet.empty()) {
        // Kâğıt külaha sarılmış buket: saplar elde toplanır, çiçekler yelpaze gibi açılır
        const int n = int(bouquet.size());
        for (int i = 0; i < n; ++i) {
            const double u = n == 1 ? 0 : (i / double(n - 1) - .5);
            const QPointF head(u * 34, -44 - (1 - std::abs(u) * 2) * 10 + (i % 2) * 6);
            p.setPen(roundPen(QColor(0x4E, 0x9A, 0x3E), 2.5));
            p.drawLine(QPointF(0, 4), head);
            p.setPen(roundPen(kOutline, 1.6));
            p.setBrush(bouquet[size_t(i)]);
            for (int k = 0; k < 5; ++k) {
                const double a = k * 2 * kPi / 5 + i;
                p.drawEllipse(head + QPointF(std::cos(a) * 5.5, std::sin(a) * 5.5), 5, 5);
            }
            p.setBrush(QColor(0xFF, 0xD5, 0x4F));
            p.drawEllipse(head, 3.6, 3.6);
        }
        QPainterPath cone;
        cone.moveTo(-20, -24);
        cone.lineTo(20, -24);
        cone.lineTo(2, 16);
        cone.lineTo(-2, 16);
        cone.closeSubpath();
        fillStroke(p, cone, vgrad(-24, 16, QColor(0xF3, 0xD9, 0xB1), QColor(0xD9, 0xB2, 0x80)), 2.4);
        p.setPen(roundPen(QColor(0xE8, 0x3E, 0x6C), 3));
        p.drawLine(QPointF(-6, -2), QPointF(6, -2));
    }
    p.restore();
}

void Robot::armAngles(double& aL, double& aR) const
{
    const FaceParams& f = m_p;
    const double swing = std::sin(walkPh) * 14 * walking, up = air * 38;
    aL = f.armL + up + swing;
    aR = f.armR + up - swing;
    if (desk > 0) {
        // Eller klavyede: kısa yazma patlamaları, aralarda düşünme
        const double burst = std::sin(m_time * .9) + std::sin(m_time * 2.3) * .6 > -.35 ? 1 : 0;
        aL += (-38 + std::sin(m_time * 17) * 5 * burst - aL) * desk;
        aR += (-38 + std::sin(m_time * 14 + 1) * 5 * burst - aR) * desk;
    }
    if (m_waveT > 0) {
        const double k = clampd(m_waveT * 4, 0, 1);
        aR += (150 + std::sin(m_time * 13) * 24 - aR) * k;
    }
    if (armPose > 0)
        aR += (armAngle - aR) * std::min(1.0, armPose);
    if (grab > 0) {
        // Tutan kol yana-yukarı uzanır ve çekiştirirken titrer; öbür kol da gayretle kalkar.
        double& hold = grabSide < 0 ? aL : aR;
        double& other = grabSide < 0 ? aR : aL;
        hold += (100 + std::sin(m_time * 19) * 7 - hold) * grab;
        other += (55 + std::sin(m_time * 23) * 10 - other) * grab;
    }
}

QPointF Robot::handLocal() const
{
    // paint() içindeki dönüşümlerin aynısı: kol omuzdan aşağı 30 birim, -side*açı kadar döner.
    double aL, aR;
    armAngles(aL, aR);
    const double a = (grabSide < 0 ? aL : aR) * kPi / 180;
    const double sq = m_sq + stretch;
    const double sx = 1 + sq * .7, sy = 1 - sq;
    const double x = (grabSide * 38 + grabSide * 30 * std::sin(a)) * sx;
    const double y = (-66 + 30 * std::cos(a) - std::abs(std::sin(walkPh)) * 3 * walking) * sy;
    const double l = lean * kPi / 180;
    return {x * std::cos(l) - y * std::sin(l), x * std::sin(l) + y * std::cos(l)};
}

void Robot::paintFeet(QPainter& p, double liftL, double liftR) const
{
    const double lifts[2] = {liftL, liftR};
    for (int i = 0; i < 2; ++i) {
        const int s = i == 0 ? -1 : 1;
        const double k = s == kickSide ? kick : 0;
        const double l = lifts[i] + 22 * k, x = s * 21 + s * 16 * k;
        p.save();
        p.translate(x, -9 - l);
        p.rotate(-s * 25 * k);
        fillStroke(p, roundRect(-15, -9, 30, 18, 9), vgrad(-9, 9, kAccent, kAccentLo), 3);
        p.restore();
    }
}

void Robot::paintArm(QPainter& p, int side, double angle, double len) const
{
    p.save();
    p.translate(side * 38, -66);
    p.rotate(-side * angle);
    const QPainterPath arm = roundRect(-8, -6, 16, len + 6, 8);
    QLinearGradient g(-8, 0, 8, 0);
    g.setColorAt(0, Qt::white);
    g.setColorAt(1, kShellLo);
    p.fillPath(arm, g);
    p.save();
    p.setClipPath(arm, Qt::IntersectClip);
    p.fillRect(QRectF(-9, len - 11, 18, 13), kAccent);
    p.restore();
    p.strokePath(arm, roundPen(kOutline, 3));
    p.restore();
}

void Robot::paintBody(QPainter& p) const
{
    fillStroke(p, roundRect(-42, -82, 84, 66, 26), vgrad(-82, -16, Qt::white, kShellLo), 3.2);

    QPainterPath seam;
    seam.moveTo(-24, -28);
    seam.quadTo(0, -22, 24, -28);
    p.strokePath(seam, roundPen(QColor(37, 48, 58, 46), 2));

    // Göğüs ışığı: bildirim lambası
    const double on = m_ledOn, pulse = .55 + .45 * std::sin(m_time * 7);
    p.setPen(Qt::NoPen);
    p.setBrush(kJoint);
    p.drawEllipse(QPointF(0, -52), 9, 9);
    radialGlow(p, QPointF(0, -52), 20, led, .6 * on * pulse);
    p.setPen(Qt::NoPen);
    p.setBrush(mix(kLedOff, led, on * (.6 + .4 * pulse)).toColor());
    p.drawEllipse(QPointF(0, -52), 5.5, 5.5);
    p.setBrush(QColor(255, 255, 255, 140));
    p.drawEllipse(QPointF(-2, -54), 1.6, 1.6);
}

void Robot::paintHead(QPainter& p) const
{
    const FaceParams& f = m_p;
    const double on = m_ledOn, pulse = .55 + .45 * std::sin(m_time * 7);

    // Yaylı anten
    const double a = m_antA, tx = std::sin(a) * 26, ty = -116 - std::cos(a) * 26;
    QPainterPath stem;
    stem.moveTo(0, -114);
    stem.quadTo(std::sin(a) * 6, -128, tx, ty);
    p.strokePath(stem, roundPen(kJoint, 4));
    radialGlow(p, QPointF(tx, ty), 24, led, .7 * on * pulse);
    QPainterPath ball;
    ball.addEllipse(QPointF(tx, ty), 7.5, 7.5);
    fillStroke(p, ball, mix(kAcc, led, on).toColor(), 3);
    p.fillPath(roundRect(-9, -122, 18, 9, 4), kJoint);

    // Kulak modülleri
    for (int s : {-1, 1})
        fillStroke(p, roundRect(s * 73 - 9, -80, 18, 42, 8), vgrad(-80, -38, kAccent, kAccentLo), 3);

    // Kabuk
    QLinearGradient hg(0, -116, 0, -2);
    hg.setColorAt(0, Qt::white);
    hg.setColorAt(.6, kShell);
    hg.setColorAt(1, kShellLo);
    fillStroke(p, roundRect(-70, -116, 140, 114, 46), hg, 3.4);

    // Ekran yüz
    const QPainterPath screen = roundRect(-57, -104, 114, 88, 32);
    p.fillPath(screen, vgrad(-104, -16, kScreenHi, kScreenLo));
    p.strokePath(screen, roundPen(kJoint, 2.5));

    p.save();
    p.setClipPath(screen, Qt::IntersectClip);
    if (f.tint > .01) {
        QRadialGradient tg(QPointF(0, -60), 80);
        tg.setColorAt(0, f.tintCol.toColor(.34 * f.tint));
        tg.setColorAt(1, f.tintCol.toColor(0));
        p.fillRect(QRectF(-60, -108, 120, 96), tg);
    }
    const double fx = m_look.x() * 9, fy = -62 + m_look.y() * 7;
    if (f.blush > .01) {
        p.setPen(Qt::NoPen);
        p.setBrush(kBlush.toColor(.55 * f.blush));
        for (int s : {-1, 1})
            p.drawEllipse(QPointF(fx + s * 37, fy + 15), 9, 5);
    }
    paintEye(p, fx - 24, fy - 5, f.L, -1, m_shapeL);
    paintEye(p, fx + 24, fy - 5, f.R, 1, m_shapeR);
    paintMouth(p, m_look.x() * 6, -37 + m_look.y() * 4);

    for (const Particle& q : m_parts) {
        if (q.type != Emit::Tear)
            continue;
        const double k = q.life / q.max, x = fx + q.side * 24, y = fy + 11 + q.life * 24;
        QPainterPath drop;
        drop.moveTo(x, y - 6);
        drop.quadTo(x + 4.5, y + 1, x, y + 4);
        drop.quadTo(x - 4.5, y + 1, x, y - 6);
        p.fillPath(drop, RGB{125, 192, 255}.toColor(.9 * (1 - k)));
    }

    if (shades > .01) {
        const double drop = (1 - shades) * -60; // yukarıdan kayarak iner
        QPainterPath lens;
        for (int s : {-1, 1})
            lens.addPath(roundRect(fx + s * 24 - 21, fy - 21 + drop, 42, 30, 12));
        p.setOpacity(std::min(1.0, shades * 1.5));
        p.strokePath(lens, roundPen(QColor(0x11, 0x11, 0x16), 4));
        p.fillPath(lens, vgrad(fy - 21 + drop, fy + 9 + drop, QColor(0x2A, 0x2D, 0x3A), QColor(0x05, 0x06, 0x0A)));
        p.setPen(roundPen(QColor(0x11, 0x11, 0x16), 4));
        p.drawLine(QPointF(fx - 3, fy - 10 + drop), QPointF(fx + 3, fy - 10 + drop));
        p.setPen(roundPen(QColor(255, 255, 255, 120), 2.5));
        for (int s : {-1, 1})
            p.drawLine(QPointF(fx + s * 24 - 12, fy - 12 + drop), QPointF(fx + s * 24 - 4, fy - 16 + drop));
        p.setOpacity(1);
    }

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 18));
    p.save();
    p.translate(-26, -94);
    p.rotate(-7);
    p.drawEllipse(QPointF(0, 0), 34, 10);
    p.restore();
    p.restore();

    // Kabuk parlaması
    p.save();
    p.translate(-44, -108);
    p.rotate(-28);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 230));
    p.drawEllipse(QPointF(0, 0), 9, 3.5);
    p.restore();
}

void Robot::paintEye(QPainter& p, double cx, double cy, const EyeParams& e, int side, EyeShape shape) const
{
    const FaceParams& f = m_p;
    const double a = 1 - f.dim * .55, bl = blinkAmount();
    const double hw = f.eyeW / 2 * e.s;
    const double hh = std::max(1.4, f.eyeH / 2 * e.s * e.sy * (1 - bl * .9));

    switch (shape) {
    case EyeShape::Rect: {
        // Göz kapakları: üstte eğimli kesik (kızgın/üzgün), altta kavisli kesik (mutlu ^ ^).
        // Kırpma alanı ışık halesine yer bırakmak için gözden 6 birim taşar. Kenarları gözle
        // çakışan şekillerde QPainterPath::intersected bozuk sonuç verdiği için kırpma kullanılıyor.
        const double m = 6;
        const double top = cy - hh - m + e.lidT * (2 * hh + m), d = e.slant * hh * .62;
        const double inner = top + d, outer = top - d;
        const double xl = cx - hw - m, xr = cx + hw + m;
        const double tl = side < 0 ? outer : inner, tr = side < 0 ? inner : outer;
        const double bot = cy + hh + m - e.lidB * (2 * hh + m), ctrl = bot - e.curve * hh * 1.7;
        QPainterPath lids;
        lids.moveTo(xl, tl);
        lids.lineTo(xr, tr);
        lids.lineTo(xr, bot);
        lids.quadTo(cx, ctrl, xl, bot);
        lids.closeSubpath();
        p.save();
        p.setClipPath(lids, Qt::IntersectClip);
        glowFill(p, roundRect(cx - hw, cy - hh, hw * 2, hh * 2, std::min(hw, hh) * f.eyeR), f.eyeCol, a);
        p.restore();
        break;
    }
    case EyeShape::Heart: {
        QTransform tr;
        tr.translate(cx, cy);
        tr.scale(1, 1 - bl * .9);
        glowFill(p, tr.map(heartPath(0, 0, hw * .78 * (1 + std::sin(m_time * 8) * .07))), f.eyeCol, a);
        break;
    }
    case EyeShape::Spiral: {
        QPainterPath sp;
        const double R = f.eyeH / 2 * e.s * .9, rot = m_time * 7 * side;
        for (int i = 0; i <= 60; ++i) {
            const double u = i / 60.0, an = u * kPi * 4 + rot, r = u * R;
            const QPointF pt(cx + std::cos(an) * r, cy + std::sin(an) * r * (1 - bl * .9));
            if (i == 0)
                sp.moveTo(pt);
            else
                sp.lineTo(pt);
        }
        glowStroke(p, sp, f.eyeCol, 3.4, a);
        break;
    }
    case EyeShape::Squeeze: {
        const double w = hw * .75, h = hh * .55;
        QPainterPath ch;
        if (side < 0) {
            ch.moveTo(cx - w, cy - h);
            ch.lineTo(cx + w * .7, cy);
            ch.lineTo(cx - w, cy + h);
        } else {
            ch.moveTo(cx + w, cy - h);
            ch.lineTo(cx - w * .7, cy);
            ch.lineTo(cx + w, cy + h);
        }
        glowStroke(p, ch, f.eyeCol, 5, a);
        break;
    }
    }
}

void Robot::paintMouth(QPainter& p, double mx, double my) const
{
    const FaceParams& f = m_p;
    const double a = f.mouthA * (1 - f.dim * .5), o = f.mouthOpen;
    const double lineA = clampd(1 - o * 2.4, 0, 1);
    if (lineA > .01) {
        QPainterPath m;
        m.moveTo(mx - f.mouthW, my);
        m.quadTo(mx, my + f.mouthCurve * 10, mx + f.mouthW, my);
        glowStroke(p, m, f.eyeCol, 3.2, a * lineA);
    }
    if (o > .04) {
        QPainterPath m;
        if (f.mouthCurve > .5) {
            const double w = f.mouthW * (.75 + o * .35), d = 5 + o * 12;
            m.moveTo(mx - w, my - 1);
            m.quadTo(mx, my - 1 + d * 2, mx + w, my - 1);
            m.closeSubpath();
        } else {
            m.addEllipse(QPointF(mx, my + 1 + o * 2), 3.5 + o * 4, 1.2 + o * 6.5);
        }
        glowFill(p, m, f.eyeCol, a * clampd(o * 2.4, 0, 1));
    }
}

void Robot::paintFx(QPainter& p) const
{
    for (const Particle& q : m_parts) {
        const double k = q.life / q.max, a = k < .15 ? k / .15 : 1 - (k - .15) / .85;
        if (q.type == Emit::Z) {
            const QPainterPath z = textPath(QStringLiteral("z"), q.size * (.7 + k * .6), q.x, q.y, false);
            p.setOpacity(a);
            p.strokePath(z, roundPen(kOutline, 4));
            p.fillPath(z, Qt::white);
            p.setOpacity(1);
        } else if (q.type == Emit::Heart) {
            p.setOpacity(a);
            fillStroke(p, heartPath(q.x + std::sin(q.life * 5) * 6, q.y, 7), QColor(0xFF, 0x6F, 0xA8), 2.4);
            p.setOpacity(1);
        }
    }
    if (m_p.glyphA > .02 && !m_glyph.isNull()) {
        const double gy = -226 + std::sin(m_time * 3.4) * 3;
        const QPainterPath g = textPath(QString(m_glyph), 36, 64, gy, true);
        p.setOpacity(std::min(1.0, m_p.glyphA));
        p.strokePath(g, roundPen(kOutline, 6));
        p.fillPath(g, kAccent);
        p.setOpacity(1);
    }
}

QPixmap Robot::renderIcon(int size)
{
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const Robot r(Mood::Calm);
    const double S = size / 165.0;
    r.paint(p, QPointF(size / 2.0, size * .04 + 232 * S), S);
    return pm;
}
