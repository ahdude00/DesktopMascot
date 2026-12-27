#include "Health.h"
#include "HealthPlay.h"
#include "Job.h"
#include "PetWindow.h"
#include "PlayCore.h"
#include "Reflex.h"

#include <QHash>
#include <QSettings>
#include <QSet>
#include <algorithm>
#include <chrono>
#include <optional>
#include <thread>

namespace {

using Health::LoadSense;
using Health::Program;

// Bilgisayar yorulunca Gardi de terler. Uzun sürerse onu yoranı söyler, istersen Görev Yöneticisi'ni açar; hiçbir
// programa dokunmaz. Program adları yalnızca o an kullanılır, hiçbir yere yazılmaz.
class LoadReflex final : public Reflex {
public:
    QString id() const override { return QStringLiteral("yorgun"); }
    QString label() const override { return QStringLiteral("Bilgisayar yorulunca terler"); }

    void watch(bool on) override
    {
        m_on = on;
        m_read.forget();
        m_list.forget();
        m_who.forget();
        m_sense.clear();
        m_suspect.reset();
        m_next = m_nextList = m_cool = 0;
    }

    void tick(double dt, ReflexCtx& c) override
    {
        if (m_fake > 0) {
            trial(dt, c);
            return;
        }
        if (!m_on)
            return;
        if (const auto l = m_read.take())
            m_sense.feed(*l, Health::clock());
        if ((m_next -= dt) <= 0 && m_read.start([front = m_sense.wantsFront()] { return Health::load(front); }))
            m_next = m_sense.every();
        c.look().cond.sweat = m_sense.sweat();

        // Serinleme oyunu: terler terlemez, sonra en çok kırk beş dakikada bir
        m_cool -= dt;
        if (m_sense.sweat() > 0 && m_cool <= 0 && c.mayAct()) {
            c.play([](Playground* pg) { return makeCooling(pg); });
            m_cool = c.fast() ? 60 : 45 * 60;
        }
        blame(dt, c);
    }

    void simulate(ReflexCtx&) override
    {
        m_fake = 28;
        m_played = m_asked = false;
    }

    QString selfTest() override
    {
        const Health::Load a = Health::load(true);
        const QVector<Program> before = Health::programs();
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        const Health::Load b = Health::load(false);
        const QVector<Program> after = Health::programs();
        const double total = b.total - a.total;
        QHash<quint32, double> was;
        for (const Program& p : before)
            was.insert(p.pid, p.cpu);
        double seen = 0;
        int titled = 0;
        for (const Program& p : after)
            seen += std::max(0.0, p.cpu - was.value(p.pid, p.cpu));
        for (int i = 0; i < std::min<int>(10, int(after.size())); ++i)
            titled += !Health::detail(after[i].pid, after[i].born).title.isEmpty();
        return QStringLiteral("okundu=%1 cekirdek=%2 yuk=%3 bellek=%4/%5MB program=%6 bakilanlarin_yuku=%7sn adi_olan=%8/10 onde=%9")
            .arg(int(a.ok && b.ok)).arg(total, 0, 'f', 1).arg(total > 0 ? 100 * (total - b.idle + a.idle) / total : -1, 0, 'f', 0)
            .arg(b.memory).arg(b.memorySize >> 20).arg(after.size()).arg(seen, 0, 'f', 1).arg(titled).arg(a.front.isEmpty() ? 0 : 1);
    }

private:
    struct Suspect {
        Program program;
        LoadSense::Why why; // None: arkada takılmış
        QString name;       // söylenecek ad; daha bakılmadıysa boş
        double left = 90;   // bu kadar saniyede söylenemezse bayatlar
    };

    void blame(double dt, ReflexCtx& c)
    {
        if (auto list = m_list.take()) {
            m_sense.programs(std::move(*list), Health::clock());
            if (!m_suspect && !m_who.running())
                suspect(c);
        }
        const double every = m_sense.wantsPrograms();
        m_nextList = every > 0 ? std::min(m_nextList, every) - dt : 0;
        if (every > 0 && m_nextList <= 0 && m_list.start(Health::programs))
            m_nextList = every;

        if (const auto d = m_who.take(); d && m_suspect) {
            if (d->game)
                m_suspect.reset();
            else
                m_suspect->name = LoadSense::friendly(m_suspect->program.name, d->title);
        }
        if (!m_suspect || m_suspect->name.isEmpty() || m_asking)
            return;
        m_suspect->left -= dt;
        if (m_suspect->left <= 0 || (m_suspect->why != LoadSense::Why::None && m_sense.why() != m_suspect->why)) {
            m_suspect.reset();
            return;
        }
        const Suspect& s = *m_suspect;
        const QString text = s.why == LoadSense::Why::Cpu      ? QStringLiteral("Of, piştim 🥵 Bizi yoran %1. Bakalım mı?")
                             : s.why == LoadSense::Why::Memory ? QStringLiteral("Bellek doldu 🥵 En çok %1 kaplıyor. Bakalım mı?")
                                                               : QStringLiteral("%1 arkada takılmış olabilir 🤔 Bakalım mı?");
        const QString program = s.program.name;
        const bool stuck = s.why == LoadSense::Why::None;
        m_asking = c.ask(text.arg(s.name), QStringLiteral("Göster"), QStringLiteral("Boş ver"), [this, &c, program, stuck](ReflexCtx::Answer a) {
            m_asking = false;
            m_suspect.reset();
            if (a == ReflexCtx::Answer::Dropped)
                return;
            m_told.insert(program, c.now().date());
            if (stuck) {
                m_stuckOn = c.now().date();
                QSettings().setValue(kStuck, m_stuckOn);
            }
            if (a == ReflexCtx::Answer::No)
                m_never.insert(program);
            else if (a == ReflexCtx::Answer::Yes)
                Job<bool>().start(Health::openTaskManager);
        });
    }
    void suspect(ReflexCtx& c)
    {
        const QDate today = c.now().date();
        const auto fine = [&](const std::optional<Program>& p) { return p && !m_never.contains(p->name) && m_told.value(p->name) != today; };
        std::optional<Program> p = m_sense.culprit();
        LoadSense::Why why = m_sense.why();
        if (!fine(p)) {
            p = m_stuckOn != today ? m_sense.stuck() : std::nullopt;
            why = LoadSense::Why::None;
        }
        if (fine(p) && m_who.start([pid = p->pid, born = p->born] { return Health::detail(pid, born); }))
            m_suspect = Suspect{*p, why, {}, 90};
    }

    void trial(double dt, ReflexCtx& c)
    {
        m_fake -= dt;
        c.look().cond.sweat = m_fake > 0 ? 1 : 0;
        if (!m_played && m_fake < 26 && c.mayAct()) {
            m_played = true;
            c.play([](Playground* pg) { return makeCooling(pg); });
        } else if (m_played && !m_asked && !c.playing()) {
            m_asked = c.ask(QStringLiteral("Deneme: bizi yoran Chrome. Bakalım mı?"), QStringLiteral("Göster"), QStringLiteral("Boş ver"), [](ReflexCtx::Answer a) {
                if (a == ReflexCtx::Answer::Yes)
                    Job<bool>().start(Health::openTaskManager);
            });
        }
    }

    const QString kStuck = QStringLiteral("yorgun/takilan"); // yalnızca gün
    Job<Health::Load> m_read;
    Job<QVector<Program>> m_list;
    Job<Health::Detail> m_who;
    LoadSense m_sense;
    std::optional<Suspect> m_suspect;
    QHash<QString, QDate> m_told; // program -> söylediği gün
    QSet<QString> m_never;        // "boş ver" dedikleri; kapanınca unutulur
    QDate m_stuckOn = QSettings().value(kStuck).toDate();
    bool m_on = false, m_asking = false, m_played = false, m_asked = false;
    double m_next = 0, m_nextList = 0, m_cool = 0, m_fake = 0;
};

} // namespace

std::unique_ptr<Reflex> makeLoad() { return std::make_unique<LoadReflex>(); }
