#include "SortPlay.h"
#include "PaperKit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <utility>

using namespace PlayKit;

namespace {

const Paper kKinds[] = {Picture, Film, Text};

// Klasörün önü ile arkası ayrı çizilir: araya kâğıtlar, Gardi'nin eli, porsuğun kendisi girer. Dibinin ortası (0,0),
// 116x86 birim. full: 0 boş .. 1 tıka basa; open: önü bize doğru bu kadar açık.
constexpr double kHalf = 58, kRim = 70;

void folderBack(QPainter& p, double full)
{
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(15, 25, 35, 50));
    p.drawEllipse(QPointF(0, 0), kHalf * 1.12, 5);
    const double w = kHalf + 2 * full;
    QPainterPath a;
    a.moveTo(-w + 4, 0);
    a.lineTo(-w, -80);
    a.quadTo(-w, -86, -w + 6, -86);
    a.lineTo(-w + 34, -86);
    a.quadTo(-w + 39, -86, -w + 42, -81);
    a.lineTo(-w + 45, -76);
    a.lineTo(w - 5, -76);
    a.quadTo(w, -76, w, -71);
    a.lineTo(w - 4, 0);
    a.closeSubpath();
    fillStroke(p, a, vgrad(-86, 0, QColor(0xE9, 0xA5, 0x33), QColor(0xC9, 0x82, 0x1C)), 2.8);
}

void folderFront(QPainter& p, double full, double open)
{
    const double w = kHalf + 1 + 5 * full, top = -64 + 20 * open, lip = w + 9 * open; // açılan yüz bize doğru yatar
    QPainterPath a;
    a.moveTo(-w + 6, 2);
    a.quadTo(-w - 1, 2, -w - 1.5, -5);
    a.cubicTo(-w - 7 * full, -26, -lip - 5 * full, top + 22, -lip, top + 5);
    a.quadTo(-lip, top, -lip + 5, top);
    a.quadTo(0, top - 7 * full + 5 * open, lip - 5, top);
    a.quadTo(lip, top, lip, top + 5);
    a.cubicTo(lip + 5 * full, top + 22, w + 7 * full, -26, w + 1.5, -5);
    a.quadTo(w + 1, 2, w - 6, 2);
    a.closeSubpath();
    fillStroke(p, a, vgrad(top, 0, QColor(0xFF, 0xDC, 0x7A), QColor(0xF4, 0xB5, 0x40)), 2.8);
    p.strokePath([&] { // kenarındaki ışık
        QPainterPath l;
        l.moveTo(-lip + 9, top + 6);
        l.quadTo(0, top + 6 - 7 * full + 5 * open, lip - 9, top + 6);
        return l;
    }(), roundPen(QColor(255, 255, 255, 150), 2.4));
}

// Ağzından taşan kâğıtların uçları
void stuffing(QPainter& p, double full, double t, double stir)
{
    const int n = int(std::lround(full * 6));
    for (int i = 0; i < n; ++i) {
        const double x = (i * 5 % 6) * 17 - 42.5, s = std::sin(t * 9 + i * 2.1) * stir;
        p.save();
        p.translate(x, -72 - (i * 7 % 5) * 3 - 9 * std::max(0.0, s));
        p.rotate((i * 11 % 7 - 3) * 6 + s * 7);
        paintPaper(p, kKinds[i % 3], 1.9);
        p.restore();
    }
}

struct Fold {
    static constexpr double kFrom = 285, kTime = .34; // düştüğü yükseklik, süresi
    double x = 0, y = 0, size = 1, full = 1, open = 0, rot = 0, squash = 0;

    void place(QPainter& p) const
    {
        p.setOpacity(p.opacity() * clampd((kFrom + y) / 24, 0, 1)); // havada belirir
        p.translate(x, y);
        p.rotate(rot);
        p.scale(size * (1 + .16 * squash), size * (1 - .2 * squash));
    }
    // Havadan düşüşü; yere vardığı karede true
    bool fall(double t, double dt)
    {
        const bool before = t - dt < kTime;
        const double k = clampd(t / kTime, 0, 1);
        y = -kFrom * (1 - k * k);
        rot = 9 * (1 - k);
        if (t < kTime)
            return false;
        const double u = t - kTime;
        squash = std::exp(-u * 8) * std::cos(u * 26);
        return before;
    }
    void shadow(QPainter& p, double t) const // daha düşerken yerdeki gölgesi
    {
        const double k = clampd(t / kTime, 0, 1);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(15, 25, 35, int(60 * k)));
        p.drawEllipse(QPointF(x, 0), kHalf * size * (.3 + .8 * k), 5 * k);
    }
};

// ---------------------------------------------------------------- içine bakma

class Rummage final : public Stage {
public:
    Rummage(Playground* pg, std::shared_ptr<bool> enough)
        : Stage(pg), m_enough(std::move(enough))
    {
    }
    std::optional<Mood> mood() const override { return animal() ? Mood::Curious : Mood::Calm; } // meraklıyken gözü yukarıda kalır

private:
    static constexpr double kLook = 1.15; // bir kâğıdı çekip bakması
    bool animal() const { return pet->robot().character().animal(); }
    double spot() const { return animal() ? 178 : 124; }
    double reach() const override { return spot() + 70; }
    void opened() override
    {
        robot().beast.turnTo = m_dir;
        sfx(Sound::Fx::Sprout, 1.1, .8);
    }
    bool act(double dt) override
    {
        Robot& r = robot();
        const bool over = (*m_enough && m_t > 1.3) || m_t > 30;
        m_in += ((over ? 0.0 : 1.0) - m_in) * (1 - std::exp(-dt * 9));
        if (animal())
            r.beast.low = std::max(r.beast.low, m_in);
        else
            pet->setLean(m_dir * (6.5 - 3 * lift()) * m_in);
        r.heldSide = m_dir;
        r.armPose = m_in;
        r.armAngle = 62 + 16 * std::sin(m_t * 11);
        pet->glance({m_dir * .95, .95 - .85 * lift()}, .1);
        if ((m_noise -= dt) <= 0) {
            m_noise = .62;
            if (animal())
                sfx(Sound::Fx::Sniff, rnd(.95, 1.15), .7);
            else
                sfx(Sound::Fx::Pop, rnd(.8, 1.2), .35);
        }
        m_after = over ? m_after + dt : 0;
        return m_after > .25;
    }
    void draw(QPainter& p, bool front) const override
    {
        Fold f;
        f.x = m_dir * spot();
        f.size = easeOutBack(m_t / .35);
        f.rot = 1.6 * std::sin(m_t * 13) * m_in;
        p.save();
        f.place(p);
        if (front) {
            folderFront(p, 1, .55 * m_in);
        } else {
            folderBack(p, 1);
            stuffing(p, 1, m_t, m_in);
            p.translate(m_dir * 8, -66 - (animal() ? 50 : 84) * lift() * m_in);
            p.rotate(-m_dir * (6 + 10 * lift()));
            paintPaper(p, kKinds[int(m_t / kLook) % 3], 1.9);
        }
        p.restore();
    }
    // Arada bir kâğıdı çeker, bakar, geri koyar
    double lift() const { return smooth(1.5 * std::sin(kPi * std::fmod(m_t, kLook) / kLook)); }

    std::shared_ptr<bool> m_enough;
    double m_in = 0, m_noise = .3, m_after = 0;
};

// ---------------------------------------------------------------- Gardi: dolaba dizer

// Klasör az önce durduğu yere düşer; bir yanında klasör, bir yanında dolap, gittikçe hızlanarak dağıtır. Sonuncusu sıkışır.
class Dealing final : public Stage {
public:
    using Stage::Stage;
    std::optional<Mood> mood() const override
    {
        return m_st == St::Dodge ? Mood::Surprised : m_st == St::Stuck && m_t < 1.05 ? (m_t < .3 ? Mood::Curious : Mood::Calm) : m_st == St::Proud ? Mood::Laugh : Mood::Happy;
    }

private:
    enum class St { Dodge, Open, Deal, Stuck, Proud };
    static constexpr double kStand = 150, kCabinet = 304;
    static constexpr int kSheets = 12;

    double reach() const override { return kCabinet; }
    double tall() const override { return 430; }
    void opened() override
    {
        pet->glance({m_dir * .1, -1}, .5);
        sfx(Sound::Fx::Whoosh, 1.2, .5);
        double t = .05;
        for (int i = 0; i < kSheets; ++i) {
            m_at[size_t(i)] = t;
            t += lerp(.42, .15, std::min(1.0, i / 8.0)); // gittikçe hızlanır
        }
        m_last = t;
    }
    void enter(St s)
    {
        m_st = s;
        m_t = 0;
    }
    QPointF palm(int side) const { return {m_dir * at() + side * m_dir * 66.0, -92}; } // -1 klasöre yakın eli, 1 dolaba yakın

    void look(int side)
    {
        m_side = side;
        pet->glance({side * m_dir * 1.0, side < 0 ? .35 : .1}, .6);
    }
    void store(Sheet& s, double sec, double arc, double turn)
    {
        const int k = int(std::find(std::begin(kKinds), std::end(kKinds), s.kind) - std::begin(kKinds));
        s.fly({m_dir * kCabinet + rnd(-10, 10), slot(k) - 6}, turn, sec, arc, Sheet::St::Gone, .35);
        m_need[size_t(k)] = sec + .12;
    }

    bool act(double dt) override
    {
        Robot& r = robot();
        m_age += dt;
        m_pop = clampd((m_age - .25) / .45, 0, 1);
        m_walked = m_walked || pet->walkOnGround(m_x0 + m_dir * kStand * S);
        pet->setSpeed(1.9);
        for (Sheet& s : m_sheets) {
            if (!s.step(dt, 0))
                continue;
            if (s.st == Sheet::St::Held) { // elinden hiç durmadan geçer
                s.p = palm(-1);
                look(1);
                store(s, .46, 176, rnd(-40, 40)); // başının üstünden
                sfx(Sound::Fx::Pop, 1 + .03 * m_dealt, .5);
            }
        }
        for (size_t k = 0; k < 3; ++k) {
            m_need[k] -= dt;
            const double before = m_drawer[k];
            m_drawer[k] += clampd((m_need[k] > 0 ? 1.0 : 0.0) - before, -dt * 7, dt * 8);
        }
        const bool busy = m_st == St::Deal;
        m_lean += ((busy ? m_side * 5.5 : 0) - m_lean) * (1 - std::exp(-dt * 13));
        m_arms += ((busy || m_st == St::Open ? 1 : 0) - m_arms) * (1 - std::exp(-dt * 9));
        if (m_st != St::Stuck && m_st != St::Proud) {
            r.armBoth = true;
            r.armPose = m_arms;
            r.armAngle = 84 + 14 * std::sin(m_age * 15) * (busy ? 1 : 0);
            pet->setLean(m_dir * m_lean);
        }

        switch (m_st) {
        case St::Dodge:
            if (m_drop <= 0 && at() < 96 && m_t < 3)
                break; // önce altından çekilir
            m_drop += dt;
            if (m_fold.fall(m_drop, dt)) {
                sfx(Sound::Fx::Bonk, 1.1, .6);
                r.squashImpulse(-1.6);
                r.antennaKick(m_dir * 6);
                look(-1);
            }
            if (m_drop > .75 && m_walked)
                enter(St::Open);
            break;
        case St::Open: // kapağını açar, kâğıtlar kabarır
            m_drop += dt;
            m_fold.fall(m_drop, dt);
            m_fold.open = easeOutBack(m_t / .3);
            if (m_t < dt * 1.5)
                sfx(Sound::Fx::Sprout, .9, .8);
            if (m_t > .42)
                enter(St::Deal);
            break;
        case St::Deal: {
            m_fold.squash *= std::exp(-dt * 10);
            if (m_dealt < kSheets && m_t > m_at[size_t(m_dealt)]) {
                Sheet s;
                s.kind = kKinds[m_dealt * 2 % 3];
                s.p = {rnd(-22, 22), -78};
                s.rot = rnd(-20, 20);
                s.fly(palm(-1), rnd(-15, 15), .3, 66, Sheet::St::Held);
                m_sheets.push_back(s);
                ++m_dealt;
                m_fold.full = 1 - .9 * m_dealt / kSheets;
                m_fold.squash = -.35;
                if (m_side > 0)
                    look(-1);
            }
            if (m_t > m_last + .75) {
                enter(St::Stuck);
                look(-1);
                sfx(Sound::Fx::Hmm);
            }
            break;
        }
        case St::Stuck: { // sonuncusu gelmez: asılır, kopunca bakmadan omzunun üstünden atar
            const double pull = smooth((m_t - .25) / .2) * (m_t < 1.05 ? 1 : 0);
            m_tug = pull * (.55 + .45 * std::sin(m_t * 22));
            m_recoil = m_t < 1.05 ? 0 : 1 - smooth((m_t - 1.05) / .45);
            r.armBoth = false;
            r.heldSide = -m_dir;
            r.armPose = m_t < 1.45 ? std::max(pull, m_recoil) : 0;
            r.armAngle = m_t < 1.05 ? 66 + 8 * m_tug : 120;
            pet->setLean(m_dir * (-6.5 * pull + 4 * m_tug * pull + 7 * m_recoil));
            m_fold.rot = m_dir * 5 * m_tug;
            m_fold.squash = -.3 * m_tug;
            if (m_t < 1.05) {
                pet->glance({-m_dir * 1.0, .5}, .1);
            } else if (!m_thrown) {
                m_thrown = true;
                Sheet s;
                s.kind = Picture;
                s.p = {m_dir * 34.0, -104};
                store(s, .78, 178, m_dir * 380.0);
                m_need[0] = .85;
                m_sheets.push_back(s);
                m_fold.full = 0;
                m_fold.rot = 0;
                r.squashImpulse(2.4);
                r.antennaKick(m_dir * 8);
                sfx(Sound::Fx::Pop, .7);
                feel(Mood::Wink, 1);
                pet->glance({0, .1}, 1.2);
            }
            if (m_t > 1.05)
                m_fold.open = 1 - smooth((m_t - 1.3) / .3);
            if (m_t > 1.95) {
                sfx(Sound::Fx::Bop, .8, .6);
                m_jolt = 1;
                enter(St::Proud);
                sfx(Sound::Fx::Tada);
                feel(Mood::Laugh, 2);
                r.armPose = 0;
                r.heldSide = 1;
                r.wave(1.1);
            }
            break;
        }
        case St::Proud:
            pet->setLean(0);
            if (m_t > 1.3)
                return true;
            break;
        }
        m_jolt *= std::exp(-dt * 6);
        return m_age > 16;
    }

    void draw(QPainter& p, bool front) const override
    {
        if (!front) {
            p.save();
            p.translate(m_dir * kCabinet, 0);
            const double pop = easeOutBack(m_pop);
            p.scale(pop, pop);
            p.rotate(std::sin(m_age * 34) * 2 * m_jolt);
            if (m_pop > 0)
                paintCabinet(p, m_drawer, [](QPainter& q, int k) {
                    q.save();
                    q.translate(-27, -1);
                    q.scale(.66, .66);
                    paintPaper(q, kKinds[k], 2);
                    q.restore();
                });
            p.restore();
            if (m_drop <= 0)
                return;
            if (m_fold.y < 0)
                m_fold.shadow(p, m_drop);
            p.save();
            m_fold.place(p);
            folderBack(p, m_fold.full);
            stuffing(p, m_fold.full, m_age, m_st == St::Deal ? 1 : m_st == St::Open ? .6 : 0);
            if (m_st == St::Deal || (m_st == St::Stuck && !m_thrown)) { // sıkışan
                p.save();
                p.translate(24, -62 - 9 * std::max(0.0, m_tug));
                p.rotate(14 + 5 * m_tug);
                paintPaper(p, Picture, 1.9);
                p.restore();
            }
            p.restore();
            return;
        }
        if (m_drop > 0) {
            p.save();
            m_fold.place(p);
            folderFront(p, m_fold.full, m_fold.open);
            p.restore();
        }
        for (const Sheet& s : m_sheets)
            if (s.st == Sheet::St::Fly)
                s.paint(p);
    }

    St m_st = St::Dodge;
    Fold m_fold;
    std::vector<Sheet> m_sheets;
    std::array<double, kSheets> m_at{};
    std::array<double, 3> m_drawer{}, m_need{};
    int m_dealt = 0, m_side = 1;
    bool m_walked = false, m_thrown = false;
    double m_age = 0, m_pop = 0, m_drop = 0, m_last = 0, m_lean = 0, m_arms = 0, m_tug = 0, m_recoil = 0, m_jolt = 0;
};

// ---------------------------------------------------------------- porsuk: içine dalar

// Klasöre balıklama dalar, kâğıtları savurur; her biri kendi yığınına iner. Başında bir kâğıtla çıkıp onu da yerine atar.
class Diving final : public Stage {
public:
    using Stage::Stage;
    std::optional<Mood> mood() const override
    {
        return m_st == St::Drop ? Mood::Surprised : m_st == St::Peek ? Mood::Curious : m_st == St::Proud ? Mood::Laugh : Mood::Happy;
    }
    void stop() override
    {
        if (pet->puppet())
            release({0, -420});
        Stage::stop();
    }

private:
    enum class St { Drop, Crouch, Dive, Dig, Sink, Peek, Out, Proud };
    static constexpr double kFolder = 218, kSize = 1.34;
    static constexpr int kSheets = 18;
    static constexpr int kThick = 2; // inen her kâğıt yığını bu kadar yükseltir
    static double pileAt(int k) { return 352 + 62 * k; }

    double reach() const override { return 490; }
    double tall() const override { return 460; }
    void opened() override
    {
        m_fold.x = m_dir * kFolder;
        m_fold.size = kSize;
        robot().beast.turnTo = m_dir;
        pet->glance({m_dir * .5, -1}, .5);
        sfx(Sound::Fx::Whoosh, 1.1, .5);
    }
    void enter(St s)
    {
        m_st = s;
        m_t = 0;
    }
    void release(QPointF v) // sahneden kendi penceresine döner
    {
        const double x = pet->feet().x();
        robot().digging = false;
        pet->setPuppet(false);
        pet->place({x, m_G}, v);
    }
    void toss(QPointF from, double sec, double arc, double turn)
    {
        const int k = m_out % 3;
        Sheet s;
        s.kind = kKinds[k];
        s.p = from;
        s.rot = rnd(-60, 60);
        s.fly({m_dir * pileAt(k) + rnd(-4, 4), -4.6 * kThick * (m_out / 3) - 6}, turn, sec, arc, Sheet::St::Gone, .2);
        m_sheets.push_back(s);
        ++m_out;
    }

    bool act(double dt) override
    {
        Robot& r = robot();
        m_age += dt;
        for (Sheet& s : m_sheets)
            if (s.step(dt, 0)) {
                m_pile[size_t(std::find(std::begin(kKinds), std::end(kKinds), s.kind) - std::begin(kKinds))] += kThick;
                sfx(Sound::Fx::Bop, rnd(1.1, 1.4), .35);
            }
        m_fold.squash *= std::exp(-dt * 9);

        switch (m_st) {
        case St::Drop:
            if (m_fold.fall(m_t - .1, dt)) {
                sfx(Sound::Fx::Bonk, 1, .6);
                r.squashImpulse(-1.4);
                pet->glance({m_dir * 1.0, .2}, 1);
            }
            if (m_t > .85)
                enter(St::Crouch);
            break;
        case St::Crouch: // sallanarak hız alır
            r.beast.low = 1;
            m_fold.open = easeOutBack(m_t / .3);
            pet->setLean(m_dir * 4 * std::sin(m_t * 24));
            if (m_t > .5) {
                pet->setLean(0);
                pet->setPuppet(true);
                enter(St::Dive);
                sfx(Sound::Fx::Boing, .9);
            }
            break;
        case St::Dive: {
            const double u = clampd(m_t / .52, 0, 1);
            m_u = u;
            m_body = QPointF(kFolder * smooth(u), lerp(-85, -34, u) - 150 * std::sin(kPi * u));
            m_turn = 90 * smooth((u - .1) / .8);
            r.air = 1;
            if (u >= 1) {
                enter(St::Dig);
                m_fold.squash = 1;
                sfx(Sound::Fx::Bop, .7);
                sfx(Sound::Fx::Whoosh, .8, .6);
            }
            break;
        }
        case St::Dig: // yalnızca arkası dışarıda, kâğıtlar fışkırır
            r.digging = true;
            r.air = 0;
            m_body = QPointF(kFolder + 5 * std::sin(m_t * 17), -40 + 6 * std::sin(m_t * 23));
            m_turn = 88 + 9 * std::sin(m_t * 11);
            m_fold.rot = 2.6 * std::sin(m_t * 19);
            if (m_out < kSheets - 1 && m_t > .12 + .125 * m_out) {
                toss({m_dir * kFolder + rnd(-34, 34), -118}, rnd(.62, .8), rnd(95, 150), m_dir * 360.0 * (m_out % 2 ? 1 : -1));
                m_fold.full = 1 - .85 * m_out / kSheets;
                m_fold.squash = -.3;
                if (m_out % 2)
                    sfx(Sound::Fx::Pop, rnd(.9, 1.2), .5);
            }
            if (m_t > .3 + .125 * kSheets)
                enter(St::Sink);
            break;
        case St::Sink: // büsbütün içeri kayar
            m_body.setY(-40 + 190 * smooth(m_t / .3));
            m_fold.rot *= std::exp(-dt * 8);
            if (m_t > .3 && r.digging) {
                r.digging = false;
                m_turn = 0;
                m_fold.squash = .5;
            }
            if (m_t > .72)
                enter(St::Peek);
            r.beast.standT = 1; // içeride doğrulur
            r.beast.turnTo = m_dir;
            pet->glance({m_dir * 1.0, 0}, .2);
            break;
        case St::Peek: { // başında bir kâğıtla çıkar, etrafına bakar
            r.beast.standT = 1;
            m_up = easeOutBack(m_t / .3);
            r.beast.turnTo = m_t > .42 && m_t < .95 ? -m_dir : m_dir; // önce arkasına, sonra yığınlara
            pet->glance({r.beast.turnTo * 1.0, .15}, .2);
            if (m_t < dt * 1.5)
                sfx(Sound::Fx::Pop, .8);
            if (m_t > 1.4) {
                const QPointF from = hat();
                r.beast.standT = 0;
                m_hat = false;
                toss(from, .85, 80, m_dir * 200.0);
                pet->setPuppetFeet({m_x0 + m_dir * kFolder * S, m_G});
                release({-m_dir * 235.0 * S / .62, -840});
                m_fold.full = 0;
                m_fold.squash = -.8;
                enter(St::Out);
                sfx(Sound::Fx::Boing);
            }
            break;
        }
        case St::Out:
            m_fold.open = 1 - smooth((m_t - .3) / .3);
            r.beast.turnTo = m_dir;
            if (m_t > .5 && pet->mode() == PetWindow::Mode::Ground) {
                enter(St::Proud);
                r.beast.shakeT = .7;
                feel(Mood::Laugh, 2);
                sfx(Sound::Fx::Tada, .9);
            }
            break;
        case St::Proud:
            m_tags = m_t / .35;
            pet->glance({m_dir * 1.0, .1}, .2);
            if (m_t > 1.7)
                return true;
            break;
        }
        if (pet->puppet())
            pet->setPuppetFeet({m_x0 + m_dir * (m_st == St::Dive ? m_body.x() : kFolder) * S, m_G});
        return m_age > 16;
    }

    // Doğrulmuşken ayaklarının yeri; başı klasörün ortasına gelir
    QPointF standing() const
    {
        const QPointF h = pet->robot().character().headPoint(pet->robot());
        return {m_dir * kFolder - h.x() * .55, 150 - 78 * m_up};
    }
    QPointF hat() const
    {
        const QPointF h = pet->robot().character().headPoint(pet->robot());
        return standing() + h + QPointF(-6 * pet->robot().beast.turn, -44);
    }

    void badger(QPainter& p) const
    {
        const Robot& r = pet->robot();
        p.save();
        if (m_st != St::Dive || m_u > .55) { // klasörün içindeki kısmı yalnızca ağzından yukarıda ve iki yüzünün arasında görünür
            QPainterPath c;
            c.setFillRule(Qt::WindingFill); // iki parça üst üste biner, arasında iz kalmaz
            c.addRect(QRectF(-900, -tall(), 1800, tall() - kRim * kSize));
            c.addRect(QRectF(m_dir * kFolder - kHalf * kSize, -kRim * kSize - 4, 2 * kHalf * kSize, kRim * kSize + 3));
            p.setClipPath(c, Qt::IntersectClip);
        }
        if (m_st == St::Peek || (m_st == St::Sink && !r.digging)) {
            p.translate(standing());
        } else {
            p.translate(m_dir * m_body.x(), m_body.y());
            p.rotate(m_dir * m_turn);
            p.translate(0, 85);
        }
        r.paint(p, {0, 0}, 1);
        p.restore();
    }

    void draw(QPainter& p, bool front) const override
    {
        if (!front) {
            for (int k = 0; k < 3; ++k) {
                p.save();
                p.translate(m_dir * pileAt(k), 0);
                if (m_tags > 0 && m_pile[size_t(k)] > 0) { // yığının etiketi
                    const double u = easeOutBack(m_tags - .3 * k);
                    p.save();
                    p.translate(0, -4.6 * m_pile[size_t(k)] - 2);
                    p.scale(u, u);
                    fillStroke(p, roundRect(-2, -16, 4, 18, 1.5), vgrad(-16, 2, kWood, kWoodLo), 1.8);
                    fillStroke(p, roundRect(-16, -45, 32, 32, 5), vgrad(-45, -13, QColor(0xFF, 0xF6, 0xE2), QColor(0xFF, 0xE2, 0xA8)), 2.2);
                    p.translate(0, -29);
                    p.scale(.62, .62);
                    paintPaper(p, kKinds[k], 2);
                    p.restore();
                }
                paintPile(p, m_pile[size_t(k)], 0, 48);
                p.restore();
            }
            const double t = m_st == St::Drop ? m_t - .1 : 1;
            if (t <= 0)
                return;
            if (m_fold.y < 0)
                m_fold.shadow(p, t);
            p.save();
            m_fold.place(p);
            folderBack(p, m_fold.full);
            if (m_st < St::Dig)
                stuffing(p, m_fold.full, m_age, m_st == St::Crouch ? .5 : 0);
            p.restore();
            if (pet->puppet())
                badger(p);
            if (m_st == St::Peek && m_hat) {
                p.save();
                p.translate(hat());
                p.rotate(m_dir * -8 + 4 * std::sin(m_t * 6));
                p.scale(1.15, .5);
                paintPaper(p, kKinds[m_out % 3], 2);
                p.restore();
            }
            return;
        }
        if (m_st != St::Drop || m_t > .1) {
            p.save();
            m_fold.place(p);
            folderFront(p, m_fold.full, m_fold.open);
            p.restore();
        }
        for (const Sheet& s : m_sheets)
            if (s.st == Sheet::St::Fly)
                s.paint(p);
    }

    St m_st = St::Drop;
    Fold m_fold;
    std::vector<Sheet> m_sheets;
    std::array<int, 3> m_pile{};
    QPointF m_body{0, -85};
    int m_out = 0;
    bool m_hat = true;
    double m_age = 0, m_u = 0, m_turn = 0, m_up = 0, m_tags = 0;
};

} // namespace

std::unique_ptr<Playground::Activity> makeRummage(Playground* pg, std::shared_ptr<bool> enough)
{
    return std::make_unique<Rummage>(pg, std::move(enough));
}

std::unique_ptr<Playground::Activity> makeSorting(Playground* pg)
{
    if (pg->pet()->robot().character().animal())
        return std::make_unique<Diving>(pg);
    return std::make_unique<Dealing>(pg);
}
