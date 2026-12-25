#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>
#include <memory>

// Outlook ve Teams'in Windows'a gösterdiği bildirimler. Windows onları kullanıcının kendi klasöründeki bir veritabanında
// tutar (belgelenmiş bir yol değildir; açılamazsa özellik sessizce durur). Yalnızca okunur, hiçbir şey kaydedilmez ve
// hiçbir yere gönderilmez. Bildirim kapatılınca kaydı da silinir: listeden düşmesi "gördü" demektir.
class Inbox {
public:
    enum class App { Mail, Teams };
    struct Note {
        qint64 id = 0;
        App app = App::Mail;
        QString who, text;   // gönderen (toplantıda başlık) ve konu ya da ilk satır
        bool call = false;    // arama: sonradan hatırlatılmaz
        bool meeting = false; // toplantı hatırlatması
        QString launcher;     // uygulamayı açmak için kimliği
    };

    Inbox();
    ~Inbox();
    void watch(bool on); // kapalıyken veritabanına hiç bakmaz
    // Son çağrıdan beri değiştiyse true; out: şu an duran bildirimler, eskiden yeniye
    bool changed(QVector<Note>* out);
    bool broken() const; // okunamıyor

    static bool read(QVector<Note>* out); // bir kez, çağıran iş parçacığında. InboxWin.cpp
    // Tek bir kaydı yorumlar; Outlook ya da Teams'in değilse, boşsa false
    static bool parse(const QString& app, const QByteArray& xml, Note* out);

private:
    struct State;
    std::shared_ptr<State> m_state;
    int m_seen = 0;
};
