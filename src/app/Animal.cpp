#include "Animal.h"
#include "PaintKit.h"
#include "Sculpt.h"
#include "Util.h"

#include <QImage>
#include <algorithm>
#include <cmath>

using namespace Kit;

namespace {

using Points = AnimalShape::Points;

double soft(double v)
{
    v = clampd(v, 0, 1);
    return v * v * (3 - 2 * v);
}
double mixd(double a, double b, double k) { return a + (b - a) * k; }
QPointF mixp(QPointF a, QPointF b, double k) { return a + (b - a) * k; }
void slide(double& v, double to, double step) { v += clampd(to - v, -step, step); }
void ease(double& v, double to, double k) { v += (to - v) * k; }

QPointF turnAbout(QPointF p, QPointF c, double deg)
{
    const double a = deg * kPi / 180, x = p.x() - c.x(), y = p.y() - c.y();
    return {c.x() + x * std::cos(a) - y * std::sin(a), c.y() + x * std::sin(a) + y * std::cos(a)};
}

QPainterPath closed(const Points& pts)
{
    QPainterPath path;
    path.moveTo(pts.front());
    for (size_t i = 1; i < pts.size(); ++i)
        path.lineTo(pts[i]);
    path.closeSubpath();
    return path;
}

} // namespace

// Bir karenin duruşu: noktaların nereye gideceği
struct Animal::Pose {
    double low = 0, back = 0;            // başın duruşu, arkaya bakış
    double pitch = 0;                    // gövdenin eğimi, derece; artı önü kaldırır
    QPointF front, rear;                 // omuzların ve sağrının kayması
    double tail = 0, wag = 0;            // kuyruğun kalkıklığı ve o anki sallanışı, derece
    QPointF headMove;                    // başın gövdeye göre kayması
    double nod = 0;                      // başın eğimi, derece; artı aşağı
    QPointF foot[4];                     // ayakların kayması
    double footTurn[4] = {0, 0, 0, 0};
    const AnimalShape* s = nullptr;
    double bend = 0, stand = 0, fluff = 0, wave = 0, t = 0;
    double curled = 0;                   // uykuda kıvrılmış
    double hunger = 0, bloat = 0;        // karnı içeri göçer, şişer
    // Gövdeyi bir çember boyunca kıvırır; ayaklar içeri toplanır
    QPointF curl(QPointF p, double* turn = nullptr) const
    {
        if (std::abs(bend) < .004) { if (turn) *turn = 0; return p; }
        const double k = bend / 41.0, y0 = -72, tuck = std::min(1.0, std::abs(bend) * 1.1);
        double y = p.y();
        if (y > y0 && bend > 0) y = mixd(y, y0 + (y - y0) * .46, tuck);
        const double th = clampd((p.x() - 4) * k, -3.05, 3.05), R = 1 / k + (y0 - y);
        if (turn) *turn = th * 180 / kPi;
        return {4 + R * std::sin(th), y0 + 1 / k - R * std::cos(th)};
    }

    QPointF at0(QPointF p) const
    {
        p = turnAbout(p, s->tail, tail + wag * .6);
        return p + rear;
    }
    // Gövdedeki bir noktanın yeni yeri
    QPointF at(QPointF p) const
    {
        const double x0 = p.x(), y0 = p.y();
        if (bloat > .01 || hunger > .01) { // yalnızca karnı ve biraz sırtı
            const double w = soft(1.25 - std::abs(x0 - 12) / 78), under = soft((y0 + 96) / 46);
            p.ry() += w * (bloat * (27 * under - 9 * (1 - under)) - hunger * 13 * under);
        }
        if (fluff > .01 && x0 > s->tail.x()) { // kuyruk fırça gibi kabarır
            const QPointF u(.56, -.83), v = p - s->tail - QPointF(0, 4);
            const double along = v.x() * u.x() + v.y() * u.y(), side = v.x() * -u.y() + v.y() * u.x();
            const double w = 1 + fluff * 1.1 * soft(along / 34) * soft((92 - along) / 40);
            p = s->tail + QPointF(0, 4) + u * along + QPointF(-u.y(), u.x()) * side * w;
        }
        // Kuyruk dibinden sallanır
        if (const double w = soft((x0 - s->tail.x() + 6) / 42); w > 0)
            p = turnAbout(p, s->tail, (tail + wag * soft((x0 - s->tail.x()) / 60)) * w);
        const double f = soft((s->rump.x() - 6 - x0) / 95); // öne doğru artar
        p = turnAbout(p, s->rump, pitch * f);
        p += mixp(rear, front, f);
        // Boyun başı izler
        const QPointF d = s->up.at - s->neck, n = QPointF(x0, y0) - s->neck;
        const double l = std::hypot(d.x(), d.y());
        p += headMove * soft((n.x() * d.x() + n.y() * d.y()) / l / 58);
        p.rx() += wave * 5 * std::sin(t * 46 + p.y() * .05);
        return {p.x(), stand > .01 ? p.y() : std::min(p.y(), -1.0)}; // yerin altına geçmez
    }
    Points map(const Points& a) const
    {
        Points o(a.size());
        for (size_t i = 0; i < a.size(); ++i)
            o[i] = curl(at(a[i]));
        return o;
    }
    Points map(const Points& a, const Points& b, double k) const
    {
        Points o(a.size());
        for (size_t i = 0; i < a.size(); ++i)
            o[i] = curl(at(mixp(a[i], b[i], k)));
        return o;
    }
    // Bacağın üstü gövdeyi, altı ayağı izler; arası bükülür
    QPointF leg(int i, QPointF p) const
    {
        const AnimalShape::Leg& l = s->legs[i];
        const QPointF shift(l.shift * (1 - soft(back * 2 - .5)), 0), hip = l.hip, ankle(hip.x(), -14);
        const double w = std::pow(soft((p.y() - hip.y() + 8) / (ankle.y() - 6 - hip.y())), 1.25);
        const QPointF top = p + shift + at(hip + shift) - hip - shift;
        const QPointF low = turnAbout(p, ankle, footTurn[i]) + shift + foot[i];
        QPointF q = mixp(top, low, w);
        if (i < 2 && stand > .01) { // ayakta ön patiler göğsünün önünde sarkar
            const QPointF h = at(hip + shift), v = p - hip;
            const double fold = std::max(0.0, v.y() - 26);
            const QPointF hang = h + turnAbout(QPointF(v.x() * .9 - fold * .35, v.y() * .80), {0, 0}, pitch * .28 + (i ? 10 : -4) + 8 * std::sin(t * 3 + i * 2));
            q = mixp(q, hang, stand);
        }
        return curl(q);
    }
    Points leg(int i, const Points& a) const
    {
        Points o(a.size());
        for (size_t k = 0; k < a.size(); ++k)
            o[k] = leg(i, a[k]);
        return o;
    }
    bool looksBack() const { return back >= .5; }
    // Kafanın koordinatlarından (burun +x) sola bakan bedenin koordinatlarına
    QTransform head() const
    {
        const AnimalShape::Head &a = s->up, &b = s->low, &c = s->back;
        const double k = std::min(1.0, back * 2);
        QPointF pos = mixp(a.at, b.at, low);
        double tilt = mixd(a.pitch, b.pitch, low), size = mixd(a.size, b.size, low), side = -1;
        pos = looksBack() ? c.at : mixp(pos, (pos + c.at) / 2 + QPointF(0, -4), k);
        if (looksBack()) {
            tilt = c.pitch;
            size = c.size;
        }
        side = looksBack() ? std::max(.12, back * 2 - 1) : -std::max(.12, 1 - back * 2);
        pos = at(pos); // boynun ucunda
        double turn = 0;
        pos = curl(pos, &turn);
        if (curled > 0) { // çenesi yerde, patisinin üstünde
            pos = mixp(pos, {-55, -37}, curled);
            tilt = mixd(tilt + nod - pitch * .55, 9, curled) - nod + pitch * .55;
        }
        QTransform t;
        t.translate(pos.x(), pos.y());
        t.rotate(turn);
        t.scale(side * size, size);
        t.rotate(tilt + nod - pitch * .55);
        return t;
    }
};

// ---------------------------------------------------------------- hareketler

bool Animal::plays(Playground::Kind k) const
{
    using K = Playground::Kind;
    return k == K::Hatch || k == K::Burrow || k == K::Roll || k == K::Dance || k == K::Sled || k == K::Angel || k == K::Slide || k == K::BigBall;
}

QList<Playground::Kind> Animal::games(bool snowing) const
{
    using K = Playground::Kind;
    return snowing ? QList<K>{K::Burrow, K::Roll, K::Roll, K::Dance, K::Slide, K::Slide, K::BigBall, K::BigBall, K::Sled, K::Angel}
                   : QList<K>{K::Burrow, K::Roll, K::Dance};
}

void Animal::live(Robot& r, double dt) const
{
    Beast& b = r.beast;
    const Look v = r.look();
    const bool romping = b.bend > .01 || b.flat > .01 || b.dance > .01;
    const bool still = !romping && r.heading == 0 && r.walking < .05 && r.air < .15 && !r.climbing && !r.digging && r.grab < .1;
    b.idleT = still ? b.idleT + dt : 0;

    // Yürüdüğü yöne döner. Arkasındaki bir şeye önce başını çevirip bakar, sürerse bütün gövdesiyle döner.
    double back = 0;
    if (r.climbing) {
        b.turnTo = r.grabSide;
    } else if (r.heading != 0) {
        b.turnTo = r.heading;
        b.behindT = 0;
    } else if (still && !r.lying && v.gaze.x() * b.turnTo < -.35) {
        b.behindT += dt;
        const bool canPeek = b.sit < .1 && b.rest < .1 && b.stand < .05; // ayaktayken bütün gövdesiyle döner
        back = canPeek && b.behindT > .3 ? 1 : 0;
        if (b.behindT > (canPeek ? 3.2 : b.stand > .05 ? .35 : 1.2)) {
            b.turnTo = -b.turnTo;
            b.behindT = 0;
            back = 0;
        }
    } else {
        b.behindT = 0;
    }
    if (b.back < .02 || back > 0)
        slide(b.turn, b.turnTo, dt * 11);
    slide(b.back, back, dt * 5);

    const Mood m = r.mood();
    const bool sleepy = m == Mood::Asleep || m == Mood::Sleepy, down = m == Mood::Sad || m == Mood::Bored || sleepy;
    const double rest = r.lying || (still && m == Mood::Asleep) ? 1 : 0;
    // Boş durdukça oturur, arada kalkıp gerinir
    const bool longIdle = b.idleT > 5 && std::fmod(b.idleT - 5, 24) < 18 && b.back < .02 && back == 0;
    const double sit = r.sitting || (still && !r.lying && rest == 0 && b.standT <= 0 && (longIdle || r.desk > .3 || r.held != Held::None || m == Mood::Sleepy)) ? 1 : 0;
    ease(b.curl, r.lying && b.rest > .7 ? 1 : 0, 1 - std::exp(-dt * 3.2)); // yatağında önce uzanır, sonra kıvrılır
    ease(b.rest, rest, 1 - std::exp(-dt * 6));
    ease(b.sit, sit * (1 - rest), 1 - std::exp(-dt * 7));
    ease(b.low, r.heading != 0 || down || r.digging ? 1 : 0, 1 - std::exp(-dt * 6));
    ease(b.gallop, r.heading != 0 && r.run > 1.7 ? 1 : 0, 1 - std::exp(-dt * 6));
    ease(b.dig, r.digging ? 1 : 0, 1 - std::exp(-dt * 9));
    b.kickBack = b.dig * .9; // kazdığını arkasına savurur
    // Silkelenir; ayağa dikilip etrafı kollar. Yürümeye başlayınca hemen dört ayağının üstüne iner.
    b.shakeT = std::max(0.0, b.shakeT - dt);
    b.standT = still ? std::max(0.0, b.standT - dt) : 0;
    ease(b.wave, b.shakeT > 0 ? 1 : 0, 1 - std::exp(-dt * 10));
    ease(b.stand, b.standT > 0 ? 1 : 0, 1 - std::exp(-dt * (still ? 7 : 16)));
    b.fluff = std::max(b.dance, .5 * b.wave);
    ease(b.climb, r.climbing ? 1 : 0, 1 - std::exp(-dt * 11));
    const double joy = m == Mood::Happy || m == Mood::Love || m == Mood::Laugh || r.pet > .3 ? 1 : 0;
    ease(b.wag, joy, 1 - std::exp(-dt * 4));
    b.wagPh += dt * (2.1 + 12 * b.wag);
}

Animal::Pose Animal::pose(const Robot& r, const Look& v) const
{
    const Beast& b = r.beast;
    const FaceParams& f = v.f;
    Pose q;
    q.s = &shape();
    q.low = b.low;
    q.back = b.back;
    q.t = v.t;
    q.bend = b.bend;
    q.curled = soft(b.curl);
    q.stand = b.stand;
    q.fluff = b.fluff;
    q.wave = b.wave;
    q.bloat = r.cond.bloat * (1 - q.curled) * (1 + .03 * std::sin(v.t * 3));
    q.hunger = r.cond.hunger * (1 - q.curled);
    const double breath = std::sin(v.t * f.breath) * f.bob;
    q.front = {0, -breath * .9};
    q.headMove = {0, -breath * .5};
    q.wag = std::sin(b.wagPh) * (3.5 + 9 * b.wag) + v.antenna * 16;
    q.tail = -6 * b.wag + 10 * (b.low - r.walking) * (1 - b.dig);
    q.nod = v.gaze.y() * 11 + f.tilt * .5;
    q.headMove += QPointF(-std::max(0.0, std::abs(v.gaze.x()) - .3) * 4, v.gaze.y() * 4);

    // Yürüyüş: ayak yerdeyken geriye kayar, havadayken öne gelir. Koşarken önler ve arkalar birlikte.
    const double ph = r.walkPh / (2 * kPi), w = r.walking;
    static const double kWalk[4] = {0, .5, .75, .25}, kRun[4] = {0, .12, .5, .62};
    for (int i = 0; i < 4; ++i) {
        double u = ph + mixd(kWalk[i], kRun[i], b.gallop);
        u -= std::floor(u);
        const double reach = (i < 2 ? 1 : .85) * mixd(20, 28, b.gallop);
        const double x = u < .6 ? mixd(-reach, reach, u / .6) : mixd(reach, -reach, soft((u - .6) / .4));
        const double lift = u < .6 ? 0 : std::sin(kPi * (u - .6) / .4);
        q.foot[i] = QPointF(x, -lift * mixd(10, 17, b.gallop)) * w;
        q.footTurn[i] = -lift * 16 * w;
    }
    const double bob = std::sin(ph * 4 * kPi) * 1.6 * w * (1 - b.gallop);
    q.front.ry() += bob;
    q.rear.ry() -= bob;
    q.pitch += std::sin(ph * 2 * kPi) * 6 * w * b.gallop;
    q.headMove.ry() += std::cos(ph * 4 * kPi) * 1.8 * w;

    // Havada: ön ayaklar ileri, arkalar geri
    const double a = clampd(r.air, 0, 1);
    q.foot[0] += QPointF(-24, -20) * a;
    q.foot[1] += QPointF(-15, -14) * a;
    q.foot[2] += QPointF(18, -16) * a;
    q.foot[3] += QPointF(26, -20) * a;
    for (int i = 0; i < 4; ++i)
        q.footTurn[i] += (i < 2 ? 14 : -26) * a;
    q.pitch += 5 * a;
    q.tail -= 14 * a;

    // Oturma: sağrı yere iner, ön ayaklar dik kalır
    const double sit = b.sit;
    q.pitch += 21 * sit;
    q.rear += QPointF(-4, 30) * sit;
    q.front += QPointF(-4, 30) * sit;
    q.foot[0] += QPointF(12, 0) * sit;
    q.foot[1] += QPointF(9, 0) * sit;
    q.foot[2] += QPointF(-22, 0) * sit;
    q.foot[3] += QPointF(-24, 0) * sit;
    q.tail += 40 * sit;
    q.nod += 4 * sit;

    // Yatma: karnı yerde, çenesi patilerinin üstünde
    const double rest = b.rest;
    q.rear += QPointF(0, 40) * rest;
    q.front += QPointF(0, 40) * rest;
    q.foot[0] += QPointF(-26, 0) * rest;
    q.foot[1] += QPointF(-44, 0) * rest;
    q.foot[2] += QPointF(-20, 0) * rest;
    q.foot[3] += QPointF(-22, 0) * rest;
    q.headMove += QPointF(6, 46) * rest;
    q.nod += 2 * rest;
    q.tail += 40 * rest;

    // Kazma: burnu yerde, ön patileri sırayla savurur
    const double dig = b.dig;
    if (dig > .01) {
        q.front += QPointF(-4, 20) * dig;
        q.rear += QPointF(0, -4) * dig;
        q.headMove += QPointF(5, 40) * dig;
        q.nod += 26 * dig;
        q.tail -= 22 * dig;
        for (int i = 0; i < 2; ++i) {
            const double s = std::sin(v.t * 21 + i * kPi);
            q.foot[i] += QPointF(-20 + 20 * s, -11 * std::max(0.0, std::cos(v.t * 21 + i * kPi))) * dig;
        }
    }

    // Parmak ucunda: topukları kalkık, bacakları dik, başı önde; adımını yüksek ve dikkatli atar
    if (const double k = r.cond.tiptoe * (1 - sit) * (1 - rest); k > .01) {
        q.rear += QPointF(0, -8) * k;
        q.front += QPointF(0, -7) * k;
        for (int i = 0; i < 4; ++i) {
            q.foot[i].ry() = q.foot[i].y() * (1 + .7 * k) - 5 * k;
            q.footTurn[i] -= 16 * k;
        }
        q.headMove += QPointF(-5, 7 + 1.5 * std::sin(v.t * 1.6)) * k;
        q.tail += 14 * k;
    }
    // Davulun başında: bir patisi davulda, öbürü yerde tempo tutar
    if (r.drum > .01) {
        q.foot[0] += QPointF(-18, -20 - 11 * r.tapping(-1)) * r.drum;
        q.foot[1] += QPointF(-4, -8 * r.tapping(1)) * r.drum;
        q.footTurn[1] += 9 * r.tapping(1) * r.drum;
    }

    // Elinde bir şey varken ya da dizüstünün başında ön patisi kalkar
    if (r.held != Held::None && sit > .01)
        q.foot[1] += QPointF(-30, -40 + std::sin(v.t * 2) * 1.5) * sit;
    if (r.desk > .01) {
        const double burst = std::sin(v.t * .9) + std::sin(v.t * 2.3) * .6 > -.35 ? 1 : 0;
        q.foot[0] += QPointF(-24, -4 - 5 * burst * std::max(0.0, std::sin(v.t * 17))) * r.desk;
        q.foot[1] += QPointF(-22, -4 - 5 * burst * std::max(0.0, std::sin(v.t * 14 + 2))) * r.desk;
        q.nod += 10 * r.deskGaze;
    }
    if (r.grab > .01 && b.climb < .5) { // imleci ağzıyla çekiştirir
        q.nod += std::sin(v.t * 21) * 9 * r.grab;
        q.headMove += QPointF(std::sin(v.t * 21) * 3, 0) * r.grab;
    }
    if (b.stand > .01) { // arka ayaklarının üstünde
        q.pitch += 58 * b.stand;
        q.rear += QPointF(-26, 4) * b.stand;
        q.front += QPointF(-26, 4) * b.stand;
        q.foot[2] += QPointF(-34, 0) * b.stand;
        q.foot[3] += QPointF(-26, 0) * b.stand;
        q.tail += 46 * b.stand;
        q.nod += 26 * b.stand;
    }
    if (b.flat > .01) { // karnının üstünde, dört ayak iki yana uzanmış kayar
        q.rear += QPointF(0, 40) * b.flat;
        q.front += QPointF(0, 38) * b.flat;
        q.foot[0] += QPointF(-56, -6) * b.flat;
        q.foot[1] += QPointF(-74, -2) * b.flat;
        q.foot[2] += QPointF(46, -4) * b.flat;
        q.foot[3] += QPointF(62, -1) * b.flat;
        for (int i = 0; i < 4; ++i)
            q.footTurn[i] += (i < 2 ? 6 : -58) * b.flat;
        q.headMove += QPointF(-4, 22) * b.flat;
        q.tail += (34 + 10 * std::sin(v.t * 9)) * b.flat;
        q.nod += -8 * b.flat;
    }
    if (b.kickBack > .01) { // kazdığını arka ayaklarıyla geriye savurur
        const double s = std::sin(v.t * 17);
        q.foot[2] += QPointF(24 * std::max(0.0, s), -15 * std::max(0.0, s)) * b.kickBack;
        q.foot[3] += QPointF(24 * std::max(0.0, -s), -15 * std::max(0.0, -s)) * b.kickBack;
        q.rear += QPointF(0, -5) * b.kickBack;
    }
    if (b.dance > .01) { // sansar dansı: kambur, dört ayak birden
        q.front += QPointF(12, 0) * b.dance;
        q.rear += QPointF(-12, 0) * b.dance;
        for (int i = 0; i < 4; ++i)
            q.foot[i] += QPointF(i < 2 ? 16 : -16, 0) * b.dance;
        q.tail -= 52 * b.dance;
        q.nod += 12 * b.dance;
    }
    q.nod += std::sin(v.t * 4.2) * 14 * f.wobble + std::sin(v.t * 3.1) * 7 * r.pet;
    return q;
}

// Sola bakan bedenin koordinatlarından ayak ortasına göre gerçek yerine
static QTransform placed(const Robot& r)
{
    const Beast& b = r.beast;
    QTransform t;
    if (b.climb > .001) { // ayakları pencerenin kenarında, burnu yukarıda
        t.translate(r.grabSide * 60 * b.climb, -100 * b.climb);
        t.rotate(-r.grabSide * 80 * b.climb);
    }
    t.rotate(r.lean * (b.climb > .5 ? .8 : r.air > .5 ? .6 : .15));
    const double k = std::abs(b.turn) < .16 ? (b.turn < 0 ? -.16 : .16) : b.turn;
    t.scale(-k, 1);
    if (b.spin != 0) { // yuvarlanırken merkezi çevresinde döner
        QTransform s;
        s.translate(4, -31);
        s.rotate(-b.spin);
        s.translate(-4, 31);
        return s * t;
    }
    return t;
}

// Kıvrılıp uyuyan hayvanın yandan görünüşü: kubbe gibi bir sırt. Gövdenin her noktası, kubbenin aynı yöndeki
// kenarına kayar; böylece yatan duruştan buna akarak geçer.
namespace {
const QPointF kNest(8, -26);
const QPolygonF& nestDome()
{
    static const QPolygonF poly = [] {
        QPainterPath d;
        d.moveTo(-58, 0);
        d.cubicTo(-74, -6, -78, -34, -60, -54);
        d.cubicTo(-40, -78, -8, -90, 24, -87);
        d.cubicTo(64, -83, 94, -54, 95, -26);
        d.cubicTo(96, -10, 90, 0, 78, 0);
        d.closeSubpath();
        return d.toFillPolygon(QTransform::fromScale(4, 4)) * QTransform::fromScale(.25, .25);
    }();
    return poly;
}
QPointF ontoNest(QPointF p)
{
    const QPointF v = p - kNest;
    const QPolygonF& d = nestDome();
    double best = 1e9;
    for (qsizetype i = 0; i + 1 < d.size(); ++i) { // kNest'ten v yönüne çıkan ışının kubbeyi kestiği yer
        const QPointF a = d[i] - kNest, e = d[i + 1] - d[i];
        const double det = v.x() * e.y() - v.y() * e.x();
        if (std::abs(det) < 1e-9)
            continue;
        const double t = (a.x() * e.y() - a.y() * e.x()) / det, u = (a.x() * v.y() - a.y() * v.x()) / det;
        if (t > 0 && u >= 0 && u <= 1)
            best = std::min(best, t);
    }
    return best < 1e9 ? kNest + v * best : p;
}
QPainterPath nestTail(double grow, double inset) // sağrısından öne dolanır
{
    const QPointF a(86, -22), b(56, -7), c(4, -13), d(-34, -17);
    QPolygonF up, down;
    for (int i = 0; i <= 24; ++i) {
        const double u = i / 24.0 * grow, v = 1 - u;
        const QPointF at = a * (v * v * v) + b * (3 * v * v * u) + c * (3 * v * u * u) + d * (u * u * u);
        const QPointF t = (b - a) * (v * v) + (c - b) * (2 * v * u) + (d - c) * (u * u);
        const double l = std::max(1e-6, std::hypot(t.x(), t.y()));
        const double w = std::max(0.0, (6 + 8.5 * soft(u * 3.4)) * std::pow(1 - i / 24.0, .55) - inset);
        const QPointF n = QPointF(-t.y(), t.x()) / l * w;
        up << at + n;
        down << at - n;
    }
    QPainterPath p;
    p.addPolygon(up);
    for (qsizetype i = down.size(); i-- > 0;)
        p.lineTo(down[i]);
    p.closeSubpath();
    return p;
}
} // namespace

QPointF Animal::headPoint(const Robot& r) const
{
    const Pose q = pose(r, r.look());
    return (q.head() * placed(r)).map(QPointF(10, 0));
}

QPointF Animal::grip(const Robot& r) const
{
    const Pose q = pose(r, r.look());
    return (q.head() * placed(r)).map(shape().snout);
}

QPointF Animal::hand(const Robot& r) const
{
    const Pose q = pose(r, r.look());
    const AnimalShape::Leg& l = shape().legs[1];
    const QPointF c = q.leg(1, QPointF(l.hip.x() - 14, -9));
    return {-c.x(), c.y()};
}

QRectF Animal::hitBox(const Robot& r) const
{
    if (r.beast.climb > .5)
        return {-80, -300, 160, 340};
    const double top = mixd(mixd(mixd(-186, -170, r.beast.low), -100, r.beast.rest), -262, r.beast.stand);
    return {-168, top, 336, 4 - top};
}

QRectF Animal::headBox(const Robot& r) const
{
    const QPointF c = headPoint(r);
    return {c.x() - 46, c.y() - 40, 92, 78};
}

QRectF Animal::iconBox(bool santaHat) const
{
    return santaHat ? QRectF(-176, -222, 118, 118) : QRectF(-176, -204, 112, 112);
}

// ---------------------------------------------------------------- çizim

void Animal::paintHeadAt(QPainter& p, const Robot& r, const Look& v, const Pose& q) const
{
    const AnimalShape& s = shape();
    const FaceParams& f = v.f;
    p.save();
    p.setTransform(q.head(), true);
    const double open = clampd(f.mouthOpen, 0, 1);
    const RGB dark{double(s.dark.red()), double(s.dark.green()), double(s.dark.blue())};
    const QLinearGradient fur = vgrad(-30, 34, s.dark.lighter(112), s.darkLo.lighter(118));

    p.fillPath(closed(s.head), fur);
    p.fillPath(closed(s.stripe), vgrad(-30, 14, s.light, s.lightLo));
    const double sad = clampd(-f.mouthCurve, 0, 1), glad = clampd(f.mouthCurve, 0, 1);
    if (open > .06) { // alt çenesi ağzının köşesinden açılır
        const QPointF corner = s.mouth + QPointF(-5.5, -1.5) * open, upper = s.sneer[2];
        Points jaw = s.jaw;
        for (QPointF& c : jaw)
            c = turnAbout(c, corner, 27 * open);
        QPainterPath in;
        in.moveTo(corner);
        in.lineTo(upper);
        in.lineTo(jaw[0]);
        in.closeSubpath();
        p.fillPath(closed(jaw), vgrad(16, 44, s.dark, s.darkLo));
        p.fillPath(in, QColor(0xA8, 0x24, 0x3C));
        p.save();
        p.setClipPath(in);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xFF, 0x86, 0x96));
        p.drawEllipse(mixp(corner, jaw[0], .66), 6.5, 3); // dili
        p.setBrush(s.light);
        QPainterPath tooth; // köpek dişi
        tooth.moveTo(upper + QPointF(-1, -1.5));
        tooth.lineTo(upper + QPointF(-3.2, 4));
        tooth.lineTo(upper + QPointF(-5.4, -2.5));
        p.drawPath(tooth);
        p.restore();
    } else if (sad > .3) { // köşesi aşağı inmiş ince bir çizgi
        QPainterPath lip;
        lip.moveTo(s.mouth + QPointF(-1, 5 * sad));
        lip.quadTo(s.mouth + QPointF(5, 1), s.sneer[2] + QPointF(-1, 1));
        p.strokePath(lip, roundPen(s.light, 1.7));
    } else { // logodaki sırıtış; keyfi arttıkça köşesi yukarı kalkar
        Points lip = s.sneer;
        lip[0] += QPointF(-2.5, -2.5) * glad;
        p.fillPath(closed(lip), s.light);
    }

    if (f.blush > .01) {
        p.save();
        p.translate(s.cheek);
        p.scale(1, .62);
        QRadialGradient g(QPointF(0, 0), 10);
        g.setColorAt(0, kBlush.toColor(.75 * f.blush));
        g.setColorAt(1, kBlush.toColor(0));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(QPointF(0, 0), 10, 10);
        p.restore();
    }

    // Göz: sakinken düz beyaz. Duygu rengi ve bildirim ışığı onu boyar.
    const double pulse = .55 + .45 * std::sin(v.t * 7), on = v.ledOn;
    const RGB white{255, 253, 247}, calm{95, 243, 231};
    const double away = std::min(1.0, (std::abs(f.eyeCol.r - calm.r) + std::abs(f.eyeCol.g - calm.g) + std::abs(f.eyeCol.b - calm.b)) / 150);
    RGB col = mix(mix(white, f.eyeCol, .75 * away), v.led, .75 * on * pulse);
    col = mix(col, dark, f.dim * .5);
    const QPointF eye = s.eye + QPointF(v.gaze.x() * (q.looksBack() ? 1 : -1) * -1.2, v.gaze.y() * 1.4);
    if (on > .02)
        radialGlow(p, eye, 25, v.led, .75 * on * pulse);
    if (v.eyeR == EyeShape::Rect) {
        const EyeParams& e = f.R;
        const double hw = 4.9 * f.eyeW / 24 * e.s, hh = std::max(.7, 6.8 * f.eyeH / 34 * e.s * e.sy * (1 - v.blink * .92));
        const double top = -hh - 1 + e.lidT * (2 * hh + 1), d = e.slant * hh * .7, bot = hh + 1 - e.lidB * (2 * hh + 1);
        QPainterPath lids;
        lids.moveTo(-hw - 1, top - d);
        lids.lineTo(hw + 1, top + d); // burun tarafı
        lids.lineTo(hw + 1, bot);
        lids.quadTo(0, bot - e.curve * hh * 2, -hw - 1, bot);
        lids.closeSubpath();
        QPainterPath ball;
        ball.addEllipse(QPointF(0, 0), hw, hh);
        p.save();
        p.translate(eye);
        p.fillPath(ball.intersected(lids), col.toColor());
        p.restore();
    } else { // kalp, sarmal, > biçimleri Gardi'deki gibi
        FaceParams g = f;
        g.eyeCol = col;
        const Look w{g, v.t, v.gaze, v.blink, v.eyeL, v.eyeR, v.antenna, v.led, v.ledOn, v.santa, v.shades, v.wear, v.cond, v.particles};
        p.save();
        p.translate(eye);
        p.scale(.56, .56);
        paintEye(p, w, 0, 0, f.R, 1, v.eyeR);
        p.restore();
    }
    for (const Particle& t : v.particles) {
        if (t.type != Emit::Tear)
            continue;
        const double k = t.life / t.max;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(125, 192, 255, int(230 * (1 - k))));
        p.drawEllipse(eye + QPointF(-1, 8 + t.life * 16), 2, 3);
    }
    if (v.shades > .01) {
        const QPointF c = eye + QPointF(0, (1 - v.shades) * -26);
        p.setOpacity(std::min(1.0, v.shades * 1.5));
        p.setPen(roundPen(QColor(0x11, 0x11, 0x16), 2.4));
        p.drawLine(c + QPointF(-34, -5), c);
        p.fillPath(roundRect(c.x() - 9, c.y() - 7, 19, 14, 5), QColor(0x0B, 0x0C, 0x12));
        p.setOpacity(1);
    }
    if (v.wear.glasses > .01)
        paintGlasses(p, v, eye);
    if (v.cond.hunger > .05) { // dili yana sarkar, ucundan salyası damlar
        const double a = clampd(v.cond.hunger * 1.4, 0, 1), l = 10 + 1.5 * std::sin(v.t * 2.4), drip = std::fmod(v.t * .3, 1.0);
        const QPointF o = s.mouth + QPointF(6.5, 3.5);
        QPainterPath tongue;
        tongue.moveTo(o + QPointF(-3.6, 0));
        tongue.lineTo(o + QPointF(3.6, 1));
        tongue.cubicTo(o + QPointF(4.6, l), o + QPointF(2, l + 2.6), o + QPointF(-.6, l + 2.4));
        tongue.cubicTo(o + QPointF(-4, l + 2), o + QPointF(-4.4, l * .6), o + QPointF(-3.6, 0));
        p.fillPath(tongue, vgrad(o.y(), o.y() + l + 2, QColor(0xD8, 0x4A, 0x68, int(255 * a)), QColor(0xFF, 0x8C, 0x9E, int(255 * a))));
        p.setPen(roundPen(QColor(150, 30, 60, int(140 * a)), .9));
        p.drawLine(o + QPointF(0, 1.5), o + QPointF(-.3, l - 1));
        paintDrop(p, o + QPointF(-.4, l + 4 + 26 * drip * drip), 1.7, a * (1 - drip));
    }
    if (v.cond.sweat > .01) { // alnından ve ensesinden süzülür
        static const struct { QPointF at, by; double size, phase; } drops[] = {{{33, -9}, {7, 12}, 3.5, 0}, {{8, -3}, {2, 22}, 3, .45}, {{17, 14}, {-1, 13}, 2.5, .75}};
        for (const auto& d : drops) {
            const double u = std::fmod(v.t * .42 + d.phase, 1.0), slide = std::pow(std::max(0.0, u - .2) / .8, 1.8);
            paintDrop(p, d.at + d.by * slide, d.size * std::min(1.0, u * 4), v.cond.sweat * std::min(1.0, (1 - u) * 5));
        }
    }
    if (v.wear.phones > .01) {
        const double k = clampd(v.wear.phones, 0, 1);
        p.save();
        p.setOpacity(std::min(1.0, k * 2));
        p.translate(s.ear + QPointF(0, -14 * (1 - k)));
        p.scale(-.92, .92);
        Sculpt::sculptLater(p, Sculpt::Part::PhonesSide);
        p.restore();
    }
    // Top olup yuvarlanırken başlığı altında ezilmesin: o sırada görünmez
    const double rolled = 1 - soft((q.bend - .3) / .4);
    if (const double k = std::max({v.wear.nightcap, v.wear.party, v.wear.cap}) * rolled; k > .01) {
        p.save();
        p.setOpacity(p.opacity() * rolled);
        p.setClipPath(closed(s.head), Qt::IntersectClip); // başlığın gölgesi
        p.translate(s.crown);
        p.rotate(17);
        p.scale(1, .42);
        QRadialGradient g(QPointF(0, 0), 32);
        g.setColorAt(0, QColor(6, 10, 26, int(190 * k)));
        g.setColorAt(.6, QColor(6, 10, 26, int(120 * k)));
        g.setColorAt(1, QColor(6, 10, 26, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(QPointF(0, 0), 32, 32);
        p.restore();
        p.save();
        p.translate(s.crown);
        p.rotate(17);
        p.setOpacity(p.opacity() * rolled);
        paintHats(p, v, true);
        p.restore();
    }
    if (v.santa > .01 && r.hat < .01) {
        p.translate(s.crown);
        p.rotate(12);
        p.scale(-.52, .52);
        p.translate(3, 113);
        paintSanta(p, v);
    }
    p.restore();
}

// Yandan: gözünün önündeki cam, kulağına giden sap ve burnunun öbür yanındaki camın kenarı
void Animal::paintGlasses(QPainter& p, const Look& v, QPointF eye) const
{
    const double k = clampd(v.wear.glasses, 0, 1);
    const int kind = v.wear.glassKind;
    const QColor hi = kind == 1 ? QColor(0xFF, 0x6A, 0x74) : QColor(0xFF, 0xE8, 0x9A), mid = kind == 1 ? QColor(0xD8, 0x26, 0x3C) : QColor(0xE9, 0xB4, 0x2E),
                 lo = kind == 1 ? QColor(0x8E, 0x12, 0x26) : QColor(0x9A, 0x6A, 0x10);
    const QPointF c = eye + QPointF(.5, .5 - (1 - k) * 22), ear = shape().ear + QPointF(3, -(1 - k) * 22);
    const double w = kind == 1 ? 2.9 : 2.1;
    p.save();
    p.setOpacity(p.opacity() * std::min(1.0, k * 1.6));
    QPainterPath ring, other;
    if (kind == 1) {
        ring = roundRect(c.x() - 9.5, c.y() - 8.5, 19, 17, 5);
        other.moveTo(c + QPointF(9, -5));
        other.quadTo(c + QPointF(15, -8), c + QPointF(17, 1));
    } else {
        ring.addEllipse(c, 9.4, 9.8);
        other.moveTo(c + QPointF(9, -3));
        other.quadTo(c + QPointF(14, -8), c + QPointF(16.5, 1));
    }
    QLinearGradient metal(c + QPointF(-7, -10), c + QPointF(7, 10));
    metal.setColorAt(0, hi);
    metal.setColorAt(.45, mid);
    metal.setColorAt(1, lo);
    QPainterPath frame = ring;
    if (kind != 2) { // sapı ve burnunun öbür yanı
        frame.addPath(other);
        frame.moveTo(c + QPointF(-9.2, -2));
        frame.quadTo((c + ear) / 2 + QPointF(0, -4), ear);
    } else { // tek camın zinciri ensesine sarkar
        frame.moveTo(c + QPointF(-8, 5));
        frame.cubicTo(c + QPointF(-14, 17), c + QPointF(-22, 18), ear + QPointF(0, 6));
    }
    p.fillPath(ring, QColor(200, 230, 255, 46));
    p.strokePath(frame, roundPen(QColor(9, 14, 30, 200), w + 1.5));
    p.strokePath(frame, QPen(QBrush(metal), w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setPen(roundPen(QColor(255, 255, 255, 120), 1.5));
    p.drawLine(c + QPointF(-5, 2.5), c + QPointF(1, -6.5));
    p.restore();
}

void Animal::paintFigure(QPainter& p, const Robot& r, const Look& v) const
{
    const AnimalShape& s = shape();
    const Pose q = pose(r, v);
    const QTransform where = placed(r);
    if (r.drum > .01) { // burnunun önünde iki küçük davul, patileri üstünde
        const double k = clampd(r.drum, 0, 1), u = k - 1, pop = .68 * (1 + 2.70158 * u * u * u + 1.70158 * u * u);
        p.save();
        p.translate((r.beast.turn < 0 ? -1 : 1) * 120, 0);
        p.scale(pop, pop);
        p.setOpacity(std::min(1.0, k * 2));
        Sculpt::sculptLater(p, Sculpt::Part::Bongo);
        p.restore();
    }

    // Beden önce ayrı bir resme, doğrudan ekran pikselleriyle çizilir: ışık ve gölge parçalara değil, bütün
    // silüete vurur
    const QTransform dev = p.deviceTransform();
    const double res = clampd(std::hypot(dev.m11(), dev.m12()), .1, 8);
    const bool hatted = std::max({v.santa, v.wear.nightcap, v.wear.party, v.wear.cap, v.wear.phones}) > .01;
    QRectF area(-188, hatted ? -262 : -216, 376, 0);
    area.setBottom(70);
    if (r.beast.climb > .001 || r.air > .01 || r.beast.spin != 0 || r.beast.stand > .01 || r.beast.bend > .01)
        area = box().adjusted(-6, -10, 6, 10);
    const QRect px = dev.mapRect(area).toAlignedRect();
    const QSize size = px.size().expandedTo({1, 1});
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    {
        QPainter g(&img);
        g.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        g.setTransform(where * dev * QTransform::fromTranslate(-px.x(), -px.y()));
        const QBrush fur = vgrad(-170, 0, s.dark, s.darkLo);
        const double nest = q.curled;
        for (int i : {0, 2, 3, 1}) {
            if (nest > .5 && i != 1) // altına toplanır; yalnızca çenesinin altındaki pati görünür
                continue;
            g.save();
            if (nest > 0 && i == 1) {
                g.translate(QPointF(28, 0) * nest);
            } else if (nest > 0) {
                g.translate(kNest * nest * 2);
                g.scale(1 - nest * 2, 1 - nest * 2);
            }
            g.fillPath(closed(q.leg(i, s.legs[i].outline)), fur);
            for (const Points& c : s.legs[i].claws)
                g.fillPath(closed(q.leg(i, c)), s.claw);
            g.restore();
        }
        if (q.bend > .4) { // top olunca karnı ve patileri ortada toplanır
            const double rad = 41 / q.bend;
            g.setPen(Qt::NoPen);
            g.setBrush(s.darkLo);
            g.setOpacity(soft((q.bend - .4) / .4));
            g.drawEllipse(QPointF(4, -72 + rad), rad * .98, rad * .98);
            g.setOpacity(1);
        }
        const QBrush coat = vgrad(-180, -85, s.light, s.lightLo);
        const auto shade = [&] { // başın gövdeye düşen gölgesi
            g.save();
            g.setCompositionMode(QPainter::CompositionMode_SourceAtop);
            g.setTransform(q.head() * QTransform::fromTranslate(0, 5), true);
            const QPainterPath head = closed(s.head);
            for (double w : {13.0, 10.0, 7.0, 4.0})
                g.strokePath(head, roundPen(QColor(8, 14, 34, 17), w));
            g.restore();
        };
        if (nest > .001) {
            Points body = q.map(s.bodyUp, s.bodyLow, q.low), mantle = q.map(s.mantleUp, s.mantleLow, q.low);
            const double rise = 1 + .022 * std::sin(v.t * 1.5) * nest; // soluğu
            const auto fold = [&](QPointF c, QPointF to) {
                c = mixp(c, to, nest);
                return QPointF(c.x(), c.y() * rise);
            };
            for (QPointF& c : mantle)
                c = fold(c, ontoNest(c));
            for (QPointF& c : body)
                c = fold(c, ontoNest(c));
            const QPainterPath back = closed(body);
            g.fillPath(back, fur);
            g.setOpacity(1 - soft((nest - .35) / .4));
            g.fillPath(closed(mantle), coat);
            g.setOpacity(soft((nest - .25) / .4));
            QPainterPath top; // sırtını örten beyaz: alt kenarı ensesinden kuyruğuna uzanan bir yay
            top.moveTo(-90, -120);
            top.lineTo(-90, -40);
            top.cubicTo(-56, -36, -34, -44, -8, -50);
            top.cubicTo(30, -58, 66, -46, 84, -16);
            top.lineTo(130, -10);
            top.lineTo(130, -120);
            top.closeSubpath();
            g.fillPath(back.intersected(top), coat);
            g.setOpacity(1);
            shade();
            const double grow = soft((nest - .3) / .7);
            if (grow > .02) {
                g.save();
                g.setCompositionMode(QPainter::CompositionMode_SourceAtop); // kuyruğun gövdeye gölgesi
                g.setClipRect(QRectF(-90, -60, 146, 70));
                g.translate(-1, -4);
                for (double w : {12.0, 8.0, 4.0})
                    g.strokePath(nestTail(grow, 0), roundPen(QColor(8, 14, 34, 26), w));
                g.restore();
                g.fillPath(nestTail(grow, 0), fur);
                g.save();
                g.translate(1, -4);
                g.fillPath(nestTail(grow * .97, 6.2), coat);
                g.restore();
            }
            g.setPen(QPen(coat, 19 * (1 - nest) + 15 * nest, Qt::SolidLine, Qt::RoundCap));
            g.drawLine(q.head().map(QPointF(-6, -19)), mixp(q.curl(q.at(mixp(s.up.at, s.low.at, q.low) + QPointF(14, -20))), {-46, -56}, nest));
            g.setPen(Qt::NoPen);
        } else if (q.looksBack()) {
            g.fillPath(closed(q.map(s.backBody)), fur);
            g.fillPath(closed(q.map(s.backBand)), coat);
            g.fillPath(closed(q.map(s.backMantle)), coat);
            shade();
        } else {
            g.fillPath(closed(q.map(s.bodyUp, s.bodyLow, q.low)), fur);
            shade();
            g.fillPath(closed(q.map(s.mantleUp, s.mantleLow, q.low)), coat);
            // Baş eğilince ensesinde boşluk kalmasın
            const QPointF nape = q.curl(q.at(mixp(s.up.at, s.low.at, q.low) + QPointF(14, -20)));
            g.setPen(QPen(coat, 19, Qt::SolidLine, Qt::RoundCap));
            g.drawLine(q.head().map(QPointF(-6, -19)), nape);
        }
        paintHeadAt(g, r, v, q);
    }
    // Yukarı soldan gelen ışık ve karşısındaki gölge: silüetin yumuşatılmış hâli kaydırılıp çıkarılınca geriye
    // kenarları kalır. Yumuşak olduğu için yarı boyda hesaplanır.
    {
        const QSize half(size.width() / 2 + 1, size.height() / 2 + 1);
        const QImage blur = img.scaled(std::max(1, size.width() / 7), std::max(1, size.height() / 7), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const auto rim = [&](const QColor& c, double dx, double dy) {
            QImage l(half, QImage::Format_ARGB32_Premultiplied);
            l.fill(c);
            QPainter g(&l);
            g.setRenderHint(QPainter::SmoothPixmapTransform);
            g.setCompositionMode(QPainter::CompositionMode_DestinationOut);
            g.drawImage(QRectF(QPointF(dx, dy) * res / 2, QSizeF(half)), blur);
            return l;
        };
        QImage light = rim(QColor(178, 205, 255, 78), 3.2, 4.2);
        {
            QPainter g(&light);
            g.drawImage(0, 0, rim(QColor(6, 11, 28, 110), -2.6, -3.6));
        }
        QPainter g(&img);
        g.setRenderHint(QPainter::SmoothPixmapTransform);
        g.setCompositionMode(QPainter::CompositionMode_SourceAtop);
        g.drawImage(QRectF(QPointF(0, 0), QSizeF(size)), light);
    }
    p.save();
    p.resetTransform();
    p.setTransform(p.deviceTransform().inverted());
    p.drawImage(px.topLeft(), img);
    p.restore();

    if (r.desk > .01) { // burnunun önünde küçük bir dizüstü, yandan
        const double k = clampd(r.desk, 0, 1);
        p.save();
        p.scale(r.beast.turn < 0 ? 1 : -1, 1);
        p.translate(-150, 0);
        p.scale(k, k);
        radialGlow(p, QPointF(8, -34), 36, RGB{95, 243, 231}, .3 + .06 * std::sin(v.t * 5));
        p.setPen(roundPen(kOutline, 8));
        p.drawLine(QPointF(-12, -6), QPointF(-26, -44));
        p.drawLine(QPointF(-12, -5), QPointF(34, -5));
        p.setPen(roundPen(QColor(0xA9, 0xB6, 0xC6), 4.5));
        p.drawLine(QPointF(-12, -6), QPointF(-26, -44));
        p.drawLine(QPointF(-12, -5), QPointF(34, -5));
        p.setPen(roundPen(QColor(95, 243, 231), 1.6));
        p.drawLine(QPointF(-9.5, -12), QPointF(-21, -43));
        p.restore();
    }
}
