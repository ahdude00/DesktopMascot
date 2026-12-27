#include "DrivePlay.h"
#include "PlayStage.h"

#include <iterator>
#include <utility>

using namespace PlayKit;

namespace {

// ---------------------------------------------------------------- çöpler ve kova

enum Junk { Paper, Peel, Core, Bone, Note, kJunks };

// Buruşturulmuş kâğıt, muz kabuğu, elma koçanı, kılçık, sarı not; ortası (0,0), 30 birim kadar
void paintJunk(QPainter& p, int kind)
{
    switch (kind) {
    case Paper:
    case Note: {
        static const double r[] = {13, 15, 12, 14.5, 12.5, 15, 13, 14, 11.5};
        QPolygonF q;
        for (int i = 0; i < 9; ++i) {
            const double a = i * 2 * kPi / 9 + (kind == Note ? .5 : 0);
            q << QPointF(std::cos(a), std::sin(a)) * r[(i + kind) % 9];
        }
        QPainterPath ball;
        ball.addPolygon(q);
        ball.closeSubpath();
        fillStroke(p, ball, kind == Note ? vgrad(-14, 14, QColor(0xFF, 0xEC, 0x9A), QColor(0xF2, 0xC8, 0x4E)) : vgrad(-14, 14, Qt::white, QColor(0xDC, 0xE5, 0xEE)), 2);
        p.setPen(roundPen(kind == Note ? QColor(0xC4, 0x93, 0x1E) : QColor(0x9A, 0xA7, 0xB3), 1.5));
        p.drawPolyline(QPolygonF{q[1] * .8, QPointF(1, -3), q[5] * .7});
        p.drawPolyline(QPolygonF{q[7] * .8, QPointF(1, -3), QPointF(4, 6), q[2] * .8});
        break;
    }
    case Peel: { // sapı yukarıda, dilimleri iki yana sarkar
        for (const double a : {-58.0, 52.0, 0.0}) {
            p.save();
            p.rotate(a);
            QPainterPath f;
            f.moveTo(-5, -9);
            f.cubicTo(-10, 0, -8, 12, -1, 19);
            f.cubicTo(7, 12, 9, 0, 5, -9);
            f.closeSubpath();
            fillStroke(p, f, a == 0 ? vgrad(-9, 19, QColor(0xFF, 0xE0, 0x5A), QColor(0xF0, 0xB4, 0x22)) : vgrad(-9, 19, QColor(0xFF, 0xF3, 0xC0), QColor(0xF6, 0xD6, 0x7A)), 2);
            p.restore();
        }
        fillStroke(p, roundRect(-3, -17, 6, 10, 2), QColor(0x8A, 0x6A, 0x2A), 1.8);
        break;
    }
    case Core: {
        QPainterPath c;
        c.moveTo(-9, -12);
        c.quadTo(0, -8, 9, -12);
        c.cubicTo(1, -4, 1, 4, 9, 11);
        c.quadTo(0, 15, -9, 11);
        c.cubicTo(-1, 4, -1, -4, -9, -12);
        fillStroke(p, c, QColor(0xFF, 0xF2, 0xCE), 2);
        for (const double y : {-11.0, 12.0})
            fillStroke(p, roundRect(-10, y - 3.5, 20, 7, 3.5), QColor(0xE2, 0x45, 0x3F), 1.8);
        p.setPen(roundPen(QColor(0x6B, 0x45, 0x2A), 2.4));
        p.drawLine(QPointF(0, -14), QPointF(3, -20));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x6B, 0x45, 0x2A));
        p.drawEllipse(QPointF(0, 1), 1.6, 2.6);
        break;
    }
    case Bone: {
        QPainterPath spine;
        spine.moveTo(-8, 0);
        spine.lineTo(14, 0);
        for (int i = 0; i < 3; ++i) {
            const double x = -2 + i * 6, h = 9 - i * 2;
            spine.moveTo(x + 2, -h);
            spine.lineTo(x, 0);
            spine.lineTo(x + 2, h);
        }
        spine.moveTo(20, -7);
        spine.lineTo(14, 0);
        spine.lineTo(20, 7);
        p.strokePath(spine, roundPen(kOutline, 5.4));
        p.strokePath(spine, roundPen(QColor(0xF4, 0xF7, 0xFA), 2.4));
        QPainterPath head;
        head.moveTo(-20, 1);
        head.quadTo(-14, -9, -6, -7);
        head.lineTo(-6, 7);
        head.quadTo(-14, 9, -20, 1);
        fillStroke(p, head, QColor(0xF4, 0xF7, 0xFA), 2);
        p.setPen(roundPen(kOutline, 1.6));
        p.drawLine(QPointF(-13.5, -3.5), QPointF(-10.5, -.5));
        p.drawLine(QPointF(-10.5, -3.5), QPointF(-13.5, -.5));
        break;
    }
    default: break;
    }
}

// Dibinin ortası at'te; dönüşü de onun çevresinde. Önü, içindekileri (ve içine giren kafayı) örter.
struct Can {
    static constexpr double kHigh = 88, kTop = 43, kFoot = 32, kRim = 8;
    QPointF at;
    double rot = 0, size = 1, squash = 0, fill = 1;

    void place(QPainter& p) const
    {
        p.translate(at);
        p.rotate(rot);
        p.scale(size * (1 + .5 * squash), size * (1 - squash));
    }
    void paintBack(QPainter& p) const
    {
        p.save();
        place(p);
        QPainterPath mouth;
        mouth.addEllipse(QPointF(0, -kHigh), kTop, kRim);
        fillStroke(p, mouth, vgrad(-kHigh - kRim, -kHigh + kRim, QColor(0x2B, 0x4A, 0x66), QColor(0x16, 0x2A, 0x3E)), 2.6);
        if (fill > .02) { // yığın azaldıkça ağzının içinde batar
            QPainterPath in; // yukarısı açık, altı ağzının ön kenarına kadar
            in.addRect(QRectF(-kTop - 30, -kHigh - 90, 2 * kTop + 60, 90));
            QPainterPath hole;
            hole.addEllipse(QPointF(0, -kHigh), kTop - 2, kRim - 1);
            p.setClipPath(in.united(hole), Qt::IntersectClip);
            static const struct { double x, y, rot; int kind; } heap[] = {{-13, -21, 10, Paper}, {15, -23, 0, Note}, {1, -30, -24, Bone}, {-28, -5, 0, Note}, {29, -6, 40, Paper},
                                                                          {-12, -9, -14, Peel}, {13, -8, 22, Core}, {0, 1, 0, Paper}};
            for (const auto& h : heap) {
                p.save();
                p.translate(h.x * (.8 + .2 * fill), -kHigh + h.y + 34 * (1 - fill));
                p.rotate(h.rot);
                paintJunk(p, h.kind);
                p.restore();
            }
        }
        p.restore();
    }
    void paintFront(QPainter& p) const
    {
        p.save();
        place(p);
        QPainterPath wall;
        wall.moveTo(-kTop, -kHigh);
        wall.lineTo(-kFoot - 1, -7);
        wall.cubicTo(-kFoot, 3, kFoot, 3, kFoot + 1, -7);
        wall.lineTo(kTop, -kHigh);
        wall.cubicTo(kTop * .9, -kHigh + kRim * 1.35, -kTop * .9, -kHigh + kRim * 1.35, -kTop, -kHigh);
        QLinearGradient g(-kTop, 0, kTop, 0);
        g.setColorAt(0, QColor(0xDD, 0xF1, 0xFC));
        g.setColorAt(.35, QColor(0xAE, 0xD9, 0xF2));
        g.setColorAt(1, QColor(0x6F, 0xA9, 0xD0));
        fillStroke(p, wall, g, 3);
        p.save();
        p.setClipPath(wall, Qt::IntersectClip);
        p.setPen(roundPen(QColor(0x4E, 0x86, 0xAE, 90), 2.4));
        for (const double x : {-.62, .62})
            p.drawLine(QPointF(x * kTop, -kHigh + 12), QPointF(x * kFoot, -4));
        p.setPen(roundPen(QColor(255, 255, 255, 150), 4));
        p.drawLine(QPointF(-kTop + 7, -kHigh + 17), QPointF(-kFoot + 5, -12));
        p.restore();
        // Geri dönüşüm işareti: birbirini kovalayan üç ok
        p.translate(0, -39);
        for (int i = 0; i < 3; ++i) {
            p.save();
            p.rotate(120 * i);
            QPainterPath bend;
            bend.moveTo(-13.5, 5.5);
            bend.lineTo(-5, -9.5);
            bend.quadTo(0, -17, 5, -9.5);
            bend.lineTo(6.2, -7.4);
            p.strokePath(bend, roundPen(Qt::white, 6));
            QPainterPath tip;
            tip.moveTo(.6, -3.6);
            tip.lineTo(13.2, -10.6);
            tip.lineTo(11.6, 2.6);
            tip.closeSubpath();
            p.fillPath(tip, Qt::white);
            p.restore();
        }
        p.translate(0, 39);
        // Ağzının kalın kenarı, öndeki yarısı
        QPainterPath lip;
        lip.moveTo(-kTop, -kHigh);
        lip.cubicTo(-kTop * .9, -kHigh + kRim * 1.35, kTop * .9, -kHigh + kRim * 1.35, kTop, -kHigh);
        p.strokePath(lip, roundPen(kOutline, 8.5));
        p.strokePath(lip, roundPen(QColor(0xF3, 0xFB, 0xFF), 4));
        p.restore();
    }
};

// Etrafa saçılan şeyler: kırıntı, tükürük, savrulan çöp
struct Bit {
    QPointF p, v;
    double r = 3, rot = 0, spin = 0, age = 0, life = 1;
    QColor col;
    int junk = -1;     // doluysa çöp olarak çizilir, yere düşüp durur
    bool down = false;

    bool step(double dt) // ömrü bitince false
    {
        age += dt;
        if (!down) {
            v.ry() += 900 * dt;
            p += v * dt;
            rot += spin * dt;
        }
        if (p.y() > -5 && v.y() > 0 && !down) {
            if (junk < 0)
                return false;
            down = true;
            p.setY(-7);
        }
        return age < life;
    }
    void paint(QPainter& painter) const
    {
        painter.save();
        painter.translate(p);
        painter.rotate(rot);
        painter.setOpacity(painter.opacity() * clampd((life - age) / .3, 0, 1));
        if (junk >= 0) {
            painter.scale(.72, .72);
            paintJunk(painter, junk);
        } else {
            painter.setPen(Qt::NoPen);
            painter.setBrush(col);
            painter.drawEllipse(QPointF(0, 0), r, r * .8);
        }
        painter.restore();
    }
};

// Ağızdan çıkan bulut: geğirti, toz
struct Puff {
    QPointF p, v;
    double r = 10, age = 0, life = 1;
};
void paintPuffs(QPainter& p, const std::vector<Puff>& puffs, const QColor& fill, const QColor& line)
{
    for (const bool edge : {true, false}) // önce hepsinin kenarı, sonra içi: tek bulut gibi durur
        for (const Puff& f : puffs) {
            const double u = f.age / f.life, r = f.r * (.35 + .65 * smooth(u * 2.2)), a = clampd((1 - u) * 2, 0, 1);
            QColor c = edge ? line : fill;
            c.setAlphaF(float(c.alphaF() * a));
            p.setPen(Qt::NoPen);
            p.setBrush(c);
            p.drawEllipse(f.p, r + (edge ? 2.4 : 0), r + (edge ? 2.4 : 0));
        }
}

// ---------------------------------------------------------------- iki oyunun ortak yanı

// Yerinin sahnedeki karşılığı, saçılanlar ve ağzı
class Scene : public Stage {
public:
    using Stage::Stage;

protected:
    bool animal() const { return pet->robot().character().animal(); }
    // Ayak ortasına göre bir noktanın sahnedeki yeri; zıplarken uzayan bedeni de izler
    QPointF own(QPointF q) const
    {
        const double k = pet->robot().stretch;
        return {q.x() * (1 + .7 * k) + m_dir * at(), q.y() * (1 - k) + (pet->feet().y() - m_G) / S};
    }
    QPointF mouth() const
    {
        const Robot& r = pet->robot();
        if (animal())
            return own(r.character().grip(r));
        return own(QTransform().rotate(r.lean).map(QPointF(0, -119)));
    }
    // Ağzının baktığı yön; robot bize bakar, sahnenin tarafına üfler
    QPointF aim() const
    {
        const Robot& r = pet->robot();
        if (!animal())
            return {m_dir * .99, -.12};
        const QPointF d = r.character().grip(r) - r.character().headPoint(r);
        return d / std::max(1.0, std::hypot(d.x(), d.y()));
    }
    double gap() const { return animal() ? 0 : 26; } // robot bize bakar: saçılanlar yüzünü kapatmasın
    void spray(int n, const QColor& col, double speed, double wide)
    {
        const QPointF m = mouth(), a = aim();
        for (int i = 0; i < n; ++i) {
            Bit b;
            b.p = m + a * (gap() + rnd(0, 10));
            b.v = QTransform().rotate(rnd(-wide, wide)).map(a) * speed * rnd(.4, 1.1) + QPointF(0, -70);
            b.r = rnd(1.8, 4.2);
            b.col = col;
            b.life = rnd(.4, .8);
            m_bits.push_back(b);
        }
    }
    void blow(int n, double speed, double size)
    {
        const QPointF m = mouth(), a = aim();
        for (int i = 0; i < n; ++i) {
            Puff f;
            f.p = m + a * (gap() + 12 + i * 6.0);
            f.v = QTransform().rotate(rnd(-26, 26)).map(a) * speed * rnd(.35, 1);
            f.r = size * rnd(.7, 1.15);
            f.life = rnd(.7, 1.15);
            m_puffs.push_back(f);
        }
    }
    void drift(double dt)
    {
        m_bits.erase(std::remove_if(m_bits.begin(), m_bits.end(), [dt](Bit& b) { return !b.step(dt); }), m_bits.end());
        for (Puff& f : m_puffs) {
            f.age += dt;
            f.v *= std::exp(-dt * 3.2);
            f.p += f.v * dt + QPointF(0, -24 * dt);
        }
        m_puffs.erase(std::remove_if(m_puffs.begin(), m_puffs.end(), [](const Puff& f) { return f.age >= f.life; }), m_puffs.end());
        m_gape += (m_open - m_gape) * (1 - std::exp(-dt * 26));
        robot().gape = m_gape;
    }

    std::vector<Bit> m_bits;
    std::vector<Puff> m_puffs;
    double m_open = 0, m_gape = 0; // ağzının açıklığı: istenen, şimdiki
};

// ---------------------------------------------------------------- çöpü yeme

class Eating : public Scene {
public:
    Eating(Playground* pg, std::shared_ptr<Meal> meal)
        : Scene(pg), m_meal(std::move(meal))
    {
    }
    std::optional<Mood> mood() const override
    {
        switch (m_st) {
        case St::Full: return Mood::Calm;
        case St::Burp:
        case St::Proud: return Mood::Laugh;
        case St::Leave: return Mood::Curious;
        default: return Mood::Happy;
        }
    }

protected:
    enum class St { Drop, Come, Peek, Eat, Full, Burp, Proud, Leave };

    virtual double canAt() const = 0;    // kovanın düştüğü yer
    virtual double seat() const = 0;     // yerken durduğu yer
    virtual bool eat(double dt) = 0;     // bitince true

    void opened() override
    {
        m_can.at = {m_dir * canAt(), -kTall - 20};
        robot().beast.turnTo = m_dir;
        pet->glance({m_dir * .7, -.8}, .5);
    }
    void enter(St s)
    {
        m_st = s;
        m_t = 0;
    }

    bool act(double dt) override
    {
        Robot& r = robot();
        drift(dt);
        m_can.squash += m_canV * dt;
        m_canV += (-520 * m_can.squash - 17 * m_canV) * dt;
        const int step = m_meal->step;

        switch (m_st) {
        case St::Drop: {
            const double u = std::min(1.0, m_t / .42);
            if (m_can.at.y() < 0 && u >= 1) {
                m_canV = 5.5;
                sfx(Sound::Fx::Bop, .6);
                pet->glance({m_dir * .9, .5}, 1.2);
                for (int i = 0; i < 2; ++i)
                    toss(i ? Note : Paper, m_can.at + QPointF(m_dir * (i ? 24 : -16), -Can::kHigh - 12), {m_dir * (i ? 90.0 : -50.0), -210});
            }
            m_can.at.setY(-(kTall + 20) * (1 - u * u));
            if (m_t > .8)
                enter(St::Come);
            break;
        }
        case St::Come:
            pet->setSpeed(1.7);
            if (pet->walkOnGround(m_x0 + m_dir * seat() * S)) {
                pet->setSpeed(1);
                enter(St::Peek);
                if (step == Meal::Look)
                    pet->glance({m_dir * .8, .7}, 15);
            } else if (m_t > 6) {
                return true;
            }
            break;
        case St::Peek: // yenir mi diye bakıyor: çöp gerçekten boşalmaya başlamadan yemez
            if (m_t > .15 && (step == Meal::Eat || step == Meal::Done)) {
                pet->glance({m_dir * .3, .5}, .5);
                enter(St::Eat);
            } else if ((m_t > .5 && step == Meal::No) || m_t > 15) {
                leave();
            }
            break;
        case St::Eat:
            if (eat(dt)) {
                enter(St::Full);
                pet->glance({0, .6}, 9);
            }
            break;
        case St::Full: { // karnı gurul gurul; iş bitmeden geğirmez
            m_open = 0;
            if (std::fmod(m_t, .55) < dt)
                r.squashImpulse(.45);
            if (m_t > .8 && step == Meal::No)
                leave();
            else if (m_t > (step == Meal::Done ? .95 : 9.0))
                enter(St::Burp);
            break;
        }
        case St::Burp: {
            constexpr double in = .38;
            if (m_t < in) { // içine çeker
                pet->glance({0, -.7}, .1);
                pet->setLean(-m_dir * 6 * smooth(m_t / in));
                break;
            }
            pet->setLean(m_dir * 7 * (1 - smooth((m_t - in) / .7)));
            pet->glance({m_dir * .5, .1}, .1);
            m_open = m_t < in + .72 ? 1 : 0;
            if (!m_meal->burped) {
                m_meal->burped = true;
                sfx(Sound::Fx::Burp);
                r.squashImpulse(1.6);
                r.antennaKick(m_dir * 9);
                blow(9, 330, 19);
                spray(7, QColor(0xC9, 0xE0, 0x8E), 300, 24);
                toss(Paper, mouth(), aim() * 260 + QPointF(0, -90));
                m_peel = false;
            }
            m_belly = 1 - smooth((m_t - in) / .55);
            if (m_t > in + 1.05)
                enter(St::Proud);
            break;
        }
        case St::Proud:
            pet->setLean(0);
            pet->glance({m_dir * .5, 0}, .6);
            m_belly = 0;
            if (m_t > 1.1)
                return true;
            break;
        case St::Leave:
            if (m_t > 1.1)
                return true;
            break;
        }
        if (m_belly > 0 || m_st >= St::Burp) // disk doluluğu zaten şişirmişse ona iner
            r.cond.bloat = std::max(r.condTo.bloat, 1.3 * m_belly);
        return false;
    }
    void leave()
    {
        enter(St::Leave);
        sfx(Sound::Fx::Hmm);
        pet->glance({m_dir * .8, .6}, 1);
        m_belly = 0;
    }
    void toss(int junk, QPointF from, QPointF v)
    {
        Bit b;
        b.p = from;
        b.v = v;
        b.junk = junk;
        b.rot = rnd(-40, 40);
        b.spin = rnd(-300, 300);
        b.life = 2.2;
        m_bits.push_back(b);
    }
    void bite()
    {
        sfx(Sound::Fx::Crunch, rnd(.9, 1.15));
        m_belly = std::min(1.0, m_belly + .11);
        spray(3, QColor(0xF2, 0xDC, 0xA8), 130, 70);
    }

    void draw(QPainter& p, bool front) const override
    {
        const Can can = shown();
        if (!front) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(15, 25, 35, int(55 * clampd(1 + can.at.y() / 160, 0, 1))));
            if (std::abs(can.rot) < 40)
                p.drawEllipse(QPointF(can.at.x(), 1), 36, 4.5);
            if (behind())
                can.paintBack(p);
            return;
        }
        if (!behind())
            can.paintBack(p);
        can.paintFront(p);
        extras(p);
        paintPuffs(p, m_puffs, QColor(0xD6, 0xEE, 0xA6, 225), QColor(0x6E, 0x92, 0x42, 210));
        for (const Bit& b : m_bits)
            b.paint(p);
    }
    virtual bool behind() const = 0;               // kovanın içi arkadaki pencerede: kafası araya girecek
    virtual Can shown() const { return m_can; }
    virtual void extras(QPainter&) const {}

    std::shared_ptr<Meal> m_meal;
    St m_st = St::Drop;
    Can m_can;
    double m_canV = 0, m_belly = 0;
    bool m_peel = false; // porsuğun başında kalan muz kabuğu
};

class RobotEating final : public Eating {
public:
    using Eating::Eating;

private:
    static constexpr double kCan = 176, kSeat = 112, kSize = .84, kAway = 252;
    static constexpr int kBites = 9;
    static constexpr double kGrab = .34, kEvery = .25, kFly = .4;
    static constexpr double kTip = kGrab + kEvery * kBites + .28, kThrow = kTip + 1.25, kLand = kThrow + .52;

    double reach() const override { return kAway + 50; }
    double canAt() const override { return kCan; }
    double seat() const override { return kSeat; }
    bool behind() const override { return false; }

    struct Pose {
        QPointF at;
        double rot, size;
    };
    static Pose between(const Pose& a, const Pose& b, double k, double arc)
    {
        k = smooth(k);
        return {a.at + (b.at - a.at) * k - QPointF(0, arc * std::sin(kPi * k)), lerp(a.rot, b.rot, k), lerp(a.size, b.size, k)};
    }

    bool eat(double) override
    {
        Robot& r = robot();
        const double t = m_t;
        const Pose ground{{m_dir * kCan, 0}, 0, 1}, lap{{m_dir * at(), -7}, 0, kSize};
        // Kafaya dikince ağzı ağzına, dibi yukarıda
        const Pose tipped{{m_dir * (at() + 84), -128}, -m_dir * 96.0, kSize};
        const Pose empty{{m_dir * kAway, 0}, m_dir * 360.0, 1};
        Pose c = t < kTip ? between(ground, lap, t / kGrab, 40) : t < kThrow ? between(lap, tipped, (t - kTip) / .3, 0) : between(tipped, empty, (t - kThrow) / (kLand - kThrow), 74);
        if (t > kTip + .3 && t < kThrow) {
            c.rot += std::sin(t * 30) * 4;
            c.at += QPointF(std::sin(t * 30) * 3, 0);
        }
        m_can.at = c.at;
        m_can.rot = c.rot;
        m_can.size = c.size;
        m_can.fill = t < kTip ? 1 - .75 * clampd((t - kGrab) / (kTip - kGrab), 0, 1) : .25 * (1 - smooth((t - kTip) / .9));

        // Çöpler sırayla ağzına sıçrar; ağzı geleni karşılar, sonra çiğner
        const double b = (t - kGrab) / kEvery;
        const int landed = std::clamp(int(std::floor((t - kGrab - kFly) / kEvery)) + 1, 0, kBites);
        while (m_bitten < landed) {
            ++m_bitten;
            bite();
            r.squashImpulse(.35);
        }
        if (t < kTip) {
            const double next = kGrab + kFly + kEvery * m_bitten - t;
            m_open = m_bitten < kBites && next < .13 ? 1 : b > 0 ? .25 : 0;
        } else if (t < kThrow) { // son kalan
            m_open = 1;
            if (m_gulps < 3 && t > kTip + .34 + .26 * m_gulps) {
                ++m_gulps;
                bite();
            }
        } else {
            m_open = t < kThrow + .12 ? .5 : 0;
        }
        const double back = smooth((t - kTip) / .25) * (1 - smooth((t - kThrow) / .2));
        pet->setLean(-m_dir * 7 * back);
        if (back > .1)
            pet->glance({m_dir * .7, .5}, .1);
        r.heldSide = m_dir;
        r.armAngle = 150;
        r.armPose = back;
        r.hug = t < kTip ? smooth(t / kGrab) : 0;
        if (t > kLand && !m_landed) {
            m_landed = true;
            m_can.rot = 0;
            m_canV = 5;
            sfx(Sound::Fx::Bonk, 1.3, .6);
        }
        if (m_landed)
            m_can.rot = std::sin((t - kLand) * 16) * 9 * std::exp(-(t - kLand) * 5);
        return t > kLand + .35;
    }

    void extras(QPainter& p) const override
    {
        if (m_st != St::Eat)
            return;
        const double t = m_t;
        const auto mitt = [&p](QPointF c, double turn) {
            p.save();
            p.translate(c);
            p.rotate(turn);
            fillStroke(p, roundRect(-7, -8, 14, 16, 7), vgrad(-8, 8, QColor(0xFF, 0xC4, 0x52), QColor(0xE5, 0x8A, 0x00)), 2.2);
            p.restore();
        };
        if (t > kGrab * .8 && t < kTip + .08)
            for (int s : {-1, 1})
                mitt(m_can.at + QPointF(s * 32.5, -34), s * 10);
        for (int i = 0; i < kBites; ++i) {
            const double u = (t - kGrab - kEvery * i) / kFly;
            if (u <= 0 || u >= 1)
                continue;
            const int s = i % 2 ? 1 : -1;
            const QPointF from = m_can.at + QPointF(s * 17.0, -Can::kHigh * kSize - 8), to = mouth();
            const double k = 1 - .62 * smooth((u - .45) / .55);
            p.save();
            p.translate(lerp(from.x(), to.x(), u * u) + s * 46 * std::sin(kPi * u), lerp(from.y(), to.y(), u) - 34 * std::sin(kPi * u));
            p.rotate(s * 260 * u);
            p.scale(k, k);
            paintJunk(p, i % kJunks);
            p.restore();
        }
    }

    int m_bitten = 0, m_gulps = 0;
    bool m_landed = false;
};

class BadgerEating final : public Eating {
public:
    using Eating::Eating;

private:
    static constexpr double kCan = 262, kSeat = 122;
    static constexpr double kDip = .28, kStuck = 1.95, kPop = 3.5, kLand = 4.05;

    double reach() const override { return kCan + 70; }
    double canAt() const override { return kCan; }
    double seat() const override { return kSeat; }
    bool behind() const override { return true; }

    bool eat(double dt) override
    {
        Robot& r = robot();
        const double t = m_t;
        r.digging = t < kStuck;
        if (t < kStuck) { // kafası içeride, eşeler
            const double hard = smooth((t - kDip) / .2);
            m_can.rot = std::sin(t * 23) * 5 * hard;
            m_can.at = {m_dir * kCan + std::sin(t * 31) * 2.5 * hard, -std::max(0.0, std::sin(t * 23)) * 4 * hard};
            m_can.fill = 1 - .9 * clampd((t - kDip) / (kStuck - kDip), 0, 1);
            if (t > kDip + .14 * m_thrown + .1 && m_thrown < 9) {
                if (m_thrown % 2 == 0)
                    bite();
                else
                    toss(m_thrown % kJunks, m_can.at + QPointF(0, -Can::kHigh - 10), {-m_dir * rnd(-150, 130), rnd(-430, -300)});
                ++m_thrown;
            }
        } else if (t < kPop) { // kova kafasında kaldı
            m_can.fill = 0;
            if (m_kick == 0) {
                m_kick = 1;
                sfx(Sound::Fx::Oh, .8);
                r.beast.shakeT = kPop - kStuck - .3;
            }
            if (m_kick < 3 && t > kStuck + .55 + .45 * (m_kick - 1)) { // zıplayıp silkelenir
                ++m_kick;
                pet->jump(.22);
                sfx(Sound::Fx::Bop, 1.3 + .1 * m_kick, .7);
            }
            pet->glance({m_dir * .8, std::sin(t * 13) * .9}, .1);
        } else {
            if (!m_off) {
                m_off = true;
                m_from = m_can = worn();
                sfx(Sound::Fx::Pop, .8);
                feel(Mood::Surprised, .5);
                spray(6, QColor(0xF2, 0xDC, 0xA8), 200, 60);
            }
            m_peel = t > kPop + .14;
            const double u = std::min(1.0, (t - kPop) / (kLand - kPop));
            m_can.at = {lerp(m_from.at.x(), m_dir * (kCan + 20), u), lerp(m_from.at.y(), 0, u * u) - 110 * std::sin(kPi * u)};
            m_can.rot = lerp(m_from.rot, m_dir * 360.0, u);
            if (u >= 1) {
                if (!m_landed) {
                    m_landed = true;
                    m_canV = 5;
                    sfx(Sound::Fx::Bonk, 1.3, .6);
                }
                m_can.rot = std::sin((t - kLand) * 16) * 9 * std::exp(-(t - kLand) * 5);
            }
            m_open = t > kPop + .25 && t < kPop + .85 ? .3 + .3 * std::sin(t * 24) : 0; // ağzındakini çiğner
            m_belly = std::min(1.0, m_belly + dt * 1.2);
        }
        return t > kLand + .45;
    }

    // Kafasındaki kova: ağzı ensesinde, dibi burnunun ucunda. Zıplarken geride kalmasın diye çizilirken hesaplanır.
    Can worn() const
    {
        const Robot& r = pet->robot();
        const QPointF a = aim(), at = own(r.character().grip(r)) + a * 18, ground(m_dir * kCan, 0);
        const double k = smooth((m_t - kStuck) / .22);
        Can c = m_can;
        c.at = ground + (at - ground) * k;
        c.rot = (std::atan2(-a.x(), a.y()) * 180 / kPi + std::sin(m_t * 27) * 7) * k;
        return c;
    }
    Can shown() const override { return m_st == St::Eat && m_t >= kStuck && !m_off ? worn() : m_can; }

    void extras(QPainter& p) const override
    {
        if (!m_peel)
            return;
        const Robot& r = pet->robot();
        const QPointF h = own(r.character().headPoint(r)), a = aim();
        const double turn = std::atan2(a.y(), a.x()) * 180 / kPi;
        p.save();
        p.translate(h);
        p.rotate(m_dir > 0 ? turn : turn - 180);
        p.translate(m_dir * 3, -33);
        p.rotate(-m_dir * 14);
        paintJunk(p, Peel);
        p.restore();
    }

    int m_thrown = 0, m_kick = 0;
    bool m_off = false, m_landed = false;
    Can m_from;
};

// ---------------------------------------------------------------- belleği koklama

// Dik duran USB bellek, dibinin ortası (0,0)
void paintStick(QPainter& p, const QColor& col, double light)
{
    fillStroke(p, roundRect(-13, -92, 26, 28, 2.5), vgrad(-92, -64, QColor(0xF4, 0xF8, 0xFB), QColor(0xA9, 0xB6, 0xC2)), 2.8);
    for (int s : {-1, 1})
        p.fillPath(roundRect(s * 5.5 - 2.6, -86, 5.2, 7, 1), QColor(0x33, 0x42, 0x50));
    fillStroke(p, roundRect(-20, -67, 40, 67, 9), vgrad(-67, 0, col.lighter(122), col), 3);
    p.fillPath(roundRect(-15, -62, 6, 52, 3), QColor(255, 255, 255, 80));
    p.setPen(roundPen(Qt::white, 2.6)); // üç dişli USB işareti
    p.drawLine(QPointF(1, -14), QPointF(1, -44));
    p.drawPolyline(QPolygonF{{1, -20}, {-6, -27}, {-6, -33}});
    p.drawPolyline(QPolygonF{{1, -25}, {8, -31}, {8, -36}});
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::white);
    p.drawEllipse(QPointF(1, -14), 3.6, 3.6);
    p.drawEllipse(QPointF(-6, -34), 2.6, 2.6);
    p.drawRect(QRectF(5.6, -40, 4.8, 4.8));
    p.drawPolygon(QPolygonF{{-3, -43}, {5, -43}, {1, -49}});
    p.setBrush(QColor(0x7C, 0xFF, 0x9A, int(110 + 145 * light)));
    p.drawEllipse(QPointF(11, -58), 3, 3);
}

class Sniffing final : public Scene {
public:
    Sniffing(Playground* pg, int sticks, const QString& text)
        : Scene(pg), m_n(std::clamp(sticks, 1, 2)), m_text(text)
    {
    }
    std::optional<Mood> mood() const override
    {
        switch (m_st) {
        case St::Run:
        case St::Smell: return Mood::Happy;
        case St::Inhale: return Mood::Surprised;
        default: return Mood::Laugh;
        }
    }

private:
    enum class St { Run, Smell, Inhale, Sneeze };
    static constexpr double kStick = 330;

    double reach() const override { return kStick + 90; }
    double seat() const { return kStick - (animal() ? 178 : 112); }
    void opened() override
    {
        robot().beast.turnTo = m_dir;
        pet->glance({m_dir * 1.0, .2}, .6);
        sfx(Sound::Fx::Sprout, 1.2);
    }
    void enter(St s)
    {
        m_st = s;
        m_t = 0;
    }

    bool act(double dt) override
    {
        Robot& r = robot();
        drift(dt);
        m_age += dt;
        switch (m_st) {
        case St::Run:
            if (m_age < .3)
                break;
            pet->setSpeed(2.2);
            if (pet->walkOnGround(m_x0 + m_dir * seat() * S)) {
                pet->setSpeed(1);
                enter(St::Smell);
            } else if (m_t > 5) {
                return true;
            }
            break;
        case St::Smell: {
            const double in = smooth(m_t / .25);
            low(in);
            pet->setLean(m_dir * (animal() ? 0 : 7) * in);
            pet->glance({m_dir * .9, .9}, .1);
            if (m_sniffs < 3 && m_t > .2 + .36 * m_sniffs) {
                ++m_sniffs;
                sfx(Sound::Fx::Sniff, .95 + .07 * m_sniffs);
                r.squashImpulse(-.7);
            }
            if (m_t > 1.35)
                enter(St::Inhale);
            break;
        }
        case St::Inhale: { // ha… haa…
            const double k = smooth(m_t / .4);
            low(1 - k);
            if (m_t < dt * 1.5)
                sfx(Sound::Fx::Sneeze); // hapşu, sesin .4'üncü saniyesinde
            pet->setLean(-m_dir * 9 * k);
            pet->glance({m_dir * .3, -1}, .1);
            m_open = .75 * k;
            if (m_t > .4) {
                enter(St::Sneeze);
                r.squashImpulse(2.2);
                r.antennaKick(-m_dir * 12);
                r.beast.shakeT = .35;
                spray(16, QColor(0x9F, 0xD8, 0xF5), 520, 20);
                blow(6, 460, 13);
                if (!m_text.isEmpty())
                    say(m_text, 3500);
            }
            break;
        }
        case St::Sneeze:
            pet->setLean(m_dir * 9 * (1 - smooth((m_t - .1) / .45)));
            pet->glance({m_dir * .6, m_t < .35 ? .9 : 0.0}, .6);
            m_open = m_t < .22 ? 1 : 0;
            if (m_t > 1.7)
                return true;
            break;
        }
        return false;
    }
    void low(double k) // hayvan burnunu yere indirir
    {
        if (animal())
            robot().beast.low = std::max(robot().beast.low, k);
    }

    void draw(QPainter& p, bool front) const override
    {
        if (!front) {
            static const QColor cols[] = {QColor(0x2F, 0x8F, 0xE0), QColor(0xE8, 0x6A, 0x3C)};
            const double blown = m_st == St::Sneeze ? m_t : 0;
            for (int i = m_n - 1; i >= 0; --i) {
                const double u = clampd((m_age - .12 * i) / .32, 0, 1), k = easeOutBack(u);
                if (u <= 0)
                    continue;
                // Hapşırıkla geriye kayar, sallanıp durur
                const double swing = std::exp(-blown * 2.6) * std::sin(blown * 13) * 24 * std::min(1.0, blown * 6);
                p.save();
                p.translate(m_dir * (kStick + i * 50 + 26 * smooth(blown / .3)), 0);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(15, 25, 35, 50));
                p.drawEllipse(QPointF(0, 1), 24 * k, 4);
                p.translate((swing > 0 ? 18 : -18), 0); // alt köşesinin üstünde devrilir
                p.rotate(swing + m_dir * (i ? 7 : 0));
                p.translate((swing > 0 ? -18 : 18), 0);
                p.scale(k, k);
                paintStick(p, cols[i], .5 + .5 * std::sin(m_age * 11 + i));
                p.restore();
            }
            return;
        }
        if (m_st == St::Smell) { // koku kıvrıla kıvrıla burnuna gider
            const QPointF nose = mouth(), from(m_dir * kStick, -78);
            for (int i = 0; i < 3; ++i) {
                const double u = std::fmod(m_t * 1.5 + i / 3.0, 1.0);
                QPainterPath w;
                for (int j = 0; j <= 14; ++j) {
                    const double v = clampd(u + (j / 14.0 - .5) * .34, 0, 1);
                    const QPointF q = from + (nose - from) * v + QPointF(0, std::sin(v * 13 + i * 2) * 6 * (1 - v) - 16 * std::sin(kPi * v) + (i - 1) * 9 * (1 - v));
                    j ? w.lineTo(q) : w.moveTo(q);
                }
                const double a = std::sin(kPi * u) * smooth(m_t / .2);
                p.strokePath(w, roundPen(QColor(23, 34, 42, int(120 * a)), 5));
                p.strokePath(w, roundPen(QColor(255, 255, 255, int(235 * a)), 2.8));
            }
        }
        paintPuffs(p, m_puffs, QColor(0xF4, 0xFA, 0xFF, 215), QColor(0x7D, 0x93, 0xA8, 190));
        for (const Bit& b : m_bits)
            b.paint(p);
    }

    int m_n;
    QString m_text;
    St m_st = St::Run;
    int m_sniffs = 0;
    double m_age = 0;
};

} // namespace

std::unique_ptr<Playground::Activity> makeMeal(Playground* pg, std::shared_ptr<Meal> meal)
{
    if (pg->pet()->robot().character().animal())
        return std::make_unique<BadgerEating>(pg, std::move(meal));
    return std::make_unique<RobotEating>(pg, std::move(meal));
}

std::unique_ptr<Playground::Activity> makeSniff(Playground* pg, int sticks, const QString& text)
{
    return std::make_unique<Sniffing>(pg, sticks, text);
}
