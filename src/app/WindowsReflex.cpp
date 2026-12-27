#include "DeskPlay.h"
#include "DeskSys.h"
#include "Job.h"
#include "Layout.h"
#include "PetWindow.h"
#include "PlayCore.h"
#include "Reflex.h"
#include "Shover.h"

#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <algorithm>
#include <utility>

namespace {

// Pencereler uzun süre birbirinin üstünde kalırsa dizmeyi önerir. Her seferinde sorar, günde en çok bir kez; sonra on
// dakika boyunca eski yerlerine koyabilir.
class Windows final : public Reflex {
public:
    ~Windows() override
    {
        if (m_shover)
            m_shover->finish(); // yarı yolda pencere bırakmaz
    }
    QString id() const override { return QStringLiteral("pencere"); }
    QString label() const override { return QStringLiteral("Pencereler karışınca dizmeyi önerir"); }

    void watch(bool on) override
    {
        m_on = on;
        m_look.forget();
        m_ready = false;
        m_mess = -1;
        m_messT = 0;
        m_next = 60;
    }
    bool working() const override { return m_shover || m_back.running() || m_plan.running() || m_undoT > 0; }

    void tick(double dt, ReflexCtx& c) override
    {
        slide(dt, c);
        if (const auto n = m_back.take())
            c.tell(*n > 0 ? QStringLiteral("Hepsi eski yerinde 👌") : QStringLiteral("Pencereler değişmiş, ellemedim"), 3000);
        if (const auto w = m_plan.take())
            arrange(*w, c);
        if (!m_on || m_shover || m_plan.running())
            return;

        if (const auto w = m_look.take()) {
            const int mess = Layout::messy(*w);
            m_messT = mess >= 0 && mess == m_mess ? m_messT + m_since : 0; // aynı ekranda ara vermeden
            m_mess = mess;
            m_since = 0;
            m_ready = mess >= 0 && m_asksLimits && Layout::plan(*w, mess).size() >= 3;
        }
        const double every = c.fast() ? 4 : 30;
        m_since += dt;
        m_next = std::min(m_next, every) - dt;
        // Sen yokken ya da tam ekrandayken bakılmaz; o süre dağınıklıktan da sayılmaz
        if (c.hidden() || c.idle() > 120 || !due(c)) {
            m_since = 0;
            m_ready = false;
            return;
        }
        const bool ripe = m_messT >= (c.fast() ? 10 : kMess);
        if (m_next <= 0 && m_look.start([ripe] { return DeskSys::look(ripe); })) {
            m_next = every;
            m_asksLimits = ripe; // boylarını yalnızca sormaya hazırken öğrenir
        }
        if (!m_ready || !ripe || m_asking)
            return;
        const bool asked = c.ask(QStringLiteral("Ortalık karıştı, dizeyim mi? 🪟"), QStringLiteral("Diz"), QStringLiteral("Kalsın"), [this, &c, screen = m_mess](ReflexCtx::Answer a) {
            m_asking = false;
            m_ready = false;
            if (a != ReflexCtx::Answer::Dropped)
                mark(c);
            if (a == ReflexCtx::Answer::Yes)
                begin(screen);
        });
        m_asking = asked;
    }

    QList<Action> actions(ReflexCtx& c) override
    {
        const bool idle = !m_shover && !m_plan.running() && !m_back.running();
        return {{QStringLiteral("Pencereleri şimdi diz"), [this] { begin(-1); }, idle},
                {QStringLiteral("Pencereleri eski yerine koy"), [this, &c] { undo(c); }, idle && m_undoT > 0 && !m_undo.isEmpty(), {}, false, QStringLiteral("↩️"),
                 QStringLiteral("Eski yerine"), QStringLiteral("Pencereler")}};
    }

    void simulate(ReflexCtx& c) override // çizilen sahte pencerelerle
    {
        if (m_shover)
            return;
        const PetWindow& pet = c.pet();
        const QRect a = pet.screenArea();
        const int w = std::min(980, a.width()), h = std::min(560, a.height() * 6 / 10);
        const QRect work(std::clamp(int(pet.feet().x()) - w / 2, a.left(), a.right() + 1 - w), a.bottom() + 1 - h, w, h);
        Layout::World world;
        world.screens = {{work, work, .4}};
        const double at[4][4] = {{.36, .22, .46, .52}, {.18, .10, .50, .55}, {.44, .36, .44, .50}, {.26, .30, .42, .56}};
        for (const auto& r : at) {
            Layout::Window x;
            x.frame = QRect(work.x() + int(r[0] * w), work.y() + int(r[1] * h), int(r[2] * w), int(r[3] * h));
            x.movable = true;
            world.windows.append(x);
        }
        show(world, 0, true, c);
    }

    QString selfTest() override
    {
        const Layout::World w = DeskSys::look(true);
        const auto n = std::count_if(w.windows.begin(), w.windows.end(), [](const Layout::Window& x) { return x.movable; });
        const auto zoomed = std::count_if(w.windows.begin(), w.windows.end(), [](const Layout::Window& x) { return x.zoomed; });
        QString screens;
        for (const Layout::Screen& s : w.screens)
            screens += QStringLiteral(" %1x%2@%3").arg(s.work.width()).arg(s.work.height()).arg(s.scale);
        return QStringLiteral("pencere=%1 dizilebilir=%2 buyuk=%3 karisik=%4 ekran=%5:%6").arg(w.windows.size()).arg(n).arg(zoomed).arg(Layout::messy(w)).arg(w.screens.size()).arg(screens);
    }

private:
    static constexpr double kMess = 10 * 60, kUndo = 10 * 60; // saniye
    const QString kLast = QStringLiteral("pencere/son");

    bool due(ReflexCtx& c) const { return m_last != c.now().date(); }
    void mark(ReflexCtx& c)
    {
        m_last = c.now().date();
        QSettings().setValue(kLast, m_last);
    }

    // Soru dururken pencereler değişmiş olabilir: yerleri şimdiki hâlleriyle bir daha okunur
    void begin(int screen)
    {
        m_screen = screen;
        m_plan.start([] { return DeskSys::look(true); });
    }
    void arrange(const Layout::World& w, ReflexCtx& c)
    {
        int screen = m_screen;
        if (screen < 0) { // menüden: en üstteki pencerenin ekranı
            const auto top = std::find_if(w.windows.begin(), w.windows.end(), [](const Layout::Window& x) { return x.movable; });
            screen = top == w.windows.end() ? -1 : top->screen;
        }
        if (!show(w, screen, false, c))
            c.tell(QStringLiteral("Dizilecek pencere bulamadım 🤷"), 3000);
    }
    bool show(const Layout::World& w, int screen, bool unreal, ReflexCtx& c)
    {
        const QVector<Layout::Place> places = Layout::plan(w, screen);
        if (places.isEmpty())
            return false;
        const QScreen* s = QGuiApplication::screenAt(c.pet().feet().toPoint() - QPoint(0, 10));
        const double room = pushRoom(c.pet()) * (unreal || !s ? 1 : s->devicePixelRatio());
        m_shover = std::make_shared<Shover>(w, places, int(room), unreal);
        m_told = unreal;
        m_undoT = 0;
        if (!c.play([shover = m_shover](Playground* pg) { return makeArranging(pg, shover); }, [shover = m_shover](bool whole) { whole ? shover->release() : shover->finish(); }))
            m_shover->release(); // oyunsuz da kayarlar
        return true;
    }

    void slide(double dt, ReflexCtx& c)
    {
        if (m_shover) {
            if (c.hidden()) // tam ekran bir şey açtın
                m_shover->finish();
            m_shover->tick(dt);
            c.look().cond.sweat = c.playing() ? .55 : 0;
            if (m_shover->moving() || c.playing())
                return;
            m_undo = m_shover->undo();
            m_undoT = m_undo.isEmpty() ? 0 : kUndo;
            m_shover.reset();
        }
        if (m_undoT > 0 && (m_undoT -= dt) <= 0)
            m_undo.clear();
        if (!m_told && m_undoT > kUndo - 20 && c.free()) { // istediği işin cevabı
            m_told = true;
            c.tell(QStringLiteral("Tertemiz ✨ Beğenmezsen tıkla, eski yerine koyarım"), 5000);
        }
    }
    void undo(ReflexCtx& c)
    {
        if (m_undo.isEmpty() || !m_back.start([all = m_undo] { return DeskSys::putBack(all); }))
            return;
        m_undo.clear();
        m_undoT = 0;
        m_told = true;
        c.feel(Mood::Wink, 2);
    }

    Job<Layout::World> m_look, m_plan;
    Job<int> m_back;
    std::shared_ptr<Shover> m_shover;
    QVector<DeskSys::Before> m_undo;
    QDate m_last = QSettings().value(kLast).toDate(); // son sorduğu gün
    bool m_on = false, m_ready = false, m_asking = false, m_asksLimits = false, m_told = true;
    int m_mess = -1, m_screen = -1; // karışık ekran; dizilecek olan
    double m_messT = 0, m_since = 0, m_next = 60, m_undoT = 0;
};

} // namespace

std::unique_ptr<Reflex> makeWindows() { return std::make_unique<Windows>(); }
