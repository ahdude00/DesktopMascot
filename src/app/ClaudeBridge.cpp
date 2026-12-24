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

void ClaudeBridge::onNewConnection()
{
    while (QLocalSocket* s = m_server.nextPendingConnection()) {
        m_buffers.insert(s, {});
        connect(s, &QLocalSocket::readyRead, this, [this, s] { drain(s, false); });
        connect(s, &QLocalSocket::disconnected, this, [this, s] {
            drain(s, true);
            m_buffers.remove(s);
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
    QByteArray& buf = it.value();
    buf += s->readAll();
    if (buf.size() > (1 << 20)) { // bozuk istemciye karşı sınır
        buf.clear();
        return;
    }
    qsizetype nl;
    while ((nl = buf.indexOf('\n')) >= 0) {
        const QByteArray line = buf.left(nl);
        buf.remove(0, nl + 1);
        handleLine(line);
    }
    if (final && !buf.trimmed().isEmpty()) {
        handleLine(buf);
        buf.clear();
    }
}

// Gelen her olayı kısa bir satır olarak %LOCALAPPDATA%\myGuard\Gardi\events.log dosyasına yazar.
static void logEvent(const QString& ev, const QJsonObject& pl)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dir);
    QFile f(dir + QStringLiteral("/events.log"));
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

void ClaudeBridge::handleLine(const QByteArray& line)
{
    const QJsonDocument doc = QJsonDocument::fromJson(line.trimmed());
    if (!doc.isObject())
        return;
    const QJsonObject o = doc.object();
    const QString ev = o.value(QStringLiteral("event")).toString();
    const QJsonObject pl = o.value(QStringLiteral("payload")).toObject();
    logEvent(ev, pl);

    ClaudeEvent e;
    e.sessionId = pl.value(QStringLiteral("session_id")).toString();
    e.message = pl.value(QStringLiteral("message")).toString();
    const QString cwd = pl.value(QStringLiteral("cwd")).toString();
    if (!cwd.isEmpty())
        e.project = QFileInfo(QDir::cleanPath(QDir::fromNativeSeparators(cwd))).fileName();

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
