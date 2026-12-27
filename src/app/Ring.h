#pragma once

#include <QList>
#include <QString>
#include <QWidget>
#include <functional>

// Gardi'ye tıklayınca başının etrafında açılan düğmeler. Gardi hareket ederse onunla gider, ekranın
// kenarındaysa yayını içeri çevirir. İmleç uzaklaşınca, Esc'e basınca ya da bir süre sonra kapanır.
// Soru sorarken (stay > 0) imleci beklemez, stay saniye durur; başka yere yapılan bir tıklama cevap sayılmasın diye
// yeni açılmışken ve imleç düğmenin üstünde biraz durmadan basılamaz.
class Ring : public QWidget {
public:
    struct Item {
        QString icon;  // emoji ya da kısa yazı
        QString label; // düğmenin altında yazan tek kelime
        std::function<void()> run;
        bool more = false; // yeni bir halka açar: tıklayınca bu kapanmaz, yerini ona bırakır
    };

    Ring();

    void open(const QList<Item>& items, double stay = 0);
    void dismiss();
    bool isOpen() const { return m_open; }
    int serial() const { return m_serial; }     // her açılışta artar
    bool expired() const { return m_expired; }  // kimse kapatmadı, süresi doldu
    void follow(QPointF center, const QRect& screen, const QRectF& avoid = {}); // avoid: düğmeler bunun (balonun) üstüne gelmesin
    void tick(double dt);
    QPointF buttonCenter(int i) const; // pencere koordinatında; yerleşmiş hâli
    int count() const { return int(m_items.size()); }

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent*) override;

private:
    int buttonAt(QPointF p) const;

    QList<Item> m_items;
    bool m_open = false;
    int m_hover = -1;
    double m_k = 0;              // 0 kapalı .. 1 açık
    double m_tilt = 0;           // yayın ortası, derece: 0 yukarı, + sağa
    double m_age = 0, m_farT = 0;
    double m_stay = 0, m_shownT = 0, m_hoverT = 0;
    int m_serial = 0;
    bool m_expired = false;
};
