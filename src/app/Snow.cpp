#include "Snow.h"
#include "Sculpt.h"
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

// Birikme sınırı hafifçe dalgalıdır: dolunca cetvelle çizilmiş gibi düz durmasın
double roll(int i)
{
    return .8 + .13 * std::sin(i * .061 + 1.3) + .07 * std::sin(i * .173);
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

// Sütunların [i0, i1] arasını kabarık bir şerit olarak çizer; y zeminin yüksekliği.
void paintBand(QPainter& p, const std::vector<float>& h, int i0, int i1, double x0, double y, double sink)
{
    i0 = std::max(i0, 0);
    i1 = std::min(i1, int(h.size()) - 1);
    float peak = 0;
    for (int i = i0; i <= i1; ++i)
        peak = std::max(peak, h[size_t(i)]);
    if (i1 <= i0 || peak < .4f)
        return;
    QPainterPath line;
    line.moveTo(x0 + i0 * kC, y - h[size_t(i0)]);
    for (int i = i0 + 1; i <= i1; ++i)
        line.lineTo(x0 + i * kC, y - h[size_t(i)]);
    QPainterPath body = line;
    body.lineTo(x0 + i1 * kC, y + sink);
    body.lineTo(x0 + i0 * kC, y + sink);
    body.closeSubpath();
    QLinearGradient g(0, y - 12, 0, y + 1);
    g.setColorAt(0, Qt::white);
    g.setColorAt(.5, QColor(0xF3, 0xF8, 0xFE));
    g.setColorAt(1, kSnowLo);
    p.fillPath(body, g);
    p.strokePath(line, QPen(kEdge, 1, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin)); // beyaz pencerede de seçilsin
}

void paintIcicle(QPainter& p, QPointF top, double w, double len)
{
    if (len < 2)
        return;
    QPainterPath path;
    path.moveTo(top + QPointF(-w / 2, -1));
    path.cubicTo(top + QPointF(-w * .42, len * .35), top + QPointF(-w * .12, len * .6), top + QPointF(0, len));
    path.cubicTo(top + QPointF(w * .2, len * .6), top + QPointF(w * .36, len * .3), top + QPointF(w / 2, -1));
    path.closeSubpath();
    QLinearGradient g(top.x() - w / 2, 0, top.x() + w / 2, 0);
    g.setColorAt(0, QColor(0xF4, 0xFB, 0xFF, 235));
    g.setColorAt(.45, QColor(0xB9, 0xDD, 0xF8, 215));
    g.setColorAt(1, QColor(0x86, 0xB4, 0xE0, 225));
    p.fillPath(path, g);
    p.strokePath(path, QPen(QColor(0x5E, 0x8A, 0xBA, 170), .9));
    p.setPen(QPen(QColor(255, 255, 255, 210), 1));
    p.drawLine(top + QPointF(-w * .16, 1), top + QPointF(-w * .06, len * .5));
}

// Simgenin tepesine oturan kar: üstü kabarık, altı akmış gibi dalgalı. Simgeler farklı biçimlerde olduğu için
// köşelere kadar uzanmaz.
void paintIconCap(QPainter& p, const QRectF& icon, double k, int seed)
{
    if (k < .06)
        return;
    const double w = icon.width() * (.30 + .17 * std::sqrt(k)), h = (2 + 7.5 * k) * icon.width() / 48, cx = icon.center().x(), y = icon.top() + 2.5;
    const auto r = [seed](int i) { return .5 + .5 * std::sin(seed * 12.9898 + i * 78.233); };
    QPainterPath top;
    top.moveTo(cx - w, y + 2);
    top.cubicTo(cx - w * 1.02, y - h * .55, cx - w * (.62 - .2 * r(1)), y - h * (.9 + .2 * r(2)), cx - w * .12, y - h);
    top.cubicTo(cx + w * (.3 + .2 * r(3)), y - h * (1.12 - .2 * r(4)), cx + w * 1.02, y - h * .6, cx + w, y + 2);
    QPainterPath body = top;
    constexpr int kDrips = 5;
    for (int i = 0; i < kDrips; ++i) {
        const double x0 = cx + w - 2 * w * i / kDrips, x1 = cx + w - 2 * w * (i + 1) / kDrips;
        body.quadTo((x0 + x1) / 2, y + 2 + (2.5 + 7 * r(5 + i)) * k * icon.width() / 48 * 1.6, x1, y + 2);
    }
    body.closeSubpath();
    QLinearGradient g(0, y - h, 0, y + 6);
    g.setColorAt(0, Qt::white);
    g.setColorAt(.6, QColor(0xF1, 0xF7, 0xFE));
    g.setColorAt(1, kSnowLo);
    p.fillPath(body, g);
    p.strokePath(body, QPen(QColor(kEdge.red(), kEdge.green(), kEdge.blue(), 190), .9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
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
        setGeometry(QRect(area.left() + 1, area.top() + 2, area.width() - 2, area.height() - 2));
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
    if (on)
        syncScreens();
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
        const int n = std::clamp(int(double(a.width()) * a.height() / 52000), 10, 60);
        for (int i = 0; i < n; ++i)
            m_flakes.push_back(newFlake(int(m_grounds.size()) - 1, true));
    }
    for (Ground& g : m_grounds)
        g.layer->setVisible(m_shown);
}

Snow::Flake Snow::newFlake(int gi, bool anywhere) const
{
    const QRect& a = m_grounds[size_t(gi)].area;
    const double r = rnd(1.2, 3.1);
    return {gi, rnd(a.left() + 4, a.right() - 4), anywhere ? rnd(a.top(), a.bottom() - 20) : a.top() - 4.0, 16 + r * 11 + rnd(-4, 6), r,
            rnd(0, 6.3), rnd(4, 14), {}};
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
        } else if (r.size() != it->rect.size()) {
            // Yalnızca boyutu değişti: kısalan kısımdaki kar, alt kenar oynadıysa sarkıtlar düşer
            if (r.right() < it->rect.right())
                shed(*it, r.right(), it->rect.right(), false);
            if (std::abs(r.bottom() - it->rect.bottom()) > 1 || r.right() < it->rect.right())
                shed(*it, 0, 0, true);
            mark(QRectF(it->rect.left() - 4, it->rect.top() - kWindowMax - 4, it->rect.width() + 8, kWindowMax + 10));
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
            mark(QRectF(r.left() - 4, r.top() - kWindowMax - 4, r.width() + 8, kWindowMax + 10));
            mark(QRectF(r.left() - 4, r.bottom() - 4, r.width() + 8, kIceMax + 10));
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

void Snow::setIcons(const QVector<QRectF>& icons)
{
    if (!m_on)
        return;
    std::vector<Perch> next;
    for (const QRectF& r : icons) {
        const auto same = std::find_if(m_perches.begin(), m_perches.end(), [&](const Perch& k) {
            return std::abs(k.rect.left() - r.left()) < 2 && std::abs(k.rect.top() - r.top()) < 2 && std::abs(k.rect.width() - r.width()) < 2;
        });
        if (same != m_perches.end()) {
            next.push_back(std::move(*same));
            m_perches.erase(same);
        } else {
            Perch k;
            k.rect = r;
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
    mark(QRectF(c.rect.left() - 4, c.rect.top() - kWindowMax - 4, c.rect.width() + 8, kWindowMax + 10));
    mark(QRectF(c.rect.left() - 4, c.rect.bottom() - 4, c.rect.width() + 8, kIceMax + 10));
}

// ---------------------------------------------------------------- birikme

void Snow::deposit(std::vector<float>& h, double pos, double mass, double cap, double taper)
{
    // Küçük bir tümsek olarak düşer, dik kalırsa yana kayar
    const int n = int(h.size()), c = int(std::lround(pos / kC)), w = std::clamp(int(1 + mass / 7), 2, 14);
    double sum = 0;
    for (int i = -w; i <= w; ++i)
        sum += 1 + std::cos(kPi * i / (w + 1));
    for (int i = -w; i <= w; ++i) {
        const int k = std::clamp(c + i, 0, n - 1);
        const double edge = (taper > 0 ? rim(std::min(k, n - 1 - k) * kC, taper) : 1) * (cap <= kGroundMax ? roll(k) : 1);
        float& v = h[size_t(k)];
        if (v < cap * edge)
            v = float(std::min(cap * edge, v + mass * (1 + std::cos(kPi * i / (w + 1))) / sum));
    }
    settle(h, c - w - 6, c + w + 6, 2);
}

void Snow::markGround(Ground& g, double x0, double x1)
{
    g.dirty.append(QRectF(x0 - 30, g.y() - 40, x1 - x0 + 60, 42));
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
        mark(QRectF(x0 - 8, y - kWindowMax - 4, x1 - x0 + 16, kWindowMax + 8));
        return;
    }
}

void Snow::fill(double k)
{
    for (Ground& g : m_grounds) {
        for (size_t i = 0; i < g.h.size(); ++i)
            g.h[i] = float(g.cap * k * roll(int(i)));
        markGround(g, g.area.left(), g.area.right());
    }
    for (Cap& c : m_caps) {
        const int n = int(c.h.size());
        for (int i = 0; i < n; ++i) {
            c.h[size_t(i)] = float(kWindowMax * k * rim(std::min(i, n - 1 - i) * kC, 26) * roll(i));
        }
        c.ice.clear();
        for (double x = rnd(14, 60); x < c.rect.width() - 14; x += rnd(24, 90)) {
            const double max = rnd(12, kIceMax);
            c.ice.push_back({x, max * k, max, 4 + max * .17, rnd(.18, .45)});
        }
        c.still = 10;
        mark(c.rect.adjusted(-6, -kWindowMax - 6, 6, kIceMax + 8));
    }
    for (Perch& p : m_perches) {
        p.snow = std::max(p.snow, k * rnd(.75, 1.1));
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
    // Yağış saniyede 20 kare; bir şey dökülüyor ya da uçuyorsa 40
    m_acc += std::min(dt, .1);
    const double frame = m_clumps.empty() && m_balls.empty() ? 1.0 / 20 : 1.0 / 40;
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
    // Taneler
    for (Flake& f : m_flakes) {
        const double prev = f.y;
        f.y += f.v * dt;
        f.ph += dt * .9;
        const double x = f.x + std::sin(f.ph) * f.sway;
        Ground& g = m_grounds[size_t(f.g)];
        bool landed = false;
        for (Cap& c : m_caps) {
            if (x < c.rect.left() + 3 || x > c.rect.right() - 3)
                continue;
            const double top = c.rect.top() - c.h[size_t(std::clamp(int((x - c.rect.left()) / kC), 0, int(c.h.size()) - 1))];
            if (prev > top || f.y < top || !within(c.top, x))
                continue;
            if (c.still > 1) {
                deposit(c.h, x - c.rect.left(), rnd(7, 13), kWindowMax, 26);
                mark(QRectF(x - 46, c.rect.top() - kWindowMax - 4, 92, kWindowMax + 8));
            }
            landed = true;
            break;
        }
        for (Perch& k : m_perches) {
            if (landed)
                break;
            const double top = k.rect.top() + 1 - 7 * k.snow;
            if (std::abs(x - k.rect.center().x()) > k.rect.width() * .42 || prev > top || f.y < top || !within(k.open, x))
                continue;
            k.snow = std::min(1.0, k.snow + rnd(.10, .18));
            mark(k.reach());
            landed = true;
        }
        if (!landed && f.y >= g.y() - heightAt(x, g.y())) {
            deposit(g.h, x - g.area.left(), rnd(9, 16), g.cap, 0); // Gardi bol bol oynadığı için bol bol da birikir
            markGround(g, x - 20, x + 20);
            landed = true;
        }
        const double r = f.r + 1.5;
        QRectF now(x - r, f.y - r, 2 * r, 2 * r);
        g.dirty.append(f.last.isNull() ? now : f.last.united(now));
        f.last = now;
        if (landed) {
            const int gi = f.g;
            f = newFlake(gi, false);
        }
    }

    // Simgeler küçük olduğu için tanelerin dışında kendiliğinden de yavaşça dolar
    for (Perch& k : m_perches) {
        if (k.snow >= 1 || !within(k.open, k.rect.center().x()))
            continue;
        const double before = k.snow;
        k.snow = std::min(1.0, k.snow + dt / 260);
        if (int(before * 24) != int(k.snow * 24))
            mark(k.reach());
    }

    // Sarkıtlar: yavaşça uzar, büyüyen ara ara kopar
    m_iceGap -= dt;
    for (Cap& c : m_caps) {
        c.still += dt;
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
                if (v > g.cap) {
                    v = std::max(float(g.cap), v - std::max(.25f, (v - float(g.cap)) * .06f));
                    a = a < 0 ? i : a;
                    b = i;
                }
            }
            if (a >= 0) {
                settle(g.h, a - 8, b + 8, 3);
                markGround(g, g.area.left() + a * kC - 40, g.area.left() + b * kC + 40);
            }
        }
        if (++m_settles % 6 == 0) { // üç saniyede bir bütün kar biraz yumuşar
            for (Ground& g : m_grounds) {
                smoothOut(g.h, .35f);
                markGround(g, g.area.left(), g.area.right());
            }
            for (Cap& c : m_caps) {
                smoothOut(c.h, .3f);
                mark(QRectF(c.rect.left(), c.rect.top() - kWindowMax - 3, c.rect.width(), kWindowMax + 5));
            }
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
                if (area(u) <= area(rects[i]) + area(r) + 900) { // yakınsa birleştir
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
        paintIconCap(p, k.rect, k.snow, k.seed);
        if (k.seed % 6 == 0 && k.snow > .35) { // bazıları şapkasını da takmış
            p.translate(k.rect.center().x() + k.rect.width() * .20, k.rect.top() - 1 - 5 * k.snow);
            p.rotate(14);
            const double s = k.rect.width() / 48 * .23 * std::min(1.0, (k.snow - .35) * 4);
            p.scale(s, s);
            Sculpt::sculpt(p, Sculpt::Part::Santa);
            p.translate(61, -25);
            Sculpt::sculpt(p, Sculpt::Part::Pompom);
        }
        p.restore();
    }
    for (const Cap& c : m_caps) {
        if (r.right() < c.rect.left() - 4 || r.left() > c.rect.right() + 4)
            continue;
        if (r.bottom() > c.rect.bottom() - 4 && r.top() < c.rect.bottom() + kIceMax + 4)
            for (const Icicle& k : c.ice) {
                const double x = c.rect.left() + k.x;
                if (x > r.left() - 10 && x < r.right() + 10 && within(c.bottom, x))
                    paintIcicle(p, {x, c.rect.bottom()}, std::min(k.w, 2 + k.len * .5), k.len);
            }
        if (r.bottom() > c.rect.top() - kWindowMax - 4 && r.top() < c.rect.top() + 6)
            for (const auto& s : c.top) {
                const double a = std::max(s.first, r.left() - kC), b = std::min(s.second, r.right() + kC);
                if (b > a)
                    paintBand(p, c.h, int((a - c.rect.left()) / kC), int(std::ceil((b - c.rect.left()) / kC)), c.rect.left(), c.rect.top(), 1.5);
            }
    }
    if (r.bottom() > g.y() - 40)
        paintBand(p, g.h, int((r.left() - g.area.left()) / kC) - 1, int((r.right() - g.area.left()) / kC) + 2, g.area.left(), g.y(), 2);

    for (const Clump& k : m_clumps) {
        if (!r.intersects(k.last))
            continue;
        if (k.len > 0) {
            p.save();
            p.translate(k.p);
            p.rotate(k.rot);
            paintIcicle(p, {0, 0}, k.r, k.len);
            p.restore();
            continue;
        }
        const double a = k.life > 0 ? std::min(1.0, k.life * 3) : 1;
        p.setPen(QPen(QColor(kEdge.red(), kEdge.green(), kEdge.blue(), int(190 * a)), .8));
        p.setBrush(QColor(255, 255, 255, int(245 * a)));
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
    for (const Flake& f : m_flakes) {
        if (f.last.isNull() || !r.intersects(f.last))
            continue;
        // İnce, mavimsi kenarı sayesinde beyaz sayfanın üstünde de belli belirsiz seçilir
        p.setPen(QPen(QColor(120, 152, 190, 90), .8));
        p.setBrush(QColor(255, 255, 255, 215));
        p.drawEllipse(f.last.center(), f.r, f.r);
    }
}
