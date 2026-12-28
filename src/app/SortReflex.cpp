#include "DiskScan.h"
#include "Job.h"
#include "PetWindow.h"
#include "PlanCard.h"
#include "PlayCore.h"
#include "Reflex.h"
#include "SortPlay.h"
#include "Sorting.h"
#include "Util.h"
#include "WinSys.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>
#include <utility>

namespace {

using Sorting::Refusal;
using Sorting::Way;

// Verdiğin klasörü düzenler: üstüne bırakırsın ya da menüden seçersin, içine bakıp planını gösterir, "Düzenle" dersen
// yapar. Sen vermeden hiçbir klasöre bakmaz.
class Sorter final : public Reflex {
public:
    ~Sorter() override
    {
        halt();
        delete m_dialog;
    }
    QString id() const override { return QStringLiteral("duzen"); }
    QString label() const override { return QStringLiteral("Üstüne bıraktığın klasörü düzenler"); }

    void watch(bool on) override
    {
        m_on = on;
        if (m_pet)
            m_pet->setOffers(this, on);
        if (on)
            return;
        letGo();
        m_given.clear();
        dismiss();
    }
    bool working() const override
    {
        return m_dialog || !m_given.isEmpty() || m_check.running() || m_st != St::Idle || m_back.running() || m_undoT > 0;
    }

    void tick(double dt, ReflexCtx& c) override
    {
        if (!m_pet)
            meet(c);
        hover(dt, c);
        if (const auto w = m_check.take())
            judge(*w, c);
        if (!m_given.isEmpty() && !c.hidden())
            receive(std::exchange(m_given, {}), c);
        switch (m_st) {
        case St::Idle: break;
        case St::Look: look(dt, c); break;
        case St::Ask: ask(c, dt); break;
        case St::Work: work(dt, c); break;
        }
        if (const auto r = m_back.take())
            m_undone = *r;
        if (m_undone && !c.hidden() && !c.asking()) {
            tellUndone(*m_undone, c);
            m_undone.reset();
        }
        m_undoT = std::max(0.0, m_undoT - dt);
    }

    QList<Action> actions(ReflexCtx& c) override
    {
        const bool idle = m_st != St::Work && !m_back.running();
        const bool can = idle && Sorting::undoable();
        QString name = QDir(Sorting::lastDir()).dirName();
        if (name.size() > 24)
            name = name.left(23) + QStringLiteral("…");
        Action undo{QStringLiteral("Klasör düzenlemesini geri al"), [this, &c] { giveBack(c); }, can};
        if (can && !name.isEmpty())
            undo.label += QStringLiteral(" (%1)").arg(name.replace(QLatin1Char('&'), QStringLiteral("&&")));
        if (m_undoT > 0) {
            undo.icon = QStringLiteral("↩️");
            undo.brief = QStringLiteral("Eski yerine");
            undo.what = QStringLiteral("Dosyalar");
        }
        undo.front = true;
        Action pick{QStringLiteral("Bir klasörü düzenle…"), [this] { choose(); }, idle && !m_dialog};
        pick.front = true;
        return {pick, undo};
    }

    void simulate(ReflexCtx& c) override // sahte bir plan; hiçbir klasöre bakılmaz
    {
        if (m_st == St::Work || m_back.running())
            return;
        dismiss();
        m_trial = true;
        m_found = sample();
        begin(c);
    }

    QString selfTest() override // evin kendisi düzenlenmez
    {
        const Sorting::Survey s = Sorting::survey(QDir::homePath());
        return QStringLiteral("ev-reddi=%1 geri-alinabilir=%2").arg(int(s.refusal == Refusal::Place)).arg(int(Sorting::undoable()));
    }

private:
    enum class St { Idle, Look, Ask, Work };
    enum class What { Gone, Folder, File, Link };
    static constexpr double kUndo = 10 * 60; // saniye

    void meet(ReflexCtx& c)
    {
        m_pet = &c.pet();
        m_pet->setOffers(this, m_on);
        QObject::connect(m_pet, &PetWindow::offering, &m_link, [this](const QStringList& paths) {
            m_goneT = 0;
            if (paths == m_over)
                return; // bacaklarının arasından geçerken çıkıp yeniden girer
            m_over = paths;
            m_overT = 0;
            m_fits = false;
            m_peek.forget();
            if (paths.size() == 1)
                m_peek.start([path = paths.first()] { return whatIs(path); });
        });
        QObject::connect(m_pet, &PetWindow::offerGone, &m_link, [this] { m_goneT = 1e-6; });
        QObject::connect(m_pet, &PetWindow::offered, &m_link, [this](const QStringList& paths) {
            m_given = paths;
            letGo();
        });
    }

    static What whatIs(const QString& path)
    {
        const QFileInfo i(path);
        if (path.endsWith(QLatin1String(".lnk"), Qt::CaseInsensitive) || i.isSymLink() || i.isJunction())
            return What::Link;
        return i.isDir() ? What::Folder : i.exists() ? What::File : What::Gone;
    }

    // ---------------------------------------------------------------- üstünde bir şey sürüklenirken

    void hover(double dt, ReflexCtx& c)
    {
        if (const auto w = m_peek.take())
            m_fits = *w == What::Folder;
        const bool over = !m_over.isEmpty();
        if (over) {
            m_overT += dt;
            // Pencere altından çekilirse "uzaklaştı" haberi hiç gelmeyebilir: tuş bırakıldıysa bitmiştir
            if (m_goneT > 0 || !WinSys::mouseButtonDown())
                m_goneT += dt;
            c.pet().stopWalking();
            c.pet().stopChase();
            c.hold();
            if (m_goneT > .3) {
                if (m_fits && m_overT > .8) { // tam ağzına layık bir şeydi
                    c.feel(Mood::Sad, 1.8);
                    c.sfx(Sound::Fx::Sigh, 1.1, .7);
                }
                letGo();
            } else {
                c.feel(m_fits ? Mood::Happy : Mood::Curious, .2);
            }
        }
        // Kollarını açar, ağzını açar; porsuk arka ayaklarının üstüne kalkar. Oyundayken yalnızca yüzü değişir.
        const bool pose = over && m_fits && !m_over.isEmpty() && c.free() && !c.pet().puppet();
        if (!pose && m_open <= 0)
            return;
        if (c.playing()) { // oyun kollarını kendisi oynatır, bitince de toplar
            m_open = 0;
            return;
        }
        if (pose && m_open <= 0)
            c.sfx(Sound::Fx::Oh, 1.2, .7);
        m_open = clampd(m_open + (pose ? dt / .18 : -dt / .2), 0, 1);
        Robot& r = c.pet().robot();
        r.gape = .75 * m_open;
        r.armBoth = m_open > 0;
        r.armPose = m_open;
        r.armAngle = 118 + 7 * std::sin(m_overT * 9);
        if (pose && r.character().animal())
            r.beast.standT = .15;
    }
    void letGo()
    {
        m_over.clear();
        m_peek.forget();
        m_fits = false;
        m_goneT = 0;
    }

    // ---------------------------------------------------------------- verilen klasör

    // open(): Windows'un penceresi ayrı bir iş parçacığında açılır, Gardi donmaz. show() Qt'nin kendi penceresini açardı.
    void choose()
    {
        if (m_dialog)
            return;
        m_dialog = new QFileDialog(nullptr, QStringLiteral("Hangi klasörü düzenleyeyim?"), QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
        QObject::connect(m_dialog, &QDialog::finished, &m_link, [this] {
            if (QFileDialog* d = std::exchange(m_dialog, nullptr))
                d->deleteLater();
        });
        m_dialog->setFileMode(QFileDialog::Directory);
        m_dialog->setOption(QFileDialog::ShowDirsOnly);
        QObject::connect(m_dialog, &QFileDialog::fileSelected, &m_link, [this](const QString& dir) {
            if (!dir.isEmpty())
                m_given = QStringList(dir);
        });
        m_dialog->open();
    }

    void receive(const QStringList& paths, ReflexCtx& c)
    {
        if (m_st == St::Work || m_back.running()) {
            c.tell(QStringLiteral("Önce elimdekini bitireyim 😅"), 2500);
        } else if (paths.size() > 1) {
            c.tell(QStringLiteral("Bana tek bir klasör ver, sırayla yapalım 📁"), 3500);
        } else {
            m_check.forget();
            m_dir = paths.first();
            m_check.start([path = m_dir] { return whatIs(path); });
        }
    }
    void judge(What w, ReflexCtx& c)
    {
        if (m_st == St::Work || m_back.running()) { // bakılırken "Düzenle" ya da "Geri al" denmiş: süren işin üstüne geçmesin
            c.tell(QStringLiteral("Önce elimdekini bitireyim 😅"), 2500);
            return;
        }
        switch (w) {
        case What::Folder:
            dismiss();
            m_stop = std::make_shared<std::atomic<bool>>(false);
            m_look.start([dir = m_dir, stop = m_stop] { return Sorting::survey(dir, stop); });
            begin(c);
            break;
        case What::File: c.tell(QStringLiteral("Bana bir klasör ver, içini düzenleyeyim 📁"), 3500); break;
        case What::Link: c.tell(QStringLiteral("Bu bir kısayol, klasörün kendisini ver 📁"), 3500); break;
        case What::Gone: c.tell(QStringLiteral("O klasörü bulamadım 🤔"), 3000); break;
        }
    }

    void begin(ReflexCtx& c)
    {
        m_st = St::Look;
        m_t = 0;
        m_shown = false;
        m_enough = std::make_shared<bool>(false);
        if (!m_trial)
            c.summon();
        c.tell(QStringLiteral("Bir bakayım… 🔍"), 20000);
    }
    void look(double dt, ReflexCtx& c)
    {
        const bool long_ = m_t < 9 && m_t + dt >= 9;
        m_t += dt;
        c.hold();
        if (auto s = m_look.take()) {
            m_found = std::move(*s);
            m_stop.reset();
        }
        if (!m_shown && !m_found && long_)
            c.tell(QStringLiteral("Epey kalabalıkmış, biraz daha… 🔍"), 20000);
        if (!m_shown)
            m_shown = c.play([e = m_enough](Playground* pg) { return makeRummage(pg, e); });
        if (!m_found || m_t < 1.7 || c.hidden() || c.asking())
            return;
        *m_enough = true;
        c.clearBubble();
        const bool any = std::any_of(m_found->ways.begin(), m_found->ways.end(), [](const Sorting::Proposal& p) { return p.moving > 0; });
        if (m_found->refusal != Refusal::None || !any || m_found->ways.size() < Sorting::kWays) {
            refuse(m_found->refusal, c);
            dismiss();
            return;
        }
        if (!m_card) {
            m_card = std::make_unique<PlanCard>();
            m_card->onCancel = [this] { m_answer = Answer::Cancel; };
            m_card->onGo = [this](Way w) {
                m_answer = Answer::Go;
                m_way = w;
            };
        }
        m_answer = Answer::None;
        PetWindow& pet = c.pet();
        m_card->present(*m_found, pet.speaker(), pet.scale(), pet.screenArea());
        c.sfx(Sound::Fx::Hmm);
        m_st = St::Ask;
        m_t = 0;
    }
    static void refuse(Refusal why, ReflexCtx& c)
    {
        const auto say = [&](const QString& text) { c.tell(text, 4500); };
        switch (why) {
        case Refusal::Project: say(QStringLiteral("Burası bir proje klasörü, bozmayayım 🙈")); break;
        case Refusal::Program: say(QStringLiteral("Burası bir programın evi, bozulmasın diye ellemiyorum 🙈")); break;
        case Refusal::Place: say(QStringLiteral("Burası bilgisayarın kendi köşesi, içinden bir klasör ver 🙈")); break;
        case Refusal::Drive: say(QStringLiteral("Yalnızca bu bilgisayarın kendi diskinde düzenleyebiliyorum 💾")); break;
        case Refusal::Missing: say(QStringLiteral("Bu klasörü açamadım 🤔")); break;
        case Refusal::Empty: say(QStringLiteral("Burada ortada duran dosya yok ✨")); break;
        case Refusal::None: say(QStringLiteral("Burası zaten derli toplu, dokunmayayım ✨")); return;
        }
        c.feel(Mood::Curious, 2);
    }

    void ask(ReflexCtx& c, double dt)
    {
        m_t += dt;
        m_card->setHeld(c.hidden() || c.asking());
        m_card->tick(dt);
        if (m_card->untouched() < 120) { // cevap beklerken yanında durur; unutulduysa kendi hâline döner
            c.hold();
            c.pet().stopWalking();
            if (m_t < 2.5 && c.free())
                c.pet().glance({m_card->geometry().center().x() > c.pet().feet().x() ? .9 : -.9, -.25}, .2);
        }
        const Answer a = std::exchange(m_answer, Answer::None);
        if (a == Answer::Cancel) {
            c.tell(QStringLiteral("Tamam, hiçbir şeye dokunmadım 👌"), 2500);
            dismiss();
        } else if (a == Answer::Go) {
            start(c);
        }
    }

    // ---------------------------------------------------------------- iş

    void start(ReflexCtx& c)
    {
        const Sorting::Proposal& p = m_found->ways[int(m_way)];
        m_plan = p;
        if (!m_trial && !m_run.start([token = m_found->token, way = m_way] { return Sorting::run(token, way); })) {
            c.tell(QStringLiteral("Şu an yapamadım, birazdan yeniden dene 😕"), 3000);
            dismiss();
            return;
        }
        m_done.reset();
        if (m_trial)
            m_done = Sorting::Result{true, p.moving, 0, 0};
        m_undoT = 0; // artık bir öncekini değil bunu geri alır
        m_found.reset();
        m_st = St::Work;
        m_t = 0;
        m_shown = false;
    }
    void work(double dt, ReflexCtx& c) // iş oyunu beklemez, oyun da işi
    {
        const bool long_ = m_t < 14 && m_t + dt >= 14;
        m_t += dt;
        if (!m_shown && m_t < 2)
            m_shown = c.play(makeSorting);
        if (const auto r = m_run.take())
            m_done = *r;
        if (!m_done && long_ && !c.playing())
            c.tell(QStringLiteral("Kalabalıkmış, sürüyor… 📁"), 4000);
        if (!m_done || c.playing() || (!m_shown && m_t < .5) || c.hidden() || c.asking())
            return;
        tellDone(*m_done, c);
        if (m_done->moved > 0 && !m_trial)
            m_undoT = kUndo;
        m_done.reset();
        m_trial = false;
        m_st = St::Idle;
    }

    void tellDone(const Sorting::Result& r, ReflexCtx& c)
    {
        QString rest;
        if (r.busy > 0)
            rest = QStringLiteral(", %1 açıktı").arg(withSuffix(r.busy));
        else if (r.left > 0)
            rest = QStringLiteral(", %1 yerinde kaldı").arg(withSuffix(r.left));
        if (r.moved <= 0) {
            c.tell(!r.ok ? QStringLiteral("Klasör değişmiş. Bir daha ver, yeniden bakayım 🔍")
                         : r.busy > 0 ? QStringLiteral("Dosyalar açık; kapatınca yeniden ver 🙏")
                                      : QStringLiteral("Dosyalar bu arada değişmiş, hiçbirine dokunmadım"),
                   5000);
            return;
        }
        // Yerinde kalanlar bir klasörü boş bırakmış olabilir: o zaman klasör sayısı söylenmez
        qsizetype least = m_plan.moving;
        for (const Sorting::Target& t : std::as_const(m_plan.targets))
            least = std::min(least, t.files.size());
        const bool all = r.moved + r.busy + r.left <= m_plan.moving && r.busy + r.left < least;
        const qsizetype n = m_plan.targets.size();
        QString text;
        if (m_trial)
            text = QStringLiteral("Deneme: gerçekte %1 dosyayı %2 klasöre koyardım 📁").arg(r.moved).arg(n);
        else if (m_plan.way == Way::Copies)
            text = QStringLiteral("%1 kopyayı ayırdım%2 📁 Silmek sana kalmış").arg(r.moved).arg(rest);
        else if (all && n == 1)
            text = QStringLiteral("%1 dosyayı “%2” klasörüne koydum%3 📁").arg(QString::number(r.moved), m_plan.targets.first().folder.left(30), rest);
        else
            text = QStringLiteral("%1 dosyayı %2 koydum%3 📁").arg(QString::number(r.moved), all ? QStringLiteral("%1 klasöre").arg(n) : QStringLiteral("yerine"), rest);
        if (!m_trial)
            text += QStringLiteral("\nBeğenmezsen tıkla, geri koyarım");
        c.tell(text, 7000);
    }

    void giveBack(ReflexCtx& c)
    {
        if (m_st == St::Work || !m_back.start([] { return Sorting::undo(); }))
            return;
        if (m_st != St::Idle) // gösterilen plan artık eski
            dismiss();
        m_undoT = 0;
        c.tell(QStringLiteral("Geri koyuyorum… ↩️"), 20000);
        c.feel(Mood::Wink, 2);
    }
    static void tellUndone(const Sorting::Result& r, ReflexCtx& c)
    {
        QString rest;
        if (r.busy > 0)
            rest = QStringLiteral(", %1 açıktı").arg(withSuffix(r.busy));
        else if (r.left > 0)
            rest = QStringLiteral(", %1 değişmiş").arg(withSuffix(r.left));
        c.tell(!r.ok ? QStringLiteral("Geri alacak bir şey bulamadım 🤔")
                     : r.moved > 0 ? QStringLiteral("%1 dosyayı eski yerine koydum%2 👌").arg(r.moved).arg(rest)
                     : r.busy > 0  ? QStringLiteral("Dosyalar açık; kapatınca yeniden dene 🙏")
                                   : QStringLiteral("Dosyalar değişmiş ya da taşınmış, ellemedim"),
               4500);
    }

    void halt()
    {
        if (m_stop)
            *m_stop = true;
        m_stop.reset();
        m_look.forget();
    }
    void dismiss() // bakmayı ve planı bırakır; süren taşımaya dokunmaz
    {
        halt();
        if (m_enough)
            *m_enough = true;
        if (m_card)
            m_card->close();
        m_check.forget();
        m_answer = Answer::None;
        if (m_st == St::Work)
            return;
        m_found.reset();
        m_trial = false;
        m_st = St::Idle;
    }

    static Sorting::Survey sample()
    {
        const auto files = [](const QString& pattern, int n) {
            QStringList l;
            for (int i = 1; i <= n; ++i)
                l << pattern.arg(i, 3, 10, QLatin1Char('0'));
            return l;
        };
        const auto plan = [](Way w, const QVector<Sorting::Target>& t, qint64 bytes = 0) {
            Sorting::Proposal p;
            p.way = w;
            p.targets = t;
            p.bytes = bytes;
            for (const Sorting::Target& x : t)
                p.moving += int(x.files.size());
            return p;
        };
        const QStringList photos = files(QStringLiteral("IMG_%1.jpg"), 62), papers = files(QStringLiteral("Rapor %1.pdf"), 31);
        Sorting::Survey s;
        s.dir = QStringLiteral("Deneme klasörü");
        s.files = 148;
        s.ways = {plan(Way::Kind, {{QStringLiteral("Resimler"), false, photos}, {QStringLiteral("Belgeler"), true, papers},
                                   {QStringLiteral("Videolar"), false, files(QStringLiteral("video-%1.mp4"), 12)}, {QStringLiteral("Müzikler"), false, files(QStringLiteral("kayıt %1.mp3"), 9)},
                                   {QStringLiteral("Arşivler"), false, files(QStringLiteral("yedek_%1.zip"), 6)}}),
                  plan(Way::Date, {{QStringLiteral("2026-08 Ağustos"), false, photos}, {QStringLiteral("2026-11 Kasım"), false, papers}}),
                  plan(Way::Kin, {{QStringLiteral("Teklif Acme"), false, {QStringLiteral("teklif acme v1.docx"), QStringLiteral("teklif acme v2.docx"), QStringLiteral("teklif acme son.docx")}}}),
                  plan(Way::Copies, {{QStringLiteral("Kopyalar"), false, files(QStringLiteral("IMG_%1 (1).jpg"), 14)}}, 96LL << 20)};
        return s;
    }

    PetWindow* m_pet = nullptr;
    QObject m_link; // Gardi'nin sinyallerine bununla bağlanır; huy yıkılınca bağ kopar
    bool m_on = false;

    QStringList m_over, m_given; // üstünde sürüklenen; verilen
    Job<What> m_peek, m_check;
    bool m_fits = false;
    double m_overT = 0, m_goneT = 0, m_open = 0;
    QFileDialog* m_dialog = nullptr;

    St m_st = St::Idle;
    double m_t = 0;
    bool m_shown = false, m_trial = false; // gösterisi başladı; deneme
    QString m_dir;
    Sorting::Stop m_stop;
    Job<Sorting::Survey> m_look;
    std::optional<Sorting::Survey> m_found;
    std::shared_ptr<bool> m_enough;
    std::unique_ptr<PlanCard> m_card;
    enum class Answer { None, Go, Cancel } m_answer = Answer::None;
    Way m_way = Way::Kind;
    Sorting::Proposal m_plan;
    Job<Sorting::Result> m_run, m_back;
    std::optional<Sorting::Result> m_done, m_undone;
    double m_undoT = 0;
};

} // namespace

std::unique_ptr<Reflex> makeSorter() { return std::make_unique<Sorter>(); }
