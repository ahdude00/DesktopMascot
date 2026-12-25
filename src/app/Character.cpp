#include "Character.h"
#include "Badger.h"
#include "PaintKit.h"
#include "Sculpt.h"
#include "Util.h"

#include <QTransform>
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
    sculpt(p, Sculpt::Part::Body);

    // Göğüs ışığı: metal çerçeveli bildirim lambası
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
    const double a = v.antenna, tx = std::sin(a) * 26, ty = -116 - std::cos(a) * 26;
    QPainterPath stem;
    stem.moveTo(0, -114);
    stem.quadTo(std::sin(a) * 6, -128, tx, ty);
    p.strokePath(stem, roundPen(kJoint, 4));
    radialGlow(p, QPointF(tx, ty), 24, v.led, .7 * on * pulse);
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
