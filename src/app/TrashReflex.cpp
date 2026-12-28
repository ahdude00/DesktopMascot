#include "DiskScan.h"
#include "DrivePlay.h"
#include "Drives.h"
#include "Job.h"
#include "PetWindow.h"
#include "PlayCore.h"
#include "Reflex.h"

#include <QSettings>
#include <algorithm>

namespace {

// Çöp dolunca yemeyi önerir. Boşaltmak geri alınamaz: her seferinde sorar, yalnızca "Boşalt" denince ve yalnızca
// sorduğu şeyleri boşaltır. Kurallar Trash::empty'de.
class TrashBin final : public Reflex {
public:
    QString id() const override { return QStringLiteral("cop"); }
    QString label() const override { return QStringLiteral("Çöp dolunca boşaltmayı önerir"); }
    void watch(bool on) override
    {
        m_on = on;
        m_look.forget();
        m_big = m_again = false;
        m_next = 120;
        m_retry = m_trialT = 0;
    }
    bool working() const override { return m_work.running() || !m_line.isEmpty(); }

    void tick(double dt, ReflexCtx& c) override
    {
        if (const auto done = m_work.take())
            report(*done);
        speak(dt, c);
        m_trialT = std::max(0.0, m_trialT - dt);
        if (!m_on || m_trialT > 0 || m_work.running())
            return;

        m_next = std::min(m_next, c.fast() ? 6.0 : kLook) - dt;
        m_retry = std::max(0.0, std::min(m_retry, c.fast() ? 6.0 : kRetry) - dt);
        if (const auto bins = m_look.take()) {
            m_big = big(*bins); // sorudaki sayı şu ana ait: hemen sorar, olmazsa sonra yeniden bakıp sorar
            if (m_big && !ask(*bins, c))
                m_retry = kRetry;
            else if (!m_big)
                m_again = false;
        }
        // Sorma zamanı gelmediyse ya da başında değilsen çöpe hiç bakılmaz
        if (m_look.running() || c.hidden() || c.idle() > 300 || !due(c))
            return;
        const bool can = m_retry <= 0 && c.user() != Mind::User::Focused && c.free();
        if ((m_big ? can : m_next <= 0) && m_look.start(Drives::bins))
            m_next = kLook;
    }

    void simulate(ReflexCtx& c) override // gerçek çöpe ne bakar ne dokunur
    {
        m_trialT = 60;
        m_look.forget();
        c.ask(QStringLiteral("Deneme: çöpün 3,4 GB olmuş, yiyeyim mi?"), kYes, kNo, [this, &c](ReflexCtx::Answer a) {
            if (a != ReflexCtx::Answer::Yes)
                return;
            m_meal = std::make_shared<Meal>();
            m_meal->step = Meal::Done;
            tellLater(QStringLiteral("Geğğk! Gerçek olsa 3,4 GB açılırdı 😋"));
            c.play([meal = m_meal](Playground* pg) { return makeMeal(pg, meal); });
        });
    }

    QString selfTest() override
    {
        QString out;
        for (const Drives::Bin& b : Drives::bins())
            out += QStringLiteral(" %1 oge=%2 kayit=%3 bayt=%4").arg(b.drive).arg(b.items).arg(b.names.size()).arg(b.bytes);
        return out.isEmpty() ? QStringLiteral("cop bos") : out.trimmed();
    }

private:
    using How = Trash::Emptied::How;
    static constexpr qint64 kBytes = 2LL * 1024 * 1024 * 1024, kItems = 200;
    static constexpr int kDays = 3, kNoDays = 7;            // sorudan, "Kalsın"dan sonra en az
    static constexpr double kLook = 3600, kRetry = 5 * 60;  // saniye
    const QString kLast = QStringLiteral("cop/son"), kWait = QStringLiteral("cop/bekle");
    const QString kYes = QStringLiteral("Boşalt"), kNo = QStringLiteral("Kalsın");

    static bool big(const QVector<Drives::Bin>& bins)
    {
        const Trash::Sum s = Trash::sum(bins);
        return s.bytes >= kBytes || s.items >= kItems;
    }
    bool due(ReflexCtx& c) const
    {
        const qint64 days = m_last.isValid() ? m_last.daysTo(c.now().date()) : m_wait;
        return m_again || days >= m_wait || days < 0; // eksi: saat geri alınmış
    }
    void rest(int days, ReflexCtx& c)
    {
        m_last = c.now().date();
        m_wait = days;
        QSettings s;
        s.setValue(kLast, m_last);
        s.setValue(kWait, m_wait);
    }

    bool ask(const QVector<Drives::Bin>& bins, ReflexCtx& c)
    {
        const Trash::Sum s = Trash::sum(bins);
        const QString much = s.bytes >= kBytes ? DiskScan::sizeText(s.bytes) : QStringLiteral("%1 parça").arg(s.items);
        const QString question = m_again ? QStringLiteral("Çöpe yeni bir şey atmışsın, şimdi %1. Yiyeyim mi?").arg(much)
                                         : QStringLiteral("Çöpün %1 olmuş, yiyeyim mi?").arg(much);
        if (!c.ask(question, kYes, kNo, [this, &c, bins](ReflexCtx::Answer a) {
                if (a == ReflexCtx::Answer::Yes)
                    empty(bins, c);
                else if (a == ReflexCtx::Answer::No)
                    rest(kNoDays, c);
            }))
            return false;
        m_big = m_again = false;
        rest(kDays, c); // nasıl biterse bitsin, bir daha en erken
        return true;
    }

    void empty(const QVector<Drives::Bin>& asked, ReflexCtx& c)
    {
        const auto meal = std::make_shared<Meal>();
        if (!m_work.start([asked, meal] {
                const Trash::Emptied e = Trash::empty(asked, [&meal] { meal->step = Meal::Eat; });
                meal->step = e.how == How::Yes ? Meal::Done : Meal::No;
                return e;
            }))
            return;
        m_meal = meal;
        c.play([meal](Playground* pg) { return makeMeal(pg, meal); });
    }

    void report(const Trash::Emptied& e)
    {
        if (e.how != How::Yes)
            m_meal->step = Meal::No; // iş yarıda kaldıysa da
        switch (e.how) {
        case How::Yes: {
            const QString much = e.freed.bytes >= 1024 * 1024 ? DiskScan::sizeText(e.freed.bytes) + QStringLiteral(" açıldı") : QStringLiteral("%1 parça gitti").arg(e.freed.items);
            tellLater(e.left ? QStringLiteral("%1, bir kısmını yutamadım 😅").arg(much) : QStringLiteral("Geğğk! %1 😋").arg(much));
            break;
        }
        case How::Changed:
            m_again = true;
            m_next = 0;
            tellLater(QStringLiteral("Çöpe yeni bir şey düşmüş, dokunmadım. Yine sorarım"));
            break;
        case How::Already:
            tellLater(QStringLiteral("Çöp zaten boşalmış, bana kalmamış 🤷"));
            break;
        case How::No:
            tellLater(QStringLiteral("Çöpü boşaltamadım 😕"));
            break;
        }
    }

    // Sonuç geğirirken söylenir; oyun yoksa ya da yarıda kaldıysa hemen. Kendi sorusunun cevabıdır: bütçe olmasa da söyler.
    void tellLater(const QString& text)
    {
        m_line = text;
        m_lineT = 0;
    }
    void speak(double dt, ReflexCtx& c)
    {
        if (m_line.isEmpty() || (c.playing() && m_meal->step == Meal::Done && !m_meal->burped))
            return;
        if (!c.offer(m_line, 5000, true)) {
            m_lineT += dt;
            if (m_lineT < 60 && (m_lineT < 1.5 || !c.free())) // bir uyarının üstüne yazmaz
                return;
            if (c.free())
                c.tell(m_line, 5000);
        }
        m_line.clear();
    }

    Job<QVector<Drives::Bin>> m_look;
    Job<Trash::Emptied> m_work;
    std::shared_ptr<Meal> m_meal;
    QDate m_last = QSettings().value(kLast).toDate(); // son soru
    int m_wait = std::max(kDays, QSettings().value(kWait, kDays).toInt());
    bool m_on = false;
    bool m_big = false;    // son bakışta doluydu
    bool m_again = false;  // sorduktan sonra değişti: beklemeden yeniden sorulacak
    double m_next = 120, m_retry = 0, m_trialT = 0, m_lineT = 0;
    QString m_line;
};

} // namespace

std::unique_ptr<Reflex> makeTrash() { return std::make_unique<TrashBin>(); }
