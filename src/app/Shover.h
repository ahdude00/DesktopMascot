#pragma once

#include "DeskSys.h"
#include "Layout.h"

#include <QVector>

// Pencereleri yerlerine kaydırır. Oyun iterken yolu oyun sürer (drive); oyun yoksa, susarsa ya da yarıda kesilirse kalan
// yolu kendisi tamamlar: pencereler hiçbir zaman yarı yolda kalmaz. Tuttuğun pencereyi bırakır, bir daha dokunmaz.
class Shover {
public:
    struct Item {
        Layout::Path path;           // görünen çerçeveyle
        DeskSys::Before before;
        QMargins shadow;
        double heave = 0, shove = 0; // 0..1
        bool down = false;           // ekranı kaplamıyor
        bool lost = false;           // kapandı, küçülttün ya da elinle tuttun
        QRect sent;                  // en son istenen yer
        double since = 0;            // istekten beri, saniye
        double selfT = 0;
        int rank = 0;                // dizmeden önceki sırası, 0 en üstte
        QVector<quintptr> above;     // sırası düzelene dek: üstünde olması gerekenler
        bool front = false;          // inerken öndeki pencereydi
    };

    // room: itenin sığacağı yer, fiziksel piksel. unreal: denemede çizilen sahte pencereler, Windows'a dokunulmaz
    Shover(const Layout::World& w, const QVector<Layout::Place>& places, int room, bool unreal = false);

    const QVector<Item>& items() const { return m_items; } // itilecek sırada: önce alttakiler
    bool unreal() const { return m_unreal; }
    QRect frame(int i) const { return m_items[i].path.at(m_items[i].heave, m_items[i].shove); }

    void drive(int i, double heave, double shove); // geri gitmez
    void release() { m_alone = true; }             // kalan yolu kendin tamamla, yumuşakça
    void finish();                                 // hemen yerlerine
    void tick(double dt);
    bool moving() const;                           // yolun sonuna varmayan ya da isteği daha yerine gelmeyen var
    QVector<DeskSys::Before> undo() const;         // geri koymak için; bırakılan pencereler yok

private:
    void send(Item& it, bool last);
    QVector<quintptr> aboveNow(const Item& it) const;
    void tuck(Item& it);

    QVector<Item> m_items;
    bool m_unreal, m_alone = false;
    double m_tuckT = 0;
    double m_quiet = 0, m_after = 0; // oyundan haber alınmayan süre; hepsi vardıktan sonra geçen
};
