#include "Character.h"
#include "Clip.h"
#include "DeskSys.h"
#include "FileSys.h"
#include "Guest.h"
#include "Helm.h"
#include "Job.h"
#include "LinkCard.h"
#include "LinkPlay.h"
#include "PetWindow.h"
#include "PlayCore.h"
#include "Reflex.h"
#include "Util.h"

#include "Station.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QVersionNumber>
#include <algorithm>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <utility>

namespace {

using gardi::Failure;
using gardi::Key;
using gardi::Outcome;
using gardi::Station;

QString qs(const std::string& s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); }
QString shortened(const QString& s, int n) { return s.size() <= n ? s : s.left(n - 1).trimmed() + QStringLiteral("…"); }
gardi::fs::path pathOf(const QString& s) { return gardi::pathOf(s.toStdString()); }

// Station kendi iş parçacıklarından haber verir; hepsi buradan ana döngüye geçer. Huy yıkılınca kapanır, geç kalan haber düşer.
struct Relay {
    std::mutex lock;
    QObject* to = nullptr;
    template <typename F>
    void post(F f)
    {
        const std::lock_guard<std::mutex> hold(lock);
        if (to)
            QMetaObject::invokeMethod(to, std::move(f), Qt::QueuedConnection);
    }
    void close()
    {
        const std::lock_guard<std::mutex> hold(lock);
        to = nullptr;
    }
};

// Kabloyla bağlı öbür bilgisayar: eşleşir, üstüne bırakılanı götürür. Bağlantının kendisi gardi-link'te; bu bilgisayar
// yalnızca arar, dinlemez. Hiç eşleşilmediyse ağa hiç çıkılmaz.
//
// Oradaki Karşılayıcı'ya kendi programını da yollar (Guest::pack): o hazır olunca Gardi öbür ekranda gerçekten görünür.
// Aynı anda tek Gardi: buradan çıkınca orada belirir, oradan ayrılınca (ya da kablo çıkınca) buraya döner.
class LinkReflex final : public Reflex {
public:
    ~LinkReflex() override
    {
        if (m_pet) {
            m_pet->taker = nullptr;
            m_pet->setOffers(this, false);
        }
        m_relay->close();
        m_helm->stop();
        m_clip.reset(); // süren gönderme yarıda kalır
        m_station.reset(); // bağlantıya güle güle der, en çok bir iki saniye sürer
    }
    QString id() const override { return QStringLiteral("baglanti"); }
    QString label() const override { return QStringLiteral("Dosyalarını öbür bilgisayara taşır"); }

    void watch(bool on) override
    {
        m_on = on;
        if (on)
            return;
        if (m_card)
            m_card->close();
        drop();
    }
    bool working() const override { return m_card && m_card->isOpen(); }

    void tick(double dt, ReflexCtx& c) override
    {
        if (!m_c)
            meet(c);
        if (m_on && !m_station && !std::exchange(m_looked, true) && QFileInfo::exists(store()))
            open(); // daha önce eşleşilmiş
        if (m_card) {
            m_card->setHeld(c.hidden() || c.asking());
            m_card->tick(dt);
            if (m_card->isOpen() && !c.hidden())
                c.hold();
            if (m_card->isOpen() && m_card->page() == LinkCard::Page::Home && (m_homeT -= dt) <= 0) {
                m_homeT = .5;
                fillHome(c); // bağlandı, koptu, yenilendi
            }
        }
        if ((m_oldGreeter || m_offerHelm) && !c.hidden() && m_line.isEmpty() && !m_trip && !m_away && (m_askT -= dt) <= 0) {
            m_askT = 1;
            m_oldGreeter ? offerGreeter(c) : offerHelm(c);
        }
        if (m_waitNew && (m_waitNewT -= dt) <= 0) {
            const Key k = *std::exchange(m_waitNew, std::nullopt);
            if (m_stale.count(k))
                needGreeter(k);
        }
        if (!m_reach.empty())
            watchScreens(dt);
        follow(dt, c);
        if (const auto dir = m_kind.take())
            decide(*dir, c);
        if (const auto s = m_sending.take())
            sent(*s, c);
        else if (!m_queue.isEmpty() && !m_sending.running())
            scan();
        m_gotT = std::max(0.0, m_gotT - dt);
        travel(dt, c);
        if (const auto p = m_packing.take())
            packed(*p);
        if (m_trip) { // çıkamazsa (pencerenin üstünde, tam ekran…) dosya yine gider, yalnızca sözle söylenir
            c.hold();
            if (c.play([trip = m_trip](Playground* pg) { return makeTrip(pg, trip); }, [this, &c](bool whole) {
                    c.visiting(false);
                    back(whole);
                })) {
                m_away = std::exchange(m_trip, nullptr);
                m_awayT = 0;
            } else if ((m_tripT -= dt) <= 0) {
                m_trip.reset();
            }
        }
        if (!m_line.isEmpty() && !m_trip && !c.playing() && !c.hidden()) { // dönüşünü bekler
            c.tell(std::exchange(m_line, {}), 5000);
        }
    }

    // Hepsi Gardi'ye tıklayınca açılan halkada: "Bilgisayar" düğmesi, arkasında tek kart. Sağ tık menüsüne bir şey koymaz.
    QList<Action> actions(ReflexCtx& c) override
    {
        QList<Action> all;
        const auto ring = [&](const QString& icon, const QString& brief, std::function<void()> run) {
            Action a{brief, std::move(run), m_on};
            a.icon = icon;
            a.brief = brief;
            a.ring = true;
            all << a;
        };
        ring(QStringLiteral("🖥️"), QStringLiteral("Bilgisayar"), [this, &c] { openHome(c); });
        if (m_gotT > 0)
            ring(QStringLiteral("📦"), QStringLiteral("Gelenler"), [this] { reveal(m_got); });
        return all;
    }

    void simulate(ReflexCtx& c) override // kimseye bağlanmaz, hiçbir şey göndermez
    {
        const auto trip = std::make_shared<Trip>();
        trip->name = QStringLiteral("Tatil");
        trip->progress = .6;
        trip->done = true;
        c.play([trip](Playground* pg) { return makeTrip(pg, trip); }, [&c](bool whole) {
            if (whole)
                c.tell(QStringLiteral("Deneme: gerçekte “Tatil” klasörünü öbür bilgisayara götürürdüm 📦"), 4500);
        });
    }

    QString selfTest() override // kimseye bir şey sormaz
    {
        int all = 0, cables = 0;
        for (const gardi::Adapter& a : gardi::adapters())
            ++all, cables += a.cable();
        return QStringLiteral("eslesme=%1 kart=%2 kablo=%3 karsilayici=%4").arg(int(QFileInfo::exists(store()))).arg(all).arg(cables).arg(int(QFileInfo::exists(greeter())));
    }

private:
    struct Going { // götürülen
        QString name, who;
        Key to{};
        std::shared_ptr<Trip> trip;
        bool greeter = false; // yeni Karşılayıcı
    };
    static constexpr int kAsks = 3;
    struct Order {
        Key to{};
        QStringList paths;
    };
    struct Sent {
        std::optional<gardi::TransferId> id;
        Order order;
        int skipped = 0;
    };
    static constexpr double kGot = 10 * 60, kSetOff = 4, kNoAnswer = 6, kReturn = 12, kFollow = 1.5, kRenew = 90; // saniye
    static constexpr int kPushes = 2;

    static QString folder() { return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/baglanti"); }
    static QString store() { return folder() + QStringLiteral("/baglanti.gizli"); }
    static QString greeter() { return QCoreApplication::applicationDirPath() + QStringLiteral("/Karsilayici.exe"); }

    // ---------------------------------------------------------------- istasyon

    void meet(ReflexCtx& c)
    {
        m_c = &c;
        m_pet = &c.pet();
        m_pet->taker = [this](const QStringList& paths) {
            if (!m_on || paths.isEmpty() || peers().empty())
                return false;
            for (const QString& p : paths) // öncekine daha karar verilmediyse birlikte gider
                if (!m_dropped.contains(p))
                    m_dropped << p;
            m_kind.forget();
            m_kind.start([first = m_dropped.first(), n = m_dropped.size()] { return n == 1 && QFileInfo(first).isDir(); });
            return true;
        };
        m_relay->to = &m_link;
    }

    void open()
    {
        if (m_station)
            return;
        Station::Options o;
        o.data = pathOf(folder());
        o.name = QSysInfo::machineHostName().toStdString();
        o.version = QCoreApplication::applicationVersion().toStdString();
        o.folder = [](gardi::Cargo kind) {
            const QString in = FileSys::downloads();
            if (kind != gardi::Cargo::Files || in.isEmpty()) // bu bilgisayar kimseden program almaz
                return gardi::fs::path();
            const QString to = in + QStringLiteral("/Gardi");
            QDir().mkpath(to);
            return pathOf(to);
        };
        const auto r = m_relay;
        Station::Events e;
        e.found = [this, r](const std::vector<gardi::Found>& f) { r->post([this, f] { found(f); }); };
        e.paired = [this, r](const std::optional<gardi::Peer>& p, Failure f) { r->post([this, p, f] { paired(p, f); }); };
        e.linked = [this, r](const gardi::Linked& l) { r->post([this, l] { linkedTo(l); }); };
        e.note = [this, r](const Key& k, const std::string& title, const gardi::Bytes& b) {
            if (title == "gardi")
                r->post([this, k, b] { heard(k, QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char*>(b.data()), qsizetype(b.size()))).object()); });
        };
        e.clip = [this, r](const Key& k, gardi::Bytes all) {
            r->post([this, k, all = std::move(all)]() mutable {
                if (m_clip && clipOn(k))
                    m_clip->take(k, std::move(all));
            });
        };
        e.input = [this, r, h = m_helm](const Key& k, const std::string& line) {
            if (const auto a = gardi::readAct(line); a && a->what == gardi::Act::Screen)
                r->post([this, k, a = *a] { screenOf(k, a); });
            else
                h->heard(k, line);
        };
        e.unlinked = [this, r](const Key& k, Failure f) { r->post([this, k, f] { unlinked(k, f); }); };
        e.progress = [this, r](const gardi::Progress& p) { r->post([this, p] { progress(p); }); };
        e.finished = [this, r](const gardi::Progress& p, const Outcome& x) { r->post([this, p, x] { finished(p, x); }); };
        m_station = std::make_shared<Station>(std::move(o), std::move(e));
        offers();
    }
    // Kapanması bir iki saniye sürebilir: Gardi donmasın diye başka yerde
    void drop()
    {
        m_kind.forget();
        m_sending.forget();
        m_queue.clear();
        m_trip.reset();
        if (m_away)
            m_away->home = m_away->done = true;
        m_helm->stop();
        m_clip.reset();
        m_reach.clear();
        m_clips.clear();
        m_stale.clear();
        m_pushes.clear();
        m_waitNew.reset();
        m_offerHelm.reset();
        m_oldGreeter.reset();
        m_ready.clear();
        m_guests.clear();
        m_packs.clear();
        m_packing.forget();
        m_pack.reset();
        for (auto& [id, g] : m_going)
            if (g.trip)
                g.trip->done = true;
        m_going.clear();
        m_looked = false;
        if (m_station)
            std::thread([s = std::exchange(m_station, nullptr)]() mutable { s.reset(); }).detach();
        offers();
    }

    std::vector<gardi::Peer> peers() const { return m_station ? m_station->store().peers() : std::vector<gardi::Peer>(); }
    bool linked(const Key& k) const
    {
        const auto all = m_station ? m_station->links() : std::vector<gardi::Linked>();
        return std::any_of(all.begin(), all.end(), [&](const gardi::Linked& l) { return l.key == k; });
    }
    QString nameOf(const Key& k) const
    {
        for (const gardi::Peer& p : peers())
            if (p.key == k)
                return shortened(qs(p.name), 28);
        return QStringLiteral("Öbür bilgisayar");
    }
    void offers() // eşleşilen biri varken üstüne her şey bırakılabilir
    {
        if (m_pet)
            m_pet->setOffers(this, m_on && !peers().empty());
    }
    static QString oldKey(const Key& k) { return QStringLiteral("baglanti/eskiKalsin/") + qs(gardi::hex(k.data(), 8)); }

    // ---------------------------------------------------------------- öbür bilgisayarın ekranı nerede

    static QString placeKey(const Key& k) { return QStringLiteral("baglanti/yer/") + qs(gardi::hex(k.data(), 8)); }
    static QString screenKey(const Key& k) { return QStringLiteral("baglanti/ekran/") + qs(gardi::hex(k.data(), 8)); }
    static QString sideKey(const Key& k) { return QStringLiteral("baglanti/yan/") + qs(gardi::hex(k.data(), 8)); } // önceki sürüm: -1 sol, 1 sağ
    static gardi::Box boxOf(const QRect& r) { return {r.left(), r.top(), r.left() + r.width(), r.top() + r.height()}; }
    gardi::Desk desk() const
    {
        std::vector<gardi::Box> mine;
        for (const Layout::Screen& s : m_screens)
            mine.push_back(boxOf(s.whole));
        return gardi::Desk(std::move(mine));
    }
    // Masadaki gerçek boyuna yakın: iki bilgisayarın ekran ölçeği hesaba katılır. Söylemediyse sıradan bir ekran sayılır.
    QSize sizeOf(const Key& k) const
    {
        const QRect r = QSettings().value(screenKey(k), QRect(0, 96, 1920, 1080)).toRect(); // y: ölçeği (dpi)
        double mine = 1;
        for (const Layout::Screen& s : m_screens)
            if (s.whole.contains(0, 0))
                mine = s.scale;
        const double times = mine * 96 / std::max(48, r.top());
        return {std::max(200, int(r.width() * times)), std::max(200, int(r.height() * times))};
    }
    // Ekranların değişmiş olabilir: kayıtlı yere en yakın kenara yapışır
    gardi::Box placeOf(const Key& k) const
    {
        const gardi::Desk mine = desk();
        const QSize size = sizeOf(k);
        const QSettings s;
        QPoint at = s.value(placeKey(k)).toPoint();
        if (!s.contains(placeKey(k))) {
            const gardi::Box all = mine.all();
            at = {s.value(sideKey(k), 1).toInt() < 0 ? all.l - size.width() : all.r, (all.t + all.b - size.height()) / 2};
        }
        return mine.snap(boxOf(QRect(at, size)));
    }
    int side(const Key& k) const // Gardi'nin çıkacağı kenar; öbür ekran üstte ya da alttaysa ona yakın olan
    {
        const gardi::Box b = placeOf(k), all = desk().all();
        return b.l + b.r < all.l + all.r ? -1 : 1;
    }
    QString edgeOf(const Key& k) const // farenin dayanacağı kenar
    {
        const gardi::Box b = placeOf(k);
        for (const Layout::Screen& s : m_screens) {
            const gardi::Box m = boxOf(s.whole);
            if (b.t < m.b && b.b > m.t && (b.l == m.r || b.r == m.l))
                return b.l == m.r ? QStringLiteral("sağ") : QStringLiteral("sol");
            if (b.l < m.r && b.r > m.l && (b.t == m.b || b.b == m.t))
                return b.t == m.b ? QStringLiteral("alt") : QStringLiteral("üst");
        }
        return QStringLiteral("yan");
    }
    // ---------------------------------------------------------------- eşleşilen bilgisayarın sayfası

    void openHome(ReflexCtx& c)
    {
        const auto all = peers();
        if (all.empty())
            return pair(c); // daha kimse yok: doğrudan ekleme
        const auto known = [&](const Key& k) { return std::any_of(all.begin(), all.end(), [&](const gardi::Peer& p) { return p.key == k; }); };
        if (!known(m_home) || !linked(m_home)) {
            const auto it = std::find_if(all.begin(), all.end(), [this](const gardi::Peer& p) { return linked(p.key); });
            m_home = (it == all.end() ? all.front() : *it).key;
        }
        m_sure = false;
        m_screens = DeskSys::screens();
        c.clearBubble();
        card(c);
        fillHome(c);
    }
    void fillHome(ReflexCtx& c)
    {
        const Key k = m_home;
        const bool here = linked(k), on = helmOn(k), there = m_away && m_awayTo == k;
        QList<LinkCard::Row> rows;
        m_homeRuns.clear();
        const auto row = [&](const QString& icon, const QString& title, const QString& hint, std::function<void()> run, bool enabled = true, std::optional<bool> tick = {}) {
            rows << LinkCard::Row{title, hint, icon, tick, enabled};
            m_homeRuns.push_back(std::move(run));
        };
        if (QFileInfo::exists(helmExe()))
            row(QStringLiteral("🖱️"), QStringLiteral("Fare ve klavye"),
                !on                  ? QStringLiteral("Ekranın kenarından oraya geçsin")
                : m_helmFailed       ? QStringLiteral("Yardımcı açılmadı, güvenlik programına bak")
                : !here              ? QStringLiteral("Kablo takılınca geçer")
                : !m_reach.count(k)  ? QStringLiteral("Karşılayıcı yenilenince geçer")
                                     : QStringLiteral("%1 kenara dayan, dönüş Ctrl+Alt+Esc").arg(edgeOf(k).left(1).toUpper() + edgeOf(k).mid(1)),
                [this, k, &c] { setHelm(k, !helmOn(k) || m_helmFailed, c, false); }, true, on && !m_helmFailed);
        row(QStringLiteral("📋"), QStringLiteral("Kopyaladıklarım"),
            on && here && !m_clips.count(k) ? QStringLiteral("Karşılayıcı yenilenince geçer") : QStringLiteral("Metin ve resim fareyle birlikte geçsin"), [this, k] { setClip(k, !clipOn(k)); }, on,
            on && clipOn(k));
        row(QStringLiteral("🖥️"), QStringLiteral("Ekranının yeri"), QStringLiteral("Şimdi %1 tarafta. Değiştirmek için tıkla").arg(edgeOf(k)), [this, k, &c] { openPlace(k, c); });
        row(QStringLiteral("👋"), there ? QStringLiteral("Gardi'yi geri çağır") : QStringLiteral("Gardi oraya gitsin"),
            there ? QString() : !here ? QStringLiteral("Kablo takılınca") : m_ready.count(k) ? QStringLiteral("Çağırana kadar orada kalır") : QStringLiteral("Gardi oraya taşınıyor, biraz sonra"),
            [this, k, there, &c] {
                m_card->close();
                there ? recall() : visit(k, c);
            },
            there || (m_ready.count(k) && !m_away && !m_trip));
        if (m_old.count(k))
            row(QStringLiteral("🔄"), QStringLiteral("Karşılayıcı'yı yenile"), QStringLiteral("Eski sürüm: bazı yenilikler orada çalışmaz"), [this, k] {
                m_card->close();
                order(k, {greeter()});
            }, here);
        if (std::any_of(m_going.begin(), m_going.end(), [&](const auto& g) { return g.second.to == k; }))
            row(QStringLiteral("✋"), QStringLiteral("Götürdüğünden vazgeç"), {}, [this, k] {
                for (const auto& [id, g] : std::map<gardi::TransferId, Going>(m_going))
                    if (g.to == k)
                        m_station->cancel(id);
            });
        row(QStringLiteral("🗑️"), m_sure ? QStringLiteral("Emin misin? Bir daha tıkla") : QStringLiteral("Bu bilgisayarı unut"), QStringLiteral("Yeniden bağlanmak için kod gerekir"), [this, k, &c] {
            if (!std::exchange(m_sure, true))
                return;
            m_sure = false;
            const QString who = nameOf(k);
            m_card->close();
            if (m_station && m_station->forget(k))
                c.tell(QStringLiteral("%1 ile artık konuşmuyoruz 👋").arg(who), 3500);
            offers();
            steer();
        });
        const QString state = !here              ? QStringLiteral("Kablo bekleniyor")
                              : m_old.count(k)   ? QStringLiteral("Bağlı, Karşılayıcı eski")
                              : m_stale.count(k) ? QStringLiteral("Bağlı, Karşılayıcı yenileniyor")
                                                 : QStringLiteral("Bağlı");
        m_card->showHome(shortened(nameOf(k), 30), state, rows, peers().size() > 1);
    }
    void nextHome(ReflexCtx& c)
    {
        const auto all = peers();
        const auto it = std::find_if(all.begin(), all.end(), [this](const gardi::Peer& p) { return p.key == m_home; });
        if (all.empty())
            return;
        m_home = (it == all.end() || it + 1 == all.end() ? all.front() : *(it + 1)).key;
        m_sure = false;
        fillHome(c);
    }

    void openPlace(const Key& k, ReflexCtx& c)
    {
        m_screens = DeskSys::screens();
        m_placing = k;
        QList<QRect> mine;
        for (const Layout::Screen& s : m_screens)
            mine << s.whole;
        const gardi::Box b = placeOf(k);
        c.clearBubble(); // yerine kart açılıyor
        card(c).showPlace(shortened(nameOf(k), 24), mine, {b.l, b.t, b.r - b.l, b.b - b.t});
    }
    void screenOf(const Key& k, const gardi::Act& a) // karşıdan geldi: kendi ekranını söyledi
    {
        QSettings().setValue(screenKey(k), QRect(0, a.c, a.a, a.b));
        steer();
    }
    void watchScreens(double dt) // monitör takılıp çıkarılabilir
    {
        if ((m_screensT -= dt) > 0)
            return;
        m_screensT = 2;
        const auto same = [](const Layout::Screen& a, const Layout::Screen& b) { return a.whole == b.whole && a.scale == b.scale; };
        const auto now = DeskSys::screens();
        if (std::equal(now.begin(), now.end(), m_screens.begin(), m_screens.end(), same))
            return;
        m_screens = now;
        steer();
    }

    void unlinked(const Key& k, Failure f)
    {
        offers();
        m_ready.erase(k);
        m_reach.erase(k);
        if (m_offerHelm == k)
            m_offerHelm.reset();
        if (m_oldGreeter == k)
            m_oldGreeter.reset();
        steer();
        if (m_away && m_awayTo == k) // orada kapandı: yalnız kalmayalım
            m_away->home = true;
        if (f == Failure::NotPaired)
            m_c->offer(QStringLiteral("%1 beni unutmuş 🥺 Üstüme tıkla, Bilgisayar’dan yeniden ekle").arg(nameOf(k)), 5000, true);
        else if (f == Failure::OtherVersion)
            m_c->offer(QStringLiteral("%1 ile anlaşamıyoruz: oradaki Karşılayıcı'nın sürümü başka").arg(nameOf(k)), 5000);
    }

    // ---------------------------------------------------------------- eşleşme

    LinkCard& card(ReflexCtx& c)
    {
        if (!m_card) {
            m_card = std::make_unique<LinkCard>();
            m_card->onPick = [this](int i) {
                if (i >= int(m_found.size()))
                    return;
                m_chosen = m_found[size_t(i)];
                m_station->search(false);
                m_card->showCode(shortened(qs(m_chosen.name), 30));
            };
            m_card->onCode = [this](const QString& code) {
                m_card->showBusy(QStringLiteral("Eşleşiyoruz"));
                m_station->pair(m_chosen.at, code.toStdString(), m_wide); // kablo dışındaysa adresini de sakla
            };
            m_card->onWide = [this] {
                m_wide = true;
                m_card->setWide(true);
                m_station->searchWide();
            };
            m_card->onGreeter = [this] { showGreeter(); };
            m_card->onWhere = [this](int i) { where(i); };
            m_card->onAdd = [this, &c] { pair(c); };
            m_card->onNext = [this, &c] { nextHome(c); };
            m_card->onChoice = [this, &c](int i) {
                if (i >= int(m_homeRuns.size()))
                    return;
                const auto run = m_homeRuns[size_t(i)]; // çalışırken liste yenilenebilir
                const bool sure = m_sure;
                run();
                if (sure)
                    m_sure = false; // araya başka bir satır girdi
                if (m_card->isOpen() && m_card->page() == LinkCard::Page::Home)
                    fillHome(c);
            };
            m_card->onPlaced = [this](const QRect& r) {
                QSettings().setValue(placeKey(m_placing), r.topLeft());
                steer();
            };
            m_card->onPlaceDone = [this, &c] {
                if (helmOn(m_placing) && m_reach.count(m_placing))
                    explain(m_placing, c);
            };
            m_card->onClose = [this] {
                if (m_station)
                    m_station->search(false);
                m_dropped.clear();
            };
        }
        PetWindow& pet = c.pet();
        m_card->place(pet.speaker(), pet.scale(), pet.screenArea());
        return *m_card;
    }

    void pair(ReflexCtx& c)
    {
        if (!m_c)
            meet(c);
        open();
        if (!m_station->store().saved()) {
            c.tell(QStringLiteral("Eşleşmeyi saklayacağım dosyayı yazamıyorum 😕"), 4000);
            return;
        }
        m_wide = false;
        m_found.clear();
        card(c).showSearch();
        m_station->search(true);
        c.feel(Mood::Curious, 3);
    }

    void found(const std::vector<gardi::Found>& f)
    {
        if (!m_card || !m_card->isOpen() || m_card->page() != LinkCard::Page::Search)
            return;
        // Bütün ağlara tek seferlik sorulan cevaplar, ardından gelen kablo turunda kaybolmasın
        if (m_wide) {
            for (const gardi::Found& x : f)
                if (std::none_of(m_found.begin(), m_found.end(), [&](const gardi::Found& y) { return y.instance == x.instance; }))
                    m_found.push_back(x);
        } else {
            m_found = f;
        }
        QList<LinkCard::Row> rows;
        for (const gardi::Found& x : m_found)
            rows << LinkCard::Row{qs(x.name).simplified(), QStringLiteral("Kod bekliyor · %1").arg(qs(x.at.text()).section(QLatin1Char('%'), 0, 0))};
        m_card->setFound(rows);
    }

    void paired(const std::optional<gardi::Peer>& p, Failure f)
    {
        offers();
        if (!m_card)
            return;
        if (p) {
            m_card->showDone(QStringLiteral("%1 artık arkadaşım.\nÜstüme bir dosya bırak, götüreyim.").arg(shortened(qs(p->name), 28)));
            m_c->feel(Mood::Happy, 3);
            m_c->sfx(Sound::Fx::Tada);
        } else if (m_card->isOpen()) {
            QString why = qs(gardi::text(f)) + QLatin1Char('.');
            if (f == Failure::WrongCode)
                why = QStringLiteral("Kod tutmadı, bir daha bak. Öbür ekranda değişmiş olabilir.");
            m_card->showCode(shortened(qs(m_chosen.name), 30), why);
            m_c->sfx(Sound::Fx::Hmm);
        }
    }

    void showGreeter()
    {
        if (QFileInfo::exists(greeter()))
            reveal(greeter());
        else
            m_c->tell(QStringLiteral("Karşılayıcı yanımda yok 🤔 Gardi'nin paketinde olmalıydı"), 4000);
    }
    static void reveal(const QString& path)
    {
        if (!path.isEmpty())
            Job<bool>().start([path] { return FileSys::reveal(path); });
    }

    // ---------------------------------------------------------------- Misafir Gardi

    void linkedTo(const gardi::Linked& l)
    {
        offers();
        const QString version = qs(l.version);
        if (!Guest::atLeast(version, 0, 2)) { // eski Karşılayıcı misafir ağırlamayı bilmez
            if (Guest::atLeast(version, 0, 1) && QFileInfo::exists(greeter())) {
                m_old.insert(l.key);
                if (!QSettings().value(oldKey(l.key)).toBool())
                    m_oldGreeter = l.key;
            }
            return;
        }
        m_old.erase(l.key);
        if (m_oldGreeter == l.key)
            m_oldGreeter.reset();
        if (!stale(version))
            QSettings().remove(oldKey(l.key));
        // Her özellik yalnızca kendine yeten sürümü ister: yenileme gecikirse elindeki çalışmaya devam eder
        if (Guest::atLeast(version, 0, 5))
            m_clips.insert(l.key);
        else
            m_clips.erase(l.key);
        if (Guest::atLeast(version, 0, 4) && QFileInfo::exists(helmExe())) {
            m_reach.insert(l.key);
            if (!helmOn(l.key) && QSettings().value(helmAskedKey(l.key)).toInt() < kAsks)
                m_offerHelm = l.key;
            steer();
        }
        m_guests[l.key] = qs(l.package);
        m_waitNew.reset();
        if (stale(version)) {
            m_stale.insert(l.key);
            if (m_pushes[l.key] >= kPushes) // iki kez yolladım, yine eskisi açıldı
                needGreeter(l.key);
        } else {
            m_stale.erase(l.key);
            m_pushes.erase(l.key);
        }
        if (m_pack)
            givePack(l.key);
        else if (!m_packing.running())
            m_packing.start([] { return Guest::pack(folder() + QStringLiteral("/misafir")); });
    }
    void packed(const std::optional<Guest::Pack>& p)
    {
        m_pack = p;
        for (const auto& [key, print] : m_guests)
            givePack(key);
    }
    void givePack(const Key& to) // orada başka bir sürüm varsa ya da hiç yoksa
    {
        if (!m_pack || !m_station || !linked(to) || m_packs.count(to))
            return;
        const bool old = m_stale.count(to) > 0; // paket oradaysa bile Karşılayıcı kendini yenileyememiş: yeniden dener
        if (old ? m_pushes[to] >= kPushes : m_guests[to] == m_pack->print)
            return;
        if (const auto id = m_station->send(to, {pathOf(m_pack->dir)}, gardi::Cargo::Package)) {
            m_packs[to] = *id;
            m_pushes[to] += old;
        }
    }
    static bool stale(const QString& version) // orada çalışan, bende gelenden eski
    {
        const auto theirs = QVersionNumber::fromString(version), mine = QVersionNumber::fromString(QLatin1String(GARDI_LINK_SURUM));
        return theirs.segmentCount() == 3 && theirs < mine;
    }
    void needGreeter(const Key& k) // kendiliğinden olmadı: elle bir çift tık gerekiyor
    {
        m_old.insert(k);
        if (!QSettings().value(oldKey(k)).toBool())
            m_oldGreeter = k;
    }

    void tellGuest(const Key& to, const QJsonObject& o)
    {
        const QByteArray b = QJsonDocument(o).toJson(QJsonDocument::Compact);
        if (m_station)
            m_station->note(to, "gardi", gardi::Bytes(b.begin(), b.end()));
    }
    void heard(const Key& from, const QJsonObject& o)
    {
        const QString op = o.value(QLatin1String("op")).toString();
        if (op == QLatin1String("hazir")) {
            m_ready.insert(from);
        } else if (m_away && m_awayTo == from) {
            if (op == QLatin1String("geldim"))
                m_arrived = true;
            else if ((m_arrived && op == QLatin1String("gitti")) || op == QLatin1String("olmaz")) {
                m_away->bring = !o.value(QLatin1String("paket")).toString().isEmpty(); // orada üstüne bir şey bırakıldı
                m_away->home = true;
            }
        }
    }

    void setOff(const std::shared_ptr<Trip>& trip, const Key& to, bool stay, ReflexCtx& c)
    {
        if (m_away && m_away->far && m_sent && !m_away->home) // başka bir bilgisayardaydı
            bringBack();
        m_screens = DeskSys::screens();
        trip->side = side(to);
        trip->where = nameOf(to);
        trip->far = m_ready.count(to) > 0;
        m_awayTo = to;
        m_stay = stay;
        m_called = m_arrived = m_sent = false;
        m_trip = trip; // elindekini bırakınca yola çıkar
        m_tripT = kSetOff;
        c.summon();
    }
    void visit(const Key& to, ReflexCtx& c) { setOff(std::make_shared<Trip>(), to, true, c); }
    void recall()
    {
        if (!m_away || !m_away->far || std::exchange(m_called, true))
            return;
        if (m_sent)
            tellGuest(m_awayTo, Guest::op("don"));
        else
            m_away->home = true; // daha yolda
        m_awayT = 0;
    }
    // Yoldayken her karede: çıkınca oraya haber verir, etikete tıklanınca geri çağırır, cevap gelmezse beklemez
    void travel(double dt, ReflexCtx& c)
    {
        if (!m_away || !m_away->far || m_away->home)
            return;
        if (m_away->out && !std::exchange(m_sent, true)) {
            QJsonObject o = Guest::op("gel");
            o[QStringLiteral("kim")] = c.pet().robot().character().id();
            o[QStringLiteral("yan")] = -m_away->side; // sağımdaki ekrana solundan girer
            o[QStringLiteral("paket")] = m_away->name;
            o[QStringLiteral("kal")] = m_stay;
            tellGuest(m_awayTo, o);
            m_awayT = 0;
            c.visiting(true);
        }
        if (m_away->called)
            recall();
        m_awayT += dt;
        if (m_sent && ((!m_arrived && m_awayT > kNoAnswer) || (m_called && m_awayT > kReturn)))
            bringBack();
    }
    void bringBack() // orada kaldıysa da hemen gizlensin: iki Gardi olmaz
    {
        QJsonObject o = Guest::op("don");
        o[QStringLiteral("hemen")] = true;
        tellGuest(m_awayTo, o);
        m_away->home = true;
    }
    void back(bool whole) // gösteri bitti; whole değilse yarıda kesildi (bir uyarı onu buraya çağırdı)
    {
        if (!m_away)
            return;
        if (m_away->far && m_sent && !m_away->home && !whole)
            bringBack();
        if (m_away->bring && m_mouseAt == m_awayTo) { // fare hâlâ orada: paketi bırakıp yanına döner
            m_followTried = false;
            m_mouseT = -5;
        }
        m_away.reset();
        m_followed = false;
    }

    // ---------------------------------------------------------------- fare ve klavye

    static QString helmExe() { return QCoreApplication::applicationDirPath() + QStringLiteral("/GardiKumanda.exe"); }
    static QString helmKey(const Key& k) { return QStringLiteral("baglanti/fare/") + qs(gardi::hex(k.data(), 8)); }
    static QString helmAskedKey(const Key& k) { return QStringLiteral("baglanti/fareSoruldu/") + qs(gardi::hex(k.data(), 8)); }
    static bool helmOn(const Key& k) { return QSettings().value(helmKey(k)).toBool(); }
    void setHelm(const Key& k, bool on, ReflexCtx& c, bool aloud = true) // aloud: karttan değil, sorudan geldi; sözle de anlatır
    {
        QSettings().setValue(helmKey(k), on);
        QSettings().setValue(helmAskedKey(k), kAsks);
        m_offerHelm.reset();
        m_helmFailed = false;
        steer();
        if (!on)
            return;
        if (!m_helmFailed && !QSettings().contains(placeKey(k)))
            openPlace(k, c); // önce nerede durduğunu göster; kapanınca nasıl geçileceğini anlatır
        else if (!m_helmFailed && aloud)
            explain(k, c);
    }
    void explain(const Key& k, ReflexCtx& c)
    {
        c.tell(QStringLiteral("Ekranın %1 kenarına dayan, %2 bilgisayarına geç 🖱️\nHemen dönmek için Ctrl+Alt+Esc").arg(edgeOf(k), nameOf(k)), 8000);
    }
    // Yardımcı yalnızca açılmış ve bağlı bir bilgisayar varken çalışır
    void steer()
    {
        if (m_screens.isEmpty())
            m_screens = DeskSys::screens();
        std::vector<std::pair<Key, gardi::Box>> all;
        for (const Key& k : m_reach)
            if (helmOn(k) && linked(k))
                all.emplace_back(k, placeOf(k));
        if (all.empty())
            return m_helm->stop();
        if (m_helmFailed)
            return;
        if (!m_helm->running()) {
            const auto r = m_relay;
            m_helmSince.start();
            const bool ok = m_helm->start(pathOf(helmExe()), m_station, {[this, r](const std::optional<Key>& k) { r->post([this, k] { moved(k); }); }, [this, r] { r->post([this] { helmGone(); }); }});
            if (!ok)
                return helmGone();
        }
        m_helm->setPlaces(all);
    }
    void helmGone()
    {
        m_helm->stop();
        if (m_helmSince.elapsed() < 60000) { // hemen kapanıyor: üstelemez
            m_helmFailed = true;
            m_line = QStringLiteral("Fareyi geçiren yardımcım açılmıyor 😕 Güvenlik programı engellemiş olabilir");
            return;
        }
        steer();
    }
    static QString clipKey(const Key& k) { return QStringLiteral("baglanti/pano/") + qs(gardi::hex(k.data(), 8)); }
    static bool clipOn(const Key& k) { return QSettings().value(clipKey(k), true).toBool(); }
    void setClip(const Key& k, bool on) { QSettings().setValue(clipKey(k), on); }
    // Fareyle birlikte kopyalanan da geçer: giderken buradaki oraya, dönerken oradaki buraya
    void carryClip(const std::optional<Key>& from, const std::optional<Key>& to)
    {
        if (!m_station)
            return;
        if (!m_clip)
            m_clip = std::make_unique<gardi::Clip>();
        if (from && m_clips.count(*from) && clipOn(*from) && linked(*from)) {
            m_clip->expect(*from);
            m_station->input(*from, gardi::write({gardi::Act::Clip}));
        }
        if (to && m_clips.count(*to) && clipOn(*to))
            m_clip->offer(*to, [s = m_station, k = *to](const gardi::Bytes& all, const std::atomic<bool>& cancel) { return s->clip(k, all, cancel); });
    }
    void moved(const std::optional<Key>& to)
    {
        if (m_mouseAt == to)
            return;
        carryClip(m_mouseAt, to);
        m_mouseAt = to;
        m_mouseT = 0;
        m_followTried = false;
    }
    // Fare öbür ekranda kalırsa Gardi de peşinden gider, dönünce döner; bir uğrayıp gelirsen yerinden kalkmaz
    void follow(double dt, ReflexCtx& c)
    {
        if ((m_mouseT += dt) < kFollow || m_followTried)
            return;
        if (m_mouseAt) {
            if (m_away || m_trip || !m_ready.count(*m_mouseAt) || c.hidden() || c.quiet())
                return;
            m_followTried = true;
            visit(*m_mouseAt, c);
            m_followed = true;
        } else if (m_followed) {
            m_followTried = true;
            recall();
        }
    }
    void offerHelm(ReflexCtx& c)
    {
        const Key to = *m_offerHelm;
        if (c.ask(QStringLiteral("Ekranın kenarına dayanınca fareni ve klavyeni de %1 bilgisayarına geçireyim mi?").arg(nameOf(to)), QStringLiteral("Geçir"), QStringLiteral("Kalsın"),
                  [this, to, &c](ReflexCtx::Answer a) {
                      if (a == ReflexCtx::Answer::Yes)
                          setHelm(to, true, c);
                      else // istemediyse bir daha sorulmaz, cevaplamadıysa birkaç kez daha; kartında hep durur
                          QSettings().setValue(helmAskedKey(to), a == ReflexCtx::Answer::No ? kAsks : QSettings().value(helmAskedKey(to)).toInt() + 1);
                  }, true))
            m_offerHelm.reset();
    }

    void offerGreeter(ReflexCtx& c) // sorar; "evet" derse yenisini sıradan bir dosya gibi götürür
    {
        const Key to = *m_oldGreeter;
        if (c.ask(QStringLiteral("%1 bilgisayarındaki Karşılayıcı eski, bazı yenilikler orada çalışmaz. Yenisini götüreyim mi?").arg(nameOf(to)), QStringLiteral("Götür"),
                  QStringLiteral("Kalsın"), [this, to](ReflexCtx::Answer a) {
                      if (a == ReflexCtx::Answer::Yes)
                          order(to, {greeter()});
                      else if (a == ReflexCtx::Answer::No)
                          QSettings().setValue(oldKey(to), true); // bir daha sormaz, kartından yapılabilir
                  }, true))
            m_oldGreeter.reset();
    }

    // ---------------------------------------------------------------- götürme

    void decide(bool dir, ReflexCtx& c)
    {
        const auto all = peers();
        if (m_dropped.isEmpty() || all.empty())
            return;
        const bool sort = dir && c.pet().offersToOthers(this); // düzenleme huyu da açık
        if (all.size() == 1 && !sort) {
            order(all.front().key, std::exchange(m_dropped, {}));
            return;
        }
        QList<LinkCard::Row> rows;
        m_choices.clear();
        for (const gardi::Peer& p : all) {
            m_choices.push_back(p.key);
            rows << LinkCard::Row{QStringLiteral("%1 bilgisayarına götür").arg(shortened(qs(p.name), 22)), linked(p.key) ? QString() : QStringLiteral("Şu an bağlı değil, kablo takılınca götürürüm")};
        }
        const QString first = QFileInfo(m_dropped.first()).fileName();
        card(c).showWhere(m_dropped.size() > 1 ? QStringLiteral("%1 ve %2 öğe daha").arg(first).arg(m_dropped.size() - 1) : first, rows, sort);
    }
    void where(int i)
    {
        const QStringList paths = std::exchange(m_dropped, {});
        if (i < 0)
            m_pet->handOver(paths);
        else if (i < int(m_choices.size()))
            order(m_choices[size_t(i)], paths);
    }

    void order(const Key& to, const QStringList& paths)
    {
        m_queue << Order{to, paths};
        m_c->feel(Mood::Happy, 2);
    }
    void scan() // büyük klasörü taramak sürebilir
    {
        const Order o = m_queue.takeFirst();
        m_sending.start([station = m_station, o] {
            Sent s;
            s.order = o;
            std::vector<gardi::fs::path> items;
            for (const QString& p : o.paths)
                items.push_back(pathOf(p));
            std::vector<std::string> skipped;
            s.id = station->send(o.to, items, gardi::Cargo::Files, &skipped);
            s.skipped = int(skipped.size());
            return s;
        });
    }
    void sent(const Sent& s, ReflexCtx& c)
    {
        const QString who = nameOf(s.order.to), first = s.order.paths.isEmpty() ? QString() : QFileInfo(s.order.paths.first()).fileName();
        if (!s.id) {
            m_line = QStringLiteral("“%1” içinde götürebileceğim bir şey bulamadım 🤔").arg(shortened(first, 30));
            return;
        }
        Going g{s.order.paths.size() > 1 ? QStringLiteral("%1 ve %2 öğe daha").arg(shortened(first, 24)).arg(s.order.paths.size() - 1) : shortened(first, 32), who, s.order.to, nullptr, s.order.paths == QStringList{greeter()}};
        const auto early = m_early.find(*s.id); // küçük dosya, biz daha bakmadan varmış olabilir
        if (early != m_early.end() || linked(s.order.to)) {
            // Zaten oraya gidiyor ya da oradaysa ikinci kez yola çıkmaz; varınca orada söyler
            if (m_awayTo != s.order.to || !(m_trip || (m_away && !m_away->home))) {
                const auto trip = std::make_shared<Trip>();
                trip->name = g.name;
                g.trip = trip;
                setOff(trip, s.order.to, false, c);
            }
        } else {
            m_line = QStringLiteral("Aldım. Kablo takılınca “%1” %2 bilgisayarına gider 🔌").arg(g.name, who);
        }
        m_going[*s.id] = g;
        if (s.skipped > 0)
            m_skipped[*s.id] = s.skipped;
        if (early != m_early.end()) {
            const auto [p, o] = early->second;
            m_early.erase(early);
            finished(p, o);
        }
    }

    void progress(const gardi::Progress& p)
    {
        const auto it = m_going.find(p.id);
        if (it != m_going.end() && it->second.trip && p.bytes > 0)
            it->second.trip->progress = double(p.done) / double(p.bytes);
    }

    void finished(const gardi::Progress& p, const Outcome& o)
    {
        if (p.incoming) {
            arrived(p, o);
            return;
        }
        if (p.cargo == gardi::Cargo::Package) {
            m_packs.erase(p.peer);
            if (o.how == Outcome::Ok && m_pack)
                m_guests[p.peer] = m_pack->print; // açılınca "hazir" diyecek
            if (o.how == Outcome::Ok && m_stale.count(p.peer)) {
                m_waitNew = p.peer; // birazdan kopup yeni sürümüyle dönmeli
                m_waitNewT = kRenew;
            }
            return;
        }
        const auto it = m_going.find(p.id);
        if (it == m_going.end()) {
            m_early[p.id] = {p, o};
            return;
        }
        const Going g = it->second;
        m_going.erase(it);
        if (g.trip)
            g.trip->done = true;
        const int skipped = m_skipped.count(p.id) ? m_skipped[p.id] : 0, missing = int(o.missedCount) + skipped;
        m_skipped.erase(p.id);
        switch (o.how) {
        case Outcome::Ok:
        case Outcome::Partial:
            if (g.greeter) {
                m_line = QStringLiteral("Yeni Karşılayıcı %1 bilgisayarının İndirilenler\\Gardi klasöründe. Orada bir kez çift tıkla, gerisi kendiliğinden").arg(g.who);
                break;
            }
            if (m_old.count(g.to) && !QSettings().value(oldKey(g.to)).toBool()) // neden orada belirmediğini hemen sorar
                m_oldGreeter = g.to;
            m_line = missing == 0 ? QStringLiteral("“%1” artık %2 bilgisayarında 📦").arg(g.name, g.who)
                                  : QStringLiteral("“%1” %2 bilgisayarında, ama %3 dosyayı götüremedim: açık ya da değişiyor olabilir").arg(g.name, g.who).arg(missing);
            break;
        case Outcome::Cancelled: m_line = QStringLiteral("Tamam, “%1” burada kaldı 👌").arg(g.name); break;
        case Outcome::NoSpace: m_line = QStringLiteral("%1 bilgisayarında “%2” için yer yok 😕").arg(g.who, g.name); break;
        case Outcome::Refused: m_line = QStringLiteral("%1 bilgisayarı “%2” paketini kabul etmedi 😕").arg(g.who, g.name); break;
        case Outcome::Failed: m_line = QStringLiteral("“%1” paketini götüremedim 😕 Burada, yerinde duruyor").arg(g.name); break;
        }
    }

    void arrived(const gardi::Progress& p, const Outcome& o)
    {
        if (o.places.empty()) {
            if (o.how == Outcome::NoSpace)
                m_line = QStringLiteral("%1 bilgisayarından “%2” geliyordu ama burada yer yok 😕").arg(nameOf(p.peer), shortened(qs(p.name), 30));
            else if (o.how == Outcome::Failed)
                m_line = QStringLiteral("%1 bilgisayarından “%2” gelemedi 😕 Orada, yerinde duruyor").arg(nameOf(p.peer), shortened(qs(p.name), 30));
            return;
        }
        m_got = qs(gardi::utf8(o.places.front()));
        m_gotT = kGot;
        const QString name = shortened(qs(p.name), 30);
        m_line = (p.items > 1 ? QStringLiteral("%1 bilgisayarından “%2” ve %3 öğe daha geldi 📦").arg(nameOf(p.peer), name).arg(p.items - 1)
                              : QStringLiteral("%1 bilgisayarından “%2” geldi 📦").arg(nameOf(p.peer), name))
            + (o.missedCount ? QStringLiteral(", ama %1 dosya eksik").arg(o.missedCount) : QString()) + QStringLiteral("\nTıklayıp Gelenler dersen açarım");
    }

    ReflexCtx* m_c = nullptr;
    PetWindow* m_pet = nullptr;
    std::shared_ptr<Station> m_station;
    std::unique_ptr<LinkCard> m_card;
    bool m_on = false, m_looked = false, m_wide = false;

    std::vector<gardi::Found> m_found;
    gardi::Found m_chosen;

    QStringList m_dropped;
    std::vector<Key> m_choices;
    Job<bool> m_kind;
    QList<Order> m_queue;
    Job<Sent> m_sending;
    std::map<gardi::TransferId, Going> m_going;
    std::map<gardi::TransferId, std::pair<gardi::Progress, Outcome>> m_early;
    std::map<gardi::TransferId, int> m_skipped;

    QString m_line, m_got;
    double m_gotT = 0, m_tripT = 0;
    std::shared_ptr<Trip> m_trip; // başlamayı bekleyen gösteri
    std::shared_ptr<Trip> m_away; // süren gösteri: yolda ya da öbür ekranda
    Key m_awayTo{};
    double m_awayT = 0, m_askT = 1;
    bool m_stay = false, m_sent = false, m_called = false, m_arrived = false;

    std::map<Key, QString> m_guests;          // orada kurulu misafirin özeti
    std::set<Key> m_ready;                    // misafiri açılmış, çağrılabilir
    std::map<Key, gardi::TransferId> m_packs; // gitmekte olan programlar
    std::optional<Guest::Pack> m_pack;
    Job<std::optional<Guest::Pack>> m_packing;
    std::optional<Key> m_oldGreeter;
    std::shared_ptr<Helm> m_helm = std::make_shared<Helm>(); // bağlantı, bizden sonra da bir an yaşayabilir
    std::unique_ptr<gardi::Clip> m_clip; // fare ilk geçince
    std::set<Key> m_reach; // bağlı ve faremizi alabilen
    std::set<Key> m_clips; // panomuzu da alabilen
    std::set<Key> m_stale; // Karşılayıcı'sı bendekinden eski; paketle yenilenmesi beklenir
    std::map<Key, int> m_pushes; // yenilensin diye kaç kez yolladım
    std::optional<Key> m_waitNew;
    double m_waitNewT = 0;
    std::optional<Key> m_offerHelm, m_mouseAt;
    QElapsedTimer m_helmSince;
    double m_mouseT = 0, m_screensT = 0;
    QVector<Layout::Screen> m_screens; // bu bilgisayarın ekranları
    Key m_placing{};
    Key m_home{}; // sayfası açık olan
    std::vector<std::function<void()>> m_homeRuns; // satırların işi
    double m_homeT = 0;
    bool m_sure = false; // "unut"a bir kez basıldı
    bool m_helmFailed = false, m_followed = false, m_followTried = true;
    std::set<Key> m_old; // Karşılayıcı'sı misafir ağırlayamayanlar
    std::shared_ptr<Relay> m_relay = std::make_shared<Relay>();
    QObject m_link; // en son: yıkılınca bekleyen haberler de düşer
};

} // namespace

std::unique_ptr<Reflex> makeLink() { return std::make_unique<LinkReflex>(); }
