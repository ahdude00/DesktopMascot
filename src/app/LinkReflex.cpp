#include "FileSys.h"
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
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <algorithm>
#include <map>
#include <mutex>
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
class LinkReflex final : public Reflex {
public:
    ~LinkReflex() override
    {
        if (m_pet) {
            m_pet->taker = nullptr;
            m_pet->setOffers(this, false);
        }
        m_relay->close();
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
        }
        if (const auto dir = m_kind.take())
            decide(*dir, c);
        if (const auto s = m_sending.take())
            sent(*s, c);
        else if (!m_queue.isEmpty() && !m_sending.running())
            scan();
        m_gotT = std::max(0.0, m_gotT - dt);
        if (m_trip) { // çıkamazsa (pencerenin üstünde, tam ekran…) dosya yine gider, yalnızca sözle söylenir
            c.hold();
            if (c.play([trip = m_trip](Playground* pg) { return makeTrip(pg, trip); }) || (m_tripT -= dt) <= 0)
                m_trip.reset();
        }
        if (!m_line.isEmpty() && !m_trip && !c.playing() && !c.hidden()) { // dönüşünü bekler
            c.tell(std::exchange(m_line, {}), 5000);
        }
    }

    QList<Action> actions(ReflexCtx& c) override
    {
        QList<Action> all;
        Action add{QStringLiteral("Bilgisayar ekle…"), [this, &c] { pair(c); }, m_on};
        add.front = true;
        all << add;
        const QString group = QStringLiteral("Öbür bilgisayar");
        const auto line = [&](const QString& text, std::function<void()> run, bool enabled = true, bool ticked = false) {
            Action a{text, std::move(run), enabled, group};
            a.ticked = ticked;
            all << a;
        };
        for (const gardi::Peer& p : peers()) {
            const QString name = shortened(qs(p.name), 28).replace(QLatin1Char('&'), QStringLiteral("&&"));
            const Key key = p.key;
            line(name + (linked(key) ? QStringLiteral(": bağlı") : QStringLiteral(": kablo bekleniyor")), [] {}, false);
            for (const int s : {-1, 1})
                line(QStringLiteral("    %1").arg(s < 0 ? QStringLiteral("Solumda duruyor") : QStringLiteral("Sağımda duruyor")), [this, key, s] { setSide(key, s); }, true, side(key) == s);
            line(QStringLiteral("    Unut"), [this, key, &c] {
                const QString who = nameOf(key);
                if (m_station && m_station->forget(key))
                    c.tell(QStringLiteral("%1 ile artık konuşmuyoruz 👋").arg(who), 3500);
                offers();
            });
        }
        if (!m_going.empty())
            line(QStringLiteral("Götürdüğünden vazgeç"), [this] {
                for (const auto& [id, g] : std::map<gardi::TransferId, Going>(m_going))
                    m_station->cancel(id);
            });
        line(QStringLiteral("Karşılayıcı'yı göster"), [this] { showGreeter(); });
        if (m_gotT > 0) {
            Action got{QStringLiteral("Gelenleri aç"), [this] { reveal(m_got); }, true, group};
            got.icon = QStringLiteral("📦");
            got.brief = QStringLiteral("Gelenler");
            all << got;
        }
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
    };
    struct Order {
        Key to{};
        QStringList paths;
    };
    struct Sent {
        std::optional<gardi::TransferId> id;
        Order order;
        int skipped = 0;
    };
    static constexpr double kGot = 10 * 60, kSetOff = 4; // saniye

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
            m_dropped = paths;
            m_kind.forget();
            m_kind.start([first = paths.first(), n = paths.size()] { return n == 1 && QFileInfo(first).isDir(); });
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
        e.linked = [this, r](const gardi::Linked& l) { r->post([this, l] { offers(); (void)l; }); };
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
    static QString sideKey(const Key& k) { return QStringLiteral("baglanti/yan/") + qs(gardi::hex(k.data(), 8)); }
    int side(const Key& k) const { return QSettings().value(sideKey(k), 1).toInt() < 0 ? -1 : 1; }
    void setSide(const Key& k, int s) { QSettings().setValue(sideKey(k), s); }

    void unlinked(const Key& k, Failure f)
    {
        offers();
        if (f == Failure::NotPaired)
            m_c->offer(QStringLiteral("%1 beni unutmuş 🥺 Sağ tık menümden yeniden ekleyebilirsin").arg(nameOf(k)), 5000, true);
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
        Going g{s.order.paths.size() > 1 ? QStringLiteral("%1 ve %2 öğe daha").arg(shortened(first, 24)).arg(s.order.paths.size() - 1) : shortened(first, 32), who, s.order.to, nullptr};
        const auto early = m_early.find(*s.id); // küçük dosya, biz daha bakmadan varmış olabilir
        if (early != m_early.end() || linked(s.order.to)) {
            const auto trip = std::make_shared<Trip>();
            trip->name = g.name;
            trip->side = side(s.order.to);
            g.trip = m_trip = trip; // elindekini bırakınca yola çıkar
            m_tripT = kSetOff;
            c.summon();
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
        if (o.places.empty())
            return;
        m_got = qs(gardi::utf8(o.places.front()));
        m_gotT = kGot;
        const QString name = shortened(qs(p.name), 30);
        m_line = (p.items > 1 ? QStringLiteral("%1 bilgisayarından “%2” ve %3 öğe daha geldi 📦").arg(nameOf(p.peer), name).arg(p.items - 1)
                              : QStringLiteral("%1 bilgisayarından “%2” geldi 📦").arg(nameOf(p.peer), name))
            + QStringLiteral("\nTıklarsan açarım");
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
    std::shared_ptr<Relay> m_relay = std::make_shared<Relay>();
    QObject m_link; // en son: yıkılınca bekleyen haberler de düşer
};

} // namespace

std::unique_ptr<Reflex> makeLink() { return std::make_unique<LinkReflex>(); }
