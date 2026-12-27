#include "Robot.h"
#include "Character.h"
#include "PaintKit.h"
#include "Sculpt.h"
#include "Util.h"

#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QTransform>
#include <algorithm>
#include <cmath>

using namespace Kit;

namespace {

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

void glide(double& a, double to, double k)
{
    ap(a, to, k);
    if (std::abs(to - a) < .002)
        a = to;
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
    : m_char(&Character::gardi()), m_time(rnd(0, 10)), m_nextBlink(rnd(1, 4))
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
    const auto toward = [](double& a, double b, double k) { a += (b - a) * k; };
    if (const double k = cond.hunger; k > .01) { // bitkin: göz kapakları düşer, dudağı bükülür
        for (EyeParams* e : {&target.L, &target.R}) {
            e->lidT = std::max(e->lidT, .34 * k);
            e->slant = std::min(e->slant, -.30 * k);
        }
        toward(target.mouthCurve, -.45, k);
        target.dim = std::max(target.dim, .35 * k);
        toward(target.lookY, .4, k);
    }
    if (const double k = cond.sweat; k > .01) { // sıcaktan soluk soluğa
        target.blush = std::max(target.blush, .85 * k);
        toward(target.mouthOpen, .38 + .16 * std::sin(m_time * 9), .8 * k);
        for (EyeParams* e : {&target.L, &target.R})
            e->lidT = std::max(e->lidT, .16 * k);
    }
    if (const double k = cond.bloat; k > .01) { // tıka basa doymuş
        target.blush = std::max(target.blush, .5 * k);
        for (EyeParams* e : {&target.L, &target.R})
            e->lidB = std::max(e->lidB, .22 * k);
        target.mouthW = target.mouthW * (1 - .25 * k);
    }
    approach(m_p, target, 1 - std::exp(-dt * 9));
    m_p.mouthOpen = std::max(m_p.mouthOpen, gape);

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

    // Başındakilerden öncelikli olan gelir, ötekiler iner. Şapkanın çeşidi görünmezken değişir.
    const Head top = head();
    const double kw = 1 - std::exp(-dt * 7), kc = 1 - std::exp(-dt * 3);
    // İlk kez giyilen şey arka planda yontulur, hazır olunca belirir.
    const bool side = m_char->animal();
    const auto ready = [&](double to, Sculpt::Part part) { return to > 0 && (m_res <= 0 || Sculpt::warm(part, m_res * (side ? .85 : 1.3))) ? to : 0; };
    using Sculpt::Part;
    glide(wear.phones, top == Head::Phones ? ready(wearTo.phones, side ? Part::PhonesSide : Part::Phones) : 0, kw);
    glide(wear.nightcap, top == Head::Nightcap ? ready(wearTo.nightcap, Part::Nightcap) : 0, kw);
    glide(wear.party, top == Head::Party ? ready(wearTo.party, Part::Party) : 0, kw);
    if (wear.cap <= 0)
        wear.capKind = std::clamp(wearTo.capKind, 0, Sculpt::kCaps - 1);
    glide(wear.cap, top == Head::Cap && wear.capKind == wearTo.capKind ? ready(wearTo.cap, Sculpt::capPart(wear.capKind, side)) : 0, kw);
    if (wear.glasses <= 0)
        wear.glassKind = std::clamp(wearTo.glassKind, 0, Sculpt::kGlasses - 1);
    glide(wear.glasses, shades > 0 || wear.glassKind != wearTo.glassKind ? 0 : ready(wearTo.glasses, Sculpt::glassPart(wear.glassKind)), kw);
    glide(m_bare, wearTo.capRank == 2 ? 1 : 0, kw);
    for (double& t : m_tap)
        t *= std::exp(-dt * 11);
    glide(cond.hunger, condTo.hunger, kc);
    glide(cond.sweat, condTo.sweat, kc);
    glide(cond.bloat, condTo.bloat, kc);
    glide(cond.tiptoe, condTo.tiptoe, kc);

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
    m_char->live(*this, dt);
}

double Robot::blinkAmount() const
{
    const double b = m_blinkPh;
    return b < 0 ? 0 : b < .4 ? b / .4 : 1 - (b - .4) / .6;
}

void Robot::paint(QPainter& p, QPointF feet, double S) const
{
    const FaceParams& f = m_p;
    const Look v = look();
    const double t = m_time;
    const double br = std::sin(t * f.breath);
    const double sq = m_sq + stretch;
    const double sx = 1 + sq * .7, sy = (1 - sq) * (1 + br * .012 * f.bob);

    m_res = std::sqrt(std::abs(p.combinedTransform().determinant())) * S * 1.25;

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
    if (m_char->animal()) {
        p.scale(sx, sy);
        m_char->paintFigure(p, *this, v);
        if (held != Held::None) {
            p.save();
            p.scale(beast.turn < 0 ? -1 : 1, 1);
            paintHeld(p, m_char->hand(*this));
            p.restore();
        }
        if (fx) {
            p.translate(m_char->headPoint(*this) - QPointF(0, -143));
            paintFx(p);
        }
        p.restore();
        return;
    }
    p.rotate(lean);
    p.scale(sx, sy);

    const double w = walking, ph = walkPh;
    paintFeet(p, v, std::max(0.0, std::sin(ph)) * 7 * w, std::max(0.0, -std::sin(ph)) * 7 * w);
    p.translate(0, -std::abs(std::sin(ph)) * 3 * w - 8 * cond.tiptoe);

    double aL, aR;
    armAngles(aL, aR);
    const double headY = Body::kHeadY + std::sin(t * f.breath - .8) * 1.3 * f.bob;
    const double headRot = f.tilt + m_look.x() * 3 + std::sin(t * 4.2) * 13 * f.wobble + std::sin(t * 3.1) * 7 * pet;
    double lenL = Body::kArm, lenR = Body::kArm;
    if (drum > .01) { // eli havadayken kısa görünür
        lenL -= 7 * m_tap[0] * drum;
        lenR -= 7 * m_tap[1] * drum;
    }
    if (earCup > .001) {
        // Kollar kulak modüllerinin dışına uzanır: omuzdan kulağa açı ve uzunluk
        const QTransform head = QTransform().translate(0, headY).rotate(headRot);
        for (int s : {-1, 1}) {
            const QPointF d = head.map(QPointF(s * Body::kEarX, Body::kEarY)) - QPointF(s * shoulderX(), Body::kShoulderY); // avucun alt ucu
            const double a = std::atan2(s * d.x(), d.y()) * 180 / kPi, len = std::hypot(d.x(), d.y()) - 6;
            double& ang = s < 0 ? aL : aR;
            double& l = s < 0 ? lenL : lenR;
            ang += (a - ang) * earCup;
            l += (len - l) * earCup;
        }
    }
    const bool armsFront = earCup > .5; // eller kulaktayken kollar kafanın önünden geçer
    const bool drums = drum > .5 && !armsFront;
    const bool atDesk = (desk > .5 || gathered() > .5) && !armsFront && !drums; // yazarken kollar gövdenin önünde, ekranın arkasında
    if (!armsFront && !atDesk && !drums) {
        paintArm(p, v, -1, aL, lenL);
        paintArm(p, v, 1, aR, lenR);
    }
    m_char->paintBody(p, v);
    if (atDesk) {
        paintArm(p, v, -1, aL, lenL);
        paintArm(p, v, 1, aR, lenR);
    }
    if (desk > .01)
        paintDesk(p);
    if (drum > .01) {
        p.save();
        const double k = clampd(drum, 0, 1), u = k - 1, pop = 1 + 2.70158 * u * u * u + 1.70158 * u * u;
        p.scale(pop, pop);
        p.setOpacity(std::min(1.0, k * 2));
        Sculpt::sculptLater(p, Sculpt::Part::Bongo);
        p.restore();
    }
    if (drums) {
        paintArm(p, v, -1, aL, lenL);
        paintArm(p, v, 1, aR, lenR);
    }

    p.save();
    p.translate(0, headY);
    p.rotate(headRot);
    m_char->paintHead(p, v);
    if (hat > .01)
        paintHat(p);
    else if (v.santa > .01)
        m_char->paintSanta(p, v);
    m_char->paintWear(p, v);
    p.restore();
    if (armsFront) {
        paintArm(p, v, -1, aL, lenL);
        paintArm(p, v, 1, aR, lenR);
        p.save();
        p.translate(0, headY);
        p.rotate(headRot);
        p.setOpacity(std::min(1.0, (earCup - .5) * 3));
        for (int s : {-1, 1})
            m_char->paintPalm(p, v, s);
        p.restore();
    }

    if (held != Held::None) {
        const double a = (heldSide < 0 ? aL : aR) * kPi / 180;
        p.save();
        p.scale(heldSide < 0 ? -1 : 1, 1);
        paintHeld(p, QPointF(shoulderX() + Body::kArm * std::sin(a), Body::kShoulderY + Body::kArm * std::cos(a)));
        p.restore();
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
    Sculpt::sculpt(p, Sculpt::Part::Desk);
    // Ekranın ışığı gövdeye vurur
    radialGlow(p, QPointF(0, -50), 34, RGB{95, 243, 231}, .22 + .05 * std::sin(m_time * 5));
    Sculpt::sculpt(p, Sculpt::Part::Laptop);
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
    } else if (held == Held::Snowball) {
        p.translate(3, 1);
        p.scale(1 / 3.0, 1 / 3.0);
        Sculpt::sculpt(p, Sculpt::Part::Snowball);
    } else if (held == Held::Broom) {
        // Sapı elden geçer, süpürgesi yere değer; sapın eğimi kolun açısıyla değişir
        p.rotate(-24 - (armAngle - 40) * .9);
        p.translate(0, -7);
        fillStroke(p, roundRect(-3, -48, 6, 74, 3), QColor(0xB5, 0x7A, 0x48), 2.4);
        QPainterPath straw;
        straw.moveTo(-6, 24);
        straw.lineTo(6, 24);
        straw.quadTo(12, 36, 17, 50);
        straw.lineTo(-13, 50);
        straw.quadTo(-10, 36, -6, 24);
        straw.closeSubpath();
        fillStroke(p, straw, vgrad(24, 50, QColor(0xF6, 0xCB, 0x5E), QColor(0xD0, 0x94, 0x2C)), 2.4);
        p.setPen(roundPen(QColor(0x9C, 0x6A, 0x1E, 170), 1.6));
        for (int i = -1; i <= 2; ++i)
            p.drawLine(QPointF(i * 2.4, 31), QPointF(i * 5.4, 47));
        fillStroke(p, roundRect(-7, 20, 14, 7, 2.5), QColor(0xD6, 0x3A, 0x5A), 2.2);
    } else if (held == Held::Coffee) {
        // Üstünde kalp olan kupa, tüten buhar
        Sculpt::sculpt(p, Sculpt::Part::Mug);
        p.fillPath(heartPath(0, -7, 5), QColor(255, 255, 255, 235));
        for (int i = 0; i < 2; ++i) {
            const double ph = std::fmod(m_time * .45 + i * .5, 1.0), x = i ? 4 : -4;
            QPainterPath steam;
            steam.moveTo(x, -27 - ph * 14);
            steam.cubicTo(x + 5, -32 - ph * 14, x - 5, -36 - ph * 14, x + 1, -42 - ph * 14);
            p.strokePath(steam, roundPen(QColor(255, 255, 255, int(190 * std::sin(ph * kPi))), 2.6));
        }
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

double Robot::shoulderX() const { return Body::kShoulderX + 8 * cond.bloat; }

// Kollarını önünde toplar: parmak ucundayken göğsünde, karnı guruldarken karnında
double Robot::gathered() const
{
    const double growl = std::pow(std::max(0.0, std::sin(m_time * 1.1)), .5) * cond.hunger;
    return std::max({cond.tiptoe, growl, hug});
}

void Robot::armAngles(double& aL, double& aR) const
{
    const FaceParams& f = m_p;
    const double swing = std::sin(walkPh) * 14 * walking, up = air * 38;
    aL = f.armL + up + swing;
    aR = f.armR + up - swing;
    if (const double k = gathered(); k > 0) {
        const double fold = cond.tiptoe > .5 ? -62 + std::sin(m_time * 2.1) * 3 : -40 + std::sin(m_time * 9) * 3;
        aL += (fold - aL) * k;
        aR += (fold + (cond.tiptoe > .5 ? 14 : 0) - aR) * k;
    }
    if (drum > 0) {
        aL += (-40 - 24 * m_tap[0] - aL) * drum;
        aR += (-40 - 24 * m_tap[1] - aR) * drum;
    }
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
    if (armPose > 0) {
        const double k = std::min(1.0, armPose);
        if (armBoth || heldSide < 0)
            aL += (armAngle - aL) * k;
        if (armBoth || heldSide >= 0)
            aR += (armAngle - aR) * k;
    }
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
    if (m_char->animal())
        return m_char->grip(*this);
    // paint() içindeki dönüşümlerin aynısı: kol omuzdan aşağı Body::kArm birim, -side*açı kadar döner.
    double aL, aR;
    armAngles(aL, aR);
    const double a = (grabSide < 0 ? aL : aR) * kPi / 180;
    const double sq = m_sq + stretch;
    const double sx = 1 + sq * .7, sy = 1 - sq;
    const double x = (grabSide * shoulderX() + grabSide * Body::kArm * std::sin(a)) * sx;
    const double y = (Body::kShoulderY + Body::kArm * std::cos(a) - std::abs(std::sin(walkPh)) * 3 * walking) * sy;
    const double l = lean * kPi / 180;
    return {x * std::cos(l) - y * std::sin(l), x * std::sin(l) + y * std::cos(l)};
}

void Robot::paintFeet(QPainter& p, const Look& v, double liftL, double liftR) const
{
    const double lifts[2] = {liftL * (1 + .6 * cond.tiptoe), liftR * (1 + .6 * cond.tiptoe)};
    for (int i = 0; i < 2; ++i) {
        const int s = i == 0 ? -1 : 1;
        const double k = s == kickSide ? kick : 0;
        const double l = lifts[i] + 22 * k, x = s * Body::kFootX + s * 16 * k;
        p.save();
        p.translate(x, Body::kFootY - l);
        p.rotate(-s * 25 * k);
        if (cond.tiptoe > .01) { // topuğu kalkar: önden bakınca ayağı uzar, burnu yerde kalır
            p.translate(0, 9);
            p.scale(1 - .16 * cond.tiptoe, 1 + .42 * cond.tiptoe);
            p.translate(0, -9);
        }
        m_char->paintFoot(p, v, s);
        p.restore();
    }
}

void Robot::paintArm(QPainter& p, const Look& v, int side, double angle, double len) const
{
    p.save();
    p.translate(side * shoulderX(), Body::kShoulderY);
    p.rotate(-side * angle);
    m_char->paintArm(p, v, side, len);
    p.restore();
}

Look Robot::look() const
{
    return {m_p, m_time, m_look, blinkAmount(), m_shapeL, m_shapeR, m_antA, led, m_ledOn, santaNow(), shades, wear, cond, m_parts};
}

// Şapka önceliği yalnızca burada. O ana özgü olan kalıcıyı örter: oyunun cadı şapkası, kutlama, müzik, gece; sonra
// yılbaşı teması, en sonda her gün taktığı şapka. Elle seçtiği yılbaşının önüne geçer; kazandığı an hepsinin (capRank).
Head Robot::head() const
{
    if (hat > .01)
        return Head::Witch;
    if (wearTo.capRank == 2)
        return Head::Cap;
    if (wearTo.party > 0)
        return Head::Party;
    if (wearTo.phones > 0)
        return Head::Phones;
    if (wearTo.nightcap > 0)
        return Head::Nightcap;
    if (wearTo.capRank == 1 && wearTo.cap > 0)
        return Head::Cap;
    if (santa > .01)
        return Head::Santa;
    return wearTo.cap > 0 ? Head::Cap : Head::Bare;
}

double Robot::santaNow() const
{
    return santa * (1 - std::max({m_bare, wear.party, wear.phones, wear.nightcap, wear.cap}));
}

void Robot::setCharacter(const Character& c)
{
    m_char = &c;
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
        const QPainterPath g = textPath(QString(m_glyph), 36, 64 + 32 * (hat > .01 ? 0 : std::max({santaNow(), wear.nightcap, wear.cap, wear.phones})), gy, true);
        p.setOpacity(std::min(1.0, m_p.glyphA));
        p.strokePath(g, roundPen(kOutline, 6));
        p.fillPath(g, kAccent);
        p.setOpacity(1);
    }
}

QPixmap Robot::renderIcon(int size, const Character& c, bool santaHat)
{
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    Robot r(Mood::Calm);
    r.setCharacter(c);
    r.santa = santaHat ? 1 : 0;
    const QRectF box = c.iconBox(santaHat);
    const double S = size / box.width();
    r.paint(p, -box.topLeft() * S, S);
    return pm;
}
