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

// Yandan girip çıkan Gardi'nin ortak yanı: kukla olarak yürür, gölgesi ve elindeki paketle çizilir
class Walker : public Playground::Activity {
public:
    using Activity::Activity;

    void stop() override { m_cut = true; }
    std::optional<Mood> mood() const override { return Mood::Happy; }

protected:
    static constexpr double kDrop = .45; // paketin kucağına düşmesi

    bool animal() const { return pet->robot().character().animal(); }
    bool ready() const { return pet->mode() == PetWindow::Mode::Ground && !pet->puppet() && pet->bedState() == PetWindow::Bed::None; }
    // Ekranın o yandaki kenarının dışı
    double outside(int side) const { return side > 0 ? m_area.right() + 190 * S : m_area.left() - 190 * S; }
    void open(double x)
    {
        m_G = m_area.bottom() + 1;
        m_x = x;
        m_win = makeWindow();
        m_win->paintFn = [this](QPainter& p) { paint(p); };
        pet->setPuppet(true);
        place(m_x);
        m_win->want(true);
    }
    void hold(double k, double dt)
    {
        Robot& r = robot();
        if (animal())
            return;
        m_hold += (k - m_hold) * (1 - std::exp(-dt * 12));
        r.hug = m_hold; // kucağında
    }
    bool walk(int dir, double dt, double to, double far) // vardıysa true
    {
        // Geniş ekranda da iki üç saniyede varır
        const double top = std::max(330 * S, far / 2.4);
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
    // Kendi penceresine döner, olduğu yerde
    void land()
    {
        m_x = clampd(m_x, m_area.left() + 70 * S, m_area.right() - 70 * S);
        pet->setPuppetFeet({m_x, m_G});
        pet->setPuppet(false);
        pet->place({m_x, m_G}, {0, 0});
        robot().walking = 0;
        m_win->want(false);
    }
    void place(double x, double least = 0) // least: iki yanda en az bu kadar yer
    {
        // Balon ve kart onu izler: dışarıdayken kenarda kalır
        pet->setPuppetFeet({clampd(m_x, m_area.left() + 30 * S, m_area.right() - 30 * S), m_G});
        const double half = std::max(230 * S, least);
        // Yandaki ekrana taşmaz: orası öbür bilgisayar değil
        m_win->setArea(QRectF(x - half, m_G - 420 * S, 2 * half, 436 * S).intersected(QRectF(m_area.left(), m_area.top(), m_area.width(), m_area.height() + 16 * S)));
    }
    virtual void paint(QPainter& p) const = 0;

    void figure(QPainter& p) const
    {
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
    }
    void carried(QPainter& p, double fall = 0) const // fall: 1 yukarıda .. 0 kucağında
    {
        const Robot& r = pet->robot();
        const double sway = m_v > 0 ? std::sin(r.walkPh * 2) : 0;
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

    static constexpr double kDown = .55, kPop = 1.25, kUnpacked = kPop + .7; // paketin yere varması, açılması, bitişi
    void unpacking(int side, double dt) // m_t: bırakmaya başlayalı
    {
        hold(m_t < .25 ? 1 : 0, dt);
        pet->glance({-side * .7, .6}, .2);
        if (m_t - dt < kDown && m_t >= kDown)
            sfx(Sound::Fx::Bop, 1.1, .8);
        if (m_t - dt < kPop && m_t >= kPop) {
            sfx(Sound::Fx::Tada);
            robot().wave(1.4);
        }
    }
    void unpack(QPainter& p, int side) const
    {
        // Kucağından yana, yere: küçük bir sıçramayla
        const double u = smooth((m_t - .1) / (kDown - .1)), gone = smooth((m_t - kPop) / .5);
        p.save();
        const Robot& r = pet->robot();
        const double mouth = animal() ? r.character().grip(r).x() + r.beast.turn * 6 : 0;
        p.translate(m_x + (mouth * (1 - u) - side * 105 * u) * S, m_G);
        p.scale(S, S);
        p.setOpacity(1 - gone);
        const double from = animal() ? r.character().grip(r).y() + 52 : -22;
        p.translate(0, from * (1 - u) - 70 * std::sin(u * kPi) - 40 * gone);
        paintParcel(p, .92 + .35 * gone);
        p.setPen(roundPen(QColor(0xFF, 0xB0, 0x2E), 4));
        for (int i = 0; gone > 0 && i < 8; ++i) { // açılırken saçılan ışıklar
            const double a = kPi * (i + .5) / 8;
            const QPointF d(-std::cos(a), -std::sin(a));
            p.drawLine(QPointF(0, -26) + d * (34 + 46 * gone), QPointF(0, -26) + d * (46 + 58 * gone));
        }
        p.restore();
    }

    PropWindow* m_win = nullptr;
    QRect m_area;
    bool m_cut = false;
    double m_G = 0, m_x = 0, m_t = 0, m_v = 0, m_hold = 0;
};

// ---------------------------------------------------------------- gidiş

class Going final : public Walker {
public:
    Going(Playground* pg, std::shared_ptr<Trip> trip)
        : Walker(pg), m_trip(std::move(trip))
    {
    }

    bool begin() override
    {
        if (!ready() || pet->onWindow())
            return false;
        m_area = pet->screenArea();
        m_from = clampd(fx(), m_area.left() + 60 * S, m_area.right() - 60 * S);
        m_out = outside(m_trip->side);
        open(m_from);
        m_win->pressFn = [this](QMouseEvent* e) {
            if (m_st != St::Away || !m_trip->far || e->button() != Qt::LeftButton)
                return false;
            m_trip->called = true;
            return true;
        };
        if (m_trip->name.isEmpty())
            enter(St::Go);
        else
            sfx(Sound::Fx::Sprout, 1.1, .8);
        return true;
    }
    bool done() const override { return m_st == St::Off; }

    void step(double dt) override
    {
        if (m_st == St::Off)
            return;
        m_t += dt;
        Robot& r = robot();
        if (m_cut) { // hemen ekranda belirir
            if (m_st == St::Away || std::abs(m_x - m_out) < 260 * S)
                m_x = m_trip->side > 0 ? m_area.right() - 80 * S : m_area.left() + 80 * S;
            return finish();
        }
        const double far = std::abs(m_out - m_from);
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
            hold(m_trip->name.isEmpty() ? 0 : 1, dt);
            if (walk(m_trip->side, dt, m_out, far)) {
                enter(St::Away);
                m_trip->out = true;
                sfx(Sound::Fx::Whoosh, 1.2, .6);
            }
            break;
        case St::Away:
            if (m_trip->far ? m_trip->home : (m_trip->done && m_t > .9) || m_t > kPatience) {
                m_home = m_out - m_trip->side * std::min(420 * S, far);
                enter(St::Back);
            }
            break;
        case St::Back:
            hold(m_trip->bring ? 1 : 0, dt);
            if (walk(-m_trip->side, dt, m_home, far)) {
                if (!m_trip->bring)
                    return finish();
                enter(St::Put);
            }
            break;
        case St::Put:
            unpacking(m_trip->side, dt);
            if (m_t > kUnpacked)
                return finish();
            break;
        case St::Off:
            break;
        }
        if (m_st == St::Away) // etiketin yazısı küçülmez
            place(m_trip->side > 0 ? m_area.right() : m_area.left(), 150 * S + 90);
        else
            place(m_x);
        m_win->update();
    }

private:
    enum class St { Take, Go, Away, Back, Put, Off };
    static constexpr double kPatience = 20; // orada görünmüyorsa bundan uzun bekletmez, döner

    void enter(St s)
    {
        m_st = s;
        m_t = 0;
        m_v = 0;
    }
    void finish()
    {
        land();
        if (!m_cut)
            robot().wave(1.2);
        m_st = St::Off;
    }

    void paint(QPainter& p) const override
    {
        if (m_st == St::Off)
            return;
        if (m_st == St::Away)
            return tag(p);
        figure(p);
        if (m_st == St::Put)
            unpack(p, m_trip->side);
        else if (m_st == St::Back ? m_trip->bring : !m_trip->name.isEmpty())
            carried(p, m_st == St::Take ? 1 - std::min(1.0, m_t * m_t / (kDrop * kDrop)) : 0);
    }

    // Çıktığı kenarda: paketin ne kadarı gitti, sonra nerede olduğu. Oradaysa tıklayınca geri gelir.
    void tag(QPainter& p) const
    {
        const bool sending = !m_trip->name.isEmpty() && !m_trip->done;
        const bool there = m_trip->far && !sending;
        const double show = smooth(m_t / .3), h = 34;
        const QFont font = CardKit::fontOf(14, QFont::DemiBold);
        const QString text = sending ? QStringLiteral("%%1").arg(int(clampd(m_trip->progress, 0, 1) * 100))
                             : there ? QFontMetricsF(font).elidedText(m_trip->where, Qt::ElideRight, 150 * S + 40) + QStringLiteral("  ↩")
                                     : QStringLiteral("Gitti!");
        const double w = std::max(104.0, QFontMetricsF(font).horizontalAdvance(text) + (there ? 28 : 52));
        p.translate(m_trip->side > 0 ? m_area.right() + 1 - w * show : m_area.left() - w * (1 - show), m_G - 150 * S);
        QPainterPath box = m_trip->side > 0 ? roundRect(0, 0, w + 14, h, 10) : roundRect(-14, 0, w + 14, h, 10);
        p.fillPath(box, Qt::white);
        if (!there) {
            p.save();
            p.setClipPath(box);
            p.fillRect(QRectF(0, h - 6, w * (sending ? clampd(m_trip->progress, 0, 1) : 1), 6), QColor(0xFF, 0xB0, 0x2E));
            p.restore();
        }
        p.strokePath(box, QPen(CardKit::kOutline, 2.2));
        if (!there) {
            p.save();
            p.translate(22, 25);
            paintParcel(p, .38);
            p.restore();
        }
        p.setFont(font);
        p.setPen(CardKit::kInk);
        p.drawText(there ? QRectF(0, 0, w, h) : QRectF(40, 0, w - 44, h - 4), Qt::AlignCenter, text);
    }

    std::shared_ptr<Trip> m_trip;
    St m_st = St::Take;
    double m_from = 0, m_out = 0, m_home = 0;
};

// ---------------------------------------------------------------- misafirken

class Arrival final : public Walker {
public:
    Arrival(Playground* pg, int side, bool parcel)
        : Walker(pg), m_side(side), m_parcel(parcel)
    {
    }

    bool begin() override
    {
        if (!ready())
            return false;
        m_area = QGuiApplication::primaryScreen()->availableGeometry();
        open(outside(m_side));
        m_to = m_x - m_side * std::min(620 * S, m_area.width() * .5 + 190 * S);
        sfx(Sound::Fx::Whoosh, 1.1, .6);
        return true;
    }
    bool done() const override { return m_st == St::Off; }

    void step(double dt) override
    {
        if (m_st == St::Off)
            return;
        m_t += dt;
        if (m_cut) {
            land();
            m_st = St::Off;
            return;
        }
        if (m_st == St::Come) {
            hold(m_parcel ? 1 : 0, dt);
            if (walk(-m_side, dt, m_to, std::abs(outside(m_side) - m_to))) {
                m_st = St::Put;
                m_t = m_v = 0;
                robot().wave(m_parcel ? 0 : 1.6);
                sfx(Sound::Fx::Hi);
            }
        } else {
            if (m_parcel)
                unpacking(m_side, dt);
            else
                hold(0, dt);
            if (m_t > (m_parcel ? kUnpacked : .5)) {
                land();
                m_st = St::Off;
                return;
            }
        }
        place(m_x);
        m_win->update();
    }

private:
    enum class St { Come, Put, Off };

    void paint(QPainter& p) const override
    {
        if (m_st == St::Off)
            return;
        figure(p);
        if (!m_parcel)
            return;
        if (m_st == St::Come)
            return carried(p);
        unpack(p, m_side);
    }

    const int m_side;
    const bool m_parcel;
    St m_st = St::Come;
    double m_to = 0;
};

class Leaving final : public Walker {
public:
    Leaving(Playground* pg, int side, bool parcel)
        : Walker(pg), m_side(side), m_parcel(parcel)
    {
    }

    bool begin() override
    {
        if (!ready() || pet->onWindow())
            return false;
        m_area = pet->screenArea();
        open(clampd(fx(), m_area.left() + 60 * S, m_area.right() - 60 * S));
        m_from = m_x;
        if (m_parcel)
            sfx(Sound::Fx::Sprout, 1.1, .8);
        else
            robot().wave(1.3);
        return true;
    }
    bool done() const override { return m_off; }
    void step(double dt) override
    {
        if (m_off)
            return;
        m_t += dt;
        hold(m_parcel ? smooth((m_t - .1) / .3) : 0, dt);
        if (m_parcel && m_t - dt < kDrop && m_t >= kDrop) {
            robot().squashImpulse(3.5);
            sfx(Sound::Fx::Pop, .8);
        }
        if (m_cut || (m_t > (m_parcel ? 1 : .7) && walk(m_side, dt, outside(m_side), std::abs(outside(m_side) - m_from)))) {
            // Yere konmaz: bir sonraki gelişinde buradan başlar, o zamana kadar gizlidir
            robot().walking = 0;
            m_win->want(false);
            m_off = true;
            return;
        }
        place(m_x);
        m_win->update();
    }

private:
    void paint(QPainter& p) const override
    {
        figure(p);
        if (m_parcel)
            carried(p, 1 - std::min(1.0, m_t * m_t / (kDrop * kDrop)));
    }

    const int m_side;
    const bool m_parcel;
    double m_from = 0;
    bool m_off = false;
};

} // namespace

std::unique_ptr<Playground::Activity> makeTrip(Playground* pg, std::shared_ptr<Trip> trip) { return std::make_unique<Going>(pg, std::move(trip)); }
std::unique_ptr<Playground::Activity> makeArrival(Playground* pg, int side, bool parcel) { return std::make_unique<Arrival>(pg, side, parcel); }
std::unique_ptr<Playground::Activity> makeLeaving(Playground* pg, int side, bool parcel) { return std::make_unique<Leaving>(pg, side, parcel); }
