#pragma once

#include <QImage>
#include <QRectF>

class QPainter;

// Gardi'nin ve ağacın değişmeyen parçalarını üç boyutlu olarak yontup ışıklandırır. Her parça bir uzaklık
// fonksiyonudur (SDF); ışın yürütmeyle bulunan her yüzey noktasında yumuşak gölge, kuytu karartması (AO),
// GGX parlaması, stüdyo ışığı yansıması ve kenar ışığı hesaplanır. Sonuç bir resimdir: bir kez üretilir, sonra
// her karede yalnızca basılır. Harici kütüphane ve ekran kartı gerekmez.
namespace Sculpt {

enum class Part { Head, Glass, Body, Boot, Arm, Mitt, Ball, Santa, Pompom, Desk, Laptop, Mug, Snowball, Tree, Pine,
                  House, Sign, Sleigh, SantaArm, Deer, DeerFore, DeerHind, DeerShin, Present, Capsule, PawEgg,
                  Phones, PhonesSide, Nightcap, Party, Bongo, GlassesRound, GlassesThick, Monocle,
                  Cap,                      // kazanılan şapkaların ilki; önden görünüşleri, ardından yandan görünüşleri
                  CapSide = Cap + 12 };

// Kazanılan şapkalar ve gözlükler (Wear::capKind, glassKind); sıraları ayarlarda saklanır, sona eklenir
inline constexpr int kCaps = 12, kGlasses = 3, kWreath = 9; // kWreath: ortası açık çiçek tacı
inline Part capPart(int kind, bool side) { return Part(int(side ? Part::CapSide : Part::Cap) + kind); }
inline Part glassPart(int kind) { return Part(int(Part::GlassesRound) + kind); }

// Yılbaşı şapkasının ponponunun yeri; şapkanın tabanı (0,0)
inline constexpr double kHatTip[2] = {53, -12};
inline constexpr double kNightTip[2] = {61, 3}; // gece başlığınınki

QRectF bounds(Part part);            // parçanın birim koordinatlarındaki çerçevesi (y aşağı)
QImage render(Part part, double res, bool background = false); // background: işlemcinin yarısını boş bırakır; res: birim başına piksel. İş parçacıklarına bölünür; ekrandan bağımsız.
void sculpt(QPainter& p, Part part);  // parçayı birim koordinatlarına basar; ilk seferde üretir, sonra saklar
bool warm(Part part, double res);           // hazır mı; değilse o ölçekte arka planda yontmaya başlar
bool sculptLater(QPainter& p, Part part);   // büyük parçalar için: arka planda yontar, hazır olana kadar false döner

} // namespace Sculpt
