#include "ClaudeBridge.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>

ClaudeBridge::ClaudeBridge(QObject* parent)
    : QObject(parent)
{
    connect(&m_server, &QLocalServer::newConnection, this, &ClaudeBridge::onNewConnection);
}

ClaudeBridge::~ClaudeBridge()
{
    // Kapanırken cevap bekleyenler olabilir: bağlantıları kararsız kapanır, sorular terminalde kalır.
    for (QLocalSocket* s : m_buffers.keys())
        s->disconnect(this);
}

QString ClaudeBridge::serverName()
{
    // gardi-notify aynı adı kullanır: \\.\pipe\gardi-<kullanıcı adı>
    return QStringLiteral("gardi-") + qEnvironmentVariable("USERNAME");
}

bool ClaudeBridge::listen()
{
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    return m_server.listen(serverName());
}

void ClaudeBridge::close()
{
    m_server.close();
    for (const quint64 id : m_asks.keys())
        answer(id, PermissionAsk::None); // sorular terminalde kalır
}

static QString claudeDir()
{
    const QString custom = qEnvironmentVariable("CLAUDE_CONFIG_DIR");
    return custom.isEmpty() ? QDir::homePath() + QStringLiteral("/.claude") : custom;
}

static QString logPath() { return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/events.log"); }

bool ClaudeBridge::installed()
{
    return QFileInfo(claudeDir()).isDir();
}

bool ClaudeBridge::hooked()
{
    QFile f(claudeDir() + QStringLiteral("/settings.json"));
    if (f.size() < (1 << 22) && f.open(QIODevice::ReadOnly) && f.readAll().contains("gardi-notify"))
        return true;
    return QFileInfo(logPath()).size() > 0; // hook'u projenin ayarında olabilir: daha önce olay gelmiş
}

void ClaudeBridge::onNewConnection()
{
    while (QLocalSocket* s = m_server.nextPendingConnection()) {
        m_buffers.insert(s, {});
        connect(s, &QLocalSocket::readyRead, this, [this, s] { drain(s, false); });
        connect(s, &QLocalSocket::disconnected, this, [this, s] {
            drain(s, true);
            m_buffers.remove(s);
            for (const quint64 id : m_asks.keys(s)) {
                m_asks.remove(id);
                emit askGone(id);
            }
            s->deleteLater();
        });
        drain(s, false);
    }
}

void ClaudeBridge::drain(QLocalSocket* s, bool final)
{
    auto it = m_buffers.find(s);
    if (it == m_buffers.end())
        return;
    // Satırlar önce ayrılır: işlenirken yazılan cevap bağlantıyı kapatıp tamponu silebilir.
    QByteArray& buf = it.value();
    buf += s->readAll();
    if (buf.size() > (1 << 20)) { // bozuk istemciye karşı sınır
        buf.clear();
        return;
    }
    QList<QByteArray> lines;
    qsizetype nl;
    while ((nl = buf.indexOf('\n')) >= 0) {
        lines.append(buf.left(nl));
        buf.remove(0, nl + 1);
    }
    if (final && !buf.trimmed().isEmpty()) {
        lines.append(buf);
        buf.clear();
    }
    for (const QByteArray& line : lines)
        handleLine(s, line);
}

// Gelen her olayı kısa bir satır olarak %LOCALAPPDATA%\myGuard\Gardi\events.log dosyasına yazar.
static void logEvent(const QString& ev, const QJsonObject& pl)
{
    QDir().mkpath(QFileInfo(logPath()).path());
    QFile f(logPath());
    if (f.size() > 512 * 1024)
        f.remove();
    if (!f.open(QIODevice::Append | QIODevice::Text))
        return;
    const QString line = QStringLiteral("%1 %2 session=%3 type=%4 msg=%5\n")
                             .arg(QDateTime::currentDateTime().toString(Qt::ISODate), ev,
                                  pl.value(QStringLiteral("session_id")).toString().left(8),
                                  pl.value(QStringLiteral("notification_type")).toString(),
                                  pl.value(QStringLiteral("message")).toString().left(80));
    f.write(line.toUtf8());
}

static QString projectName(const QJsonObject& pl)
{
    const QString cwd = pl.value(QStringLiteral("cwd")).toString();
    return cwd.isEmpty() ? QString() : QFileInfo(QDir::cleanPath(QDir::fromNativeSeparators(cwd))).fileName();
}

void ClaudeBridge::handleAsk(QLocalSocket* s, const QJsonObject& pl)
{
    PermissionAsk a;
    a.id = m_nextAsk++;
    a.sessionId = pl.value(QStringLiteral("session_id")).toString();
    a.project = projectName(pl);
    a.tool = pl.value(QStringLiteral("tool_name")).toString();
    a.toolHash = pl.value(QStringLiteral("tool_hash")).toString();
    const QJsonValue input = pl.value(QStringLiteral("tool_input"));
    if (a.tool.isEmpty() || !input.isObject()) { // girdi çok büyük ya da bozuk: neye izin verildiği gösterilemez
        s->write("none\n");
        s->flush();
        return;
    }
    a.input = input.toObject();
    m_asks.insert(a.id, s);
    emit askReceived(a);
    if (m_asks.contains(a.id)) {
        s->write("wait\n");
        s->flush();
    }
}

void ClaudeBridge::answer(quint64 id, PermissionAsk::Decision d)
{
    QLocalSocket* s = m_asks.take(id);
    if (!s)
        return;
    s->write(d == PermissionAsk::Allow ? "allow\n" : d == PermissionAsk::Deny ? "deny\n" : "none\n");
    s->flush(); // bağlantıyı gardi-notify kapatır; biz kapatırsak okunmamış cevap silinebilir
}

void ClaudeBridge::handleLine(QLocalSocket* s, const QByteArray& line)
{
    const QJsonDocument doc = QJsonDocument::fromJson(line.trimmed());
    if (!doc.isObject())
        return;
    const QJsonObject o = doc.object();
    const QString ev = o.value(QStringLiteral("event")).toString();
    const QJsonObject pl = o.value(QStringLiteral("payload")).toObject();
    logEvent(ev, pl);
    if (ev == QLatin1String("ask")) {
        handleAsk(s, pl);
        return;
    }

    ClaudeEvent e;
    e.sessionId = pl.value(QStringLiteral("session_id")).toString();
    e.message = pl.value(QStringLiteral("message")).toString();
    e.project = projectName(pl);
    e.toolHash = pl.value(QStringLiteral("tool_hash")).toString();

    if (ev == QLatin1String("stop")) {
        e.kind = ClaudeEvent::Stop;
    } else if (ev == QLatin1String("prompt")) {
        e.kind = ClaudeEvent::Prompt;
    } else if (ev == QLatin1String("resume")) {
        e.kind = ClaudeEvent::Resume;
    } else if (ev == QLatin1String("question")) {
        e.kind = ClaudeEvent::Question;
    } else if (ev == QLatin1String("fail")) {
        e.kind = ClaudeEvent::ToolFail;
    } else if (ev == QLatin1String("error")) {
        e.kind = ClaudeEvent::Error;
    } else if (ev == QLatin1String("end")) {
        e.kind = ClaudeEvent::End;
    } else if (ev == QLatin1String("notify")) {
        const QString type = pl.value(QStringLiteral("notification_type")).toString();
        if (type == QLatin1String("auth_success"))
            return;
        if (type == QLatin1String("permission_prompt") || e.message.contains(QLatin1String("permission"), Qt::CaseInsensitive))
            e.kind = ClaudeEvent::Permission;
        else
            e.kind = ClaudeEvent::Waiting;
    } else {
        return;
    }
    emit eventReceived(e);
}
