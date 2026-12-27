#include "HealthPlay.h"
#include "PlayCore.h"

#include <QRadialGradient>
#include <utility>

using namespace PlayKit;

namespace {

const QColor kSpark(0xFF, 0xF4, 0xB0), kSparkLo(0xF5, 0xA6, 0x00), kGood(0x3F, 0xC4, 0x6B), kBad(0xE8, 0x4B, 0x4B), kGrey(0x93, 0xA1, 0xAE);

double noise(double a, double b)
{
    const double v = std::sin(a * 127.1 + b * 311.7) * 43758.5453;
    return v - std::floor(v);
}

// c'nin çevresine saçılan zikzak şimşekler
void paintSparks(QPainter& p, QPointF c, double r0, double r1, int n, double seed, double line = 2.4)
{
    QPainterPath path;
    for (int i = 0; i < n; ++i) {
        const double a = 2 * kPi * (i + .7 * noise(i, seed)) / n, len = r1 * (.65 + .35 * noise(i + 9, seed));
        const QPointF d(std::cos(a), std::sin(a)), side(-d.y(), d.x());
        path.moveTo(c + d * r0);
        for (int k = 1; k <= 3; ++k)
            path.lineTo(c + d * lerp(r0, len, k / 3.0) + side * (k == 3 ? 0 : (k % 2 ? 1 : -1) * (len - r0) * .2));
    }
    p.setBrush(Qt::NoBrush);
    p.strokePath(path, roundPen(kSparkLo, line * 2));
    p.strokePath(path, roundPen(kSpark, line));
}

void paintGlow(QPainter& p, QPointF c, double r, const QColor& colour, double alpha)
{
    QRadialGradient g(c, r);
    QColor in = colour, out = colour;
    in.setAlphaF(float(clampd(alpha, 0, 1)));
    out.setAlpha(0);
    g.setColorAt(0, in);
    g.setColorAt(1, out);
    p.fillRect(QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r), g);
}

void paintCord(QPainter& p, const QPainterPath& path, const QColor& c)
{
    p.setBrush(Qt::NoBrush);
    p.strokePath(path, roundPen(kOutline, 9.5));
    p.strokePath(path, roundPen(c, 5.6));
    p.save();
    p.translate(-.7, -1.3);
    p.strokePath(path, roundPen(QColor(255, 255, 255, 70), 1.5));
    p.restore();
}

QPainterPath boltPath(double s) // ortası (0,0), boyu 2s
{
    QPainterPath b;
    b.moveTo(.18 * s, -s);
    b.lineTo(-.58 * s, .16 * s);
    b.lineTo(-.06 * s, .16 * s);
    b.lineTo(-.2 * s, s);
    b.lineTo(.58 * s, -.22 * s);
    b.lineTo(.08 * s, -.22 * s);
    b.closeSubpath();
    return b;
}

void shadowAt(QPainter& p, double x, double w)
{
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(15, 25, 35, 50));
    p.drawEllipse(QPointF(x, 0), w, 4.5);
}

// Oyunların ortak yanı: sahnenin iki penceresi (arkası ve önü), yerine yürüme, toplanma. Ölçüler robot biriminde: yer 0,
// yukarısı eksi, x durduğu yerden ölçülür; m_dir eşyanın durduğu yan.
class Stage : public Playground::Activity {
public:
    using Activity::Activity;

    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->bedState() != PetWindow::Bed::None)
            return false;
        const QRect a = pet->screenArea();
        if (a.width() < (ahead() + behind()) * S)
            return false;
        m_G = a.bottom() + 1;
        m_dir = a.right() - fx() > fx() - a.left() ? 1 : -1;
        const double l = (m_dir > 0 ? behind() : ahead()) * S, r = (m_dir > 0 ? ahead() : behind()) * S;
        m_x0 = clampd(fx(), a.left() + l, a.right() - r);
        for (PropWindow** w : {&m_back, &m_front}) {
            *w = makeWindow();
            (*w)->setArea(QRectF(m_x0 - l, m_G - kTall * S, l + r, (kTall + 6) * S));
        }
        m_back->paintFn = [this](QPainter& p) { scene(p, false); };
        m_front->paintFn = [this](QPainter& p) { scene(p, true); };
        return true;
    }
    void stop() override
    {
        if (!m_going || m_fade < 1)
            return;
        if (m_wait) // sahne daha açılmadı
            m_fade = 0;
        m_going = false;
    }
    bool done() const override { return m_fade <= 0; }

    void step(double dt) override
    {
        if (pet->mode() == PetWindow::Mode::Drag)
            stop();
        m_t += dt;
        if (m_wait) {
            if (m_going && m_t > 12) {
                m_going = false;
                m_fade = 0;
            } else if (m_going && pet->walkOnGround(m_x0)) {
                m_wait = false;
                m_t = 0;
                if (robot().character().animal())
                    robot().beast.turnTo = m_dir;
                m_back->want(true);
                m_front->want(true);
                m_front->raise();
                opened();
            }
            return;
        }
        m_time += dt;
        m_pop = std::min(1.0, m_pop + dt / .45);
        if (m_going && act(dt))
            m_going = false;
        if (!m_going) {
            Robot& r = robot();
            m_fade = std::max(0.0, m_fade - dt / .45);
            pet->setLean(0);
            r.armPose = std::min(r.armPose, smooth(m_fade));
            r.beast.flat = std::min(r.beast.flat, smooth(m_fade));
        }
        m_back->update();
        m_front->update();
    }

protected:
    static constexpr double kTall = 300;

    virtual double ahead() const = 0; // m_dir yönünde ve arkasında kapladığı yer
    virtual double behind() const = 0;
    virtual void opened() {}
    virtual bool act(double dt) = 0;  // bitince true
    virtual void draw(QPainter& p, bool front) const = 0;

    bool animal() const { return pet->robot().character().animal(); }
    // Ağzının yeri
    QPointF mouth() const
    {
        const Robot& r = pet->robot();
        const QPointF at((pet->feet().x() - m_x0) / S, (pet->feet().y() - m_G) / S);
        if (animal())
            return at + r.character().grip(r);
        const Look v = r.look();
        QTransform t;
        t.rotate(r.lean);
        t.translate(0, Body::kHeadY);
        t.rotate(v.f.tilt + v.gaze.x() * 3);
        return at + t.map(QPointF(v.gaze.x() * 6, -40 + v.gaze.y() * 4));
    }
    // armPose'daki elinin yeri (yalnızca iki ayaklı)
    QPointF hand(int side) const
    {
        const double a = pet->robot().armAngle * kPi / 180;
        QTransform t;
        t.rotate(pet->robot().lean);
        return t.map(QPointF(side * (Body::kShoulderX + Body::kArm * std::sin(a)), Body::kShoulderY + Body::kArm * std::cos(a)));
    }
    void paintHand(QPainter& p, QPointF at) const // kablonun üstüne kapanan parmaklar
    {
        fillStroke(p, circle(at, 8.5), vgrad(at.y() - 9, at.y() + 9, QColor(0xFF, 0xC4, 0x52), QColor(0xE5, 0x8A, 0x00)), 2.4);
    }
    void arm(double want, double angle, double dt)
    {
        Robot& r = robot();
        r.heldSide = m_dir;
        r.armPose += (want - r.armPose) * (1 - std::exp(-dt * 10));
        r.armAngle += (angle - r.armAngle) * (1 - std::exp(-dt * 12));
    }

    PropWindow *m_back = nullptr, *m_front = nullptr;
    int m_dir = 1;
    double m_G = 0, m_x0 = 0, m_t = 0, m_time = 0, m_fade = 1, m_pop = 0; // m_t: bu bölümün, m_time: sahnenin süresi

private:
    void scene(QPainter& p, bool front) const
    {
        p.translate(m_x0, m_G);
        p.scale(S, S);
        p.setOpacity(smooth(m_fade));
        draw(p, front);
    }
    bool m_wait = true, m_going = true;
};

// ---------------------------------------------------------------- fişten yemek

class Feast final : public Stage {
public:
    Feast(Playground* pg, std::shared_ptr<double> fed)
        : Stage(pg), m_fed(std::move(fed))
    {
    }
    std::optional<Mood> mood() const override { return m_st == St::Full ? Mood::Laugh : Mood::Happy; }

private:
    enum class St { Come, Eat, Burp, Full };
    static constexpr int kBites = 7;

    double box() const { return animal() ? 232 : 170; } // prizin yeri
    double ahead() const override { return box() + 50; }
    double behind() const override { return animal() ? 190 : 125; }
    void enter(St s)
    {
        m_st = s;
        m_t = 0;
    }
    void opened() override { sfx(Sound::Fx::Sprout, .9); }

    bool act(double dt) override
    {
        Robot& r = robot();
        m_gulp *= std::exp(-dt * 7);
        for (double& u : m_waves)
            u += dt / .75;
        while (!m_waves.empty() && m_waves.front() >= 1) { // ağzına vardı
            m_waves.erase(m_waves.begin());
            *m_fed = std::min(1.0, *m_fed + 1.0 / kBites);
            m_gulp = 1;
            m_seed += 1;
            r.squashImpulse(.9);
            r.antennaKick(m_dir * 1.4);
            sfx(Sound::Fx::Slurp, .95 + .5 * *m_fed, .55);
        }
        switch (m_st) {
        case St::Come:
            pet->glance({m_dir * .75, m_t < .5 ? .7 : .1}, .2);
            m_reach = smooth((m_t - .35) / .75);
            arm(m_t > .7 ? 1 : 0, 104, dt);
            if (m_t > 1.2) {
                enter(St::Eat);
                sfx(Sound::Fx::Pop, .8);
                m_gulp = 1;
            }
            break;
        case St::Eat:
            // Çiğner: başı aşağı yukarı
            pet->glance({m_dir * .35, .25 + .45 * std::sin(m_t * 9)}, .2);
            arm(1, 104 + 10 * m_gulp, dt);
            if (m_sent < kBites && m_t > .15 + m_sent * .46) {
                m_waves.push_back(0);
                ++m_sent;
            }
            if (*m_fed >= .999 && m_t > 1) {
                *m_fed = 1;
                enter(St::Burp);
                sfx(Sound::Fx::Pop, 1.2);
            }
            break;
        case St::Burp:
            m_reach = 1 - smooth(m_t / .4);
            arm(0, 60, dt);
            pet->glance({m_dir * .2, -.7}, .2);
            pet->setLean(-m_dir * 4 * smooth(m_t / .4) * (1 - smooth((m_t - .8) / .2)));
            if (m_t > .75 && m_burp <= 0) {
                m_burp = .001;
                r.squashImpulse(-2.2);
                sfx(Sound::Fx::Grumble, 1.25, .7);
            }
            if (m_t > 1.35) {
                enter(St::Full);
                pet->setLean(0);
                sfx(Sound::Fx::Tada);
                feel(Mood::Laugh, 2);
                r.wave(1.2);
                if (animal())
                    pet->jump(.3);
            }
            break;
        case St::Full:
            if (m_t > 1.5 && pet->mode() == PetWindow::Mode::Ground)
                return true;
            break;
        }
        if (m_burp > 0)
            m_burp += dt / .6;
        return false;
    }

    QPainterPath cord(QPointF* tip) const
    {
        const QPointF from(m_dir * (box() - 24), -17), bed(m_dir * (box() - 58), -6);
        const QPointF end = from + (bed - from) * std::min(1.0, m_reach * 4) + (mouth() - bed) * m_reach
            + QPointF(std::sin(m_time * 15) * 9 * std::sin(kPi * m_reach), 0);
        QPainterPath path(from);
        const double hold = animal() ? 0 : smooth((m_reach - .75) / .25) * std::min(1.0, pet->robot().armPose * 1.2);
        const double sag = 30 * m_reach;
        if (hold > .02) { // elinden geçip ağzına
            const QPointF h = hand(m_dir), w = QPointF((from.x() + end.x()) / 2, -14) * (1 - hold) + h * hold;
            path.cubicTo(from + QPointF(-m_dir * 34, sag * .5), w + QPointF(m_dir * 14, 30), w);
            path.cubicTo(w + QPointF(-m_dir * 9, -22), end + QPointF(m_dir * 40, 20), end);
        } else {
            path.cubicTo(from + QPointF(-m_dir * 30, sag * .55), end + QPointF(m_dir * (14 + 14 * m_reach), 34 * m_reach + 4), end);
        }
        *tip = end;
        return path;
    }

    void draw(QPainter& p, bool front) const override
    {
        if (!front) {
            socket(p);
            return;
        }
        QPointF tip;
        const QPainterPath path = cord(&tip);
        if (m_reach > .01) {
            for (const double u : m_waves)
                paintGlow(p, path.pointAtPercent(clampd(u, 0, 1)), 20, kSpark, .9);
            paintCord(p, path, QColor(0x3C, 0x4A, 0x57));
            for (const double u : m_waves) { // içinden geçen lokmalar kabloyu şişirir
                const double at = clampd(u, 0, 1), s = 1 - .35 * smooth((at - .85) / .15);
                fillStroke(p, circle(path.pointAtPercent(at), 8.5 * s), QColor(0xFF, 0xC8, 0x2E), 2.4);
                p.fillPath(circle(path.pointAtPercent(at) + QPointF(-1.5, -2), 3.6 * s), kSpark);
            }
            plug(p, path, tip);
            if (!animal() && pet->robot().armPose > .8 && m_reach > .9)
                paintHand(p, hand(m_dir));
        }
        if (m_gulp > .12 && m_st == St::Eat) {
            paintGlow(p, tip, 34, kSpark, .75 * m_gulp);
            paintSparks(p, tip, 9, 15 + 15 * (1 - m_gulp), 6, m_seed + std::floor(m_time * 16), 2);
        }
        if (m_burp > 0 && m_burp < 1) { // elektrikli geğirti
            const double u = smooth(m_burp);
            const QPointF c = mouth() + QPointF(m_dir * 46 * u, -12 * u);
            p.save();
            p.setOpacity(p.opacity() * (1 - u));
            p.strokePath(circle(c, 8 + 20 * u), roundPen(kSpark, 4 * (1 - u) + 1));
            paintSparks(p, c, 5 + 8 * u, 16 + 26 * u, 7, std::floor(m_time * 14));
            p.restore();
        }
    }

    void plug(QPainter& p, const QPainterPath& path, QPointF tip) const
    {
        const QPointF back = path.pointAtPercent(.95), d = tip - back;
        p.save();
        p.translate(tip);
        p.rotate(std::atan2(d.y(), d.x()) * 180 / kPi);
        const double in = smooth((m_reach - .9) / .1); // uçları ağzında
        for (int s : {-1, 1})
            fillStroke(p, roundRect(-2, s * 4 - 1.7, 11 * (1 - in) + 2, 3.4, 1.2), QColor(0xD6, 0xDE, 0xE5), 1.6);
        fillStroke(p, roundRect(-17, -8.5, 17, 17, 5), vgrad(-9, 9, QColor(0x5B, 0x6B, 0x7A), QColor(0x33, 0x3F, 0x4A)), 2.4);
        p.restore();
    }

    void socket(QPainter& p) const
    {
        const double pop = easeOutBack(m_pop), x = m_dir * box(), jolt = m_st == St::Eat ? m_gulp : 0;
        p.save();
        p.translate(x, 0);
        p.scale(pop, pop);
        shadowAt(p, 0, 32);
        fillStroke(p, roundRect(-24, -52, 48, 52, 9), vgrad(-52, 0, QColor(0xFB, 0xFC, 0xFD), QColor(0xC3, 0xCF, 0xD9)), 3);
        p.fillPath(roundRect(-19, -48, 38, 4, 2), QColor(255, 255, 255, 200));
        fillStroke(p, circle({0, -28}, 14), vgrad(-42, -14, QColor(0x46, 0x55, 0x63), QColor(0x27, 0x32, 0x3C)), 2.4);
        p.save();
        p.translate(0, -28);
        p.scale(1 + .15 * jolt, 1 + .15 * jolt);
        fillStroke(p, boltPath(10), QColor(0xFF, 0xC8, 0x2E), 1.6);
        p.restore();
        // Üstünde doldukça yükselen pil
        const double fed = *m_fed, full = m_st == St::Full ? 1 : 0;
        p.translate(0, -84 + std::sin(m_time * 3) * 2.5 - 5 * std::sin(kPi * clampd(m_t / .35, 0, 1)) * full);
        p.scale(1 + .08 * jolt + .1 * full, 1 + .08 * jolt + .1 * full);
        if (full > 0)
            paintGlow(p, {0, 0}, 50, kGood, .55);
        fillStroke(p, roundRect(29, -7, 7, 14, 3), QColor(0xC3, 0xCF, 0xD9), 2.4);
        fillStroke(p, roundRect(-31, -17, 61, 34, 8), QColor(0x27, 0x32, 0x3C), 3);
        const QColor c = fed < .35 ? kBad : fed < .7 ? QColor(0xFF, 0xB0, 0x2E) : kGood;
        const double w = 51 * (.1 + .9 * fed);
        if (fed > .05 || std::fmod(m_time, .7) < .4) // boşken yanıp söner
            p.fillPath(roundRect(-26, -12, w, 24, 4), vgrad(-12, 12, c.lighter(125), c));
        p.fillPath(roundRect(-24, -10, std::max(0.0, w - 4), 5, 2.5), QColor(255, 255, 255, 80));
        if (full > 0) {
            QPainterPath tick;
            tick.moveTo(-9, 0);
            tick.lineTo(-2, 7);
            tick.lineTo(11, -7);
            p.strokePath(tick, roundPen(kOutline, 7));
            p.strokePath(tick, roundPen(Qt::white, 3.6));
        }
        p.restore();
    }

    std::shared_ptr<double> m_fed;
    St m_st = St::Come;
    std::vector<double> m_waves; // kabloda ağzına doğru giden lokmalar, 0..1
    int m_sent = 0;
    double m_reach = 0, m_gulp = 0, m_seed = 0, m_burp = 0;
};

// ---------------------------------------------------------------- serinleme

class Cooling final : public Stage {
public:
    using Stage::Stage;
    std::optional<Mood> mood() const override { return m_t > 1.6 ? Mood::Happy : Mood::Calm; }
    void stop() override
    {
        if (m_t < kOff)
            m_t = kOff;
        Stage::stop();
    }

private:
    static constexpr double kOff = 5.6; // yelpaze kapanır, vantilatör durur
    struct Drop {
        QPointF p, v;
        double t, r;
    };

    double ahead() const override { return animal() ? 270 : 150; }
    double behind() const override { return animal() ? 200 : 150; }
    void opened() override { sfx(Sound::Fx::Sigh, 1, .7); }

    bool act(double dt) override
    {
        Robot& r = robot();
        const bool on = m_t < kOff;
        m_open += ((on && m_t > .55 ? 1 : 0) - m_open) * (1 - std::exp(-dt * (animal() ? 4 : 11)));
        m_spin += dt * 1500 * m_open;
        if (animal()) {
            r.beast.flat = .82 * smooth((m_t - .25) / .5) * (1 - smooth((m_t - kOff - .1) / .45));
            pet->glance({m_dir * .6, .1 + .12 * std::sin(m_t * 2)}, .2);
        } else {
            arm(m_t < kOff + .35 ? 1 : 0, 114 + 9 * std::sin(m_t * 13) * m_open, dt);
            pet->glance({m_dir * .3, -.15}, .2);
            pet->setLean(-m_dir * 2.5 * m_open);
        }
        if (!m_snapped && m_t > .55) {
            m_snapped = true;
            sfx(Sound::Fx::Whoosh, 1.3, .5);
        }
        if (m_open > .5 && (m_dropT -= dt) <= 0) { // terini savurur
            m_dropT = rnd(.1, .24);
            const QPointF from = animal() ? mouth() + QPointF(-m_dir * rnd(18, 40), -rnd(16, 34)) : QPointF(-m_dir * rnd(40, 84), -rnd(150, 225));
            m_drops.push_back({from, {-m_dir * rnd(110, 230), -rnd(40, 130)}, 0, rnd(3.4, 6)});
        }
        for (Drop& d : m_drops) {
            d.t += dt;
            d.v.ry() += 620 * dt;
            d.p += d.v * dt;
        }
        m_drops.erase(std::remove_if(m_drops.begin(), m_drops.end(), [](const Drop& d) { return d.t > .75 || d.p.y() > -2; }), m_drops.end());
        if (m_t > kOff && !m_shut) {
            m_shut = true;
            sfx(Sound::Fx::Pop, 1.2, .7);
        }
        return m_t > kOff + .6;
    }

    void draw(QPainter& p, bool front) const override
    {
        if (!front) {
            if (animal())
                machine(p);
            return;
        }
        for (const Drop& d : m_drops) {
            p.save();
            p.translate(d.p);
            p.rotate(std::atan2(d.v.y(), d.v.x()) * 180 / kPi + 90);
            p.setOpacity(p.opacity() * std::min(1.0, (.75 - d.t) * 5));
            QPainterPath drop;
            drop.moveTo(0, -1.7 * d.r);
            drop.cubicTo(.4 * d.r, -.8 * d.r, d.r, -.3 * d.r, d.r, .25 * d.r);
            drop.cubicTo(d.r, 1.4 * d.r, -d.r, 1.4 * d.r, -d.r, .25 * d.r);
            drop.cubicTo(-d.r, -.3 * d.r, -.4 * d.r, -.8 * d.r, 0, -1.7 * d.r);
            p.fillPath(drop, vgrad(-1.7 * d.r, 1.2 * d.r, QColor(0xC9, 0xEC, 0xFF), QColor(0x56, 0xB4, 0xF2)));
            p.strokePath(drop, roundPen(QColor(0x2C, 0x6E, 0xA6), 1.1));
            p.restore();
        }
        wind(p);
        if (!animal())
            fan(p);
    }

    // Yüzüne esen rüzgâr çizgileri
    void wind(QPainter& p) const
    {
        if (m_open < .1)
            return;
        const QPointF from = animal() ? QPointF(m_dir * 186, -58) : hand(m_dir) + QPointF(-m_dir * 6, -50);
        const QPointF to = animal() ? QPointF(m_dir * 84, -40) : QPointF(-m_dir * 92, -176);
        for (int i = 0; i < 4; ++i) {
            const double u = std::fmod(m_time * 1.5 + i * .27, 1.0), off = (i - 1.5) * (animal() ? 17 : 21);
            const auto at = [&](double k) { return from + (to - from) * k + QPointF(0, off + std::sin(k * 7 + i) * 5); };
            QPainterPath line(at(u * .8));
            for (int k = 1; k <= 6; ++k)
                line.lineTo(at(u * .8 + k * .038));
            p.strokePath(line, roundPen(QColor(255, 255, 255, int(200 * m_open * std::sin(kPi * u))), 3));
        }
    }

    void fan(QPainter& p) const
    {
        const double show = std::min(1.0, pet->robot().armPose * 1.3);
        if (show < .3)
            return;
        constexpr int ribs = 9;
        constexpr double in = 23, out = 70;
        const double half = 5 + 58 * m_open, swing = 20 * std::sin(m_t * 13 - .6) * m_open;
        p.save();
        p.translate(hand(m_dir));
        p.scale(show, show);
        p.rotate(m_dir * (17 + swing));
        const auto at = [&](double k, double r) { // k: -1..1
            const double a = k * half * kPi / 180;
            return QPointF(std::sin(a) * r, -std::cos(a) * r);
        };
        QPainterPath rim(at(-1, in));
        for (int i = 0; i <= 24; ++i)
            rim.lineTo(at(i / 12.0 - 1, out + (i % 2 ? 1.6 : -1.2) * m_open));
        for (int i = 24; i >= 0; --i)
            rim.lineTo(at(i / 12.0 - 1, in));
        rim.closeSubpath();
        for (int i = 0; i < ribs; ++i)
            p.strokePath([&] {
                QPainterPath rib(at(2.0 * i / (ribs - 1) - 1, -7));
                rib.lineTo(at(2.0 * i / (ribs - 1) - 1, in + 4));
                return rib;
            }(), roundPen(i == 0 || i == ribs - 1 ? kWoodLo : kWood, 4));
        QRadialGradient paper(QPointF(0, 0), out);
        paper.setColorAt(in / out, QColor(0xFF, 0xE3, 0xC2));
        paper.setColorAt(.62, QColor(0xFF, 0x9C, 0x86));
        paper.setColorAt(1, QColor(0xE8, 0x4F, 0x5C));
        p.fillPath(rim, paper);
        for (int i = 0; i < 24; ++i) { // kıvrımları
            QPainterPath fold(at(i / 12.0 - 1, in));
            fold.lineTo(at(i / 12.0 - 1, out));
            fold.lineTo(at((i + 1) / 12.0 - 1, out));
            fold.lineTo(at((i + 1) / 12.0 - 1, in));
            fold.closeSubpath();
            if (i % 2)
                p.fillPath(fold, QColor(120, 20, 40, 34));
        }
        if (m_open > .6)
            for (int i = -1; i <= 1; ++i) // üstündeki kar taneleri
                p.fillPath(circle(at(i * .56, 53), i ? 4.4 : 6), QColor(255, 255, 255, 225));
        p.strokePath(rim, roundPen(kOutline, 2.6));
        p.restore();
        paintHand(p, hand(m_dir));
    }

    void machine(QPainter& p) const
    {
        const double pop = easeOutBack(m_pop) * (1 - smooth((m_t - kOff - .15) / .4));
        if (pop <= 0)
            return;
        p.save();
        p.translate(m_dir * 212, 0);
        p.scale(-m_dir * pop, pop); // +x yüzünün baktığı yön
        shadowAt(p, 0, 34);
        const QColor shell(0x4F, 0xC3, 0xD9), shellLo(0x2B, 0x8F, 0xA8);
        fillStroke(p, roundRect(-26, -11, 52, 11, 5.5), vgrad(-11, 0, shell, shellLo), 3);
        fillStroke(p, roundRect(-5, -34, 10, 26, 3), vgrad(-34, -8, QColor(0xE6, 0xEE, 0xF3), QColor(0xB3, 0xC1, 0xCC)), 2.6);
        p.translate(0, -64);
        p.rotate(-5 + std::sin(m_time * 40) * .5 * m_open);
        fillStroke(p, roundRect(-30, -13, 30, 26, 11), vgrad(-13, 13, shell, shellLo), 3); // motoru
        QPainterPath cage;
        cage.addEllipse(QPointF(6, 0), 19, 37);
        fillStroke(p, cage, QColor(0xDD, 0xF2, 0xF7, 235), 3);
        p.save();
        p.setClipPath(cage);
        p.translate(6, 0);
        p.scale(19.0 / 37, 1);
        for (int i = 0; i < 3; ++i) {
            p.save();
            p.rotate(m_spin + i * 120);
            QPainterPath blade;
            blade.moveTo(0, 0);
            blade.cubicTo(-16, -12, -13, -32, 4, -33);
            blade.cubicTo(15, -28, 10, -10, 0, 0);
            p.fillPath(blade, QColor(0x2B, 0x8F, 0xA8, m_open > .5 ? 130 : 220));
            p.restore();
        }
        if (m_open > .5)
            p.fillPath(circle({0, 0}, 32), QColor(0x4F, 0xC3, 0xD9, int(110 * m_open)));
        p.setPen(QPen(QColor(0x5C, 0x7A, 0x88), 1.6));
        p.setBrush(Qt::NoBrush);
        for (const double r : {12.0, 23.0})
            p.drawEllipse(QPointF(0, 0), r, r);
        for (int i = 0; i < 8; ++i)
            p.drawLine(QPointF(0, 0), QPointF(std::cos(i * kPi / 4) * 37, std::sin(i * kPi / 4) * 37));
        p.restore();
        fillStroke(p, circle({7, 0}, 5), QColor(0xFF, 0xB0, 0x2E), 2);
        p.restore();
    }

    double m_open = 0, m_spin = 0, m_dropT = 0;
    bool m_snapped = false, m_shut = false;
    std::vector<Drop> m_drops;
};

// ---------------------------------------------------------------- internet kablosu

class Mending final : public Stage {
public:
    Mending(Playground* pg, std::shared_ptr<Repair> repair)
        : Stage(pg), m_repair(std::move(repair))
    {
        if (m_repair->back)
            m_st = St::Joy;
    }
    std::optional<Mood> mood() const override
    {
        if (m_st == St::Joy)
            return Mood::Laugh;
        if (m_st == St::Bite)
            return m_zap > .3 ? Mood::Dizzy : Mood::Angry;
        if (animal()) // ötekiler bakışını bir yana kilitler, başı arkasına döner
            return Mood::Calm;
        return m_st == St::Rest ? Mood::Bored : Mood::Curious;
    }

private:
    enum class St { Look, Lift, Bite, Rest, Joy };

    double end() const { return animal() ? 218 : 172; } // modemin ve duvar prizinin uzaklığı
    double ahead() const override { return end() + 64; }
    double behind() const override { return end() + 36; }
    void enter(St s)
    {
        m_st = s;
        m_t = 0;
    }
    void opened() override
    {
        if (m_st == St::Joy) {
            m_taped = true;
            cheer();
        } else {
            sfx(Sound::Fx::Oh, 1, .7);
        }
    }
    void cheer()
    {
        m_repair->cheered = true;
        enter(St::Joy);
        m_run = 0;
        m_leapt = false;
        pet->setLean(0);
        sfx(Sound::Fx::Twinkle, 1.2);
    }

    bool act(double dt) override
    {
        Robot& r = robot();
        m_zap = std::max(0.0, m_zap - dt / .5);
        m_lift += ((m_st == St::Bite || m_st == St::Lift ? 1 : 0) - m_lift) * (1 - std::exp(-dt * (m_st == St::Lift ? 8 : 6)));
        r.armBoth = true;
        switch (m_st) {
        case St::Look: // önce sönen modeme, sonra kopan uca bakar
            pet->glance(m_t < .8 ? QPointF(m_dir * .9, -.05) : QPointF(m_dir * (animal() ? .5 : .1), .9), .2);
            if (m_t > 1.6)
                enter(St::Lift);
            break;
        case St::Lift:
            arm(1, 100, dt);
            pet->glance({m_dir * .2, .5}, .2);
            if (m_t > .55) {
                enter(St::Bite);
                sfx(Sound::Fx::Grumble, 1.1, .7);
            }
            break;
        case St::Bite: { // çeker, çeker… hart! kıvılcım
            constexpr double every = 1.45, chomp = .85;
            const double u = m_t - m_zaps * every, pull = smooth(u / .25) * (1 - smooth((u - chomp + .08) / .08));
            m_apart = 15 * pull;
            pet->glance({m_dir * .15, .3}, .2);
            arm(1, 100 + 16 * pull, dt);
            if (animal())
                r.grab = std::max(r.grab, pull); // başını sallayıp çekiştirir
            pet->setLean(m_zap > 0 ? std::sin(m_time * 70) * 5 * m_zap : std::sin(m_time * 23) * 4 * pull);
            if (u > chomp && m_zap <= 0 && !m_bit) {
                m_bit = true;
                m_zap = 1;
                m_taped = true;
                r.squashImpulse(2);
                r.antennaKick(4);
                sfx(Sound::Fx::Bonk, 1.5, .6);
                if (m_repair->back && m_zaps > 0) {
                    cheer();
                    break;
                }
            }
            if (u >= every) {
                m_bit = false;
                ++m_zaps;
                if (m_zaps == 3) {
                    if (m_repair->back)
                        cheer();
                    else
                        enter(St::Rest);
                    sfx(Sound::Fx::Hmm, .9, .8);
                }
            }
            break;
        }
        case St::Rest: // bantladı ama gelen giden yok
            m_apart = 0;
            pet->setLean(0);
            arm(m_t > .4 && m_t < 1.5 ? 1 : 0, 72, dt);
            pet->glance({m_dir * .9, m_t < .5 ? .6 : -.05}, .2);
            if (m_repair->back)
                cheer();
            else if (m_t > 2.4)
                return true;
            break;
        case St::Joy:
            m_apart = 0;
            m_run += dt / .7;
            pet->glance({m_dir * .6, m_run < .9 ? .4 : -.2}, .2);
            arm(0, 60, dt);
            if (m_run > .95 && !m_leapt) {
                m_leapt = true;
                sfx(Sound::Fx::Tada);
                say(QStringLiteral("İnternet geldi! 🎉"), 3000);
                feel(Mood::Laugh, 2.5);
                r.wave(1.6);
                pet->jump(.42);
            }
            if (m_t > 3 && pet->mode() == PetWindow::Mode::Ground)
                return true;
            break;
        }
        return false;
    }

    // side yanındaki yarım kablo: duvardan/modemden kopuk uca
    QPainterPath half(int side, QPointF* tip) const
    {
        const double mid = animal() ? m_dir * 96 : 0;
        const QPointF from(side * (end() - 20), -9), rest(mid + side * (m_taped ? 2 : 15), -4 - (m_taped ? 0 : 5 * std::abs(std::sin(m_time * 9 + side))));
        // Porsuk bir ucu ağzında tutar, öbürüne uzanır
        const double gap = !animal() ? 3 + m_apart : side == m_dir ? 2 + 1.7 * m_apart : -4;
        const QPointF bite = mouth() + QPointF(side * gap, 0), up = rest + (bite - rest) * m_lift;
        QPainterPath path(from);
        const double hold = animal() ? 0 : m_lift * std::min(1.0, pet->robot().armPose);
        if (hold > .05) {
            const QPointF h = hand(side), low((from.x() + rest.x()) / 2, -4), w = low * (1 - hold) + h * hold;
            path.cubicTo(from + QPointF(-side * 30, 9), w + QPointF(side * 26, 34 * hold), w);
            path.cubicTo(w + QPointF(-side * (22 - 14 * hold), -20 * hold), up + QPointF(side * 34, 16 * hold), up);
        } else {
            const double run = std::abs(up.x() - from.x());
            path.cubicTo(from + QPointF(-side * run * .45, 11), QPointF(up.x() + side * run * (.45 - .3 * m_lift), lerp(up.y(), 6, m_lift)), up);
        }
        *tip = up;
        return path;
    }

    void draw(QPainter& p, bool front) const override
    {
        if (!front) {
            wall(p);
            modem(p);
            return;
        }
        const double k = smooth(m_pop);
        const QColor blue(0x3F, 0x8C, 0xE8);
        QPointF tip[2];
        const QPainterPath a = half(-1, &tip[0]), b = half(1, &tip[1]);
        const QPointF joint = (tip[0] + tip[1]) / 2;
        p.save();
        p.setOpacity(p.opacity() * k);
        paintCord(p, a, blue);
        paintCord(p, b, blue);
        const bool open = !m_taped || m_apart > 3;
        if (open)
            for (int i : {0, 1})
                frayed(p, tip[i], (i ? b : a).pointAtPercent(.97));
        else
            tape(p, joint);
        if (!animal() && m_lift > .8 && pet->robot().armPose > .7)
            for (int s : {-1, 1})
                paintHand(p, hand(s));
        if (m_st == St::Look && std::fmod(m_time, .62) < .2) // boştaki uçlar çıtırdar
            for (int i : {0, 1})
                paintSparks(p, tip[i], 4, 17, 4, std::floor(m_time * 15) + i, 1.8);
        if (m_zap > .02) {
            paintGlow(p, joint, 74, kSpark, .9 * m_zap);
            paintSparks(p, joint, 12, 30 + 34 * (1 - m_zap * .4), 9, std::floor(m_time * 22), 3);
        }
        if (m_st == St::Joy && m_run < 1.25) { // kıvılcım iki uca koşar
            for (const QPainterPath* path : {&a, &b}) {
                const QPointF at = path->pointAtPercent(clampd(1 - m_run, 0, 1));
                paintGlow(p, at, 26, kSpark, .9);
                paintSparks(p, at, 5, 20, 6, std::floor(m_time * 20) + (path == &a), 2.2);
            }
        }
        p.restore();
        if (m_st == St::Joy && m_run >= 1) { // konfeti gibi saçılan kıvılcımlar
            const double u = clampd((m_run - 1) / 1.7, 0, 1);
            for (int i = 0; i < 22 && u < 1; ++i) {
                const double from = (i % 2 ? .75 : -.75) * m_dir * end(), out = (noise(i, 1) - .5) * 150, high = 90 + 150 * noise(i, 2);
                const QPointF at(from + out * u, -40 - high * std::sin(kPi * std::min(1.0, u * 1.05)) * (1 - .25 * u));
                p.save();
                p.translate(at);
                p.rotate(noise(i, 3) * 360 + u * 300);
                p.setOpacity(p.opacity() * std::min(1.0, (1 - u) * 3));
                fillStroke(p, boltPath(8 + 5 * noise(i, 4)), i % 3 ? QColor(0xFF, 0xC8, 0x2E) : QColor(0x5F, 0xF3, 0xE7), 1.2);
                p.restore();
            }
        }
    }

    void frayed(QPainter& p, QPointF tip, QPointF before) const
    {
        const QPointF d = tip - before;
        p.save();
        p.translate(tip);
        p.rotate(std::atan2(d.y(), d.x()) * 180 / kPi);
        const QColor wires[] = {QColor(0xF2, 0x9B, 0x38), QColor(0x55, 0xB8, 0x5C), QColor(0xE5, 0x60, 0x4E)};
        for (int i = 0; i < 3; ++i) {
            QPainterPath w(QPointF(0, (i - 1) * 1.6));
            w.quadTo(6, (i - 1) * 3, 10 + (i == 1 ? 3 : 0), (i - 1) * 6.5);
            p.strokePath(w, roundPen(kOutline, 4.4));
            p.strokePath(w, roundPen(wires[i], 2.4));
        }
        p.restore();
    }
    void tape(QPainter& p, QPointF at) const // yara bandı
    {
        p.save();
        p.translate(at);
        p.rotate(-7);
        fillStroke(p, roundRect(-16, -7.5, 32, 15, 7), vgrad(-8, 8, QColor(0xFB, 0xDD, 0xB8), QColor(0xEB, 0xBE, 0x8E)), 2.4);
        p.fillPath(roundRect(-6, -6, 12, 12, 2), QColor(0xFF, 0xF1, 0xDD));
        p.restore();
    }

    double lit() const { return m_st == St::Joy ? smooth((m_run - .9) / .2) : 0; }

    void wall(QPainter& p) const // kablonun öbür ucundaki priz kutusu
    {
        p.save();
        p.translate(-m_dir * end(), 0);
        const double pop = easeOutBack(m_pop);
        p.scale(pop, pop);
        shadowAt(p, 0, 24);
        fillStroke(p, roundRect(-19, -36, 38, 36, 6), vgrad(-36, 0, QColor(0xFB, 0xFC, 0xFD), QColor(0xC3, 0xCF, 0xD9)), 3);
        fillStroke(p, roundRect(-10, -27, 20, 15, 3), QColor(0x3C, 0x4A, 0x57), 2);
        for (int i = 0; i < 4; ++i)
            p.fillPath(roundRect(-6.6 + i * 3.8, -25, 1.8, 6, .6), QColor(0xFF, 0xC8, 0x2E));
        p.restore();
    }
    void modem(QPainter& p) const
    {
        const double pop = easeOutBack(m_pop), on = lit(), hop = on * std::abs(std::sin(m_time * 9)) * 5 * std::max(0.0, 1 - m_run / 3);
        p.save();
        p.translate(m_dir * end(), 0);
        p.scale(pop, pop);
        shadowAt(p, 0, 36);
        p.translate(0, -hop);
        for (int s : {-1, 1}) { // antenleri, kopukken düşük
            p.save();
            p.translate(s * 20, -28);
            p.rotate(s * (12 + 38 * (1 - on) * smooth(m_time / .6)));
            fillStroke(p, roundRect(-3.4, -42, 6.8, 44, 3.4), vgrad(-42, 0, QColor(0x5B, 0x6B, 0x7A), QColor(0x33, 0x3F, 0x4A)), 2.4);
            p.restore();
        }
        fillStroke(p, roundRect(-32, -31, 64, 29, 8), vgrad(-31, -2, QColor(0x51, 0x60, 0x6E), QColor(0x2B, 0x36, 0x41)), 3);
        p.fillPath(roundRect(-27, -28, 54, 4, 2), QColor(255, 255, 255, 50));
        for (int i = 0; i < 4; ++i) {
            const bool blink = on > .5 ? std::fmod(m_time * 5 + i * .37, 1) < .75 : i == 0 && std::fmod(m_time, .8) < .45;
            const QColor c = blink ? (on > .5 ? kGood : kBad) : QColor(0x1B, 0x23, 0x2B);
            const QPointF at(-19.5 + i * 13, -13);
            if (blink)
                paintGlow(p, at, 10, c, .7);
            p.fillPath(circle(at, 3.6), c.lighter(blink ? 120 : 100));
        }
        wifi(p, on);
        p.restore();
    }
    void wifi(QPainter& p, double on) const
    {
        p.save();
        p.translate(0, -84 + std::sin(m_time * 3) * 2);
        const double beat = 1 + .16 * on * std::max(0.0, std::sin(m_time * 9)) * std::max(0.0, 1 - m_run / 4);
        p.scale(beat, beat);
        if (on > 0)
            paintGlow(p, {0, -14}, 52, kGood, .5 * on);
        for (const double w : {10.5, 5.8}) { // önce çevresi, sonra içi
            for (int i = 0; i < 3; ++i) {
                const double r = 13 + i * 12, u = clampd((m_run - .95) * 4 - i, 0, 1);
                QPainterPath arc;
                arc.arcMoveTo(QRectF(-r, -r, 2 * r, 2 * r), 48);
                arc.arcTo(QRectF(-r, -r, 2 * r, 2 * r), 48, 84);
                p.strokePath(arc, roundPen(w > 8 ? kOutline : m_st == St::Joy && u > .5 ? kGood : kGrey, w));
            }
            p.fillPath(circle({0, -1}, w > 8 ? 7.2 : 4.8), w > 8 ? kOutline : on > .5 ? kGood : kGrey);
        }
        if (on < .5) { // üstü çizili
            for (const double w : {10.0, 5.4}) {
                p.setPen(roundPen(w > 8 ? kOutline : kBad, w));
                p.drawLine(QPointF(-25, -37), QPointF(23, 3));
            }
        }
        p.restore();
    }

    std::shared_ptr<Repair> m_repair;
    St m_st = St::Look;
    int m_zaps = 0;
    bool m_bit = false, m_taped = false, m_leapt = false; // m_taped: uçlar bir araya geldi
    double m_lift = 0, m_apart = 0, m_zap = 0, m_run = 0;
};

} // namespace

std::unique_ptr<Playground::Activity> makeFeast(Playground* pg, std::shared_ptr<double> fed) { return std::make_unique<Feast>(pg, std::move(fed)); }
std::unique_ptr<Playground::Activity> makeCooling(Playground* pg) { return std::make_unique<Cooling>(pg); }
std::unique_ptr<Playground::Activity> makeMending(Playground* pg, std::shared_ptr<Repair> repair) { return std::make_unique<Mending>(pg, std::move(repair)); }
