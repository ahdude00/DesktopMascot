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
                  House, Sign, Sleigh, SantaArm, Deer, DeerFore, DeerHind, DeerShin, Present, Capsule, PawEgg };

// Yılbaşı şapkasının ponponunun yeri; şapkanın tabanı (0,0)
inline constexpr double kHatTip[2] = {53, -12};

QRectF bounds(Part part);            // parçanın birim koordinatlarındaki çerçevesi (y aşağı)
QImage render(Part part, double res, bool background = false); // background: işlemcinin yarısını boş bırakır; res: birim başına piksel. İş parçacıklarına bölünür; ekrandan bağımsız.
void sculpt(QPainter& p, Part part);  // parçayı birim koordinatlarına basar; ilk seferde üretir, sonra saklar
bool sculptLater(QPainter& p, Part part);   // büyük parçalar için: arka planda yontar, hazır olana kadar false döner

} // namespace Sculpt
