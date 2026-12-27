#include "Health.h"
#include "HealthPlay.h"
#include "Job.h"
#include "PetWindow.h"
#include "PlayCore.h"
#include "Reflex.h"

namespace {

// İnternet gidince kabloyu ısırıp onarmaya çalışır, gelince sevinir. Yalnızca Windows'un bildiğine bakar: dışarıya hiçbir
// istek göndermez, emin olmadıkça susar.
class NetReflex final : public Reflex {
public:
    QString id() const override { return QStringLiteral("internet"); }
    QString label() const override { return QStringLiteral("İnternet gidince onarmaya çalışır"); }

    void watch(bool on) override
    {
        m_on = on;
        m_look.forget();
        m_sense.clear();
        m_known = m_shown = false;
        m_next = m_wait = m_rest = 0;
    }

    void tick(double dt, ReflexCtx& c) override
    {
        if (m_fake > 0) {
            trial(dt, c);
            return;
        }
        if (!m_on)
            return;
        if (const auto n = m_look.take())
            m_sense.feed(*n, Health::clock());
        if ((m_next -= dt) <= 0 && m_look.start(Health::net))
            m_next = m_sense.every();

        m_rest -= dt;
        m_wait -= dt;
        if (m_sense.gone() && !m_known) {
            m_known = true;
            m_shown = false;
            m_wait = m_rest > 0 ? 0 : 5 * 60; // gidip gelen internet: yarım saatte bir yeter
        } else if (!m_sense.gone() && m_known) {
            m_known = false;
            m_wait = m_shown && m_sense.online() ? 2 * 60 : 0;
            m_repair->back = m_sense.online();
        }
        if (m_repair->cheered)
            m_shown = false;
        if (m_wait <= 0 || c.playing() || (!m_known && !m_shown))
            return;
        if (m_known && !m_shown && c.mayAct()) {
            const bool said = c.offer(m_sense.cable() ? QStringLiteral("İnternet gitti 😱 Dur, kabloya bir bakayım!") : QStringLiteral("İnternet gelmiyor gibi 🤔 Kabloyu yoklayayım"));
            m_shown = mend(c, false) || said;
            m_rest = c.fast() ? 60 : 30 * 60;
        } else if (!m_known && c.mayAct()) { // bütçe yoksa sözsüz sevinir
            if (!mend(c, true))
                c.offer(QStringLiteral("İnternet geldi! 🎉"));
            m_shown = false;
        }
    }

    void simulate(ReflexCtx&) override
    {
        m_fake = 28;
        m_played = false;
    }
    QString selfTest() override
    {
        const Health::Net n = Health::net();
        return QStringLiteral("okundu=%1 internet=%2 baglanti=%3 bagdastirici=%4 gelen=%5KB").arg(int(n.ok)).arg(int(n.internet)).arg(int(n.link)).arg(int(n.adapters != 0)).arg(n.received >> 10);
    }

private:
    bool mend(ReflexCtx& c, bool back)
    {
        m_repair = std::make_shared<Repair>();
        m_repair->back = back;
        return c.play([r = m_repair](Playground* pg) { return makeMending(pg, r); });
    }
    void trial(double dt, ReflexCtx& c)
    {
        m_fake -= dt;
        if (!m_played && c.mayAct()) {
            m_played = true;
            c.offer(QStringLiteral("Deneme: internet gitti 😱 Kabloya bakayım!"));
            mend(c, false);
        }
        if (m_played && m_fake < 20)
            m_repair->back = true;
    }

    Job<Health::Net> m_look;
    Health::NetSense m_sense;
    std::shared_ptr<Repair> m_repair = std::make_shared<Repair>();
    bool m_on = false, m_known = false, m_shown = false, m_played = false; // m_known: koptuğunun farkında
    double m_next = 0, m_wait = 0, m_rest = 0, m_fake = 0;                  // m_wait: haber bu kadar saniye daha taze
};

} // namespace

std::unique_ptr<Reflex> makeNet() { return std::make_unique<NetReflex>(); }
