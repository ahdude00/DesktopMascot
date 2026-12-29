#include "Guest.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QStringList>
#include <algorithm>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace {

bool g_active = false;
std::mutex g_out;
constexpr qsizetype kMaxLine = 8192;

qint64 readSome(char* to, qint64 n)
{
#ifdef _WIN32
    DWORD got = 0;
    return ReadFile(GetStdHandle(STD_INPUT_HANDLE), to, DWORD(n), &got, nullptr) ? qint64(got) : 0;
#else
    return ::read(0, to, size_t(n));
#endif
}
void writeAll(const QByteArray& b)
{
#ifdef _WIN32
    DWORD n = 0;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), b.constData(), DWORD(b.size()), &n, nullptr);
#else
    for (qsizetype at = 0; at < b.size();) {
        const auto n = ::write(1, b.constData() + at, size_t(b.size() - at));
        if (n <= 0)
            return;
        at += n;
    }
#endif
}

} // namespace

namespace Guest {

std::function<void(const QString&)> become;

bool active() { return g_active; }
void begin() { g_active = true; }

QJsonObject op(const char* name) { return {{QStringLiteral("op"), QString::fromLatin1(name)}}; }

void listen(std::function<void(const QJsonObject&)> hear)
{
    // Süreçle birlikte biter; ana döngü kapandıktan sonra bir şey göndermez
    std::thread([hear = std::move(hear)] {
        QByteArray buffer;
        char chunk[4096];
        for (qint64 n; (n = readSome(chunk, sizeof chunk)) > 0;) {
            buffer.append(chunk, n);
            for (qsizetype end; (end = buffer.indexOf('\n')) >= 0; buffer.remove(0, end + 1))
                if (const QJsonDocument d = QJsonDocument::fromJson(buffer.left(end)); d.isObject())
                    QMetaObject::invokeMethod(qApp, [hear, o = d.object()] { hear(o); }, Qt::QueuedConnection);
            if (buffer.size() > kMaxLine)
                buffer.clear();
        }
        QMetaObject::invokeMethod(qApp, [] { QCoreApplication::quit(); }, Qt::QueuedConnection);
    }).detach();
}

void say(const QJsonObject& line)
{
    const std::lock_guard<std::mutex> hold(g_out);
    writeAll(QJsonDocument(line).toJson(QJsonDocument::Compact) + '\n');
}

void command(const QString& line)
{
    const std::lock_guard<std::mutex> hold(g_out);
    writeAll(line.toUtf8() + '\n');
}

// ---------------------------------------------------------------- paket

namespace {

// Gardi'nin klasöründe kullanıcının koyduğu başka şeyler de olabilir: yalnızca bilinenler gider
QStringList needed(const QDir& app)
{
    QStringList all;
    for (const char* own : {"Gardi.exe", "Karsilayici.exe"})
        if (app.exists(QLatin1String(own)))
            all << QLatin1String(own);
    all << app.entryList({QStringLiteral("*.dll")}, QDir::Files);
    for (const char* sub : {"generic", "iconengines", "imageformats", "lisanslar", "multimedia", "networkinformation", "platforms", "styles", "tls"}) {
        QDirIterator it(app.filePath(QLatin1String(sub)), QDir::Files);
        while (it.hasNext())
            all << app.relativeFilePath(it.next());
    }
    std::sort(all.begin(), all.end());
    return all;
}

QString printOf(const QDir& app, const QStringList& files)
{
    QCryptographicHash h(QCryptographicHash::Blake2b_256);
    for (const QString& f : files) {
        QFile file(app.filePath(f));
        if (!file.open(QIODevice::ReadOnly))
            return {};
        h.addData(f.toUtf8() + '\n' + QByteArray::number(file.size()) + '\n');
        if (!h.addData(&file))
            return {};
    }
    return QString::fromLatin1(h.result().toHex().left(16));
}

} // namespace

std::optional<Pack> pack(const QString& into)
{
    const QDir app(QCoreApplication::applicationDirPath()), to(into);
    const QStringList files = needed(app);
    if (!files.contains(QLatin1String("Gardi.exe")) || files.size() > 500)
        return std::nullopt;
    Pack p;
    p.print = printOf(app, files);
    if (p.print.isEmpty())
        return std::nullopt;
    const QString name = QStringLiteral("surum-") + p.print;
    p.dir = to.filePath(name);
    if (!QFileInfo(p.dir).isDir()) { // yarıda kesilirse tamamlanmış sanılmasın: önce başka adla
        const QString temp = to.filePath(QStringLiteral("hazirlaniyor"));
        QDir(temp).removeRecursively();
        for (const QString& f : files) {
            const QString target = temp + QLatin1Char('/') + f;
            if (!QDir().mkpath(QFileInfo(target).path()) || !QFile::copy(app.filePath(f), target))
                return std::nullopt;
        }
        if (!QDir().rename(temp, p.dir))
            return std::nullopt;
    }
    for (const QString& old : to.entryList({QStringLiteral("surum-*")}, QDir::Dirs | QDir::NoDotAndDotDot))
        if (old != name)
            QDir(to.filePath(old)).removeRecursively();
    return p;
}

bool atLeast(const QString& version, int major, int minor)
{
    const QStringList parts = version.split(QLatin1Char('.'));
    bool a = false, b = false;
    const int x = parts.value(0).toInt(&a), y = parts.value(1).toInt(&b);
    return parts.size() == 3 && a && b && (x > major || (x == major && y >= minor));
}

} // namespace Guest
