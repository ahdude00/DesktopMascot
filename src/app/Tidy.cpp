#include "Tidy.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>
#include <iterator>
#include <optional>

using FileSys::Entry;
using FileSys::Moved;
using Tidy::Batch;
using Tidy::Book;

namespace {

constexpr int kMaxPath = 259;  // bundan uzun yolu birçok program açamaz; oraya taşımayız
constexpr int kKeep = 50;      // saklanan toplama günlüğü
constexpr int kMaxKept = 20000;
constexpr int kStuck = 2;      // geri almak bu kadar kez boşa çıkan günlük sırasını eskilere verir
constexpr qint64 kMaxLog = 64 * 1024 * 1024;

const QString kPictures = QStringLiteral("Resimler"), kPapers = QStringLiteral("Belgeler"), kVideos = QStringLiteral("Videolar"),
              kMusic = QStringLiteral("Müzikler"), kArchives = QStringLiteral("Arşivler"), kSetups = QStringLiteral("Kurulumlar");

const QStringList& folders()
{
    static const QStringList all{kPictures, kPapers, kVideos, kMusic, kArchives, kSetups};
    return all;
}

QString low(const QString& s) { return s.toCaseFolded(); }
QString suffixOf(const QString& name) { return low(name.mid(name.lastIndexOf(QLatin1Char('.')) + 1)); }
QString stemOf(const QString& name) { return low(name.left(name.lastIndexOf(QLatin1Char('.')))); }

QString join(const QString& dir, const QString& name) { return dir + QLatin1Char('/') + name; }

// ---------------------------------------------------------------- günlük

// Diske işlenmeden true dönmez (QSaveFile kapatmadan önce FlushFileBuffers/fsync çağırır); eskisi ancak o zaman değişir
bool save(const QString& path, const QJsonObject& o)
{
    QSaveFile f(path);
    const QByteArray data = QJsonDocument(o).toJson(QJsonDocument::Compact);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit();
}

std::optional<QJsonObject> load(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > kMaxLog)
        return std::nullopt;
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll());
    return d.isObject() ? std::optional(d.object()) : std::nullopt;
}

QJsonObject toJson(const Batch& b)
{
    QJsonArray moves;
    for (const Tidy::Move& m : b.moves)
        moves.append(QJsonArray{m.name, m.to, QString::number(m.was.id), QString::number(m.was.size), QString::number(m.was.changed)});
    QJsonObject o{{QStringLiteral("klasor"), b.dir}, {QStringLiteral("acilan"), QJsonArray::fromStringList(b.made)}, {QStringLiteral("dosyalar"), moves}};
    if (b.stuck > 0)
        o.insert(QStringLiteral("bosuna"), b.stuck);
    return o;
}

// Günlük elle değiştirilmiş ya da bozulmuş olabilir: yalnızca kendi yazacağımız biçimdeki satırlar kabul edilir
std::optional<Batch> fromJson(const QJsonObject& o, const Book& book)
{
    Batch b;
    b.dir = o.value(QLatin1String("klasor")).toString();
    if (b.dir.isEmpty() || !o.value(QLatin1String("dosyalar")).isArray())
        return std::nullopt;
    b.stuck = std::clamp(o.value(QLatin1String("bosuna")).toInt(), 0, 1000000);
    for (const QJsonValue& v : o.value(QLatin1String("acilan")).toArray())
        if (book.folder(v.toString()))
            b.made << v.toString();
    for (const QJsonValue& v : o.value(QLatin1String("dosyalar")).toArray()) {
        const QJsonArray a = v.toArray();
        Tidy::Move m;
        m.name = a.at(0).toString();
        m.to = a.at(1).toString();
        bool ok[3];
        m.was.id = a.at(2).toString().toLongLong(&ok[0]);
        m.was.size = a.at(3).toString().toLongLong(&ok[1]);
        m.was.changed = a.at(4).toString().toLongLong(&ok[2]);
        const QString in = m.to.section(QLatin1Char('/'), 0, 0), as = m.to.section(QLatin1Char('/'), 1);
        if (!ok[0] || !ok[1] || !ok[2] || m.name.isEmpty() || as.isEmpty() || Tidy::oddName(m.name) || Tidy::oddName(as) || !book.folder(in))
            return std::nullopt;
        b.moves.append(m);
    }
    return b;
}

QString logName(int n) { return QStringLiteral("toplama-%1.json").arg(n, 6, 10, QLatin1Char('0')); }

QStringList logs(const QString& dir) // eskiden yeniye
{
    return QDir(dir).entryList({QStringLiteral("toplama-??????.json")}, QDir::Files, QDir::Name);
}

QString nextLog(const QString& dir)
{
    const QStringList all = logs(dir);
    return join(dir, logName(all.isEmpty() ? 1 : all.last().mid(8, 6).toInt() + 1));
}

void trim(const QString& dir)
{
    const QStringList all = logs(dir);
    for (qsizetype i = 0; i + kKeep < all.size(); ++i)
        QFile::remove(join(dir, all[i]));
}

// Geri alınanlar: istemediği belli, kendiliğinden bir daha toplanmaz
QString keptPath(const QString& log) { return join(log, QStringLiteral("geri-alinan.json")); }

QStringList kept(const QString& log)
{
    QStringList out;
    if (const auto o = load(keptPath(log)))
        for (const QJsonValue& v : o->value(QLatin1String("dosyalar")).toArray())
            out << v.toString();
    return out;
}

QString mark(const QString& name, qint64 id) { return QString::number(id) + QLatin1Char('/') + name; }

void keep(const QString& log, const QStringList& more)
{
    QStringList all = kept(log) + more;
    all.removeDuplicates();
    if (all.size() > kMaxKept)
        all = all.mid(all.size() - kMaxKept);
    save(keptPath(log), {{QStringLiteral("dosyalar"), QJsonArray::fromStringList(all)}});
}

// En son okunabilen günlük; bozuk olan atlanır. Üst üste boşa çıkan, eskilerin önünü tıkamasın diye onlardan sonraya kalır.
std::optional<Batch> latest(const Book& book, QString* path)
{
    const QStringList all = logs(book.log);
    std::optional<Batch> best;
    for (auto it = all.crbegin(); it != all.crend(); ++it) {
        const QString at = join(book.log, *it);
        const auto o = load(at);
        auto b = o ? fromJson(*o, book) : std::nullopt;
        if (!b || (best && b->stuck >= best->stuck))
            continue;
        best = std::move(b);
        *path = at;
        if (best->stuck < kStuck)
            break;
    }
    return best;
}

// Yalnızca boşsa kalkar (RemoveDirectory doluyu kaldırmaz); junction'a dönüşmüşse ellenmez
void dropEmpty(const QString& dir, const QStringList& made, bool synced)
{
    for (const QString& f : made)
        if (const auto e = FileSys::look(join(dir, f)); e && e->dir && e->fit(synced))
            QDir(dir).rmdir(f);
}

Book downloadsBook(const QString& log) { return {log, Tidy::allowed, [](const QString& f) { return folders().contains(f); }, true, false}; }

} // namespace

namespace Tidy {

// "a.jpg" -> "a (2).jpg", "a.tar.gz" -> "a (2).tar.gz"
QString numbered(const QString& name, int n)
{
    if (n < 2)
        return name;
    qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0)
        dot = name.size();
    if (const QString stem = name.left(dot); stem.size() > 4 && stem.endsWith(QLatin1String(".tar"), Qt::CaseInsensitive))
        dot -= 4;
    return QStringLiteral("%1 (%2)%3").arg(name.left(dot), QString::number(n), name.mid(dot));
}

bool tooLong(const QString& path) { return path.size() > kMaxPath; }

// Adın kendisi şüpheliyse dokunulmaz: gizli/geçici adlar, günlüğe aynen yazılamayacak bozuk karakterler
bool oddName(const QString& n)
{
    return n.startsWith(QLatin1Char('.')) || n.startsWith(QLatin1Char('~')) || n.endsWith(QLatin1Char(' ')) || n.endsWith(QLatin1Char('.'))
        || n.contains(QLatin1Char('/')) || n.contains(QLatin1Char('\\')) || QString::fromUtf8(n.toUtf8()) != n;
}

bool allowed(const QString& path)
{
    const QString dir = QFileInfo(path).canonicalFilePath(); // kısa adlar ve bağlar çözülür
    if (dir.isEmpty() || QDir(dir).isRoot() || !FileSys::usable(path))
        return false;
    const auto inside = [](const QString& in, const QString& out) { // in, out'un kendisi ya da altında
        return !out.isEmpty() && (in + QLatin1Char('/')).startsWith(out + QLatin1Char('/'), Qt::CaseInsensitive);
    };
    using P = QStandardPaths;
    for (P::StandardLocation l : {P::HomeLocation, P::DesktopLocation, P::DocumentsLocation, P::PicturesLocation, P::MoviesLocation,
                                  P::MusicLocation, P::AppLocalDataLocation, P::GenericDataLocation, P::GenericConfigLocation})
        for (const QString& known : {P::writableLocation(l), QFileInfo(P::writableLocation(l)).canonicalFilePath()})
            if (inside(known, dir))
                return false;
    for (const char* system : {"SystemRoot", "ProgramFiles", "ProgramFiles(x86)", "ProgramData"})
        if (const QString s = QDir::fromNativeSeparators(qEnvironmentVariable(system)); inside(dir, s) || inside(s, dir))
            return false;
    return true;
}

bool partial(const QString& name)
{
    static const QSet<QString> all{QStringLiteral("crdownload"), QStringLiteral("part"), QStringLiteral("partial"), QStringLiteral("tmp"),
                                   QStringLiteral("download"), QStringLiteral("opdownload"), QStringLiteral("aria2"), QStringLiteral("!ut"),
                                   QStringLiteral("!qb"), QStringLiteral("bc!")};
    return all.contains(suffixOf(name));
}

QString folderOf(const QString& name)
{
    static const QHash<QString, QString> map = [] {
        QHash<QString, QString> m;
        const auto add = [&m](const QString& folder, const char* list) {
            for (const QString& s : QString::fromLatin1(list).split(QLatin1Char(' ')))
                m.insert(s, folder);
        };
        add(kPictures, "jpg jpeg jfif png gif bmp webp tif tiff heic heif avif svg ico");
        add(kPapers, "pdf doc docx rtf odt txt xls xlsx xlsm csv ods ppt pptx pps ppsx odp epub");
        add(kVideos, "mp4 mkv avi mov wmv webm m4v mpg mpeg");
        add(kMusic, "mp3 wav flac m4a ogg opus wma aac");
        add(kArchives, "zip rar 7z tar gz tgz bz2 xz zst");
        add(kSetups, "msi msix msixbundle appx appxbundle");
        return m;
    }();
    if (name.lastIndexOf(QLatin1Char('.')) <= 0)
        return {};
    const QString suffix = suffixOf(name);
    // Kurulum olduğu adından belli olmayan .exe, yanındaki dosyalarla çalışan bir program olabilir
    static const QRegularExpression setup(QStringLiteral("setup|install|kurulum"), QRegularExpression::CaseInsensitiveOption);
    if (suffix == QLatin1String("exe"))
        return name.contains(setup) ? kSetups : QString();
    // Parçalı arşiv (a.part1.rar): parçaları bir arada durmalı
    static const QRegularExpression piece(QStringLiteral("\\.part\\d+\\.rar$"), QRegularExpression::CaseInsensitiveOption);
    if (name.contains(piece))
        return {};
    return map.value(suffix);
}

Plan plan(const Task& t)
{
    Plan out;
    if (!allowed(t.dir))
        return out;
    const auto all = FileSys::list(t.dir);
    if (!all)
        return out;
    out.ok = true;

    // Adı aynı, türü başka dosyalar birbirine bağlı olabilir (film.mkv + film.srt, a.rar + a.r00, rapor.pdf + rapor.lnk):
    // hepsi aynı klasöre gitmeyecekse hiçbiri gitmez. Yarım inen dosyanın adını taşıyana da dokunulmaz.
    QHash<QString, QString> group;
    QSet<QString> split;
    QStringList halves;
    bool kit = false; // kurulumun yanında duran parçaları var
    for (const Entry& e : *all) {
        if (e.dir)
            continue;
        ++out.files;
        const QString suffix = suffixOf(e.name), stem = stemOf(e.name), folder = folderOf(e.name);
        if (partial(e.name)) {
            halves << low(e.name);
            continue;
        }
        if (const auto it = group.constFind(stem); it != group.cend() && *it != folder)
            split << stem;
        group.insert(stem, folder);
        kit = kit || QStringList{QStringLiteral("cab"), QStringLiteral("bin"), QStringLiteral("dll"), QStringLiteral("msp"), QStringLiteral("mst")}.contains(suffix);
    }

    const auto coming = [&halves](const QString& name) { // "a.zip" için: a.zip.aria2, a.Xy12.zip.part
        const QString head = stemOf(name) + QLatin1Char('.');
        return std::any_of(halves.begin(), halves.end(), [&](const QString& h) { return h.startsWith(head); });
    };

    const QStringList keptList = t.again ? QStringList() : kept(t.log);
    const QSet<QString> leave(keptList.begin(), keptList.end());
    QHash<QString, QSet<QString>> names; // alt klasörlerde dolu adlar
    QHash<QString, bool> open;           // alt klasör kullanılabilir mi
    const auto usable = [&](const QString& folder) {
        if (const auto it = open.constFind(folder); it != open.cend())
            return *it;
        bool ok = true;
        const auto there = std::find_if(all->begin(), all->end(), [&](const Entry& e) { return low(e.name) == low(folder); });
        if (there != all->end()) { // kullanıcının klasörü olabilir: yalnızca içine eklenir
            const auto in = there->dir && there->plain() ? FileSys::list(join(t.dir, there->name)) : std::nullopt;
            ok = in.has_value();
            for (const Entry& e : in ? *in : QVector<Entry>())
                names[folder] << low(e.name);
        } else if (tooLong(join(t.dir, folder))) {
            ok = false;
        }
        open.insert(folder, ok);
        if (ok && there == all->end())
            out.made << folder;
        return ok;
    };

    for (const Entry& e : *all) {
        const QString folder = e.dir || !e.plain() || e.size <= 0 || oddName(e.name) ? QString() : folderOf(e.name);
        if (folder.isEmpty() || split.contains(stemOf(e.name)) || coming(e.name) || leave.contains(mark(e.name, e.id)))
            continue;
        if (folder == kSetups && (kit || e.readOnly)) // salt okunur programın çalışıp çalışmadığı anlaşılmaz
            continue;
        if (t.now - std::max({e.born, e.changed, e.touched}) < t.rest) { // indirilen dosyanın değişme tarihi sunucudan eski gelebilir
            ++out.young;
            continue;
        }
        if (!usable(folder))
            continue;
        QSet<QString>& taken = names[folder];
        int n = 1;
        while (n < 1000 && taken.contains(low(numbered(e.name, n))))
            ++n;
        const QString as = numbered(e.name, n);
        if (n == 1000 || tooLong(join(t.dir, folder + QLatin1Char('/') + as)))
            continue;
        taken << low(as);
        out.moves.append({e.name, folder + QLatin1Char('/') + as, e});
    }
    // Hiç dosyası çıkmayan klasör açılmaz
    out.made.erase(std::remove_if(out.made.begin(), out.made.end(), [&](const QString& f) {
        return std::none_of(out.moves.begin(), out.moves.end(), [&](const Move& m) { return m.to.startsWith(f + QLatin1Char('/')); });
    }), out.made.end());
    return out;
}

Done tidy(const Task& t)
{
    const Plan p = plan(t);
    return p.ok ? carry({t.dir, p.made, p.moves}, downloadsBook(t.log)) : Done();
}

Done carry(Batch b, const Book& book, const std::atomic<bool>* stop)
{
    Done out;
    const QString& log = book.log;
    if (!QDir().mkpath(log))
        return out;
    out.ok = true;
    if (b.moves.isEmpty())
        return out;
    const QString path = nextLog(log);
    if (QFile::exists(path) || !save(path, toJson(b))) { // günlük yoksa taşıma da yok
        out.ok = false;
        return out;
    }

    QHash<QString, bool> ready;
    QVector<Move> done;
    bool written = true;
    for (Move& m : b.moves) {
        if (stop && *stop) {
            ++out.left;
            continue;
        }
        const QString folder = m.to.section(QLatin1Char('/'), 0, 0);
        if (!ready.contains(folder)) {
            if (b.made.contains(folder))
                QDir(b.dir).mkdir(folder);
            const auto e = FileSys::look(join(b.dir, folder));
            ready[folder] = e && e->dir && e->fit(book.synced);
        }
        Moved r = Moved::No;
        for (int n = 2; ready[folder] && written; ++n) {
            r = FileSys::move(join(b.dir, m.name), join(b.dir, m.to), m.was, book.synced);
            if (r != Moved::Taken || n > 20)
                break;
            // O ad bu arada dolmuş: sıradakini önce günlüğe yazar, sonra dener
            m.to = folder + QLatin1Char('/') + numbered(m.name, n);
            written = !tooLong(join(b.dir, m.to)) && save(path, toJson(b));
        }
        if (r == Moved::Yes) {
            ++out.moved;
            done.append(m);
        } else if (r == Moved::Busy) {
            ++out.busy;
        } else if (r != Moved::Gone) {
            ++out.left;
        }
    }

    if (done.isEmpty()) {
        dropEmpty(b.dir, b.made, book.synced);
        QFile::remove(path);
    } else if (done.size() < b.moves.size()) {
        b.moves = done;
        save(path, toJson(b)); // yazılamazsa eskisi durur, o da doğrudur
    }
    trim(log);
    return out;
}

bool undoable(const QString& log) { return !logs(log).isEmpty(); }

Done undo(const QString& log) { return undo(downloadsBook(log)); }

QString lastDir(const Book& book)
{
    QString path;
    const auto b = latest(book, &path);
    return b ? b->dir : QString();
}

void setAside(const Book& book)
{
    QString path;
    if (!latest(book, &path))
        return;
    // Kenara konan günlüğün numarası yeniden kullanılır: eskisi duruyorsa rename olmaz, boş bir ad bulunur
    QString to = path + QStringLiteral(".kayip");
    for (int n = 2; QFile::exists(to); ++n)
        to = path + QStringLiteral(".kayip%1").arg(n);
    if (!QFile::rename(path, to))
        qWarning("Günlük kenara konamadı: %s", qPrintable(path));
}

Done undo(const Book& book)
{
    Done out;
    QString path;
    std::optional<Batch> b = latest(book, &path);
    if (!b || !book.place(b->dir))
        return out;
    out.ok = true;

    QStringList marks;
    for (const Move& m : std::as_const(b->moves))
        marks << mark(m.name, m.was.id);
    if (book.remember)
        keep(book.log, marks); // önce: ortasında kesilirse geri konanlar yeniden toplanmasın

    QVector<Move> later;
    for (const Move& m : std::as_const(b->moves)) {
        // Klasörün yerine başka bir yere giden bağ konmuş olabilir
        const auto in = FileSys::look(join(b->dir, m.to.section(QLatin1Char('/'), 0, 0)));
        const Moved r = in && in->dir && in->fit(book.synced) ? FileSys::move(join(b->dir, m.to), join(b->dir, m.name), m.was, book.synced) : Moved::Gone;
        if (r == Moved::Yes) {
            ++out.moved;
        } else if (r == Moved::Busy || r == Moved::No) { // sonra yeniden denenebilir
            ++(r == Moved::Busy ? out.busy : out.left);
            later.append(m);
        } else if (const auto home = FileSys::look(join(b->dir, m.name)); !home || home->id != m.was.id) { // zaten eski yerindeyse (taşınamadan kesilmiş) söylenecek bir şey yok
            ++out.left;
            if (r == Moved::Taken) // eski adındaki dosya kalkınca geri konabilir
                later.append(m);
        }
    }
    dropEmpty(b->dir, b->made, book.synced);
    if (later.isEmpty()) {
        QFile::remove(path);
    } else {
        b->moves = later;
        b->stuck = out.moved > 0 || out.busy > 0 ? 0 : b->stuck + 1;
        save(path, toJson(*b));
    }
    return out;
}

} // namespace Tidy
