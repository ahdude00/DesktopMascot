#include "PlayCore.h"
#include "Sculpt.h"
#include "Snow.h"

#include <QCursor>

// Gardi'nin kar oyunları: biriken karı süpürür, kar topu atar, kardan adam yapıp tekmeyle dağıtır.

using namespace PlayKit;

namespace {

bool ready(PetWindow* pet)
{
    return pet->mode() == PetWindow::Mode::Ground && !pet->puppet() && pet->bedState() == PetWindow::Bed::None;
}

// ---------------------------------------------------------------- süpürme

// Karı önüne katıp ekranın boş tarafına doğru iter; önünde yığın büyür, sonunda savurup atar.
class Sweep final : public Playground::Activity {
public:
    using Activity::Activity;
    Playground::Kind kind() const override { return Playground::Kind::Sweep; }

    bool begin() override
    {
        if (!ready(pet))
            return false;
        m_area = pet->screenArea();
        if (pet->onWindow() && pg->snow()->onWindow(fx(), pet->feet().y()) > 1.2) {
            // Pencerenin üstündeyse orayı kürür: karı kenardan aşağı iter
            m_top = true;
            m_dir = rnd01() < .5 ? 1 : -1;
            enter(St::Push);
            say(pick({QStringLiteral("Çatıyı kürüyorum ❄️"), QStringLiteral("Aşağıdakiler dikkat! ❄️")}), 1800);
            return true;
        }
        m_dir = pet->freeCorner(fx() < m_area.center().x() ? 1 : -1);
        const double len = std::min(900.0, m_area.width() * .55), lo = m_area.left() + 80 * S, hi = m_area.right() - 80 * S;
        m_from = clampd(fx(), lo, hi);
        m_to = clampd(m_from + m_dir * len, lo, hi);
        if (std::abs(m_to - m_from) < 260) { // zaten köşedeyse öbür yana
            m_dir = -m_dir;
            m_to = clampd(m_from + m_dir * len, lo, hi);
        }
        say(pick({QStringLiteral("Kar birikmiş, süpüreyim 🧹"), QStringLiteral("Şu karları bir toplayayım ❄️"),
                  QStringLiteral("Temizlik vakti! 🧹")}),
            2200);
        return true;
    }
    void stop() override
    {
        if (m_st < St::Fling)
            enter(St::Done);
    }
    bool done() const override { return m_st == St::Done; }

    void step(double dt) override
    {
        m_t += dt;
        m_stT += dt;
        Robot& r = robot();
        if (pet->mode() == PetWindow::Mode::Drag || m_t > 45) {
            enter(St::Done);
            return;
        }
        r.held = Held::Broom;
        r.heldSide = m_dir;
        r.armPose = std::min(1.0, r.armPose + dt * 4);
        r.armAngle = 40;
        switch (m_st) {
        case St::Reach:
            pet->setSpeed(1.2);
            if (pet->walkOnGround(m_from) && m_stT > .7)
                enter(St::Push);
            break;
        case St::Push: {
            pet->setSpeed(1.15);
            r.armAngle = 40 + std::sin(m_t * 8) * 13;
            pet->setLean(m_dir * 5);
            if (m_top) {
                roof(dt);
                break;
            }
            const bool there = pet->walkOnGround(m_to);
            if (pet->mode() == PetWindow::Mode::Ground && !pet->onWindow())
                push();
            if (there)
                enter(St::Fling);
            break;
        }
        case St::Fling: {
            // Son bir savuruşla yığını havaya uçurur
            r.armAngle = 40 + 70 * std::sin(std::min(1.0, m_stT / .35) * kPi);
            pet->setLean(m_dir * 12 * std::sin(std::min(1.0, m_stT / .5) * kPi));
            if (m_stT > .15 && !m_flung) {
                m_flung = true;
                const double x = front();
                pg->snow()->take(m_area, x - 100, x + 100);
                pg->snow()->burst({x, m_area.bottom() - 14.0}, 0, 34, QPointF(m_dir * 170, -240), 190);
                sfx(Sound::Fx::Whoosh);
                feel(Mood::Happy, 2.4);
                say(pick({QStringLiteral("Tertemiz! ✨"), QStringLiteral("Oh be, mis gibi oldu 😌"), QStringLiteral("Bir dahaki kara kadar! ❄️")}), 2200);
            }
            if (m_stT > 1.4)
                enter(St::Done);
            break;
        }
        case St::Done:
            break;
        }
    }

private:
    enum class St { Reach, Push, Fling, Done };
    void enter(St s)
    {
        m_st = s;
        m_stT = 0;
    }
    double front() const { return fx() + m_dir * 74 * S; } // fırçanın ucu

    // Pencerenin üstünde: bir uca, sonra öbür uca
    void roof(double)
    {
        if (!pet->onWindow()) { // kenardan düştü ya da pencere oynadı
            enter(pet->mode() == PetWindow::Mode::Ground ? St::Done : St::Push);
            return;
        }
        const auto [a, b] = pet->supportSpan();
        const double end = m_dir > 0 ? b - 24 * S : a + 24 * S, x = front(), y = pet->feet().y();
        pg->snow()->shove(std::min(x - m_dir * 60, x + m_dir * 14), std::max(x - m_dir * 60, x + m_dir * 14), y, m_dir * 190);
        if (!pet->walking())
            pet->walkTo(end);
        if (std::abs(end - fx()) < 6) {
            if (++m_passes >= 2) {
                say(pick({QStringLiteral("Çatı tertemiz! ✨"), QStringLiteral("Oldu bu iş 😎")}), 1800);
                enter(St::Done);
            } else {
                m_dir = -m_dir;
                pet->stopWalking();
            }
        }
    }

    void push()
    {
        // Yığın her karede kaldırılıp biraz ileri konur; taşıyabileceğinden fazlası toz olup uçar
        Snow* snow = pg->snow();
        const double x = front(), back = x - m_dir * 100, ahead = x + m_dir * 105;
        const double mass = snow->take(m_area, std::min(back, ahead), std::max(back, ahead));
        snow->add(m_area, x + m_dir * 40, std::min(mass, 360.0));
        if (mass > 60 && m_t > m_puffAt) {
            m_puffAt = m_t + rnd(.16, .3);
            snow->burst({x + m_dir * 20, m_area.bottom() - 14.0}, 0, 3, QPointF(m_dir * 60, -90), 70);
        }
        if (m_t > m_swishAt) {
            m_swishAt = m_t + 1.6;
            sfx(Sound::Fx::Whoosh, 1.5, .35);
        }
    }

    QRect m_area;
    int m_dir = 1;
    double m_from = 0, m_to = 0, m_t = 0, m_stT = 0, m_puffAt = 0, m_swishAt = 0;
    bool m_flung = false, m_top = false;
    int m_passes = 0;
    St m_st = St::Reach;
};

// ---------------------------------------------------------------- kar topu

// Yerden kar alıp top yapar; sarkıtları nişan alır, yoksa imlecine atar.
class Snowballs final : public Playground::Activity {
public:
    using Activity::Activity;
    Playground::Kind kind() const override { return Playground::Kind::Snowball; }

    bool begin() override
    {
        if (!ready(pet))
            return false;
        m_left = 4 + int(rnd01() * 3);
        say(pick({QStringLiteral("Kar topu savaşı! ❄️"), QStringLiteral("Bakalım nişancılığım nasıl 🎯"), QStringLiteral("Hazır ol, kar topu geliyor! ☃️")}),
            2000);
        return true;
    }
    void stop() override { m_st = St::Done; }
    bool done() const override { return m_st == St::Done; }

    void step(double dt) override
    {
        m_t += dt;
        Robot& r = robot();
        if (pet->mode() == PetWindow::Mode::Drag) {
            stop();
            return;
        }
        if (pet->mode() != PetWindow::Mode::Ground)
            return;
        m_stT += dt;
        switch (m_st) {
        case St::Scoop: { // eğilip avuçlar
            const double u = std::min(1.0, m_stT / .7);
            r.armPose = 1;
            r.armAngle = 10;
            pet->setLean(15 * std::sin(kPi * u));
            if (u >= .5 && r.held == Held::None) {
                r.held = Held::Snowball;
                if (!pet->onWindow())
                    pg->snow()->take(pet->screenArea(), fx() + 14 * S, fx() + 62 * S);
                sfx(Sound::Fx::Pop, .7, .6);
            }
            if (u >= 1)
                enter(St::Aim);
            break;
        }
        case St::Aim:
            r.armAngle = lerp(10, 172, smooth(m_stT / .45));
            pet->setLean(-6 * smooth(m_stT / .45));
            if (m_stT > .6) {
                shoot();
                enter(St::Watch);
            }
            break;
        case St::Watch:
            r.armAngle = lerp(172, 70, smooth(m_stT / .16));
            pet->setLean(9 * std::max(0.0, 1 - m_stT / .4));
            if (m_stT > 1.7) {
                if (--m_left <= 0) {
                    say(pick({QStringLiteral("Bu tur bende! 😎"), QStringLiteral("Ellerim dondu 🥶"), QStringLiteral("Güzel antrenmandı ❄️")}), 2000);
                    enter(St::Finish);
                } else {
                    enter(St::Scoop);
                }
            }
            break;
        case St::Finish:
            r.armPose = std::max(0.0, r.armPose - dt * 3);
            if (m_stT > .6)
                m_st = St::Done;
            break;
        case St::Done:
            break;
        }
    }

private:
    enum class St { Scoop, Aim, Watch, Finish, Done };
    void enter(St s)
    {
        m_st = s;
        m_stT = 0;
    }

    void shoot()
    {
        robot().held = Held::None;
        const QPointF hand = pet->feet() + QPointF(43, -98) * S;
        const QRect area = pet->screenArea();
        Snow* snow = pg->snow();
        Playground* g = pg; // top havadayken oyun bitebilir: geri çağrı oyunun kendisine dokunmaz
        sfx(Sound::Fx::Whoosh, 1.7, .5);
        if (const std::optional<QPointF> ice = snow->findIcicle(hand, 800)) {
            const QPointF at = *ice;
            const bool brag = rnd01() < .5;
            snow->throwBall(hand, at, clampd(QLineF(hand, at).length() / 900, .45, 1.0), 6, [g, snow, at, brag] {
                if (!snow->knock(at, 18))
                    return;
                emit g->sound(Sound::Fx::Twinkle, 1.4, .6);
                emit g->moodFor(Mood::Laugh, 1.2);
                if (brag)
                    emit g->said(pick({QStringLiteral("Tam isabet! 🎯"), QStringLiteral("Sarkıt düştü! 🧊")}), 1300);
            });
            return;
        }
        const QPointF cursor = QCursor::pos();
        if (area.contains(cursor.toPoint()) && cursor.y() < area.bottom() - 60 && std::abs(cursor.x() - hand.x()) < 1100 && rnd01() < .7) {
            const bool talk = rnd01() < .5;
            snow->throwBall(hand, cursor, clampd(QLineF(hand, cursor).length() / 1000, .5, 1.1), 6, [g, talk] {
                emit g->sound(Sound::Fx::Bop, 1.3, .7);
                if (talk)
                    emit g->said(pick({QStringLiteral("Vurdum! 😜"), QStringLiteral("Kafana kar geldi galiba ❄️")}), 1300);
            });
            return;
        }
        const double x = clampd(hand.x() + (hand.x() < area.center().x() ? 1 : -1) * rnd(220, 480), area.left() + 30, area.right() - 30);
        snow->throwBall(hand, {x, area.bottom() - 4.0}, .8, 6, {});
    }

    St m_st = St::Scoop;
    int m_left = 5;
    double m_t = 0, m_stT = 0;
};

// ---------------------------------------------------------------- kardan adam

// Üç kartopu yuvarlayıp üst üste koyar, süsler, hayran hayran bakar; sonra koşup tekmeyle darmadağın eder.
// Kardan adama tıklarsan onu sen dağıtırsın.
class Snowman final : public Playground::Activity {
public:
    using Activity::Activity;
    Playground::Kind kind() const override { return Playground::Kind::Snowman; }

    bool begin() override
    {
        if (!ready(pet))
            return false;
        m_area = pet->screenArea();
        m_G = m_area.bottom() + 1;
        m_dir = fx() < m_area.center().x() ? 1 : -1;
        // Köşedeki ağaca ve ekranın kenarına çarpmayacak kadar içeride
        const double margin = 340 * S;
        m_x = clampd(fx() + m_dir * 250 * S, m_area.left() + margin, m_area.right() - margin);
        m_win = makeWindow();
        m_win->setArea(QRectF(m_x - 330 * S, m_G - 300 * S, 660 * S, 304 * S));
        m_win->paintFn = [this](QPainter& p) { paint(p); };
        m_win->pressFn = [this](QMouseEvent* e) {
            const QPointF d = (e->globalPosition() - QPointF(m_x, m_G)) / S;
            if (e->button() != Qt::LeftButton || m_built < 3 || m_broken || std::abs(d.x()) > 40 || d.y() < -165)
                return false;
            smash(d.x() < 0 ? 1 : -1);
            say(pick({QStringLiteral("Hey! Onu ben kıracaktım 😤"), QStringLiteral("Aaa! Kardan adamım! 😱")}), 2200);
            feel(Mood::Surprised, 1.6);
            enter(St::After);
            return true;
        };
        m_win->want(true);
        say(pick({QStringLiteral("Kardan adam yapalım mı? ⛄"), QStringLiteral("Bu kardan güzel bir adam çıkar ⛄")}), 2200);
        return true;
    }
    void stop() override
    {
        if (m_st != St::After && m_st != St::Melt)
            enter(St::Melt);
    }
    bool done() const override { return m_st == St::Over; }

    void step(double dt) override
    {
        m_t += dt;
        m_stT += dt;
        Robot& r = robot();
        if ((pet->mode() == PetWindow::Mode::Drag || m_t > 90) && m_st < St::After)
            enter(St::Melt);

        switch (m_st) {
        case St::Fetch: // topun başlayacağı yere gider
            pet->setSpeed(1.5);
            if (pet->walkOnGround(startX() - m_dir * 50 * S)) {
                m_ballR = 7;
                m_rolling = true;
                enter(St::Roll);
                sfx(Sound::Fx::Pop, .7, .6);
            }
            break;
        case St::Roll: {
            // Topu iterek yürür; top yuvarlandıkça yoldaki karı alıp büyür
            pet->setSpeed(1.25);
            const double target = kR[m_built];
            const double end = m_built == 0 ? m_x : m_x - m_dir * (kR[0] + target - 6) * S;
            const double stand = end - m_dir * (target + 44) * S;
            const double total = std::abs(end - startX());
            const bool there = pet->walkOnGround(stand);
            const double x = fx() + m_dir * (m_ballR + 44) * S;
            m_spin += (x - m_ball.x()) / std::max(4.0, m_ballR * S);
            m_ball = {x, m_G - m_ballR * S};
            m_ballR = std::max(m_ballR, lerp(7, target, clampd(1 - std::abs(end - x) / total, 0, 1)));
            pg->snow()->take(m_area, x - m_ballR * S * .7, x + m_ballR * S * .7);
            pet->setLean(m_dir * 8);
            r.armPose = 1; // topa dayanır
            r.heldSide = m_dir;
            r.armAngle = 62;
            if (there) {
                m_ballR = target;
                pet->setLean(0);
                r.armPose = 0;
                m_from = {end, m_G - target * S};
                if (m_built > 0)
                    pet->jump(.45);
                enter(St::Lift);
            }
            break;
        }
        case St::Lift: { // hop: yerine oturur
            const double u = m_built == 0 ? 1 : std::min(1.0, m_stT / .5);
            const QPointF to = center(m_built);
            m_ball = m_from + (to - m_from) * smooth(u) - QPointF(0, std::sin(kPi * u) * 34 * S);
            if (u >= 1) {
                m_rolling = false;
                ++m_built;
                m_squash = 1;
                sfx(Sound::Fx::Bop, 1.2 - m_built * .1, .7);
                enter(m_built < 3 ? St::Fetch : St::Dress);
            }
            break;
        }
        case St::Dress: // gözler, havuç, düğmeler, atkı, kollar, şapka
            pet->setSpeed(1.2);
            pet->walkOnGround(m_x - m_dir * 134 * S);
            r.heldSide = m_dir;
            r.armPose = std::min(1.0, r.armPose + dt * 5);
            r.armAngle = 105 + std::sin(m_t * 9) * 14;
            if (m_stT > .5) {
                m_stT = 0;
                ++m_parts;
                sfx(Sound::Fx::Pop, .9 + m_parts * .08);
                if (m_parts == 2)
                    say(pick({QStringLiteral("Burnu da tamam 🥕"), QStringLiteral("Havuçsuz olmaz 🥕")}), 1400);
                if (m_parts >= kParts) {
                    r.armPose = 0;
                    enter(St::Admire);
                    feel(Mood::Love, 3);
                    r.wave(2);
                    say(pick({QStringLiteral("İşte kardan adamım! ⛄"), QStringLiteral("Adını Karbot koydum ⛄"), QStringLiteral("Ne yakışıklı oldu ama! 😍")}),
                        2600);
                }
            }
            break;
        case St::Admire:
            pet->walkOnGround(m_x - m_dir * 134 * S);
            if (m_stT > 6) {
                enter(St::BackOff);
                feel(Mood::Wink, 3.5);
                say(pick({QStringLiteral("Veee… 😈"), QStringLiteral("Bir şey denemem lazım 😏"), QStringLiteral("Kusura bakma dostum… 😬")}), 1700);
            }
            break;
        case St::BackOff:
            pet->setSpeed(1.4);
            if (pet->walkOnGround(m_x - m_dir * 290 * S) && m_stT > 1.2)
                enter(St::Charge);
            break;
        case St::Charge:
            pet->setSpeed(3.2);
            pet->setLean(m_dir * 9);
            if (pet->walkOnGround(m_x - m_dir * 74 * S)) {
                pet->setLean(-m_dir * 10);
                r.kickSide = m_dir;
                enter(St::Kick);
            }
            break;
        case St::Kick:
            r.kick = std::sin(kPi * std::min(1.0, m_stT / .36));
            if (m_stT > .13 && !m_broken) {
                smash(m_dir);
                sfx(Sound::Fx::Kick);
                feel(Mood::Laugh, 3);
                say(pick({QStringLiteral("HİYAAA! 🥋"), QStringLiteral("Kar her yereee! ❄️😂"), QStringLiteral("GOOOL! Pardon, alışkanlık ⚽")}), 2400);
            }
            if (m_stT > .36) {
                r.kick = 0;
                enter(St::After);
            }
            break;
        case St::After:
            pet->setLean(0);
            r.kick = std::max(0.0, r.kick - dt * 5);
            if (m_stT > 2.6)
                finish();
            break;
        case St::Melt: // yarıda kaldı: olduğu yere çöker
            pet->setLean(0);
            r.armPose = std::max(0.0, r.armPose - dt * 4);
            m_melt = std::min(1.0, m_melt + dt / .6);
            if (m_melt >= 1) {
                if (m_built > 0)
                    pg->snow()->add(m_area, m_x, 160);
                finish();
            }
            break;
        case St::Over:
            break;
        }
        m_squash = std::max(0.0, m_squash - dt * 3);
        for (Debris& d : m_debris) {
            d.v.ry() += kGravity * .55 * dt;
            d.p += d.v * dt;
            d.rot += d.spin * dt;
            if (d.p.y() > m_G - 6 * S && d.v.y() > 0) {
                d.p.ry() = m_G - 6 * S;
                d.v = {d.v.x() * .5, -d.v.y() * .3};
                d.spin *= .5;
            }
        }
        m_win->update();
    }

private:
    enum class St { Fetch, Roll, Lift, Dress, Admire, BackOff, Charge, Kick, After, Melt, Over };
    static constexpr double kR[3] = {34, 25, 18}; // birim
    static constexpr int kParts = 6;
    struct Debris {
        int part;
        QPointF p, v;
        double rot, spin;
    };

    void enter(St s)
    {
        m_st = s;
        m_stT = 0;
    }
    void finish()
    {
        m_win->want(false);
        m_st = St::Over;
    }
    double startX() const { return m_x - m_dir * 230 * S; }
    double centerY(int i) const { return i == 0 ? -32 : i == 1 ? -78 : -112; }
    QPointF center(int i) const { return {m_x, m_G + centerY(i) * S}; }

    void smash(int dir)
    {
        m_broken = true;
        const double mass[] = {260, 150, 90};
        const int n[] = {24, 17, 11};
        for (int i = 0; i < 3; ++i)
            pg->snow()->burst(center(i), mass[i], n[i], QPointF(dir * (230 + i * 70), -230 - i * 60), 260);
        const QPointF at[] = {{0, -116}, {4, -112}, {0, -78}, {0, -96}, {-30, -84}, {0, -134}};
        for (int k = 1; k < kParts; ++k) // gözler ve düğmeler dışındakiler parça parça uçar
            if (k != 2)
                m_debris.push_back({k, QPointF(m_x, m_G) + at[k] * S, QPointF(dir * rnd(90, 330), -rnd(260, 480)), 0, rnd(-500, 500)});
        sfx(Sound::Fx::Bonk, .9, .8);
    }

    void ball(QPainter& p, double r) const
    {
        p.save();
        p.scale(r / 30, r / 30); // parça 30 birim yarıçapında yontulur
        Sculpt::sculpt(p, Sculpt::Part::Snowball);
        p.restore();
    }

    // Kardan adamın birimlerinde, ayak ortası (0,0)
    void part(QPainter& p, int k) const
    {
        switch (k) {
        case 0: // kömür gözler ve gülümseme
            p.setPen(Qt::NoPen);
            p.setBrush(kOutline);
            for (int s : {-1, 1})
                p.drawEllipse(QPointF(s * 6.5, -116), 2.4, 2.8);
            for (int i = -2; i <= 2; ++i)
                p.drawEllipse(QPointF(i * 3.4, -103 - i * i * .8), 1.3, 1.3);
            break;
        case 1: { // havuç
            QPainterPath c;
            c.moveTo(-1, -115);
            c.lineTo(-m_dir * 19, -109.5);
            c.lineTo(-1, -108);
            c.closeSubpath();
            fillStroke(p, c, QColor(0xFF, 0x8C, 0x2E), 2);
            break;
        }
        case 2: // düğmeler
            p.setPen(Qt::NoPen);
            p.setBrush(kOutline);
            for (double y : {-86.0, -76.0, -66.0})
                p.drawEllipse(QPointF(0, y), 2.3, 2.3);
            break;
        case 3: { // atkı
            fillStroke(p, roundRect(-19, -101, 38, 9, 4.5), QColor(0xD8, 0x3A, 0x48), 2.2);
            fillStroke(p, roundRect(m_dir * 9 - 5, -96, 10, 24, 3), QColor(0xC2, 0x2C, 0x3C), 2.2);
            break;
        }
        case 4: // dal kollar
            for (int s : {-1, 1}) {
                p.setPen(roundPen(kOutline, 5));
                p.drawLine(QPointF(s * 21, -82), QPointF(s * 48, -100));
                p.setPen(roundPen(kWoodLo, 2.6));
                p.drawLine(QPointF(s * 21, -82), QPointF(s * 48, -100));
                p.drawLine(QPointF(s * 40, -95), QPointF(s * 43, -106));
            }
            break;
        case 5: // silindir şapka
            fillStroke(p, roundRect(-14, -154, 28, 27, 3), vgrad(-154, -127, QColor(0x3E, 0x4A, 0x58), QColor(0x1E, 0x26, 0x30)), 2.2);
            p.fillRect(QRectF(-13, -135, 26, 5), QColor(0xD8, 0x3A, 0x48));
            fillStroke(p, roundRect(-22, -130, 44, 6, 3), QColor(0x2B, 0x35, 0x41), 2.2);
            break;
        }
    }

    void paint(QPainter& p) const
    {
        if (!m_broken) {
            p.save();
            p.translate(m_x, m_G);
            p.scale(S, S);
            const double melt = smooth(m_melt), sq = std::sin(m_squash * kPi) * .05;
            p.scale(1 + melt * .5 + sq, (1 - melt) * (1 - sq));
            p.setOpacity(1 - melt * .4);
            if (m_built > 0) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(15, 25, 35, 50));
                p.drawEllipse(QPointF(0, 0), 38, 5);
            }
            if (m_parts > 4)
                part(p, 4); // kollar gövdenin arkasında
            for (int i = 0; i < m_built; ++i) {
                p.save();
                p.translate(0, centerY(i));
                ball(p, kR[i]);
                p.restore();
            }
            for (int k = 0; k < m_parts; ++k)
                if (k != 4)
                    part(p, k);
            p.restore();
        }
        if (m_rolling && m_st != St::Melt) {
            p.save();
            p.translate(m_ball);
            p.scale(S, S);
            ball(p, m_ballR);
            p.rotate(m_spin * 180 / kPi); // yuvarlandığı üstündeki çiziklerden anlaşılır
            p.setPen(roundPen(QColor(0x9A, 0xB8, 0xD8, 190), 1.8));
            p.drawArc(QRectF(-m_ballR * .6, -m_ballR * .6, m_ballR * 1.2, m_ballR * 1.2), 20 * 16, 70 * 16);
            p.drawArc(QRectF(-m_ballR * .35, -m_ballR * .35, m_ballR * .7, m_ballR * .7), 200 * 16, 80 * 16);
            p.restore();
        }
        const QPointF mid[] = {{0, -112}, {-9, -111}, {0, -76}, {0, -90}, {0, -90}, {0, -138}};
        for (const Debris& d : m_debris) {
            p.save();
            p.translate(d.p);
            p.rotate(d.rot);
            p.scale(S, S);
            p.translate(-mid[d.part]);
            p.setOpacity(clampd((2.4 - m_stT) * 2, 0, 1));
            part(p, d.part);
            p.restore();
        }
    }

    PropWindow* m_win = nullptr;
    QRect m_area;
    double m_G = 0, m_x = 0;
    int m_dir = 1;
    St m_st = St::Fetch;
    int m_built = 0, m_parts = 0;
    bool m_rolling = false, m_broken = false;
    QPointF m_ball, m_from;
    double m_ballR = 7, m_spin = 0, m_squash = 0, m_melt = 0, m_t = 0, m_stT = 0;
    std::vector<Debris> m_debris;
};

// ---------------------------------------------------------------- kızak

// Kızağına atlayıp karların üstünde ekranı boydan boya kayar, arada tümsekten uçar. Hızlı hareket ettiği için
// süpürgedeki gibi kendisiyle birlikte giden, içeriği sabit bir pencerede çizilir.
class Sled final : public Playground::Activity {
public:
    using Activity::Activity;
    Playground::Kind kind() const override { return Playground::Kind::Sled; }

    bool begin() override
    {
        if (!ready(pet) || pet->onWindow())
            return false;
        m_area = pet->screenArea();
        m_x = fx();
        m_dir = m_x < m_area.center().x() ? 1 : -1;
        m_runs = 3 + int(rnd01() * 2);
        m_win = makeWindow();
        m_win->paintFn = [this](QPainter& p) { paint(p); };
        placeWindow();
        m_win->want(true);
        say(pick({QStringLiteral("Kızak vakti! 🛷"), QStringLiteral("Yol açın, geliyorum! 🛷"), QStringLiteral("Tutunun! 🛷")}), 1800);
        return true;
    }
    void stop() override
    {
        if (m_st != St::Off)
            enter(St::Brake);
    }
    bool done() const override { return m_st == St::Off; }

    void step(double dt) override
    {
        m_t += dt;
        m_stT += dt;
        Robot& r = robot();
        const bool animal = r.character().animal();
        const double margin = (animal ? 160 : 95) * S, lo = m_area.left() + margin, hi = m_area.right() - margin;
        r.sitting = animal;
        if (pet->puppet())
            r.heading = m_dir;
        else if (m_st == St::Mount)
            r.beast.turnTo = m_dir; // kızağın önüne bakarak biner
        switch (m_st) {
        case St::Mount:
            if (pet->mode() == PetWindow::Mode::Drag) {
                finish();
                return;
            }
            m_k = std::min(1.0, m_k + dt / .35);
            if (m_stT > .8 && pet->mode() == PetWindow::Mode::Ground) {
                m_x = fx();
                pet->setPuppet(true);
                enter(St::Ride);
                sfx(Sound::Fx::Whee);
                feel(Mood::Laugh, 1.5);
            }
            break;
        case St::Ride: {
            const double left = m_dir > 0 ? hi - m_x : m_x - lo;
            const double want = m_dir * std::min(640.0, 60 + left * 2.4);
            m_v += (want - m_v) * (1 - std::exp(-dt * 2.6));
            if (left < 14) {
                if (--m_runs <= 0) {
                    enter(St::Brake);
                    break;
                }
                m_dir = -m_dir; // geri dön
                m_v = 0;
                pg->snow()->burst({m_x, m_area.bottom() - 6.0}, 0, 14, {m_dir * -80.0, -160}, 150);
                if (rnd01() < .5)
                    say(pick({QStringLiteral("Bir tur daha! 🛷"), QStringLiteral("Vuhuuu! 🎿"), QStringLiteral("Çok hızlıyım! 💨")}), 1300);
            }
            m_x = clampd(m_x + m_v * dt, lo, hi);
            // Arada bir tümsek: havalanır
            if (m_h <= 0 && std::abs(m_v) > 380 && m_t > m_bumpAt) {
                m_bumpAt = m_t + rnd(1.0, 2.2);
                m_vh = rnd(300, 430);
                sfx(Sound::Fx::Boing, rnd(.9, 1.2), .7);
            }
            if (m_vh != 0 || m_h > 0) {
                m_vh -= 1500 * dt;
                m_h += m_vh * dt;
                if (m_h <= 0) {
                    m_h = m_vh = 0;
                    r.squashImpulse(4);
                    pg->snow()->burst({m_x, m_area.bottom() - 6.0}, 0, 12, {m_v * .2, -170}, 160);
                    sfx(Sound::Fx::Bop, 1.1, .5);
                }
            }
            // Kayarken karı arkasına savurur
            if (m_h <= 0 && std::abs(m_v) > 120) {
                const double tail = m_x - m_dir * 46 * S, mass = pg->snow()->take(m_area, m_x - 16, m_x + 16);
                if (mass > 2)
                    pg->snow()->burst({tail, m_area.bottom() - 8.0}, mass, 3, {-m_v * .18, -190}, 110);
            }
            break;
        }
        case St::Brake:
            m_v *= std::exp(-dt * 6);
            m_h = std::max(0.0, m_h - 500 * dt);
            m_x = clampd(m_x + m_v * dt, lo, hi);
            if (m_stT > .5 && m_h <= 0) {
                const bool rode = pet->puppet();
                if (rode) {
                    pet->setPuppetFeet({m_x, m_area.bottom() + 1.0});
                    pet->setPuppet(false);
                    pet->place({m_x, m_area.bottom() + 1.0 - 20 * S}, {0, -330});
                    say(pick({QStringLiteral("Süperdi! Yine isterim 🤩"), QStringLiteral("Başım döndü ama değdi 😄"), QStringLiteral("Kızak şampiyonu %1! 🏆").arg(pet->robot().character().name())}), 2000);
                }
                enter(St::Fade);
            }
            break;
        case St::Fade:
            m_k = std::max(0.0, m_k - dt / .3);
            if (m_k <= 0)
                finish();
            break;
        case St::Off:
            break;
        }
        if (m_st == St::Off)
            return;
        if (pet->puppet())
            pet->setPuppetFeet({m_x, m_area.bottom() + 1.0 - m_h - 14 * S});
        placeWindow();
        m_win->update();
    }

private:
    enum class St { Mount, Ride, Brake, Fade, Off };
    void enter(St s)
    {
        m_st = s;
        m_stT = 0;
    }
    void finish()
    {
        m_win->want(false);
        m_st = St::Off;
    }
    void placeWindow() { m_win->setArea(QRectF(m_x - 210 * S, m_area.bottom() + 1 - m_h - 320 * S, 420 * S, 328 * S)); }

    void paint(QPainter& p) const
    {
        p.save();
        p.translate(m_x, m_area.bottom() + 1 - m_h);
        p.scale(S, S);
        const double tilt = clampd(-m_vh * .035 * m_dir, -14, 14);
        p.rotate(tilt);
        if (pet->puppet()) { // geriye yaslanmış, kolları havada
            p.save();
            const bool animal = pet->robot().character().animal();
            p.translate(-m_dir * 6, animal ? -30 : -15);
            p.rotate(clampd(-m_v * .016, -11, 11) * (animal ? .5 : 1));
            pet->robot().paint(p, {0, 0}, 1.0);
            p.restore();
        }
        p.setOpacity(m_k);
        p.scale(m_dir, 1);
        if (pet->robot().character().animal())
            p.scale(1.75, 1.5); // dört ayağı da sığsın
        // Kızak: kıvrık demir kızaklar, üstünde tahtalar
        QPainterPath runner;
        runner.moveTo(-54, -3);
        runner.lineTo(46, -3);
        runner.cubicTo(66, -3, 72, -26, 54, -28);
        p.strokePath(runner, roundPen(kOutline, 7));
        p.strokePath(runner, roundPen(QColor(0x9F, 0xB0, 0xC4), 3.8));
        for (double x : {-38.0, 0.0, 36.0}) {
            p.setPen(roundPen(kOutline, 6));
            p.drawLine(QPointF(x, -4), QPointF(x, -14));
        }
        fillStroke(p, roundRect(-56, -21, 108, 9, 4), vgrad(-21, -12, QColor(0xE6, 0x4A, 0x4F), QColor(0xB2, 0x22, 0x2E)), 2.6);
        p.setPen(roundPen(QColor(255, 255, 255, 120), 1.8));
        p.drawLine(QPointF(-50, -18.5), QPointF(46, -18.5));
        p.restore();
    }

    PropWindow* m_win = nullptr;
    QRect m_area;
    St m_st = St::Mount;
    int m_dir = 1, m_runs = 3;
    double m_x = 0, m_v = 0, m_h = 0, m_vh = 0, m_k = 0, m_t = 0, m_stT = 0, m_bumpAt = 1.4;
};

// ---------------------------------------------------------------- kar meleği

// Karın üstüne sırtüstü yatıp kollarını, bacaklarını açıp kapar.
class Angel final : public Playground::Activity {
public:
    using Activity::Activity;
    Playground::Kind kind() const override { return Playground::Kind::Angel; }

    bool begin() override
    {
        if (!ready(pet) || pet->onWindow())
            return false;
        m_area = pet->screenArea();
        m_x = clampd(fx(), m_area.left() + 190 * S, m_area.right() - 190 * S);
        m_dir = rnd01() < .5 ? 1 : -1;
        m_win = makeWindow();
        m_win->setArea(QRectF(m_x - 190 * S, m_area.bottom() + 1 - 260 * S, 380 * S, 268 * S));
        m_win->paintFn = [this](QPainter& p) { paint(p); };
        m_win->want(true);
        say(robot().character().animal() ? pick({QStringLiteral("Karda bir yuvarlanayım ❄️"), QStringLiteral("Sırtım kaşınıyor, kar iyi gelir ❄️")})
                                         : pick({QStringLiteral("Kar meleği yapacağım 👼"), QStringLiteral("Kendimi karlara bırakıyorum ❄️")}),
            1800);
        return true;
    }
    void stop() override
    {
        if (m_st == St::Go)
            finish();
        else if (m_st != St::Off)
            m_st = St::Rise;
    }
    bool done() const override { return m_st == St::Off; }

    void step(double dt) override
    {
        m_t += dt;
        Robot& r = robot();
        switch (m_st) {
        case St::Go:
            if (pet->mode() == PetWindow::Mode::Drag) {
                finish();
                return;
            }
            if (pet->walkOnGround(m_x)) {
                pet->setPuppet(true);
                m_st = St::Fall;
                pg->snow()->burst({m_x, m_area.bottom() - 6.0}, 0, 16, {0, -170}, 150);
                sfx(Sound::Fx::Bop, .8);
            }
            break;
        case St::Fall:
            m_lie = std::min(1.0, m_lie + dt / .4);
            if (m_lie >= 1) {
                m_st = St::Flap;
                m_t = 0;
                feel(Mood::Laugh, 5);
            }
            break;
        case St::Flap:
            r.beast.low = 1;
            r.air = 1.1 + 1.1 * std::sin(m_t * 5.5); // iki kol birden
            r.walking = 1;
            r.walkPh = m_t * 5.5;
            if (m_t > m_puffAt) {
                m_puffAt = m_t + .28;
                for (int s : {-1, 1})
                    pg->snow()->burst({m_x + s * 85 * S, m_area.bottom() - 10.0}, 0, 3, {s * 50.0, -120}, 70);
            }
            if (m_t > 5)
                m_st = St::Rise;
            break;
        case St::Rise:
            m_lie = std::max(0.0, m_lie - dt / .4);
            if (m_lie <= 0) {
                pet->setPuppet(false);
                pet->place({m_x, m_area.bottom() + 1.0}, {0, -380});
                pg->snow()->take(m_area, m_x - 70 * S, m_x + 70 * S); // izi kalır
                say(robot().character().animal() ? pick({QStringLiteral("Oh be! Tüylerim tertemiz ✨"), QStringLiteral("Brrr, buz gibi! 🥶")})
                                                 : pick({QStringLiteral("Bak, melek oldum! 👼"), QStringLiteral("Brrr, buz gibi! 🥶"), QStringLiteral("En güzel iz benimki ❄️")}),
                    2000);
                finish();
                return;
            }
            break;
        case St::Off:
            return;
        }
        if (pet->puppet())
            pet->setPuppetFeet({m_x, m_area.bottom() + 1.0 - 40 * S * m_lie});
        m_win->update();
    }

private:
    enum class St { Go, Fall, Flap, Rise, Off };
    void finish()
    {
        m_win->want(false);
        m_st = St::Off;
    }
    void paint(QPainter& p) const
    {
        if (!pet->puppet())
            return;
        const double e = smooth(m_lie);
        p.save();
        p.translate(m_x, m_area.bottom() + 1);
        p.scale(S, S);
        if (pet->robot().character().animal()) { // sırtüstü döner, patileri havada debelenir
            p.translate(0, -78 - 14 * e);
            p.rotate(m_dir * (180 * e + std::sin(m_t * 5) * 9 * (m_st == St::Flap ? 1 : 0)));
            p.translate(0, 78);
            pet->robot().paint(p, {0, 0}, 1.0);
            p.restore();
            return;
        }
        // Ayakta durduğu yerden sırtüstüne: gövdenin ortası çevresinde döner
        p.translate(-m_dir * 105 * e, -58 * e);
        p.rotate(m_dir * 84 * e);
        pet->robot().paint(p, {0, 0}, 1.0);
        p.restore();
    }

    PropWindow* m_win = nullptr;
    QRect m_area;
    St m_st = St::Go;
    int m_dir = 1;
    double m_x = 0, m_lie = 0, m_t = 0, m_puffAt = 0;
};

} // namespace

std::unique_ptr<Playground::Activity> makeSnowActivity(Playground* pg, Playground::Kind k)
{
    if (!pg->snow() || !pg->snow()->on())
        return nullptr;
    switch (k) {
    case Playground::Kind::Sweep: return std::make_unique<Sweep>(pg);
    case Playground::Kind::Snowball: return std::make_unique<Snowballs>(pg);
    case Playground::Kind::Snowman: return std::make_unique<Snowman>(pg);
    case Playground::Kind::Sled: return std::make_unique<Sled>(pg);
    case Playground::Kind::Angel: return std::make_unique<Angel>(pg);
    default: return nullptr;
    }
}
