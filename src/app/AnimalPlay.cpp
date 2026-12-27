#include "PlayCore.h"
#include "Dance.h"
#include "Sculpt.h"
#include "Snow.h"

#include <utility>

// Kazmayı seven karakterlerin oyunu.

using namespace PlayKit;

namespace {

// Yere tünel kazıp içine dalar, toprağın (ya da karın) altında tümsek olarak ilerler, arada başını uzatıp
// etrafı kollar ve bambaşka bir yerden fırlar.
class Burrow final : public Playground::Activity {
public:
    using Activity::Activity;
    Playground::Kind kind() const override { return Playground::Kind::Burrow; }

    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->bedState() != PetWindow::Bed::None)
            return false;
        m_area = pet->screenArea();
        m_G = m_area.bottom() + 1;
        m_x = clampd(fx(), lo(), hi());
        m_trips = 2 + int(rnd01() * 3);
        m_win = makeWindow();
        m_win->paintFn = [this](QPainter& p) { paint(p); };
        placeWindow();
        m_win->want(true);
        say(pick({QStringLiteral("Bir tünel kazayım 🐾"), QStringLiteral("Aşağıda ne var acaba?"), QStringLiteral("Kazma vakti! 🕳️")}), 1800);
        return true;
    }
    void stop() override
    {
        if (m_st == St::Go || m_st == St::Dig)
            enter(St::Fade);
        else if (m_st != St::Out && m_st != St::Fade && m_st != St::Off)
            m_trips = 0; // yerin altındaysa ilk fırsatta çıkar
    }
    bool done() const override { return m_st == St::Off; }
    std::optional<Mood> mood() const override { return m_st == St::Dig ? Mood::Calm : Mood::Happy; }

    void step(double dt) override
    {
        m_t += dt;
        m_stT += dt;
        Robot& r = robot();
        if (pet->mode() == PetWindow::Mode::Drag && !pet->puppet() && m_st < St::Fade)
            enter(St::Fade);
        switch (m_st) {
        case St::Go:
            if (pet->walkOnGround(m_x))
                enter(St::Dig);
            else if (m_t > 25)
                enter(St::Fade);
            break;
        case St::Dig: // ön patileriyle kazar, toprak arkasına uçar
            r.digging = true;
            m_dir = r.beast.turn < 0 ? -1 : 1;
            m_hole = std::min(1.0, m_stT / 1.5);
            spray(dt, m_x + m_dir * 90 * S, -m_dir * 150);
            if (m_stT > 1.7) {
                pet->setPuppet(true);
                enter(St::Dive);
                sfx(Sound::Fx::Whoosh, .8, .6);
            }
            break;
        case St::Dive:
            r.digging = true;
            m_sink = smooth(m_stT / .5);
            spray(dt, m_x + m_dir * 70 * S, -m_dir * 110);
            if (m_stT > .5) {
                r.digging = false;
                pickTarget();
                enter(St::Tunnel);
            }
            break;
        case St::Tunnel: {
            m_sink = 1;
            m_hole = std::max(0.0, m_hole - dt * 1.6);
            m_v += (m_dir * 330 * S / .62 - m_v) * (1 - std::exp(-dt * 5));
            const double nx = m_x + m_v * dt;
            const bool there = m_dir > 0 ? nx >= m_to : nx <= m_to;
            m_x = there ? m_to : nx;
            r.heading = m_dir;
            if (Snow* snow = pg->snow(); snow && snow->on()) { // karı kabartıp iki yana dağıtır
                const double mass = snow->take(m_area, m_x - 26 * S, m_x + 26 * S);
                snow->add(m_area, m_x - m_dir * 60 * S, mass);
            }
            spray(dt * .5, m_x + m_dir * 24 * S, -m_dir * 60);
            if (there) {
                m_v = 0;
                enter(--m_trips > 0 ? St::Peek : St::Out);
            }
            break;
        }
        case St::Peek: { // siper: yalnızca başı dışarıda, etrafı kollar
            m_hole = std::min(1.0, m_hole + dt * 5);
            const double up = smooth(m_stT / .3) * (1 - smooth((m_stT - 2.6) / .3));
            m_sink = 1 - .52 * up;
            r.heading = m_stT < .9 ? m_dir : m_stT < 1.8 ? -m_dir : m_dir;
            if (!m_said && m_stT > .5) {
                m_said = true;
                if (rnd01() < .7)
                    say(pick({QStringLiteral("Ortalık sakin mi? 👀"), QStringLiteral("Çaktırma, buradayım 🤫"), QStringLiteral("Keşif raporu: temiz ✅")}), 1700);
            }
            if (m_stT > 2.9 || m_trips <= 0) {
                m_said = false;
                pickTarget();
                enter(St::Tunnel);
                m_trips = std::max(m_trips, 1);
            }
            break;
        }
        case St::Out: // fırlayıp çıkar
            m_hole = 1;
            if (m_stT > .25) {
                burst(m_x, 30, {0, -330}, 230);
                sfx(Sound::Fx::Boing, .8);
                pet->setPuppetFeet({m_x, m_G});
                pet->setPuppet(false);
                pet->place({m_x, m_G}, {m_dir * 60.0, -900});
                feel(Mood::Laugh, 1.8);
                say(pick({QStringLiteral("Sürpriiiz! 🐾"), QStringLiteral("Buradan çıkacağımı bilemedin 😏"), QStringLiteral("Kestirme yol! 😎")}), 2000);
                enter(St::Fade);
            }
            break;
        case St::Fade:
            r.digging = false;
            m_hole = std::max(0.0, m_hole - dt / .9);
            if (m_hole <= 0 && m_stT > .1) {
                m_win->want(false);
                m_st = St::Off;
            }
            break;
        case St::Off:
            return;
        }
        if (pet->puppet())
            pet->setPuppetFeet({m_x, m_G});
        placeWindow();
        m_win->update();
    }

private:
    enum class St { Go, Dig, Dive, Tunnel, Peek, Out, Fade, Off };
    void enter(St s)
    {
        m_st = s;
        m_stT = 0;
    }
    double lo() const { return m_area.left() + 200 * S; }
    double hi() const { return m_area.right() - 200 * S; }
    bool snowy() const { return pg->snow() && pg->snow()->on(); }

    void pickTarget()
    {
        // Ekranın daha boş tarafına doğru uzunca bir yol
        const double right = hi() - m_x, left = m_x - lo();
        m_dir = right > left ? 1 : -1;
        const double room = std::max(right, left);
        m_to = m_x + m_dir * std::min(room, rnd(320, 760));
    }
    void placeWindow() { m_win->setArea(QRectF(m_x - 230 * S, m_G - 320 * S, 460 * S, 320 * S)); }

    void burst(double x, int n, QPointF v, double spread)
    {
        if (snowy()) {
            pg->snow()->burst({x, m_G - 8}, 0, n, v, spread);
            return;
        }
        for (int i = 0; i < n; ++i)
            m_clods.push_back({{x, m_G - 4}, v + QPointF(rnd(-spread, spread), rnd(-spread, spread * .3)), rnd(2.5, 6), 0});
    }
    void spray(double dt, double x, double vx)
    {
        for (Clod& c : m_clods) {
            c.v.ry() += kGravity * .5 * dt;
            c.p += c.v * dt;
            c.life += dt;
        }
        m_clods.erase(std::remove_if(m_clods.begin(), m_clods.end(), [this](const Clod& c) { return c.life > 1.4 || c.p.y() > m_G + 4; }), m_clods.end());
        m_puffT -= dt;
        if (m_puffT <= 0) {
            m_puffT = .07;
            burst(x, 2, {vx, -210}, 90);
        }
    }

    void paint(QPainter& p) const
    {
        const QColor top = snowy() ? QColor(0xFF, 0xFF, 0xFF) : QColor(0x9A, 0x6B, 0x45), low = snowy() ? QColor(0xCF, 0xDF, 0xF0) : QColor(0x6B, 0x45, 0x2A);
        const QColor line = snowy() ? QColor(0x7F, 0x9C, 0xC0) : QColor(0x3E, 0x26, 0x17);
        p.save();
        p.translate(m_x, m_G);
        p.scale(S, S);
        // Pencerenin altı yer çizgisinde bittiği için batan kısmı kendiliğinden kesilir
        if (pet->puppet() && m_sink < .99) {
            p.save();
            p.translate(0, 196 * m_sink);
            pet->robot().paint(p, {0, 0}, 1.0);
            p.restore();
        }
        const auto heap = [&](double x, double w, double h) {
            if (h < 1)
                return;
            QPainterPath path;
            path.moveTo(x - w, 3);
            path.cubicTo(x - w * .62, 1, x - w * .5, -h, x, -h);
            path.cubicTo(x + w * .5, -h, x + w * .62, 1, x + w, 3);
            path.closeSubpath();
            p.fillPath(path, vgrad(-h, 2, top, low));
            p.strokePath(path, roundPen(line, 2));
        };
        if (m_hole > .01) { // çukurun ağzındaki yığınlar
            const double ahead = m_st <= St::Dive ? m_dir * 92 : 0;
            heap(ahead - 74, 46, 17 * m_hole);
            heap(ahead + 74, 46, 14 * m_hole);
            heap(ahead, 70, 9 * m_hole);
        }
        if (m_st == St::Tunnel || (m_st == St::Out && m_stT < .25)) {
            const double shake = std::sin(m_t * 31) * 2;
            heap(-m_dir * 66, 60, 13);
            heap(0, 74, 27 + shake);
        }
        p.restore();
        p.setPen(Qt::NoPen);
        for (const Clod& c : m_clods) {
            p.setBrush(c.r > 4 ? top : low);
            p.drawEllipse(c.p, c.r * S * 1.4, c.r * S * 1.2);
        }
    }

    struct Clod {
        QPointF p, v;
        double r, life;
    };

    PropWindow* m_win = nullptr;
    QRect m_area;
    St m_st = St::Go;
    int m_dir = 1, m_trips = 1;
    bool m_said = false;
    double m_G = 0, m_x = 0, m_to = 0, m_v = 0, m_t = 0, m_stT = 0;
    double m_hole = 0, m_sink = 0, m_puffT = 0;
    std::vector<Clod> m_clods;
};

// Koşup eğlendiği kısa oyunlar. Hepsi aynı yolu izler: yerine gider, oynar, silkelenir.
class Romp : public Playground::Activity {
public:
    using Activity::Activity;

    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->bedState() != PetWindow::Bed::None)
            return false;
        m_area = pet->screenArea();
        m_G = m_area.bottom() + 1;
        m_x = clampd(fx(), m_area.left() + 170 * S, m_area.right() - 170 * S);
        m_dir = m_area.right() - m_x > m_x - m_area.left() ? 1 : -1; // ekranın boş tarafına
        m_win = makeWindow();
        m_win->paintFn = [this](QPainter& p) { paint(p); };
        place();
        m_win->want(true);
        hello();
        return true;
    }
    void stop() override
    {
        if (m_st == St::Go)
            finish();
        else if (m_st == St::Play)
            m_hurry = true; // sonunu getirip bırakır
    }
    bool done() const override { return m_st == St::Off; }

    void step(double dt) override
    {
        m_t += dt;
        if (m_st == St::Off)
            return;
        if (pet->mode() == PetWindow::Mode::Drag && !pet->puppet()) {
            finish();
            return;
        }
        switch (m_st) {
        case St::Go:
            if (pet->walkOnGround(m_x)) {
                m_st = St::Play;
                m_t = 0;
                started();
            } else if (m_t > 25) {
                finish();
                return;
            }
            break;
        case St::Play:
            if (play(dt)) {
                release();
                m_st = St::Shake;
                m_t = 0;
            }
            break;
        case St::Shake: // silkelenir, üstündeki kar dört yana uçar
            if (!m_shook && m_t > .35) {
                m_shook = true;
                if (snowy() && wet()) {
                    robot().beast.shakeT = .8;
                    sfx(Sound::Fx::Whoosh, 1.5, .4);
                }
            }
            if (robot().beast.shakeT > .1 && snowy() && (m_puffT -= dt) <= 0) {
                m_puffT = .06;
                pg->snow()->burst({fx() + rnd(-90, 90) * S, m_G - rnd(60, 130) * S}, 0, 4, {rnd(-120, 120), -90}, 110);
            }
            if (m_t > (wet() && snowy() ? 1.5 : .5)) {
                finish();
                return;
            }
            break;
        case St::Off:
            return;
        }
        if (pet->puppet())
            pet->setPuppetFeet({m_x, m_G - m_y});
        place();
        m_win->update();
    }

protected:
    enum class St { Go, Play, Shake, Off };

    virtual void hello() = 0;
    virtual void started() {}
    virtual bool play(double dt) = 0;            // bitince true
    virtual bool wet() const { return true; }    // karlandı mı
    virtual void scenery(QPainter&) const {}     // arkasına çizilenler, ekran koordinatında
    virtual double reach() const { return 230; } // sahnenin yarı genişliği, birim
    virtual double lift() const { return 0; }    // bedenin yerden yüksekliği, birim
    virtual double tilt() const { return 0; }

    bool snowy() const { return pg->snow() && pg->snow()->on(); }
    // Önündeki boş yol, piksel
    double room() const { return (m_dir > 0 ? m_area.right() - m_x : m_x - m_area.left()) - 150 * S; }
    void face(int dir) { robot().beast.turn = robot().beast.turnTo = dir; }
    void hold() { pet->setPuppet(true); }
    // Yeri taranan karın bir kısmı arkasına savrulur, kalanı yerine döner
    void plough(double x0, double x1, double vx)
    {
        if (!snowy())
            return;
        const double mass = pg->snow()->take(m_area, std::min(x0, x1), std::max(x0, x1));
        if (mass > 1)
            pg->snow()->burst({(x0 + x1) / 2, m_G - 8}, mass, 2 + int(mass / 12), {vx, -150}, 90);
    }

    QRect m_area;
    int m_dir = 1;
    bool m_hurry = false;
    double m_G = 0, m_x = 0, m_y = 0, m_t = 0; // m_y: ayakların yerden yüksekliği, piksel

private:
    void release()
    {
        if (!pet->puppet())
            return;
        pet->setPuppetFeet({m_x, m_G});
        pet->setPuppet(false);
        pet->place({m_x, m_G}, {0, 0});
        m_y = 0;
    }
    void finish()
    {
        m_win->want(false);
        m_st = St::Off;
    }
    void place()
    {
        const double x = pet->puppet() ? m_x : fx(), w = reach() * S;
        m_win->setArea(QRectF(x - w, m_G - 330 * S, 2 * w, 334 * S));
    }
    void paint(QPainter& p) const
    {
        scenery(p);
        if (!pet->puppet())
            return;
        p.save();
        p.translate(m_x, m_G - m_y);
        p.scale(S, S);
        p.translate(0, -lift());
        p.rotate(tilt());
        pet->robot().paint(p, {0, 0}, 1.0);
        p.restore();
    }

    PropWindow* m_win = nullptr;
    St m_st = St::Go;
    bool m_shook = false;
    double m_puffT = 0;
};

// Kıvrılıp top olur, karların üstünde yuvarlanır
class Roll final : public Romp {
public:
    using Romp::Romp;
    Playground::Kind kind() const override { return Playground::Kind::Roll; }
    std::optional<Mood> mood() const override { return Mood::Laugh; }

private:
    void hello() override { say(pick({QStringLiteral("Yuvarlanıyorum, çekil! 🌀"), QStringLiteral("Top oldum! 🌀"), QStringLiteral("Tekerlek modu 😎")}), 1800); }
    void started() override
    {
        // Tam tur sayısı kadar yol: açılınca ayaklarının üstünde olur
        const double lap = 2 * kPi * kRadius * S;
        m_laps = std::clamp(int(room() / lap), 1, 3);
        m_from = m_x;
        face(m_dir);
        hold();
        sfx(Sound::Fx::Whoosh, .8, .6);
    }
    bool play(double dt) override
    {
        Beast& b = robot().beast;
        const double len = .55 + .62 * m_laps, u = clampd((m_t - .28) / len, 0, 1);
        b.bend = smooth(m_t / .3) * (1 - smooth((m_t - .28 - len + .06) / .32));
        // Hızla başlar, sona doğru yavaşlar
        const double k = u < .12 ? u * u / .24 / (1 - .06) : (u - .06) / .94, e = k * (1.35 - .35 * k);
        const double turn = 360.0 * m_laps * std::min(1.0, e);
        b.spin = u >= 1 ? 0 : turn;
        const double x = m_from + m_dir * std::min(1.0, e) * m_laps * 2 * kPi * kRadius * S, before = m_x;
        m_x = x;
        if (std::abs(x - before) > .5)
            plough(before - m_dir * 26 * S, x + m_dir * 10 * S, -m_dir * 60);
        m_hop = std::abs(std::sin(turn * kPi / 180)) * 5;
        (void)dt;
        if (m_t < .28 + len + .3)
            return false;
        b.bend = b.spin = 0;
        feel(Mood::Laugh, 2.5);
        sfx(Sound::Fx::Boing, 1.1, .6);
        say(pick({QStringLiteral("Başım döndü 😵‍💫"), QStringLiteral("Bir daha! 😄"), QStringLiteral("Vıııın! 🌀")}), 1800);
        return true;
    }
    double lift() const override { return 63 * pet->robot().beast.bend + m_hop * pet->robot().beast.bend; }

    static constexpr double kRadius = 88; // topun yarıçapı, birim
    int m_laps = 1;
    double m_from = 0, m_hop = 0;
};

// Sansargillerin oyun dansı: kamburunu çıkarır, kuyruğunu kabartır, yan yan zıplar. Müzik varsa her vuruşta yere basar.
class Dance final : public Romp {
public:
    using Romp::Romp;
    Dance(Playground* pg, DanceCue cue)
        : Romp(pg), m_cue(std::move(cue))
    {
    }
    Playground::Kind kind() const override { return m_cue.rhythm ? Playground::Kind::Reflex : Playground::Kind::Dance; }

private:
    void hello() override
    {
        if (!m_cue.rhythm)
            say(pick({QStringLiteral("Dans vakti! 💃"), QStringLiteral("Keyfim yerinde! 🎶"), QStringLiteral("Bak şimdi 😼")}), 1800);
        else if (!m_cue.line.isEmpty())
            say(m_cue.line, 3000);
    }
    void started() override
    {
        m_x0 = m_x;
        m_from = m_cue.rhythm ? std::ceil(m_cue.rhythm->beat.count(Audio::clock())) : 0;
        m_last = m_cue.rhythm ? 1 << 30 : 10;
        hold();
    }
    double beats() const { return m_cue.rhythm ? m_cue.rhythm->beat.count(Audio::clock()) - m_from : m_t / .38; }
    bool play(double dt) override
    {
        Beast& b = robot().beast;
        const double c = std::max(0.0, beats());
        const int n = int(c);
        const bool cut = m_hurry || (m_cue.rhythm && (m_cue.rhythm->over || m_t > m_cue.sec));
        if (cut && m_last > std::max(n + 1, 3))
            m_last = m_cue.rhythm ? n + 1 : std::max(n + 1, 3);
        const bool over = n >= m_last;
        if (over)
            m_out += dt;
        const double on = smooth(m_t / .25) * (1 - smooth(m_out / .3));
        // Uzun dansta sekiz vuruşta bir figür değişir: yan yan zıplar, olduğu yerde döner, alçakta kıvırır
        const int phrase = m_cue.rhythm ? (n / 8) % 3 : 0;
        const double hop = m_cue.calm || phrase == 2 ? 14 : 34;
        b.dance = on * (phrase == 2 ? .75 : 1);
        b.bend = .30 * on;
        if (n != m_beat && !over) {
            m_beat = n;
            if (n && (phrase == 1 || n % 2 == 0))
                m_face = -m_face;
            m_a = m_b;
            m_b = clampd((n % 2 ? -1 : 1) * (phrase == 0 ? rnd(20, 46) : phrase == 1 ? 6 : rnd(10, 18)), -60, 60);
            if (!m_cue.rhythm) // müziğin üstüne ses çıkarmaz
                sfx(n % 3 == 2 ? Sound::Fx::Giggle : Sound::Fx::Bop, rnd(1.2, 1.5), .35);
            if (snowy() && n)
                pg->snow()->burst({m_x, m_G - 5}, 0, 6, {0, -110}, 90);
        }
        b.turnTo = m_face;
        b.turn += clampd(m_face - b.turn, -dt * 12, dt * 12);
        const double h = c - n, s = over ? 0 : std::sin(h * kPi);
        m_y = hop * S * s;
        m_x = m_x0 + (over ? m_b : lerp(m_a, m_b, smooth(h))) * S;
        m_tilt = 9 * s * (m_beat % 2 ? 1 : -1);
        if (!over || m_out < .32)
            return false;
        b.dance = b.bend = 0;
        feel(Mood::Happy, 2);
        return true;
    }
    bool wet() const override { return false; }
    double tilt() const override { return m_tilt; }

    DanceCue m_cue;
    int m_beat = -1, m_face = 1, m_last = 0;
    double m_x0 = 0, m_a = 0, m_b = 0, m_tilt = 0, m_from = 0, m_out = 0;
};

// Koşup karnının üstüne atlar, burnuyla karı yararak kayar
class Slide final : public Romp {
public:
    using Romp::Romp;
    Playground::Kind kind() const override { return Playground::Kind::Slide; }
    std::optional<Mood> mood() const override { return Mood::Laugh; }

private:
    void hello() override { say(pick({QStringLiteral("Kayıyoruuum! ⛸️"), QStringLiteral("Karnım kızak 😎"), QStringLiteral("Yol açın! ❄️")}), 1800); }
    void started() override { m_from = m_x; }
    bool play(double dt) override
    {
        Beast& b = robot().beast;
        if (!m_down) { // hız alır
            const double run = std::min(190.0, room() * .3), to = m_from + m_dir * run;
            pet->setSpeed(2.6);
            if (!pet->walkOnGround(to) && m_t < 3)
                return false;
            pet->setSpeed(1);
            m_down = true;
            m_t = 0;
            m_x = fx();
            m_from = m_x;
            m_len = clampd(room(), 60, rnd(420, 620));
            face(m_dir);
            hold();
            sfx(Sound::Fx::Whoosh, 1.1, .7);
            return false;
        }
        constexpr double sec = 1.75;
        const double u = clampd(m_t / sec, 0, 1), v = 1 - u;
        b.flat = smooth(m_t / .22) * (1 - smooth((m_t - sec - .25) / .3));
        m_y = 40 * S * std::sin(clampd(m_t / .26, 0, 1) * kPi) * .8;
        const double before = m_x;
        m_x = m_from + m_dir * m_len * (1 - v * v);
        const double speed = std::abs(m_x - before) / std::max(dt, .001);
        if (snowy() && m_t > .2) {
            const double nose = m_x + m_dir * 96 * S;
            m_pile += pg->snow()->take(m_area, std::min(before, m_x) - 40 * S, std::max(before, m_x) + 40 * S);
            // Yardığı kar iki yana ve arkasına saçılır, çoğu burnunun önünde yığılır
            if ((m_sprayT -= dt) <= 0 && speed > 30) {
                m_sprayT = .04;
                const double out = std::min(m_pile * .16, 14.0);
                m_pile -= out;
                pg->snow()->burst({nose - m_dir * 30 * S, m_G - 8}, out, 3, {m_dir * speed * .35, -70 - speed * .32}, 40 + speed * .18);
            }
            if (u >= 1 && m_pile > 0)
                pg->snow()->add(m_area, nose + m_dir * 26 * S, std::exchange(m_pile, 0.0));
        }
        if (m_t < sec + .6)
            return false;
        b.flat = 0;
        feel(Mood::Laugh, 2);
        say(pick({QStringLiteral("Bir tur daha! 😄"), QStringLiteral("Burnuma kar doldu 🥶"), QStringLiteral("Rekor kırdım! 🏆")}), 1800);
        return true;
    }

    bool m_down = false;
    double m_from = 0, m_len = 300, m_pile = 0, m_sprayT = 0;
};

// Burnuyla kartopu yuvarlar; top büyür büyür, sonunda üstüne atlayıp dağıtır
class BigBall final : public Romp {
public:
    using Romp::Romp;
    Playground::Kind kind() const override { return Playground::Kind::BigBall; }

private:
    void hello() override { say(pick({QStringLiteral("Dev bir top yapacağım ⚪"), QStringLiteral("Yuvarla yuvarla… ⚪"), QStringLiteral("Bu top büyüyecek 😼")}), 1800); }
    void started() override
    {
        m_from = m_x;
        m_to = m_x + m_dir * clampd(room() - 80 * S, 140, rnd(280, 450));
        pet->setSpeed(1);
        m_ballX = m_x + m_dir * 140 * S;
    }
    bool play(double dt) override
    {
        if (!m_jump) {
            const bool there = pet->walkOnGround(m_to) || m_hurry || m_t > 22;
            const double u = clampd(std::abs(fx() - m_from) / std::max(1.0, std::abs(m_to - m_from)), 0, 1);
            const double want = 13 + 21 * std::pow(u, .7);
            m_r += (want - m_r) * (1 - std::exp(-dt * 6));
            // Burnunun hemen önünde durur; yalnızca itildiği kadar döner
            const double x = fx() + m_dir * (122 + m_r) * S, before = m_ballX;
            if (robot().walking > .3)
                m_ballX += (x - m_ballX) * (1 - std::exp(-dt * 14));
            m_turn += (m_ballX - before) / std::max(4.0, m_r * S);
            if (snowy() && std::abs(m_ballX - before) > .2)
                m_mass += pg->snow()->take(m_area, m_ballX - 12 * S, m_ballX + 12 * S);
            if (!there)
                return false;
            if (m_wait == 0) {
                say(pick({QStringLiteral("Şimdi izle… 😼"), QStringLiteral("Ve final! 💥"), QStringLiteral("Hoop! 💥")}), 1300);
                face(m_dir);
            }
            m_wait += dt;
            robot().beast.low = 1;
            if (m_wait < .8)
                return false;
            m_jump = true;
            m_t = 0;
            m_x = fx();
            m_from = m_x;
            hold();
            sfx(Sound::Fx::Boing, .95, .7);
            return false;
        }
        const double u = clampd(m_t / .46, 0, 1);
        robot().air = std::sin(u * kPi);
        m_x = lerp(m_from, m_ballX - m_dir * 30 * S, u);
        m_y = 150 * S * std::sin(std::min(u, 1.0) * kPi) * (1 - .15 * u);
        if (!m_burst && u > .82) {
            m_burst = true;
            if (snowy()) {
                pg->snow()->burst({m_ballX, m_G - m_r * S}, m_mass * .9 + 30, 26, {m_dir * 60.0, -230}, 260);
                pg->snow()->burst({m_ballX, m_G - m_r * S}, 0, 18, {0, -160}, 330);
            }
            sfx(Sound::Fx::Bop, .7, 1);
            feel(Mood::Laugh, 2.5);
        }
        if (m_t < .6)
            return false;
        say(pick({QStringLiteral("Paramparça! 😄"), QStringLiteral("Güm! ❄️"), QStringLiteral("En sevdiğim kısmı bu 😎")}), 1800);
        return true;
    }
    double reach() const override { return 250; }
    void scenery(QPainter& p) const override
    {
        if (m_burst || m_r < 1)
            return;
        p.save();
        p.translate(m_ballX, m_G - m_r * S * .94);
        p.scale(m_r * S / 30, m_r * S / 30);
        Sculpt::sculpt(p, Sculpt::Part::Snowball);
        // Yuvarlandıkça dönen ezikler; topun ışığı yerinde kalır
        p.setPen(Qt::NoPen);
        for (int i = 0; i < 9; ++i) {
            const double a = m_turn + i * .698, lat = -.75 + 1.5 * std::fmod(i * .618, 1.0), z = std::cos(a * 1.0 + i * 2.1);
            const double rr = 25 * std::sqrt(1 - lat * lat * .8);
            if (z < .05)
                continue;
            const QPointF c(std::sin(a + i * 2.1) * rr, lat * 21 + 5 * std::sin(a));
            p.setBrush(QColor(120, 155, 205, int(58 * z)));
            p.drawEllipse(c, 4.2 * z + .8, 3.1);
            p.setBrush(QColor(255, 255, 255, int(150 * z)));
            p.drawEllipse(c + QPointF(.8, 1.5), 3.4 * z + .5, 1.7);
        }
        p.restore();
    }

    bool m_jump = false, m_burst = false;
    double m_from = 0, m_to = 0, m_ballX = 0, m_r = 0, m_turn = 0, m_mass = 0, m_wait = 0;
};

} // namespace

std::unique_ptr<Playground::Activity> makeRomp(Playground* pg, Playground::Kind k)
{
    const bool snow = pg->snow() && pg->snow()->on();
    switch (k) {
    case Playground::Kind::Roll: return std::make_unique<Roll>(pg);
    case Playground::Kind::Dance: return std::make_unique<Dance>(pg);
    case Playground::Kind::Slide: return snow ? std::make_unique<Slide>(pg) : nullptr;
    case Playground::Kind::BigBall: return snow ? std::make_unique<BigBall>(pg) : nullptr;
    default: return nullptr;
    }
}

std::unique_ptr<Playground::Activity> makeWeaselDance(Playground* pg, const DanceCue& cue)
{
    return std::make_unique<Dance>(pg, cue);
}

std::unique_ptr<Playground::Activity> makeBurrow(Playground* pg)
{
    return std::make_unique<Burrow>(pg);
}
