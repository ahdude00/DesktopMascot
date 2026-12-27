#include "DiskCard.h"
#include "FileSys.h"
#include "Job.h"
#include "PetWindow.h"
#include "Reflex.h"

#include <QElapsedTimer>
#include <QSettings>
#include <algorithm>
#include <atomic>

namespace {

// Sistem diski dolunca şişer, haftada en çok bir kez en çok yer kaplayanları göstermeyi önerir. Hiçbir şey silmez.
class DiskFull final : public Reflex {
public:
    ~DiskFull() override { halt(); }
    QString id() const override { return QStringLiteral("disk"); }
    QString label() const override { return QStringLiteral("Disk dolunca uyarır"); }
    void watch(bool on) override
    {
        m_on = on;
        halt();
        m_space.forget();
        m_low = m_asked = false;
        m_found.reset();
        m_next = 90;
        if (m_card)
            m_card->hide();
    }
    bool working() const override { return m_wanted || (m_card && m_card->isVisible()); }

    void tick(double dt, ReflexCtx& c) override
    {
        if (m_card) {
            m_card->tick(dt);
            if (c.hidden())
                m_card->hide();
        }
        if (const auto s = m_space.take()) {
            m_now = *s;
            m_low = DiskScan::low(*s, m_low ? 1.15 : 1); // sınırda gidip gelmesin
        }
        if (auto f = m_scan.take()) {
            m_found = std::move(*f);
            m_foundOn = c.now();
        }
        if (m_wanted && m_found) {
            m_wanted = false;
            show(c);
        }
        if (m_wanted && !m_scan.running())
            scan();
        m_trialT = std::max(0.0, m_trialT - dt);
        if (m_trialT > 0)
            c.look().cond.bloat = .9;
        if (!m_on || m_trialT > 0)
            return;

        m_next = std::min(m_next, c.fast() ? 6.0 : kLook) - dt;
        if (m_next <= 0 && m_space.start(FileSys::systemDisk))
            m_next = kLook;
        c.look().cond.bloat = m_low ? .45 + .55 * DiskScan::tightness(m_now) : 0;
        if (!m_low || m_asked || !due(c) || c.hidden())
            return;
        if (!m_found || m_foundOn.secsTo(c.now()) > 24 * 3600) {
            if (!m_scan.running())
                scan();
            return;
        }
        const QString left = DiskScan::sizeText(m_now.free);
        if (m_found->top.isEmpty()) {
            if (c.offer(QStringLiteral("Şiştim 😮‍💨 Diskte %1 boş yer kaldı").arg(left), 6000))
                mark(c);
        } else if (c.ask(QStringLiteral("Şiştim 😮‍💨 Diskte %1 kaldı. Yer kaplayanlara bakalım mı?").arg(left), QStringLiteral("Göster"),
                         QStringLiteral("Sonra"), [this, &c](ReflexCtx::Answer a) {
                             m_asked = false;
                             if (a != ReflexCtx::Answer::Dropped) // görülmediyse sonra yeniden sorulur
                                 mark(c);
                             if (a == ReflexCtx::Answer::Yes)
                                 show(c);
                         })) {
            m_asked = true;
        }
    }

    QList<Action> actions(ReflexCtx& c) override
    {
        return {{QStringLiteral("Diskte en çok yer kaplayanlar"), [this, &c] {
                     m_wanted = true;
                     m_found.reset();
                     m_space.start(FileSys::systemDisk);
                     c.tell(QStringLiteral("Bir bakayım, biraz sürebilir… 🔍"), 3000);
                 }, !m_wanted}};
    }

    void simulate(ReflexCtx& c) override
    {
        m_trialT = 25;
        const qint64 gb = 1024LL * 1024 * 1024;
        const auto item = [gb](const char* name, const char* place, double size, bool dir) {
            return DiskScan::Item{{}, QString::fromUtf8(name), QString::fromUtf8(place), qint64(size * double(gb)), dir};
        };
        DiskScan::Found f{{item("Tatil videoları", "Videolar", 48, true), item("windows.iso", "İndirilenler", 6.2, false),
                           item("Eski yedek", "Belgeler", 5.1, true), item("Oyun kayıtları", "Videolar", 2.4, true), item("sunum.zip", "Masaüstü", .8, false)}, true};
        c.ask(QStringLiteral("Deneme: diskte 9,1 GB kaldı. Yer kaplayanlara bakalım mı?"), QStringLiteral("Göster"), QStringLiteral("Sonra"),
              [this, &c, f, gb](ReflexCtx::Answer a) {
                  if (a == ReflexCtx::Answer::Yes)
                      present(f, 9 * gb, c);
              });
    }

    QString selfTest() override
    {
        const FileSys::Space s = FileSys::systemDisk();
        QElapsedTimer t;
        t.start();
        DiskScan::Limits l;
        l.seconds = 15;
        const QVector<DiskScan::Root> roots = DiskScan::roots();
        const DiskScan::Found f = DiskScan::biggest(roots, l);
        QString sizes;
        for (const DiskScan::Item& i : f.top)
            sizes += QLatin1Char(' ') + DiskScan::sizeText(i.bytes);
        return QStringLiteral("bos=%1 toplam=%2 dolu=%3 kok=%4 tarama=%5ms hepsi=%6 buyukler:%7")
            .arg(DiskScan::sizeText(s.free), DiskScan::sizeText(s.total)).arg(int(DiskScan::low(s))).arg(roots.size()).arg(t.elapsed()).arg(int(f.whole)).arg(sizes);
    }

private:
    static constexpr int kDays = 7;
    static constexpr double kLook = 15 * 60; // saniye
    const QString kLast = QStringLiteral("disk/son");

    bool due(ReflexCtx& c) const
    {
        const qint64 days = m_last.isValid() ? m_last.daysTo(c.now().date()) : kDays;
        return days >= kDays || days < 0;
    }
    void mark(ReflexCtx& c)
    {
        m_last = c.now().date();
        QSettings().setValue(kLast, m_last);
    }

    void scan()
    {
        m_stop = std::make_shared<std::atomic<bool>>(false);
        m_scan.start([stop = m_stop] {
            FileSys::background();
            return DiskScan::biggest(DiskScan::roots(), {}, stop);
        });
    }
    void halt()
    {
        if (m_stop)
            *m_stop = true;
        m_scan.forget();
        m_wanted = false;
    }

    void show(ReflexCtx& c)
    {
        if (!m_found || m_found->top.isEmpty())
            c.tell(QStringLiteral("Büyük bir şey bulamadım 🤷"), 3000);
        else
            present(*m_found, m_now.free, c);
    }
    void present(const DiskScan::Found& f, qint64 free, ReflexCtx& c)
    {
        if (c.hidden())
            return;
        if (!m_card) {
            m_card = std::make_unique<DiskCard>();
            m_card->onPick = [](const QString& path) {
                if (!path.isEmpty())
                    Job<bool>().start([path] { return FileSys::reveal(path); });
            };
        }
        PetWindow& pet = c.pet();
        m_card->present(f, free, pet.speaker(), pet.scale(), pet.screenArea());
    }

    Job<FileSys::Space> m_space;
    Job<DiskScan::Found> m_scan;
    std::shared_ptr<std::atomic<bool>> m_stop;
    std::optional<DiskScan::Found> m_found;
    QDateTime m_foundOn;
    FileSys::Space m_now;
    QDate m_last = QSettings().value(kLast).toDate(); // son uyarı
    bool m_on = false, m_low = false, m_asked = false, m_wanted = false;
    double m_next = 90, m_trialT = 0;
    std::unique_ptr<DiskCard> m_card;
};

} // namespace

std::unique_ptr<Reflex> makeDisk() { return std::make_unique<DiskFull>(); }
