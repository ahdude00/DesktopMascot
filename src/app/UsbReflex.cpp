#include "DrivePlay.h"
#include "Drives.h"
#include "Job.h"
#include "PetWindow.h"
#include "PlayCore.h"
#include "Reflex.h"

#include <QHash>
#include <QSet>
#include <QSettings>
#include <QStringList>
#include <algorithm>
#include <utility>

namespace {

// Takılan belleğe koşup koklar; akşama doğru hâlâ takılıysa "unutma" der. Harfi ve etiketi dışında hiçbir şeyine
// bakmaz. Sürücüler ancak Windows bir şeyin takıldığını haber verince bir kez okunur, arada yoklanmaz.
class Usb final : public Reflex {
public:
    QString id() const override { return QStringLiteral("usb"); }
    QString label() const override { return QStringLiteral("Takılan belleği koklar, unutturmaz"); }
    void watch(bool on) override
    {
        Drives::watch(on);
        m_on = on;
        m_look.forget();
        m_here.clear();
        m_gone.clear();
        m_new.clear();
        m_changes = Drives::changes();
        m_primed = false;
        m_want = on;
        m_next = 3;
        m_present = 0;
    }

    void tick(double dt, ReflexCtx& c) override
    {
        if (!m_on)
            return;
        if (const int n = Drives::changes(); n != m_changes) {
            m_changes = n;
            m_want = true;
            m_next = 1.5; // bölümleri ve etiketi arka arkaya gelir
        }
        if (m_want && (m_next -= dt) <= 0 && m_look.start(Drives::sticks))
            m_want = false;
        if (const auto now = m_look.take())
            update(*now, c);
        sniff(dt, c);
        remind(dt, c);
    }

    void simulate(ReflexCtx& c) override
    {
        c.play([](Playground* pg) { return makeSniff(pg, 1, QStringLiteral("Deneme: Hapşu! 🤧 Belleğin tozluymuş")); });
    }

    QString selfTest() override
    {
        QStringList all;
        for (const Drives::Stick& s : Drives::sticks())
            all << QStringLiteral("%1/%2").arg(s.drive).arg(s.device);
        const bool ear = Drives::watch(true);
        Drives::watch(false);
        return QStringLiteral("haberci=%1 bellek=%2 %3").arg(int(ear)).arg(all.size()).arg(all.join(QLatin1Char(' '))).trimmed();
    }

private:
    struct Here {
        Drives::Stick stick;
        QDateTime since; // gördüğümüzden beri
        QDate day;       // hiç çıkarılmadan takılı olduğu ilk gün; program kapanıp açılsa da sürer
    };
    static constexpr int kHour = 17, kDays = 3; // bu saatten sonra; bu kadar gündür takılıysa artık onun yeri orasıdır
    static constexpr int kStay = 3600, kBack = 600; // saniye: en az takılı kalma; aradan döndükten sonra en az
    static constexpr double kFresh = 90;
    const QString kKnown = QStringLiteral("usb/takili"), kTold = QStringLiteral("usb/hatirlatma");

    static QString key(const Drives::Stick& s) { return s.serial ? QString::number(s.serial, 16) : s.drive; }
    // Kilidi açılınca numarası okunur olur, harfi değişebilir: ikisi de yeni bellek değildir
    static bool same(const Drives::Stick& a, const Drives::Stick& b)
    {
        return a.serial && b.serial ? a.serial == b.serial : a.drive == b.drive;
    }

    void update(const QVector<Drives::Stick>& now, ReflexCtx& c)
    {
        QHash<QString, QDate> known;
        if (!m_primed)
            for (const QString& line : QSettings().value(kKnown).toStringList())
                known.insert(line.section(QLatin1Char(' '), 0, 0), QDate::fromString(line.section(QLatin1Char(' '), 1), Qt::ISODate));

        const QDateTime t = c.now();
        QVector<Here> here;
        for (const Drives::Stick& s : now) {
            const auto old = std::find_if(m_here.begin(), m_here.end(), [&](const Here& h) { return same(h.stick, s); });
            if (old != m_here.end()) {
                here << Here{s, old->since, old->day};
                continue;
            }
            const QDate day = known.value(key(s));
            here << Here{s, t, day.isValid() && day <= t.date() ? day : t.date()};
            // Açılışta takılı olan yeni değildir; gevşek takılıp gidip gelen, bölümü sonradan beliren de
            const QDateTime gone = m_gone.value(key(s));
            const bool back = gone.isValid() && gone.secsTo(t) >= 0 && gone.secsTo(t) < 120;
            const bool part = s.device >= 0 && std::any_of(now.begin(), now.end(), [&](const Drives::Stick& o) {
                return o.device == s.device && std::any_of(m_here.begin(), m_here.end(), [&](const Here& h) { return same(h.stick, o); });
            });
            if (m_primed && !back && !part) {
                m_new << s;
                m_newT = kFresh;
            }
        }
        for (const Here& h : std::as_const(m_here))
            if (std::none_of(now.begin(), now.end(), [&](const Drives::Stick& s) { return same(h.stick, s); }))
                m_gone.insert(key(h.stick), t);
        m_new.erase(std::remove_if(m_new.begin(), m_new.end(), [&](const Drives::Stick& n) {
                        return std::none_of(now.begin(), now.end(), [&](const Drives::Stick& s) { return same(n, s); });
                    }), m_new.end());
        m_here = here;
        m_primed = true;

        QStringList lines;
        for (const Here& h : std::as_const(m_here))
            lines << key(h.stick) + QLatin1Char(' ') + h.day.toString(Qt::ISODate);
        QSettings().setValue(kKnown, lines);
    }

    static QString nameOf(const Drives::Stick& s)
    {
        const QString label = s.label.simplified();
        return label.isEmpty() ? s.drive : label.size() > 16 ? label.left(15) + QStringLiteral("…") : label;
    }

    void sniff(double dt, ReflexCtx& c)
    {
        if (m_new.isEmpty())
            return;
        if ((m_newT -= dt) < 0) { // geç kaldı, artık yeni değil
            m_new.clear();
            return;
        }
        if (c.user() == Mind::User::Focused || !c.free())
            return;
        QSet<int> devices;
        int n = 0; // aynı belleğin bölümleri bir sayılır
        for (const Drives::Stick& s : std::as_const(m_new))
            if (s.device < 0 || !devices.contains(s.device)) {
                devices << s.device;
                ++n;
            }
        const QString text = n > 1 ? QStringLiteral("Hapşu! 🤧 İki bellek birden, burnum şaştı")
                                   : QStringLiteral("Hapşu! 🤧 %1 biraz tozluymuş").arg(nameOf(m_new.first()));
        c.play([n, text](Playground* pg) { return makeSniff(pg, n, text); });
        m_new.clear();
    }

    void remind(double dt, ReflexCtx& c)
    {
        if (c.idle() > 300)
            m_present = 0;
        else if (m_present < kBack)
            m_present += c.fast() ? 100 * dt : dt;
        if (m_here.isEmpty() || m_present < kBack || c.idle() > 60)
            return;
        const QDateTime t = c.now();
        if (t.time().hour() < kHour || m_told == t.date())
            return;
        QStringList names;
        for (const Here& h : std::as_const(m_here))
            if (h.since.secsTo(t) >= kStay && h.day.daysTo(t.date()) < kDays)
                names << nameOf(h.stick);
        if (names.isEmpty())
            return;
        if (c.offer(names.size() > 1 ? QStringLiteral("Giderken belleklerini unutma 🔌") : QStringLiteral("Giderken belleğini unutma 🔌 (%1)").arg(names.first()), 6000)) {
            m_told = t.date();
            QSettings().setValue(kTold, m_told);
        }
    }

    Job<QVector<Drives::Stick>> m_look;
    QVector<Here> m_here;
    QHash<QString, QDateTime> m_gone; // ne zaman çıkarıldı
    QVector<Drives::Stick> m_new;     // daha koklanmadı
    QDate m_told = QSettings().value(kTold).toDate();
    bool m_on = false, m_primed = false, m_want = false;
    int m_changes = 0;
    double m_next = 0, m_newT = 0, m_present = 0; // m_present: ne zamandır başındasın
};

} // namespace

std::unique_ptr<Reflex> makeUsb() { return std::make_unique<Usb>(); }
