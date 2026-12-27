#include "FilesPlay.h"
#include "PlayCore.h"
#include "Tidy.h"

#include <array>
#include <utility>

using namespace PlayKit;

namespace {

enum Paper { Picture, Text, Film, Music, Archive, Setup, Unknown };

const QColor kPaperInk(0x9A, 0xA7, 0xB3);
const QColor kTint[] = {QColor(0x6F, 0xB7, 0xE8), QColor(0x4B, 0x8B, 0xE0), QColor(0x8E, 0x6B, 0xD8), QColor(0xEF, 0x6F, 0x9B),
                        QColor(0xF2, 0xB1, 0x3C), QColor(0x4F, 0xB0, 0x7A), QColor(0x9A, 0xA7, 0xB3)};

Paper kindOf(const QString& file)
{
    static const QStringList order{QStringLiteral("Resimler"), QStringLiteral("Belgeler"), QStringLiteral("Videolar"),
                                   QStringLiteral("Müzikler"), QStringLiteral("Arşivler"), QStringLiteral("Kurulumlar")};
    const qsizetype i = order.indexOf(Tidy::folderOf(file));
    return i < 0 ? Unknown : Paper(i);
}

// Köşesi kıvrık bir kâğıt, ortası (0,0), 30x38 birim; üstünde türünün resmi
void paintPaper(QPainter& p, Paper kind, double line = 2)
{
    QPainterPath page;
    page.moveTo(-15, -17);
    page.quadTo(-15, -19, -13, -19);
    page.lineTo(6, -19);
    page.lineTo(15, -10);
    page.lineTo(15, 17);
    page.quadTo(15, 19, 13, 19);
    page.lineTo(-13, 19);
    page.quadTo(-15, 19, -15, 17);
    page.closeSubpath();
    fillStroke(p, page, vgrad(-19, 19, Qt::white, QColor(0xE9, 0xEF, 0xF5)), line);
    QPainterPath fold;
    fold.moveTo(6, -19);
    fold.lineTo(6, -10);
    fold.lineTo(15, -10);
    fold.closeSubpath();
    fillStroke(p, fold, QColor(0xCF, 0xDB, 0xE6), line * .7);

    const QColor c = kTint[kind];
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    switch (kind) {
    case Picture: {
        p.fillPath(roundRect(-10, -6, 20, 18, 2), QColor(0xBF, 0xE4, 0xF8));
        p.setBrush(QColor(0xFF, 0xD2, 0x4A));
        p.drawEllipse(QPointF(-5, -1.5), 2.6, 2.6);
        QPainterPath hill;
        hill.moveTo(-10, 11);
        hill.lineTo(-2, 3);
        hill.lineTo(2, 7);
        hill.lineTo(6, 2);
        hill.lineTo(10, 8);
        hill.lineTo(10, 12);
        hill.lineTo(-10, 12);
        hill.closeSubpath();
        p.fillPath(hill, QColor(0x5D, 0xB0, 0x6B));
        break;
    }
    case Text:
        p.fillPath(roundRect(-10, -12, 11, 4, 1.5), c);
        for (int i = 0; i < 4; ++i)
            p.fillPath(roundRect(-10, -4 + i * 5, i == 3 ? 12 : 20, 2.2, 1), kPaperInk);
        break;
    case Film: {
        p.fillPath(roundRect(-10, -6, 20, 17, 3), c);
        QPainterPath play;
        play.moveTo(-3, -2);
        play.lineTo(5, 2.5);
        play.lineTo(-3, 7);
        play.closeSubpath();
        p.fillPath(play, Qt::white);
        break;
    }
    case Music:
        p.drawEllipse(QPointF(-5, 9), 3.6, 2.8);
        p.drawEllipse(QPointF(6, 7), 3.6, 2.8);
        p.strokePath([] {
            QPainterPath n;
            n.moveTo(-2, 9);
            n.lineTo(-2, -5);
            n.lineTo(9, -7);
            n.lineTo(9, 7);
            return n;
        }(), roundPen(c, 2.4));
        break;
    case Archive:
        p.fillPath(roundRect(-10, -5, 20, 17, 2.5), c);
        for (int i = 0; i < 4; ++i)
            p.fillRect(QRectF(i % 2 ? 0 : -3, -5 + i * 3, 3, 3), Qt::white);
        fillStroke(p, roundRect(-3, 7, 6, 4, 1), Qt::white, 1);
        break;
    case Setup:
        p.fillPath(roundRect(-2.6, -8, 5.2, 11, 1), c);
        {
            QPainterPath arrow;
            arrow.moveTo(-7.5, 1);
            arrow.lineTo(7.5, 1);
            arrow.lineTo(0, 8.5);
            arrow.closeSubpath();
            p.fillPath(arrow, c);
        }
        p.fillPath(roundRect(-9, 10.5, 18, 2.6, 1), c);
        break;
    case Unknown:
        for (int i = 0; i < 3; ++i)
            p.fillPath(roundRect(-10, -4 + i * 5, i == 2 ? 12 : 20, 2.2, 1), kPaperInk);
        break;
    }
}

// Havadan süzülen, yerde duran, kucağa ya da çukura uçan kâğıt. Birimler robotunkidir: yer 0, yukarısı eksi.
struct Sheet {
    enum class St { Fall, Lie, Fly, Held, Gone };
    QPointF p, from, to;
    Paper kind = Text;
    double rot = 0, rotFrom = 0, rotTo = 0, wait = 0, u = 0, sec = .4, arc = 60, sway = 0, shrink = 0;
    St st = St::Fall, then = St::Held;

    void fly(QPointF where, double turn, double seconds, double height, St after, double smaller = 0)
    {
        from = p;
        to = where;
        rotFrom = rot;
        rotTo = turn;
        u = 0;
        sec = seconds;
        arc = height;
        then = after;
        shrink = smaller;
        st = St::Fly;
    }
    // Yere ya da hedefe vardığı karede true
    bool step(double dt, double floor)
    {
        if (st == St::Fall) {
            if ((wait -= dt) > 0)
                return false;
            u += dt;
            p.ry() += 300 * dt;
            p.rx() += std::cos(u * 6 + sway) * 80 * dt;
            rot = std::sin(u * 6 + sway) * 34;
            if (p.y() < floor)
                return false;
            p.setY(floor);
            rot = rotTo;
            st = St::Lie;
            return true;
        }
        if (st != St::Fly)
            return false;
        u = std::min(1.0, u + dt / sec);
        const double k = smooth(u);
        p = from + (to - from) * k - QPointF(0, arc * std::sin(kPi * u));
        rot = lerp(rotFrom, rotTo, k);
        if (u < 1)
            return false;
        st = then;
        return true;
    }
    void paint(QPainter& painter) const
    {
        if (st == St::Gone || (st == St::Fall && wait > 0))
            return;
        painter.save();
        painter.translate(p);
        if (st == St::Lie) { // yerde yatık durur
            painter.scale(1, .42);
            painter.rotate(rot);
        } else {
            painter.rotate(rot);
        }
        const double s = st == St::Fly ? 1 - shrink * smooth(u) : 1;
        painter.scale(s, s);
        paintPaper(painter, kind);
        painter.restore();
    }
};

// Üst üste duran kâğıtların yandan görünüşü; en üsttekinin yeri (0, -4n)
void paintPile(QPainter& p, int n, double lean, double width = 44)
{
    for (int i = 0; i < n; ++i) {
        const double off = std::sin(i * 2.4) * 4 + lean * i;
        fillStroke(p, roundRect(-width / 2 + off, -4.6 * (i + 1), width, 5.6, 1.6), i % 2 ? QColor(0xF3, 0xF7, 0xFA) : QColor(Qt::white), 1.7);
        p.fillRect(QRectF(-width / 2 + off + 3, -4.6 * (i + 1) + 1.6, 5, 2.4), kTint[(i * 5 + 1) % 6]);
    }
}

// ---------------------------------------------------------------- toplama

// İki karakterin ortak yanı: sahnenin iki penceresi (arkası ve önü), kâğıtlar, yerine yürüme, toplanma
class Papers : public Playground::Activity {
public:
    using Activity::Activity;

    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->bedState() != PetWindow::Bed::None)
            return false;
        const QRect a = pet->screenArea();
        const double need = (reach() + kSide) * S;
        if (a.width() < need + kSide * S)
            return false;
        m_G = a.bottom() + 1;
        m_dir = a.right() - fx() > fx() - a.left() ? 1 : -1; // ekranın boş tarafına
        m_x0 = m_dir > 0 ? clampd(fx(), a.left() + kSide * S, a.right() - need) : clampd(fx(), a.left() + need, a.right() - kSide * S);
        const double x1 = m_x0 + m_dir * (reach() + kSide - 20) * S, x2 = m_x0 - m_dir * (kSide - 20) * S;
        for (PropWindow** w : {&m_back, &m_front}) {
            *w = makeWindow();
            (*w)->setArea(QRectF(std::min(x1, x2), m_G - kTall * S, std::abs(x1 - x2), (kTall + 6) * S));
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
        robot().digging = false;
    }
    bool done() const override { return m_fade <= 0; }

    void step(double dt) override
    {
        if (pet->mode() == PetWindow::Mode::Drag)
            stop();
        m_t += dt;
        if (m_wait) {
            if (m_going && m_t > 12)
                m_going = false, m_fade = 0;
            else if (m_going && pet->walkOnGround(m_x0)) {
                m_wait = false;
                m_t = 0;
                m_back->want(true);
                m_front->want(true);
                m_front->raise(); // kâğıtlar kucağında, onun önünde
                opened();
            }
            return;
        }
        if (m_going && act(dt))
            m_going = false;
        if (!m_going) {
            m_fade = std::max(0.0, m_fade - dt / .45);
            pet->setLean(0);
        }
        m_back->update();
        m_front->update();
    }

protected:
    static constexpr double kSide = 130, kTall = 290;

    virtual double reach() const = 0; // sahnenin m_dir yönünde uzandığı yer, birim
    virtual void opened() = 0;
    virtual bool act(double dt) = 0;  // bitince true
    virtual void draw(QPainter& p, bool front) const = 0;

    double at() const { return (fx() - m_x0) / S * m_dir; } // yürüdüğü yol, birim
    void scatter(int n, double x1, double x2, double spread)
    {
        for (int i = 0; i < n; ++i) {
            Sheet s;
            s.kind = Paper((i * 5 + 1) % 6);
            s.p = {m_dir * (lerp(x1, x2, n > 1 ? double(i) / (n - 1) : .5) + rnd(-8, 8)), -kTall + rnd(0, 26)};
            s.rotTo = rnd(-24, 24);
            s.wait = spread * i / n;
            s.sway = rnd(0, 6.28);
            m_sheets.push_back(s);
        }
    }

    PropWindow *m_back = nullptr, *m_front = nullptr;
    int m_dir = 1;
    double m_G = 0, m_x0 = 0, m_t = 0, m_fade = 1;
    std::vector<Sheet> m_sheets;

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

class Filing final : public Papers {
public:
    using Papers::Papers;
    std::optional<Mood> mood() const override { return m_st == St::Proud ? Mood::Laugh : Mood::Happy; }

private:
    enum class St { Rain, Gather, File, Kick, Proud };
    static constexpr double kCabinet = 372, kStand = 254, kDrawer = 37, kHigh = 134;
    static constexpr int kSheets = 8;

    double reach() const override { return kCabinet; }
    void opened() override
    {
        scatter(kSheets, 52, 216, .5);
        pet->glance({m_dir * .7, -.8}, .8);
        sfx(Sound::Fx::Sprout, .9);
    }
    void enter(St s)
    {
        m_st = s;
        m_t = 0;
    }
    QPointF lap(int n) const { return {m_dir * at(), -33 - 4.6 * n}; } // kucağındaki n. kâğıdın yeri
    int drawerOf(int i) const { return i * 3 / kSheets; }

    bool act(double dt) override
    {
        Robot& r = robot();
        m_pop = std::min(1.0, m_pop + dt / .45);
        for (Sheet& s : m_sheets) {
            if (s.st == Sheet::St::Fly && s.then == Sheet::St::Held)
                s.to = lap(m_lap);
            if (!s.step(dt, -4))
                continue;
            if (s.st == Sheet::St::Held)
                ++m_lap;
            else if (s.st == Sheet::St::Gone)
                sfx(Sound::Fx::Pop, 1.15 + .04 * m_filed, .5);
        }
        m_sway += (m_st == St::Gather ? std::sin(m_t * 15) * .5 : 0) * dt * 9 - m_sway * dt * 6;
        const bool full = m_lap > 0;
        r.heldSide = m_dir;
        r.armPose += ((full && m_st != St::Proud ? 1 : 0) - r.armPose) * (1 - std::exp(-dt * 10));
        r.armAngle = 6;

        switch (m_st) {
        case St::Rain:
            if (m_t > 1.15)
                enter(St::Gather);
            break;
        case St::Gather: {
            pet->setSpeed(1.35);
            const bool there = pet->walkOnGround(m_x0 + m_dir * kStand * S);
            for (Sheet& s : m_sheets)
                if (s.st == Sheet::St::Lie && (std::abs(s.p.x()) < at() + 34 || there)) {
                    s.fly(lap(m_lap), 0, .26, 44, Sheet::St::Held);
                    sfx(Sound::Fx::Pop, rnd(.9, 1.2), .6);
                }
            if (there && m_lap == kSheets) {
                enter(St::File);
                pet->glance({m_dir * 1.0, .1}, 2.6);
            } else if (m_t > 6) {
                return true;
            }
            break;
        }
        case St::File: {
            constexpr double every = .24, first = .32;
            if (m_filed < kSheets && m_t > first + every * m_filed) {
                Sheet& s = m_sheets[size_t(m_filed)];
                s.p = lap(--m_lap);
                s.kind = Paper(m_filed % 6);
                s.fly({m_dir * kCabinet + rnd(-12, 12), slot(drawerOf(m_filed)) - 6}, rnd(-14, 14), .4, 46, Sheet::St::Gone, .35);
                ++m_filed;
            }
            for (int k = 0; k < 3; ++k) {
                const int a = (k * kSheets + 2) / 3, b = ((k + 1) * kSheets + 2) / 3; // bu çekmecenin ilk ve son+1 kâğıdı
                const double from = first + every * a - .2, to = first + every * (b - 1) + .5;
                const double want = m_t < from ? 0 : m_t < to ? 1 : k == 2 ? .45 : 0; // sonuncusu sıkışır
                const double before = m_open[size_t(k)];
                m_open[size_t(k)] += clampd(want - before, -dt * 6, dt * 6);
                if (before > .5 && m_open[size_t(k)] <= .5 && k < 2)
                    sfx(Sound::Fx::Bop, .8 + .1 * k, .5);
            }
            if (m_t > first + every * kSheets + .85) {
                enter(St::Kick);
                pet->glance({m_dir * .8, .8}, .8);
            }
            break;
        }
        case St::Kick: // sıkışan çekmeceye bir tekme
            r.kickSide = m_dir;
            r.kick = std::sin(kPi * clampd((m_t - .25) / .4, 0, 1));
            if (m_t > .42 && m_open[2] > 0) {
                m_open[2] = 0;
                m_jolt = 1;
                sfx(Sound::Fx::Bop, .65);
                r.squashImpulse(1.2);
            }
            if (m_t > .8) {
                r.kick = 0;
                enter(St::Proud);
                sfx(Sound::Fx::Tada);
                feel(Mood::Laugh, 2);
                r.heldSide = 1;
                r.wave(1.1);
            }
            break;
        case St::Proud:
            r.armPose = 0;
            if (m_t > 1.3)
                return true;
            break;
        }
        m_jolt *= std::exp(-dt * 5);
        return false;
    }
    static double slot(int k) { return -kHigh + 12 + k * (kDrawer + 2); }

    void draw(QPainter& p, bool front) const override
    {
        if (!front) {
            p.save();
            p.translate(m_dir * kCabinet, 0);
            const double pop = easeOutBack(m_pop);
            p.scale(pop, pop);
            p.rotate(std::sin(m_t * 34) * 2.4 * m_jolt);
            cabinet(p);
            p.restore();
            for (const Sheet& s : m_sheets)
                if (s.st == Sheet::St::Lie || s.st == Sheet::St::Fall)
                    s.paint(p);
            return;
        }
        for (const Sheet& s : m_sheets)
            if (s.st == Sheet::St::Fly)
                s.paint(p);
        if (m_lap > 0) {
            const Robot& r = pet->robot();
            p.save();
            p.translate(m_dir * at(), 0);
            p.rotate(r.lean);
            p.translate(0, -31 - std::abs(std::sin(r.walkPh)) * 3 * r.walking);
            paintPile(p, m_lap, m_sway, 64);
            for (int s : {-1, 1}) // başparmakları
                fillStroke(p, roundRect(s * 31 - 6, -9, 12, 11, 5.5), vgrad(-9, 2, QColor(0xFF, 0xC4, 0x52), QColor(0xE5, 0x8A, 0x00)), 2.2);
            p.restore();
        }
    }

    void cabinet(QPainter& p) const
    {
        const double w = 100;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(15, 25, 35, 50));
        p.drawEllipse(QPointF(0, 0), w * .6, 5);
        for (int s : {-1, 1})
            fillStroke(p, roundRect(s * (w / 2 - 14) - 6, -8, 12, 9, 2), QColor(0x3B, 0x47, 0x52), 2.4);
        fillStroke(p, roundRect(-w / 2, -kHigh, w, kHigh - 5, 7), vgrad(-kHigh, 0, QColor(0x8F, 0xB9, 0xC9), QColor(0x5C, 0x8A, 0x9E)), 3);
        p.fillPath(roundRect(-w / 2 + 4, -kHigh + 3, w - 8, 4, 2), QColor(255, 255, 255, 110));
        const QColor label[] = {kTint[Picture], kTint[Archive], kTint[Setup]};
        for (int k = 0; k < 3; ++k) {
            const double y = slot(k), o = smooth(m_open[size_t(k)]);
            p.fillPath(roundRect(-w / 2 + 7, y, w - 14, kDrawer, 3), QColor(0x2E, 0x46, 0x52)); // çekmecenin içi
            if (o > .02) { // içindeki kâğıtların ucu
                p.save();
                p.setClipRect(QRectF(-w / 2 + 8, y - 14, w - 16, kDrawer));
                for (int i = 0; i < 5; ++i)
                    fillStroke(p, roundRect(-36 + i * 15, y + 6 - 13 * o + (i * 7 % 5), 13, 24, 1.5), i % 2 ? QColor(0xF3, 0xF7, 0xFA) : QColor(Qt::white), 1.4);
                p.restore();
            }
            // Çekmece bize doğru açılır: önü büyür ve aşağı iner
            p.save();
            p.translate(0, y + kDrawer / 2 + 11 * o);
            p.scale(1 + .13 * o, 1 + .1 * o);
            fillStroke(p, roundRect(-w / 2 + 7, -kDrawer / 2, w - 14, kDrawer, 4), vgrad(-kDrawer / 2, kDrawer / 2, QColor(0xDF, 0xEE, 0xF3), QColor(0xA9, 0xC8, 0xD4)), 2.4);
            fillStroke(p, roundRect(-19, -11, 38, 11, 2), Qt::white, 1.6);
            p.fillPath(roundRect(-15, -8, 8, 5, 1), label[k]);
            p.fillPath(roundRect(-4, -7, 18, 3, 1), kPaperInk);
            fillStroke(p, roundRect(-13, 5, 26, 6, 3), QColor(0xFF, 0xB0, 0x2E), 1.8);
            p.restore();
        }
    }

    St m_st = St::Rain;
    int m_lap = 0, m_filed = 0;
    double m_pop = 0, m_jolt = 0, m_sway = 0;
    std::array<double, 3> m_open{};
};

// Porsuk: çukur kazar, o sırada kâğıtlar sırtına yağar; silkelenip çukura döker, arkasını dönüp üstünü örter
class Burying final : public Papers {
public:
    using Papers::Papers;
    std::optional<Mood> mood() const override { return m_st == St::Dig || m_st == St::Cover ? Mood::Calm : Mood::Happy; }

private:
    enum class St { Dig, Look, Tip, Cover, Proud };
    static constexpr double kHole = 118;
    static constexpr int kSheets = 7;

    double reach() const override { return kHole + 90; }
    void opened() override
    {
        face(m_dir);
        scatter(kSheets, -46, 22, 1.3);
        for (Sheet& s : m_sheets)
            s.wait += .5;
    }
    void face(int dir) { robot().beast.turnTo = dir; }
    void enter(St s)
    {
        m_st = s;
        m_t = 0;
    }
    double backY() const { return -109 - 7 * pet->robot().beast.dig; }

    bool act(double dt) override
    {
        Robot& r = robot();
        for (Sheet& s : m_sheets) {
            if (!s.step(dt, backY() - 4.6 * m_load))
                continue;
            if (s.st == Sheet::St::Lie) { // sırtına kondu
                s.st = Sheet::St::Held;
                ++m_load;
                r.squashImpulse(.5);
                sfx(Sound::Fx::Pop, .9 + .05 * m_load, .6);
            } else if (s.st == Sheet::St::Gone) {
                sfx(Sound::Fx::Bop, rnd(1, 1.3), .4);
            }
        }
        for (Clod& c : m_clods) {
            c.v.ry() += 1500 * dt;
            c.p += c.v * dt;
        }
        m_clods.erase(std::remove_if(m_clods.begin(), m_clods.end(), [](const Clod& c) { return c.p.y() > 3; }), m_clods.end());

        switch (m_st) {
        case St::Dig:
            r.digging = m_t > .15;
            m_hole = smooth((m_t - .3) / 1.6);
            throwDirt(dt, m_t > .3, {m_dir * (kHole - 16.0), -4}, {-m_dir * 60.0, -330});
            if (m_t > 2.15 && m_load == kSheets) {
                r.digging = false;
                enter(St::Look);
                sfx(Sound::Fx::Hmm);
            }
            break;
        case St::Look: // sırtındakileri fark eder
            pet->glance({m_dir * .6, -.6}, .2);
            if (m_t > .55)
                enter(St::Tip);
            break;
        case St::Tip:
            if (m_load == kSheets && m_t < dt * 2)
                r.beast.shakeT = 1;
            if (m_load > 0 && m_t > .16 + .11 * (kSheets - m_load)) {
                Sheet& s = m_sheets[size_t(--m_load)];
                s.p = {-m_dir * 12.0, backY() - 4.6 * m_load - 8};
                s.fly({m_dir * (kHole + rnd(-10, 10)), 4}, rnd(-200, 200), .5, 74, Sheet::St::Gone, .25);
            }
            if (m_t > 1.55) {
                enter(St::Cover);
                face(-m_dir); // arka ayaklarıyla örtecek
            }
            break;
        case St::Cover:
            r.digging = m_t > .25 && m_t < 1.5;
            throwDirt(dt, r.digging, {m_dir * 62.0, -8}, {m_dir * 150.0, -300});
            m_mound = smooth((m_t - .45) / 1.05);
            if (m_t > 1.6) {
                enter(St::Proud);
                face(m_dir);
                feel(Mood::Laugh, 2);
                sfx(Sound::Fx::Tada, .9);
            }
            break;
        case St::Proud:
            m_sign = std::min(1.0, m_sign + dt / .4);
            if (m_t > .35 && !m_hopped) {
                m_hopped = true;
                pet->jump(.32);
            }
            if (m_t > 1.6 && pet->mode() == PetWindow::Mode::Ground)
                return true;
            break;
        }
        return false;
    }

    void throwDirt(double dt, bool on, QPointF from, QPointF v)
    {
        if (!on || (m_dirtT -= dt) > 0)
            return;
        m_dirtT = .035;
        m_clods.push_back({from + QPointF(rnd(-9, 9), 0), v + QPointF(rnd(-90, 90), rnd(-90, 60)), rnd(2.4, 6)});
    }

    void draw(QPainter& p, bool front) const override
    {
        const QColor top(0x9A, 0x6B, 0x45), low(0x6B, 0x45, 0x2A), line(0x3E, 0x26, 0x17);
        if (!front) {
            for (const Sheet& s : m_sheets)
                if (s.st == Sheet::St::Fall)
                    s.paint(p);
            return;
        }
        // Sırtındaki yığın bedenle birlikte sallanır
        if (m_load > 0) {
            p.save();
            p.translate(-m_dir * 12.0 + std::sin(m_t * 40) * 2.2 * pet->robot().beast.wave, backY() - pet->robot().stretch * 30);
            p.rotate(m_dir * 7 * pet->robot().beast.dig + std::sin(m_t * 21) * 1.6 * pet->robot().beast.dig);
            paintPile(p, m_load, std::sin(m_t * 5) * .5);
            p.restore();
        }
        // Çukura düşenler ağzın gerisinde kaybolur
        p.save();
        QPainterPath above;
        above.addRect(QRectF(-600, -kTall, 1200, kTall + 1));
        p.setClipPath(above);
        for (const Sheet& s : m_sheets)
            if (s.st == Sheet::St::Fly)
                s.paint(p);
        p.restore();
        p.save();
        p.translate(m_dir * kHole, 0);
        if (m_hole > .02 && m_mound < .98) {
            p.setPen(roundPen(line, 2));
            p.setBrush(vgrad(-7, 6, QColor(0x2A, 0x1A, 0x10), low));
            p.drawEllipse(QPointF(0, 0), 46 * m_hole, 8 * m_hole);
        }
        const auto heap = [&](double x, double w, double h) {
            if (h < 1)
                return;
            QPainterPath path;
            path.moveTo(x - w, 4);
            path.cubicTo(x - w * .62, 1, x - w * .5, -h, x, -h);
            path.cubicTo(x + w * .5, -h, x + w * .62, 1, x + w, 4);
            path.closeSubpath();
            p.fillPath(path, vgrad(-h, 3, top, low));
            p.strokePath(path, roundPen(line, 2));
        };
        const double sides = m_hole * (1 - m_mound);
        heap(-54, 24, 13 * sides);
        heap(54, 28, 18 * sides);
        if (m_sign > 0) { // üstüne küçük bir tabela diker
            p.save();
            p.translate(16, -18);
            p.scale(easeOutBack(m_sign), easeOutBack(m_sign));
            p.rotate(6);
            fillStroke(p, roundRect(-3, -34, 6, 38, 2), vgrad(-34, 4, kWood, kWoodLo), 2.2);
            fillStroke(p, roundRect(-21, -56, 42, 28, 4), vgrad(-56, -28, kWood.lighter(118), kWood), 2.6);
            QPainterPath folder;
            folder.moveTo(-11, -35);
            folder.lineTo(-11, -49);
            folder.lineTo(-3, -49);
            folder.lineTo(0, -46);
            folder.lineTo(11, -46);
            folder.lineTo(11, -35);
            folder.closeSubpath();
            fillStroke(p, folder, vgrad(-49, -35, QColor(0xFF, 0xD9, 0x72), QColor(0xF2, 0xB1, 0x3C)), 1.8);
            p.restore();
        }
        heap(0, 62, 30 * m_mound);
        p.restore();
        p.setPen(Qt::NoPen);
        for (const Clod& c : m_clods) {
            p.setBrush(c.r > 4 ? top : low);
            p.drawEllipse(c.p, c.r * 1.3, c.r * 1.1);
        }
    }

    struct Clod {
        QPointF p, v;
        double r;
    };
    St m_st = St::Dig;
    int m_load = 0;
    bool m_hopped = false;
    double m_hole = 0, m_mound = 0, m_sign = 0, m_dirtT = 0;
    std::vector<Clod> m_clods;
};

// ---------------------------------------------------------------- yeni inen dosya

class Catch final : public Playground::Activity {
public:
    Catch(Playground* pg, const QString& file, std::function<void()> clicked)
        : Activity(pg), m_kind(kindOf(file)), m_clicked(std::move(clicked))
    {
        const qsizetype dot = file.lastIndexOf(QLatin1Char('.'));
        m_suffix = dot > 0 ? file.mid(dot + 1).toUpper() : QString();
        if (m_suffix.size() > 5)
            m_suffix.clear();
    }

    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->bedState() != PetWindow::Bed::None)
            return false;
        const QRect a = pet->screenArea();
        m_side = robot().character().animal() ? (robot().beast.turnTo < 0 ? -1 : 1) : fx() + 150 * S < a.right() ? 1 : -1;
        m_win = makeWindow();
        m_win->paintFn = [this](QPainter& p) { paint(p); };
        m_win->pressFn = [this](QMouseEvent* e) {
            if (e->button() != Qt::LeftButton || m_t < kFall)
                return e->button() == Qt::LeftButton;
            if (const auto f = std::exchange(m_clicked, nullptr)) {
                f();
                sfx(Sound::Fx::Pop, 1.2);
                m_end = std::min(m_end, m_t + .5);
                m_bump = 1;
            }
            return true;
        };
        m_win->setCursor(Qt::PointingHandCursor);
        place();
        m_win->want(true);
        sfx(Sound::Fx::Twinkle, 1.1, .5);
        return true;
    }
    void stop() override { m_end = std::min(m_end, m_t); }
    bool done() const override { return m_t >= m_end + kFade; }

    void step(double dt) override
    {
        if (m_t == 0)
            m_win->raise();
        m_t += dt;
        if (pet->mode() != PetWindow::Mode::Ground)
            stop();
        Robot& r = robot();
        const bool on = m_t < m_end;
        r.heldSide = m_side;
        r.armPose += ((on && m_t > .25 ? 1 : 0) - r.armPose) * (1 - std::exp(-dt * 9));
        r.armAngle = 104 + std::sin(m_t * 3) * 4;
        if (on && !m_seen && m_t > kFall * .4) {
            m_seen = true;
            pet->glance({m_side * .9, -.35}, m_end - m_t);
        }
        m_bump *= std::exp(-dt * 7);
        place();
        m_win->update();
    }

private:
    static constexpr double kFall = .7, kFade = .35;

    // Kâğıdın ortası, ayak ortasına göre
    QPointF where() const
    {
        const Robot& r = pet->robot();
        const QPointF hold = r.character().animal() ? QPointF(m_side * (std::abs(r.character().grip(r).x()) + 20), r.character().grip(r).y() + 4)
                                                    : QPointF(m_side * 104.0, -92 + std::sin(m_t * 3) * 3);
        const double k = smooth(m_t / kFall);
        return hold + QPointF(std::sin(m_t * 7) * 26 * (1 - k), -190 * (1 - k));
    }
    void place()
    {
        const QPointF c = pet->feet() + where() * S;
        m_win->setArea(QRectF(c.x() - 52 * S, c.y() - 60 * S, 104 * S, 120 * S));
    }
    void paint(QPainter& p) const
    {
        const double k = smooth(m_t / kFall), gone = clampd((m_t - m_end) / kFade, 0, 1);
        p.translate(pet->feet() + where() * S);
        p.scale(S, S);
        p.setOpacity(1 - gone);
        p.rotate(std::sin(m_t * 7) * 22 * (1 - k) + m_side * 8 * k + std::sin(m_t * 2.6) * 3);
        const double s = 1.75 * (1 + .18 * m_bump) * (1 - .4 * smooth(gone));
        p.scale(s, s);
        paintPaper(p, m_kind, 1.7);
        if (!m_suffix.isEmpty()) { // altında türü yazar
            QFont f(QStringLiteral("Segoe UI"));
            f.setPixelSize(8);
            f.setWeight(QFont::Bold);
            const double w = std::max(20.0, QFontMetricsF(f).horizontalAdvance(m_suffix) + 8);
            fillStroke(p, roundRect(-w / 2, 13, w, 11, 4), kTint[m_kind], 1.5);
            p.setFont(f);
            p.setPen(Qt::white);
            p.drawText(QRectF(-w / 2, 13, w, 11), Qt::AlignCenter, m_suffix);
        }
    }

    PropWindow* m_win = nullptr;
    Paper m_kind;
    QString m_suffix;
    std::function<void()> m_clicked;
    int m_side = 1;
    bool m_seen = false;
    double m_t = 0, m_end = 6, m_bump = 0;
};

} // namespace

std::unique_ptr<Playground::Activity> makeFiling(Playground* pg)
{
    if (pg->pet()->robot().character().animal())
        return std::make_unique<Burying>(pg);
    return std::make_unique<Filing>(pg);
}

std::unique_ptr<Playground::Activity> makeCatch(Playground* pg, const QString& file, std::function<void()> clicked)
{
    return std::make_unique<Catch>(pg, file, std::move(clicked));
}
