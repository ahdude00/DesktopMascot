#include "PaintKit.h"
#include "PlayCore.h"
#include "Sculpt.h"
#include "Snow.h"

#include <QPolygonF>
#include <cmath>
#include <vector>

// Açılış: karakter kendi yumurtasından çıkar. Dokunmazsan on beş saniyede kendisi çıkar; her tıklama kabuğu biraz
// daha çatlatır, üçüncüde kırılır. Claude seni beklerse ya da başka bir şey istenirse hemen açılır.

using namespace PlayKit;

namespace {

constexpr double kRim = -97;    // kabuğun açıldığı hiza; yumurtanın dibi (0,0)
constexpr double kAlone = 15;   // kendiliğinden çıkış, saniye
constexpr double kPeek = 1.35;  // açılınca dışarı atlamadan önce etrafına bakar
constexpr double kJump = .5;
constexpr double kReach = 100;  // yumurtanın yanına bu kadar atlar, birim

// Kırık kenar; kapsül kendiliğinden açılınca düzdür
QPolygonF rimLine(bool broken)
{
    if (!broken)
        return QPolygonF() << QPointF(-66, kRim) << QPointF(66, kRim);
    static const double tooth[] = {0, -7, 6, -8, 8, -6, 7, -9, 5, -7, 6, -5, 0};
    QPolygonF z;
    for (int i = 0; i <= 12; ++i)
        z << QPointF(-66 + i * 11, kRim + tooth[i]);
    return z;
}

QPainterPath shellEdge()
{
    QPainterPath p;
    p.addEllipse(QPointF(0, -66), 56, 85);
    return p;
}

class Hatch final : public Playground::Activity {
public:
    using Activity::Activity;
    Playground::Kind kind() const override { return Playground::Kind::Hatch; }

    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->bedState() != PetWindow::Bed::None)
            return false;
        m_area = pet->screenArea();
        m_G = m_area.bottom() + 1;
        m_x = m_area.left() + m_area.width() / 2.0; // ekranın tam ortasına düşer
        pet->setPuppet(true);
        pet->setPuppetFeet({m_x, m_G});
        m_win = makeWindow();
        m_win->setArea(QRectF(m_x - 250 * S, m_G - 380 * S, 500 * S, 380 * S));
        m_win->paintFn = [this](QPainter& p) { paint(p); };
        m_win->pressFn = [this](QMouseEvent* e) {
            if (e->button() != Qt::LeftButton)
                return false; // sağ tık menüyü açar
            tap();
            return true;
        };
        m_win->want(true);
        return true;
    }
    void stop() override { m_rush = true; } // bekletmeden açılır
    bool done() const override { return m_st == St::Off; }
    std::optional<Mood> mood() const override
    {
        if (m_st <= St::Wait)
            return buried() ? Mood::Calm : Mood::Asleep;
        if (m_st == St::Open)
            return m_t < .75 ? (gentle() ? Mood::Sleepy : Mood::Surprised) : Mood::Calm;
        return Mood::Happy;
    }

    void step(double dt) override
    {
        if (m_st == St::Ready) { // yumurta yontulana kadar görünmez; bir aksilik olursa beklemeden çıkar
            m_t += dt;
            m_win->update();
            if (m_ready && m_t > .6)
                enter(St::Enter);
            else if (m_t > 8 || (m_rush && m_t > 1))
                free();
            return;
        }
        m_t += dt;
        m_age += dt;
        Robot& r = robot();
        for (Shard& s : m_shards) {
            s.t += dt;
            s.v.ry() += 900 * dt;
            s.p += s.v * dt;
            s.turn += s.spin * dt;
            if (s.p.y() > -3) {
                s.p.setY(-3);
                s.v = {s.v.x() * .4, -s.v.y() * .25};
                s.spin *= .4;
            }
        }
        m_shards.erase(std::remove_if(m_shards.begin(), m_shards.end(), [](const Shard& s) { return s.t > 1.7; }), m_shards.end());
        for (Puff& f : m_puffs)
            f.t += dt;
        m_puffs.erase(std::remove_if(m_puffs.begin(), m_puffs.end(), [](const Puff& f) { return f.t > 1; }), m_puffs.end());

        switch (m_st) {
        case St::Enter:
            if (!m_landed && m_t > .5) {
                m_landed = true;
                sfx(Sound::Fx::Bop, buried() ? .7 : 1.1, .7);
                if (buried())
                    dirt(18, 210); // yarısına kadar gömülür
                else
                    puff(8, -4, 38, 14);
            }
            if (m_t > .95)
                enter(St::Wait);
            break;
        case St::Wait: {
            // Kendi kendine de uyanır: aralıklarla kıpırdanır, sonunda çıkar
            const int due = m_age > kAlone - .5 ? 3 : m_age > 10 ? 2 : m_age > 5 ? 1 : 0;
            if (m_stage < 3 && (m_rush || due > m_stage))
                advance(false);
            else if (m_t - m_shakeAt > 2.4)
                shake(3 + 2.5 * m_stage, .5);
            m_crack += (m_taps / 3.0 - m_crack) * (1 - std::exp(-dt * 26));
            m_wake += (m_stage / 3.0 - m_wake) * (1 - std::exp(-dt * 7));
            if (m_stage >= 3 && m_t > m_openAt)
                open();
            break;
        }
        case St::Open:
            m_wake = 1;
            if (m_t > kPeek || (m_rush && m_t > .5)) {
                enter(St::Jump);
                sfx(Sound::Fx::Boing, 1.1, .6);
            }
            break;
        case St::Jump:
            r.air = std::sin(clampd(m_t / kJump, 0, 1) * kPi);
            if (m_t >= kJump) {
                pet->setPuppetFeet({m_x + m_dir * kReach * S, m_G});
                pet->setPuppet(false);
                pet->place({m_x + m_dir * kReach * S, m_G}, {0, 0});
                if (!m_rush)
                    robot().wave(1.4);
                if (buried())
                    robot().beast.shakeT = .8; // üstünü başını silkeler
                if (!m_rush) { // aceleyle çıktıysa söyleyecek daha önemli bir şeyi vardır
                    sfx(Sound::Fx::Hi);
                    say(pick(robot().character().hatchLines()), 2600);
                    feel(Mood::Happy, 2.6);
                }
                enter(St::Fade);
            }
            break;
        case St::Fade: // boş kabuk biraz sallanıp kaybolur
            if (m_t > .8)
                free();
            break;
        default:
            break;
        }
        if (pet->puppet()) {
            Beast& b = r.beast;
            r.lookDir(m_st == St::Open && m_t < .7 ? -.7 * m_dir : .7 * m_dir, 0);
            if (buried()) { // yumurtadan arka ayaklarının üstünde doğrulur
                b.turn = b.turnTo = m_dir;
                const bool up = m_st < St::Jump || m_t < kJump * .35;
                b.standT = up ? .3 : 0;
                if (up)
                    b.stand = 1;
            }
        }
        m_win->update();
    }

private:
    enum class St { Ready, Enter, Wait, Open, Jump, Fade, Off };
    struct Shard {
        QPointF p, v;
        double turn, spin, size, t;
        int tint;
    };
    struct Puff {
        double x, y, vx, up, r, t;
    };

    // Kazan karakterler yarı gömülü bir yumurtadan pençeleriyle çıkar; diğerleri kapsülden
    bool buried() const { return pet->robot().character().animal(); }
    bool gentle() const { return !buried() && !m_smashed; } // kapsülün kapağı kendiliğinden kalktı
    bool snowy() const { return pg->snow() && pg->snow()->on(); }

    void enter(St s)
    {
        m_st = s;
        m_t = m_shakeAt = 0;
    }
    void free()
    {
        m_win->want(false);
        if (pet->puppet())
            pet->setPuppet(false);
        m_st = St::Off;
    }
    void shake(double amp, double len)
    {
        m_shakeAt = m_t;
        m_shakeAmp = amp;
        m_shakeLen = len;
    }
    void puff(int n, double y, double w, double up)
    {
        for (int i = 0; i < n; ++i) {
            const double s = i % 2 ? 1 : -1;
            m_puffs.push_back({s * w * rnd(.7, 1), y - rnd(0, 10), s * rnd(35, 90), up * rnd(.2, 1), rnd(8, 18), 0});
        }
    }
    void scatter(int n, double power)
    {
        for (int i = 0; i < n; ++i) {
            const double a = -kPi * rnd(.02, .98), v = power * rnd(150, 380);
            m_shards.push_back({{rnd(-34, 34), kRim + rnd(-8, 8)}, {std::cos(a) * v, std::sin(a) * v}, rnd(0, 360), rnd(-500, 500), rnd(4, 9), 0, int(rnd(0, 100))});
        }
    }

    void tap()
    {
        if (m_st != St::Wait || m_stage >= 3)
            return;
        ++m_taps;
        advance(true);
    }
    void advance(bool byHand)
    {
        m_stage = byHand ? m_stage + 1 : m_rush ? 3 : m_stage + 1;
        m_smashed = byHand;
        shake(6 + 4 * m_stage, .55);
        m_hitAt = byHand ? m_t : -1;
        if (byHand) {
            scatter(3 + m_stage, .5);
            sfx(Sound::Fx::Bonk, 1.5 + .15 * m_stage, .5);
            sfx(Sound::Fx::Pop, 1.2, .7);
        } else if (!m_rush) {
            sfx(buried() ? Sound::Fx::Pop : Sound::Fx::Chirp, buried() ? .8 : 1.3, .45);
        }
        if (buried())
            dirt(5, 110);
        else if (!byHand && m_stage == 3)
            puff(10, kRim + 4, 50, 12); // kapsül buharını salar
        m_openAt = m_t + (m_rush ? .15 : byHand ? .16 : .5);
    }
    void dirt(int n, double up) // yumurtanın dibindeki kar ya da toprak sıçrar
    {
        if (snowy())
            pg->snow()->burst({m_x, m_G - 8}, 0, n, {0, -up}, 110);
        else
            puff(n, -8, 34, up * .3);
    }
    void open()
    {
        enter(St::Open);
        if (gentle()) {
            sfx(Sound::Fx::Twinkle, 1, .8);
        } else {
            scatter(16, 1);
            sfx(Sound::Fx::Pop, .7);
            sfx(Sound::Fx::Whoosh, 1.2, .5);
            if (buried())
                dirt(16, 230);
        }
    }

    // ---------------------------------------------------------------- çizim; birimler Gardi'ninki, (0,0) yumurtanın dibi

    void half(QPainter& p, Sculpt::Part egg, bool top) const
    {
        const QPolygonF rim = rimLine(!gentle());
        QPainterPath side;
        side.addPolygon(rim);
        side.lineTo(90, top ? -210 : 20);
        side.lineTo(-90, top ? -210 : 20);
        side.closeSubpath();
        p.save();
        p.setClipPath(side, Qt::IntersectClip);
        Sculpt::sculptLater(p, egg);
        cracks(p);
        p.restore();
        p.save();
        p.setClipPath(shellEdge(), Qt::IntersectClip);
        p.setPen(roundPen(QColor(35, 45, 62, 220), 1.6));
        p.drawPolyline(rim);
        p.restore();
    }

    void cracks(QPainter& p) const
    {
        const double k = std::min(1.0, m_crack);
        if (k < .02)
            return;
        QPainterPath line;
        const QPolygonF z = rimLine(true);
        bool on = false;
        for (int i = 0; i + 1 < z.size(); ++i)
            for (int s = 0; s < 6; ++s) { // ilk vurulan yerden iki yana yürür
                const QPointF q = z[i] + (z[i + 1] - z[i]) * (s / 6.0);
                if (std::abs(q.x() - 6) > 62 * k)
                    continue;
                on ? line.lineTo(q) : line.moveTo(q);
                on = true;
            }
        static const struct { QPointF a, b, c; double at; } twigs[] = {{{-11, -91}, {-17, -78}, {-12, -68}, .30},  {{11, -104}, {15, -117}, {9, -128}, .42},
                                                                     {{22, -90}, {27, -76}, {21, -66}, .48},     {{-22, -105}, {-27, -118}, {-20, -127}, .56},
                                                                     {{33, -103}, {40, -92}, {37, -80}, .64}};
        for (const auto& t : twigs) {
            const double u = clampd((k - t.at) * 4, 0, 1);
            if (u <= 0)
                continue;
            line.moveTo(t.a);
            line.lineTo(t.a + (t.b - t.a) * std::min(1.0, u * 2));
            if (u > .5)
                line.lineTo(t.b + (t.c - t.b) * (u * 2 - 1));
        }
        p.save();
        p.setClipPath(shellEdge(), Qt::IntersectClip);
        if (!buried()) // içerideki ışık sızar
            p.strokePath(line, roundPen(QColor(110, 250, 240, 110), 6));
        p.strokePath(line.translated(.8, 1), roundPen(QColor(255, 255, 255, 120), 3.2));
        p.strokePath(line, roundPen(QColor(24, 32, 48), 2));
        p.restore();
    }

    void lights(QPainter& p) const // kapsülün ışık halkası uyandıkça dolar
    {
        const RGB glow{95, 243, 231};
        p.setPen(Qt::NoPen);
        const double lit = m_wake * 9;
        for (int i = 0; i < 9; ++i) {
            const double on = clampd(lit - i, 0, 1), x = -44 + i * 11;
            if (on <= 0)
                continue;
            Kit::radialGlow(p, {x, kRim + 1}, 10, glow, .45 * on);
            p.setBrush(QColor(95, 243, 231, int(235 * on)));
            p.drawRoundedRect(QRectF(x - 4, kRim - 1.1, 8, 4), 1.5, 1.5);
        }
        const double beat = .5 + .5 * std::sin(m_age * (2.4 + 5 * m_wake));
        Kit::radialGlow(p, {0, -56}, 17, glow, .5 * beat);
        p.setBrush(QColor(95, 243, 231, int(60 + 180 * beat)));
        p.drawEllipse(QPointF(0, -56), 8, 8);
    }

    void paws(QPainter& p) const // kabuğu içeriden delen patiler
    {
        for (int i = 0; i < 2; ++i) {
            const double u = smooth((m_wake * 3 - i - .35) / .5);
            if (u <= .01)
                continue;
            p.save();
            p.translate(i ? 25 : -20, i ? -88 : -74);
            p.setPen(QPen(QColor(16, 22, 36), 1.5));
            p.setBrush(QColor(10, 14, 26));
            p.drawEllipse(QPointF(0, 0), 12 * u, 10 * u);
            p.rotate(i ? 14 : -12);
            p.translate(0, -3 - 10 * u - 2 * std::sin(m_age * 9 + i * 2));
            p.setPen(QPen(QColor(8, 12, 24), 1));
            p.setBrush(QColor(0x1E, 0x2A, 0x52));
            p.drawRoundedRect(QRectF(-8, -6, 16, 20 * u + 4), 7, 7);
            p.setBrush(QColor(0xF3, 0xEF, 0xE4));
            for (int c = -1; c <= 1; ++c) {
                QPainterPath claw(QPointF(c * 5 - 1.8, -5));
                claw.quadTo(c * 5, -15, c * 5 + 1.4, -14);
                claw.quadTo(c * 5 + 2.4, -9, c * 5 + 1.8, -5);
                p.drawPath(claw);
            }
            p.restore();
        }
    }

    void mound(QPainter& p, double k) const
    {
        if (k <= .01)
            return;
        const bool snow = snowy();
        p.setPen(Qt::NoPen);
        for (int i : {-3, 3, -2, 2, -1, 1, 0}) {
            const double h = (27 - std::abs(i) * 5) * k;
            p.setBrush(vgrad(-h, 4, snow ? QColor(Qt::white) : QColor(0x9A, 0x6B, 0x45), snow ? QColor(0xC2, 0xD5, 0xEC) : QColor(0x6B, 0x45, 0x2A)));
            p.drawEllipse(QPointF(i * 25, 3), 25, h);
        }
    }

    void figure(QPainter& p, double x, double y, double k) const
    {
        p.save();
        p.translate(x, y);
        p.scale(k, k);
        pet->robot().paint(p, {0, 0}, 1.0);
        p.restore();
    }

    void paint(QPainter& p)
    {
        const Sculpt::Part egg = pet->robot().character().egg();
        p.translate(m_x, m_G);
        p.scale(S, S);
        if (m_st == St::Ready) { // yalnızca yontulup yontulmadığına bakar
            p.save();
            p.setOpacity(0);
            m_ready = Sculpt::sculptLater(p, egg);
            p.restore();
            return;
        }
        if (m_st == St::Off)
            return;

        // Duruşu: düşer, sallanır, vurulunca basılır
        double y = 0, turn = 0, squash = 0, heap = 1;
        if (m_st == St::Enter && !buried()) {
            y = m_t < .5 ? -360 * (1 - m_t * m_t * 4) : m_t < .8 ? -110 * ((m_t - .5) / .3) * (1 - (m_t - .5) / .3) : 0;
            squash = m_t > .5 && m_t < .62 ? .12 * (1 - (m_t - .5) / .12) : 0;
        } else if (buried()) { // düşüp saplanır, uyandıkça biraz daha çıkar
            const double fall = m_st == St::Enter ? std::min(1.0, m_t * m_t * 4) : 1, grown = m_st == St::Enter ? smooth((m_t - .46) / .16) : 1;
            y = -400 * (1 - fall) + (m_st <= St::Wait ? 50 - 30 * m_wake : 20 * (1 - smooth(m_t / .3)) * (m_st == St::Open ? 1 : 0));
            heap = m_st <= St::Wait ? grown : m_st == St::Open ? 1 - .55 * smooth(m_t / .5) : .45;
        }
        if (m_st == St::Wait) {
            const double u = (m_t - m_shakeAt) / m_shakeLen;
            if (u > 0 && u < 1)
                turn = m_shakeAmp * std::sin(u * 6 * kPi) * (1 - u) * std::min(1.0, u * 6);
            if (m_hitAt >= 0 && m_t - m_hitAt < .14)
                squash = .09 * std::sin((m_t - m_hitAt) / .14 * kPi);
        }
        const double gone = m_st == St::Fade ? smooth((m_t - .1) / .6) : 0;
        if (!buried()) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(12, 20, 34, int(70 * (1 - gone) * clampd(1 + y / 360, .15, 1))));
            p.drawEllipse(QPointF(0, 1), 50, 6);
        }

        if (m_st <= St::Wait) {
            p.save();
            p.translate(0, y);
            p.rotate(turn);
            p.scale(1 + squash, 1 - squash);
            Sculpt::sculptLater(p, egg);
            if (!buried())
                lights(p);
            cracks(p);
            if (buried())
                paws(p);
            p.restore();
        } else {
            const double u = m_st == St::Open ? m_t : kPeek + m_t, jump = m_st == St::Open ? 0 : m_st == St::Jump ? clampd(m_t / kJump, 0, 1) : 1;
            const double flash = 1 - smooth(u / .7);
            if (flash > 0) {
                QRadialGradient g(QPointF(0, kRim + y), 150);
                g.setColorAt(0, QColor(255, 250, 220, int(215 * flash)));
                g.setColorAt(.4, QColor(255, 236, 160, int(85 * flash)));
                g.setColorAt(1, QColor(255, 230, 140, 0));
                p.setPen(Qt::NoPen);
                p.setBrush(g);
                p.drawEllipse(QPointF(0, kRim + y), 150, 150);
            }
            p.save();
            p.translate(0, y);
            const double rock = jump > 0 && gone < 1 ? -5 * m_dir * std::sin(std::min(1.6, jump + (m_st == St::Fade ? m_t * 2 : 0)) * 8) * (1 - gone) : 0;
            // Kabuğun içi
            p.save();
            p.setOpacity(1 - gone);
            p.rotate(rock);
            p.setPen(QPen(QColor(35, 45, 62), 1.4));
            p.setBrush(vgrad(kRim - 10, kRim + 8, QColor(0xC0, 0xCA, 0xDC), QColor(0x5E, 0x6B, 0x86)));
            p.drawEllipse(QPointF(0, kRim), 52, 9);
            p.restore();
            if (gentle() && u < 1.1) { // kapağın altından taşan ışık
                const double k = 1 - smooth((u - .6) / .5);
                QLinearGradient g(0, kRim, 0, kRim - 150);
                g.setColorAt(0, QColor(120, 250, 240, int(150 * k)));
                g.setColorAt(1, QColor(120, 250, 240, 0));
                p.setPen(Qt::NoPen);
                p.setBrush(g);
                p.drawPolygon(QPolygonF() << QPointF(-46, kRim) << QPointF(46, kRim) << QPointF(72, kRim - 150) << QPointF(-72, kRim - 150));
            }
            const double tiny = buried() ? .60 : .66, sit = buried() ? -6 : -8;
            if (jump <= 0) { // içinden doğrulur; gövdesi kabuğun dışına taşmaz
                QPainterPath room, body;
                room.addRect(-220, -420, 440, 420 + kRim - 2);
                body.addEllipse(QPointF(0, -70), 53, 62);
                p.save();
                p.setClipPath(room.united(body), Qt::IntersectClip);
                figure(p, buried() ? -6 * m_dir : 0, sit + 70 * (1 - smooth(u / (gentle() ? .8 : .28))) + 1.2 * std::sin(u * 5), tiny);
                p.restore();
            }
            p.save();
            p.setOpacity(1 - gone);
            p.rotate(rock);
            half(p, egg, false);
            p.restore();
            // Üst yarısı: kapsülde kapak gibi kalkıp yana düşer, kırılınca savrulur
            p.save();
            if (gentle()) {
                const double w = smooth((u - 1) / .35);
                p.translate(-m_dir * 96 * w, -62 * smooth(u / .6) + 130 * w * w - 20 * w);
                p.rotate(-m_dir * 75 * w);
                p.setOpacity(1 - std::max(gone, smooth((u - 1.5) / .4)));
            } else {
                p.setOpacity(clampd((1.6 - u) * 2, 0, 1));
                p.translate(-m_dir * 150 * u, std::min(40.0, -300 * u + 430 * u * u) - 115);
                p.rotate(-m_dir * 260 * std::min(u, .95));
                p.translate(0, 115);
            }
            if (p.opacity() > .01)
                half(p, egg, true);
            p.restore();
            p.restore();
            if (jump > 0 && jump < 1)
                figure(p, m_dir * kReach * jump, y + sit * (1 - jump) - 370 * jump * (1 - jump), tiny + (1 - tiny) * smooth(jump));
        }
        if (buried())
            mound(p, heap * (1 - gone));

        const bool animal = buried();
        for (const Shard& s : m_shards) {
            QPolygonF bit;
            bit << QPointF(-s.size, -s.size * .5) << QPointF(s.size * .3, -s.size) << QPointF(s.size, s.size * .2) << QPointF(-s.size * .2, s.size * .8);
            p.save();
            p.setOpacity(clampd((1.7 - s.t) * 3, 0, 1));
            p.translate(s.p);
            p.rotate(s.turn);
            p.setPen(QPen(QColor(30, 40, 56), 1.2));
            p.setBrush(animal ? (s.tint % 2 ? QColor(0x22, 0x30, 0x5C) : QColor(0xEE, 0xF1, 0xF8)) : s.tint % 4 ? QColor(0xF1, 0xF4, 0xF9) : QColor(0xFF, 0x98, 0x1E));
            p.drawPolygon(bit);
            p.restore();
        }
        p.setPen(Qt::NoPen);
        for (const Puff& f : m_puffs) {
            p.setBrush(QColor(255, 255, 255, int(125 * (1 - f.t) * (1 - f.t))));
            const double r = f.r * (.5 + f.t);
            p.drawEllipse(QPointF(f.x + f.vx * f.t, f.y - f.up * f.t), r, r * .8);
        }
    }

    PropWindow* m_win = nullptr;
    QRect m_area;
    St m_st = St::Ready;
    int m_dir = 1, m_stage = 0, m_taps = 0;
    bool m_ready = false, m_rush = false, m_smashed = false, m_landed = false;
    double m_G = 0, m_x = 0, m_t = 0, m_age = 0;
    double m_crack = 0, m_wake = 0, m_hitAt = -1, m_openAt = 0;
    double m_shakeAt = 0, m_shakeAmp = 0, m_shakeLen = .5;
    std::vector<Shard> m_shards;
    std::vector<Puff> m_puffs;
};

} // namespace

std::unique_ptr<Playground::Activity> makeHatch(Playground* pg)
{
    return std::make_unique<Hatch>(pg);
}
