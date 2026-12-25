#pragma once

#include <QHash>
#include <QJsonObject>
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
        Resume,     // Claude bir aracı çalıştırdı, yani bekleme bitti
        ToolFail,   // bir araç hata verdi, Claude devam ediyor
        Error,      // Claude hata yüzünden durdu (ör. API hatası)
        End         // oturum kapandı
    };
    Kind kind = Stop;
    QString sessionId;
    QString project;
    QString message;
    QString toolHash; // Resume ve ToolFail: hangi araç çağrısı
};

// Claude Code bir araç için izin istiyor ve cevabı bekliyor.
struct PermissionAsk {
    enum Decision { None, Allow, Deny }; // None: Gardi karar vermez, terminalde sorulur
    quint64 id = 0;
    QString sessionId;
    QString project;
    QString tool;
    QJsonObject input;
    QString toolHash;
};

// Claude Code hook'larından gelen olayları yerel bir named pipe üzerinden dinler.
// gardi-notify.exe her olayda tek satırlık bir JSON gönderir:
//   {"event":"stop|notify|question|prompt|resume|fail|error|end","payload":<hook'un stdin JSON'undan alanlar>}
// Olay -> hook: fail PostToolUseFailure, error StopFailure, end SessionEnd. Bu üçü isteğe bağlıdır; bağlı
// değilse Gardi yalnızca o tepkileri vermez.
// "ask" (PermissionRequest) iki yönlüdür: Gardi üstlenirse hemen "wait", sonra "allow", "deny" ya da "none" yazar.
class ClaudeBridge : public QObject {
    Q_OBJECT
public:
    explicit ClaudeBridge(QObject* parent = nullptr);
    ~ClaudeBridge() override;
    bool listen();
    void close();
    static bool installed(); // bu bilgisayarda Claude Code var mı
    static bool hooked();    // Gardi ona daha önce bağlanmış mı
    static QString serverName();
    void answer(quint64 id, PermissionAsk::Decision d);

signals:
    void eventReceived(const ClaudeEvent& e);
    void askReceived(const PermissionAsk& a); // bağlı olan hemen answer() çağırırsa istek hiç üstlenilmemiş olur
    void askGone(quint64 id);                 // Claude Code beklemeyi bıraktı (ör. terminalde cevaplandı)

private:
    void onNewConnection();
    void drain(QLocalSocket* s, bool final);
    void handleLine(QLocalSocket* s, const QByteArray& line);
    void handleAsk(QLocalSocket* s, const QJsonObject& payload);

    QLocalServer m_server;
    QHash<QLocalSocket*, QByteArray> m_buffers;
    QHash<quint64, QLocalSocket*> m_asks; // cevap bekleyenler
    quint64 m_nextAsk = 1;
};
