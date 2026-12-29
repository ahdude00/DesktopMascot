#pragma once

#include <QJsonObject>
#include <QString>
#include <functional>
#include <memory>
#include <optional>

class Character;

// Gardi'nin öbür bilgisayarda misafirken çalışan hâli: aynı program, "Gardi.exe --misafir". Karşılayıcı açar, giriş ve
// çıkışından satır satır JSON konuşur; ana bilgisayardaki Gardi'yle arasındaki her şey oradan geçer (LinkReflex).
//
//   ana -> misafir  {"op":"gel","kim":"porsuk","yan":-1,"paket":"Tatil","kal":false}   hangi kenardan, elinde ne var, kalacak mı
//                   {"op":"don","hemen":true}
//   Karşılayıcı     {"op":"paket","sonuc":0,"eksik":0,"ad":"Tatil","yer":"C:/…"}       dosya geldi
//                   {"op":"yapabilir","gotur":true}                                  üstüne bırakılanı gönderebilir
//                   {"op":"yolda","ad":"Tatil","cok":0}                             bırakılan yola çıktı; ad boşsa verilecek bir şey yok
//   misafir -> Karşılayıcı  !yol C:/…  (her öğe için), sonra !gonder
//   misafir -> ana  {"op":"hazir"}  {"op":"geldim"}  {"op":"olmaz"}  {"op":"gitti","paket":"Tatil"}   paket: getirdiği
namespace Guest {

bool active();        // bu süreç misafir
void begin();         // main'in en başında, --misafir ile
extern std::function<void(const QString&)> become; // karakteri değiştirir; Brain hazır olunca verilir

// Girişten okur; satırlar ana iş parçacığında gelir. Giriş kapanınca (Karşılayıcı gitti, kablo çıktı) program biter.
void listen(std::function<void(const QJsonObject&)> hear);
void say(const QJsonObject& line);
void command(const QString& line); // Karşılayıcı'ya, "!" ile başlar: öbür bilgisayara geçmez
QJsonObject op(const char* name);

// ---- ana bilgisayarda: öbürüne gidecek program
struct Pack {
    QString print; // içeriğin özeti, 16 onaltılık hane
    QString dir;   // ".../surum-<özet>"
};
// Bu Gardi'nin çalışması için gerekenleri into'nun içine bir kez kopyalar. Uzun sürebilir; olmazsa boş.
std::optional<Pack> pack(const QString& into);
bool atLeast(const QString& version, int major, int minor); // "0.2.0"; sürüme benzemiyorsa false

} // namespace Guest
