#pragma once

#include <QHash>
#include <QLocalServer>
#include <QObject>

class QLocalSocket;

struct ClaudeEvent {
    enum Kind {
        Stop,       // Claude cevabını bitirdi
        Permission, // bir araç için izin bekliyor
        Question,   // AskUserQuestion ile soru soruyor
        Waiting,    // bir süredir senden cevap bekliyor
        Prompt,     // sen bir mesaj gönderdin
        Resume      // Claude bir aracı çalıştırdı, yani bekleme bitti
    };
    Kind kind = Stop;
    QString sessionId;
    QString project;
    QString message;
};

// Claude Code hook'larından gelen olayları yerel bir named pipe üzerinden dinler.
// gardi-notify.exe her olayda tek satırlık bir JSON gönderir:
//   {"event":"stop|notify|question|prompt|resume","payload":<hook'un stdin JSON'u>}
class ClaudeBridge : public QObject {
    Q_OBJECT
public:
    explicit ClaudeBridge(QObject* parent = nullptr);
    bool listen();
    static QString serverName();

signals:
    void eventReceived(const ClaudeEvent& e);

private:
    void onNewConnection();
    void drain(QLocalSocket* s, bool final);
    void handleLine(const QByteArray& line);

    QLocalServer m_server;
    QHash<QLocalSocket*, QByteArray> m_buffers;
};
