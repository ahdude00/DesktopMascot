#pragma once

#include <QRect>
#include <QString>
#include <QStringList>
#include <QVector>
#include <optional>

// Gardi'nin ihtiyaç duyduğu küçük Win32 yardımcıları.
namespace WinSys {

struct NativeWindow {
    quintptr hwnd;
    QRect rect; // fiziksel piksel, görünen çerçeve (görünmez kenarlıklar hariç)
};

QVector<NativeWindow> visibleWindows();        // üstten alta Z sırasıyla, bu süreç hariç
std::optional<QRect> windowRect(quintptr hwnd); // pencere hâlâ görünür değilse değer yok
void setTopmost(quintptr self, bool on);
void placeBelow(quintptr self, quintptr other); // self'i other'ın hemen arkasına koyar

bool acquireSingleInstance();
quintptr foregroundWindow();          // öndeki üst düzey pencere
bool isOwnWindow(quintptr hwnd);      // bu sürece mi ait?
bool activateWindow(quintptr hwnd);   // pencereyi öne getirir
QString programOf(quintptr hwnd);      // pencerenin programı, küçük harfle: "outlook.exe"
bool openApp(const QStringList& programs, const QString& launcher); // açık penceresini öne getirir, yoksa uygulamayı başlatır
double idleSeconds();                 // son klavye/fare girdisinden beri geçen süre
quint32 lastInput();                  // o girdinin zaman damgası, ms; her girdide değişir
bool userBusy();                      // tam ekran uygulama, sunum modu vb.
bool mouseButtonDown();               // sol, sağ ya da orta tuş basılı mı?
bool escapeDown();
void chime();

bool startupEnabled();
void setStartupEnabled(bool on);
void repairStartup();                 // kayıtlı program yerinde yoksa (klasör taşınmış) bu programı yazar

} // namespace WinSys
