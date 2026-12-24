#include "Mind.h"
#include "Util.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace {

constexpr double kFreeAfter = 20; // bu kadar saniye girdi yoksa mola vermişsindir

struct ActInfo {
    const char* name;
    double memory;                    // saniye: bu süre geçtikçe yeniden çekici olur
    double fatigue, boredom, social;  // yapınca ihtiyaçlara etkisi
};

// Sıra Mind::Act ile aynı olmalı.
const ActInfo kActs[] = {
    {"dur", 1, 0, 0, 0},
    {"bakin", 25, 0, 0, 0},
    {"gerin", 60, -.02, -.02, 0},
    {"esne", 180, -.05, 0, 0},
    {"kestir", 600, 0, 0, 0}, // yorgunluğu kestirirken azalır
    {"yuru", 90, .02, -.10, 0},
    {"zipla", 150, .04, -.16, 0},
    {"saklan", 420, .02, -.20, 0},
    {"asagi bak", 300, .01, -.10, 0},
    {"el salla", 300, 0, -.02, -.20},
    {"saka", 600, 0, -.06, -.35},
    {"gece uyarisi", 2400, 0, 0, -.10},
    {"davet", 900, 0, -.05, -.30},
    {"oyun", 420, 0, 0, 0}, // etkisi oynadığı süreye göre played() içinde
    {"supur", 900, 0, 0, 0},
};
static_assert(std::size(kActs) == size_t(Mind::Act::Count));

} // namespace

const char* Mind::name(Act a)
{
    return kActs[size_t(a)].name;
}

void Mind::observe(double idle, double awayAfter, double dt)
{
    const double target = idle < 2 ? 1 : 0;
    m_effort += (target - m_effort) * (1 - std::exp(-dt / (target > 0 ? 8.0 : 15.0)));
    if (idle > awayAfter)
        m_user = User::Away;
    else if (idle > std::min(kFreeAfter, awayAfter * .5))
        m_user = User::Free;
    else if (m_effort > .55)
        m_user = User::Focused;
    else if (m_effort < .4 || m_user != User::Focused) // eşikte gidip gelmesin
        m_user = User::Light;
}

void Mind::tick(double dt, const Context& c, bool sleeping)
{
    m_t += dt;
    dt *= m_speed;
    const bool night = c.hour >= 23 || c.hour < 6;
    m_fatigue += sleeping ? -dt / 90 : dt / (night ? 1500 : 3600);
    // Çalışırken ya da uyurken canı daha az sıkılır
    m_boredom += sleeping ? 0 : dt / (c.working ? 1500 : 700);
    m_social += c.user == User::Away || sleeping ? 0 : dt / 900;
    m_fatigue = clampd(m_fatigue, 0, 1);
    m_boredom = clampd(m_boredom, 0, 1);
    m_social = clampd(m_social, 0, 1);
}

void Mind::interacted()
{
    m_social = std::max(0.0, m_social - .5);
    m_boredom = std::max(0.0, m_boredom - .1);
}

void Mind::played(double sec)
{
    m_boredom = std::max(0.0, m_boredom - .35 - sec / 120); // yarıda kalan oyun da biraz oyalar
    m_fatigue = std::min(1.0, m_fatigue + sec / 400);
}

double Mind::pause(const Context& c) const
{
    double s = 0;
    switch (c.user) {
    case User::Focused: s = rnd(25, 50); break;
    case User::Light: s = rnd(14, 30); break;
    case User::Free: s = rnd(7, 14); break;
    case User::Away: s = rnd(30, 60); break;
    }
    if (c.working)
        s = std::max(s, rnd(14, 28));
    return m_speed > 1 ? s / 3 : s;
}

double Mind::score(Act a, const Context& c) const
{
    const bool free = c.user == User::Free, light = c.user == User::Light, focused = c.user == User::Focused;
    const bool calmOnly = focused || c.working; // yerinden kalkmadan yapılanlar
    const double pep = 1 - .6 * m_fatigue;      // yorgunken kalkmak istemez
    switch (a) {
    case Act::Rest: return focused ? .4 : .2;
    case Act::Look: return .3;
    case Act::Stretch: return .22;
    case Act::Yawn: return !focused && m_fatigue > .5 ? m_fatigue * .7 : 0;
    case Act::Doze: return !c.working && m_fatigue > .7 ? m_fatigue : 0;
    case Act::Stroll: return calmOnly || c.user == User::Away ? 0 : (.12 + .4 * m_boredom) * pep;
    case Act::Hop: return calmOnly || !c.canHop || c.user == User::Away ? 0 : (.08 + .5 * m_boredom) * pep * (free ? 1 : .7);
    case Act::Hide: return calmOnly || !c.onWindow || c.user == User::Away ? 0 : (.05 + .45 * m_boredom) * pep;
    case Act::Peek: return calmOnly || !c.onWindow || c.user == User::Away ? 0 : .25 + .2 * m_boredom;
    // Konuşma ve el sallama dikkat ister: yalnızca mola verdiğinde (el sallama hafif kullanımda da olur)
    case Act::Wave: return calmOnly ? 0 : free ? .65 * m_social : light ? .35 * m_social : 0;
    case Act::Joke: return calmOnly || !free ? 0 : .6 * m_social;
    case Act::NightHint: return c.hour < 5 && !focused && c.user != User::Away ? .7 : 0;
    case Act::Invite: return calmOnly || !free ? 0 : .7 * std::sqrt(m_boredom * m_social) * pep;
    // Claude uzun uzun çalışırken canı iyice sıkılırsa o da mola verebilir
    case Act::Game: return !free || m_boredom < (c.working ? .8 : .5) ? 0 : 1.1 * m_boredom * pep;
    // Süpürmek sessiz bir iş: ara sıra dokunurken de olur, ama yazarken ve Claude çalışırken değil
    case Act::Sweep: return calmOnly || c.snow < .4 ? 0 : (free ? .9 : .6) * c.snow * pep;
    case Act::Count: break;
    }
    return 0;
}

Mind::Act Mind::choose(const Context& c)
{
    // Puanı ihtiyaç ve ortam belirler; az önce yaptığı şey puan kaybeder. En iyi üç seçenekten biri, puanıyla
    // orantılı bir şansla seçilir: hep mantıklı ama hep aynı değil.
    std::vector<std::pair<double, Act>> best;
    for (int i = 0; i < int(Act::Count); ++i) {
        const double since = (m_t - m_last[size_t(i)]) * m_speed;
        const double fresh = 1 - std::exp(-since / kActs[i].memory);
        const double s = score(Act(i), c) * fresh * fresh;
        if (s > .03)
            best.emplace_back(s, Act(i));
    }
    std::sort(best.begin(), best.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    if (best.size() > 3)
        best.resize(3);
    double total = 0;
    for (const auto& [s, a] : best)
        total += s * s;
    Act pick = Act::Rest;
    double r = rnd01() * total;
    for (const auto& [s, a] : best) {
        pick = a;
        r -= s * s;
        if (r <= 0)
            break;
    }
    const ActInfo& info = kActs[size_t(pick)];
    m_last[size_t(pick)] = m_t;
    m_fatigue = clampd(m_fatigue + info.fatigue, 0, 1);
    m_boredom = clampd(m_boredom + info.boredom, 0, 1);
    m_social = clampd(m_social + info.social, 0, 1);
    return pick;
}
