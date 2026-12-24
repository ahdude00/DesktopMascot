#include "Play.h"
#include "PetWindow.h"
#include "Util.h"

#include <QLineF>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QStringList>
#include <QTransform>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kGravity = 2600; // PetWindow ile aynı

const QColor kOutline(23, 34, 42);
const QColor kWood(0xC9, 0x8B, 0x5B), kWoodLo(0x9C, 0x65, 0x3D);
const QColor kLeaf(0x4E, 0x9A, 0x3E), kLeafLo(0x35, 0x74, 0x2B);

double smooth(double t)
{
    t = clampd(t, 0, 1);
    return t * t * (3 - 2 * t);
}

double easeOutBack(double t)
{
    t = clampd(t, 0, 1);
    const double c1 = 1.70158, c3 = c1 + 1, u = t - 1;
    return 1 + c3 * u * u * u + c1 * u * u;
}

QPainterPath roundRect(double x, double y, double w, double h, double r)
{
    QPainterPath p;
    p.addRoundedRect(QRectF(x, y, w, h), r, r);
    return p;
}

QPainterPath circle(QPointF c, double r)
{
    QPainterPath p;
    p.addEllipse(c, r, r);
    return p;
}

QLinearGradient vgrad(double y0, double y1, const QColor& a, const QColor& b)
{
    QLinearGradient g(0, y0, 0, y1);
    g.setColorAt(0, a);
    g.setColorAt(1, b);
    return g;
}

QPen roundPen(const QColor& c, double w)
{
    return QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
}

void fillStroke(QPainter& p, const QPainterPath& path, const QBrush& fill, double w = 3)
{
    p.fillPath(path, fill);
    p.strokePath(path, roundPen(kOutline, w));
}

QString pick(const QStringList& list)
{
    return list.at(int(rnd01() * list.size()) % list.size());
}

double lerp(double a, double b, double k) { return a + (b - a) * k; }

// Sahne penceresi: şeffaf, her zaman üstte; içi küresel (ekran) koordinatlarında çizilir.
// Boş pikseller tıklamayı alttaki pencereye geçirir.
class PropWindow : public QWidget {
public:
    std::function<void(QPainter&)> paintFn;
    std::function<bool(QMouseEvent*)> pressFn; // true dönerse tıklama işlendi

    explicit PropWindow(Playground* pg)
        : m_pg(pg)
    {
        setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool | Qt::NoDropShadowWindowHint
                       | Qt::WindowDoesNotAcceptFocus);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_NoSystemBackground);
        setWindowTitle(QStringLiteral("Gardi oyun"));
    }

    void setArea(const QRectF& r)
    {
        setGeometry(QRect(int(std::floor(r.left())), int(std::floor(r.top())), int(std::ceil(r.width())) + 1,
                          int(std::ceil(r.height())) + 1));
    }
    // İstenen görünürlük; tam ekran uygulamada Playground hepsini gizler.
    void want(bool on)
    {
        m_want = on;
        setVisible(on && m_pg->shown());
    }
    bool wanted() const { return m_want; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(), Qt::transparent);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(-pos());
        if (paintFn)
            paintFn(p);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (pressFn && pressFn(e))
            return;
        if (e->button() == Qt::RightButton)
            emit m_pg->menuRequested(e->globalPosition().toPoint());
        else if (e->button() == Qt::LeftButton)
            emit m_pg->poked();
    }

private:
    Playground* m_pg;
    bool m_want = false;
};

} // namespace

// ---------------------------------------------------------------- oyunların ortak tabanı

class Playground::Activity {
public:
    explicit Activity(Playground* pg)
        : pg(pg), pet(pg->pet()), S(pet->scale())
    {
    }
    virtual ~Activity()
    {
        // Gardi'yi oyundan önceki hâline döndür
        Robot& r = pet->robot();
        r.held = Held::None;
        r.bouquet.clear();
        r.armPose = r.kick = r.shades = r.earCup = r.hat = 0;
        pet->setSpeed(1);
        pet->setLean(0);
        if (pet->puppet())
            pet->setPuppet(false);
    }
    virtual Kind kind() const = 0;
    virtual bool begin() = 0;
    virtual void step(double dt) = 0;
    virtual void stop() = 0;
    virtual bool done() const = 0;
    virtual std::optional<Mood> mood() const { return Mood::Happy; }

    void setShown(bool on)
    {
        for (PropWindow* w : wins)
            w->setVisible(on && w->wanted());
    }
    QList<QWidget*> windows() const
    {
        QList<QWidget*> v;
        for (PropWindow* w : wins)
            if (w->isVisible())
                v.append(w);
        return v;
    }

protected:
    PropWindow* makeWindow()
    {
        m_owned.push_back(std::make_unique<PropWindow>(pg));
        wins.append(m_owned.back().get());
        return m_owned.back().get();
    }
    void say(const QString& text, int ms) { emit pg->said(text, ms); }
    void sfx(Sound::Fx fx, double pitch = 1, double gain = 1) { emit pg->sound(fx, pitch, gain); }
    void feel(Mood m, double sec) { emit pg->moodFor(m, sec); }
    Robot& robot() { return pet->robot(); }
    double fx() const { return pet->feet().x(); }

    Playground* pg;
    PetWindow* pet;
    double S;
    QList<PropWindow*> wins;

private:
    std::vector<std::unique_ptr<PropWindow>> m_owned;
};

namespace {

// ---------------------------------------------------------------- futbol

// Ekranın köşesine kale kurar; topu sürüp kaleye şut çeker, arada bir de top sektirir.
// Topa tıklarsan sen de vurursun. Top ayrı bir pencere değildir: hızlı giden bir pencereyi her karede
// taşımak titretir, bu yüzden top, topun çıkabileceği yüksekliğe kadar uzanan sabit saha penceresinde çizilir.
class Football final : public Playground::Activity {
public:
    using Activity::Activity;
    Playground::Kind kind() const override { return Playground::Kind::Football; }

    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->bedState() != PetWindow::Bed::None)
            return false;
        const QRect a = pet->screenArea();
        m_side = pet->freeCorner(fx() > a.center().x() ? 1 : -1);
        m_G = a.bottom() + 1;
        m_W = m_side > 0 ? a.right() + 1 : a.left();
        m_top = std::max(double(a.top()), m_G - 640 * S); // sahanın tavanı: top buradan geri seker
        m_fieldW = std::min(900 * S, a.width() * .55);
        m_goalD = 118 * S;
        m_goalH = 112 * S;
        m_R = 21 * S;
        m_total = rnd(70, 100);

        m_field = makeWindow();
        m_field->setArea(QRectF(std::min(m_W, m_W - m_side * m_fieldW), m_top, m_fieldW, m_G + 8 * S - m_top));
        m_field->paintFn = [this](QPainter& p) {
            paintField(p);
            paintBall(p);
        };
        m_field->pressFn = [this](QMouseEvent* e) {
            // Topa tıklama vuruştur; sahanın başka bir yerine tıklamak oyunu bitirir
            if (e->button() != Qt::LeftButton || m_closing || QLineF(e->globalPosition(), m_ball).length() > m_R * 1.6)
                return false;
            // Sen de vurabilirsin
            m_bv = QPointF(rnd(-450, 450), -rnd(800, 1100));
            sfx(Sound::Fx::Kick, 1.1);
            if (rnd01() < .4)
                say(pick({QStringLiteral("Hey, pas ver! ⚽"), QStringLiteral("Güzel vuruş!"), QStringLiteral("Bana at, bana!")}), 1500);
            return true;
        };
        // Top gökten düşerek gelir
        m_ball = QPointF(m_W - m_side * m_fieldW * .5, std::max(m_G - 420 * S, m_top + m_R));
        m_bv = QPointF(-m_side * 120, 0);
        m_field->want(true);
        say(pick({QStringLiteral("Biraz top oynayayım ⚽"), QStringLiteral("Maç saati! ⚽"),
                  QStringLiteral("Bugün kaç gol atarım acaba?")}),
            2200);
        return true;
    }

    void stop() override { m_closing = true; }
    bool done() const override { return m_closing && m_openK <= 0 && m_ballK <= 0; }

    void step(double dt) override
    {
        m_t += dt;
        Robot& r = robot();
        if (pet->mode() == PetWindow::Mode::Drag)
            m_closing = true; // seni tutup kaldırdın: oyun biter
        if (m_t > m_total && !m_closing) {
            m_closing = true;
            say(pick({QStringLiteral("Maç bitti! 🏁 %1 gol attım.").arg(m_goals), QStringLiteral("Yoruldum, bu kadar yeter 😅"),
                      QStringLiteral("Düdük çaldı! Skor: Gardi %1 - 0 Kale").arg(m_goals)}),
                2600);
        }

        if (m_closing) {
            m_openK = std::max(0.0, m_openK - dt / .5);
            if (m_ballK > 0 && m_ballK - dt / .3 <= 0)
                sfx(Sound::Fx::Pop);
            m_ballK = std::max(0.0, m_ballK - dt / .3);
            r.kick = std::max(0.0, r.kick - dt * 5);
            r.earCup = std::max(0.0, r.earCup - dt / .3);
            pet->setLean(0);
            pet->setSpeed(1);
            if (done())
                m_field->want(false);
        } else {
            m_openK = std::min(1.0, m_openK + dt / .6);
            m_ballK = std::min(1.0, m_ballK + dt / .25);
            m_crossY = m_ball.y(); // sektirmede topun bu karede hangi yüksekliği geçtiğini bilmek için
            m_landed = false;
            for (int i = 0; i < 2; ++i)
                updateBall(dt / 2);
            think(dt);
        }
        m_field->update();
    }

private:
    enum class St { Play, Juggle, Celebrate };

    double front() const { return m_W - m_side * m_goalD; } // kale ağzı
    double bar() const { return m_G - m_goalH; }            // üst direk
    bool behindFront(double x) const { return m_side > 0 ? x > front() : x < front(); }

    void updateBall(double dt)
    {
        const double prevY = m_ball.y();
        m_bv.ry() += kGravity * dt;
        m_ball += m_bv * dt;
        m_spin += m_bv.x() * dt / m_R;

        const bool inGoalX = behindFront(m_ball.x());
        // Üst direğin üstüne düşerse orada yuvarlanır
        const bool onBar = inGoalX && prevY + m_R <= bar() + 2;
        const double floor = onBar ? bar() - m_R : m_G - m_R;
        if (m_ball.y() > floor) {
            m_ball.ry() = floor;
            if (m_bv.y() > 160) {
                m_bv.ry() = -m_bv.y() * .55;
                m_bv.rx() *= .92;
                m_landed = m_landed || !onBar; // yalnızca çime düşme; üst direkten sekme sayılmaz
            } else {
                m_bv.ry() = 0;
            }
            m_bv.rx() *= std::exp(-dt * 1.1);
            // Üst direğin üstünde duracak gibiyse sahaya doğru yuvarlanır: Gardi oraya yetişemez
            if (onBar && m_bv.y() == 0 && std::abs(m_bv.x()) < 60)
                m_bv.rx() = -m_side * rnd(200, 260);
        }
        // Ağlar: kaleye giren top yavaşlar, gol sayılır
        if (inGoalX && m_ball.y() > bar()) {
            if (!m_inGoal) {
                m_inGoal = true;
                if (m_st != St::Celebrate) // sevinç sürerken ağlardan seken top yeniden gol sayılmaz
                    onGoal();
            }
            m_bv.rx() *= std::exp(-dt * 5);
        } else if (!inGoalX) {
            m_inGoal = false;
        }
        // Duvar (ekran kenarı) ve sahanın görünmez iç sınırı
        const double wall = m_W - m_side * m_R, inner = m_W - m_side * (m_fieldW - m_R);
        if ((m_ball.x() - wall) * m_side > 0) {
            m_ball.rx() = wall;
            m_bv.rx() = -m_bv.x() * .45;
        }
        if ((inner - m_ball.x()) * m_side > 0) {
            m_ball.rx() = inner;
            m_bv.rx() = -m_bv.x() * .5;
        }
        if (m_ball.y() < m_top + m_R) {
            m_ball.ry() = m_top + m_R;
            m_bv.ry() = std::abs(m_bv.y()) * .3;
        }
    }

    void onGoal()
    {
        ++m_goals;
        m_st = St::Celebrate;
        m_stT = 0;
        m_cupped = false;
        m_kickT = -1;
        robot().kick = 0;
        const QRect a = pet->screenArea();
        m_celebX = clampd(fx() - m_side * 170 * S, a.left() + 60 * S, a.right() - 60 * S); // kaleden uzaklaşıp tribüne koşar
        sfx(Sound::Fx::Goal);
        feel(Mood::Laugh, 1.2);
        say(pick({QStringLiteral("GOOOL! ⚽"), QStringLiteral("Ve top ağlarda! 🥅"), QStringLiteral("Muhteşem bir gol! 🎉"),
                  QStringLiteral("Gardi'den harika bir vuruş!"), QStringLiteral("Kaleci nerede? Ha, yok 😄")}),
            1200);
    }

    // Top düşerken cy yüksekliğini hangi x'te geçecek (duvar sekmeleri hesaba katılmaz)
    double landingX(double cy) const
    {
        const double vy = m_bv.y(), d = vy * vy - 2 * kGravity * (m_ball.y() - cy);
        if (d < 0)
            return m_ball.x();
        const double t = (-vy + std::sqrt(d)) / kGravity;
        if (t < 0)
            return m_ball.x();
        const double lo = std::min(m_W, m_W - m_side * m_fieldW) + 40 * S;
        const double hi = std::max(m_W, m_W - m_side * m_fieldW) - 40 * S;
        return clampd(m_ball.x() + m_bv.x() * t, lo, hi);
    }

    void startKick()
    {
        m_kickT = 0;
        m_kickHit = false;
        robot().kickSide = m_side;
    }

    void think(double dt)
    {
        Robot& r = robot();
        // Tekme animasyonu
        if (m_kickT >= 0) {
            m_kickT += dt;
            const double u = m_kickT / .3;
            r.kick = std::sin(kPi * std::min(1.0, u));
            if (u >= .35 && !m_kickHit) {
                m_kickHit = true;
                const double footX = fx() + m_side * 30 * S;
                if (std::abs(m_ball.x() - footX) < m_R + 42 * S && m_ball.y() > m_G - m_R - 48 * S) {
                    sfx(Sound::Fx::Kick, rnd(.9, 1.1));
                    if (rnd01() < .3) {
                        // Sektirmeye başla
                        m_bv = QPointF(m_side * rnd(10, 50), -rnd(1050, 1200));
                        m_st = St::Juggle;
                        m_juggles = 0;
                        m_juggleGoal = 4 + int(rnd01() * 11);
                        m_header = false;
                    } else {
                        m_bv = QPointF(m_side * rnd(650, 1300), -rnd(150, 850));
                    }
                }
            }
            if (u >= 1) {
                m_kickT = -1;
                r.kick = 0;
            }
        }

        switch (m_st) {
        case St::Celebrate: {
            // Icardi sevinci: koşar, durur, iki elini kulaklarına götürüp "duyamıyorum!" der; tribün coşar.
            m_stT += dt;
            const bool cup = m_stT > .9 && m_stT < 3.6;
            if (m_stT < .9) {
                pet->setSpeed(2.2);
                pet->walkOnGround(m_celebX);
            } else {
                pet->stopWalking();
            }
            if (cup && !m_cupped) {
                m_cupped = true;
                sfx(Sound::Fx::Roar);
                feel(Mood::Happy, 2.8);
                r.antennaKick(3);
                say(pick({QStringLiteral("Duyamıyorum! 👂"), QStringLiteral("Aşkın olayııım! 🎶"), QStringLiteral("Sesinizi duyamıyorum! 👂"),
                          QStringLiteral("Daha yüksek! 👂🔊")}),
                    2600);
            }
            r.earCup = cup ? std::min(1.0, r.earCup + dt / .3) : std::max(0.0, r.earCup - dt / .3);
            // Kulak verip sağa sola salınır, tribünü dinler
            pet->setLean(cup ? std::sin((m_stT - .9) * 3.2) * 5 * r.earCup : 0);
            if (m_stT >= 4) {
                r.earCup = 0;
                pet->setLean(0);
                // Top hâlâ ağlardaysa kaleden yuvarlanarak çıkar (sevinç sırasında kendisi sekip çıkmış olabilir).
                // Kalenin içinde başlaması yeni bir gol değildir.
                if (behindFront(m_ball.x())) {
                    m_ball = QPointF(m_W - m_side * m_goalD * .5, m_G - m_R);
                    m_bv = QPointF(-m_side * rnd(380, 520), -260);
                    m_inGoal = true;
                }
                m_st = St::Play;
            }
            return;
        }
        case St::Juggle: {
            const double cy = m_header ? m_G - 206 * S - m_R : m_G - 40 * S - m_R;
            // Topun o anki yerini değil, ayağına/kafasına ineceği noktayı izler: hedef uçuş boyunca sabit
            // kalır, Gardi bir kere koşup durur. Top 52 birimlik genişlikte ayağa değebildiği için 30 birimden
            // küçük farklarda hiç yürümez; yoksa tek karelik mini adımlarla titrer.
            const double target = landingX(cy);
            pet->setSpeed(1.8);
            if (pet->walking() || std::abs(target - fx()) > 30 * S)
                pet->walkOnGround(target);
            const bool crossing = m_bv.y() > 0 && m_crossY < cy && m_ball.y() >= cy;
            if (crossing && std::abs(m_ball.x() - fx()) < 52 * S && m_juggles < m_juggleGoal) {
                m_ball.ry() = cy;
                m_bv = QPointF(clampd((fx() - m_ball.x()) * 3, -120, 120) + rnd(-50, 50), -(m_header ? rnd(820, 950) : rnd(950, 1150)));
                ++m_juggles;
                sfx(Sound::Fx::Kick, m_header ? 1.35 : rnd(.95, 1.1), .8);
                if (m_header) {
                    r.squashImpulse(3);
                    r.antennaKick(3);
                } else {
                    startKick();
                    m_kickHit = true; // vuruş zaten yapıldı, yalnızca ayak sallanır
                }
                m_header = rnd01() < .25;
                if (m_juggles % 5 == 0)
                    say(QStringLiteral("%1!").arg(m_juggles), 900);
            } else if (m_landed || (m_bv.y() == 0 && m_ball.y() >= m_G - m_R - 1)) {
                // Konuma bakmak yetmez: ilk yarım adımda yere değen top ikincide yeniden havalanmış olur
                m_st = St::Play;
                if (m_juggles >= 10) {
                    feel(Mood::Laugh, 2);
                    say(QStringLiteral("Rekor! %1 kere sektirdim! 🏆").arg(m_juggles), 2400);
                } else if (m_juggles >= 3) {
                    say(pick({QStringLiteral("Of, %1 kere! 😅"), QStringLiteral("%1! Fena değil."),
                              QStringLiteral("%1 kere… bir dahakine daha çok!")})
                            .arg(m_juggles),
                        2000);
                }
            }
            return;
        }
        case St::Play: {
            if (m_kickT >= 0) {
                pet->stopWalking();
                return;
            }
            const double lo = std::min(m_W, m_W - m_side * m_fieldW) + 40 * S;
            const double hi = std::max(m_W, m_W - m_side * m_fieldW) - 40 * S;
            const double stand = clampd(m_ball.x() - m_side * (m_R + 34 * S), lo, hi);
            pet->setSpeed(1.6);
            // Top kalenin içinde durduysa Gardi oraya giremez: top kendiliğinden dışarı yuvarlanır
            if (m_inGoal && std::abs(m_bv.x()) < 40 && m_ball.y() > m_G - m_R - 2)
                m_bv = QPointF(-m_side * rnd(380, 520), -260);
            const bool ready = std::abs(fx() - stand) < 18 * S && m_ball.y() > m_G - m_R - 30 * S && std::abs(m_bv.x()) < 260
                            && !m_inGoal;
            if (ready && pet->mode() == PetWindow::Mode::Ground) {
                pet->stopWalking();
                startKick();
            } else if (pet->walking() || std::abs(stand - fx()) > 8 * S) {
                pet->walkOnGround(stand);
            }
            return;
        }
        }
    }

    void paintField(QPainter& p)
    {
        const double k = easeOutBack(m_openK);
        if (k <= .001)
            return;
        const double lo = std::min(m_W, m_W - m_side * m_fieldW), hi = std::max(m_W, m_W - m_side * m_fieldW);
        p.save();
        p.translate(0, m_G);
        p.scale(1, k);
        p.translate(0, -m_G);

        // Çim şerit: köşeden içeri doğru solar
        QLinearGradient fade(m_W, 0, m_W - m_side * m_fieldW, 0);
        fade.setColorAt(0, QColor(0x5D, 0xB8, 0x4E));
        fade.setColorAt(.8, QColor(0x5D, 0xB8, 0x4E, 200));
        fade.setColorAt(1, QColor(0x5D, 0xB8, 0x4E, 0));
        QPainterPath grass;
        grass.moveTo(lo, m_G);
        for (double x = lo; x <= hi; x += 6 * S) {
            const double h = (6 + 4 * std::sin(x * .37) + 3 * std::sin(x * 1.3)) * S;
            grass.lineTo(x, m_G - h);
            grass.lineTo(x + 3 * S, m_G - 2 * S);
        }
        grass.lineTo(hi, m_G);
        grass.closeSubpath();
        p.fillPath(grass, fade);

        // Topun gölgesi
        const double h = clampd((m_G - m_R - m_ball.y()) / (320 * S), 0, 1);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(15, 25, 35, int(60 * (1 - h * .7) * m_ballK)));
        p.drawEllipse(QPointF(m_ball.x(), m_G - 2 * S), m_R * (1 - h * .5), 4 * S * (1 - h * .5));

        // Kale: ağ, direkler, üst direk
        const double f = front(), b = bar(), back = m_W - m_side * 6 * S;
        QPainterPath net;
        net.addRect(QRectF(QPointF(std::min(f, back), b), QPointF(std::max(f, back), m_G)));
        p.fillPath(net, QColor(255, 255, 255, 50));
        p.setPen(QPen(QColor(255, 255, 255, 170), 1.3));
        for (double x = 0; x <= m_goalD; x += 13 * S)
            p.drawLine(QPointF(f + m_side * x, b), QPointF(f + m_side * x, m_G));
        for (double y = b; y <= m_G; y += 13 * S)
            p.drawLine(QPointF(f, y), QPointF(back, y));
        QPainterPath posts;
        posts.moveTo(f, m_G);
        posts.lineTo(f, b);
        posts.lineTo(back, b);
        posts.lineTo(back, m_G);
        p.strokePath(posts, roundPen(kOutline, 9 * S + 3));
        p.strokePath(posts, roundPen(Qt::white, 9 * S));
        p.restore();
    }

    void paintBall(QPainter& p)
    {
        const double r = m_R * easeOutBack(m_ballK);
        if (r <= .5)
            return;
        p.save();
        p.translate(m_ball);
        const QPainterPath body = circle(QPointF(0, 0), r);
        p.fillPath(body, QBrush(QColor(0xFA, 0xFA, 0xFA)));
        p.save();
        p.setClipPath(body);
        p.rotate(m_spin * 180 / kPi);
        auto pentagon = [&](QPointF c, double rr, double a0) {
            QPainterPath pg;
            for (int i = 0; i < 5; ++i) {
                const double a = a0 + i * 2 * kPi / 5;
                const QPointF q = c + QPointF(std::cos(a) * rr, std::sin(a) * rr);
                i ? pg.lineTo(q) : pg.moveTo(q);
            }
            pg.closeSubpath();
            return pg;
        };
        p.fillPath(pentagon({0, 0}, r * .36, -kPi / 2), QColor(0x22, 0x26, 0x2E));
        p.setPen(QPen(QColor(0x22, 0x26, 0x2E), std::max(1.0, r * .06)));
        for (int i = 0; i < 5; ++i) {
            const double a = -kPi / 2 + i * 2 * kPi / 5;
            const QPointF c(std::cos(a) * r * .95, std::sin(a) * r * .95);
            p.fillPath(pentagon(c, r * .3, a + kPi / 5), QColor(0x22, 0x26, 0x2E));
            p.drawLine(QPointF(std::cos(a) * r * .36, std::sin(a) * r * .36), c * .72);
        }
        p.restore();
        // Parlama ve gölge tarafı
        QRadialGradient shade(QPointF(-r * .35, -r * .4), r * 1.5);
        shade.setColorAt(0, QColor(255, 255, 255, 90));
        shade.setColorAt(.6, QColor(255, 255, 255, 0));
        shade.setColorAt(1, QColor(0, 20, 40, 70));
        p.fillPath(body, shade);
        p.strokePath(body, roundPen(kOutline, std::max(1.5, r * .1)));
        p.restore();
    }

    PropWindow* m_field = nullptr;
    int m_side = 1;
    double m_G = 0, m_W = 0, m_top = 0, m_fieldW = 0, m_goalD = 0, m_goalH = 0, m_R = 10;
    QPointF m_ball, m_bv;
    double m_spin = 0, m_crossY = 0;
    bool m_landed = false, m_inGoal = false;
    double m_openK = 0, m_ballK = 0, m_t = 0, m_total = 80, m_stT = 0;
    bool m_closing = false;
    St m_st = St::Play;
    double m_kickT = -1;
    bool m_kickHit = false;
    int m_juggles = 0, m_juggleGoal = 0, m_goals = 0;
    bool m_header = false, m_cupped = false;
    double m_celebX = 0;
};

// ---------------------------------------------------------------- çiçek toplama

// Görev çubuğunun üstünde çiçekler açar; Gardi tek tek koparıp buket yapar, koklar ve sana verir.
class Flowers final : public Playground::Activity {
public:
    using Activity::Activity;
    Playground::Kind kind() const override { return Playground::Kind::Flowers; }

    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->bedState() != PetWindow::Bed::None)
            return false;
        const QRect a = pet->screenArea();
        m_G = a.bottom() + 1;
        const double span = std::min(1000 * S, a.width() * .7);
        const double cx = clampd(fx(), a.left() + span / 2, a.right() - span / 2);
        m_x0 = cx - span / 2;
        m_x1 = cx + span / 2;
        const int n = 5 + int(rnd01() * 3);
        double born = .4;
        for (int i = 0; i < n; ++i) {
            if (addFlower(born))
                born += rnd(.35, .75);
        }
        if (m_fl.empty())
            return false;
        m_win = makeWindow();
        m_win->setArea(QRectF(m_x0, m_G - 120 * S, span, 126 * S));
        m_win->paintFn = [this](QPainter& p) { paint(p); };
        m_win->want(true);
        say(pick({QStringLiteral("Aa, çiçekler açıyor! 🌷"), QStringLiteral("Bahar geldi galiba 🌼"),
                  QStringLiteral("Sana çiçek toplayayım mı? 🌸")}),
            2400);
        return true;
    }

    void stop() override
    {
        if (m_closing)
            return;
        m_closing = true;
        robot().held = Held::None; // buket düşer
        robot().bouquet.clear();
    }
    bool done() const override { return m_closing && m_openK <= 0; }

    void step(double dt) override
    {
        m_t += dt;
        Robot& r = robot();
        if (pet->mode() == PetWindow::Mode::Drag)
            stop();
        for (Flower& f : m_fl) {
            if (m_t < f.born)
                continue;
            f.grow = std::min(1.0, f.grow + dt / 1.1);
            if (f.grow >= 1) {
                if (f.bloom <= 0)
                    sfx(Sound::Fx::Sprout, rnd(.9, 1.25));
                f.bloom = std::min(1.0, f.bloom + dt / .6);
            }
            if (f.picked)
                f.gone = std::min(1.0, f.gone + dt / .5);
        }
        // Arada bir yenileri de biter
        if (!m_closing && m_st == St::Walk && m_t > 4 && m_fl.size() < 8 && rnd01() < dt * .05)
            addFlower(m_t + .2);

        if (m_closing) {
            m_openK = std::max(0.0, m_openK - dt / .6);
            r.armPose = std::max(0.0, r.armPose - dt * 3);
            pet->setLean(0);
            if (done())
                m_win->want(false);
            m_win->update();
            return;
        }
        m_openK = std::min(1.0, m_openK + dt / .3);

        switch (m_st) {
        case St::Walk: {
            int best = -1;
            for (int i = 0; i < int(m_fl.size()); ++i) {
                const Flower& f = m_fl[size_t(i)];
                if (!f.picked && f.bloom > .6 && (best < 0 || std::abs(f.x - fx()) < std::abs(m_fl[size_t(best)].x - fx())))
                    best = i;
            }
            if (best < 0) {
                const bool waiting = std::any_of(m_fl.begin(), m_fl.end(), [](const Flower& f) { return !f.picked; });
                if (!waiting && !r.bouquet.empty()) {
                    m_st = St::Sniff;
                    m_stT = 0;
                    feel(Mood::Love, 2.2);
                }
                break;
            }
            pet->setSpeed(1.15);
            if (pet->walkOnGround(m_fl[size_t(best)].x - 46 * S)) {
                m_target = best;
                m_st = St::Pick;
                m_stT = 0;
                m_plucked = false;
            }
            break;
        }
        case St::Pick: {
            m_stT += dt;
            const double u = std::min(1.0, m_stT / .9), bend = std::sin(kPi * u);
            pet->setLean(16 * bend);
            r.armPose = r.bouquet.empty() ? bend : 1;
            r.armAngle = u < .5 ? 12 : lerp(12, 48, (u - .5) / .5);
            if (u >= .5 && !m_plucked) {
                m_plucked = true;
                Flower& f = m_fl[size_t(m_target)];
                f.picked = true;
                r.bouquet.push_back(f.col);
                r.held = Held::Flowers;
                r.antennaKick(1.5);
                sfx(Sound::Fx::Pop, rnd(.9, 1.25));
                if (rnd01() < .35)
                    say(pick({QStringLiteral("Bu çok güzel! 🌼"), QStringLiteral("Bir tane daha…"), QStringLiteral("Mis gibi kokuyor 🌷"),
                              QStringLiteral("Bu rengi sevdim!"), QStringLiteral("Buket büyüyor 💐")}),
                        1600);
            }
            if (u >= 1) {
                pet->setLean(0);
                m_st = St::Walk;
            }
            break;
        }
        case St::Sniff:
            // Buketi burnuna götürüp koklar
            m_stT += dt;
            r.armPose = 1;
            r.armAngle = lerp(r.armAngle, 150, 1 - std::exp(-dt * 6));
            if (m_stT > 2) {
                m_st = St::Give;
                m_stT = 0;
                sfx(Sound::Fx::Tada);
                feel(Mood::Happy, 3.6);
                say(pick({QStringLiteral("Bunlar senin için! 💐"), QStringLiteral("Sana çiçek topladım 🌸"),
                          QStringLiteral("Al bakalım, taze taze! 🌼"), QStringLiteral("Masana koyarsın 💐")}),
                    3200);
            }
            break;
        case St::Give:
            // Buketi sana doğru uzatır, sonra buket parıldayıp kaybolur
            m_stT += dt;
            r.armAngle = lerp(r.armAngle, 105 + std::sin(m_t * 5) * 6, 1 - std::exp(-dt * 6));
            if (m_stT > 3.6) {
                r.held = Held::None;
                r.bouquet.clear();
                sfx(Sound::Fx::Twinkle, 1.2, .7);
                m_closing = true;
            }
            break;
        }
        m_win->update();
    }

private:
    enum class St { Walk, Pick, Sniff, Give };
    struct Flower {
        double x, h, born, phase;
        int type;
        QColor col;
        double grow = 0, bloom = 0, gone = 0;
        bool picked = false;
    };

    bool addFlower(double born)
    {
        for (int tries = 0; tries < 40; ++tries) {
            const double x = rnd(m_x0 + 50 * S, m_x1 - 30 * S);
            if (std::any_of(m_fl.begin(), m_fl.end(), [&](const Flower& f) { return std::abs(f.x - x) < 80 * S; }))
                continue;
            Flower f{x, rnd(40, 62), born, rnd(0, 6.28), int(rnd01() * 4) % 4, {}};
            static const QColor tulips[] = {QColor(0xFF, 0x5C, 0x8A), QColor(0xE8, 0x3E, 0x3E), QColor(0xB0, 0x6C, 0xF0),
                                            QColor(0xFF, 0xC1, 0x3D)};
            switch (f.type) {
            case 0: f.col = Qt::white; break;
            case 1: f.col = tulips[int(rnd01() * 4) % 4]; break;
            case 2: f.col = QColor(0xFF, 0xC8, 0x2E); break;
            default: f.col = rnd01() < .5 ? QColor(0xF0, 0x3A, 0x2E) : QColor(0xFF, 0x8A, 0x1E); break;
            }
            m_fl.push_back(f);
            return true;
        }
        return false;
    }

    void paintHead(QPainter& p, const Flower& f, double k) const
    {
        p.save();
        p.scale(k, k);
        switch (f.type) {
        case 0: // papatya
            p.setPen(roundPen(kOutline, 1.6));
            p.setBrush(Qt::white);
            for (int i = 0; i < 10; ++i) {
                p.save();
                p.rotate(i * 36);
                p.drawEllipse(QPointF(0, -9), 3.6, 7.5);
                p.restore();
            }
            p.setBrush(QColor(0xFF, 0xC8, 0x2E));
            p.drawEllipse(QPointF(0, 0), 5, 5);
            break;
        case 1: { // lale
            QPainterPath cup;
            cup.moveTo(-9, -6);
            cup.lineTo(-6, -16);
            cup.lineTo(-2, -8);
            cup.lineTo(0, -18);
            cup.lineTo(2, -8);
            cup.lineTo(6, -16);
            cup.lineTo(9, -6);
            cup.quadTo(9, 6, 0, 6);
            cup.quadTo(-9, 6, -9, -6);
            fillStroke(p, cup, vgrad(-18, 6, f.col.lighter(125), f.col), 1.8);
            break;
        }
        case 2: // ayçiçeği
            p.setPen(roundPen(kOutline, 1.4));
            p.setBrush(f.col);
            for (int i = 0; i < 14; ++i) {
                p.save();
                p.rotate(i * 360.0 / 14);
                p.drawEllipse(QPointF(0, -11), 3, 6.5);
                p.restore();
            }
            p.setBrush(QColor(0x7A, 0x4A, 0x22));
            p.drawEllipse(QPointF(0, 0), 7.5, 7.5);
            break;
        default: // gelincik
            p.setPen(roundPen(kOutline, 1.6));
            p.setBrush(f.col);
            for (int i = 0; i < 5; ++i) {
                const double a = i * 2 * kPi / 5 - kPi / 2;
                p.drawEllipse(QPointF(std::cos(a) * 6, std::sin(a) * 6), 7, 7);
            }
            p.setBrush(QColor(0x2A, 0x22, 0x2A));
            p.drawEllipse(QPointF(0, 0), 3.5, 3.5);
            break;
        }
        p.restore();
    }

    void paint(QPainter& p) const
    {
        const double fade = smooth(m_openK);
        for (const Flower& f : m_fl) {
            if (m_t < f.born)
                continue;
            p.save();
            p.translate(f.x, m_G);
            p.scale(S, S);
            if (f.picked) {
                // Koparıldığı yerde uçuşan birkaç yaprak
                if (f.gone < 1) {
                    p.setPen(Qt::NoPen);
                    p.setOpacity(1 - f.gone);
                    p.setBrush(f.col == Qt::white ? QColor(0xFF, 0xF4, 0xD6) : f.col);
                    for (int i = 0; i < 6; ++i) {
                        const double a = i * 1.05 + f.phase;
                        p.drawEllipse(QPointF(std::cos(a) * 26 * f.gone, -f.h - std::sin(a) * 18 * f.gone - 10 * f.gone), 3, 2);
                    }
                }
                // Toprakta kalan küçük çimen
                p.setOpacity(fade);
                p.setPen(roundPen(kLeaf, 2.2));
                p.drawLine(QPointF(-4, 0), QPointF(-6, -6));
                p.drawLine(QPointF(3, 0), QPointF(5, -7));
                p.restore();
                continue;
            }
            const double g = smooth(f.grow) * fade, sway = std::sin(m_t * 1.7 + f.phase) * 4 * f.bloom;
            // Toprak tümseği
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0x8A, 0x5A, 0x34, int(220 * std::min(1.0, f.grow * 4) * fade)));
            p.drawEllipse(QPointF(0, 0), 13, 4.5);
            // Sap ve yapraklar
            const QPointF top(sway, -f.h * g);
            QPainterPath stem;
            stem.moveTo(0, 0);
            stem.quadTo(-sway * .3 + 3, -f.h * g * .5, top.x(), top.y());
            p.strokePath(stem, roundPen(kLeafLo, 4.5));
            p.strokePath(stem, roundPen(kLeaf, 2.8));
            if (g > .4) {
                const double lk = std::min(1.0, (g - .4) / .4);
                for (int s : {-1, 1}) {
                    QPainterPath leaf;
                    const QPointF base(sway * .2, -f.h * g * (s < 0 ? .35 : .5));
                    leaf.moveTo(base);
                    leaf.quadTo(base + QPointF(s * 10, -12) * lk, base + QPointF(s * 16, -2) * lk);
                    leaf.quadTo(base + QPointF(s * 8, 4) * lk, base);
                    fillStroke(p, leaf, kLeaf, 1.4);
                }
            }
            if (f.bloom > 0) {
                p.translate(top);
                p.rotate(sway * 2);
                paintHead(p, f, easeOutBack(f.bloom) * (.4 + .6 * fade));
            } else if (g > .9) {
                // Tomurcuk
                fillStroke(p, circle(top, 4), kLeaf, 1.4);
            }
            p.restore();
        }
    }

    PropWindow* m_win = nullptr;
    std::vector<Flower> m_fl;
    double m_G = 0, m_x0 = 0, m_x1 = 0, m_t = 0, m_stT = 0, m_openK = 0;
    St m_st = St::Walk;
    int m_target = -1;
    bool m_plucked = false, m_closing = false;
};

// ---------------------------------------------------------------- deniz keyfi

// Ekranın köşesinde deniz, kum, güneş, şemsiye ve şezlong. Gardi şezlonga uzanır, güneş gözlüğünü
// takar, kokteylini yudumlar. Şezlonga tıklarsan kalkar.
// Sahne birimleri: köşedeki duvardan içeri doğru +x, zeminden yukarı -y (robotunkiyle aynı ölçek).
class Beach final : public Playground::Activity {
public:
    using Activity::Activity;
    Playground::Kind kind() const override { return Playground::Kind::Beach; }

    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->bedState() != PetWindow::Bed::None)
            return false;
        const QRect a = pet->screenArea();
        m_side = pet->freeCorner(fx() > a.center().x() ? 1 : -1);
        m_G = a.bottom() + 1;
        m_W = m_side > 0 ? a.right() + 1 : a.left();
        m_total = rnd(70, 120);
        m_win = makeWindow();
        const double x0 = m_W, x1 = m_W - m_side * kWidth * S;
        m_win->setArea(QRectF(std::min(x0, x1), m_G - kHeight * S, kWidth * S, (kHeight + 8) * S));
        m_win->paintFn = [this](QPainter& p) { paint(p); };
        m_win->want(true);
        say(pick({QStringLiteral("Biraz tatil yapsam mı? 🏖️"), QStringLiteral("Deniz beni çağırıyor 🌊"),
                  QStringLiteral("Mola zamanı! 🍹")}),
            2400);
        return true;
    }

    void stop() override
    {
        if (m_st == St::Going || m_st == St::Hopping)
            m_st = St::End;
        else if (m_st == St::Seat || m_st == St::Sitting)
            m_st = St::Rising;
    }
    bool done() const override { return m_st == St::End && m_openK <= 0; }
    std::optional<Mood> mood() const override
    {
        return m_st == St::End ? std::nullopt : std::optional<Mood>(Mood::Happy);
    }

    void step(double dt) override
    {
        m_t += dt;
        Robot& r = robot();
        if (!pet->puppet() && pet->mode() == PetWindow::Mode::Drag && m_st != St::End)
            m_st = St::End;
        m_openK = m_st == St::End ? std::max(0.0, m_openK - dt / .5) : std::min(1.0, m_openK + dt / .6);
        if (m_gullT >= 0) {
            m_gullT += dt;
            if (m_gullT > 7)
                m_gullT = -1;
        }

        switch (m_st) {
        case St::Going:
            if (m_openK >= 1 && pet->walkOnGround(toGlobalX(kStandX))) {
                pet->jump(.9);
                m_st = St::Hopping;
                m_air = false;
            }
            break;
        case St::Hopping:
            if (pet->mode() != PetWindow::Mode::Ground) {
                m_air = true;
            } else if (m_air) {
                // Şezlongun önüne indi: bundan sonrasını sahne çizer
                pet->setPuppet(true);
                m_st = St::Seat;
                m_seatK = 0;
            }
            break;
        case St::Seat:
            m_seatK = std::min(1.0, m_seatK + dt / .7);
            if (m_seatK > .6)
                r.shades = std::min(1.0, r.shades + dt / .5);
            if (m_seatK >= 1 && r.shades >= 1) {
                r.held = Held::Cocktail;
                r.armPose = 1;
                r.armAngle = 55;
                m_st = St::Sitting;
                m_nextSip = rnd(3, 5);
                m_nextLine = rnd(14, 22);
                m_nextWave = 1.5;
                m_nextGull = rnd(10, 20);
                say(pick({QStringLiteral("Ohh, işte bu! 😎"), QStringLiteral("Tatil modu: açık 🏖️"),
                          QStringLiteral("Biraz deniz havası iyi gelir 🌊")}),
                    2600);
            }
            break;
        case St::Sitting: {
            if (m_t > m_total) {
                m_st = St::Rising;
                say(pick({QStringLiteral("Tatil bitti, işe dönelim 💼"), QStringLiteral("Güneş yeter, biraz da gölge 😅"),
                          QStringLiteral("Ne güzel dinlendim! ✨")}),
                    2400);
                break;
            }
            // Yudum: kokteyli ağzına götürür, pipetten çeker
            m_nextSip -= dt;
            if (m_sipT < 0 && m_nextSip <= 0) {
                m_sipT = 0;
                m_slurped = false;
            }
            if (m_sipT >= 0) {
                m_sipT += dt;
                const double up = m_sipT < .45 ? smooth(m_sipT / .45) : m_sipT < 1.35 ? 1 : 1 - smooth((m_sipT - 1.35) / .45);
                r.armAngle = lerp(55, 158, up);
                if (m_sipT > .5 && !m_slurped) {
                    m_slurped = true;
                    sfx(Sound::Fx::Slurp, rnd(.9, 1.1));
                }
                if (m_sipT >= 1.8) {
                    m_sipT = -1;
                    m_nextSip = rnd(5, 10);
                    if (rnd01() < .3)
                        say(pick({QStringLiteral("Ahh 😎"), QStringLiteral("Mmm, ananaslı 🍍"), QStringLiteral("Buz gibi! 🧊")}), 1400);
                }
            } else {
                r.armAngle = 55 + std::sin(m_t * 1.3) * 3;
            }
            m_nextLine -= dt;
            if (m_nextLine <= 0) {
                m_nextLine = rnd(16, 26);
                say(pick({QStringLiteral("Hayat güzel 🏖️"), QStringLiteral("Deniz, kum, kod… 😎"), QStringLiteral("Mesaiden kaçamak 🍹"),
                          QStringLiteral("Dalga sesi en iyi müzik 🌊"), QStringLiteral("Bir şezlong, bir kokteyl… daha ne isterim?"),
                          QStringLiteral("Güneş kremi sürdüm mü ben? 🧴")}),
                    2600);
            }
            m_nextWave -= dt;
            if (m_nextWave <= 0) {
                m_nextWave = rnd(7, 11);
                sfx(Sound::Fx::Waves, rnd(.85, 1.15));
            }
            m_nextGull -= dt;
            if (m_nextGull <= 0 && m_gullT < 0) {
                m_nextGull = rnd(18, 35);
                m_gullT = 0;
                sfx(Sound::Fx::Gull, rnd(.9, 1.1));
            }
            break;
        }
        case St::Rising:
            r.held = Held::None;
            r.armPose = std::max(0.0, r.armPose - dt * 3);
            r.shades = std::max(0.0, r.shades - dt / .4);
            if (r.shades <= 0)
                m_seatK = std::max(0.0, m_seatK - dt / .6);
            if (m_seatK <= 0) {
                pet->setPuppet(false);
                pet->place(QPointF(toGlobalX(kStandX), m_G), QPointF(-m_side * 260, -680));
                m_st = St::End;
            }
            break;
        case St::End:
            if (done())
                m_win->want(false);
            break;
        }
        m_win->update();
    }

private:
    enum class St { Going, Hopping, Seat, Sitting, Rising, End };
    static constexpr double kWidth = 700, kHeight = 470;
    static constexpr double kStandX = 450; // şezlongun önünde ayakta durduğu yer
    static constexpr double kChairX = 320;
    static constexpr double kRecline = 32; // şezlongda geriye yaslanma açısı

    double toGlobalX(double u) const { return m_W - m_side * u * S; }

    void paint(QPainter& p) const
    {
        const double k = smooth(m_openK);
        if (k <= .001)
            return;
        p.save();
        p.translate(m_W, m_G);
        p.scale(-m_side * S, S);
        p.setOpacity(k);
        const double t = m_t;

        // Güneş
        {
            const QPointF c(360, -405);
            p.save();
            p.translate(c);
            p.rotate(t * 12);
            p.setPen(roundPen(QColor(0xFF, 0xC4, 0x2E), 6));
            for (int i = 0; i < 10; ++i) {
                const double a = i * kPi / 5;
                p.drawLine(QPointF(std::cos(a) * 46, std::sin(a) * 46), QPointF(std::cos(a) * 60, std::sin(a) * 60));
            }
            p.restore();
            QRadialGradient sg(c, 40);
            sg.setColorAt(0, QColor(0xFF, 0xF0, 0x8A));
            sg.setColorAt(1, QColor(0xFF, 0xC4, 0x2E));
            fillStroke(p, circle(c, 36), sg, 3);
        }
        // Martı
        if (m_gullT >= 0) {
            const double u = m_gullT / 7, x = lerp(kWidth + 40, -60, u), y = -300 - std::sin(u * kPi) * 40;
            const double flap = std::sin(m_gullT * 9) * 9;
            QPainterPath g;
            g.moveTo(x - 20, y - flap);
            g.quadTo(x - 10, y - 10 - flap * .3, x, y);
            g.quadTo(x + 10, y - 10 - flap * .3, x + 20, y - flap);
            p.strokePath(g, roundPen(kOutline, 3.5));
        }

        // Deniz: dalgalı üst kenar, içeri doğru solar
        {
            QPainterPath sea;
            sea.moveTo(0, -40);
            for (double x = 0; x <= kWidth; x += 8)
                sea.lineTo(x, -172 + 6 * std::sin(x * .03 + t * 1.5) + 4 * std::sin(x * .07 - t * 2.1));
            sea.lineTo(kWidth, -40);
            sea.closeSubpath();
            QLinearGradient sg(0, -175, 0, -40);
            sg.setColorAt(0, QColor(0x2E, 0x9C, 0xDB));
            sg.setColorAt(1, QColor(0x7F, 0xD8, 0xF0));
            p.fillPath(sea, sg);
            // Köpük çizgileri
            p.setPen(roundPen(QColor(255, 255, 255, 190), 3));
            for (int i = 0; i < 3; ++i) {
                QPainterPath foam;
                const double y0 = -150 + i * 36;
                for (double x = 10; x <= kWidth - 120; x += 8) {
                    const double y = y0 + 3 * std::sin(x * .05 + t * (1.2 + i * .4) + i);
                    x == 10 ? foam.moveTo(x, y) : foam.lineTo(x, y);
                }
                p.setOpacity(k * (.5 + .5 * std::sin(t * 1.1 + i * 2)));
                p.drawPath(foam);
            }
            p.setOpacity(k);
        }
        // Kum
        {
            QPainterPath sand;
            sand.moveTo(0, 0);
            sand.lineTo(0, -52);
            for (double x = 0; x <= kWidth; x += 10)
                sand.lineTo(x, -50 + 4 * std::sin(x * .021 + 1) - 2 * std::sin(x * .07));
            sand.lineTo(kWidth, 0);
            sand.closeSubpath();
            p.fillPath(sand, vgrad(-54, 0, QColor(0xF8, 0xE2, 0xA6), QColor(0xE9, 0xC6, 0x7E)));
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0xC9, 0xA0, 0x5C, 150));
            for (int i = 0; i < 40; ++i)
                p.drawEllipse(QPointF(std::fmod(i * 97.3, kWidth), -6 - std::fmod(i * 37.1, 38)), 1.6, 1.6);
        }
        // İç uçta deniz ve kum yavaşça solsun: üzerine saydamlaşan bir silgi gradyanı
        {
            p.save();
            p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
            QLinearGradient er(kWidth - 120, 0, kWidth, 0);
            er.setColorAt(0, QColor(0, 0, 0, 0));
            er.setColorAt(1, QColor(0, 0, 0, 255));
            p.fillRect(QRectF(kWidth - 120, -200, 122, 210), er);
            p.restore();
        }
        // Kumdan kale ve deniz yıldızı
        {
            const QColor c1(0xE2, 0xB8, 0x6A), c2(0xC9, 0x9A, 0x4E);
            fillStroke(p, roundRect(570, -34, 46, 34, 3), vgrad(-34, 0, c1, c2), 2.4);
            for (double x : {566.0, 602.0})
                fillStroke(p, roundRect(x, -52, 18, 52, 3), vgrad(-52, 0, c1, c2), 2.4);
            p.setPen(roundPen(kOutline, 2));
            p.drawLine(QPointF(611, -52), QPointF(611, -76));
            QPainterPath flag;
            flag.moveTo(611, -76);
            flag.lineTo(628 + std::sin(t * 6) * 2, -70);
            flag.lineTo(611, -64);
            fillStroke(p, flag, QColor(0xE8, 0x3E, 0x3E), 1.8);
            QPainterPath star;
            for (int i = 0; i < 10; ++i) {
                const double a = -kPi / 2 + i * kPi / 5, rr = i % 2 ? 4.5 : 10;
                const QPointF q(540 + std::cos(a) * rr, -10 + std::sin(a) * rr);
                i ? star.lineTo(q) : star.moveTo(q);
            }
            star.closeSubpath();
            fillStroke(p, star, QColor(0xFF, 0x8A, 0x5C), 1.8);
        }

        // Şemsiye: duvara yakın; tepeden kenara dilimler, kenarı fistolu
        {
            constexpr double px = 95;
            p.setPen(roundPen(kOutline, 7));
            p.drawLine(QPointF(px, 0), QPointF(px, -290));
            p.setPen(roundPen(QColor(0xF4, 0xF1, 0xEA), 4));
            p.drawLine(QPointF(px, 0), QPointF(px, -290));
            const QPointF apex(px, -350);
            const int n = 6;
            const double rad = 125, rimY = -292;
            for (int i = 0; i < n; ++i) {
                const double x0 = px - rad + i * 2 * rad / n, x1 = x0 + 2 * rad / n;
                const double k0 = std::abs(x0 - px) / rad, k1 = std::abs(x1 - px) / rad;
                const double y0 = rimY + 10 * k0 * k0, y1 = rimY + 10 * k1 * k1;
                QPainterPath seg;
                seg.moveTo(apex);
                seg.quadTo(QPointF(lerp(px, x0, .55), -342 + 18 * k0), QPointF(x0, y0));
                seg.quadTo(QPointF((x0 + x1) / 2, (y0 + y1) / 2 + 16), QPointF(x1, y1));
                seg.quadTo(QPointF(lerp(px, x1, .55), -342 + 18 * k1), apex);
                fillStroke(p, seg, i % 2 ? QColor(0xF4, 0xF1, 0xEA) : QColor(0xE8, 0x4A, 0x4A), 2.6);
            }
            fillStroke(p, circle(apex + QPointF(0, -4), 6), kWood, 2);
        }

        // Yan sehpa ve üstünde (elinde değilse) kokteyl
        {
            p.setPen(roundPen(kOutline, 5));
            p.drawLine(QPointF(515, 0), QPointF(515, -62));
            fillStroke(p, roundRect(483, -70, 64, 10, 5), vgrad(-70, -60, kWood, kWoodLo), 2.4);
            if (pet->robot().held == Held::None && m_st != St::End) {
                p.save();
                p.translate(515, -100);
                paintCocktail(p);
                p.restore();
            }
        }

        // Şezlong (yandan): ahşap ayaklar, çizgili kumaş; sırtı duvara doğru kRecline kadar yatık.
        // Sırt Gardi'nin arkasında kalır; önde yalnızca oturak çıtası ve ön ayak çizilir.
        const double ra = kRecline * kPi / 180;
        const QPointF up(-std::sin(ra), -std::cos(ra)), across(std::cos(ra), -std::sin(ra));
        const QPointF b0(kChairX - 30, -54), b1 = b0 + up * 178;
        auto chair = [&](bool front) {
            const QColor stripeA(0x3B, 0x82, 0xD6), stripeB(0xF4, 0xF1, 0xEA);
            if (!front) {
                p.setPen(roundPen(kWoodLo, 7));
                p.drawLine(QPointF(kChairX - 95, 0), b0 + up * 70); // arka ayak sırtı destekler
                p.drawLine(QPointF(kChairX + 70, 0), b0);
                p.setPen(roundPen(kWood, 7));
                p.drawLine(b0 + across * 16, b1 + across * 16); // sırt çıtası
                QPainterPath cloth;
                cloth.moveTo(kChairX + 82, -62);
                cloth.quadTo(kChairX + 20, -40, b0.x() + across.x() * 14, b0.y() + across.y() * 14);
                cloth.lineTo(b1 + across * 14);
                cloth.lineTo(b1 - across * 14);
                cloth.lineTo(b0 - across * 14 + QPointF(0, 10));
                cloth.quadTo(kChairX + 20, -28, kChairX + 82, -48);
                cloth.closeSubpath();
                p.save();
                p.setClipPath(cloth);
                for (int i = -10; i < 14; ++i) {
                    QPainterPath st;
                    st.addRect(QRectF(kChairX - 200 + i * 22, -260, 11, 280));
                    p.fillPath(QTransform().translate(kChairX, -100).rotate(-kRecline).translate(-kChairX, 100).map(st),
                               i % 2 ? stripeA : stripeB);
                }
                p.restore();
                p.strokePath(cloth, roundPen(kOutline, 2.6));
            } else {
                p.setPen(roundPen(kOutline, 9));
                p.drawLine(QPointF(kChairX + 88, -56), QPointF(kChairX + 28, -52)); // oturak çıtası
                p.setPen(roundPen(kWood, 5.5));
                p.drawLine(QPointF(kChairX + 88, -56), QPointF(kChairX + 28, -52));
                p.setPen(roundPen(kWoodLo, 7));
                p.drawLine(QPointF(kChairX + 70, -54), QPointF(kChairX + 100, 0)); // ön ayak
            }
        };
        chair(false);

        // Gardi: önce şezlongun önünde ayakta, sonra geriye yaslanır
        if (pet->puppet()) {
            const double e = smooth(m_seatK);
            const QPointF feet = QPointF(kStandX, 0) * (1 - e) + QPointF(kChairX + 50, -46) * e;
            p.save();
            p.translate(feet);
            p.rotate(-kRecline * e);
            pet->robot().paint(p, QPointF(0, 0), 1.0);
            p.restore();
        }
        chair(true);
        p.restore();
    }

    static void paintCocktail(QPainter& p)
    {
        // Robot'un elinde çizdiği kokteylin sehpadaki hâli (aynı şekil, daha sade)
        QPainterPath glass;
        glass.moveTo(-15, -4);
        glass.lineTo(15, -4);
        glass.quadTo(13, 24, 3, 28);
        glass.lineTo(3, 40);
        glass.lineTo(10, 44);
        glass.lineTo(-10, 44);
        glass.lineTo(-3, 40);
        glass.lineTo(-3, 28);
        glass.quadTo(-13, 24, -15, -4);
        QPainterPath drink;
        drink.moveTo(-13.5, 4);
        drink.lineTo(13.5, 4);
        drink.quadTo(12, 23, 0, 26);
        drink.quadTo(-12, 23, -13.5, 4);
        p.setPen(roundPen(QColor(0xE8, 0x3E, 0x6C), 3));
        p.drawLine(QPointF(4, 10), QPointF(14, -32));
        p.fillPath(drink, vgrad(4, 26, QColor(0xFF, 0xB3, 0x3B), QColor(0xFF, 0x5E, 0x5E)));
        p.fillPath(glass, QColor(255, 255, 255, 70));
        p.strokePath(glass, roundPen(kOutline, 2.5));
        fillStroke(p, circle(QPointF(-14, -4), 8), QColor(0xFF, 0xE0, 0x4A), 2);
    }

    PropWindow* m_win = nullptr;
    int m_side = 1;
    double m_G = 0, m_W = 0, m_t = 0, m_total = 90, m_openK = 0, m_seatK = 0;
    St m_st = St::Going;
    bool m_air = false, m_slurped = false;
    double m_sipT = -1, m_nextSip = 4, m_nextLine = 15, m_nextWave = 2, m_nextGull = 15, m_gullT = -1;
};

// ---------------------------------------------------------------- süpürgeyle uçuş

// Cadı şapkasını takar, büyülü süpürgesine biner; ışıltılı bir iz bırakarak bütün ekranları dolaşır,
// arada takla atar, sonra yere inip süpürgeyi "puf" diye yok eder. Süpürgeye tıklarsan iner.
// Uçarken Gardi'yi, kendisiyle birlikte hareket eden süpürge penceresi çizer; pencerenin içinde robot
// hep aynı yerde durur (hızlı giden pencere ancak içeriği sabitse titremez).
class Broom final : public Playground::Activity {
public:
    using Activity::Activity;
    Playground::Kind kind() const override { return Playground::Kind::Broom; }

    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->bedState() != PetWindow::Bed::None)
            return false;
        m_p = pet->feet();
        m_home = m_p;
        m_face = 1;
        m_faceK = 1;
        planRoute();
        m_win = makeWindow();
        m_win->paintFn = [this](QPainter& p) { paint(p); };
        placeWindow();
        m_win->want(true);
        sfx(Sound::Fx::Twinkle, 1.1);
        say(pick({QStringLiteral("Süpürgemi getireyim! 🧹"), QStringLiteral("Biraz uçayım mı? 🧙"),
                  QStringLiteral("Abrakadabra! ✨")}),
            2000);
        return true;
    }

    void stop() override
    {
        if (m_st == St::Summon) {
            m_st = St::Dismount; // daha binmedi: süpürge kaybolur
            m_landAt = m_home + QPointF(95 * S, 0);
            m_stT = 0;
        } else if (m_st == St::Mount || m_st == St::Fly) {
            land(m_p.x(), 1.6);
        }
    }
    bool done() const override { return m_st == St::End && m_broomK <= 0 && m_sparks.empty(); }

    void step(double dt) override
    {
        m_t += dt;
        m_stT += dt;
        Robot& r = robot();
        if (!pet->puppet() && pet->mode() == PetWindow::Mode::Drag && m_st == St::Summon) {
            m_st = St::Dismount;
            m_stT = 0;
        }

        switch (m_st) {
        case St::Summon:
            // Süpürge Gardi'nin yanında belirir, şapka kafasına zıplar
            m_broomK = std::min(1.0, m_broomK + dt / .5);
            r.hat = std::min(1.0, r.hat + dt / .5);
            if (m_stT < .3)
                burst(m_p + QPointF(95 * S, -20 * S), 2);
            if (m_stT > 1.1 && pet->mode() == PetWindow::Mode::Ground) {
                pet->setPuppet(true);
                m_p = pet->feet();
                m_st = St::Mount;
                m_stT = 0;
            }
            break;
        case St::Mount:
            // Süpürge altına kayar, Gardi üstüne zıplar, sonra havalanır
            m_mountK = std::min(1.0, m_stT / .5);
            if (m_stT > .5) {
                m_st = St::Fly;
                m_stT = 0;
                m_v = QPointF(m_face * 80, -420);
                sfx(Sound::Fx::Whee);
                feel(Mood::Laugh, 1.2);
                say(pick({QStringLiteral("Vıııın! 🧹"), QStringLiteral("Cadı Gardi havalanıyor! 🧙"), QStringLiteral("Uçuyorum! ✨")}),
                    1800);
            }
            break;
        case St::Fly:
            fly(dt);
            break;
        case St::Land:
            fly(dt);
            if (QLineF(m_p, m_landAt).length() < 5 && std::abs(m_v.y()) < 140) {
                m_p = m_landAt;
                m_st = St::Dismount;
                m_stT = 0;
            }
            break;
        case St::Dismount:
            // Süpürgeden atlar; süpürge ve şapka bir ışıltı patlamasıyla kaybolur
            if (pet->puppet()) {
                pet->setPuppetFeet(m_p);
                pet->setPuppet(false);
                pet->place(m_p - QPointF(0, 30 * S), QPointF(-m_face * 140, -420));
                burst(m_p + QPointF(0, -25 * S), 3);
                sfx(Sound::Fx::Pop);
                say(pick({QStringLiteral("Ne güzel uçuştu! ✨"), QStringLiteral("Pilot Gardi iniş yaptı 🛬"),
                          QStringLiteral("Başım biraz döndü ama değdi 😵‍💫")}),
                    2200);
            }
            m_broomK = std::max(0.0, m_broomK - dt / .35);
            r.hat = std::max(0.0, r.hat - dt / .5);
            if (m_broomK <= 0)
                m_st = St::End;
            break;
        case St::End:
            r.hat = std::max(0.0, r.hat - dt / .5);
            break;
        }

        // Kıvılcımlar dünyada kalır, süzülüp söner
        for (Spark& s : m_sparks) {
            s.life += dt;
            s.p += s.v * dt;
            s.v *= std::exp(-dt * 2);
            s.v.ry() += 60 * dt;
        }
        m_sparks.erase(std::remove_if(m_sparks.begin(), m_sparks.end(), [](const Spark& s) { return s.life >= s.max; }),
                       m_sparks.end());

        if (pet->puppet())
            pet->setPuppetFeet(m_p + QPointF(0, bob()));
        placeWindow();
        m_win->update();
        if (done())
            m_win->want(false);
    }

private:
    enum class St { Summon, Mount, Fly, Land, Dismount, End };
    struct Spark {
        QPointF p, v;
        double life, max, size;
        QColor c;
    };
    // Pencere, ayakların 120 birim üstündeki (gövdenin ortası) bir merkezin çevresinde 720 birimlik kare;
    // takla atarken robot bu merkez çevresinde döner, arkasındaki ışıltılı iz de sığar.
    static constexpr double kHalf = 360, kPivot = 120;

    double bob() const { return m_st == St::Fly ? std::sin(m_t * 3) * 6 * S : 0; }
    QPointF pivot() const { return m_p + QPointF(0, bob() - kPivot * S); }

    void placeWindow()
    {
        const QPointF c = pivot();
        m_win->setArea(QRectF(c.x() - kHalf * S, c.y() - kHalf * S, 2 * kHalf * S, 2 * kHalf * S));
    }

    // Bütün ekranları sırayla dolaşan rota; her ekranda bir iki durak, sonunda kalkılan yere dönüş
    void planRoute()
    {
        QList<QRect> screens;
        for (QScreen* s : QGuiApplication::screens())
            screens.append(s->availableGeometry());
        std::sort(screens.begin(), screens.end(), [](const QRect& a, const QRect& b) { return a.center().x() < b.center().x(); });
        const QScreen* here = QGuiApplication::screenAt(m_p.toPoint() - QPoint(0, 10));
        const QRect home = here ? here->availableGeometry() : screens.first();
        // Önce kalkılan ekrandan uzak uca, oradan geri: her ekrana uğrar
        QList<QRect> order = screens;
        if (home.center().x() > screens.at(screens.size() / 2).center().x())
            std::reverse(order.begin(), order.end());
        QList<QRect> tour = order;
        for (int i = order.size() - 2; i >= 0; --i)
            tour.append(order.at(i));
        auto inside = [&](const QRect& a) {
            const double mx = 140 * S, top = 330 * S, bottom = 80 * S;
            return QPointF(rnd(a.left() + mx, a.right() - mx), rnd(a.top() + top, std::max(a.top() + top + 1, a.bottom() - bottom - a.height() * .25)));
        };
        m_way.clear();
        for (const QRect& a : tour) {
            const int n = rnd01() < .35 ? 2 : 1;
            for (int i = 0; i < n; ++i)
                m_way.push_back(inside(a));
        }
        m_way.push_back(QPointF(m_home.x(), m_home.y() - 260 * S)); // dönüşte iniş yerinin üstü
        m_wi = 0;
        m_nextLine = rnd(6, 10);
        m_nextWhoosh = rnd(2, 4);
        m_lastScreen = here;
    }

    void land(double x, double speedK)
    {
        QScreen* s = QGuiApplication::screenAt(QPoint(int(x), int(m_p.y())));
        if (!s)
            s = QGuiApplication::screenAt(m_home.toPoint() - QPoint(0, 10));
        const QRect a = s ? s->availableGeometry() : QRect(m_home.toPoint(), QSize(1, 1));
        m_landAt = QPointF(clampd(x, a.left() + 80 * S, a.right() - 80 * S), a.bottom() + 1);
        m_landK = speedK;
        m_loopT = -1;
        m_st = St::Land;
        m_stT = 0;
    }

    void burst(QPointF at, int n)
    {
        static const QColor cols[] = {QColor(0xFF, 0xC4, 0x2E), QColor(0xFF, 0x5C, 0xC8), QColor(0x3C, 0xC8, 0xFF), QColor(0xB0, 0x6C, 0xF0)};
        for (int i = 0; i < n * 6; ++i) {
            const double a = rnd(0, 6.283), v = rnd(60, 260);
            m_sparks.push_back({at, QPointF(std::cos(a) * v, std::sin(a) * v), 0, rnd(.4, .8), rnd(4.5, 8) * S / .62,
                                cols[int(rnd01() * 4) % 4]});
        }
    }

    void fly(double dt)
    {
        Robot& r = robot();
        const bool landing = m_st == St::Land;
        if (m_loopT >= 0) {
            // Takla: hız vektörü bir tam tur döner, Gardi de onunla birlikte
            m_loopT += dt;
            const double w = 2 * kPi / 1.3, sp = std::hypot(m_v.x(), m_v.y());
            const double th = m_loopTh0 - m_face * w * m_loopT;
            m_v = QPointF(std::cos(th), std::sin(th)) * sp;
            if (m_loopT >= 1.3) {
                m_loopT = -1;
                m_v = QPointF(std::cos(m_loopTh0), std::sin(m_loopTh0)) * sp;
            }
        } else {
            const QPointF target = landing ? m_landAt : m_way[m_wi];
            const QPointF d = target - m_p;
            const double dist = std::hypot(d.x(), d.y());
            // Hedefe yaklaşınca yavaşlar; inerken daha yavaş ve dikkatli
            const double cruise = landing ? 380 * m_landK : 520;
            const double speed = std::min(cruise, dist * (landing ? 2.2 : 3));
            const QPointF want = dist > .5 ? d / dist * speed : QPointF();
            m_v += (want - m_v) * (1 - std::exp(-dt * (landing ? 3.5 : 1.9)));
            if (!landing && dist < 90 * S) {
                if (++m_wi >= m_way.size()) {
                    land(m_home.x(), 1);
                } else if (rnd01() < .3 && std::hypot(m_v.x(), m_v.y()) > 200) {
                    m_loopT = 0;
                    m_loopTh0 = std::atan2(m_v.y(), m_v.x());
                    sfx(Sound::Fx::Whee, 1.1);
                    feel(Mood::Laugh, 1.4);
                    if (rnd01() < .5)
                        say(pick({QStringLiteral("Takla! 🌀"), QStringLiteral("Wiiii! 🎢"), QStringLiteral("Bak, elsiz! 😎")}), 1300);
                }
            }
        }
        m_p += m_v * dt;

        // Yön: sağa mı sola mı gidiyor (takla sırasında dönmez); dönüş yumuşak, robot ince görünür
        if (m_loopT < 0 && std::abs(m_v.x()) > 40)
            m_face = m_v.x() > 0 ? 1 : -1;
        m_faceK += (m_face - m_faceK) * (1 - std::exp(-dt * 8));
        r.antennaKick(-m_face * std::min(1.0, std::abs(m_v.x()) / 500) * dt * 12);
        r.armPose = 1;
        r.armAngle = 28; // süpürgenin sapını tutar

        // Arada konuşur, rüzgâr sesi gelir, başka ekrana geçince haber verir
        if (!landing) {
            m_nextWhoosh -= dt;
            if (m_nextWhoosh <= 0) {
                m_nextWhoosh = rnd(3, 6);
                sfx(Sound::Fx::Whoosh, rnd(.85, 1.2));
            }
            m_nextLine -= dt;
            const QScreen* sc = QGuiApplication::screenAt(m_p.toPoint());
            if (sc && sc != m_lastScreen) {
                m_lastScreen = sc;
                if (m_nextLine < 4) {
                    m_nextLine = rnd(6, 10);
                    say(pick({QStringLiteral("Öbür ekrana geçiyorum! 🖥️"), QStringLiteral("Burası da benim! 🧹"),
                              QStringLiteral("Yeni ekran, yeni maceralar ✨")}),
                        1800);
                }
            } else if (m_nextLine <= 0) {
                m_nextLine = rnd(7, 12);
                say(pick({QStringLiteral("Aşağısı ne kadar küçük! 👀"), QStringLiteral("Cadı Gardi göreve! 🧙"), QStringLiteral("Wiii! ✨"),
                          QStringLiteral("Süpürge şarjı: %100 🔋"), QStringLiteral("Pencerelerin üstünden uçuyorum!")}),
                    2000);
            }
        }

        // Süpürgenin arkasından ışıltılı iz
        m_sparkT -= dt;
        if (m_sparkT <= 0) {
            m_sparkT = .02;
            static const QColor cols[] = {QColor(0xFF, 0xC4, 0x2E), QColor(0xFF, 0x5C, 0xC8), QColor(0x3C, 0xC8, 0xFF), QColor(0xB0, 0x6C, 0xF0)};
            const QPointF tail = broomPoint(QPointF(-210, rnd(-48, 8)));
            m_sparks.push_back({tail, QPointF(rnd(-40, 40), rnd(-40, 40)), 0, rnd(.5, .8), rnd(4.5, 8) * S / .62,
                                cols[int(rnd01() * 4) % 4]});
        }
    }

    double angle() const
    {
        // Çizim açısı: yönüne göre yansıtılmış çerçevede, hız vektörünün eğimi (takla sırasında tam tur)
        if (m_st != St::Fly && m_st != St::Land)
            return 0;
        const double a = std::atan2(m_v.y(), m_face * m_v.x()) * 180 / kPi;
        return m_loopT >= 0 ? a : clampd(a, -28, 28);
    }

    // Süpürge çerçevesindeki bir noktanın dünyadaki yeri (iz için)
    QPointF broomPoint(QPointF local) const
    {
        QTransform t;
        t.translate(pivot().x(), pivot().y());
        t.scale(S, S);
        t.rotate(angle());
        t.scale(m_faceK, 1);
        t.translate(0, kPivot);
        return t.map(local);
    }

    void paintBroom(QPainter& p, bool front) const
    {
        const QColor straw(0xF2, 0xC1, 0x4E), strawLo(0xC9, 0x8E, 0x2A);
        if (!front) {
            // Süpürge çalısı: arkada yelpaze gibi
            QPainterPath br;
            br.moveTo(-112, -34);
            br.quadTo(-170, -62, -210, -50);
            br.lineTo(-222, -22);
            br.quadTo(-212, 10, -194, 14);
            br.quadTo(-162, -2, -112, -12);
            br.closeSubpath();
            fillStroke(p, br, vgrad(-60, 14, straw, strawLo), 2.6);
            p.setPen(roundPen(QColor(0x9C, 0x6A, 0x1E, 150), 1.6));
            for (int i = 0; i < 6; ++i) {
                const double y = -40 + i * 9;
                p.drawLine(QPointF(-120, -23 + (y + 23) * .3), QPointF(-205, y));
            }
            fillStroke(p, roundRect(-120, -38, 16, 30, 5), QColor(0xD6, 0x3A, 0x5A), 2.4); // bağ
            return;
        }
        // Sap: robotun önünden geçer
        p.setPen(roundPen(kOutline, 11));
        p.drawLine(QPointF(-106, -22), QPointF(150, -30));
        p.setPen(roundPen(QColor(0x9A, 0x62, 0x34), 7.5));
        p.drawLine(QPointF(-106, -22), QPointF(150, -30));
        p.setPen(roundPen(QColor(0xC4, 0x88, 0x55), 2.5));
        p.drawLine(QPointF(-100, -24.5), QPointF(146, -32.5));
        fillStroke(p, circle(QPointF(152, -30), 7), QColor(0x9A, 0x62, 0x34), 2.4);
    }

    void paint(QPainter& p) const
    {
        // Kıvılcımlar (dünya koordinatlarında)
        p.setPen(Qt::NoPen);
        for (const Spark& s : m_sparks) {
            const double k = s.life / s.max;
            QColor c = s.c;
            c.setAlphaF(float(1 - k));
            p.setBrush(c);
            const double r = s.size * (1 - k * .5);
            QPainterPath st;
            for (int i = 0; i < 8; ++i) {
                const double a = i * kPi / 4 + s.life * 4, rr = i % 2 ? r * .45 : r;
                const QPointF q = s.p + QPointF(std::cos(a) * rr, std::sin(a) * rr);
                i ? st.lineTo(q) : st.moveTo(q);
            }
            st.closeSubpath();
            QColor glow = c;
            glow.setAlphaF(float((1 - k) * .25));
            p.setBrush(glow);
            p.drawEllipse(s.p, r * 1.6, r * 1.6);
            p.setBrush(c);
            p.drawPath(st);
            p.strokePath(st, QPen(QColor(255, 255, 255, int(200 * (1 - k))), 1));
            p.setPen(Qt::NoPen);
        }
        if (m_broomK <= .001)
            return;

        if (!pet->puppet()) {
            // Yerde, Gardi'nin yanında duran süpürge (binmeden önce / indikten sonra)
            const QPointF at = m_st == St::Summon ? m_home + QPointF(95 * S, 0) : m_landAt;
            p.save();
            p.translate(at);
            p.scale(S * easeOutBack(m_broomK), S * easeOutBack(m_broomK));
            p.translate(0, 8);
            p.rotate(m_st == St::Summon ? -8 : 0);
            paintBroom(p, false);
            paintBroom(p, true);
            p.restore();
            return;
        }

        p.save();
        p.translate(pivot());
        p.scale(S, S);
        p.rotate(angle());
        p.scale(m_faceK, 1);
        p.translate(0, kPivot);
        // Binerken süpürge yandan altına kayar, robot üstüne zıplar
        const double mk = m_st == St::Mount ? smooth(m_mountK) : 1;
        const double hop = m_st == St::Mount ? -std::sin(kPi * mk) * 40 : 0;
        p.save();
        p.translate((1 - mk) * 95, (1 - mk) * 22);
        paintBroom(p, false);
        p.restore();
        pet->robot().paint(p, QPointF(0, hop), 1.0);
        p.save();
        p.translate((1 - mk) * 95, (1 - mk) * 22);
        paintBroom(p, true);
        p.restore();
        p.restore();
    }

    PropWindow* m_win = nullptr;
    St m_st = St::Summon;
    QPointF m_p, m_v, m_home, m_landAt;
    std::vector<QPointF> m_way;
    size_t m_wi = 0;
    const QScreen* m_lastScreen = nullptr;
    double m_t = 0, m_stT = 0, m_face = 1, m_faceK = 1, m_mountK = 0, m_broomK = 0, m_landK = 1;
    double m_loopT = -1, m_loopTh0 = 0, m_sparkT = 0, m_nextLine = 8, m_nextWhoosh = 3;
    std::vector<Spark> m_sparks;
};

} // namespace

// ---------------------------------------------------------------- Playground

Playground::Playground(PetWindow* pet, QObject* parent)
    : QObject(parent), m_pet(pet)
{
}

Playground::~Playground() = default;

Playground::Kind Playground::kind() const
{
    return m_act ? m_act->kind() : Kind::None;
}

bool Playground::start(Kind k)
{
    if (m_act)
        return false;
    switch (k) {
    case Kind::Football: m_act = std::make_unique<Football>(this); break;
    case Kind::Flowers: m_act = std::make_unique<Flowers>(this); break;
    case Kind::Beach: m_act = std::make_unique<Beach>(this); break;
    case Kind::Broom: m_act = std::make_unique<Broom>(this); break;
    default: return false;
    }
    if (!m_act->begin()) {
        m_act.reset();
        return false;
    }
    m_pet->raise(); // Gardi sahnenin önünde
    return true;
}

void Playground::stop()
{
    if (m_act)
        m_act->stop();
}

void Playground::step(double dt)
{
    if (!m_act)
        return;
    m_act->step(dt);
    if (m_act->done()) {
        const Kind k = m_act->kind();
        m_act.reset();
        emit finished(k);
    }
}

void Playground::setShown(bool on)
{
    m_shown = on;
    if (m_act)
        m_act->setShown(on);
}

std::optional<Mood> Playground::mood() const
{
    return m_act ? m_act->mood() : std::nullopt;
}

QList<QWidget*> Playground::windows() const
{
    return m_act ? m_act->windows() : QList<QWidget*>{};
}

QString Playground::label(Kind k)
{
    switch (k) {
    case Kind::Football: return QStringLiteral("Futbol ⚽");
    case Kind::Flowers: return QStringLiteral("Çiçek topla 🌼");
    case Kind::Beach: return QStringLiteral("Deniz keyfi 🏖️");
    case Kind::Broom: return QStringLiteral("Süpürgeyle uç 🧹");
    default: return {};
    }
}
