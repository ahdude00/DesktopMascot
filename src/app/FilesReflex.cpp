#include "FileSys.h"
#include "FilesPlay.h"
#include "Job.h"
#include "PlayCore.h"
#include "Reflex.h"
#include "Tidy.h"

#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>
#include <utility>

namespace {

QString logDir() { return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/toplama"); }

// ---------------------------------------------------------------- İndirilenler'i toplama

class Files final : public Reflex {
public:
    QString id() const override { return QStringLiteral("dosya"); }
    QString label() const override { return QStringLiteral("İndirilenler'i toplar"); }
    QString asks() const override
    {
        return m_ready > 0 ? QStringLiteral("İndirilenler çok dağılmış, %1 dosyayı toplayayım mı?").arg(m_ready)
                           : QStringLiteral("İndirilenler çok dağılmış, toplayayım mı?");
    }
    void watch(bool on) override
    {
        m_on = on;
        m_look.forget();
        m_ready = 0;
        m_line.clear();
        m_trial = false;
        m_next = 60;
        m_rest = 0;
    }
    bool working() const override { return m_work.running(); }

    void tick(double dt, ReflexCtx& c) override
    {
        if (const auto done = m_work.take())
            report(*done, c);
        if (!m_line.isEmpty() && ((m_lineT -= dt) < 0 || (!c.playing() && c.offer(m_line, 5000)))) {
            m_line.clear();
            m_trial = false;
        }
        if (const auto n = m_look.take())
            m_ready = *n;
        if (!m_on || m_trial || m_work.running())
            return;

        m_rest = std::max(0.0, m_rest - dt);
        m_next = std::min(m_next, c.fast() ? 6.0 : kLook) - dt;
        if (m_next <= 0 && m_rest <= 0 && !c.hidden() && m_look.start([now = c.now().toMSecsSinceEpoch()] {
                Tidy::Task t{FileSys::downloads(), logDir()};
                t.now = now;
                return int(Tidy::plan(t).moves.size());
            }))
            m_next = kLook;
        if (m_ready < (m_begun ? kSome : kMany) || c.user() == Mind::User::Focused || !c.mayAct())
            return;
        start(Doing::Self, c);
        c.play(makeFiling);
    }

    QList<Action> actions(ReflexCtx& c) override
    {
        const bool idle = !m_work.running();
        return {{QStringLiteral("İndirilenler'i şimdi topla"), [this, &c] {
                     start(Doing::Asked, c);
                     c.play(makeFiling); // huy kapalıysa oynamaz, iş yine yapılır
                 }, idle},
                {QStringLiteral("Son toplamayı geri al"), [this, &c] { start(Doing::Undo, c); }, idle && Tidy::undoable(logDir())}};
    }

    void simulate(ReflexCtx& c) override
    {
        m_trial = true;
        m_line = QStringLiteral("Deneme: gerçekte 12 dosyayı yerine koyardım 📁");
        m_lineT = 25;
        c.play(makeFiling);
    }

    QString selfTest() override // yalnızca sayar
    {
        const QString dir = FileSys::downloads();
        const Tidy::Plan p = Tidy::plan({dir, logDir()});
        return QStringLiteral("klasor=%1 izinli=%2 okundu=%3 dosya=%4 toplanabilir=%5 yeni=%6 geri-alinabilir=%7")
            .arg(dir.isEmpty() ? 0 : 1).arg(int(Tidy::allowed(dir))).arg(int(p.ok)).arg(p.files).arg(p.moves.size()).arg(p.young)
            .arg(int(Tidy::undoable(logDir())));
    }

private:
    enum class Doing { Self, Asked, Undo };
    static constexpr int kMany = 15, kSome = 5; // ilkinde en az bu kadar dosya; izin aldıktan sonra
    static constexpr double kLook = 30 * 60, kRest = 6 * 3600; // saniye
    const QString kBegun = QStringLiteral("dosya/basladi");

    void start(Doing d, ReflexCtx& c)
    {
        Tidy::Task t;
        t.log = logDir();
        t.now = c.now().toMSecsSinceEpoch();
        t.again = d == Doing::Asked;
        const bool ok = d == Doing::Undo ? m_work.start([log = t.log] { return Tidy::undo(log); }) : m_work.start([t]() mutable {
            t.dir = FileSys::downloads();
            return Tidy::tidy(t);
        });
        if (!ok)
            return;
        m_doing = d;
        m_ready = 0;
        m_rest = kRest;
        m_line.clear();
        m_look.forget(); // toplamadan önce saydıysa eskidi
    }

    void report(const Tidy::Done& r, ReflexCtx& c)
    {
        QString rest;
        if (r.busy > 0)
            rest = QStringLiteral(", %1 tanesi açıktı").arg(r.busy);
        else if (r.left > 0)
            rest = m_doing == Doing::Undo ? QStringLiteral(", %1 tanesi değişmiş").arg(r.left) : QStringLiteral(", %1 tanesine dokunamadım").arg(r.left);

        if (m_doing == Doing::Undo) {
            c.tell(!r.ok ? QStringLiteral("Geri alacak bir şey bulamadım 🤔")
                         : r.moved > 0 ? QStringLiteral("%1 dosyayı eski yerine koydum%2 👌").arg(r.moved).arg(rest)
                         : r.busy > 0  ? QStringLiteral("Dosyalar açık; kapatınca yeniden dene 🙏")
                                       : QStringLiteral("Dosyalar değişmiş ya da taşınmış, ellemedim"),
                   4500);
            return;
        }
        if (r.moved > 0) {
            const bool first = !std::exchange(m_begun, true);
            if (first)
                QSettings().setValue(kBegun, true);
            const QString text = first ? QStringLiteral("%1 dosyayı topladım%2 📁 Geri almak sağ tık menümde").arg(r.moved).arg(rest)
                                       : QStringLiteral("%1 dosyayı topladım%2 📁").arg(r.moved).arg(rest);
            if (m_doing == Doing::Asked) {
                c.tell(text, 5000);
            } else {
                m_line = text;
                m_lineT = 120;
            }
        } else if (m_doing == Doing::Asked) {
            c.tell(!r.ok ? QStringLiteral("İndirilenler'e şu an dokunamıyorum 😕")
                         : r.busy > 0 ? QStringLiteral("Dosyalar açık, sonra toplarım")
                                      : QStringLiteral("Toplanacak eski dosya yok, tertemiz ✨"),
                   3500);
        }
    }

    Job<int> m_look;
    Job<Tidy::Done> m_work;
    Doing m_doing = Doing::Self;
    bool m_begun = QSettings().value(kBegun).toBool();
    bool m_on = false, m_trial = false;
    int m_ready = 0;
    double m_next = 60, m_rest = 0, m_lineT = 0;
    QString m_line;
};

// ---------------------------------------------------------------- yeni inen dosya

// İndirme bitince dosyayı havada tutup bakar; kâğıda tıklarsan klasöründe gösterir. Hiçbir şeyi değiştirmez.
class Arrived final : public Reflex {
public:
    QString id() const override { return QStringLiteral("inen"); }
    QString label() const override { return QStringLiteral("Yeni inen dosyayı gösterir"); }
    void watch(bool) override
    {
        m_look.forget();
        m_seen = {};
        m_file.clear();
        m_next = 5;
        m_gap = 0;
    }

    void tick(double dt, ReflexCtx& c) override
    {
        if (auto s = m_look.take()) {
            if (!s->fresh.isEmpty()) {
                m_file = s->fresh;
                m_fileT = 60;
            }
            m_seen = std::move(*s);
        }
        m_gap = std::max(0.0, m_gap - dt);
        if ((m_next -= dt) <= 0 && !c.hidden() && c.idle() < 300 && m_look.start([before = m_seen] { return look(before); }))
            m_next = c.fast() ? 2 : 8;
        if (m_file.isEmpty())
            return;
        if ((m_fileT -= dt) < 0) {
            m_file.clear();
        } else if (m_gap <= 0 && c.user() != Mind::User::Focused && c.free()) {
            show(std::exchange(m_file, {}), c);
            m_gap = c.fast() ? 5 : 5 * 60; // art arda inenlerde her seferinde oynamaz
        }
    }

    void simulate(ReflexCtx& c) override { show(QStringLiteral("Deneme.pdf"), c); }

    QString selfTest() override
    {
        const Seen s = look({});
        const QString dir = FileSys::downloads();
        const auto web = std::count_if(s.names.begin(), s.names.end(), [&](const QString& n) { return FileSys::fromWeb(dir + QLatin1Char('/') + n); });
        return QStringLiteral("okundu=%1 dosya=%2 internetten=%3").arg(int(s.primed)).arg(s.names.size()).arg(web);
    }

private:
    struct Seen {
        bool primed = false;  // ilk bakıştakiler yeni sayılmaz
        qint64 stamp = 0;     // klasörün son değiştiği an; değişmediyse içine bakılmaz
        int again = 0;        // işareti daha konmamış yeni dosya vardı; bu kadar kez daha bakılacak
        QSet<QString> names;  // tamamlanmış dosyalar
        QString fresh;
    };

    static Seen look(Seen s)
    {
        s.fresh.clear();
        const QString dir = FileSys::downloads();
        const auto at = dir.isEmpty() ? std::nullopt : FileSys::look(dir);
        if (!at || (s.primed && at->changed == s.stamp && s.again == 0))
            return s;
        const auto all = FileSys::list(dir);
        if (!all)
            return s;
        s.stamp = at->changed;
        const qint64 recent = QDateTime::currentMSecsSinceEpoch() - 15 * 60 * 1000;
        QSet<QString> now;
        qint64 newest = 0;
        bool unmarked = false;
        for (const FileSys::Entry& e : *all) {
            if (e.dir || !e.plain() || e.size <= 0 || Tidy::partial(e.name))
                continue;
            if (s.primed && !s.names.contains(e.name) && std::max(e.born, e.changed) > recent) { // geri konan eski dosya yeni değildir
                if (!FileSys::fromWeb(dir + QLatin1Char('/') + e.name)) {
                    unmarked = true; // tarayıcı işaretini adını verdikten biraz sonra koyar
                    if (s.again != 1)
                        continue;
                } else if (e.touched >= newest) {
                    newest = e.touched;
                    s.fresh = dir + QLatin1Char('/') + e.name;
                }
            }
            now << e.name;
        }
        s.again = !unmarked ? 0 : s.again > 0 ? s.again - 1 : 3;
        s.names = now;
        s.primed = true;
        return s;
    }

    static void show(const QString& file, ReflexCtx& c)
    {
        c.play([&file](Playground* pg) {
            return makeCatch(pg, file.mid(file.lastIndexOf(QLatin1Char('/')) + 1), [file] {
                if (file.contains(QLatin1Char('/'))) // denemedeki sahte dosya değilse
                    Job<bool>().start([file] { return FileSys::reveal(file); });
            });
        });
    }

    Job<Seen> m_look;
    Seen m_seen;
    QString m_file;
    double m_next = 5, m_fileT = 0, m_gap = 0;
};

} // namespace

std::unique_ptr<Reflex> makeFiles() { return std::make_unique<Files>(); }
std::unique_ptr<Reflex> makeArrived() { return std::make_unique<Arrived>(); }
