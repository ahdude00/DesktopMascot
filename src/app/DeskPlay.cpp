#include "DeskPlay.h"
#include "PlayCore.h"

#include <QRadialGradient>
#include <array>
#include <utility>

using namespace PlayKit;

namespace {

double reachOf(PetWindow& pet) { return pet.robot().character().animal() ? 158 : 92; } // ayak ortasından dayandığı yere, birim

const QColor kSteel(0xB8, 0xC6, 0xD2), kSteelLo(0x7D, 0x8E, 0x9C), kAmber(0xFF, 0xB8, 0x2E), kAmberLo(0xE5, 0x8A, 0x00);

// ---------------------------------------------------------------- pencereleri itme

class Arranging final : public Playground::Activity {
public:
    Arranging(Playground* pg, std::shared_ptr<Shover> shover)
        : Activity(pg), m_shover(std::move(shover)), m_reach(reachOf(*pet) * S)
    {
    }
    std::optional<Mood> mood() const override
    {
        return m_st == St::Heave || m_st == St::Shove || m_st == St::Proud ? Mood::Laugh : Mood::Happy; // zorlanınca gözlerini sıkar
    }

    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->bedState() != PetWindow::Bed::None || m_shover->items().isEmpty())
            return false;
        const QRect a = pet->screenArea();
        if (!QRectF(a).contains(frame(0, true).center())) // başka ekrandakilere yetişemez
            return false;
        m_G = a.bottom() + 1;
        m_p = m_from = pet->feet();
        if (m_shover->unreal()) {
            m_back = makeWindow();
            QRectF all;
            for (int i = 0; i < count(); ++i)
                all = all.united(m_shover->items()[i].path.from).united(m_shover->items()[i].path.to);
            m_back->setArea(all.adjusted(-6, -6, 6, 6));
            m_back->paintFn = [this](QPainter& p) { fakes(p); };
            m_back->want(true);
        }
        m_win = makeWindow();
        m_win->paintFn = [this](QPainter& p) { paint(p); };
        pet->setPuppet(true);
        next();
        place();
        m_win->want(true);
        sfx(Sound::Fx::Hmm);
        return true;
    }
    void stop() override
    {
        if (m_st != St::Down && m_st != St::Off)
            enter(St::Down);
        m_cut = true;
    }
    bool done() const override { return m_st == St::Off; }

    void step(double dt) override
    {
        if (m_st == St::Off)
            return;
        m_t += dt;
        Robot& r = robot();
        const int dir = m_dir;
        double lean = 0, arm = 0, walk = 0, air = 0;
        r.heading = 0;
        r.run = 1;
        switch (m_st) {
        case St::Run: { // pencerenin yanına koşar; yüksekteyse platform da gelir
            const double u = clampd(m_t / m_dur, 0, 1), k = smooth(u);
            const QPointF to = spot(0, 0);
            const double y = lifted() && m_from.y() >= m_G - 1 ? m_G : to.y(); // önce yerde yanaşır
            const double hop = m_from.y() < m_G - 2 && !m_lift ? 70 * S * std::sin(kPi * u) : 0; // üstünde durduğu pencereden atlar
            const int way = to.x() > m_from.x() ? 1 : -1;
            m_p = {lerp(m_from.x(), to.x(), k), lerp(m_from.y(), y, hop > 0 ? u * u : k) - hop};
            air = hop > 0 ? 1 : 0;
            walk = !m_lift && u < 1 ? 1 : 0;
            lean = way * 9 * std::sin(kPi * u);
            r.heading = u < 1 ? way : 0;
            r.run = 2.3;
            if (u >= 1)
                enter(lifted() && m_p.y() > to.y() + 2 ? St::Rise : St::Heave);
            break;
        }
        case St::Rise: {
            const double k = smooth(m_t / .5);
            m_lift = true;
            m_p = {spot(0, 0).x(), lerp(m_G, spot(0, 0).y(), k)};
            r.beast.turnTo = dir;
            pet->glance({dir * .5, -.8}, .2);
            if (m_t > .5)
                enter(St::Heave);
            break;
        }
        case St::Heave: { // tutup kendine çeker: pencere boyunu ve yüksekliğini bulur
            const double u = m_t / kHeave;
            m_shover->drive(m_i, smooth(u), 0);
            m_p = {spot(std::min(1.0, smooth(u)), 0).x(), spot(0, 0).y()};
            lean = -dir * 7 * std::sin(kPi * clampd(u, 0, 1));
            arm = 1;
            r.beast.turnTo = dir;
            r.grab = 1;
            r.grabSide = dir;
            if (u >= 1) {
                enter(St::Shove);
                sfx(Sound::Fx::Grumble, 1.3, .5);
                m_dur = clampd(std::abs(edge(1, 1) - edge(1, 0)) / 620, .45, 1.3);
            }
            break;
        }
        case St::Shove: { // omuz verir; pencere önünde kayar
            const double u = clampd(m_t / m_dur, 0, 1), k = u < .18 ? u * .12 : lerp(.18 * .12, 1, smooth((u - .18) / .82)); // önce kıpırdamaz
            m_shover->drive(m_i, 1, k);
            m_p = {spot(1, k).x(), spot(0, 0).y()};
            lean = dir * (u < .9 ? 15 : 15 * (1 - u) / .1);
            arm = 1;
            r.heading = dir;
            walk = m_lift ? 0 : 1;
            r.run = 1.5;
            r.beast.low = std::max(r.beast.low, .9);
            if (!m_lift && u < .85)
                dust(dt, dir);
            if (u >= 1) {
                sfx(Sound::Fx::Bop, .8 + .1 * m_i);
                r.squashImpulse(1.6);
                m_hit = 1;
                m_hitAt = {edge(1, 1), m_p.y() - 74 * S};
                m_hitDir = dir;
                if (++m_i < count()) {
                    next();
                } else {
                    enter(m_p.y() < m_G - 2 ? St::Down : St::Proud);
                    if (m_st == St::Proud)
                        cheer();
                }
            }
            break;
        }
        case St::Down: {
            const double k = smooth(m_t / (m_cut ? .3 : .5));
            m_p.setY(lerp(m_from.y(), m_G, k));
            if (m_t > .5 || (m_cut && m_t > .3)) {
                if (m_cut) {
                    leave(0);
                    return;
                }
                m_lift = false;
                enter(St::Proud);
                cheer();
            }
            break;
        }
        case St::Proud:
            if (m_t > .5 && !std::exchange(m_waved, true))
                r.wave(1);
            if (m_t > 1.5) {
                leave(330);
                return;
            }
            break;
        case St::Off:
            return;
        }
        const bool animal = r.character().animal();
        r.air = std::max(r.air, air);
        pet->setLean(animal ? lean * .4 : lean);
        r.heldSide = dir;
        r.armPose += (arm - r.armPose) * (1 - std::exp(-dt * 14));
        r.armAngle = 96 + 6 * std::sin(m_t * 18);
        if (walk > 0) {
            r.walking = 1;
            r.walkPh += dt * (m_st == St::Run ? 19 : 14);
        }
        if (m_st == St::Heave || m_st == St::Shove)
            pet->glance({dir * .9, -.15}, .2);
        for (Puff& f : m_puffs) {
            f.life += dt / .5;
            f.p += f.v * dt;
            f.v *= std::exp(-dt * 3);
        }
        m_puffs.erase(std::remove_if(m_puffs.begin(), m_puffs.end(), [](const Puff& f) { return f.life >= 1; }), m_puffs.end());
        m_hit = std::max(0.0, m_hit - dt / .35);
        if (m_lift)
            m_roll += (m_p.x() - m_lastX) / S / 13;
        m_lastX = m_p.x();
        place();
        m_win->update();
        if (m_back)
            m_back->update();
    }

private:
    enum class St { Run, Rise, Heave, Shove, Down, Proud, Off };
    static constexpr double kHeave = .34;
    struct Puff {
        QPointF p, v;
        double r, life;
    };

    int count() const { return int(m_shover->items().size()); }
    // Pencerenin görünen yüzü, ekranda
    QRectF logical(const QRect& r) const { return m_shover->unreal() ? QRectF(r) : PetWindow::nativeToLogical(r); }
    QRectF frame(int i, bool end) const { return logical(end ? m_shover->items()[i].path.to : m_shover->frame(i)); }
    double edge(double heave, double shove) const
    {
        const QRectF r = logical(m_shover->items()[m_i].path.at(heave, shove));
        return m_dir > 0 ? r.left() : r.right();
    }
    // Pencereyi iterken ayaklarının yeri: alt köşesine yakın, yere yakınsa yerde
    QPointF spot(double heave, double shove) const
    {
        const double low = frame(m_i, true).bottom();
        return {edge(heave, shove) - m_dir * m_reach, m_G - low < 60 * S ? m_G : low - 8 * S};
    }
    bool lifted() const { return spot(0, 0).y() < m_G - 1; }

    void enter(St s)
    {
        m_st = s;
        m_t = 0;
        m_from = m_p;
    }
    void next()
    {
        m_dir = m_shover->items()[m_i].path.dir;
        enter(St::Run);
        m_dur = clampd(std::abs(spot(0, 0).x() - m_p.x()) / 1050, .3, .85);
    }
    void cheer()
    {
        sfx(Sound::Fx::Tada);
        feel(Mood::Laugh, 1.6);
    }
    void leave(double up)
    {
        pet->setPuppetFeet({m_p.x(), m_G});
        pet->setPuppet(false);
        pet->place({m_p.x(), m_G}, {0, -up});
        m_win->want(false);
        if (m_back)
            m_back->want(false);
        m_st = St::Off;
    }
    void dust(double dt, int dir)
    {
        if ((m_dustT -= dt) > 0)
            return;
        m_dustT = .05;
        const double back = robot().character().animal() ? 96 : 26;
        m_puffs.push_back({{m_p.x() - dir * (back + rnd(-8, 8)) * S, m_G - 5 * S}, {-dir * rnd(60, 150) * S, -rnd(20, 70) * S}, rnd(6, 11) * S, 0});
    }

    void place()
    {
        pet->setPuppetFeet(m_p);
        const double top = m_p.y() - 330 * S;
        m_win->setArea(QRectF(m_p.x() - 300 * S, top, 600 * S, m_G + 8 * S - top));
    }

    void paint(QPainter& p) const
    {
        if (!pet->puppet())
            return;
        const bool animal = pet->robot().character().animal();
        const double high = (m_G - m_p.y()) / S;
        { // gölgesi
            const double k = m_lift ? 1 : 1 - .5 * clampd(high / 120, 0, 1), rx = pet->robot().character().shadow() * S * k;
            QRadialGradient g(QPointF(0, 0), rx);
            g.setColorAt(0, QColor(15, 25, 35, int(105 * k)));
            g.setColorAt(.6, QColor(15, 25, 35, int(50 * k)));
            g.setColorAt(1, QColor(15, 25, 35, 0));
            p.save();
            p.translate(m_p.x(), m_G);
            p.scale(1, 10 * S * k / rx);
            p.fillRect(QRectF(-rx, -rx, 2 * rx, 2 * rx), g);
            p.restore();
        }
        for (const Puff& f : m_puffs) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0xE9, 0xE2, 0xD6, int(170 * (1 - f.life))));
            p.drawEllipse(f.p, f.r * (.6 + f.life), f.r * (.6 + f.life));
        }
        if (m_lift && high > 1) {
            p.save();
            p.translate(m_p.x(), m_G);
            p.scale(S, S);
            lift(p, high, animal ? 122 : 62);
            p.restore();
        }
        pet->robot().paint(p, m_p, S);
        if (m_hit > 0) { // yerine oturdu
            p.save();
            p.translate(m_hitAt);
            p.scale(S, S);
            p.setOpacity(m_hit);
            const double a = 10 + 26 * (1 - m_hit);
            for (int i = -1; i <= 1; ++i) {
                const double w = i * .75 + (m_hitDir > 0 ? kPi : 0);
                const QPointF u(std::cos(w), std::sin(w));
                p.setPen(roundPen(kOutline, 7));
                p.drawLine(u * a, u * (a + 15));
                p.setPen(roundPen(QColor(0xFF, 0xD2, 0x4A), 3.6));
                p.drawLine(u * a, u * (a + 15));
            }
            p.restore();
        }
    }

    // Makaslı platform: tekerlekli tabla, çapraz kollar, üstte ayak bastığı sac
    void lift(QPainter& p, double high, double half) const
    {
        const double base = std::min(16.0, high * .5), top = -high + std::min(7.0, high * .3), span = -base - top;
        const int n = std::max(1, int(std::lround(span / (half * 1.15))));
        const double h = span / n, w = half - 12;
        for (int side : {1, 0}) // arkadaki kollar koyu
            for (int i = 0; i < n; ++i) {
                const double y0 = -base - i * h, y1 = y0 - h;
                const QPointF a(side ? -w : w, y0), b(side ? w : -w, y1);
                p.setPen(roundPen(kOutline, 11));
                p.drawLine(a, b);
                p.setPen(roundPen(side ? kAmberLo : kAmber, 6.5));
                p.drawLine(a, b);
            }
        for (int i = 0; i < n; ++i) // mafsallar
            for (const QPointF c : {QPointF(0, -base - (i + .5) * h), QPointF(-w, -base - i * h), QPointF(w, -base - i * h)})
                fillStroke(p, circle(c, 4), kSteel, 2);
        fillStroke(p, roundRect(-half, -base - 2, 2 * half, 9, 4), vgrad(-base - 2, -base + 7, QColor(0x4B, 0x5A, 0x68), QColor(0x2E, 0x39, 0x44)), 2.6);
        for (int s : {-1, 1}) {
            const QPointF c(s * (half - 14), -7);
            fillStroke(p, circle(c, 8), QColor(0x2B, 0x33, 0x3C), 2.4);
            const QPointF u(std::cos(m_roll), std::sin(m_roll));
            p.setPen(roundPen(kSteel, 2.2));
            p.drawLine(c - u * 4.5, c + u * 4.5);
        }
        fillStroke(p, roundRect(-half - 4, top - 5, 2 * half + 8, 10, 4), vgrad(top - 5, top + 5, kSteel, kSteelLo), 2.6);
        p.save(); // uyarı şeridi
        p.setClipPath(roundRect(-half - 1, top - 1, 2 * half + 2, 4.5, 2));
        for (double x = -half - 8; x < half + 8; x += 14) {
            QPainterPath bar;
            bar.moveTo(x, top + 4);
            bar.lineTo(x + 5, top - 2);
            bar.lineTo(x + 12, top - 2);
            bar.lineTo(x + 7, top + 4);
            bar.closeSubpath();
            p.fillPath(bar, kAmber);
        }
        p.restore();
    }

    // Deneme menüsündeki sahte pencereler; ön sıradaki en üstte
    void fakes(QPainter& p) const
    {
        static const QColor tint[] = {QColor(0x4B, 0x8B, 0xE0), QColor(0xEF, 0x6F, 0x9B), QColor(0x4F, 0xB0, 0x7A), QColor(0xF2, 0xB1, 0x3C)};
        for (int i = count(); i-- > 0;) {
            const QRectF r = frame(i, false);
            const QColor c = tint[i % 4];
            p.fillPath(roundRect(r.x() + 2, r.y() + 3, r.width(), r.height(), 7), QColor(15, 25, 35, 45));
            fillStroke(p, roundRect(r.x(), r.y(), r.width(), r.height(), 7), QColor(0xF7, 0xFA, 0xFD), 2);
            p.save();
            p.setClipPath(roundRect(r.x() + 1, r.y() + 1, r.width() - 2, r.height() - 2, 6));
            p.fillRect(QRectF(r.x(), r.y(), r.width(), 18), c);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, 220));
            for (int k = 0; k < 3; ++k)
                p.drawEllipse(QPointF(r.right() - 12 - k * 11, r.y() + 9), 3, 3);
            p.setBrush(QColor(0xD5, 0xDF, 0xE8));
            for (double y = r.y() + 32; y < r.bottom() - 14; y += 15)
                p.drawRoundedRect(QRectF(r.x() + 14, y, (r.width() - 28) * (.45 + .5 * std::abs(std::sin(y * 1.7 + i))), 6), 3, 3);
            p.restore();
        }
    }

    std::shared_ptr<Shover> m_shover;
    PropWindow *m_win = nullptr, *m_back = nullptr;
    St m_st = St::Run;
    int m_i = 0, m_dir = 1, m_hitDir = 1;
    bool m_lift = false, m_cut = false, m_waved = false;
    double m_reach, m_G = 0, m_t = 0, m_dur = .5, m_dustT = 0, m_hit = 0, m_roll = 0, m_lastX = 0;
    QPointF m_p, m_from, m_hitAt;
    std::vector<Puff> m_puffs;
};

// ---------------------------------------------------------------- gece ve sabah

// İkisinin ortak sahnesi: açık bir yere yürür, yanında m_dir yönünde bir şey belirir; ışık değişince switched
class Lights : public Playground::Activity {
public:
    Lights(Playground* pg, std::function<void()> switched)
        : Activity(pg), m_switched(std::move(switched)), m_animal(robot().character().animal())
    {
    }
    std::optional<Mood> mood() const override { return m_mood; }

    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->bedState() != PetWindow::Bed::None)
            return false;
        const QRect a = pet->screenArea();
        const double side = kSide * S, far_ = (m_animal ? 400 : 300) * S;
        if (a.width() < side + far_)
            return false;
        m_G = a.bottom() + 1;
        m_dir = a.right() - fx() > fx() - a.left() ? 1 : -1;
        m_x0 = m_dir > 0 ? clampd(fx(), a.left() + side, a.right() - far_) : clampd(fx(), a.left() + far_, a.right() - side);
        const double l = m_x0 - (m_dir > 0 ? side : far_ + 170 * S), w0 = side + far_ + 170 * S; // ışığı ekranın kenarına dek yayılır
        const QRectF area = QRectF(l, m_G - kTall * S, w0, kTall * S + 6 * S).intersected(QRectF(a.left(), a.top(), a.width(), a.height() + 6 * S));
        for (PropWindow** w : {&m_back, &m_front}) {
            *w = makeWindow();
            (*w)->setArea(area);
        }
        m_back->paintFn = [this](QPainter& p) { scene(p, false); };
        m_front->paintFn = [this](QPainter& p) { scene(p, true); };
        return true;
    }
    void stop() override
    {
        if (m_wait)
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
            if (m_going && m_t > 10)
                stop();
            else if (m_going && pet->walkOnGround(m_x0)) {
                m_wait = false;
                m_t = 0;
                robot().beast.turnTo = m_dir;
                pet->glance({m_dir * .6, 0}, 1);
                m_back->want(true);
                m_front->want(true);
                m_front->raise();
                opened();
            }
            return;
        }
        if (m_going && act(dt))
            m_going = false;
        if (!m_going) {
            m_fade = std::max(0.0, m_fade - dt / .5);
            Robot& r = robot();
            r.armPose = std::max(0.0, r.armPose - dt * 5);
            r.stretch = 0;
            pet->setLean(0);
        }
        m_back->update();
        m_front->update();
    }

protected:
    static constexpr double kSide = 200, kTall = 480;
    virtual void opened() = 0;
    virtual bool act(double dt) = 0; // bitince true
    virtual void draw(QPainter& p, bool front) const = 0;

    void flip()
    {
        if (const auto f = std::exchange(m_switched, nullptr))
            f();
    }
    void face(Mood m) { m_mood = m; }
    // Gerinir: boyu uzar, kolları (porsukta ön ayakları) açılır
    void reachUp(double k)
    {
        Robot& r = robot();
        r.stretch = -(m_animal ? .05 : .09) * k;
        if (m_animal && m_bows)
            r.beast.flat = .42 * k; // ön ayaklarını uzatıp eğilir
        r.air = std::max(r.air, m_animal ? 0 : k);
    }

    int m_dir = 1;
    double m_G = 0, m_x0 = 0, m_t = 0, m_fade = 1;
    std::function<void()> m_switched;
    const bool m_animal;
    bool m_bows = false;

private:
    void scene(QPainter& p, bool front) const
    {
        p.translate(m_x0, m_G);
        p.scale(S, S);
        p.setOpacity(smooth(m_fade));
        draw(p, front);
    }
    PropWindow *m_back = nullptr, *m_front = nullptr;
    bool m_wait = true, m_going = true;
    Mood m_mood = Mood::Calm;
};

void star(QPainter& p, QPointF c, double r)
{
    QPainterPath s;
    for (int i = 0; i < 8; ++i) {
        const double a = i * kPi / 4 - kPi / 2, q = i % 2 ? r * .34 : r;
        const QPointF v = c + QPointF(std::cos(a) * q, std::sin(a) * q);
        i ? s.lineTo(v) : s.moveTo(v);
    }
    s.closeSubpath();
    p.fillPath(s, QColor(0xFF, 0xE9, 0xA3));
}

void glow(QPainter& p, QPointF c, double r, const QColor& in, double alpha)
{
    QColor a = in, b = in;
    a.setAlphaF(float(clampd(alpha, 0, 1)));
    b.setAlpha(0);
    QRadialGradient g(c, r);
    g.setColorAt(0, a);
    g.setColorAt(1, b);
    p.fillRect(QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r), g);
}

class LampOut final : public Lights {
public:
    using Lights::Lights;

private:
    static constexpr double kYawn = .7, kReach = 2.5, kTug = 3.15, kEnd = 6;

    void opened() override
    {
        sfx(Sound::Fx::Pop, .8);
        m_chain = m_animal ? 166 : 98;
        m_rest = m_animal ? -116 : -80;
        m_lamp = m_chain + 62;
        face(Mood::Happy);
    }
    bool act(double dt) override
    {
        Robot& r = robot();
        m_pop = std::min(1.0, m_pop + dt / .45);
        const auto during = [this](double a, double b) { return m_t >= a && m_t < b; };
        const auto passed = [this, dt](double a) { return m_t >= a && m_t - dt < a; };

        if (passed(kYawn)) {
            face(Mood::Sleepy);
            sfx(Sound::Fx::Yawn);
        }
        const double yawn = clampd((m_t - kYawn) / 1.5, 0, 1);
        reachUp(during(kYawn, kYawn + 1.5) ? std::sin(kPi * yawn) : 0);

        // İpe uzanır, asılır, bırakır
        const double go = smooth((m_t - kReach) / .4) * (1 - smooth((m_t - kTug - .5) / .35));
        const double tug = smooth((m_t - kTug) / .12) * (1 - smooth((m_t - kTug - .35) / .2));
        r.heldSide = m_dir;
        r.armPose = m_animal ? 0 : go;
        r.armAngle = 98 - 34 * tug;
        pet->setLean(m_dir * (m_animal ? 3 : 11) * go);
        if (m_animal && during(kReach + .3, kTug + .4))
            r.grab = std::max(r.grab, .35);
        if (during(kReach - .2, kTug + .3))
            pet->glance({m_dir * .95, m_animal ? .1 : -.1}, .2);
        if (passed(kTug + .1)) {
            m_on = false;
            sfx(Sound::Fx::Kick, 1.9, .7);
            r.squashImpulse(1.4);
            flip();
        }
        // İpin ucu elinde
        const double hold = smooth((m_t - kReach - .32) / .1) * (1 - smooth((m_t - kTug - .42) / .06));
        const QPointF rest(m_dir * m_chain, m_rest);
        if (hold > 0) {
            m_bob = rest + (hand() + QPointF(0, 6) - rest) * hold;
            m_swing = 1;
        } else {
            m_swing *= std::exp(-dt * 2.2);
            m_bob = rest + QPointF(std::sin(m_t * 9) * 12, -6 * std::abs(std::sin(m_t * 9))) * m_swing * (m_t > kTug ? 1 : 0);
        }
        m_dark = std::min(1.0, m_on ? 0 : m_dark + dt / .5);
        m_light += ((m_on ? m_pop : 0) - m_light) * (1 - std::exp(-dt * (m_on ? 9 : 26)));
        if (passed(kTug + 1)) {
            face(Mood::Happy);
            sfx(Sound::Fx::Twinkle, .9, .7);
        }
        if (passed(kTug + 1.5))
            r.wave(1);
        return m_t > kEnd;
    }
    // Elinin (porsuğun ağzının) yeri, sahnede
    QPointF hand() const
    {
        const Robot& r = pet->robot();
        const QPointF feet = (pet->feet() - QPointF(m_x0, m_G)) / S;
        if (m_animal)
            return feet + r.character().grip(r);
        const double a = r.armAngle * kPi / 180, l = r.lean * kPi / 180;
        const QPointF h(m_dir * (Body::kShoulderX + Body::kArm * std::sin(a)), Body::kShoulderY + Body::kArm * std::cos(a));
        return feet + QPointF(h.x() * std::cos(l) - h.y() * std::sin(l), h.x() * std::sin(l) + h.y() * std::cos(l));
    }

    void draw(QPainter& p, bool front) const override
    {
        const double x = m_dir * m_lamp, top = m_rest - 88;
        if (front) { // ip, ucunda boncuk
            if (m_pop < .6)
                return;
            const QPointF a(m_dir * m_chain, top + 14);
            p.setOpacity(p.opacity() * smooth((m_pop - .6) / .4));
            QPainterPath cord;
            cord.moveTo(a);
            cord.quadTo((a + m_bob) / 2 + QPointF(0, 5 * m_swing), m_bob);
            p.strokePath(cord, roundPen(kOutline, 4));
            p.strokePath(cord, roundPen(QColor(0xF3, 0xD9, 0xB1), 1.8));
            fillStroke(p, circle(m_bob + QPointF(0, 4), 6.5), vgrad(m_bob.y() - 3, m_bob.y() + 11, QColor(0xFF, 0x7E, 0x8E), QColor(0xD6, 0x3A, 0x5A)), 2.4);
            return;
        }
        if (m_dark > 0) { // etrafına küçük bir gece iner
            const double k = easeOutBack(m_dark);
            const QPointF c(m_dir * m_lamp * .42, -170);
            const double r = 196 * k;
            QRadialGradient g(c, r);
            g.setColorAt(0, QColor(0x1B, 0x25, 0x4B, 225));
            g.setColorAt(.72, QColor(0x22, 0x2E, 0x5C, 205));
            g.setColorAt(1, QColor(0x2A, 0x38, 0x6E, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(g);
            p.drawEllipse(c, r, r);
            const double m = easeOutBack((m_t - kTug - .5) / .4);
            static const std::array<QPointF, 7> at{QPointF(-118, -40), QPointF(-78, -112), QPointF(-20, -148), QPointF(118, -62), QPointF(96, -8), QPointF(-140, 24), QPointF(22, -96)};
            for (size_t i = 0; i < at.size(); ++i)
                star(p, c + QPointF(at[i].x() * m_dir, at[i].y()), (5 + 2 * std::sin(m_t * 4 + double(i) * 2)) * easeOutBack((m_t - kTug - .45 - .07 * double(i)) / .3) * 1.5);
            if (m > 0) { // hilal
                const QPointF o = c + QPointF(m_dir * (m_animal ? -62.0 : 66.0), -104);
                QPainterPath moon = circle(o, 25 * m);
                moon = moon.subtracted(circle(o + QPointF(11, -7) * m, 21 * m));
                glow(p, o, 60, QColor(0xFF, 0xE9, 0xA3), .35 * m);
                p.fillPath(moon, QColor(0xFF, 0xEC, 0xB0));
            }
        }
        if (m_light > .01) { // lambanın ışığı
            const double f = m_light * (1 + .03 * std::sin(m_t * 23));
            glow(p, {x, top + 6}, 190, QColor(0xFF, 0xD6, 0x7A), .62 * f);
            QPainterPath cone;
            cone.moveTo(x - 40, top + 12);
            cone.lineTo(x + 40, top + 12);
            cone.lineTo(x + 104, 0);
            cone.lineTo(x - 104, 0);
            cone.closeSubpath();
            p.fillPath(cone, vgrad(top + 12, 0, QColor(0xFF, 0xE3, 0x9A, int(130 * m_light)), QColor(0xFF, 0xE3, 0x9A, 0)));
        }
        p.save();
        p.translate(x, 0);
        const double pop = easeOutBack(m_pop);
        p.scale(pop, pop);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(15, 25, 35, 50));
        p.drawEllipse(QPointF(0, 0), 40, 5);
        fillStroke(p, roundRect(-4, top + 6, 8, -top - 10, 3), vgrad(top, 0, kWood, kWoodLo), 2.6);
        QPainterPath foot;
        foot.moveTo(-32, 1);
        foot.quadTo(-28, -13, 0, -14);
        foot.quadTo(28, -13, 32, 1);
        foot.closeSubpath();
        fillStroke(p, foot, vgrad(-14, 1, kWood, kWoodLo), 2.8);
        p.setPen(roundPen(kOutline, 2)); // ampul
        p.setBrush(m_light > .3 ? QColor(0xFF, 0xF6, 0xD2) : QColor(0xA9, 0xB2, 0xC4));
        p.drawEllipse(QPointF(0, top + 13), 9, 10);
        QPainterPath shade; // kumaş abajur
        shade.moveTo(-26, top - 50);
        shade.lineTo(26, top - 50);
        shade.lineTo(50, top + 8);
        shade.quadTo(0, top + 18, -50, top + 8);
        shade.closeSubpath();
        const double l = clampd(m_light, 0, 1);
        const auto lit = [l](const QColor& on, const QColor& off) {
            return QColor::fromRgbF(float(lerp(off.redF(), on.redF(), l)), float(lerp(off.greenF(), on.greenF(), l)), float(lerp(off.blueF(), on.blueF(), l)));
        };
        fillStroke(p, shade, vgrad(top - 50, top + 14, lit(QColor(0xFF, 0xC2, 0x5C), QColor(0x8A, 0x7B, 0xA8)), lit(QColor(0xFF, 0xF0, 0xB8), QColor(0x5E, 0x54, 0x86))), 3);
        p.setClipPath(shade);
        p.setPen(roundPen(lit(QColor(0xF0, 0x8A, 0x3C), QColor(0x4A, 0x42, 0x70)), 4));
        QPainterPath hem;
        hem.moveTo(-50, top + 2);
        hem.quadTo(0, top + 12, 50, top + 2);
        p.strokePath(hem, p.pen());
        p.drawLine(QPointF(-27, top - 46), QPointF(27, top - 46));
        p.restore();
    }

    bool m_on = true;
    double m_pop = 0, m_light = 0, m_dark = 0, m_swing = 0;
    double m_chain = 98, m_rest = -80, m_lamp = 160; // ipin ve lambanın x'i, ipin ucunun yüksekliği; birim
    QPointF m_bob;
};

class SunUp final : public Lights {
public:
    using Lights::Lights;

private:
    static constexpr double kRise = 1.5, kShine = 2.9, kEnd = 5.6;

    void opened() override
    {
        face(Mood::Sleepy);
        m_bows = true;
    }
    bool act(double dt) override
    {
        Robot& r = robot();
        const auto passed = [this, dt](double a) { return m_t >= a && m_t - dt < a; };
        // Önce uzun bir gerinme
        const double s = clampd((m_t - .25) / 1.1, 0, 1);
        const double up = std::sin(kPi * s);
        if (passed(.3))
            sfx(Sound::Fx::Yawn, 1.15, .7);
        if (passed(kRise)) {
            face(Mood::Happy);
            sfx(Sound::Fx::Sprout, .8);
            if (m_animal)
                r.beast.standT = kShine - kRise + .9; // güneşle birlikte dikilir
        }
        // Güneşi eliyle kaldırır
        const double lift = clampd((m_t - kRise) / (kShine - kRise), 0, 1);
        m_up = easeOutBack(lift);
        if (m_t > kRise && m_t < kShine + .5) {
            pet->glance({m_dir * .8, .5 - 1.3 * smooth(lift)}, .2);
            r.heldSide = m_dir;
            r.armPose = m_animal ? 0 : smooth((m_t - kRise) / .25) * (1 - smooth((m_t - kShine - .2) / .3));
            r.armAngle = 40 + 110 * smooth(lift);
            pet->setLean(m_dir * 4 * std::sin(kPi * lift));
        }
        if (passed(kShine)) {
            m_burst = 1;
            face(Mood::Laugh);
            sfx(Sound::Fx::Tada, 1.1);
            r.squashImpulse(-1.8);
            flip();
        }
        if (passed(kShine + 1.1)) {
            face(Mood::Happy);
            r.wave(1.2);
        }
        m_burst *= std::exp(-dt * 2.4);
        reachUp(up);
        return m_t > kEnd;
    }

    void draw(QPainter& p, bool front) const override
    {
        if (front || m_t < kRise)
            return;
        const double x = m_dir * (m_animal ? 236 : 168), y = lerp(70, m_animal ? -230 : -208, m_up);
        const QPointF c(x, y);
        p.save();
        QPainterPath above; // ufkun üstü
        above.addRect(QRectF(-900, -kTall - 40, 1800, kTall + 41));
        p.setClipPath(above);
        glow(p, c, 190 + 60 * m_burst, QColor(0xFF, 0xD9, 0x7A), .55 + .4 * m_burst);
        // Işınları
        p.save();
        p.translate(c);
        p.rotate(m_t * 22);
        const double big = 1 + .35 * m_burst + .03 * std::sin(m_t * 5);
        for (int i = 0; i < 12; ++i) {
            QPainterPath ray;
            const double l = (i % 2 ? 62 : 74) * big;
            ray.moveTo(-7.5, -47);
            ray.quadTo(-2, -l * .94, 0, -l);
            ray.quadTo(2, -l * .94, 7.5, -47);
            ray.closeSubpath();
            fillStroke(p, ray, i % 2 ? QColor(0xFF, 0xA9, 0x2E) : QColor(0xFF, 0xC9, 0x3C), 2.4);
            p.rotate(30);
        }
        p.restore();
        QRadialGradient disc(c + QPointF(-13, -15), 62);
        disc.setColorAt(0, QColor(0xFF, 0xF3, 0xB4));
        disc.setColorAt(.55, QColor(0xFF, 0xD9, 0x4E));
        disc.setColorAt(1, QColor(0xFF, 0xB0, 0x2E));
        fillStroke(p, circle(c, 42), disc, 3);
        // Yüzü: gözleri kısık, gülüyor
        p.setBrush(Qt::NoBrush);
        p.setPen(roundPen(QColor(0x7A, 0x3E, 0x10), 3.4));
        for (int s : {-1, 1}) {
            QPainterPath eye;
            eye.moveTo(c + QPointF(s * 14 - 5.5, -3));
            eye.quadTo(c + QPointF(s * 14, -11), c + QPointF(s * 14 + 5.5, -3));
            p.drawPath(eye);
        }
        QPainterPath smile;
        smile.moveTo(c + QPointF(-9, 9));
        smile.quadTo(c + QPointF(0, 20), c + QPointF(9, 9));
        p.drawPath(smile);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xFF, 0x7E, 0x5E, 120));
        for (int s : {-1, 1})
            p.drawEllipse(c + QPointF(s * 24, 8), 6, 4);
        p.restore();
        // Önünden geçen iki bulut
        for (int i = 0; i < 2; ++i) {
            const double k = smooth((m_t - kRise - .5 - .3 * i) / .5);
            if (k <= 0)
                continue;
            p.save();
            p.setOpacity(p.opacity() * k);
            p.translate(x + (i ? 58 : -62) + (i ? 5 : -5) * (m_t - kRise), y + (i ? 34 : 46));
            const double z = i ? .8 : 1;
            p.scale(z, z);
            QPainterPath cloud;
            cloud.setFillRule(Qt::WindingFill);
            cloud.addRoundedRect(QRectF(-34, -6, 68, 20), 10, 10);
            cloud.addEllipse(QPointF(-12, -8), 15, 15);
            cloud.addEllipse(QPointF(11, -5), 12, 12);
            fillStroke(p, cloud.simplified(), vgrad(-22, 14, Qt::white, QColor(0xDD, 0xEA, 0xF4)), 2.6);
            p.restore();
        }
    }

    double m_up = 0, m_burst = 0;
};

} // namespace

std::unique_ptr<Playground::Activity> makeArranging(Playground* pg, std::shared_ptr<Shover> shover)
{
    return std::make_unique<Arranging>(pg, std::move(shover));
}
double pushRoom(PetWindow& pet) { return (reachOf(pet) + (pet.robot().character().animal() ? 150 : 80)) * pet.scale(); }

std::unique_ptr<Playground::Activity> makeLampOut(Playground* pg, std::function<void()> switched) { return std::make_unique<LampOut>(pg, std::move(switched)); }
std::unique_ptr<Playground::Activity> makeSunUp(Playground* pg, std::function<void()> switched) { return std::make_unique<SunUp>(pg, std::move(switched)); }
