#pragma once

#include <QMargins>
#include <QRect>
#include <QSize>
#include <QVector>

// Pencerelerin saf yerleşimi: ortalık karışık mı, hangi pencere nereye gider. Windows bilmez; hepsi fiziksel piksel.
// Çerçeve, pencerenin görünen yüzüdür; görünmez kenarlıkları shadow'dadır (dış dikdörtgen = çerçeve + shadow).
namespace Layout {

struct Screen {
    QRect whole, work;
    double scale = 1; // DPI / 96
};

struct Window {
    quintptr id = 0;
    quint32 thread = 0;    // pencere numarası yeniden kullanılırsa anlaşılsın
    int screen = 0;
    QRect frame;
    QMargins shadow;
    QSize least, most;     // çerçevenin en küçük ve en büyük boyu; boşsa bilinmiyor
    bool zoomed = false;   // ekranı kaplamış
    bool full = false;     // tam ekran
    bool movable = false;  // dizilebilir: sıradan, boyu değişen, izni yeten pencere
    QRect normal;          // zoomed iken küçülünce döneceği yer, dış dikdörtgen
};

struct World {
    QVector<Screen> screens;
    QVector<Window> windows; // üstten alta
};

// Birbirini örten en az atLeast pencerenin göründüğü ekran, yoksa -1. Ekranı kaplayan pencere altındakileri gizler:
// onlar dağınıklık sayılmaz. Tam ekran uygulama olan ekrana karışılmaz.
int messy(const World& w, int atLeast = 5);

struct Place {
    int window; // World::windows'taki sırası
    QRect frame;
};
// O ekrandaki en üstteki en çok most pencerenin yeni yerleri; dizilecek en az iki pencere yoksa boş.
QVector<Place> plan(const World& w, int screen, int most = 4);

// Bir pencerenin yolu: önce boyunu ve yüksekliğini bulur (from -> mid), sonra dir yönünde itilir (mid -> to).
struct Path {
    QRect from, mid, to;
    int dir = 1;
    QRect at(double heave, double shove) const; // ikisi de 0..1
    double edge(double heave, double shove) const; // itilen kenarın x'i
};
// room: itenin sığması için pencerenin yanında kalması gereken yer
Path path(const QRect& from, const QRect& to, const QRect& work, int room);

// ---- pencerelerin üst üste sırası; listeler üstten alta
QVector<quintptr> aboveOf(const QVector<quintptr>& order, quintptr id);
// Öne fırlamış bir pencere hangisinin hemen arkasına geçmeli: üstünde olması gerekenlerin (above) en alttakinin. Yalnız o
// oynatılır, ötekilerin arasındaki sıra değişmez. group: iletişim kutuları ve sonda kendisi. Sırası doğruysa ya da üstünde
// olması gerekenlerden açık kalan yoksa 0.
quintptr behind(const QVector<quintptr>& order, const QVector<quintptr>& above, const QVector<quintptr>& group);

} // namespace Layout
