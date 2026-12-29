#include "Helm.h"

#include <algorithm>

bool Helm::start(const gardi::fs::path& exe, std::shared_ptr<gardi::Station> station, Events events)
{
    stop();
    {
        const std::lock_guard<std::mutex> hold(m_lock);
        m_station = std::move(station);
    }
    m_events = std::move(events);
    return m_child.start(exe, L"", [this](const std::string& line) { said(line); }, [this] {
        std::optional<Key> at;
        std::shared_ptr<gardi::Station> s;
        {
            const std::lock_guard<std::mutex> hold(m_lock);
            at = std::exchange(m_at, std::nullopt);
            s = m_station;
        }
        if (at) {
            s->input(*at, gardi::write({gardi::Act::Leave})); // basılı kalan bırakılsın
            m_events.moved(std::nullopt);
        }
        m_events.gone();
    });
}

void Helm::stop()
{
    std::optional<Key> at;
    std::shared_ptr<gardi::Station> s;
    {
        const std::lock_guard<std::mutex> hold(m_lock);
        at = std::exchange(m_at, std::nullopt);
        s = std::exchange(m_station, nullptr);
        m_open.clear();
        m_next.reset();
    }
    m_child.stop();
    if (at && s) {
        s->input(*at, gardi::write({gardi::Act::Leave}));
        m_events.moved(std::nullopt);
    }
}

void Helm::recall()
{
    {
        const std::lock_guard<std::mutex> hold(m_lock);
        if (!m_at)
            return;
        if (m_station)
            m_station->input(*m_at, gardi::write({gardi::Act::Leave}));
        m_at.reset();
    }
    m_child.send("birak");
    m_events.moved(std::nullopt);
}

void Helm::setPlaces(const std::vector<std::pair<Key, gardi::Box>>& all, const std::optional<Key>& shared)
{
    bool lost = false;
    std::string line = "yerler";
    int common = -1;
    {
        const std::lock_guard<std::mutex> hold(m_lock);
        m_open.clear();
        const auto number = [this](const Key& key) {
            auto it = std::find(m_known.begin(), m_known.end(), key);
            if (it == m_known.end())
                it = m_known.insert(m_known.end(), key);
            m_open.push_back(key);
            return int(it - m_known.begin());
        };
        if (shared)
            common = number(*shared);
        for (const auto& [key, box] : all) {
            for (const int n : {number(key), box.l, box.t, box.r, box.b})
                line += ' ' + std::to_string(n);
        }
        if (m_at && std::find(m_open.begin(), m_open.end(), *m_at) == m_open.end()) { // kablo çıktı, unutuldu ya da kapatıldı
            if (m_station)
                m_station->input(*m_at, gardi::write({gardi::Act::Leave}));
            m_at.reset();
            lost = true;
        }
    }
    if (lost) {
        m_child.send("birak");
        m_events.moved(std::nullopt);
    }
    m_child.send(line);
    m_child.send("ortak " + std::to_string(common));
}

void Helm::said(const std::string& line)
{
    const auto act = gardi::readAct(line);
    if (!act)
        return; // "hazir"
    std::optional<Key> to;
    std::shared_ptr<gardi::Station> s;
    const bool enter = act->what == gardi::Act::Enter, leave = act->what == gardi::Act::Leave;
    {
        const std::lock_guard<std::mutex> hold(m_lock);
        if (act->what == gardi::Act::Who) {
            m_next.reset();
            if (act->a < int(m_known.size()) && std::find(m_open.begin(), m_open.end(), m_known[size_t(act->a)]) != m_open.end())
                m_next = m_known[size_t(act->a)];
            return;
        }
        if (enter)
            m_at = std::exchange(m_next, std::nullopt);
        to = m_at;
        s = m_station;
        if (leave)
            m_at.reset();
    }
    if (!s)
        return;
    if (!to || !s->input(*to, line)) {
        if (!leave)
            m_child.send("birak"); // o sırada bağlantı gitmiş
        if (!to)
            return;
        const std::lock_guard<std::mutex> hold(m_lock);
        m_at.reset();
        to.reset();
    }
    if (enter || leave || !to)
        m_events.moved(leave ? std::nullopt : to);
}

void Helm::heard(const Key& from, const std::string& line)
{
    const auto act = gardi::readAct(line);
    if (!act || act->what != gardi::Act::Back) // öbür bilgisayar buraya yalnızca "geri çıktı" diyebilir
        return;
    {
        const std::lock_guard<std::mutex> hold(m_lock);
        if (m_at != from)
            return;
        m_at.reset();
    }
    m_child.send(line);
    m_events.moved(std::nullopt);
}
