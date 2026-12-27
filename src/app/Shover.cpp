#include "Shover.h"
#include "WinSys.h"

#include <algorithm>

namespace {
constexpr double kPatience = 5;  // oyun bu kadar susarsa beklenmez
constexpr double kHeave = .3, kShove = .7;
constexpr double kSettle = 1;    // yavaş uygulama son isteği bu sürede yerine getirir

double smooth(double t)
{
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3 - 2 * t);
}
} // namespace

Shover::Shover(const Layout::World& w, const QVector<Layout::Place>& places, int room, bool unreal)
    : m_unreal(unreal)
{
    for (const Layout::Place& p : places) {
        const Layout::Window& x = w.windows[p.window];
        Item it;
        it.path = Layout::path(x.frame, p.frame, w.screens[x.screen].work, room);
        it.shadow = x.shadow;
        it.before = {x.id, x.thread, x.frame.marginsAdded(x.shadow), x.normal, x.zoomed, {}, {}, {}};
        it.rank = p.window;
        m_items.append(it);
    }
    std::sort(m_items.begin(), m_items.end(), [](const Item& a, const Item& b) {
        const int ya = a.path.to.bottom(), yb = b.path.to.bottom();
        return std::abs(ya - yb) > 20 ? ya > yb : a.path.to.x() < b.path.to.x();
    });
}

void Shover::drive(int i, double heave, double shove)
{
    if (m_alone)
        return;
    Item& it = m_items[i];
    it.heave = std::max(it.heave, std::clamp(heave, 0.0, 1.0));
    it.shove = std::max(it.shove, std::clamp(shove, 0.0, 1.0));
    m_quiet = 0;
}

void Shover::finish()
{
    for (Item& it : m_items) {
        const bool there = it.heave >= 1 && it.shove >= 1 && it.before.sent.isValid();
        it.heave = it.shove = 1;
        if (!it.lost && !there)
            send(it, true);
    }
}

void Shover::send(Item& it, bool last)
{
    const QRect f = it.path.at(it.heave, it.shove);
    if (m_unreal || (f == it.sent && !last))
        return;
    const auto s = DeskSys::spot(it.before.id, it.before.thread);
    if (!s || DeskSys::held(it.before.id) || (s->zoomed && (!it.before.zoomed || it.down))) { // sen karıştın
        it.lost = true;
        return;
    }
    it.down = !s->zoomed;
    const QRect outer = f.marginsAdded(it.shadow);
    if (s->zoomed && it.before.sent.isEmpty()) {
        it.above = aboveNow(it);
        it.front = WinSys::foregroundWindow() == it.before.id;
        DeskSys::unzoom(it.before.id, outer, it.above);
    } else {
        if (!s->zoomed)
            it.shadow = s->shadow; // ekranı kaplarken başkaydı
        // Yavaş uygulamanın önüne istek yığılmaz: öncekini yerine getirene ya da biraz geçene dek beklenir
        if (!last && s->outer != it.before.sent && it.since < .1)
            return;
        const QRect to = f.marginsAdded(it.shadow);
        DeskSys::move(it.before.id, to, last || to.size() != s->outer.size());
    }
    it.before.sent = f.marginsAdded(it.shadow);
    it.sent = f;
    it.since = 0;
}

// Sıra tam indirirken okunur ki oyun sürerken öne getirdiğin pencere de sayılsın. Yalnızca öne geçmesine bizim yol
// açtığımız, daha düzelmemiş pencerelerin yeri dizmeden önceki sıradan bilinir.
QVector<quintptr> Shover::aboveNow(const Item& it) const
{
    QVector<quintptr> out = Layout::aboveOf(DeskSys::order(), it.before.id);
    for (const Item& o : m_items)
        if (!o.above.isEmpty() && o.before.id != it.before.id) {
            out.removeAll(o.before.id);
            if (o.rank < it.rank)
                out.append(o.before.id);
        }
    return out;
}

void Shover::tuck(Item& it)
{
    const auto s = DeskSys::spot(it.before.id, it.before.thread);
    if (s && s->zoomed)
        return; // daha inmedi
    if (!s || (!it.front && WinSys::foregroundWindow() == it.before.id) || DeskSys::tuck(it.before.id, it.above)) // ona sen geçtiysen önde kalır
        it.above.clear();
}

void Shover::tick(double dt)
{
    if ((m_tuckT -= dt) <= 0) {
        m_tuckT = .05;
        for (Item& it : m_items)
            if (!it.above.isEmpty() && !it.lost)
                tuck(it);
    }
    if ((m_quiet += dt) > kPatience)
        m_alone = true;
    bool all = true;
    for (Item& it : m_items) {
        if (it.lost)
            continue;
        it.since += dt;
        if (m_alone && it.shove < 1) { // oyunun bıraktığı yerden
            it.selfT += dt;
            if (it.heave < 1)
                it.heave = std::max(it.heave, smooth(it.selfT / kHeave));
            else
                it.shove = std::max(it.shove, smooth((it.selfT - kHeave) / kShove));
        }
        if (it.heave <= 0)
            all = false;
        else if (it.heave < 1 || it.shove < 1)
            all = false, send(it, false);
        else if (it.path.to != it.sent)
            send(it, true);
    }
    if (!all || !moving())
        return;
    m_after += dt;
    for (Item& it : m_items) {
        const auto s = it.lost || m_unreal ? std::nullopt : DeskSys::spot(it.before.id, it.before.thread);
        if (!s)
            continue;
        if (!s->zoomed && s->shadow != it.shadow) // indikten sonra kenarlığı belli oldu
            send(it, true);
        it.before.owed = it.above;
        it.before.now = s->outer; // en küçük boyuna takılan istenenden büyük kalır: yeri, durduğu yerdir
    }
}

bool Shover::moving() const
{
    return m_after < kSettle;
}

QVector<DeskSys::Before> Shover::undo() const
{
    QVector<DeskSys::Before> out;
    for (const Item& it : m_items)
        if (!it.lost && !m_unreal && it.before.sent.isValid())
            out.append(it.before);
    return out;
}
