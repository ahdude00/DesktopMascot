#include "Music.h"

#include "Util.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace {

constexpr double kPi = 3.14159265358979323846;

struct Known {
    const char* id;       // uygulama kimliğinde geçen parça
    const char* programs; // sesi çıkaran programlar
    bool films;           // film de açar
};
constexpr Known kPlayers[] = {
    {"spotify", "spotify.exe", false},
    {"applemusic", "applemusic.exe amplibraryagent.exe", false},
    {"itunes", "itunes.exe", false},
    {"foobar2000", "foobar2000.exe", false},
    {"aimp", "aimp.exe", false},
    {"winamp", "winamp.exe", false},
    {"musicbee", "musicbee.exe", false},
    {"deezer", "deezer.exe", false},
    {"tidal", "tidal.exe tidalplayer.exe", false},
    {"qobuz", "qobuz.exe", false},
    {"amazonmusic", "amazon_music.exe", false},
    {"youtube-music", "youtube_music.exe youtube_music_desktop_app.exe youtube-music-desktop-app.exe", false},
    {"zunemusic", "microsoft.media.player.exe music.ui.exe", true},
    {"mediaplayer32", "wmplayer.exe", true},
    {"vlc", "vlc.exe", true},
};

const Known* byProgram(const QString& program)
{
    if (program.isEmpty())
        return nullptr;
    const QString name = QString(program).replace(QLatin1Char(' '), QLatin1Char('_'));
    for (const Known& k : kPlayers)
        if (QString::fromLatin1(k.programs).split(QLatin1Char(' ')).contains(name))
            return &k;
    return nullptr;
}

const Known* byApp(const QString& app)
{
    for (const Known& k : kPlayers)
        if (app.contains(QLatin1String(k.id)) || QString::fromLatin1(k.programs).split(QLatin1Char(' ')).contains(QString(app).replace(QLatin1Char(' '), QLatin1Char('_'))))
            return &k;
    return nullptr;
}

using Track = Audio::Track;

bool musical(const Known& k, const Track& t)
{
    return t.kind == Track::Kind::Music || (t.kind == Track::Kind::Unknown && !k.films);
}

// Müzik çalar olmayan bir programın duyulan sesi
QString otherSound(const Audio::Now& n)
{
    double best = Audio::kAudible;
    QString who;
    for (const Audio::Sound& s : n.sounds)
        if (s.peak > best && !byProgram(s.program)) {
            best = s.peak;
            who = s.program.isEmpty() ? QStringLiteral("?") : s.program;
        }
    return who;
}

QString digest(const QString& s) { return QString::number(qHash(s, 0), 16); }

} // namespace

// ---------------------------------------------------------------- kim çalıyor

std::optional<Audio::Player> Audio::musicPlayer(const Now& n)
{
    std::optional<Player> best;
    for (const Sound& s : n.sounds) {
        const Known* k = byProgram(s.program);
        if (!k || s.peak <= kAudible)
            continue;
        bool listed = false, playing = false;
        for (const Track& t : n.tracks)
            if (byApp(t.app) == k) {
                listed = true;
                playing = playing || (t.status == Track::Status::Playing && musical(*k, t));
            }
        if (listed ? !playing : k->films)
            continue;
        if (!best || s.peak > best->peak)
            best = Player{s.program, s.peak};
    }
    return best;
}

bool Audio::mayCommand(const Now& n, const QString& app, bool play)
{
    const Track* one = nullptr;
    for (const Track& t : n.tracks)
        if (t.app == app) {
            if (one)
                return false; // hangisi olduğu belli değil
            one = &t;
        }
    if (!n.tracksOk || !one || app.isEmpty())
        return false;
    return play ? one->status == Track::Status::Paused && one->canPlay : one->status == Track::Status::Playing && one->canPause;
}

// ---------------------------------------------------------------- vuruş

void Beat::feed(double t, double level)
{
    if (!m_all.empty() && (t <= m_all.back().t || t - m_all.back().t > .6)) {
        if (t <= m_all.back().t)
            return;
        m_all.clear(); // arada dinlenmedi; tempo bilgisi kalır, faz yeniden bulunur
        m_known = false;
    }
    const double dt = m_all.empty() ? .03 : t - m_all.back().t;
    if (m_all.empty())
        m_avg = level;
    const double rise = std::max(0.0, level - m_avg);
    m_avg += (level - m_avg) * (1 - std::exp(-dt / .12));
    m_all.push_back({t, level, rise});
    if (t - m_all.front().t > 9)
        m_all.erase(m_all.begin(), std::find_if(m_all.begin(), m_all.end(), [t](const Point& p) { return t - p.t < 8; }));
    if (t >= m_next && heard() > 3) {
        m_next = t + .4;
        analyze();
    }
}

bool Beat::speech() const
{
    double top = 0;
    for (const Point& p : m_all)
        top = std::max(top, p.level);
    const auto low = std::count_if(m_all.begin(), m_all.end(), [top](const Point& p) { return p.level < .08 * top; });
    return m_all.empty() || double(low) > .10 * double(m_all.size());
}

void Beat::analyze()
{
    // Eşit aralıklı ızgaraya dizilir: okuma anları düzensizdir
    constexpr double step = .02;
    const double t0 = m_all.front().t, len = heard();
    const int n = int(len / step);
    std::vector<double> v(static_cast<size_t>(n));
    size_t j = 0;
    double mean = 0;
    for (int i = 0; i < n; ++i) {
        const double t = t0 + i * step;
        while (j + 2 < m_all.size() && m_all[j + 1].t < t)
            ++j;
        const Point &a = m_all[j], &b = m_all[j + 1];
        const double k = clampd((t - a.t) / std::max(1e-6, b.t - a.t), 0, 1);
        v[size_t(i)] = a.rise + (b.rise - a.rise) * k;
        mean += v[size_t(i)] / n;
    }
    double power = 0;
    for (double& x : v) {
        x -= mean;
        power += x * x;
    }
    if (power / n < 1e-10) {
        m_sure *= .7;
        return;
    }
    const auto alike = [&](int lag) { // -1..1
        double s = 0;
        for (int i = lag; i < n; ++i)
            s += v[size_t(i)] * v[size_t(i - lag)];
        return s / power * n / std::max(1, n - lag);
    };
    constexpr int lo = 17, hi = 43; // 0,34..0,86 saniye: dakikada 70..176 vuruş
    double r[hi + 2] = {}, top = -1;
    int at = lo;
    for (int lag = lo - 1; lag <= hi + 1; ++lag)
        r[lag] = alike(lag);
    for (int lag = lo; lag <= hi; ++lag) {
        const double off = std::log2(lag * step / .5); // olağan tempoya yakın olan yeğlenir
        const double s = (r[lag] + .5 * alike(2 * lag)) * std::exp(-.5 * off * off / .64);
        if (s > top) {
            top = s;
            at = lag;
        }
    }
    const double curve = r[at - 1] - 2 * r[at] + r[at + 1];
    const double found = step * (at + (curve < -1e-9 ? clampd(.5 * (r[at - 1] - r[at + 1]) / curve, -.5, .5) : 0));
    m_sure += (clampd(r[at], 0, 1) - m_sure) * .4;
    if (r[at] < .12)
        return; // belirsiz: eldeki tempoyla sürer
    if (std::abs(found / m_period - 1) < .06) {
        m_period += (found - m_period) * .35;
        m_votes = 0;
    } else {
        // Tempo tek bir ölçümle değişmez
        m_votes = std::abs(found / std::max(.1, m_other) - 1) < .06 ? m_votes + 1 : 1;
        m_other = found;
        if (m_votes >= (m_known ? 4 : 2)) {
            m_period = found;
            m_votes = 0;
        }
    }
    // Faz: yükselişler tempoya katlanınca nerede toplanıyor (yakın geçmiş daha ağır)
    double c = 0, s = 0;
    for (int i = 0; i < n; ++i) {
        const double back = (n - i) * step, w = std::exp(-back / 3), a = 2 * kPi * back / m_period;
        c += v[size_t(i)] * w * std::cos(a);
        s += v[size_t(i)] * w * std::sin(a);
    }
    m_phase = t0 + n * step - std::atan2(s, c) / (2 * kPi) * m_period;
    m_known = true;
}

double Beat::count(double t)
{
    if (m_countT < 0)
        m_countT = t;
    const double dt = std::max(0.0, t - m_countT);
    double go = std::min(dt, 1.0) / m_period;
    if (m_known) {
        const double want = (t - m_phase) / m_period, is = m_count + go;
        double off = want - is;
        off -= std::round(off);
        go += clampd(off * (1 - std::exp(-dt * 2.5)), -.4 * go, .4 * go); // geri gitmez, sıçramaz
    }
    m_countT = std::max(m_countT, t);
    m_count += go;
    return m_count;
}

// ---------------------------------------------------------------- müzik sürüyor mu

void Listener::feed(const Audio::Now& n)
{
    const double real = m_t < 0 ? 0 : std::max(0.0, n.t - m_t), dt = std::min(real, 2.5);
    m_t = n.t;
    // Bildirim sesi bir an sürer; seyrek okunurken tek bir okuma uzun sayılmaz
    const double heard = std::min(real, .5);
    m_other = otherSound(n).isEmpty() ? std::max(0.0, m_other - dt * .5) : std::min(2.0, m_other + heard);
    const std::optional<Audio::Player> p = Audio::musicPlayer(n);
    if (p && (p->program == m_program || m_secs <= 0)) {
        m_program = p->program;
        m_peak = p->peak;
        m_secs = m_secs > 0 ? m_secs + dt : 1e-3; // ilk okumada yeni başlamış sayılır
        m_gap = 0;
        return;
    }
    m_peak = 0;
    m_gap += dt;
    const Known* k = byProgram(m_program);
    bool listed = false, playing = false;
    for (const Track& t : n.tracks)
        if (k && byApp(t.app) == k) {
            listed = true;
            playing = playing || t.status == Track::Status::Playing || t.status == Track::Status::Changing;
        }
    if (m_gap > 4 || (listed && !playing)) { // durduruldu; şarkı arası değil
        m_secs = 0;
        m_program.clear();
    }
}

// ---------------------------------------------------------------- duraklat, sürdür

namespace {
constexpr double kLoud = 2.5;  // başka ses bu kadar sürerse duraklatır; bildirim sesleri daha kısadır
constexpr double kStill = 3;   // akışını kapattıktan bu kadar sonra sürdürür
constexpr double kDim = 15;    // akışı açık ama sessizse: filmin sakin bir yeri olabilir
constexpr double kLate = 60;   // sürdürmek bu kadar gecikirse vazgeçer
constexpr double kSkip = 45;   // bu kadar süre fırsat bulamadıysa ikisini birlikte dinliyorsun demektir
constexpr double kStale = 3 * 3600;
} // namespace

void Pauser::clear()
{
    *this = Pauser{};
}

void Pauser::drop(bool byUser)
{
    if (byUser && !m_other.isEmpty())
        m_ignored.insert(m_other);
    m_st = St::Idle;
    m_app.clear();
    m_other.clear();
    m_loud = 0;
    m_rest = 10;
}

void Pauser::feed(const Audio::Now& n)
{
    const double real = m_t < 0 ? 0 : std::max(0.0, n.t - m_t), dt = std::min(real, .3);
    m_t = n.t;
    m_mic = !n.mics.isEmpty();
    if (!n.soundsOk || !n.tracksOk) {
        // Bir anlık aksama olabilir; sürerse durum bilinmiyor demektir, vazgeçilir
        m_loud = 0;
        m_near = false;
        if (m_st != St::Idle && (m_offT += std::min(real, 5.0)) > 10)
            drop(false);
        return;
    }
    m_offT = 0;

    const QString other = otherSound(n);
    const bool open = std::any_of(n.sounds.begin(), n.sounds.end(), [](const Audio::Sound& s) { return s.active && !byProgram(s.program); });
    m_rest = other.isEmpty() ? std::max(0.0, m_rest - std::min(real, 2.5)) : m_rest;

    if (m_st == St::Idle) {
        const Track* one = nullptr;
        int playing = 0;
        for (const Track& t : n.tracks)
            if (const Known* k = byApp(t.app); k && t.status == Track::Status::Playing) {
                ++playing;
                const bool sounds = std::any_of(n.sounds.begin(), n.sounds.end(), [k](const Audio::Sound& s) { return s.active && byProgram(s.program) == k; });
                if (t.canPause && musical(*k, t) && sounds)
                    one = &t;
            }
        const bool sure = one && playing == 1 && Audio::mayCommand(n, one->app, false);
        m_near = sure && open;
        m_app = sure ? one->app : QString();
        const bool counts = sure && m_rest <= 0 && !other.isEmpty() && other != QLatin1String("?") && !m_ignored.contains(other);
        m_loud = counts ? std::min(3.0, m_loud + dt) : std::max(0.0, m_loud - dt);
        if (counts)
            m_other = other;
        m_open = m_loud >= kLoud ? m_open + dt : 0;
        if (m_open > kSkip)
            drop(false);
        return;
    }

    // Çalarımız ne durumda?
    const Track* mine = nullptr;
    int same = 0;
    for (const Track& t : n.tracks)
        if (t.app == m_app) {
            mine = &t;
            ++same;
        }
    const double age = n.t - m_since;
    if (m_st != St::Held)
        return; // komutun cevabı bekleniyor
    if (same != 1) {
        drop(false); // kapandı ya da hangisi olduğu belli değil
        return;
    }
    switch (mine->status) {
    case Track::Status::Paused:
        m_settled = true;
        if (age < 3) {
            m_at = mine->at;
        } else if (std::abs(mine->at - m_at) > 1) { // arada açıp kapatmış ya da başka şarkıya geçmiş
            drop(false);
        }
        break;
    case Track::Status::Playing:
        // Durum biraz geç değişebilir; durduktan sonra çalıyorsa kullanıcı açmıştır
        if (m_settled || age > 3)
            drop(m_settled);
        break;
    case Track::Status::Changing:
        if (age > 3 && m_settled)
            drop(true);
        break;
    case Track::Status::Other: // durduruldu: bizimki duraklatmaydı
        drop(false);
        break;
    }
    if (m_st != St::Held)
        return;
    if (age > kStale) {
        drop(false);
        return;
    }
    if (!other.isEmpty()) {
        m_still = m_dim = m_late = 0;
    } else {
        m_dim += std::min(real, 1.0); // akışı açık ama sessiz: filmin sakin yeri olabilir
        m_still = open ? 0 : m_still + std::min(real, 1.0);
    }
}

Pauser::Do Pauser::wants(bool blocked)
{
    if (m_st == St::Idle)
        return m_loud >= kLoud && !m_app.isEmpty() && !m_mic ? Do::Pause : Do::Nothing;
    const double dt = m_lateT < 0 ? 0 : std::max(0.0, m_t - m_lateT);
    m_lateT = m_t;
    if (m_st != St::Held || !m_settled || (m_still < kStill && m_dim < kDim))
        return Do::Nothing;
    if (!blocked && !m_mic)
        return Do::Resume;
    if ((m_late += dt) > kLate)
        drop(false); // artık beklenmedik olur
    return Do::Nothing;
}

void Pauser::sent()
{
    m_st = m_st == St::Idle ? St::Pausing : St::Resuming;
    m_since = m_t;
}

void Pauser::done(bool ok)
{
    if (m_st == St::Pausing && ok) {
        m_st = St::Held;
        m_since = m_t;
        m_settled = false;
        m_still = m_dim = m_late = m_offT = 0;
        return;
    }
    drop(false); // sürdürüldü ya da olmadı
    if (ok)
        m_rest = 0;
}

// ---------------------------------------------------------------- toplantı

void Meeting::clear()
{
    m_t = -1;
    m_on = false;
    m_uses.clear();
}

void Meeting::feed(const Audio::Now& n)
{
    const double dt = m_t < 0 ? 0 : clampd(n.t - m_t, 0, 5);
    m_t = n.t;
    for (Use& u : m_uses)
        u.gone += dt;
    for (const Audio::Mic& m : n.mics) {
        const double from = m.secs >= 0 ? n.t - m.secs : n.t;
        Use& u = m_uses[m.program];
        if (u.seen < 0 || u.gone - dt > kEnd)
            u.from = from; // yeni ya da arada bırakmıştı
        u.seen = n.t;
        u.gone = 0;
    }
    bool any = false;
    for (auto it = m_uses.begin(); it != m_uses.end();) {
        const QString mark = digest(it.key());
        const bool known = always.contains(mark), tooLong = it->seen - it->from > kLong;
        if (tooLong && !known) {
            always << mark;
            while (always.size() > 20)
                always.removeFirst();
            alwaysChanged = true;
        }
        if (it->gone > 60) { // gerçekten bıraktı: hep tutanlardan değilmiş
            alwaysChanged = always.removeAll(mark) > 0 || alwaysChanged;
            it = m_uses.erase(it);
            continue;
        }
        if (!known && !tooLong && it->seen - it->from >= kStart && it->gone < kEnd)
            any = true;
        ++it;
    }
    m_on = any;
}
