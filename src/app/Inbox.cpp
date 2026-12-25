#include "Inbox.h"

#include <QXmlStreamReader>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

struct Inbox::State {
    std::mutex lock;
    std::condition_variable wake;
    bool wanted = false, alive = true, broken = false;
    int version = 0;
    QVector<Note> notes;
};

Inbox::Inbox()
    : m_state(std::make_shared<State>())
{
    std::thread([s = m_state] { // yalnızca paylaşılan kutuya dokunur, program kapanırken beklenmez
        std::unique_lock<std::mutex> hold(s->lock);
        int misses = 0;
        while (s->alive) {
            if (!s->wanted) {
                s->wake.wait(hold);
                misses = 0;
                continue;
            }
            hold.unlock();
            QVector<Note> now;
            const bool ok = read(&now);
            hold.lock();
            misses = ok ? 0 : misses + 1; // arada bir meşgul olması olağan
            s->broken = misses >= 5;
            const auto same = [](const Note& a, const Note& b) { return a.id == b.id; };
            if (ok && s->wanted && (s->version == 0 || now.size() != s->notes.size() || !std::equal(now.begin(), now.end(), s->notes.begin(), same))) {
                s->notes = std::move(now);
                ++s->version;
            }
            s->wake.wait_for(hold, std::chrono::milliseconds(2500));
        }
    }).detach();
}

Inbox::~Inbox()
{
    const std::lock_guard<std::mutex> hold(m_state->lock);
    m_state->alive = false;
    m_state->wake.notify_all();
}

void Inbox::watch(bool on)
{
    const std::lock_guard<std::mutex> hold(m_state->lock);
    if (on == m_state->wanted)
        return;
    m_state->wanted = on;
    m_state->notes.clear();
    m_state->version = m_seen = 0;
    m_state->broken = false;
    m_state->wake.notify_all();
}

bool Inbox::changed(QVector<Note>* out)
{
    const std::lock_guard<std::mutex> hold(m_state->lock);
    if (m_state->version == m_seen)
        return false;
    m_seen = m_state->version;
    *out = m_state->notes;
    return true;
}

bool Inbox::broken() const
{
    const std::lock_guard<std::mutex> hold(m_state->lock);
    return m_state->broken;
}

bool Inbox::parse(const QString& app, const QByteArray& xml, Note* out)
{
    const auto has = [&](const char* s) { return app.contains(QLatin1String(s), Qt::CaseInsensitive); };
    // Klasik ve yeni Outlook, eski Posta uygulaması; klasik, yeni ve kişisel Teams
    if (has("teams"))
        out->app = App::Teams;
    else if (has("outlook") || has("windowslive.mail") || has("windowslive.calendar"))
        out->app = App::Mail;
    else
        return false;
    out->launcher = app;
    QXmlStreamReader r(xml);
    QStringList lines;
    int bindings = 0;
    while (!r.atEnd()) {
        if (r.readNext() != QXmlStreamReader::StartElement)
            continue;
        if (r.name() == QLatin1String("toast")) {
            const auto scenario = r.attributes().value(QLatin1String("scenario"));
            out->call = scenario.compare(QLatin1String("incomingCall"), Qt::CaseInsensitive) == 0;
            out->meeting = scenario.compare(QLatin1String("reminder"), Qt::CaseInsensitive) == 0 || has("windowslive.calendar");
        } else if (r.name() == QLatin1String("binding")) {
            if (++bindings > 1)
                break; // aynı içeriğin başka bir boyu
        } else if (r.name() == QLatin1String("text") && bindings == 1) {
            const bool source = r.attributes().value(QLatin1String("placement")) == QLatin1String("attribution"); // "Outlook aracılığıyla" gibi
            QString s = r.readElementText(QXmlStreamReader::IncludeChildElements).simplified();
            s.remove(QChar(0x200B));
            if (!source && !s.isEmpty())
                lines << s.left(200);
        }
    }
    if (lines.isEmpty())
        return false;
    out->who = lines[0];
    out->text = lines.value(1);
    return true;
}
