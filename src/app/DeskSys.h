#pragma once

#include "Layout.h"

#include <QRect>
#include <QString>
#include <QVector>
#include <optional>

// Pencereleri dizmenin ve gece görünümünün Windows'a bakan yüzü (DeskWin.cpp). Pencere başlığı, içeriği okunmaz.
namespace DeskSys {

// ---- pencereler. "Hemen" yazanlar beklemez, her karede çağrılabilir; ötekiler ayrı iş parçacığında.
// limits: en küçük ve en büyük boyları pencerelerin kendisine de sorar (donmuş olan dizilemez sayılır).
// only: yalnızca adı böyle başlayanlar (--windows-test).
Layout::World look(bool limits, const QString& only = {});

struct Spot {
    QRect outer;    // Windows'un bildiği dikdörtgen, görünmez kenarlıklarıyla
    QMargins shadow;
    bool zoomed = false;
};
std::optional<Spot> spot(quintptr id, quint32 thread);        // hemen; kapanmış, küçültülmüş ya da başka masaüstündeyse yok
bool held(quintptr id);                                       // hemen; şu an fareyle tutuyor musun
void move(quintptr id, const QRect& outer, bool resize);      // hemen; sırası ve odak değişmez
void unzoom(quintptr id, const QRect& outer);                 // hemen; ekranı kaplayanı o yere indirir; önce kendi eski yerine döner, etkinleşmez

struct Before { // dizmeden önceki hâli
    quintptr id = 0;
    quint32 thread = 0;
    QRect outer, normal;
    bool zoomed = false;
    QRect sent, now; // bizim koyduğumuz yer; oraya konduktan sonra ölçülen yeri
};
int putBack(const QVector<Before>& all); // yalnızca bıraktığımız yerde duranları; kaç tanesi geri kondu

// ---- Windows'un açık/koyu görünümü
struct Theme { // 1 açık, 0 koyu, -1 o ayar yok
    int apps = -1, system = -1;
    bool operator==(const Theme& o) const { return apps == o.apps && system == o.system; }
    bool operator!=(const Theme& o) const { return !(*this == o); }
};
Theme theme();                 // hemen
bool setTheme(const Theme& t); // -1 olana dokunmaz; açık pencerelere haber verir

} // namespace DeskSys
