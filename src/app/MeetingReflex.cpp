#include "Music.h"
#include "Reflex.h"

#include <QSettings>
#include <utility>

namespace {

// Mikrofon kullanımdayken susar, parmak ucunda durur; bitince eski hâline döner. Kiminle, neyle görüştüğüne bakmaz.
// Hiçbir ayarı değiştirmez: toplantı ortasında kapanıp açılsa da yeniden bakar, o kadar.
class MeetingReflex final : public Reflex {
public:
    QString id() const override { return QStringLiteral("toplanti"); }
    QString label() const override { return QStringLiteral("Toplantıda sessiz olur"); }

    void watch(bool on) override
    {
        m_on = on;
        m_meeting.clear();
        m_meeting.always = QSettings().value(always()).toStringList();
        m_ear.listen(on ? int(Audio::Mics) : 0);
    }

    void tick(double dt, ReflexCtx& c) override
    {
        if (m_on)
            for (const Audio::Now& n : m_ear.take())
                m_meeting.feed(n);
        if (std::exchange(m_meeting.alwaysChanged, false))
            QSettings().setValue(always(), m_meeting.always);
        m_fake -= dt;
        const bool on = m_meeting.on() || m_fake > 0;
        c.hush(on);
        c.look().cond.tiptoe = on && c.quiet() ? 1 : 0; // "Konuş" dediysen toplantıda da olağan durur
    }

    void simulate(ReflexCtx&) override { m_fake = 20; }
    QString selfTest() override { return QStringLiteral("muzik satırındaki mikrofon"); }

private:
    static QString always() { return QStringLiteral("toplanti/hep"); }

    AudioWatch m_ear;
    Meeting m_meeting;
    bool m_on = false;
    double m_fake = 0;
};

} // namespace

std::unique_ptr<Reflex> makeMeeting() { return std::make_unique<MeetingReflex>(); }
