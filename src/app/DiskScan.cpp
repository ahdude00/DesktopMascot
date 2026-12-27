#include "DiskScan.h"

#include <QDir>
#include <QElapsedTimer>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <algorithm>
#include <cmath>

namespace DiskScan {

namespace {
constexpr double kGB = 1024.0 * 1024 * 1024;
constexpr double kShare = .08, kLeast = 15 * kGB;
double limit(const FileSys::Space& s) { return std::min(double(s.total) * kShare, kLeast); }
} // namespace

bool low(const FileSys::Space& s, double slack) { return s.total > 0 && double(s.free) < limit(s) * slack; }
double tightness(const FileSys::Space& s) { return low(s) ? 1 - double(s.free) / limit(s) : 0; }

QVector<Root> roots()
{
    using P = QStandardPaths;
    const QStorageInfo system(QDir::rootPath());
    QVector<Root> out;
    const auto add = [&](const QString& path, const QString& name) {
        const QString p = QDir::cleanPath(path);
        const bool known = std::any_of(out.begin(), out.end(), [&](const Root& r) { return r.path.compare(p, Qt::CaseInsensitive) == 0; });
        if (!path.isEmpty() && !known && !QDir(p).isRoot() && QStorageInfo(p) == system) // başka diski boşaltmak işe yaramaz
            out.append({p, name});
    };
    const QString home = P::writableLocation(P::HomeLocation);
    for (const auto& [where, name] : {std::pair{P::DownloadLocation, QStringLiteral("İndirilenler")}, std::pair{P::MoviesLocation, QStringLiteral("Videolar")},
                                      std::pair{P::DesktopLocation, QStringLiteral("Masaüstü")}, std::pair{P::DocumentsLocation, QStringLiteral("Belgeler")},
                                      std::pair{P::PicturesLocation, QStringLiteral("Resimler")}, std::pair{P::MusicLocation, QStringLiteral("Müzikler")}})
        if (const QString p = P::writableLocation(where); QDir::cleanPath(p).compare(QDir::cleanPath(home), Qt::CaseInsensitive) != 0)
            add(p, name);
    add(home, QStringLiteral("Kişisel klasörün"));
    return out;
}

Found biggest(const QVector<Root>& roots, const Limits& limits, const std::shared_ptr<std::atomic<bool>>& stop)
{
    Found out;
    QSet<QString> separate; // kendi başına bakılanlar, başkasının içinde yeniden sayılmaz
    for (const Root& r : roots)
        separate << r.path.toCaseFolded();
    QElapsedTimer t;
    t.start();
    int seen = 0;
    const auto over = [&] { return (stop && *stop) || seen > limits.entries || double(t.elapsed()) > limits.seconds * 1000; };

    const auto weigh = [&](const QString& top) {
        qint64 sum = 0;
        QStringList todo{top};
        while (!todo.isEmpty() && !over()) {
            const QString dir = todo.takeLast();
            const auto in = FileSys::list(dir);
            if (!in)
                continue;
            seen += int(in->size()) + 1;
            for (const FileSys::Entry& e : *in) {
                if (e.link)
                    continue;
                const QString path = dir + QLatin1Char('/') + e.name;
                if (!e.dir)
                    sum += e.cloud ? 0 : e.onDisk;
                else if (!separate.contains(path.toCaseFolded()))
                    todo << path;
            }
        }
        out.whole = out.whole && todo.isEmpty();
        return sum;
    };

    for (const Root& r : roots) {
        if (over()) {
            out.whole = false;
            break;
        }
        const auto in = FileSys::list(r.path);
        for (const FileSys::Entry& e : in ? *in : QVector<FileSys::Entry>()) {
            ++seen;
            const QString path = r.path + QLatin1Char('/') + e.name;
            if (e.hidden || e.link || e.name.startsWith(QLatin1Char('.')) || (!e.dir && e.cloud) || separate.contains(path.toCaseFolded()))
                continue;
            const qint64 bytes = e.dir ? weigh(path) : e.onDisk;
            if (bytes < limits.least)
                continue;
            out.top.append({path, e.name, r.name, bytes, e.dir});
            std::sort(out.top.begin(), out.top.end(), [](const Item& a, const Item& b) { return a.bytes > b.bytes; });
            if (out.top.size() > limits.count)
                out.top.removeLast();
        }
    }
    return out;
}

QString sizeText(qint64 bytes)
{
    const double gb = double(bytes) / kGB, mb = gb * 1024;
    if (mb < 1000)
        return QStringLiteral("%1 MB").arg(std::lround(mb));
    return gb < 9.95 ? QStringLiteral("%1 GB").arg(gb, 0, 'f', 1).replace(QLatin1Char('.'), QLatin1Char(',')) : QStringLiteral("%1 GB").arg(std::lround(gb));
}

} // namespace DiskScan
