#include "LinkPlay.h"
#include "CardKit.h"
#include "PlayCore.h"

#include <QFontMetricsF>
#include <QRadialGradient>
#include <utility>

using namespace PlayKit;

namespace {

// İple bağlı küçük bir paket; altının ortası (0,0)
void paintParcel(QPainter& p, double size)
{
    p.save();
    p.scale(size, size);
    fillStroke(p, roundRect(-34, -46, 68, 46, 6), vgrad(-46, 0, QColor(0xE8, 0xB8, 0x7A), QColor(0xC0, 0x86, 0x4A)), 3);
    p.fillPath(roundRect(-29, -42, 58, 5, 2.5), QColor(255, 255, 255, 80));
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0xE8, 0x4F, 0x5C));
    p.drawRect(QRectF(-5, -45, 10, 44));
    p.drawRect(QRectF(-33, -27, 66, 8));
    for (int s : {-1, 1}) { // fiyonk
        QPainterPath bow;
        bow.moveTo(0, -46);
        bow.cubicTo(s * 7, -62, s * 25, -62, s * 20, -50);
        bow.quadTo(s * 14, -44, 0, -46);
        fillStroke(p, bow, QColor(0xF2, 0x6B, 0x77), 2);
    }
    p.restore();
}

class Going final : public Playground::Activity {
public:
    Going(Playground* pg, std::shared_ptr<Trip> trip)
        : Activity(pg), m_trip(std::move(trip))
    {
    }

    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->bedState() != PetWindow::Bed::None || pet->onWindow())
            return false;
        m_area = pet->screenArea();
        m_G = m_area.bottom() + 1;
        m_x = m_from = clampd(fx(), m_area.left() + 60 * S, m_area.right() - 60 * S);
        m_out = m_trip->side > 0 ? m_area.right() + 190 * S : m_area.left() - 190 * S;
        m_win = makeWindow();
        m_win->paintFn = [this](QPainter& p) { paint(p); };
        pet->setPuppet(true);
        place();
        m_win->want(true);
        sfx(Sound::Fx::Sprout, 1.1, .8);
        return true;
    }
    void stop() override { m_cut = true; }
    bool done() const override { return m_st == St::Off; }
    std::optional<Mood> mood() const override { return Mood::Happy; }

    void step(double dt) override
    {
        if (m_st == St::Off)
            return;
        m_t += dt;
        Robot& r = robot();
        const int dir = m_st == St::Back ? -m_trip->side : m_trip->side;
        if (m_cut && m_st != St::Back) { // hemen ekranda belirir
            if (m_st == St::Away || std::abs(m_x - m_out) < 260 * S)
                m_x = m_trip->side > 0 ? m_area.right() - 80 * S : m_area.left() + 80 * S;
            return land();
        }
        switch (m_st) {
        case St::Take: // paket yukarıdan düşer, tutar
            hold(smooth((m_t - .1) / .3), dt);
            pet->glance({0, m_t < .55 ? -.8 : -.1}, .2);
            if (m_t - dt < kDrop && m_t >= kDrop) {
                r.squashImpulse(3.5);
                r.antennaKick(m_trip->side * 2);
                sfx(Sound::Fx::Pop, .8);
            }
            if (m_t > 1)
                enter(St::Go);
            break;
        case St::Go:
            hold(1, dt);
            if (walk(dir, dt, m_out)) {
                enter(St::Away);
                sfx(Sound::Fx::Whoosh, 1.2, .6);
            }
            break;
        case St::Away:
            if ((m_trip->done && m_t > .9) || m_t > kPatience) {
                m_empty = true;
                m_home = m_out - m_trip->side * std::min(420 * S, std::abs(m_out - m_from));
                enter(St::Back);
            }
            break;
        case St::Back:
            hold(0, dt);
            if (walk(dir, dt, m_home) || m_cut)
                return land();
            break;
        case St::Off:
            break;
        }
        place();
        m_win->update();
    }

private:
    enum class St { Take, Go, Away, Back, Off };
    static constexpr double kDrop = .45;     // paketin düşmesi
    static constexpr double kPatience = 20;  // bundan uzun sürerse bekletmez, döner

    bool animal() const { return pet->robot().character().animal(); }
    void enter(St s)
    {
        m_st = s;
        m_t = 0;
        m_v = 0;
    }
    void hold(double k, double dt)
    {
        Robot& r = robot();
        if (animal())
            return;
        m_hold += (k - m_hold) * (1 - std::exp(-dt * 12));
        r.hug = m_hold; // kucağında
    }
    bool walk(int dir, double dt, double to) // vardıysa true
    {
        // Geniş ekranda da iki üç saniyede kenara varır
        const double top = std::max(330 * S, std::abs(m_out - m_from) / 2.4);
        m_v = std::min(top, m_v + 900 * S * dt);
        m_x += dir * m_v * dt;
        const bool there = (to - m_x) * dir <= 0;
        if (there)
            m_x = to;
        Robot& r = robot();
        r.walking = there ? 0 : 1;
        r.walkPh += m_v * dt / (15 * S);
        r.heading = there ? 0 : dir;
        r.run = 1.5;
        if (animal())
            r.beast.turnTo = dir;
        r.lookDir(dir * .9, .1);
        pet->setLean(there ? 0 : dir * 4);
        return there;
    }
    void land()
    {
        m_x = clampd(m_x, m_area.left() + 70 * S, m_area.right() - 70 * S);
        pet->setPuppetFeet({m_x, m_G});
        pet->setPuppet(false);
        pet->place({m_x, m_G}, {0, 0});
        robot().walking = 0;
        m_win->want(false);
        if (!m_cut)
            robot().wave(1.2);
        m_st = St::Off;
    }
    void place()
    {
        // Balon ve kart onu izler: dışarıdayken kenarda kalır
        pet->setPuppetFeet({clampd(m_x, m_area.left() + 30 * S, m_area.right() - 30 * S), m_G});
        const double x = m_st == St::Away ? m_trip->side > 0 ? double(m_area.right()) : double(m_area.left()) : m_x;
        // Yandaki ekrana taşmaz: orası öbür bilgisayar değil
        m_win->setArea(QRectF(x - 230 * S, m_G - 420 * S, 460 * S, 436 * S).intersected(QRectF(m_area.left(), m_area.top(), m_area.width(), m_area.height() + 16 * S)));
    }

    void paint(QPainter& p) const
    {
        if (m_st == St::Off)
            return;
        if (m_st == St::Away)
            return tag(p);
        const Robot& r = pet->robot();
        const double rx = r.character().shadow() * S;
        p.save();
        p.translate(m_x, m_G);
        p.scale(1, 10 * S / rx);
        QRadialGradient g(QPointF(0, 0), rx);
        g.setColorAt(0, QColor(15, 25, 35, 105));
        g.setColorAt(.6, QColor(15, 25, 35, 50));
        g.setColorAt(1, QColor(15, 25, 35, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(QPointF(0, 0), rx, rx);
        p.restore();
        r.paint(p, {m_x, m_G}, S);
        if (m_empty)
            return;
        const double fall = m_st == St::Take ? 1 - std::min(1.0, m_t * m_t / (kDrop * kDrop)) : 0;
        const double sway = m_st == St::Go ? std::sin(r.walkPh * 2) : 0;
        p.save();
        p.setOpacity(clampd((1 - fall) * 3, 0, 1));
        p.translate(m_x, m_G);
        p.scale(S, S);
        if (animal()) { // ağzında, fiyonğundan tutmuş
            const QPointF at = r.character().grip(r);
            p.translate(at.x() + r.beast.turn * 6, at.y() + 52 - 170 * fall);
            p.rotate(sway * 5);
            paintParcel(p, .8);
        } else {
            p.rotate(r.lean);
            p.translate(0, -22 - 260 * fall + 2 * sway);
            p.rotate(sway * 2);
            paintParcel(p, .92);
        }
        p.restore();
    }

    // Çıktığı kenarda ne götürdüğü ve ne kadarının gittiği
    void tag(QPainter& p) const
    {
        const double show = smooth(m_t / .3);
        const QString text = m_trip->done ? QStringLiteral("Gitti!") : QStringLiteral("%%1").arg(int(clampd(m_trip->progress, 0, 1) * 100));
        const double w = 104, h = 34;
        p.translate(m_trip->side > 0 ? m_area.right() + 1 - w * show : m_area.left() - w * (1 - show), m_G - 150 * S);
        QPainterPath box = m_trip->side > 0 ? roundRect(0, 0, w + 14, h, 10) : roundRect(-14, 0, w + 14, h, 10);
        p.fillPath(box, Qt::white);
        p.save();
        p.setClipPath(box);
        p.fillRect(QRectF(0, h - 6, w * clampd(m_trip->done ? 1 : m_trip->progress, 0, 1), 6), QColor(0xFF, 0xB0, 0x2E));
        p.restore();
        p.strokePath(box, QPen(CardKit::kOutline, 2.2));
        p.save();
        p.translate(22, 25);
        paintParcel(p, .38);
        p.restore();
        p.setFont(CardKit::fontOf(14, QFont::DemiBold));
        p.setPen(CardKit::kInk);
        p.drawText(QRectF(40, 0, w - 44, h - 4), Qt::AlignCenter, text);
    }

    std::shared_ptr<Trip> m_trip;
    PropWindow* m_win = nullptr;
    QRect m_area;
    St m_st = St::Take;
    bool m_cut = false, m_empty = false;
    double m_G = 0, m_x = 0, m_from = 0, m_out = 0, m_home = 0, m_t = 0, m_v = 0, m_hold = 0;
};

} // namespace

std::unique_ptr<Playground::Activity> makeTrip(Playground* pg, std::shared_ptr<Trip> trip) { return std::make_unique<Going>(pg, std::move(trip)); }
