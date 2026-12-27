#include "Dance.h"
#include "PlayCore.h"

#include <QRadialGradient>
#include <iterator>
#include <utility>

// Gardi'nin müzikli dansı: olduğu yerde, sekiz vuruşta bir değişen figürler. Duruş yalnızca vuruş sayısından
// hesaplanır; tempo kayınca figür de onunla kayar.

using namespace PlayKit;

namespace {

struct Pose {
    double lean = 0, x = 0, y = 0;  // derece; robot birimi, y yukarı
    double squash = 0, air = 0;     // çökme; iki kolu birden kalkar
    double arm = 0, angle = 60;     // tek kol
    int side = 1;
    double kick = 0;
    int kickSide = 1;
    double ear = 0;                 // elleri kulaklığında
    double step = 0;                // ayakları vuruşta sırayla kalkar
};

Pose mixed(const Pose& a, const Pose& b, double k)
{
    Pose q;
    const auto m = [k](double u, double v) { return u + (v - u) * k; };
    q.lean = m(a.lean, b.lean);
    q.x = m(a.x, b.x);
    q.y = m(a.y, b.y);
    q.squash = m(a.squash, b.squash);
    q.air = m(a.air, b.air);
    q.ear = m(a.ear, b.ear);
    q.step = m(a.step, b.step);
    // Kol ve ayağın tarafı aradan geçemez: önce biri iner, sonra öbürü kalkar
    const Pose& c = k < .5 ? a : b;
    const double fade = std::abs(2 * k - 1);
    q.arm = c.arm * fade;
    q.angle = c.angle;
    q.side = c.side;
    q.kick = c.kick * fade;
    q.kickSide = c.kickSide;
    return q;
}

enum class Move { Sway, Ears, Hop, Kick, Point, Slide, Count };

// b: figürün başından beri vuruş; tam sayılar vuruşun üstü
Pose posed(Move move, double b)
{
    const int i = int(std::floor(b));
    const double u = b - i, c = i % 2 ? 1 : -1;
    const double hit = std::pow(.5 + .5 * std::cos(2 * kPi * b), 2); // vuruşta 1
    const double v = c * (2 * smooth(u / .55) - 1);                  // bir yandan öbürüne geçip bekler
    Pose q;
    switch (move) {
    case Move::Sway: // iki yana sallanır, gittiği yandaki kolu kalkar
        q.lean = 9 * v;
        q.x = 13 * v;
        q.squash = .06 * hit;
        q.side = v > 0 ? 1 : -1;
        q.arm = std::abs(v);
        q.angle = 96;
        q.step = .7;
        break;
    case Move::Ears: // kulaklığını tutup başını sallar
        q.ear = 1;
        q.squash = .085 * hit;
        q.lean = 5 * std::sin(b * kPi / 2);
        break;
    case Move::Hop: // her vuruşta yere basar
        q.y = 27 * std::abs(std::sin(kPi * b));
        q.air = .95;
        q.lean = 5 * v;
        q.squash = .10 * hit - .03;
        break;
    case Move::Kick: { // bir ayak, karşı kol
        const double up = std::sin(kPi * u);
        q.kickSide = int(c);
        q.kick = up;
        q.side = -int(c);
        q.arm = smooth(u / .3) * (1 - smooth((u - .7) / .3));
        q.angle = 120;
        q.lean = -8 * c * up;
        q.y = 5 * up;
        q.squash = .05 * hit;
        break;
    }
    case Move::Point: { // disko: bir yukarı, bir aşağı; dört vuruşta bir kol değişir
        const double g = std::fmod(b, 4) / 4, k = smooth(u / .4), up = i % 2 ? 1 - k : k;
        q.side = (i / 4) % 2 ? -1 : 1;
        q.arm = smooth(g / .07) * (1 - smooth((g - .93) / .07));
        q.angle = 18 + 138 * up;
        q.lean = q.side * (7 - 15 * up) * q.arm;
        q.x = -q.side * 8 * up * q.arm;
        q.squash = .07 * hit;
        break;
    }
    case Move::Slide: // küçük adımlarla bir yana, sonra öbür yana
        q.x = 44 * std::sin(b * kPi / 4);
        q.lean = 7 * std::cos(b * kPi / 4);
        q.air = .45;
        q.step = 1;
        q.squash = .04 * hit;
        break;
    case Move::Count:
        break;
    }
    return q;
}

class RobotDance final : public Playground::Activity {
public:
    RobotDance(Playground* pg, DanceCue cue)
        : Activity(pg), m_cue(std::move(cue))
    {
    }

    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->bedState() != PetWindow::Bed::None || !m_cue.rhythm)
            return false;
        m_area = pet->screenArea();
        m_G = m_area.bottom() + 1;
        m_x = clampd(fx(), m_area.left() + 130 * S, m_area.right() - 130 * S);
        m_win = makeWindow();
        m_win->paintFn = [this](QPainter& p) { paint(p); };
        if (!m_cue.line.isEmpty())
            say(m_cue.line, 3000);
        return true;
    }
    void stop() override { m_cut = true; }
    bool done() const override { return m_st == St::Off; }

    void step(double dt) override
    {
        m_t += dt;
        switch (m_st) {
        case St::Go:
            if (pet->mode() == PetWindow::Mode::Drag || m_t > 15 || m_cut || m_cue.rhythm->over) {
                m_st = St::Off;
                return;
            }
            if (!pet->walkOnGround(m_x))
                return;
            pet->setPuppet(true);
            m_from = std::ceil(m_cue.rhythm->beat.count(Audio::clock()));
            m_st = St::Play;
            m_t = 0;
            next();
            place();
            m_win->want(true);
            break;
        case St::Play:
            play();
            break;
        case St::Out: // eski duruşuna döner
            show(mixed(m_last, Pose{}, smooth(m_t / .35)), 0);
            if (m_t > .36) {
                pet->setPuppetFeet({m_x, m_G});
                pet->setPuppet(false);
                pet->place({m_x, m_G}, {0, 0});
                m_win->want(false);
                m_st = St::Off;
                return;
            }
            break;
        case St::Off:
            return;
        }
        place();
        m_win->update();
    }

private:
    enum class St { Go, Play, Out, Off };
    static constexpr int kPhrase = 8;

    void next() // aynısı üst üste gelmez; ilk figür sakindir
    {
        m_prev = m_now;
        static constexpr Move calm[] = {Move::Sway, Move::Ears, Move::Slide};
        const int n = m_cue.calm ? int(std::size(calm)) : int(Move::Count);
        do
            m_now = m_cue.calm ? calm[int(rnd01() * n) % n] : Move(int(rnd01() * n) % n);
        while (m_now == m_prev);
        if (m_prev == Move::Count)
            m_now = Move::Sway;
    }
    void play()
    {
        const double b = m_cue.rhythm->beat.count(Audio::clock()) - m_from;
        const bool cut = m_cut || m_cue.rhythm->over;
        if (b < 0) { // ilk vuruşu bekler
            show(posed(Move::Ears, b + kPhrase), smooth(m_t / .3));
            if (cut)
                leave();
            return;
        }
        if (m_final < 0 && !cut && m_t > m_cue.sec && b >= m_phrase + kPhrase - .1)
            m_final = std::floor(b + .5);
        if (m_final >= 0 && b >= m_final) { // final: çöker, sıçrar, kolları havada iner
            const double u = b - m_final, up = clampd((u - .5) / 1.5, 0, 1);
            Pose q;
            q.squash = .16 * smooth(u / .4) * (1 - smooth((u - .4) / .2)) + .12 * smooth((u - 1.95) / .1) * (1 - smooth((u - 2.1) / .5));
            q.y = (m_cue.calm ? 14 : 52) * std::sin(kPi * up);
            q.air = smooth((u - .4) / .3);
            show(mixed(m_last, q, smooth(u / .3)), 1);
            if (u > 3.2 || cut) {
                feel(Mood::Happy, 2);
                leave();
            }
            return;
        }
        if (cut) {
            leave();
            return;
        }
        if (b >= m_phrase + kPhrase) {
            m_phrase += kPhrase;
            if (b >= m_phrase + kPhrase)
                m_phrase = std::floor(b); // uzun bir duraklama oldu
            next();
        }
        const double in = b - m_phrase, k = m_prev == Move::Count ? 1 : smooth(in / .8);
        Pose q = posed(m_now, in);
        if (k < 1)
            q = mixed(posed(m_prev, in + kPhrase), q, k);
        show(q, 1);
    }
    void leave()
    {
        m_st = St::Out;
        m_t = 0;
        m_last = m_shown;
    }

    void show(const Pose& q, double k)
    {
        Robot& r = robot();
        const double b = m_cue.rhythm->beat.count(Audio::clock());
        m_shown = m_st == St::Out ? q : mixed(Pose{}, q, k);
        if (m_final < 0 && m_st != St::Out)
            m_last = m_shown;
        const Pose& s = m_shown;
        pet->setLean(s.lean);
        r.stretch = s.squash;
        r.air = clampd(s.air, 0, 1);
        r.heldSide = s.side;
        r.armPose = s.arm;
        r.armAngle = s.angle;
        r.kick = s.kick;
        r.kickSide = s.kickSide;
        r.earCup = s.ear;
        r.walking = s.step;
        r.walkPh = kPi * b;
        m_dx = s.x * S;
        m_dy = s.y * S;
    }
    void place()
    {
        if (!pet->puppet())
            return;
        pet->setPuppetFeet({m_x + m_dx, m_G - m_dy});
        m_win->setArea(QRectF(m_x - 190 * S, m_G - 380 * S, 380 * S, 396 * S));
    }
    void paint(QPainter& p) const
    {
        if (!pet->puppet())
            return;
        const double k = 1 - .45 * clampd(m_dy / (60 * S), 0, 1), rx = pet->robot().character().shadow() * S * (.4 + .6 * k), ry = 10 * S * k;
        p.save();
        p.translate(m_x + m_dx, m_G);
        p.scale(1, ry / rx);
        QRadialGradient sh(QPointF(0, 0), rx);
        sh.setColorAt(0, QColor(15, 25, 35, int(105 * k)));
        sh.setColorAt(.6, QColor(15, 25, 35, int(50 * k)));
        sh.setColorAt(1, QColor(15, 25, 35, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(sh);
        p.drawEllipse(QPointF(0, 0), rx, rx);
        p.restore();
        pet->robot().paint(p, {m_x + m_dx, m_G - m_dy}, S);
    }

    DanceCue m_cue;
    PropWindow* m_win = nullptr;
    QRect m_area;
    St m_st = St::Go;
    Move m_now = Move::Count, m_prev = Move::Count;
    Pose m_shown, m_last;
    bool m_cut = false;
    double m_G = 0, m_x = 0, m_dx = 0, m_dy = 0, m_t = 0;
    double m_from = 0, m_phrase = 0, m_final = -1;
};

} // namespace

std::unique_ptr<Playground::Activity> makeMusicDance(Playground* pg, const DanceCue& cue)
{
    if (pg->pet()->robot().character().animal())
        return makeWeaselDance(pg, cue);
    return std::make_unique<RobotDance>(pg, cue);
}
