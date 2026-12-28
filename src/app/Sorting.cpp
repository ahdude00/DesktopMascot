#include "Sorting.h"

#include "Photo.h"
#include "SortRules.h"
#include "Tidy.h"

#include <QCollator>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMap>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>
#include <mutex>
#include <vector>

using FileSys::Entry;
using namespace SortRules;

namespace {

constexpr int kKept = 4;             // bellekte tutulan plan
constexpr qint64 kDateTime = 20000;  // ms: fotoğrafların içine bakmaya ayrılan
constexpr qint64 kCopyTime = 25000;  // ms: kopya aramaya ayrılan
constexpr int kMonths = 24;          // bundan çok ay çıkıyorsa yıl yeter
constexpr qint64 kEdge = 16 * 1024;  // kopya ararken önce bakılan parçalar
constexpr int kChunk = 256 * 1024;

const QString kCopies = QStringLiteral("Kopyalar");

QString low(const QString& s) { return s.toCaseFolded(); }
QString join(const QString& dir, const QString& name) { return dir + QLatin1Char('/') + name; }
QString stemOf(const QString& name)
{
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    return dot > 0 ? name.left(dot) : name;
}
bool stopped(const Sorting::Stop& s) { return s && *s; }

using Files = QVector<int>; // m_all'daki yerleri

struct Planned {
    Tidy::Batch batch;
    QHash<QString, Tidy::Move> first; // Copies: taşınan ad -> yerinde kalan aslı
};
struct Kept {
    quint64 token = 0;
    qint64 id = 0; // klasörün kimliği
    QString dir;
    Planned ways[Sorting::kWays];
};

// Bir klasöre tek bakış: dosyaları bir kez okur, dört yolu da ondan çıkarır
class Look {
public:
    Look(const QString& dir, const QVector<Entry>& all, const Sorting::Stop& stop) : m_dir(dir), m_all(all), m_stop(stop) { gather(); }

    int files() const { return m_files; }
    int pictures() const { return m_pictures; }
    bool whole() const { return m_whole; }

    void byKind();
    void byDate();
    void byKin();
    void byCopies();

    Sorting::Proposal proposal(Sorting::Way w) const;
    Planned planned(Sorting::Way w) const;

private:
    struct Put {
        int file = 0;
        QString as; // hedef klasördeki adı
    };
    struct Plan {
        QMap<QString, QVector<Put>> to; // klasör -> gelenler
        QHash<int, int> first;          // kopya -> aslı
    };
    struct Room {                       // var olan ya da açılacak alt klasör
        bool ok = false, exists = false;
        QString name;
        QSet<QString> taken;
    };

    void gather();
    bool canGo(const Entry& e) const;
    Room& room(const QString& folder);
    bool put(Plan& p, const QString& folder, const Files& together);
    void dropIfPointless(Plan& p) const;
    std::optional<QDate> dayOf(const Files& group, const QElapsedTimer& clock, bool* sure);
    bool sameBytes(int a, int b, const QElapsedTimer& clock, bool* sure) const;
    QByteArray edges(int file) const;
    Plan& plan(Sorting::Way w) { return m_plans[int(w)]; }

    const QString m_dir;
    const QVector<Entry> m_all;
    const Sorting::Stop m_stop;
    QHash<QString, int> m_byName; // küçük harfli ad
    QHash<QString, int> m_dirs;   // alt klasörler, fold() ile
    QVector<Files> m_groups;      // aynı adı taşıyanlar bir arada; yalnızca hepsi oynatılabilen gruplar
    QHash<int, int> m_groupOf;
    QHash<QString, Room> m_rooms, m_seen; // m_seen: klasörlerin diskteki hâli; m_rooms: o yolda dolan adlarla
    Plan m_plans[Sorting::kWays];
    int m_files = 0, m_pictures = 0;
    bool m_kit = false, m_whole = true;
};

bool Look::canGo(const Entry& e) const
{
    if (e.dir || !e.here() || e.size <= 0 || Tidy::oddName(e.name) || (!ordinary(e.name) && !sidecar(e.name)))
        return false;
    // Kurulumun yanında parçaları olabilir; salt okunur programın çalışıp çalışmadığı anlaşılmaz (Tidy de böyle yapar)
    return kindOf(e.name) != Tidy::folderOf(QStringLiteral("a.msi")) || (!m_kit && !e.readOnly);
}

void Look::gather()
{
    static const QSet<QString> pieces{QStringLiteral("cab"), QStringLiteral("bin"), QStringLiteral("dll"), QStringLiteral("msp"), QStringLiteral("mst")};
    QStringList halves; // inmekte olanlar
    QSet<QString> tied;  // "Sayfa_files" klasörünün "Sayfa"sı
    for (int i = 0; i < m_all.size(); ++i) {
        const Entry& e = m_all[i];
        const QString name = low(e.name);
        m_byName.insert(name, i);
        if (e.dir) {
            m_dirs.insert(fold(e.name).simplified(), i);
            for (const char* end : {"_files", "_dosyalar", ".files", "_data", "-data"})
                if (name.endsWith(QLatin1String(end)))
                    tied << name.chopped(qsizetype(qstrlen(end)));
            continue;
        }
        m_files += !e.hidden;
        m_pictures += !e.hidden && picture(e.name);
        m_kit = m_kit || pieces.contains(low(e.name.mid(e.name.lastIndexOf(QLatin1Char('.')) + 1)));
        if (Tidy::partial(e.name))
            halves << name;
    }

    QMap<QString, Files> groups;
    for (int i = 0; i < m_all.size(); ++i) {
        if (m_all[i].dir)
            continue;
        QString key = low(m_all[i].name);
        for (int n = 0; n < 3; ++n) { // "a.jpg.xmp" a.jpg'nindir
            const QString stem = stemOf(key);
            const bool ofFile = stem != key && m_byName.contains(stem) && !m_all[m_byName.value(stem)].dir;
            key = stem;
            if (!ofFile)
                break;
        }
        groups[key] << i;
    }
    for (auto it = groups.cbegin(); it != groups.cend(); ++it) {
        const auto bad = [this](int i) { return !canGo(m_all[i]); };
        const QString head = it.key() + QLatin1Char('.');
        if (std::any_of(it->begin(), it->end(), bad) || std::none_of(it->begin(), it->end(), [this](int i) { return ordinary(m_all[i].name); }) || tied.contains(it.key())
            || std::any_of(halves.begin(), halves.end(), [&](const QString& h) { return h.startsWith(head); }))
            continue;
        for (int i : *it)
            m_groupOf.insert(i, int(m_groups.size()));
        m_groups << *it;
    }
}

Look::Room& Look::room(const QString& folder)
{
    const QString key = fold(folder);
    if (const auto it = m_rooms.find(key); it != m_rooms.end())
        return *it;
    if (const auto it = m_seen.constFind(key); it != m_seen.cend())
        return *m_rooms.insert(key, *it);
    Room r;
    r.name = folder;
    // Tam adı ya da yalnızca harfleri farklı yazılmışı: kullanıcının klasörü olabilir, yalnızca içine eklenir
    const int at = m_byName.value(low(folder), m_dirs.value(key, -1));
    if (at >= 0) {
        const Entry& e = m_all[at];
        const auto in = e.dir && e.here() && harmless(e.name) ? FileSys::list(join(m_dir, e.name)) : std::nullopt;
        r.name = e.name;
        r.exists = true;
        r.ok = in && nature(join(m_dir, e.name), *in, false) == Sorting::Refusal::None;
        for (const Entry& x : in ? *in : QVector<Entry>())
            r.taken << low(x.name);
    } else {
        r.ok = harmless(folder) && !Tidy::tooLong(join(m_dir, folder));
    }
    m_seen.insert(key, r);
    return *m_rooms.insert(key, r);
}

// Birlikte gidenler aynı numarayı alır: IMG_1 (2).jpg + IMG_1 (2).mov
bool Look::put(Plan& p, const QString& folder, const Files& together)
{
    if (fold(folder) == fold(m_dir.section(QLatin1Char('/'), -1)))
        return false; // zaten öyle bir klasördeyiz
    Room& r = room(folder);
    if (!r.ok)
        return false;
    for (int n = 1; n < 1000; ++n) {
        const auto as = [&](int i) { return Tidy::numbered(m_all[i].name, n); };
        if (std::any_of(together.begin(), together.end(), [&](int i) { return r.taken.contains(low(as(i))); }))
            continue;
        if (std::any_of(together.begin(), together.end(), [&](int i) { return Tidy::tooLong(join(join(m_dir, r.name), as(i))); }))
            return false;
        for (int i : together) {
            r.taken << low(as(i));
            p.to[r.name] << Put{i, as(i)};
        }
        return true;
    }
    return false;
}

// Her şeyi tek bir yeni klasöre doldurmak düzen değildir
void Look::dropIfPointless(Plan& p) const
{
    if (p.to.size() == 1 && !m_rooms.value(fold(p.to.firstKey())).exists && p.to.first().size() * 10 >= m_files * 9)
        p.to.clear();
}

void Look::byKind()
{
    m_rooms.clear();
    Plan& p = plan(Sorting::Way::Kind);
    // Zaten o türün klasöründeysek (Resimler, Belgeler…) kendi türünü bir kat daha içeri almayız
    static const QHash<QString, QString> own{{QStringLiteral("pictures"), QStringLiteral("a.jpg")}, {QStringLiteral("photos"), QStringLiteral("a.jpg")}, {QStringLiteral("fotograflar"), QStringLiteral("a.jpg")},
                                             {QStringLiteral("resimlerim"), QStringLiteral("a.jpg")}, {QStringLiteral("documents"), QStringLiteral("a.pdf")}, {QStringLiteral("videos"), QStringLiteral("a.mp4")},
                                             {QStringLiteral("music"), QStringLiteral("a.mp3")}, {QStringLiteral("muzik"), QStringLiteral("a.mp3")}};
    const QString here = own.contains(fold(m_dir.section(QLatin1Char('/'), -1))) ? Tidy::folderOf(own.value(fold(m_dir.section(QLatin1Char('/'), -1)))) : QString();
    const QString pictures = Tidy::folderOf(QStringLiteral("a.jpg")), videos = Tidy::folderOf(QStringLiteral("a.mp4"));
    for (const Files& g : std::as_const(m_groups)) {
        QMap<QString, Files> kinds;
        Files side;
        bool known = true, mov = false, cam = false;
        for (int i : g) {
            const QString& name = m_all[i].name;
            const QString kind = kindOf(name);
            if (!kind.isEmpty())
                kinds[kind] << i;
            else if (sidecar(name))
                side << i;
            else
                known = false; // türünü bilmediğimiz bir dosya aynı adı taşıyor: birbirine bağlı olabilirler
            mov = mov || low(name).endsWith(QLatin1String(".mov"));
            cam = cam || camera(name);
        }
        if (!known || kinds.isEmpty())
            continue;
        if (kinds.contains(pictures) && kinds.contains(videos)) { // canlı fotoğraf resimdir; filmin afişi filmin yanında kalır
            const QString lead = mov || cam ? pictures : videos;
            kinds[lead] += kinds.take(lead == pictures ? videos : pictures);
        }
        if (!side.isEmpty()) {
            if (kinds.size() > 1)
                continue;
            kinds.first() += side;
        }
        for (auto it = kinds.cbegin(); it != kinds.cend(); ++it)
            if (it.key() != here)
                put(p, it.key(), *it);
    }
    dropIfPointless(p);
}

// Grubun günü: içindeki kayıt > addaki tarih > dosyanın kendi zamanlarının eskisi
std::optional<QDate> Look::dayOf(const Files& group, const QElapsedTimer& clock, bool* sure)
{
    std::optional<QDate> named, best;
    const auto older = [](std::optional<QDate>& to, const std::optional<QDate>& d) {
        if (d && (!to || *d < *to))
            to = d;
    };
    for (int i : group) {
        older(named, Photo::fromName(m_all[i].name));
        if (Photo::stamped(m_all[i].name))
            return Photo::fromName(m_all[i].name);
    }
    const QString videos = Tidy::folderOf(QStringLiteral("a.mp4"));
    for (int i : group) {
        const Entry& e = m_all[i];
        if (!picture(e.name) && kindOf(e.name) != videos)
            continue;
        if (clock.elapsed() > kDateTime) {
            m_whole = *sure = false;
            return std::nullopt;
        }
        const auto file = FileSys::open(join(m_dir, e.name), e);
        if (!file) { // biri kilitlemiş ya da değişmiş: yanlış aya koymaktansa bırak
            *sure = false;
            return std::nullopt;
        }
        older(best, Photo::taken([&file](qint64 at, char* to, qint64 n) { return file->read(at, to, n); }, e.size));
    }
    if (best || named)
        return best ? best : named;
    for (int i : group)
        for (const qint64 ms : {m_all[i].born, m_all[i].changed})
            if (const QDate d = QDateTime::fromMSecsSinceEpoch(ms).date(); Photo::sane(d))
                older(best, d);
    return best;
}

void Look::byDate()
{
    static const char* const names[] = {"Ocak", "Şubat", "Mart", "Nisan", "Mayıs", "Haziran", "Temmuz", "Ağustos", "Eylül", "Ekim", "Kasım", "Aralık"};
    const auto month = [](const QDate& d) { return QStringLiteral("%1 %2").arg(d.toString(QStringLiteral("yyyy-MM")), QString::fromUtf8(names[d.month() - 1])); };
    m_rooms.clear();
    Plan& p = plan(Sorting::Way::Date);
    QVector<std::pair<QDate, const Files*>> days;
    QSet<QString> months;
    qsizetype count = 0;
    QElapsedTimer clock;
    clock.start();
    for (const Files& g : std::as_const(m_groups)) {
        if (stopped(m_stop))
            return;
        bool sure = true;
        if (const auto d = dayOf(g, clock, &sure); d && sure) {
            days << std::pair(*d, &g);
            months << month(*d);
            count += g.size();
        }
    }
    // Aylara böl; çok ay çıkıyorsa ya da aylar neredeyse boş kalıyorsa yıllara. Klasör önceden nasıl bölünmüşse öyle sürer.
    bool byYear = months.size() > kMonths;
    if (!byYear) {
        bool hasMonth = false, hasYear = false;
        for (const Entry& e : m_all) {
            const QDate d = e.dir ? QDate::fromString(e.name.left(7), QStringLiteral("yyyy-MM")) : QDate();
            hasMonth = hasMonth || (d.isValid() && fold(e.name) == fold(month(d)));
            hasYear = hasYear || (e.dir && e.name.size() == 4 && QDate::fromString(e.name, QStringLiteral("yyyy")).isValid());
        }
        byYear = !hasMonth && (hasYear || (months.size() > 6 && count < 3 * months.size()));
    }
    for (const auto& [day, group] : std::as_const(days))
        put(p, byYear ? day.toString(QStringLiteral("yyyy")) : month(day), *group);
    dropIfPointless(p);
}

void Look::byKin()
{
    m_rooms.clear();
    Plan& p = plan(Sorting::Way::Kin);
    struct Family {
        QVector<const Files*> groups;
        QMap<QString, int> titles; // yazılışı -> kaç kez
        qsizetype count = 0;
        bool version = false;
    };
    QMap<QString, Family> all;
    for (const Files& g : std::as_const(m_groups)) {
        // Aynı adlı dosyalar tek kişidir; adı en kısa olana bakılır (a.jpg + a.jpg.xmp)
        const int lead = *std::min_element(g.begin(), g.end(), [this](int a, int b) { return m_all[a].name.size() < m_all[b].name.size(); });
        const auto root = rootOf(m_all[lead].name);
        if (!root)
            continue;
        Family& f = all[root->key];
        f.groups << &g;
        f.titles[root->title] += int(g.size());
        f.count += g.size();
        f.version = f.version || root->version;
    }
    for (auto it = all.cbegin(); it != all.cend(); ++it) {
        const qsizetype letters = std::count_if(it.key().begin(), it.key().end(), [](QChar c) { return c.isLetter(); });
        const bool clear = letters >= 6 && it->version;
        const bool ready = clear && m_dirs.contains(it.key()); // klasörü zaten açılmış
        if (it->count < 3 && !(clear && it->count == 2) && !ready)
            continue;
        const auto name = std::max_element(it->titles.begin(), it->titles.end(), [](int a, int b) { return a < b; });
        // Eşitlikte büyük harfle başlayan
        QString title = name.key();
        for (auto t = it->titles.cbegin(); t != it->titles.cend(); ++t)
            if (t.value() == name.value() && t.key().front().isUpper() && !title.front().isUpper())
                title = t.key();
        for (const Files* g : it->groups)
            put(p, title, *g);
    }
    dropIfPointless(p);
}

// Baştan, ortadan ve sondan birer parçanın özeti; okunamadıysa boş
QByteArray Look::edges(int file) const
{
    const Entry& e = m_all[file];
    const auto f = FileSys::open(join(m_dir, e.name), e);
    if (!f)
        return {};
    QCryptographicHash h(QCryptographicHash::Sha1);
    QByteArray buf(kEdge, Qt::Uninitialized);
    for (const qint64 at : {qint64(0), (e.size - kEdge) / 2, e.size - kEdge}) {
        const qint64 from = std::max<qint64>(0, at), want = std::min<qint64>(kEdge, e.size - from);
        if (f->read(from, buf.data(), want) != want)
            return {};
        h.addData(QByteArrayView(buf.constData(), want));
        if (e.size <= kEdge)
            break;
    }
    return h.result();
}

bool Look::sameBytes(int a, int b, const QElapsedTimer& clock, bool* sure) const
{
    const auto fa = FileSys::open(join(m_dir, m_all[a].name), m_all[a]), fb = FileSys::open(join(m_dir, m_all[b].name), m_all[b]);
    if (!fa || !fb)
        return false;
    std::vector<char> x(kChunk), y(kChunk);
    const qint64 size = m_all[a].size;
    for (qint64 at = 0; at < size;) {
        if (stopped(m_stop) || clock.elapsed() > kCopyTime) {
            *sure = false;
            return false;
        }
        const qint64 want = std::min<qint64>(kChunk, size - at);
        if (fa->read(at, x.data(), want) != want || fb->read(at, y.data(), want) != want || !std::equal(x.begin(), x.begin() + want, y.begin()))
            return false;
        at += want;
    }
    return fa->same() && fb->same(); // okurken biri yazmış olabilir
}

void Look::byCopies()
{
    m_rooms.clear();
    Plan& p = plan(Sorting::Way::Copies);
    QHash<qint64, int> ids; // aynı dosyanın iki adı (hardlink) kopya değildir, yer de tutmaz
    for (const Entry& e : m_all)
        ids[e.id] += !e.dir;
    QMap<qint64, Files> sizes; // küçükten büyüğe: süre yetmezse çoğu yine bulunmuş olur
    for (const Files& g : std::as_const(m_groups))
        for (int i : g)
            if (ids.value(m_all[i].id) == 1)
                sizes[m_all[i].size] << i;

    // Asıl: adında kopya işareti olmayan, sonra en eskisi
    const auto before = [this](int a, int b) {
        const Entry &x = m_all[a], &y = m_all[b];
        if (const bool cx = copyName(x.name), cy = copyName(y.name); cx != cy)
            return cy;
        if (x.born != y.born)
            return x.born < y.born;
        if (x.changed != y.changed)
            return x.changed < y.changed;
        return x.name.size() != y.name.size() ? x.name.size() < y.name.size() : x.name < y.name;
    };
    QElapsedTimer clock;
    clock.start();
    bool sure = true;
    for (auto it = sizes.begin(); it != sizes.end(); ++it) {
        if (it->size() < 2)
            continue;
        QMap<QByteArray, Files> alike;
        for (int i : std::as_const(*it)) {
            if (stopped(m_stop) || clock.elapsed() > kCopyTime) {
                sure = false;
                break;
            }
            if (const QByteArray h = edges(i); !h.isEmpty())
                alike[h] << i;
        }
        for (Files left : std::as_const(alike)) {
            std::sort(left.begin(), left.end(), before);
            while (left.size() > 1 && sure) { // aslı ile öbürleri bayt bayt; tutmayanlar kendi aralarında
                const int first = left.takeFirst();
                Files others;
                for (int i : std::as_const(left)) {
                    if (!sure || !sameBytes(first, i, clock, &sure))
                        others << i;
                    else
                        p.first.insert(i, first);
                }
                left = others;
            }
        }
        if (!sure)
            break;
    }
    m_whole = m_whole && sure;

    // Yanındakiyle bir bütün olan (canlı fotoğraf, .xmp'li resim) ancak hepsi kopyaysa ayrılır
    QSet<int> seen;
    for (int i = 0; i < m_all.size(); ++i) {
        if (!p.first.contains(i) || seen.contains(i))
            continue;
        const Files& g = m_groups[m_groupOf.value(i)];
        const bool bound = std::any_of(g.begin(), g.end(), [this](int x) { return sidecar(m_all[x].name) || low(m_all[x].name).endsWith(QLatin1String(".mov")); });
        Files together{i};
        if (bound && g.size() > 1) {
            if (!std::all_of(g.begin(), g.end(), [&](int x) { return p.first.contains(x); })) {
                p.first.remove(i);
                continue;
            }
            together = g;
        }
        for (int x : std::as_const(together))
            seen << x;
        if (!put(p, kCopies, together))
            for (int x : std::as_const(together))
                p.first.remove(x);
    }
}

Sorting::Proposal Look::proposal(Sorting::Way w) const
{
    Sorting::Proposal out;
    out.way = w;
    QCollator order{QLocale(QLocale::Turkish)};
    order.setNumericMode(true);
    order.setCaseSensitivity(Qt::CaseInsensitive);
    const Plan& p = m_plans[int(w)];
    for (auto it = p.to.cbegin(); it != p.to.cend(); ++it) {
        Sorting::Target t;
        t.folder = it.key();
        t.exists = m_byName.contains(low(it.key()));
        for (const Put& x : *it) {
            t.files << m_all[x.file].name;
            out.bytes += w == Sorting::Way::Copies ? m_all[x.file].size : 0;
        }
        std::sort(t.files.begin(), t.files.end(), order);
        out.moving += int(t.files.size());
        out.targets << t;
    }
    std::stable_sort(out.targets.begin(), out.targets.end(), [](const auto& a, const auto& b) { return a.files.size() > b.files.size(); });
    return out;
}

Planned Look::planned(Sorting::Way w) const
{
    Planned out;
    out.batch.dir = m_dir;
    const Plan& p = m_plans[int(w)];
    for (auto it = p.to.cbegin(); it != p.to.cend(); ++it) {
        if (!m_byName.contains(low(it.key())))
            out.batch.made << it.key();
        for (const Put& x : *it) {
            const Entry& e = m_all[x.file];
            out.batch.moves.append({e.name, join(it.key(), x.as), e});
            if (const auto f = p.first.constFind(x.file); f != p.first.cend())
                out.first.insert(e.name, {m_all[*f].name, {}, m_all[*f]});
        }
    }
    return out;
}

// ---------------------------------------------------------------- bellekteki planlar ve günlük

struct Shelf {
    std::mutex lock;
    std::vector<Kept> plans;
    quint64 next = 1;
    QString log, last, lastLog; // lastLog: last hangi günlüklerden okundu
    int undone = 0;             // geri almak günlüklerin adını değiştirmeden sırasını değiştirebilir
    std::mutex work;            // aynı anda tek taşıma ya da geri alma
};
Shelf& shelf()
{
    static Shelf s;
    return s;
}

QString logDir()
{
    Shelf& s = shelf();
    const std::lock_guard<std::mutex> hold(s.lock);
    if (s.log.isEmpty())
        s.log = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/duzen");
    return s.log;
}

Tidy::Book book()
{
    return {logDir(), [](const QString& dir) { return place(QFileInfo(dir).canonicalFilePath()) == Sorting::Refusal::None; }, harmless, false, true};
}

} // namespace

namespace Sorting {

Survey survey(const QString& path, const Stop& stop)
{
    Survey out;
    for (int i = 0; i < kWays; ++i)
        out.ways.append(Proposal{Way(i), {}, 0, 0});
    const QString asked = QDir::cleanPath(QDir::fromNativeSeparators(path));
    out.dir = asked;
    const QString dir = QFileInfo(asked).canonicalFilePath(); // kısa adlar ve bağlar çözülür; günlüğe de böyle yazılır
    const auto self = dir.isEmpty() ? std::nullopt : FileSys::look(asked);
    if (dir.isEmpty()) {
        out.refusal = Refusal::Missing;
        return out;
    }
    out.refusal = place(dir);
    if (out.refusal != Refusal::None)
        return out;
    if (!self || (self->link && !self->synced)) { // verilen şey başka bir klasöre bağ
        out.refusal = self ? Refusal::Place : Refusal::Missing;
        return out;
    }
    out.dir = dir;
    const auto all = FileSys::list(dir);
    if (!all) {
        out.refusal = Refusal::Missing;
        return out;
    }
    out.refusal = nature(dir, *all);
    if (out.refusal != Refusal::None)
        return out;

    Look look(dir, *all, stop);
    out.files = look.files();
    if (!out.files) {
        out.refusal = Refusal::Empty;
        return out;
    }
    look.byKind();
    look.byKin();
    FileSys::background(); // buradan sonrası dosyaların içini okur
    look.byDate();
    look.byCopies();
    out.whole = look.whole();
    if (stopped(stop)) {
        out.whole = false;
        return out; // token 0: yarım bakışın planı yapılmaz
    }
    Kept kept;
    kept.dir = dir;
    kept.id = self->id;
    for (int i = 0; i < kWays; ++i) {
        out.ways[i] = look.proposal(Way(i));
        kept.ways[i] = look.planned(Way(i));
    }

    const auto has = [&out](Way w) { return out.ways[int(w)].moving > 0; };
    if (has(Way::Date) && look.pictures() * 10 >= out.files * 6)
        out.best = Way::Date;
    else if (has(Way::Kind))
        out.best = Way::Kind;
    else if (has(Way::Kin) || has(Way::Copies))
        out.best = out.ways[int(Way::Kin)].moving >= out.ways[int(Way::Copies)].moving ? Way::Kin : Way::Copies;
    else if (has(Way::Date))
        out.best = Way::Date;

    Shelf& s = shelf();
    const std::lock_guard<std::mutex> hold(s.lock);
    out.token = kept.token = s.next++;
    s.plans.push_back(std::move(kept));
    if (s.plans.size() > kKept)
        s.plans.erase(s.plans.begin());
    return out;
}

Result run(quint64 token, Way way, const Stop& stop)
{
    Shelf& s = shelf();
    Kept kept;
    {
        const std::lock_guard<std::mutex> hold(s.lock);
        const auto it = std::find_if(s.plans.begin(), s.plans.end(), [&](const Kept& k) { return k.token == token; });
        if (!token || it == s.plans.end() || int(way) < 0 || int(way) >= kWays)
            return {};
        kept = *it;
    }
    const std::lock_guard<std::mutex> work(s.work);
    // Plan gösterildiğinden beri klasörün kendisi değişmiş olabilir
    const auto self = FileSys::look(kept.dir);
    const auto all = self && self->id == kept.id && place(kept.dir) == Refusal::None ? FileSys::list(kept.dir) : std::nullopt;
    if (!all || nature(kept.dir, *all) != Refusal::None)
        return {};
    Planned& p = kept.ways[int(way)];
    int orphans = 0; // aslı gitmiş ya da değişmiş kopya artık kopya değildir
    auto& moves = p.batch.moves;
    moves.erase(std::remove_if(moves.begin(), moves.end(), [&](const Tidy::Move& m) {
        const auto it = p.first.constFind(m.name);
        if (it == p.first.cend())
            return false;
        const auto now = FileSys::look(join(kept.dir, it->name));
        const bool gone = !now || !(*now == it->was);
        orphans += gone;
        return gone;
    }), moves.end());
    const Tidy::Done d = Tidy::carry(p.batch, book(), stop.get());
    return {d.ok, d.moved, d.busy, d.left + orphans};
}

bool undoable() { return Tidy::undoable(logDir()); }

QString lastDir()
{
    const QString log = logDir();
    QString state = log + QDir(log).entryList({QStringLiteral("toplama-*.json")}, QDir::Files, QDir::Name).join(QLatin1Char('/'));
    Shelf& s = shelf();
    {
        const std::lock_guard<std::mutex> hold(s.lock);
        state += QLatin1Char('/') + QString::number(s.undone);
        if (s.lastLog == state)
            return s.last;
    }
    const QString dir = Tidy::lastDir(book());
    const std::lock_guard<std::mutex> hold(s.lock);
    s.last = dir;
    s.lastLog = state;
    return dir;
}

Result undo()
{
    const std::lock_guard<std::mutex> work(shelf().work);
    const Tidy::Book b = book();
    const Tidy::Done d = Tidy::undo(b);
    if (!d.ok) { // klasör silinmiş ya da taşınmışsa günlüğü öncekilerin önünü tıkamasın; diski takılı değilse bekler
        const QString dir = Tidy::lastDir(b);
        if (!dir.isEmpty() && !FileSys::look(dir) && FileSys::look(QFileInfo(dir).path()))
            Tidy::setAside(b);
    }
    {
        const std::lock_guard<std::mutex> hold(shelf().lock);
        ++shelf().undone;
    }
    return {d.ok, d.moved, d.busy, d.left};
}

void useLog(const QString& dir)
{
    Shelf& s = shelf();
    const std::lock_guard<std::mutex> hold(s.lock);
    s.log = dir;
}

} // namespace Sorting
