#include "PlayCore.h"
#include "Snow.h"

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

} // namespace

std::unique_ptr<Playground::Activity> makeBurrow(Playground* pg)
{
    return std::make_unique<Burrow>(pg);
}
