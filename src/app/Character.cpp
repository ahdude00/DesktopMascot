#include "Character.h"
#include "Badger.h"
#include "PaintKit.h"
#include "Sculpt.h"
#include "Util.h"

#include <QTransform>
#include <algorithm>
#include <cmath>

using namespace Kit;
using Sculpt::sculpt;

// ---------------------------------------------------------------- karakter listesi

const Character& Character::gardi()
{
    static const Character c{};
    return c;
}

const std::vector<const Character*>& Character::all()
{
    static const Badger badger{};
    static const std::vector<const Character*> list{&gardi(), &badger}; // yeni karakter buraya eklenir
    return list;
}

const Character& Character::byId(const QString& id)
{
    for (const Character* c : all()) {
        if (c->id() == id)
            return *c;
    }
    return gardi();
}

// ---------------------------------------------------------------- kişilik

QString Character::hello() const
{
    return QStringLiteral("Merhaba, ben %1! 👋").arg(name());
}

QStringList Character::jokes() const
{
    return {
        QStringLiteral("Bugün kaçıncı kahve? ☕"),
        QStringLiteral("Ekranında bir leke var. Ah, benmişim."),
        QStringLiteral("Mola versek mi? Ben de pilimi şarj ederim."),
        QStringLiteral("Claude kod yazıyor, ben nöbet tutuyorum."),
        QStringLiteral("Bip bop! Şaka şaka, Türkçe biliyorum."),
        QStringLiteral("Ctrl+Z hayatta da olsa ne güzel olurdu."),
    };
}

bool Character::plays(Playground::Kind k) const
{
    using K = Playground::Kind;
    return k != K::Burrow && k != K::Roll && k != K::Dance && k != K::Slide && k != K::BigBall; // bunlar dört ayaklılara göre
}

QStringList Character::hatchLines() const
{
    return {
        QStringLiteral("Günaydın dünya! 🐣"),
        QStringLiteral("Sistemler hazır, ben de! 👋"),
        QStringLiteral("Ne güzel uyumuşum… Merhaba! 😊"),
    };
}

QStringList Character::petLines() const
{
    return {
        QStringLiteral("Hıı, çok iyi geldi 💛"),
        QStringLiteral("Biraz daha sağa… evet, orası!"),
        QStringLiteral("Mırr… pardon, robotlar mırlamaz."),
    };
}

std::optional<Sound::Fx> Character::moodSound(Mood m) const
{
    switch (m) {
    case Mood::Laugh: return Sound::Fx::Laugh;
    case Mood::Wink: return Sound::Fx::Giggle;
    case Mood::Sad: return Sound::Fx::Cry;
    case Mood::Surprised: return Sound::Fx::Oh;
    case Mood::Dizzy: return Sound::Fx::Dizzy;
    case Mood::Angry: return Sound::Fx::Grumble;
    case Mood::Love: return Sound::Fx::Aww;
    case Mood::Sleepy: return Sound::Fx::Yawn;
    case Mood::Happy: return Sound::Fx::Chirp;
    case Mood::Curious: return Sound::Fx::Hmm;
    case Mood::Bored: return Sound::Fx::Sigh;
    default: return std::nullopt;
    }
}

// Kendi canı isteyince oynadıkları; bir oyunun birden çok kez geçmesi onu daha sık seçtirir
QList<Playground::Kind> Character::games(bool snowing) const
{
    using K = Playground::Kind;
    if (!snowing)
        return {K::Football, K::Flowers, K::Beach, K::Broom};
    // Kar yağarken en çok karla oynar; şezlong ve çiçek yazı bekler
    QList<K> list{K::Football, K::Broom};
    for (int i = 0; i < 3; ++i)
        list << K::Snowball << K::Snowman << K::Sled << K::Angel;
    return list;
}

// ---------------------------------------------------------------- görünüm

void Character::paintFoot(QPainter& p, const Look&, int) const
{
    sculpt(p, Sculpt::Part::Boot);
}

void Character::paintArm(QPainter& p, const Look&, int side, double len) const
{
    p.save();
    p.scale(1, len / Body::kArm);
    sculpt(p, Sculpt::Part::Arm);
    p.restore();
    p.translate(0, len - 5.5);
    p.scale(side, 1); // başparmak gövdeye bakar
    sculpt(p, Sculpt::Part::Mitt);
}

// Avuçlar kulak modüllerinin dış kenarını sarar, önü açık: sesi toplar gibi
void Character::paintPalm(QPainter& p, const Look&, int side) const
{
    QPainterPath palm;
    palm.moveTo(side * 70, -92);
    palm.quadTo(side * 108, -64, side * 78, -30);
    palm.quadTo(side * 92, -62, side * 70, -92);
    palm.closeSubpath();
    p.fillPath(palm, vgrad(-92, -30, kAccent, kAccentLo));
    p.strokePath(palm, roundPen(kOutline, 2.8));
    p.setPen(roundPen(QColor(37, 48, 58, 110), 2));
    for (double y : {-72.0, -60.0, -48.0})
        p.drawLine(QPointF(side * 92, y), QPointF(side * 99, y + 2)); // avucun dışında ses dalgaları
}

void Character::paintBody(QPainter& p, const Look& v) const
{
    const Cond& c = v.cond;
    const bool shaped = c.bloat > .01 || c.hunger > .01;
    if (shaped) { // şişince karnı gerilir, acıkınca içeri göçer
        p.save();
        p.translate(0, -20);
        p.scale(1 + (.23 + .012 * std::sin(v.t * 3)) * c.bloat - .07 * c.hunger, 1 + .11 * c.bloat);
        p.translate(0, 20);
    }
    sculpt(p, Sculpt::Part::Body);
    paintLamp(p, v);
    if (shaped)
        p.restore();
    if (c.bloat > .01) { // gerilen karnın parıltısı ve göbek deliği
        QRadialGradient g(QPointF(-17, -62), 24);
        g.setColorAt(0, QColor(255, 255, 255, int(150 * c.bloat)));
        g.setColorAt(1, QColor(255, 255, 255, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(QPointF(-17, -62), 24, 18);
        p.setPen(roundPen(QColor(37, 48, 58, int(150 * c.bloat)), 2));
        p.drawArc(QRectF(-3.5, -36, 7, 5), 200 * 16, 140 * 16);
    }
    if (c.hunger > .01) { // boşalmış pili ve guruldayan karnı
        const double a = c.hunger, blink = .45 + .55 * (.5 + .5 * std::sin(v.t * 4)), growl = std::max(0.0, std::sin(v.t * 1.1));
        p.save();
        p.setOpacity(a);
        p.translate(std::sin(v.t * 30) * .8 * growl, -35);
        p.fillPath(roundRect(-12.5, -6, 25, 12, 3.6), QColor(0x16, 0x1F, 0x2E));
        p.fillPath(roundRect(12.5, -2.5, 3, 5, 1.2), QColor(0x36, 0x42, 0x4E));
        p.fillPath(roundRect(-10.5, -4, 5, 8, 1.8), QColor(255, 72, 66, int(255 * blink)));
        for (int i = 1; i < 4; ++i)
            p.fillPath(roundRect(-10.5 + i * 5.4, -4, 4.4, 8, 1.6), QColor(255, 255, 255, 26));
        p.restore();
        p.setPen(roundPen(QColor(37, 48, 58, int(170 * a * growl)), 2.2));
        for (int s : {-1, 1})
            for (int i = 0; i < 2; ++i) {
                QPainterPath arc;
                const double x = s * (47 + i * 6 + growl * 3), h = 6 + i * 3;
                arc.moveTo(x, -40 - h);
                arc.quadTo(x + s * 5, -40, x, -40 + h);
                p.drawPath(arc);
            }
    }
}

// Göğüs ışığı: metal çerçeveli bildirim lambası
void Character::paintLamp(QPainter& p, const Look& v) const
{
    const double on = v.ledOn, pulse = .55 + .45 * std::sin(v.t * 7);
    radialGlow(p, QPointF(0, -52), 22, v.led, .65 * on * pulse);
    const RGB lamp = mix(kLedOff, v.led, on * (.6 + .4 * pulse));
    QRadialGradient lg(QPointF(-1.6, -54), 7.5);
    lg.setColorAt(0, mix(lamp, {255, 255, 255}, .45).toColor());
    lg.setColorAt(1, lamp.toColor());
    p.setPen(Qt::NoPen);
    p.setBrush(lg);
    p.drawEllipse(QPointF(0, -52), 5.8, 5.8);
    p.setBrush(QColor(255, 255, 255, 170));
    p.drawEllipse(QPointF(-2, -54.2), 1.7, 1.3);
}

void Character::paintHead(QPainter& p, const Look& v) const
{
    const FaceParams& f = v.f;
    const double on = v.ledOn, pulse = .55 + .45 * std::sin(v.t * 7);

    // Yaylı anten
    // Başlık takınca katlanır; çiçek tacının ortasından ise dışarı uzanır
    const double fold = std::max({v.wear.nightcap, v.wear.party, v.wear.capKind == Sculpt::kWreath ? 0 : v.wear.cap}), stalk = 26 - 40 * clampd(fold, 0, 1);
    const double a = v.antenna, tx = std::sin(a) * stalk, ty = -116 - std::cos(a) * stalk;
    QPainterPath stem;
    stem.moveTo(0, -114);
    stem.quadTo(std::sin(a) * 6, -128, tx, ty);
    p.strokePath(stem, roundPen(kJoint, 4));
    radialGlow(p, QPointF(tx, ty), 24 + 40 * v.wear.cap, v.led, .7 * on * pulse); // şapka anteni örtünce ışığı çevresinden taşar
    p.save();
    p.translate(tx, ty);
    sculpt(p, Sculpt::Part::Ball);
    if (on > .02) { // uyarı ışığı topun içinden yanar
        QRadialGradient g(QPointF(-1.5, -2), 9);
        g.setColorAt(0, mix(v.led, {255, 255, 255}, .5).toColor(.95 * on));
        g.setColorAt(1, v.led.toColor(.8 * on));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(QPointF(0, 0), 7.2, 7.2);
    }
    p.restore();

    sculpt(p, Sculpt::Part::Head);
    if (v.cond.sweat > .01) { // kabuğu ısınır, yanakları al al olur
        p.save();
        QPainterPath shell = roundRect(-70, -116, 140, 114, 47); // ekranı dışarıda
        shell.addPath(roundRect(-57, -104, 114, 88, 33));
        p.setClipPath(shell, Qt::IntersectClip);
        for (int s : {-1, 1}) {
            QRadialGradient g(QPointF(s * 60, -34), 58);
            g.setColorAt(0, QColor(255, 104, 116, int(135 * v.cond.sweat)));
            g.setColorAt(1, QColor(255, 104, 116, 0));
            p.fillRect(QRectF(s * 60 - 58, -92, 116, 116), g);
        }
        p.fillRect(QRectF(-70, -116, 140, 114), QColor(255, 110, 110, int(34 * v.cond.sweat)));
        p.restore();
    }
    const QPainterPath screen = roundRect(-55, -102, 110, 84, 31);

    // Gözlerin ışığı ekrana ve yuvasının kenarına vurur
    {
        const double a = 1 - f.dim * .55;
        QRadialGradient g(QPointF(v.gaze.x() * 9, -62 + v.gaze.y() * 7), 66);
        g.setColorAt(0, f.eyeCol.toColor(.20 * a));
        g.setColorAt(.6, f.eyeCol.toColor(.07 * a));
        g.setColorAt(1, f.eyeCol.toColor(0));
        p.fillPath(roundRect(-60, -107, 120, 94, 36), g);
    }

    p.save();
    p.setClipPath(screen, Qt::IntersectClip);
    if (f.tint > .01) {
        QRadialGradient tg(QPointF(0, -60), 80);
        tg.setColorAt(0, f.tintCol.toColor(.34 * f.tint));
        tg.setColorAt(1, f.tintCol.toColor(0));
        p.fillRect(QRectF(-60, -108, 120, 96), tg);
    }
    const double fx = v.gaze.x() * 9, fy = -62 + v.gaze.y() * 7;
    if (f.blush > .01) {
        p.setPen(Qt::NoPen);
        for (int s : {-1, 1}) {
            p.save();
            p.translate(fx + s * 37, fy + 15);
            p.scale(1, .6);
            QRadialGradient bg(QPointF(0, 0), 12);
            bg.setColorAt(0, kBlush.toColor(.8 * f.blush));
            bg.setColorAt(.55, kBlush.toColor(.5 * f.blush));
            bg.setColorAt(1, kBlush.toColor(0));
            p.setBrush(bg);
            p.drawEllipse(QPointF(0, 0), 12, 12);
            p.restore();
        }
    }
    paintEye(p, v, fx - 24, fy - 5, f.L, -1, v.eyeL);
    paintEye(p, v, fx + 24, fy - 5, f.R, 1, v.eyeR);
    paintMouth(p, v, v.gaze.x() * 6, -37 + v.gaze.y() * 4);
    if (v.cond.hunger > .05) { // dili dışarıda
        const double a = clampd(v.cond.hunger * 1.4, 0, 1), x = v.gaze.x() * 6 + 3, y = -38 + v.gaze.y() * 4, l = 10 + 1.5 * std::sin(v.t * 2.4);
        QPainterPath tongue;
        tongue.moveTo(x - 5, y);
        tongue.lineTo(x + 5, y - .5);
        tongue.cubicTo(x + 6, y + l, x + 3, y + l + 3, x, y + l + 3);
        tongue.cubicTo(x - 4, y + l + 3, x - 6, y + l, x - 5, y);
        p.fillPath(tongue, vgrad(y, y + l + 3, QColor(255, 120, 150, int(255 * a)), QColor(255, 86, 124, int(255 * a))));
        p.setPen(roundPen(QColor(190, 40, 80, int(150 * a)), 1.2));
        p.drawLine(QPointF(x, y + 2), QPointF(x - .3, y + l - 2));
    }

    for (const Particle& q : v.particles) {
        if (q.type != Emit::Tear)
            continue;
        const double k = q.life / q.max, x = fx + q.side * 24, y = fy + 11 + q.life * 24;
        QPainterPath drop;
        drop.moveTo(x, y - 6);
        drop.quadTo(x + 4.5, y + 1, x, y + 4);
        drop.quadTo(x - 4.5, y + 1, x, y - 6);
        p.fillPath(drop, RGB{125, 192, 255}.toColor(.9 * (1 - k)));
    }

    if (v.shades > .01) {
        const double drop = (1 - v.shades) * -60; // yukarıdan kayarak iner
        QPainterPath lens;
        for (int s : {-1, 1})
            lens.addPath(roundRect(fx + s * 24 - 21, fy - 21 + drop, 42, 30, 12));
        p.setOpacity(std::min(1.0, v.shades * 1.5));
        p.strokePath(lens, roundPen(QColor(0x11, 0x11, 0x16), 4));
        p.fillPath(lens, vgrad(fy - 21 + drop, fy + 9 + drop, QColor(0x2A, 0x2D, 0x3A), QColor(0x05, 0x06, 0x0A)));
        p.setPen(roundPen(QColor(0x11, 0x11, 0x16), 4));
        p.drawLine(QPointF(fx - 3, fy - 10 + drop), QPointF(fx + 3, fy - 10 + drop));
        p.setPen(roundPen(QColor(255, 255, 255, 120), 2.5));
        for (int s : {-1, 1})
            p.drawLine(QPointF(fx + s * 24 - 12, fy - 12 + drop), QPointF(fx + s * 24 - 4, fy - 16 + drop));
        p.setOpacity(1);
    }

    p.restore();
    sculpt(p, Sculpt::Part::Glass);

    if (v.wear.glasses > .01) { // kazandığı gözlük camın önünde durur, yüzüyle birlikte biraz döner
        const double k = clampd(v.wear.glasses, 0, 1);
        p.save();
        p.translate(v.gaze.x() * 4.5, v.gaze.y() * 3.5 - (1 - k) * 46);
        p.setOpacity(std::min(1.0, k * 1.6));
        QPainterPath lens;
        for (int s : {-1, 1}) {
            if (v.wear.glassKind == 1)
                lens.addPath(roundRect(s * 26 - 21, -86, 42, 38, 10));
            else if (v.wear.glassKind == 0 || s > 0)
                lens.addEllipse(QPointF(s * 25, -66), 21, 21);
        }
        p.fillPath(lens, QColor(190, 225, 255, 26));
        p.save();
        p.setClipPath(lens, Qt::IntersectClip);
        for (int s : {-1, 1}) { // camda kayan parlama
            const double x = s * 25 - 12 - v.gaze.x() * 5;
            p.setPen(roundPen(QColor(255, 255, 255, 62), 6));
            p.drawLine(QPointF(x - 7, -56), QPointF(x + 13, -92));
            p.setPen(roundPen(QColor(255, 255, 255, 50), 2.4));
            p.drawLine(QPointF(x + 2, -54), QPointF(x + 22, -90));
        }
        p.restore();
        Sculpt::sculptLater(p, Sculpt::glassPart(v.wear.glassKind));
        p.restore();
    }
    if (v.cond.sweat > .01) { // damlalar belirir, kayar, uçlarda kaybolur
        static const struct { double x, y, fall, size, phase; } drops[] = {{-55, -97, 40, 7.4, 0}, {60, -92, 46, 6.2, .45}, {38, -110, 18, 5, .75}, {-34, -112, 14, 4.4, .3}};
        for (const auto& d : drops) {
            const double u = std::fmod(v.t * .42 + d.phase, 1.0), grow = std::min(1.0, u * 4);
            const double slide = std::pow(std::max(0.0, u - .2) / .8, 1.8);
            paintDrop(p, QPointF(d.x + (d.x < 0 ? -9 : 7) * slide * (std::abs(d.x) > 50), d.y + d.fall * slide), d.size * grow, v.cond.sweat * std::min(1.0, (1 - u) * 5));
        }
    }
}

void Character::paintDrop(QPainter& p, QPointF at, double r, double alpha)
{
    QPainterPath drop;
    drop.moveTo(at + QPointF(0, -r * 1.7));
    drop.cubicTo(at + QPointF(r * .35, -r * .9), at + QPointF(r, -r * .4), at + QPointF(r, r * .15));
    drop.cubicTo(at + QPointF(r, r * 1.2), at + QPointF(-r, r * 1.2), at + QPointF(-r, r * .15));
    drop.cubicTo(at + QPointF(-r, -r * .4), at + QPointF(-r * .35, -r * .9), at + QPointF(0, -r * 1.7));
    p.save();
    p.setOpacity(p.opacity() * clampd(alpha, 0, 1));
    p.strokePath(drop, roundPen(QColor(24, 70, 120, 150), r * .32));
    p.fillPath(drop, vgrad(at.y() - r * 1.6, at.y() + r, QColor(0xD6, 0xF3, 0xFF), QColor(0x4F, 0xB4, 0xF5)));
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 230));
    p.drawEllipse(at + QPointF(-r * .35, -r * .05), r * .22, r * .34);
    p.restore();
}

void Character::paintEye(QPainter& p, const Look& v, double cx, double cy, const EyeParams& e, int side, EyeShape shape) const
{
    const FaceParams& f = v.f;
    const double a = 1 - f.dim * .55, bl = v.blink;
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
        glowFill(p, roundRect(cx - hw, cy - hh, hw * 2, hh * 2, std::min(hw, hh) * std::max(f.eyeR, .72)), f.eyeCol, a);
        if (const double open = clampd((hh - 5) / 8, 0, 1) * a; open > .02) { // göz kapalıyken parıltı olmaz
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, int(235 * open)));
            p.drawEllipse(QPointF(cx - hw * .34, cy - hh * .46), hw * .27, hh * .2);
            p.setBrush(QColor(255, 255, 255, int(130 * open)));
            p.drawEllipse(QPointF(cx + hw * .36, cy + hh * .42), hw * .14, hh * .1);
        }
        p.restore();
        break;
    }
    case EyeShape::Heart: {
        QTransform tr;
        tr.translate(cx, cy);
        tr.scale(1, 1 - bl * .9);
        glowFill(p, tr.map(heartPath(0, 0, hw * .78 * (1 + std::sin(v.t * 8) * .07))), f.eyeCol, a);
        break;
    }
    case EyeShape::Spiral: {
        QPainterPath sp;
        const double R = f.eyeH / 2 * e.s * .9, rot = v.t * 7 * side;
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

void Character::paintMouth(QPainter& p, const Look& v, double mx, double my) const
{
    const FaceParams& f = v.f;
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

// Kafanın koordinatlarında: anteni içine alan, ucu yana düşen yılbaşı şapkası. Anten görünmediği için
// bildirim ışığı ponponda yanar.
void Character::paintSanta(QPainter& p, const Look& v) const
{
    const double k = clampd(v.santa, 0, 1), c1 = 1.70158, u = k - 1;
    const double pop = 1 + (c1 + 1) * u * u * u + c1 * u * u; // easeOutBack
    const double sway = std::sin(v.t * 1.7) * 1.2 + v.antenna * 7; // derece
    p.save();
    p.translate(-3, -113);
    p.rotate(-7 + sway);
    p.scale(pop, pop);
    p.setOpacity(std::min(1.0, k * 2));
    static const QPointF tip(Sculpt::kHatTip[0], Sculpt::kHatTip[1]);
    sculpt(p, Sculpt::Part::Santa);
    // Ponpon
    const double on = v.ledOn, pulse = .55 + .45 * std::sin(v.t * 7);
    radialGlow(p, tip, 26, v.led, .75 * on * pulse);
    p.translate(tip);
    sculpt(p, Sculpt::Part::Pompom);
    if (on > .02) {
        QRadialGradient g(QPointF(-2, -3), 12);
        g.setColorAt(0, mix(v.led, {255, 255, 255}, .55).toColor(.8 * on * (.6 + .4 * pulse)));
        g.setColorAt(1, v.led.toColor(.6 * on * (.6 + .4 * pulse)));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(QPointF(0, 0), 9.6, 9.6);
    }
    p.restore();
}

namespace {

double popping(double k)
{
    k = clampd(k, 0, 1);
    const double c1 = 1.70158, u = k - 1;
    return 1 + (c1 + 1) * u * u * u + c1 * u * u; // easeOutBack
}

struct Fit {
    double x, y, turn, size; // tabanının yeri, eğimi, boyu
};
// Sculpt'taki sırayla. Önden: Gardi'nin tepesine göre; yandan: hayvanın tepesine göre, artı x ensesi
const Fit kFront[Sculpt::kCaps] = {{0, 1, -5, 1.12}, {0, 3, 3, 1.02}, {0, 1, -2, 1.10}, {0, 2, 0, 1.12}, {-2, 3, 0, 1.16}, {0, 3, 4, .98},
                                   {0, 2, -3, .92}, {0, -1, -3, 1.14}, {0, 2, 5, .92}, {0, 5, 0, 1.30}, {0, 1, 4, 1.02}, {0, 4, 0, 1.12}};
const Fit kSide[Sculpt::kCaps] = {{2, 4, 2, .62}, {3, 6, 6, .58}, {3, 6, 2, .60}, {2, 5, 2, .60}, {5, 5, 7, .64}, {4, 5, 6, .56},
                                  {2, 5, 4, .58}, {2, 4, 2, .60}, {2, 5, 4, .56}, {3, 5, 2, .62}, {3, 5, 3, .57}, {3, 7, 2, .60}};

} // namespace

// Gece başlığı, parti şapkası ve kazandığı şapkalar; aynı anda biri görünür
void Character::paintHats(QPainter& p, const Look& v, bool side) const
{
    const double sway = v.antenna * 7;
    const auto put = [&](double k, const Fit& f, Sculpt::Part part, bool swings) {
        p.save();
        p.setOpacity(p.opacity() * std::min(1.0, k * 2));
        p.translate(side ? -f.x : f.x, f.y);
        p.rotate(side ? -f.turn : f.turn + sway * (swings ? 1 : .4));
        const double s = f.size * popping(k);
        p.scale(side ? -s : s, s);
        Sculpt::sculptLater(p, part);
        if (swings) { // ucundaki ponpon; anten görünmediği için bildirim ışığı onda yanar
            const double on = v.ledOn, pulse = .55 + .45 * std::sin(v.t * 7);
            p.translate(Sculpt::kNightTip[0], Sculpt::kNightTip[1]);
            p.rotate(std::sin(v.t * 1.7) * 5 + v.antenna * 26);
            p.translate(0, 5);
            radialGlow(p, QPointF(0, 0), 26, v.led, .75 * on * pulse);
            sculpt(p, Sculpt::Part::Pompom);
            if (on > .02) {
                p.setPen(Qt::NoPen);
                p.setBrush(v.led.toColor(.6 * on * (.6 + .4 * pulse)));
                p.drawEllipse(QPointF(0, 0), 9.6, 9.6);
            }
        }
        p.restore();
    };
    if (v.wear.nightcap > .01)
        put(v.wear.nightcap, side ? Fit{0, 3, -2, .60} : Fit{-4, 2, -4, 1.08}, Sculpt::Part::Nightcap, true);
    if (v.wear.party > .01)
        put(v.wear.party, side ? Fit{0, 3, 8, .60} : Fit{0, 1, 8, 1.02}, Sculpt::Part::Party, false);
    if (v.wear.cap > .01)
        put(v.wear.cap, (side ? kSide : kFront)[v.wear.capKind], Sculpt::capPart(v.wear.capKind, side), false);
}

void Character::paintWear(QPainter& p, const Look& v) const
{
    if (const double k = std::max({v.wear.nightcap, v.wear.party, v.wear.cap}); k > .01) { // başlığın kafaya düşen gölgesi
        p.save();
        p.setClipPath(roundRect(-70, -116, 140, 114, 47), Qt::IntersectClip);
        p.translate(0, -112);
        p.scale(1, .34);
        QRadialGradient g(QPointF(0, 0), 66);
        g.setColorAt(0, QColor(20, 30, 52, int(150 * k)));
        g.setColorAt(.55, QColor(20, 30, 52, int(95 * k)));
        g.setColorAt(1, QColor(20, 30, 52, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(QPointF(0, 0), 66, 66);
        p.restore();
    }
    p.save();
    p.translate(0, -113);
    paintHats(p, v, false);
    p.restore();
    if (v.wear.phones > .01) { // yukarıdan inip kulaklarına oturur
        const double k = clampd(v.wear.phones, 0, 1);
        p.save();
        p.setOpacity(std::min(1.0, k * 2));
        p.translate(0, -34 * (1 - popping(k)));
        Sculpt::sculptLater(p, Sculpt::Part::Phones);
        p.restore();
    }
}
