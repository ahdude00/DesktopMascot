#include "Helm.h"

#include "Reach.h"

#include <utility>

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
        m_left.reset();
        m_right.reset();
    }
    m_child.stop();
    if (at && s) {
        s->input(*at, gardi::write({gardi::Act::Leave}));
        m_events.moved(std::nullopt);
    }
}

void Helm::setSides(const std::optional<Key>& left, const std::optional<Key>& right)
{
    bool lost = false;
    {
        const std::lock_guard<std::mutex> hold(m_lock);
        m_left = left;
        m_right = right;
        if (m_at && m_at != left && m_at != right) { // kablo çıktı, unutuldu ya da kapatıldı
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
    m_child.send(std::string("yan ") + (left ? "1 " : "0 ") + (right ? "1" : "0"));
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
        if (enter)
            m_at = act->a < 0 ? m_left : m_right;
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
