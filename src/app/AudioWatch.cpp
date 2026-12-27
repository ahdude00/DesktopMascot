#include "AudioWatch.h"
#include "Music.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace {
constexpr double kList = 2;    // listeler bu kadar saniyede bir
constexpr double kBroken = 15; // ses hizmeti yoksa bu kadar sonra yeniden dener
constexpr qsizetype kBox = 200;
} // namespace

double Audio::clock()
{
    using namespace std::chrono;
    static const steady_clock::time_point start = steady_clock::now();
    return duration<double>(steady_clock::now() - start).count();
}

struct AudioWatch::Ear {
    int needs = 0;
    double every = 2;
    QVector<Audio::Now> box;
    std::optional<std::pair<QString, bool>> order;
    std::optional<bool> answer;
};

struct AudioWatch::Hub {
    std::mutex lock;
    std::condition_variable wake;
    std::vector<std::shared_ptr<Ear>> ears;
    bool started = false, changed = false;
};

const std::shared_ptr<AudioWatch::Hub>& AudioWatch::hub()
{
    static const auto h = std::make_shared<Hub>(); // iş parçacığı kendi kopyasını tutar, kapanışta beklenmez
    return h;
}

AudioWatch::AudioWatch()
    : m_ear(std::make_shared<Ear>())
{
}

AudioWatch::~AudioWatch()
{
    listen(0);
}

void AudioWatch::listen(int needs, double every)
{
    if (needs == m_needs && (every == m_every || !needs))
        return;
    m_needs = needs;
    m_every = every;
    const std::shared_ptr<Hub>& h = hub();
    const std::lock_guard<std::mutex> hold(h->lock);
    m_ear->needs = needs;
    m_ear->every = every;
    const auto at = std::find(h->ears.begin(), h->ears.end(), m_ear);
    if (needs && at == h->ears.end()) {
        h->ears.push_back(m_ear);
    } else if (!needs) {
        if (at != h->ears.end())
            h->ears.erase(at);
        *m_ear = Ear{}; // bekleyen komut da düşer
    }
    if (needs && !h->started) {
        try {
            std::thread([h] { run(h); }).detach();
            h->started = true;
        } catch (const std::system_error&) { // sonraki değişiklikte yeniden denenir
        }
    }
    h->changed = true;
    h->wake.notify_all();
}

QVector<Audio::Now> AudioWatch::take()
{
    if (!m_needs)
        return {};
    const std::lock_guard<std::mutex> hold(hub()->lock);
    return std::exchange(m_ear->box, {});
}

void AudioWatch::command(const QString& app, bool play)
{
    const std::shared_ptr<Hub>& h = hub();
    const std::lock_guard<std::mutex> hold(h->lock);
    m_ear->answer.reset();
    m_ear->order = std::make_pair(app, play);
    h->changed = true;
    h->wake.notify_all();
}

std::optional<bool> AudioWatch::answer()
{
    const std::lock_guard<std::mutex> hold(hub()->lock);
    return std::exchange(m_ear->answer, std::nullopt);
}

void AudioWatch::run(const std::shared_ptr<Hub>& h)
{
    std::unique_ptr<AudioSource> source;
    Audio::Now now;
    int had = 0;
    double next = 0;
    std::unique_lock<std::mutex> hold(h->lock);
    for (;;) {
        h->changed = false;
        int needs = 0;
        double every = kList;
        std::shared_ptr<Ear> asker;
        std::pair<QString, bool> order;
        for (const std::shared_ptr<Ear>& e : h->ears) {
            needs |= e->needs;
            every = std::min(every, e->every);
            if (!asker && e->order) {
                asker = e;
                order = *std::exchange(e->order, std::nullopt);
            }
        }
        if (!needs) {
            if (source) {
                hold.unlock();
                source.reset();
                hold.lock();
            } else {
                h->wake.wait(hold, [&] { return h->changed; });
            }
            had = 0;
            continue;
        }

        hold.unlock();
        if (!source)
            source = AudioSource::open();
        const double t = Audio::clock();
        bool fresh = true;
        if (asker) { // komuttan hemen önce yeniden bak: kullanıcı araya girmiş olabilir
            Audio::Now sure;
            source->list(Audio::Tracks, &sure);
            const bool ok = Audio::mayCommand(sure, order.first, order.second) && source->command(order.first, order.second);
            next = 0;
            hold.lock();
            asker->answer = ok;
            hold.unlock();
        }
        if (t >= next || needs != had) {
            Audio::Now read;
            const bool ok = source->list(needs, &read);
            now = read;
            now.t = Audio::clock();
            next = t + (ok ? kList : kBroken);
            had = needs;
            if (!ok)
                source.reset();
        } else if (source->peaks(&now)) {
            now.t = Audio::clock();
        } else {
            next = std::min(next, t + .2); // aygıt değişti: listeyi az sonra yenile
            fresh = false;
        }
        hold.lock();
        if (fresh)
            for (const std::shared_ptr<Ear>& e : h->ears) {
                e->box.append(now);
                if (e->box.size() > kBox)
                    e->box.remove(0, e->box.size() - kBox);
            }
        if (!source) // bozuk: boşuna dönme
            every = kBroken;
        h->wake.wait_for(hold, std::chrono::duration<double>(std::clamp(every, .015, kBroken)), [&] { return h->changed; });
    }
}

QString AudioWatch::selfTest()
{
    QString line;
    try {
        std::thread([&line] { // Qt'nin ana iş parçacığı COM'u başka kipte açmıştır
            const std::unique_ptr<AudioSource> s = AudioSource::open();
            Audio::Now n;
            const bool ok = s->list(Audio::Sounds | Audio::Tracks | Audio::Mics, &n);
            s->peaks(&n);
            const auto count = [](const auto& v, auto pred) { return int(std::count_if(v.begin(), v.end(), pred)); };
            line = QStringLiteral("ses=%1 program=%2 duyulan=%3 calar=%4 calan=%5 mikrofon=%6 | %7")
                       .arg(ok && n.soundsOk ? QStringLiteral("var") : QStringLiteral("yok")).arg(n.sounds.size())
                       .arg(count(n.sounds, [](const Audio::Sound& x) { return x.peak > Audio::kAudible; }))
                       .arg(n.tracksOk ? QString::number(n.tracks.size()) : QStringLiteral("yok"))
                       .arg(count(n.tracks, [](const Audio::Track& x) { return x.status == Audio::Track::Status::Playing; }))
                       .arg(n.mics.size()).arg(s->status());
        }).join();
    } catch (const std::system_error&) {
        line = QStringLiteral("iş parçacığı açılamadı");
    }
    return line;
}
