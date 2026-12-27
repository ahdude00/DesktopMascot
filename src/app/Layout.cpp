#include "Layout.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace {

using Counts = std::vector<int>; // her sütunda (dikey ekranda her satırda) kaç pencere

double area(const QRect& r) { return r.isEmpty() ? 0 : double(r.width()) * r.height(); }

bool overlaps(const QRect& a, const QRect& b)
{
    return area(a.intersected(b)) > .2 * std::min(area(a), area(b));
}

// Uzunluğu eşit böler; eşit payı yetmeyen kendi en küçüğünü alır, kalanı ötekiler paylaşır. Sığmıyorsa boş döner.
std::vector<int> split(int total, int gap, const std::vector<int>& least)
{
    const int n = int(least.size());
    int left = total - gap * (n - 1), open = n;
    std::vector<int> out(size_t(n), -1);
    for (bool again = true; again;) {
        again = false;
        for (size_t i = 0; i < out.size(); ++i)
            if (out[i] < 0 && least[i] > left / std::max(1, open)) {
                out[i] = least[i];
                left -= least[i];
                --open;
                again = true;
            }
    }
    if (left < 0)
        return {};
    for (int& v : out)
        if (v < 0) {
            v = left / open;
            left -= v;
            --open;
        }
    return out;
}

// Biçimleri dene: en çok kullanılabilir olan önce
std::vector<Counts> shapes(int n, double aspect)
{
    if (n == 2)
        return {{1, 1}, {2}};
    const bool wide = aspect > 2.1;
    if (n == 3)
        return wide ? std::vector<Counts>{{1, 1, 1}, {1, 2}, {2, 1}} : std::vector<Counts>{{1, 2}, {2, 1}, {1, 1, 1}, {3}};
    return wide ? std::vector<Counts>{{1, 1, 1, 1}, {1, 2, 1}, {2, 2}} : std::vector<Counts>{{2, 2}, {1, 3}, {3, 1}, {1, 2, 1}};
}

QRect flipped(const QRect& r) { return {r.y(), r.x(), r.height(), r.width()}; }

// order[k]: k. hücreye giden pencere. Sığmazsa boş döner.
std::vector<QRect> cells(QRect work, bool tall, const Counts& shape, const std::vector<QSize>& least, const std::vector<int>& order, int gap)
{
    if (tall)
        work = flipped(work);
    const auto across = [&](int i) { return tall ? least[size_t(i)].height() : least[size_t(i)].width(); };
    const auto along = [&](int i) { return tall ? least[size_t(i)].width() : least[size_t(i)].height(); };
    std::vector<int> widths;
    size_t k = 0;
    for (int n : shape) {
        int w = 0;
        for (int j = 0; j < n; ++j)
            w = std::max(w, across(order[k++]));
        widths.push_back(w);
    }
    widths = split(work.width(), gap, widths);
    std::vector<QRect> out;
    k = 0;
    int x = work.left();
    for (size_t c = 0; c < widths.size(); ++c) {
        std::vector<int> heights;
        for (int j = 0; j < shape[c]; ++j)
            heights.push_back(along(order[k++]));
        heights = split(work.height(), gap, heights);
        if (heights.empty())
            return {};
        int y = work.top();
        for (int h : heights) {
            const QRect r(x, y, widths[c], h);
            out.push_back(tall ? flipped(r) : r);
            y += h + gap;
        }
        x += widths[c] + gap;
    }
    return out;
}

double distance(const QRect& a, const QRect& b)
{
    return std::hypot(a.left() + a.right() - b.left() - b.right(), a.top() + a.bottom() - b.top() - b.bottom()) / 2.0;
}

} // namespace

namespace Layout {

int messy(const World& w, int atLeast)
{
    for (int s = 0; s < int(w.screens.size()); ++s) {
        const double work = area(w.screens[s].work);
        QVector<QRect> seen;
        bool full = false;
        for (const Window& x : w.windows) {
            if (x.screen != s)
                continue;
            full = full || x.full;
            if (x.movable)
                seen.append(x.frame);
            if (x.zoomed || area(x.frame) >= .85 * work)
                break; // altındakiler görünmüyor
        }
        const auto crowded = std::count_if(seen.begin(), seen.end(), [&](const QRect& a) {
            return std::any_of(seen.begin(), seen.end(), [&](const QRect& b) { return &a != &b && overlaps(a, b); });
        });
        if (!full && crowded >= atLeast)
            return s;
    }
    return -1;
}

QVector<Place> plan(const World& w, int screen, int most)
{
    if (screen < 0 || screen >= w.screens.size())
        return {};
    if (std::any_of(w.windows.begin(), w.windows.end(), [screen](const Window& x) { return x.screen == screen && x.full; }))
        return {};
    const Screen& s = w.screens[screen];
    const int gap = int(std::lround(8 * s.scale));
    const QRect work = s.work.adjusted(gap, gap, -gap, -gap);
    const QSize tiny(int(320 * s.scale), int(220 * s.scale)); // bundan küçüğü kullanışsızdır
    std::vector<int> pick;
    std::vector<QSize> least;
    for (int i = 0; i < int(w.windows.size()) && int(pick.size()) < most; ++i) {
        const Window& x = w.windows[i];
        const QSize need = x.least.expandedTo(tiny);
        if (x.screen != screen || !x.movable || need.width() > work.width() || need.height() > work.height())
            continue;
        pick.push_back(i);
        least.push_back(need);
    }

    const bool tall = work.height() > work.width();
    const double aspect = double(std::max(work.width(), work.height())) / std::max(1, std::min(work.width(), work.height()));
    for (; pick.size() >= 2; pick.pop_back(), least.pop_back()) { // sığmazsa en eskisi bırakılır
        const int n = int(pick.size());
        double best = 1e18;
        std::vector<QRect> chosen;
        std::vector<int> who;
        double fuss = 0; // sırası sonra gelen biçim ancak daha az taşıyorsa seçilir
        for (const Counts& shape : shapes(n, aspect)) {
            std::vector<int> order(size_t(n), 0);
            std::iota(order.begin(), order.end(), 0);
            do {
                const std::vector<QRect> at = cells(work, tall, shape, least, order, gap);
                if (at.empty())
                    continue;
                double cost = fuss, room = 0, mine = 0;
                for (size_t k = 0; k < at.size(); ++k) {
                    const int i = order[k];
                    cost += distance(w.windows[pick[size_t(i)]].frame, at[k]) / std::hypot(work.width(), work.height());
                    room = std::max(room, area(at[k]));
                    if (i == 0)
                        mine = area(at[k]);
                }
                cost += room > mine * 1.2 ? .5 : 0; // büyük yer, en son kullanılanındır
                if (cost < best) {
                    best = cost;
                    chosen = at;
                    who = order;
                }
            } while (std::next_permutation(order.begin(), order.end()));
            fuss += shape.size() == 1 || n == 4 ? 3 : .6;
        }
        if (chosen.empty())
            continue;
        QVector<Place> out;
        for (size_t k = 0; k < chosen.size(); ++k) {
            const int i = pick[size_t(who[k])];
            QRect r = chosen[k];
            const QSize top = w.windows[i].most;
            if (!top.isEmpty() && (top.width() < r.width() || top.height() < r.height())) { // yerini dolduramaz: ortasında durur
                const QSize fit = r.size().boundedTo(top);
                r = QRect(r.left() + (r.width() - fit.width()) / 2, r.top() + (r.height() - fit.height()) / 2, fit.width(), fit.height());
            }
            out.append({i, r});
        }
        return out;
    }
    return {};
}

QRect Path::at(double heave, double shove) const
{
    const auto mix = [](const QRect& a, const QRect& b, double k) {
        const auto m = [k](int u, int v) { return int(std::lround(u + (v - u) * k)); };
        return QRect(m(a.x(), b.x()), m(a.y(), b.y()), m(a.width(), b.width()), m(a.height(), b.height()));
    };
    return shove > 0 ? mix(mid, to, shove) : mix(from, mid, heave);
}

double Path::edge(double heave, double shove) const
{
    const QRect r = at(heave, shove);
    return dir > 0 ? r.x() : r.x() + r.width();
}

Path path(const QRect& from, const QRect& to, const QRect& work, int room)
{
    Path p{from, to, to, 1};
    const int right = to.x() + to.width();
    const int l = std::max(from.x(), work.x() + room);                                 // soldan itilirse başlayacağı yer
    const int r = std::min(from.x() + from.width(), work.x() + work.width() - room);   // sağdan
    const int goRight = to.x() - l, goLeft = r - right;
    const int nudge = std::max(1, room / 4);
    if (std::max(goRight, goLeft) >= nudge) {
        p.dir = goRight >= goLeft ? 1 : -1;
        p.mid.moveLeft(p.dir > 0 ? l : r - to.width());
    } else { // zaten yerinde sayılır: yer olan yandan hafifçe dayanır
        p.dir = to.x() - work.x() >= work.x() + work.width() - right ? 1 : -1;
        p.mid.moveLeft(to.x() - p.dir * nudge);
    }
    return p;
}

QVector<quintptr> aboveOf(const QVector<quintptr>& order, quintptr id)
{
    return order.mid(0, std::max(qsizetype(0), qsizetype(order.indexOf(id))));
}

quintptr behind(const QVector<quintptr>& order, const QVector<quintptr>& above, const QVector<quintptr>& group)
{
    qsizetype low = -1;
    for (qsizetype i = 0; i < order.size(); ++i)
        if (above.contains(order[i]) && !group.contains(order[i]))
            low = i;
    return low > order.indexOf(group.last()) ? order[low] : 0;
}

} // namespace Layout
