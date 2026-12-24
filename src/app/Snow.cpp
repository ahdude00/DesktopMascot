#include "Snow.h"
#include "Sculpt.h"
#include "SnowPaint.h"
#include "Util.h"

#include <QGuiApplication>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr double kC = 4;       // sütun genişliği, piksel
constexpr double kGravity = 1500;
constexpr double kPi = 3.14159265358979323846;
constexpr double kIceMax = 42; // en uzun sarkıt
constexpr size_t kMaxClumps = 260;

constexpr double kLip = 5;     // karın kenardan aşağı sarkması
constexpr double kReach = 34;  // bir kenarın üstünde karın çıkabileceği en çok yükseklik

const QColor kSnowLo(0xC9, 0xDA, 0xEE), kEdge(0x8F, 0xAA, 0xC8);

using Segs = QVector<QPair<double, double>>;

// Yatay bir kenarın, üstteki pencerelerin [y0, y1] bandında örtmediği parçaları
Segs visibleParts(double x0, double x1, double y0, double y1, const QVector<QRectF>& above)
{
    Segs segs{{x0, x1}};
    for (const QRectF& o : above) {
        if (o.top() > y1 || o.bottom() < y0)
            continue;
        Segs next;
        for (const auto& s : segs) {
            if (o.right() <= s.first || o.left() >= s.second) {
                next.append(s);
                continue;
            }
            if (o.left() > s.first)
                next.append({s.first, o.left()});
            if (o.right() < s.second)
                next.append({o.right(), s.second});
        }
        segs = next;
    }
    return segs;
}

bool within(const Segs& segs, double x, double margin = 0)
{
    return std::any_of(segs.begin(), segs.end(), [&](const auto& s) { return x >= s.first + margin && x <= s.second - margin; });
}

int wanted(const QRect& a, double perMegapixel)
{
    return perMegapixel < 1.5 ? 0 : std::clamp(int(double(a.width()) * a.height() * 1e-6 * perMegapixel), 8, 330);
}

// Birikme sınırı hafifçe dalgalıdır: dolunca cetvelle çizilmiş gibi düz durmasın
double roll(int i)
{
    return .74 + .17 * std::sin(i * .061 + 1.3) + .09 * std::sin(i * .147) + .05 * std::sin(i * .31 + 2);
}

// Pencerenin iki ucunda kar yuvarlanarak incelir; d: uca uzaklık, piksel
double rim(double d, double taper)
{
    const double u = clampd((d + 2) / taper, 0, 1);
    return std::sqrt(u * (2 - u));
}

// Küçük tümsekler zamanla yumuşar
void smoothOut(std::vector<float>& h, float k)
{
    float prev = h.empty() ? 0 : h[0];
    for (size_t i = 1; i + 1 < h.size(); ++i) {
        const float cur = h[i];
        h[i] += k * ((prev + h[i + 1]) * .5f - cur);
        prev = cur;
    }
}

// Dik yamaçlar kendiliğinden kayar; kütle korunur.
void settle(std::vector<float>& h, int from, int to, int rounds)
{
    from = std::max(from, 0);
    to = std::min(to, int(h.size()) - 1);
    for (int k = 0; k < rounds; ++k) {
        for (int i = from; i < to; ++i) {
            const float d = h[size_t(i)] - h[size_t(i) + 1];
            if (std::abs(d) > 1.5f) {
                const float m = (d > 0 ? d - 1.5f : d + 1.5f) * .25f;
                h[size_t(i)] -= m;
                h[size_t(i) + 1] += m;
            }
        }
    }
}

// Sütunların arasını yumuşak bir eğriyle doldurur; u: sütun cinsinden yer
double between(const std::vector<float>& h, double u)
{
    const int n = int(h.size());
    const double f = std::floor(u), t = u - f;
    const auto at = [&](int i) { return double(h[size_t(std::clamp(i, 0, n - 1))]); };
    const int i = int(f);
    const double a = at(i - 1), b = at(i), c = at(i + 1), d = at(i + 2);
    // Kübik B-eğrisi: tümsekleri de yumuşatır
    const double v = 1 - t;
    return (v * v * v * a + (3 * t * t * t - 6 * t * t + 4) * b + (3 * v * v * v - 6 * v * v + 4) * c + t * t * t * d) / 6;
}

} // namespace

// Bir ekranın saydam katmanı. Ne çizeceğini Snow bilir.
class SnowLayer : public QWidget {
public:
    SnowLayer(const Snow* s, const QRect& area)
        : m_snow(s), m_area(area)
    {
        setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool | Qt::NoDropShadowWindowHint
                       | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setWindowTitle(QStringLiteral("Gardi kar"));
        // Ekranı bire bir kaplayan bir pencereyi Windows "tam ekran uygulama" sanabilir: kıl payı küçük tutulur.
        // Altta görev çubuğu varsa kar onun kenarından biraz sarkar.
        const QScreen* screen = QGuiApplication::screenAt(area.center());
        const int lip = screen && screen->geometry().bottom() >= area.bottom() + 20 ? int(kLip) + 1 : 0;
        setGeometry(QRect(area.left() + 1, area.top() + 2, area.width() - 2, area.height() - 2 + lip));
    }

protected:
    void paintEvent(QPaintEvent* e) override
    {
        QPainter p(this);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(e->rect(), Qt::transparent);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(-pos());
        for (const Snow::Ground& g : m_snow->m_grounds)
            if (g.area == m_area)
                m_snow->paint(p, QRectF(e->rect().translated(pos())), g);
    }

private:
    const Snow* m_snow;
    QRect m_area;
};

Snow::Snow() = default;
Snow::~Snow() = default;

void Snow::setOn(bool on)
{
    if (on == m_on)
        return;
    m_on = on;
    m_grounds.clear();
    m_caps.clear();
    m_perches.clear();
    m_flakes.clear();
    m_clumps.clear();
    m_balls.clear();
    m_glints.clear();
    m_puffs.clear();
    if (on) {
        if (!m_fixed) {
            m_bag.clear();
            begin(Weather::Soft);
        }
        m_sky = skyOf(m_weather);
        syncScreens();
    }
}

// ---------------------------------------------------------------- hava

Snow::Sky Snow::skyOf(Weather w)
{
    // Tane sayısı milyon piksel başına; rüzgâr piksel/saniye
    switch (w) {
    case Weather::Clear: return {0, 0, 1, 8, .80, 0, .5, 0};
    case Weather::Soft: return {100, 0, 1, 14, 1.15, 0, .25, 0};
    case Weather::Fairy: return {74, .34, .85, 9, 1.55, 0, 2.2, 1};
    case Weather::Storm: break;
    }
    return {135, 0, 2.3, 215, 1.35, 1, 0, 0};
}

void Snow::begin(Weather w)
{
    m_weather = w;
    switch (w) {
    case Weather::Clear: m_weatherLeft = rnd(180, 330); break;
    case Weather::Soft: m_weatherLeft = rnd(330, 600); break;
    case Weather::Fairy: m_weatherLeft = rnd(240, 420); break;
    case Weather::Storm:
        m_weatherLeft = rnd(90, 170); // uzun sürerse yorar
        m_windDir = rnd01() < .5 ? 1 : -1;
        break;
    }
}

void Snow::setWeather(std::optional<Weather> fixed)
{
    m_fixed = fixed.has_value();
    m_bag.clear();
    if (fixed)
        begin(*fixed);
    else
        m_weatherLeft = std::min(m_weatherLeft, 60.0);
}

void Snow::turnWeather(double dt)
{
    if (!m_fixed && (m_weatherLeft -= dt) <= 0) {
        if (m_bag.isEmpty()) {
            m_bag = {Weather::Clear, Weather::Soft, Weather::Fairy, Weather::Storm};
            for (qsizetype i = m_bag.size() - 1; i > 0; --i)
                m_bag.swapItemsAt(i, qsizetype(rnd01() * double(i + 1)) % (i + 1));
            if (m_bag.last() == m_weather) // aynısı üst üste gelmesin
                m_bag.swapItemsAt(0, m_bag.size() - 1);
        }
        begin(m_bag.takeLast());
        if (onWeather)
            onWeather(m_weather);
    }
    const Sky to = skyOf(m_weather);
    const double k = 1 - std::exp(-dt / 5), slow = 1 - std::exp(-dt / 40); // hava birkaç saniyede döner, kar yavaş yavaş uyar
    const auto ease = [](double& v, double t, double r) { v += (t - v) * r; };
    ease(m_sky.flakes, to.flakes, k);
    ease(m_sky.crystals, to.crystals, k);
    ease(m_sky.fall, to.fall, k);
    ease(m_sky.wind, to.wind * m_windDir, k);
    ease(m_sky.lean, to.lean * m_windDir, slow);
    ease(m_sky.pile, to.pile, slow);
    ease(m_sky.glints, to.glints, k);
    ease(m_sky.frost, to.frost, k);
    m_gust = .55 * std::sin(m_t * .42) + .3 * std::sin(m_t * 1.13 + 1) + .15 * std::sin(m_t * 2.9);
}

double Snow::limit(int i, int n, double cap, double taper) const
{
    double v = cap * m_sky.pile * (cap <= kGroundMax ? roll(i) : 1);
    if (taper > 0) {
        // Tipide kar rüzgârın gittiği uca yığılır, geldiği uçta incelir
        const double u = n > 1 ? double(i) / (n - 1) : .5, lee = m_sky.lean >= 0 ? u : 1 - u;
        v *= 1 + std::abs(m_sky.lean) * (1.75 * std::pow(lee, 2.2) - .5);
        v *= rim(std::min(i, n - 1 - i) * kC, taper);
    }
    return std::min(v, kReach - 6);
}

// Rüzgâr yüzeydeki karı bir yana sürer; pencerenin ucundan toz olup savrulur
void Snow::blow(double dt)
{
    const double force = std::abs(m_sky.lean) * clampd(std::abs(m_sky.wind) / 200, 0, 1);
    if (force < .15)
        return;
    const int dir = m_sky.wind > 0 ? 1 : -1;
    m_blowT -= dt;
    const bool gustNow = m_blowT <= 0;
    if (gustNow)
        m_blowT = rnd(.10, .26);
    for (Cap& c : m_caps) {
        const int n = int(c.h.size());
        float carry = 0;
        for (int k = 0; k < n; ++k) {
            const int i = dir > 0 ? k : n - 1 - k;
            float& v = c.h[size_t(i)];
            v += carry;
            const float over = std::max(0.f, v - float(limit(i, n, kWindowMax, 26)));
            carry = v * float(std::min(.5, dt * .3 * force)) + over * .3f;
            v -= carry;
        }
        // Uçtan taşan birikmez, toz olur
        const double x = dir > 0 ? c.rect.right() : c.rect.left();
        if (gustNow && c.still > 1 && m_puffs.size() < 26 && rnd01() < .5 && within(c.top, x - dir * 6)) {
            const double r = rnd(16, 32);
            m_puffs.push_back({{x + dir * r * .5, c.rect.top() - rnd(2, 12)}, {m_sky.wind * rnd(.5, .8), rnd(4, 24)}, r, 0, rnd(.9, 1.5), rnd(.20, .34), {}});
        }
    }
    if (gustNow) { // yerden de ince ince savrulur
        const Ground& g = m_grounds[size_t(rnd01() * double(m_grounds.size())) % m_grounds.size()];
        if (m_puffs.size() < 34)
            m_puffs.push_back({{rnd(g.area.left(), g.area.right()), g.y() - rnd(6, 20)}, {m_sky.wind * rnd(.8, 1.2), rnd(-6, 2)}, rnd(26, 48), 0, rnd(1, 1.7), rnd(.12, .22), {}});
    }
}

void Snow::twinkle(double dt)
{
    m_glintT -= dt * m_sky.glints * double(m_grounds.size());
    if (m_glintT <= 0) {
        m_glintT = rnd(.5, 1.5);
        std::vector<QPointF> spots; // zeminden ya da bir pencerenin karından bir yer
        for (const Ground& g : m_grounds) {
            const double x = rnd(g.area.left() + 10, g.area.right() - 10), h = heightAt(x, g.y());
            if (h > 4)
                spots.push_back({x, g.y() - h * rnd(.5, .95)});
        }
        for (const Cap& c : m_caps) {
            const double x = rnd(c.rect.left() + 12, c.rect.right() - 12), h = c.h[size_t(std::clamp(int((x - c.rect.left()) / kC), 0, int(c.h.size()) - 1))];
            if (h > 4 && within(c.top, x))
                spots.push_back({x, c.rect.top() - h * rnd(.4, .9)});
        }
        if (!spots.empty())
            m_glints.push_back({spots[size_t(rnd01() * double(spots.size())) % spots.size()], 0, rnd(.6, 1.2), rnd(3, 6)});
    }
    for (Glint& k : m_glints) {
        k.t += dt;
        mark(QRectF(k.p.x() - 7, k.p.y() - 7, 14, 14));
    }
    m_glints.erase(std::remove_if(m_glints.begin(), m_glints.end(), [](const Glint& k) { return k.t >= k.life; }), m_glints.end());
}

void Snow::setShown(bool on)
{
    m_shown = on;
    for (Ground& g : m_grounds)
        g.layer->setVisible(on);
}

void Snow::raise()
{
    for (Ground& g : m_grounds)
        if (g.layer->isVisible())
            g.layer->raise();
}

void Snow::syncScreens()
{
    QVector<QRect> areas;
    for (QScreen* s : QGuiApplication::screens())
        areas.append(s->availableGeometry());
    const bool same = areas.size() == int(m_grounds.size())
                   && std::equal(areas.begin(), areas.end(), m_grounds.begin(), [](const QRect& a, const Ground& g) { return a == g.area; });
    if (same)
        return;
    m_grounds.clear();
    m_flakes.clear();
    for (const QRect& a : areas) {
        Ground g;
        g.area = a;
        g.h.assign(size_t(a.width() / kC) + 1, 0.f);
        g.layer = std::make_unique<SnowLayer>(this, a);
        m_grounds.push_back(std::move(g));
        for (int i = 0, n = wanted(a, m_sky.flakes); i < n; ++i)
            m_flakes.push_back(newFlake(int(m_grounds.size()) - 1, true));
    }
    for (Ground& g : m_grounds)
        g.layer->setVisible(m_shown);
}

Snow::Flake Snow::newFlake(int gi, bool anywhere) const
{
    const QRect& a = m_grounds[size_t(gi)].area;
    const double pick = rnd01();
    Flake f{};
    f.g = gi;
    f.x = rnd(a.left() + 4, a.right() - 4);
    f.y = anywhere ? rnd(a.top(), a.bottom() - 20) : a.top() - 12.0;
    f.ph = rnd(0, 6.3);
    if (rnd01() < m_sky.crystals) {
        f.depth = Depth::Crystal;
        f.r = 4.5 + 5.5 * rnd01() * rnd01();
        f.v = rnd(24, 42);
        f.alpha = rnd(.8, 1);
        f.sway = rnd(8, 20);
        f.spin = rnd(-40, 40);
    } else if (pick < .56) {
        f.depth = Depth::Back;
        f.r = rnd(.6, 1.05);
        f.v = rnd(13, 25);
        f.alpha = rnd(.4, .7);
        f.sway = rnd(2, 6);
    } else if (pick < .91) {
        f.depth = Depth::Mid;
        f.r = rnd(1.2, 2.4);
        f.v = 18 + f.r * 14 + rnd(-4, 6);
        f.alpha = rnd(.82, 1);
        f.sway = rnd(5, 15);
    } else {
        f.depth = Depth::Front;
        f.r = rnd(5, 11);
        f.v = rnd(75, 125);
        f.alpha = rnd(.18, .34);
        f.sway = rnd(10, 24);
    }
    return f;
}

Snow::Ground* Snow::groundAt(double x, double y)
{
    Ground* found = nullptr;
    for (Ground& g : m_grounds)
        if (x >= g.area.left() && x <= g.area.right() + 1 && y <= g.y() + 30 && (!found || g.y() < found->y()))
            found = &g;
    return found;
}

Snow::Ground* Snow::groundOf(const QRect& area)
{
    for (Ground& g : m_grounds)
        if (g.area == area)
            return &g;
    return nullptr;
}

// ---------------------------------------------------------------- pencereler

void Snow::syncWindows(const QVector<Window>& windows)
{
    for (Ground& g : m_grounds)
        g.cap = kGroundMax;
    for (Cap& c : m_caps)
        c.seen = false;

    QVector<QRectF> above;
    for (const Window& w : windows) {
        const QRectF r = w.rect;
        const Ground* g = groundAt(r.center().x(), r.top());
        if (g && r.width() >= g->area.width() - 4 && r.bottom() >= g->y() - 4 && r.top() <= g->area.top() + 4)
            const_cast<Ground*>(g)->cap = 7;
        auto it = std::find_if(m_caps.begin(), m_caps.end(), [&](const Cap& c) { return c.hwnd == w.hwnd; });
        const bool fits = g && r.width() >= 150 && r.top() > g->area.top() + 26 && r.top() < g->y() - 60;
        if (!fits) {
            above.append(r);
            continue; // ekranı kaplayan pencerede kar tutmaz; varsa aşağıda dökülür
        }
        if (it == m_caps.end()) {
            Cap c;
            c.hwnd = w.hwnd;
            c.rect = r;
            c.h.assign(size_t(r.width() / kC) + 1, 0.f);
            m_caps.push_back(std::move(c));
            it = m_caps.end() - 1;
        } else if (std::abs(r.left() - it->rect.left()) + std::abs(r.top() - it->rect.top()) > 1) {
            shed(*it, it->rect.left(), it->rect.right(), true); // taşındı: hepsi dökülür
            it->rect = r;
            it->h.assign(size_t(r.width() / kC) + 1, 0.f);
            it->still = 0;
            it->frost = 0; // ayaz da çözülür
        } else if (r.size() != it->rect.size()) {
            // Yalnızca boyutu değişti: kısalan kısımdaki kar, alt kenar oynadıysa sarkıtlar düşer
            if (r.right() < it->rect.right())
                shed(*it, r.right(), it->rect.right(), false);
            if (std::abs(r.bottom() - it->rect.bottom()) > 1 || r.right() < it->rect.right())
                shed(*it, 0, 0, true);
            markCap(*it);
            it->frost = 0;
            it->rect = r;
            it->h.resize(size_t(r.width() / kC) + 1, 0.f);
        }
        it->seen = true;
        const double l = std::max(r.left(), double(g->area.left())), rr = std::min(r.right(), double(g->area.right() + 1));
        const Segs top = visibleParts(l, rr, r.top() - 8, r.top() + 1, above);
        const Segs bottom = r.bottom() < g->y() - 30 ? visibleParts(l, rr, r.bottom() - 1, r.bottom() + 24, above) : Segs{};
        if (top != it->top || bottom != it->bottom) {
            it->top = top;
            it->bottom = bottom;
            markCap(*it);
        }
        QRegion open(r.toAlignedRect());
        for (const QRectF& o : std::as_const(above))
            open -= o.toAlignedRect();
        if (open != it->seenArea) {
            it->seenArea = open;
            if (it->frost > 0)
                markCap(*it);
        }
        above.append(r);
    }
    for (Perch& k : m_perches) {
        const Segs open = visibleParts(k.reach().left(), k.reach().right(), k.rect.top() - 12, k.rect.top() + 10, above);
        if (open != k.open) {
            k.open = open;
            mark(k.reach());
        }
    }
    // Kapanan, küçültülen ya da ekranı kaplayan pencerenin karı da dökülür
    for (Cap& c : m_caps)
        if (!c.seen)
            shed(c, c.rect.left(), c.rect.right(), true);
    m_caps.erase(std::remove_if(m_caps.begin(), m_caps.end(), [](const Cap& c) { return !c.seen; }), m_caps.end());
}

void Snow::markCap(const Cap& c)
{
    const QRectF& r = c.rect;
    mark(QRectF(r.left() - 6, r.top() - kReach, r.width() + 12, kReach + kLip * 1.8 + 8));
    mark(QRectF(r.left() - 4, r.bottom() - 4, r.width() + 8, kIceMax + 10));
    if (c.frost > 0) {
        constexpr double d = SnowPaint::kFrostDepth + 2;
        mark(QRectF(r.left(), r.top(), d, r.height()));
        mark(QRectF(r.right() - d, r.top(), d, r.height()));
        mark(QRectF(r.left(), r.top(), r.width(), d));
        mark(QRectF(r.left(), r.bottom() - d, r.width(), d));
    }
}

void Snow::setIcons(const QVector<Icon>& icons)
{
    if (!m_on)
        return;
    std::vector<Perch> next;
    for (const Icon& icon : icons) {
        const QRectF& r = icon.rect;
        const auto same = std::find_if(m_perches.begin(), m_perches.end(), [&](const Perch& k) {
            return std::abs(k.rect.left() - r.left()) < 2 && std::abs(k.rect.top() - r.top()) < 2 && std::abs(k.rect.width() - r.width()) < 2;
        });
        if (same != m_perches.end()) {
            next.push_back(std::move(*same));
            m_perches.erase(same);
            if (next.back().top != icon.top) {
                next.back().top = icon.top;
                next.back().imgKey = -1;
                mark(next.back().reach());
            }
        } else {
            Perch k;
            k.rect = r;
            k.top = icon.top;
            k.seed = int(rnd(1, 9999));
            next.push_back(k);
        }
    }
    // Geriye kalanlar taşındı ya da silindi. Simgelerin hepsi gizlendiyse kar da sessizce kaybolur.
    for (Perch& k : m_perches) {
        if (!icons.isEmpty())
            shed(k);
        mark(k.reach());
    }
    m_perches = std::move(next);
}

void Snow::shed(Perch& k)
{
    const double mass = std::exchange(k.snow, 0.0) * 70;
    if (mass < 4 || !within(k.open, k.rect.center().x()))
        return;
    for (int i = 0; i < 4 && m_clumps.size() < kMaxClumps; ++i)
        m_clumps.push_back({{k.rect.center().x() + rnd(-.3, .3) * k.rect.width(), k.rect.top()}, {rnd(-50, 50), rnd(-90, 0)}, mass / 4,
                            2 + std::sqrt(mass / 4) * .7, 0, 0, 0, 0, {}});
}

// Pencerenin üstündeki [fromX, toX] arası karı topak topak, istenirse sarkıtları da bırakır.
void Snow::shed(Cap& c, double fromX, double toX, bool ice)
{
    constexpr int kGroup = 4;
    for (size_t i = 0; i < c.h.size(); i += kGroup) {
        const double x = c.rect.left() + (double(i) + kGroup / 2.0) * kC;
        if (x < fromX || x > toX)
            continue;
        double mass = 0;
        for (size_t k = i; k < std::min(i + kGroup, c.h.size()); ++k)
            mass += std::exchange(c.h[k], 0.f);
        if (mass < 1.5 || !within(c.top, x))
            continue;
        if (m_clumps.size() >= kMaxClumps) {
            if (Ground* g = groundAt(x, c.rect.top()))
                add(g->area, x, mass);
            continue;
        }
        m_clumps.push_back({{x + rnd(-4, 4), c.rect.top() - 3}, {rnd(-45, 45), rnd(-70, 10)}, mass, 2 + std::sqrt(mass) * .75, 0, 0, 0, 0, {}});
    }
    if (ice) {
        for (const Icicle& k : c.ice)
            if (k.len > 4 && within(c.bottom, c.rect.left() + k.x))
                m_clumps.push_back({{c.rect.left() + k.x, c.rect.bottom()}, {0, rnd(0, 40)}, k.len * .5, k.w, 0, rnd(-50, 50), k.len, 0, {}});
        c.ice.clear();
    }
    markCap(c);
}

// ---------------------------------------------------------------- birikme

void Snow::deposit(std::vector<float>& h, double pos, double mass, double cap, double taper)
{
    // Küçük bir tümsek olarak düşer, dik kalırsa yana kayar
    const int n = int(h.size()), c = int(std::lround(pos / kC)), w = std::clamp(int(1 + mass / 7), 2, 32);
    double sum = 0;
    for (int i = -w; i <= w; ++i)
        sum += 1 + std::cos(kPi * i / (w + 1));
    for (int i = -w; i <= w; ++i) {
        const int k = std::clamp(c + i, 0, n - 1);
        const double most = limit(k, n, cap, taper);
        float& v = h[size_t(k)];
        if (v < most)
            v = float(std::min(most, v + mass * (1 + std::cos(kPi * i / (w + 1))) / sum));
    }
    settle(h, c - w - 6, c + w + 6, 2);
}

void Snow::markGround(Ground& g, double x0, double x1)
{
    g.dirty.append(QRectF(x0 - 30, g.y() - 46, x1 - x0 + 60, 48 + kLip * 2));
}

void Snow::add(const QRect& area, double x, double mass)
{
    Ground* g = groundOf(area);
    if (!g || mass <= 0)
        return;
    // Yığın, birikme sınırından yüksek olabilir (süpürülen kar); kendiliğinden yavaşça yayılır
    deposit(g->h, x - area.left(), mass, std::max(g->cap, 26.0), 0);
    markGround(*g, x - 60, x + 60);
}

void Snow::tread(double x, double y, double w)
{
    const auto press = [&](std::vector<float>& h, double pos) {
        const int a = std::max(0, int((pos - w * 1.6) / kC)), b = std::min(int(h.size()) - 1, int((pos + w * 1.6) / kC) + 1);
        for (int i = a; i <= b; ++i) {
            const double d = (i * kC - pos) / w;
            float& v = h[size_t(i)];
            if (std::abs(d) < .8)
                v *= .48f; // ayağının altında ezilir
            else if (v > 2)
                v += .5f * float(1 - std::min(1.0, std::abs(std::abs(d) - 1.2) / .5)); // kenarı kabarır
        }
    };
    for (Cap& c : m_caps)
        if (std::abs(c.rect.top() - y) < 4 && x > c.rect.left() && x < c.rect.right()) {
            press(c.h, x - c.rect.left());
            mark(QRectF(x - w * 2 - 8, c.rect.top() - kReach, w * 4 + 16, kReach + kLip * 2));
            return;
        }
    Ground* g = groundAt(x, y);
    if (!g || std::abs(g->y() - y) > 6)
        return;
    press(g->h, x - g->area.left());
    markGround(*g, x - w, x + w);
}

double Snow::take(const QRect& area, double x0, double x1)
{
    Ground* g = groundOf(area);
    if (!g)
        return 0;
    double mass = 0;
    const int a = std::max(0, int(std::ceil((x0 - area.left()) / kC))), b = std::min(int(g->h.size()) - 1, int((x1 - area.left()) / kC));
    for (int i = a; i <= b; ++i)
        mass += std::exchange(g->h[size_t(i)], 0.f);
    if (mass > 0)
        markGround(*g, x0, x1);
    return mass;
}

double Snow::level(const QRect& area) const
{
    for (const Ground& g : m_grounds)
        if (g.area == area && !g.h.empty()) {
            double s = 0;
            for (float v : g.h)
                s += v;
            return s / double(g.h.size());
        }
    return 0;
}

double Snow::heightAt(double x, double y) const
{
    const Ground* g = groundAt(x, y);
    if (!g)
        return 0;
    return g->h[size_t(std::clamp(int((x - g->area.left()) / kC), 0, int(g->h.size()) - 1))];
}

void Snow::burst(QPointF at, double mass, int pieces, QPointF v, double spread)
{
    for (int i = 0; i < pieces && m_clumps.size() < kMaxClumps; ++i) {
        const double a = rnd(-kPi, kPi), s = rnd(.2, 1) * spread, m = mass / pieces;
        m_clumps.push_back({at + QPointF(rnd(-5, 5), rnd(-5, 5)), v + QPointF(std::cos(a) * s, std::sin(a) * s - spread * .3), m,
                            std::clamp(1.6 + std::sqrt(m) * .8, 1.8, 9.0), 0, 0, 0, m <= 0 ? rnd(.35, .7) : 0, {}});
    }
}

void Snow::throwBall(QPointF from, QPointF to, double sec, double r, std::function<void()> onHit)
{
    m_balls.push_back({from, QPointF((to.x() - from.x()) / sec, (to.y() - from.y() - .5 * kGravity * sec * sec) / sec), 0, sec, r,
                       std::move(onHit), {}});
}

std::optional<QPointF> Snow::findIcicle(QPointF from, double maxDx) const
{
    std::vector<QPointF> found;
    for (const Cap& c : m_caps)
        for (const Icicle& k : c.ice) {
            const QPointF p(c.rect.left() + k.x, c.rect.bottom() + k.len * .5);
            if (k.len > 9 && std::abs(p.x() - from.x()) < maxDx && p.y() < from.y() - 20 && from.y() - p.y() < 900 && within(c.bottom, p.x()))
                found.push_back(p);
        }
    if (found.empty())
        return std::nullopt;
    return found[size_t(rnd01() * double(found.size())) % found.size()];
}

bool Snow::knock(QPointF at, double r)
{
    bool any = false;
    for (Cap& c : m_caps) {
        for (size_t i = c.ice.size(); i-- > 0;) {
            const Icicle k = c.ice[i];
            const double x = c.rect.left() + k.x;
            if (std::abs(x - at.x()) > r || at.y() < c.rect.bottom() - r || at.y() > c.rect.bottom() + k.len + r)
                continue;
            m_clumps.push_back({{x, c.rect.bottom()}, {rnd(-60, 60), rnd(-20, 60)}, k.len * .5, k.w, 0, rnd(-160, 160), k.len, 0, {}});
            c.ice.erase(c.ice.begin() + long(i));
            mark(QRectF(x - 12, c.rect.bottom() - 4, 24, kIceMax + 8));
            any = true;
        }
    }
    return any;
}

double Snow::onWindow(double x, double y) const
{
    for (const Cap& c : m_caps)
        if (std::abs(c.rect.top() - y) < 4 && x >= c.rect.left() && x <= c.rect.right()) {
            double s = 0;
            for (float v : c.h)
                s += v;
            return s / double(c.h.size());
        }
    return 0;
}

void Snow::shove(double x0, double x1, double y, double vx)
{
    for (Cap& c : m_caps) {
        if (std::abs(c.rect.top() - y) >= 4 || x1 < c.rect.left() || x0 > c.rect.right())
            continue;
        double mass = 0;
        const int a = std::max(0, int((x0 - c.rect.left()) / kC)), b = std::min(int(c.h.size()) - 1, int((x1 - c.rect.left()) / kC));
        for (int i = a; i <= b; ++i)
            mass += std::exchange(c.h[size_t(i)], 0.f);
        if (mass > 1)
            burst({(x0 + x1) / 2, y - 6}, mass, 1 + int(mass / 14), {vx, -150}, 80);
        mark(QRectF(x0 - 8, y - kReach, x1 - x0 + 16, kReach + kLip * 2));
        return;
    }
}

void Snow::fill(double k)
{
    m_sky = skyOf(m_weather);
    m_sky.wind *= m_windDir;
    m_sky.lean *= m_windDir;
    m_flakes.clear();
    for (size_t i = 0; i < m_grounds.size(); ++i)
        for (int n = wanted(m_grounds[i].area, m_sky.flakes); n > 0; --n)
            m_flakes.push_back(newFlake(int(i), true));
    for (Ground& g : m_grounds) {
        for (size_t i = 0; i < g.h.size(); ++i)
            g.h[i] = float(k * limit(int(i), int(g.h.size()), g.cap, 0));
        markGround(g, g.area.left(), g.area.right());
    }
    for (Cap& c : m_caps) {
        const int n = int(c.h.size());
        for (int i = 0; i < n; ++i) {
            c.h[size_t(i)] = float(k * limit(i, n, kWindowMax, 26));
        }
        c.ice.clear();
        for (double x = rnd(14, 60); x < c.rect.width() - 14; x += rnd(24, 90)) {
            const double max = rnd(12, kIceMax);
            c.ice.push_back({x, max * k, max, 4 + max * .17, rnd(.18, .45)});
        }
        c.still = 10;
        markCap(c);
    }
    for (Perch& p : m_perches) {
        p.snow = std::min(1.0, std::max(p.snow, k * rnd(.75, 1.1)));
        mark(p.reach());
    }
}

// ---------------------------------------------------------------- akış

void Snow::tick(double dt, const QVector<Window>& windows)
{
    if (!m_on)
        return;
    m_screenT -= dt;
    if (m_screenT <= 0) {
        m_screenT = 1;
        syncScreens();
    }
    if (m_grounds.empty() || !m_shown)
        return;
    // Yağış saniyede 20 kare, tipi 30; bir şey dökülüyor ya da uçuyorsa 40.
    m_acc += std::min(dt, .1);
    const double frame = !m_clumps.empty() || !m_balls.empty() ? 1.0 / 40 : std::abs(m_sky.wind) > 60 ? 1.0 / 30 : 1.0 / 20;
    if (m_acc < frame)
        return;
    const double h = std::exchange(m_acc, 0);
    syncWindows(windows);
    step(h);
    flush();
}

void Snow::step(double dt)
{
    m_t += dt;
    turnWeather(dt);
    // Taneler
    std::vector<int> count(m_grounds.size(), 0);
    ++m_frame;
    for (size_t fi = 0; fi < m_flakes.size(); ++fi) {
        Flake& f = m_flakes[fi];
        // Uzaktakiler ağır süzülür: iki karede bir tazelenmeleri yeter
        if (f.depth == Depth::Back && std::abs(m_sky.wind) < 60) {
            if ((m_frame + fi) % 2) {
                ++count[size_t(f.g)];
                continue;
            }
            f.ph += dt * .9;
            f.y += f.v * m_sky.fall * dt;
        }
        const double prev = f.y;
        const double depth = f.depth == Depth::Back ? .55 : f.depth == Depth::Front ? 1.6 : f.depth == Depth::Crystal ? .8 : 1;
        // Rüzgâr ekranın her yerinde aynı anda esmez
        const double wind = m_sky.wind * depth * (1 + .6 * m_gust + .25 * std::sin(m_t * .7 + f.y * .006 + f.x * .002));
        const double fall = f.v * m_sky.fall * (1 + .12 * std::sin(f.ph * 1.7));
        f.y += fall * dt;
        f.x += wind * dt;
        f.ph += dt * (.9 + std::abs(m_sky.wind) * .008);
        Ground& g = m_grounds[size_t(f.g)];
        const double left = g.area.left() - 50, wide = g.area.width() + 100;
        if (f.x < left)
            f.x += wide;
        else if (f.x > left + wide)
            f.x -= wide;
        const double x = f.x + std::sin(f.ph) * f.sway, speed = std::hypot(wind, fall);
        f.along = speed > 110 && f.depth != Depth::Crystal ? QPointF(wind, fall) * std::min(.07, (f.depth == Depth::Back ? 8 : 20) / speed * (f.r > 4 ? 3 : 1)) : QPointF();
        bool landed = false;
        const bool lands = f.depth == Depth::Mid || f.depth == Depth::Crystal;
        for (Cap& c : m_caps) {
            if (!lands || x < c.rect.left() + 3 || x > c.rect.right() - 3)
                continue;
            const double top = c.rect.top() - c.h[size_t(std::clamp(int((x - c.rect.left()) / kC), 0, int(c.h.size()) - 1))];
            if (prev > top || f.y < top || !within(c.top, x))
                continue;
            if (c.still > 1) {
                deposit(c.h, x - c.rect.left(), rnd(10, 18), kWindowMax, 26);
                mark(QRectF(x - 46, c.rect.top() - kReach, 92, kReach + kLip * 1.8 + 6));
            }
            landed = true;
            break;
        }
        for (Perch& k : m_perches) {
            if (landed || !lands)
                break;
            const double top = k.rect.top() + 1 - 7 * k.snow;
            if (std::abs(x - k.rect.center().x()) > k.rect.width() * .42 || prev > top || f.y < top || !within(k.open, x))
                continue;
            k.snow = std::min(1.0, k.snow + rnd(.10, .18));
            mark(k.reach());
            landed = true;
        }
        if (!landed && f.y >= g.y() - (lands ? heightAt(x, g.y()) : f.depth == Depth::Back ? 8 : -12)) {
            if (lands) {
                deposit(g.h, x - g.area.left(), rnd(13, 22), g.cap, 0); // oyun için bol bol birikir
                markGround(g, x - 20, x + 20);
            }
            landed = true;
        }
        const double r = (f.depth == Depth::Front ? f.r * 2.1 : f.depth == Depth::Crystal ? f.r * 1.25 : f.r * 2.8) + 2;
        const double ax = r + std::abs(f.along.x()) * .5, ay = r + std::abs(f.along.y()) * .5;
        const QRectF now(x - ax, f.y - ay, 2 * ax, 2 * ay);
        g.dirty.append(f.last.isNull() ? now : f.last.united(now));
        f.last = now;
        if (landed) {
            const int gi = f.g;
            f = newFlake(gi, false);
        }
        ++count[size_t(f.g)];
    }
    // Hava değişince taneler azalır ya da çoğalır: fazlası tepeden yenilenmez, eksiği yukarıdan girer
    for (size_t gi = 0; gi < m_grounds.size(); ++gi) {
        const int want = wanted(m_grounds[gi].area, m_sky.flakes);
        if (count[gi] < want && rnd01() < dt * (want - count[gi]) * .35)
            m_flakes.push_back(newFlake(int(gi), false));
        if (count[gi] > want) {
            const auto idle = std::find_if(m_flakes.begin(), m_flakes.end(), [&](const Flake& f) { return size_t(f.g) == gi && f.last.isNull(); });
            if (idle != m_flakes.end())
                m_flakes.erase(idle);
        }
    }
    blow(dt);
    for (Puff& k : m_puffs) {
        k.t += dt;
        k.p += k.v * dt;
        k.r += 14 * dt;
        const QRectF now(k.p.x() - k.r * 1.7 - 1, k.p.y() - k.r * .5 - 1, k.r * 3.4 + 2, k.r + 2);
        mark(k.last.isNull() ? now : k.last.united(now));
        k.last = now;
    }
    m_puffs.erase(std::remove_if(m_puffs.begin(), m_puffs.end(), [](const Puff& k) { return k.t >= k.life; }), m_puffs.end());
    twinkle(dt);

    // Simgeler küçük olduğu için tanelerin dışında kendiliğinden de yavaşça dolar
    for (Perch& k : m_perches) {
        // Açık havada biraz erir
        const bool melts = m_weather == Weather::Clear && m_sky.flakes < 4;
        if ((melts ? k.snow <= .55 : k.snow >= 1) || !within(k.open, k.rect.center().x()))
            continue;
        const double before = k.snow;
        k.snow = melts ? k.snow - dt / 700 : std::min(1.0, k.snow + dt / 220);
        if (int(before * 24) != int(k.snow * 24))
            mark(k.reach());
    }

    // Sarkıtlar: yavaşça uzar, büyüyen ara ara kopar
    m_iceGap -= dt;
    for (Cap& c : m_caps) {
        c.still += dt;
        // Ayaz: masalsı havada kenarlardan ağır ağır yürür, sonra çözülür
        const double cold = m_sky.frost > .5 && c.still > 6 ? 1 : 0, was = c.frost;
        c.frost = clampd(c.frost + (cold > c.frost ? dt / 25 : -dt / 12), 0, 1);
        if (std::ceil(was * 12) != std::ceil(c.frost * 12)) {
            const double now = std::exchange(c.frost, 1);
            markCap(c);
            c.frost = now;
        }
        if (c.still < 4)
            continue;
        c.nextIce -= dt;
        const size_t want = std::min<size_t>(18, size_t(c.rect.width() / 55));
        if (c.nextIce <= 0) {
            c.nextIce = rnd(4, 11);
            const double x = rnd(14, c.rect.width() - 14);
            if (c.ice.size() < want && within(c.bottom, c.rect.left() + x, 8)
                && std::none_of(c.ice.begin(), c.ice.end(), [&](const Icicle& k) { return std::abs(k.x - x) < 16; })) {
                const double max = rnd(12, kIceMax);
                c.ice.push_back({x, 0, max, 4 + max * .17, rnd(.18, .45)}); // uzunu kalın olur
            }
        }
        for (size_t i = c.ice.size(); i-- > 0;) {
            Icicle& k = c.ice[i];
            const double before = k.len, x = c.rect.left() + k.x;
            k.len = std::min(k.max, k.len + k.rate * dt);
            if (int(before * 2) != int(k.len * 2))
                mark(QRectF(x - 8, c.rect.bottom() - 3, 16, k.len + 6));
            if (k.len >= k.max && m_iceGap <= 0 && within(c.bottom, x) && rnd01() < dt / 60) {
                m_iceGap = rnd(12, 30);
                m_clumps.push_back({{x, c.rect.bottom()}, {0, 0}, k.len * .5, k.w, 0, rnd(-12, 12), k.len, 0, {}});
                mark(QRectF(x - 12, c.rect.bottom() - 4, 24, kIceMax + 8));
                c.ice.erase(c.ice.begin() + long(i));
            }
        }
    }

    // Dökülenler
    std::vector<Clump> shards;
    for (Clump& k : m_clumps) {
        k.v.ry() += kGravity * (k.len > 0 ? 1 : .62) * dt;
        k.v.rx() *= std::exp(-dt * .8);
        k.p += k.v * dt;
        k.rot += k.spin * dt;
        const double r = k.r + k.len + 3;
        const QRectF now(k.p.x() - r, k.p.y() - r, 2 * r, 2 * r);
        mark(k.last.isNull() ? now : k.last.united(now));
        k.last = now;
        if (k.life > 0) {
            k.life -= dt;
            const Ground* below = groundAt(k.p.x(), k.p.y());
            if (k.life <= 0 || (below && k.p.y() > below->y() - 2))
                k.r = -1;
            continue;
        }
        Ground* g = groundAt(k.p.x(), k.p.y());
        if (!g) {
            k.r = -1; // ekranların dışına savruldu
            continue;
        }
        if (k.p.y() + k.len < g->y() - heightAt(k.p.x(), g->y()))
            continue;
        if (k.len > 0) // sarkıt yere çarpınca parçalanır
            for (int i = 0; i < 6; ++i)
                shards.push_back({{k.p.x(), g->y() - 6}, {rnd(-130, 130), rnd(-260, -90)}, 0, rnd(1.4, 2.8), 0, 0, 0, rnd(.3, .6), {}});
        deposit(g->h, k.p.x() - g->area.left(), k.mass, g->cap, 0);
        markGround(*g, k.p.x() - 50, k.p.x() + 50);
        k.r = -1;
    }
    m_clumps.erase(std::remove_if(m_clumps.begin(), m_clumps.end(), [](const Clump& k) { return k.r < 0; }), m_clumps.end());
    m_clumps.insert(m_clumps.end(), shards.begin(), shards.end());

    // Atılan toplar
    std::vector<std::function<void()>> hits;
    for (Ball& b : m_balls) {
        b.t += dt;
        const double t = std::min(b.t, b.sec);
        const QPointF p = b.from + b.v * t + QPointF(0, .5 * kGravity * t * t);
        const double r = b.r + 3;
        const QRectF now(p.x() - r, p.y() - r, 2 * r, 2 * r);
        mark(b.last.isNull() ? now : b.last.united(now));
        b.last = now;
        if (b.t < b.sec)
            continue;
        burst(p, 26, 12, QPointF(b.v.x() * .12, 0), 150);
        if (b.hit)
            hits.push_back(b.hit);
    }
    m_balls.erase(std::remove_if(m_balls.begin(), m_balls.end(), [](const Ball& b) { return b.t >= b.sec; }), m_balls.end());
    for (const auto& f : hits) // en sonda: yeni top atabilir
        f();

    // Yığınlar yavaşça yatışır; sınırın üstündekiler erir
    m_settleT -= dt;
    if (m_settleT <= 0) {
        m_settleT = .5;
        for (Ground& g : m_grounds) {
            int a = -1, b = -1;
            for (int i = 0; i < int(g.h.size()); ++i) {
                float& v = g.h[size_t(i)];
                if (const float most = float(g.cap * m_sky.pile); v > most) {
                    v = std::max(most, v - std::max(.25f, (v - most) * .06f));
                    a = a < 0 ? i : a;
                    b = i;
                }
            }
            if (std::abs(m_sky.lean) > .15) { // zeminde de alçak tepecikler rüzgârla yürür
                const int dir = m_sky.wind > 0 ? 1 : -1, n = int(g.h.size());
                float carry = 0;
                for (int k = 0; k < n; ++k) {
                    float& v = g.h[size_t(dir > 0 ? k : n - 1 - k)];
                    v += carry;
                    carry = std::max(0.f, v - 2) * .10f * float(.55 + .45 * std::sin(k * .045 - m_t * .3));
                    v -= carry;
                }
                g.h[size_t(dir > 0 ? n - 1 : 0)] += std::min(carry, 1.f);
                markGround(g, g.area.left(), g.area.right());
            }
            if (a >= 0) {
                settle(g.h, a - 8, b + 8, 3);
                markGround(g, g.area.left() + a * kC - 40, g.area.left() + b * kC + 40);
            }
        }
        const bool rest = ++m_settles % 6 == 0; // üç saniyede bir bütün kar biraz yumuşar; ayak izleri bir süre kalır
        if (rest)
            for (Ground& g : m_grounds) {
                smoothOut(g.h, .14f);
                markGround(g, g.area.left(), g.area.right());
            }
        for (Cap& c : m_caps) {
            const int n = int(c.h.size());
            bool moved = std::abs(m_sky.lean) > .15;
            for (int i = 0; i < n; ++i) {
                float& v = c.h[size_t(i)];
                if (const float most = float(limit(i, n, kWindowMax, 26)); v > most + .02f) {
                    v = std::max(most, v - std::max(.04f, (v - most) * .05f));
                    moved = true;
                }
            }
            if (moved)
                settle(c.h, 0, n - 1, 1);
            if (rest)
                smoothOut(c.h, .16f);
            if (moved || rest)
                mark(QRectF(c.rect.left() - 4, c.rect.top() - kReach, c.rect.width() + 8, kReach + kLip * 1.8 + 6));
        }
    }
}

// ---------------------------------------------------------------- çizim

void Snow::mark(const QRectF& r)
{
    for (Ground& g : m_grounds)
        if (QRectF(g.area).intersects(r))
            g.dirty.append(r);
}

// Windows'ta saydam pencerenin güncellenen bölgesi tek bir dikdörtgene yuvarlanır. Taneler ekrana dağınık
// olduğundan hepsini birden istemek bütün ekranı yenilemek demek olurdu; her küçük bölge ayrı tazelenir.
void Snow::flush()
{
    for (Ground& g : m_grounds) {
        if (!g.layer->isVisible()) {
            g.dirty.clear();
            continue;
        }
        QVector<QRect> rects;
        for (const QRectF& d : std::as_const(g.dirty)) {
            QRect r = d.toAlignedRect().adjusted(-1, -1, 1, 1);
            for (int i = 0; i < rects.size();) {
                const QRect u = rects[i].united(r);
                const auto area = [](const QRect& q) { return qint64(q.width()) * q.height(); };
                if (area(u) <= area(rects[i]) + area(r) + 2600) { // yakınsa birleştir
                    r = u;
                    rects.removeAt(i);
                    i = 0;
                } else {
                    ++i;
                }
            }
            rects.append(r);
        }
        g.dirty.clear();
        for (const QRect& r : rects)
            g.layer->repaint(r.translated(-g.layer->pos()));
    }
}

// Simgenin tepesindeki kar, resmin gerçek üst hattına oturur: yuvarlak simgede kubbe, klasörde sekmesiyle birlikte
void Snow::paintIcon(QPainter& p, const Perch& k) const
{
    const QRectF all = k.reach();
    const double dpr = p.device()->devicePixelRatioF(), w = k.rect.width();
    const int key = int(k.snow * 24) + 100 * int(m_sky.lean * 6 + 10) + 2000 * int(m_sky.pile * 8) + 40000 * int(dpr * 100);
    if (key != k.imgKey) {
        k.imgKey = key;
        k.img = QImage((all.size() * dpr).toSize() + QSize(1, 1), QImage::Format_ARGB32_Premultiplied);
        k.img.setDevicePixelRatio(dpr);
        k.img.fill(Qt::transparent);
        QVector<float> top = k.top;
        if (top.isEmpty())
            top.fill(.05f, 24);
        const int n = int(top.size());
        const auto column = [&](double x) { return (x - k.rect.left()) / w * n - .5; };
        QPainter q(&k.img);
        q.translate(-all.topLeft());
        const double most = (2 + 6.2 * k.snow) * std::min(1.4, m_sky.pile) * w / 48;
        // Kesintisiz her parça (ör. iki ayrı tepe) kendi karını taşır; yarıdan aşağıdaki çıkıntılar taşımaz
        const float crest = *std::min_element(top.cbegin(), top.cend(), [](float a, float b) { return (a < 0 ? 9 : a) < (b < 0 ? 9 : b); });
        for (int a = 0; a < n;) {
            const auto holds = [&](int i) { return top[i] >= 0 && top[i] < crest + .32f; };
            if (!holds(a)) {
                ++a;
                continue;
            }
            int b = a + 1;
            while (b < n && holds(b) && std::abs(top[b] - top[b - 1]) < .30f)
                ++b;
            const double x0 = k.rect.left() + a * w / n - 1, x1 = k.rect.left() + b * w / n + 1;
            if (x1 - x0 > w * .16) {
                std::vector<float> line;
                for (int i = a; i < b; ++i)
                    line.push_back(top[i] * float(k.rect.height()));
                smoothOut(line, .6f);
                smoothOut(line, .6f);
                SnowPaint::Drift d;
                d.x0 = x0;
                d.x1 = x1;
                d.base = [&, a](double x) { return k.rect.top() + between(line, column(x) - a) + 1.2; };
                d.rise = [&](double x) {
                    const double u = (x - x0) / (x1 - x0), e = clampd(std::min(u, 1 - u) / .30, 0, 1);
                    const double slope = (d.base(x + 5) - d.base(x - 5)) / 10;
                    const double lee = 1 + m_sky.lean * (u - .5) * 1.1;
                    return most * std::pow(e * (2 - e), .62) * lee / (1 + .4 * slope * slope) * (1 + .14 * std::sin(u * 6 + k.seed) + .05 * std::sin(u * 13 + k.seed * 2));
                };
                d.lip = 4.4 * k.snow * w / 48;
                d.seed = k.seed;
                d.glitter = .006;
                SnowPaint::drift(q, all, d);
            }
            a = b;
        }
    }
    p.drawImage(all.topLeft(), k.img);
}

void Snow::paint(QPainter& p, const QRectF& r, const Ground& g) const
{
    for (const Perch& k : m_perches) {
        if (k.snow < .06 || !r.intersects(k.reach()) || k.open.isEmpty())
            continue;
        const QRectF all = k.reach();
        p.save();
        if (k.open.size() > 1 || k.open[0].first > all.left() || k.open[0].second < all.right()) {
            QPainterPath clip; // bir pencere simgenin yarısını örtüyor
            for (const auto& s : k.open)
                clip.addRect(QRectF(s.first, all.top(), s.second - s.first, all.height()));
            p.setClipPath(clip, Qt::IntersectClip);
        }
        paintIcon(p, k);
        if (k.seed % 6 == 0 && k.snow > .35) { // bazıları şapkasını da takmış
            const qsizetype at = k.top.size() * 7 / 10;
            const double down = k.top.isEmpty() || k.top[at] < 0 ? 0 : clampd(double(k.top[at]), 0, .4) * k.rect.height();
            p.translate(k.rect.center().x() + k.rect.width() * .20, k.rect.top() + down - 2 - 5 * k.snow);
            p.rotate(14);
            const double s = k.rect.width() / 48 * .27 * std::min(1.0, (k.snow - .35) * 4);
            p.scale(s, s);
            Sculpt::sculpt(p, Sculpt::Part::Santa);
            p.translate(Sculpt::kHatTip[0], Sculpt::kHatTip[1]);
            Sculpt::sculpt(p, Sculpt::Part::Pompom);
        }
        p.restore();
    }
    const double glitter = .0025 + .012 * m_sky.frost;
    // Alttaki pencereden üsttekine: karlar da pencereler gibi örtüşür
    for (size_t ci = m_caps.size(); ci-- > 0;) {
        const Cap& c = m_caps[ci];
        if (r.right() < c.rect.left() - 6 || r.left() > c.rect.right() + 6)
            continue;
        if (c.frost > .02 && r.intersects(c.rect)) {
            p.save();
            p.setClipRegion(c.seenArea, Qt::IntersectClip);
            SnowPaint::frost(p, c.rect, r, std::ceil(c.frost * 12) / 12, int(c.hwnd % 97));
            p.restore();
        }
        if (r.bottom() > c.rect.bottom() - 4 && r.top() < c.rect.bottom() + kIceMax + 4)
            for (const Icicle& k : c.ice) {
                const double x = c.rect.left() + k.x;
                if (x > r.left() - 10 && x < r.right() + 10 && within(c.bottom, x))
                    SnowPaint::icicle(p, {x, c.rect.bottom()}, std::min(k.w, 2 + k.len * .5), k.len);
            }
        if (r.bottom() > c.rect.top() - kReach && r.top() < c.rect.top() + kLip * 1.8 + 7)
            for (const auto& s : c.top) {
                SnowPaint::Drift d;
                d.x0 = s.first <= c.rect.left() + 1 ? s.first - 2 : s.first; // uçlarda hafifçe taşar
                d.x1 = s.second >= c.rect.right() - 1 ? s.second + 2 : s.second;
                d.base = [&](double) { return c.rect.top() + .5; };
                d.rise = [&](double x) {
                    const double in = std::min(x - c.rect.left(), c.rect.right() - x) + 2;
                    return between(c.h, (x - c.rect.left()) / kC) * std::min(1.0, std::sqrt(std::max(0.0, in) / 7));
                };
                d.lip = kLip;
                d.seed = int(c.hwnd % 251);
                d.glitter = glitter;
                SnowPaint::drift(p, r, d);
            }
    }
    if (r.bottom() > g.y() - 46) {
        SnowPaint::Drift d;
        d.x0 = g.area.left();
        d.x1 = g.area.right() + 1;
        d.base = [&](double) { return g.y(); };
        d.rise = [&](double x) { return between(g.h, (x - g.area.left()) / kC); };
        d.lip = kLip * .6;
        d.glitter = glitter;
        SnowPaint::drift(p, r, d);
    }

    for (const Puff& k : m_puffs)
        if (r.intersects(k.last)) {
            const double u = k.t / k.life;
            SnowPaint::puff(p, k.p, k.r * 1.7, k.r * .5, k.alpha * std::min(1.0, u * 5) * (1 - u));
        }
    for (const Clump& k : m_clumps) {
        if (!r.intersects(k.last))
            continue;
        if (k.len > 0) {
            p.save();
            p.translate(k.p);
            p.rotate(k.rot);
            SnowPaint::icicle(p, {0, 0}, k.r, k.len);
            p.restore();
            continue;
        }
        const double a = k.life > 0 ? std::min(1.0, k.life * 3) : 1;
        QRadialGradient c(k.p - QPointF(k.r * .3, k.r * .4), k.r * 1.6);
        c.setColorAt(0, QColor(255, 255, 255, int(250 * a)));
        c.setColorAt(1, QColor(kSnowLo.red(), kSnowLo.green(), kSnowLo.blue(), int(245 * a)));
        p.setPen(QPen(QColor(kEdge.red(), kEdge.green(), kEdge.blue(), int(110 * a)), .6));
        p.setBrush(c);
        p.drawEllipse(k.p, k.r, k.r * .88);
    }
    for (const Ball& b : m_balls) {
        const QPointF c = b.last.center();
        QRadialGradient bg(c - QPointF(b.r * .3, b.r * .4), b.r * 1.6);
        bg.setColorAt(0, Qt::white);
        bg.setColorAt(1, kSnowLo);
        p.setPen(QPen(kEdge, 1));
        p.setBrush(bg);
        p.drawEllipse(c, b.r, b.r);
    }
    for (const Glint& k : m_glints)
        if (r.contains(k.p) || r.intersects(QRectF(k.p.x() - 7, k.p.y() - 7, 14, 14))) {
            const double u = std::sin(kPi * k.t / k.life);
            SnowPaint::glint(p, k.p, k.size * (.5 + .5 * u), u);
        }
    for (const Flake& f : m_flakes) {
        if (f.last.isNull() || !r.intersects(f.last))
            continue;
        const QPointF at = f.last.center();
        if (f.depth == Depth::Crystal)
            SnowPaint::crystal(p, at, f.r, f.alpha, f.ph * f.spin, .55 + .45 * std::abs(std::cos(f.ph * .8)), int(f.spin + 60));
        else if (f.along.isNull())
            SnowPaint::dot(p, at, f.r, f.alpha, f.depth == Depth::Front ? SnowPaint::Dot::Near : SnowPaint::Dot::Soft);
        else if (f.depth == Depth::Front)
            SnowPaint::puff(p, at, f.r * 1.6 + std::abs(f.along.x()) * .5, f.r * 1.5, f.alpha * 1.2);
        else
            SnowPaint::streak(p, at, f.along, f.r * 1.15, f.alpha);
    }
}
