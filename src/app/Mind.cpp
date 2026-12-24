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
    {"bakin", 20, 0, 0, 0},
    {"gerin", 45, -.02, -.01, 0},
    {"esne", 180, -.05, 0, 0},
    {"kestir", 900, 0, 0, 0}, // yorgunluğu kestirirken azalır
    {"yuru", 30, .01, -.03, 0},
    {"zipla", 40, .01, -.04, 0},
    {"saklan", 150, .01, -.06, 0},
    {"asagi bak", 120, 0, -.04, 0},
    {"el salla", 200, 0, -.01, -.20},
    {"saka", 400, 0, -.03, -.35},
    {"gece uyarisi", 2400, 0, 0, -.10},
    {"davet", 600, 0, -.03, -.30},
    {"oyun", 8, 0, 0, 0}, // etkisi oynadığı süreye göre played() içinde
    {"supur", 150, 0, 0, 0},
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
    m_fatigue += sleeping ? -dt / 45 : dt / (night ? 2400 : 7200);
    // Uzun süre boş duramaz: yarım dakikada canı sıkılır
    m_boredom += sleeping ? 0 : dt / (c.working ? 60 : 32);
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
    m_boredom = std::max(0.0, m_boredom - std::min(.5, .15 + sec / 45)); // kısa ya da yarıda kalan oyun az oyalar
    m_fatigue = std::min(1.0, m_fatigue + sec / 2400);
}

double Mind::pause(const Context& c) const
{
    double s = 0;
    switch (c.user) {
    case User::Focused: s = rnd(2.5, 6); break;
    case User::Light:
    case User::Free: s = rnd(1.5, 4.5); break;
    case User::Away: s = rnd(6, 14); break;
    }
    if (c.working)
        s += rnd(6, 11); // arada masasında da çalışsın
    if (c.calm)
        s = rnd(20, 40);
    return m_speed > 1 ? s / 3 : s;
}

double Mind::score(Act a, const Context& c) const
{
    // Hareket her zaman serbest: kendi kendine takılır. Senden dikkat isteyen işler (konuşma, el sallama, davet)
    // yalnızca meşgul değilken. "Sessiz" dediysen (calm) yerinde kalır.
    const bool free = c.user == User::Free, focused = c.user == User::Focused, away = c.user == User::Away;
    const bool still = c.calm;
    const double pep = 1 - .5 * m_fatigue; // yorgunken kalkmak istemez
    switch (a) {
    case Act::Rest: return still ? .4 : 0;
    case Act::Look: return still ? .2 : .1;
    case Act::Stretch: return still ? .15 : .08;
    case Act::Yawn: return m_fatigue > .6 ? m_fatigue * .4 : 0;
    case Act::Doze: return !c.working && m_fatigue > .85 ? m_fatigue : 0;
    case Act::Stroll: return still ? 0 : (.22 + .15 * m_boredom) * pep;
    case Act::Hop: return still || !c.canHop ? 0 : (.28 + .2 * m_boredom) * pep;
    case Act::Hide: return still || !c.onWindow ? 0 : (.2 + .15 * m_boredom) * pep;
    case Act::Peek: return still || !c.onWindow ? 0 : .25;
    case Act::Wave: return still || focused || away ? 0 : (free ? .5 : .35) * m_social;
    case Act::Joke: return still || focused || away ? 0 : (free ? .6 : .35) * m_social;
    case Act::NightHint: return c.hour < 5 && !focused && !away ? .7 : 0;
    case Act::Invite: return still || !free ? 0 : .6 * std::sqrt(m_boredom * m_social) * pep;
    case Act::Game: return still || m_boredom < .3 ? 0 : (.6 + .9 * m_boredom) * pep;
    case Act::Sweep: return still || c.snow < .3 ? 0 : (.35 + .8 * c.snow) * pep;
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
