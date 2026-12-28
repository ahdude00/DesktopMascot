#include "Health.h"
#include "HealthPlay.h"
#include "Job.h"
#include "PetWindow.h"
#include "PlayCore.h"
#include "Reflex.h"

#include <QSettings>
#include <QStringList>
#include <algorithm>
#include <utility>

namespace {

using News = Health::PowerSense::News;

// Pil azaldıkça acıkır, fişe takılınca elektrikten yemek yer.
class PowerReflex final : public Reflex {
public:
    QString id() const override { return QStringLiteral("pil"); }
    QString label() const override { return QStringLiteral("Pil azalınca acıkır"); }
    bool available() const override { return m_has || (!m_read && Health::battery().present); }

    void watch(bool on) override
    {
        m_on = on;
        m_look.forget();
        m_sense.clear();
        m_next = m_hunger = 0;
        m_recall = on;
    }

    void tick(double dt, ReflexCtx& c) override
    {
        if (m_fake > 0) {
            trial(dt, c);
            return;
        }
        if (!m_on)
            return;
        if (std::exchange(m_recall, false))
            recall(c);
        if (const auto b = m_look.take()) {
            m_read = true;
            m_has = b->present || (m_has && !b->ok);
            m_sense.feed(*b, Health::clock());
        }
        // Pili olmayan bilgisayarda bir şey değişmez
        if ((m_next -= dt) <= 0 && m_look.start(Health::battery))
            m_next = m_has || !m_read ? 3 : 600;

        const News n = m_sense.news();
        if (n == News::Starving) {
            if (c.urgent(QStringLiteral("Pil %%1 kaldı! Fişi takmazsan bayılırım 🔌").arg(m_sense.percent())))
                warned(n, 10, c);
        } else if (n == News::Hungry) {
            if (c.offer(QStringLiteral("Karnım acıktı, pil %%1 🪫 Fişimi takar mısın?").arg(m_sense.percent()), 6000, true)) // pil her boşaldığında bir kez
                warned(n, 20, c);
        } else if (n == News::Fed) {
            if (c.mayAct()) {
                m_sense.told(n);
                feast(c, m_hunger > 0);
            }
        } else if (n == News::Full && due(c)) {
            if (c.offer(QStringLiteral("Doydum! 🔋 Fişi çekebilirsin, pilim de dinlensin"), 6000)) {
                m_sense.told(n);
                c.feel(Mood::Happy, 3);
                m_full = c.now().date();
                QSettings().setValue(kFull, m_full);
            }
        }
        // Fişe takılınca açlığı hemen değil, yedikçe geçer
        if (c.playing())
            m_hunger = std::min(m_hunger, 1 - *m_fed);
        else if (n != News::Fed)
            m_hunger = m_sense.hunger();
        c.look().cond.hunger = m_hunger;
        c.look().cond.bloat = c.playing() ? .55 * *m_fed : 0;
    }

    void simulate(ReflexCtx& c) override
    {
        m_fake = 28;
        m_ate = false;
        *m_fed = 0;
        c.offer(QStringLiteral("Deneme: karnım acıktı, pil %18 🪫"), 3500);
    }
    QString selfTest() override
    {
        const Health::Battery b = Health::battery();
        return QStringLiteral("okundu=%1 pil=%2 prizde=%3 yuzde=%4").arg(int(b.ok)).arg(int(b.present)).arg(int(b.plugged)).arg(b.percent);
    }

private:
    const QString kWarned = QStringLiteral("pil/uyari"), kFull = QStringLiteral("pil/doydu");

    void feast(ReflexCtx& c, bool starved)
    {
        m_fed = std::make_shared<double>(0);
        if (starved)
            c.offer(QStringLiteral("Ohh, elektrik! Tam karnım zil çalıyordu ⚡"));
        c.play([fed = m_fed](Playground* pg) { return makeFeast(pg, fed); });
    }
    // Yeniden açılınca aynı açlığı baştan söylemesin
    void warned(News n, int level, ReflexCtx& c)
    {
        m_sense.told(n);
        QSettings().setValue(kWarned, QStringList{QString::number(level), c.now().toString(Qt::ISODate)});
    }
    void recall(ReflexCtx& c)
    {
        const QStringList s = QSettings().value(kWarned).toStringList();
        const qint64 age = QDateTime::fromString(s.value(1), Qt::ISODate).secsTo(c.now());
        if (s.size() == 2 && age >= 0 && age < 6 * 3600)
            m_sense.restore(s[0].toInt());
    }
    bool due(ReflexCtx& c) const
    {
        const qint64 days = m_full.isValid() ? m_full.daysTo(c.now().date()) : 7;
        return days >= 7 || days < 0;
    }
    void trial(double dt, ReflexCtx& c)
    {
        m_fake -= dt;
        if (!m_ate && m_fake < 23 && c.mayAct()) {
            m_ate = true;
            feast(c, true);
        }
        c.look().cond.hunger = m_fake > 0 ? .9 * (1 - *m_fed) : 0;
        c.look().cond.bloat = c.playing() ? .55 * *m_fed : 0;
    }

    Job<Health::Battery> m_look;
    Health::PowerSense m_sense;
    std::shared_ptr<double> m_fed = std::make_shared<double>(0);
    QDate m_full = QSettings().value(kFull).toDate(); // en son "doydum" dediği gün
    bool m_on = false, m_has = false, m_read = false, m_recall = false, m_ate = false;
    double m_next = 0, m_hunger = 0, m_fake = 0;
};

} // namespace

std::unique_ptr<Reflex> makePower() { return std::make_unique<PowerReflex>(); }
