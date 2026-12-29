#pragma once

#include <QStringList>
#include <QWidget>
#include <functional>
#include <optional>

// Öbür bilgisayarla eşleşme: kabloda bulunanlar, kodun yazılması, sonucu. Birden çok bilgisayar varken ya da klasör
// bırakılınca "nereye" sorusunu da sorar; öbür bilgisayarın ekranının nerede durduğu da burada sürüklenerek gösterilir. Çarpıya ya da Esc'e basınca kapanır.
class LinkCard : public QWidget {
public:
    std::function<void(int)> onPick;             // aramada i. bilgisayar; ardından showCode() beklenir
    std::function<void(const QString&)> onCode;  // altı hane yazıldı
    std::function<void()> onWide;                // "Bütün ağlarda ara"
    std::function<void()> onGreeter;             // "Karşılayıcı'yı göster"
    std::function<void(int)> onWhere;            // i. bilgisayar; -1: klasörü düzenle
    std::function<void()> onClose;               // cevapsız kapandı
    std::function<void(const QRect&)> onPlaced;  // ekran sürüklenip bırakıldı, yeni yeri
    std::function<void()> onPlaceDone;           // ekran yeri sayfası kapandı

    struct Row {
        QString title, hint;
    };
    enum class Page { Search, Code, Busy, Done, Where, Place };

    LinkCard();
    void place(QPointF feet, double S, const QRect& screen); // bundan sonra açılan kart buraya gelir
    void showSearch();
    void setFound(const QList<Row>& rows);  // yalnızca aramada etkilidir
    void setWide(bool on);                   // bütün ağlara soruluyor
    void showCode(const QString& name, const QString& trouble = {});
    void showBusy(const QString& text);
    void showDone(const QString& text);     // birkaç saniye sonra kendisi kapanır
    void showWhere(const QString& what, const QList<Row>& rows, bool canSort);
    void showPlace(const QString& name, const QList<QRect>& mine, const QRect& other); // hepsi bu bilgisayarın pikseliyle
    void close();                            // onClose çağrılmaz
    void setHeld(bool on);                   // tam ekranda görünmez, sonra geri gelir

    bool isOpen() const { return m_open; }
    Page page() const { return m_page; }
    void tick(double dt);

    QRectF rowRect(int i) const;
    QRectF closeRect() const;
    QRectF leftRect() const;  // alttaki düğmeler
    QRectF rightRect() const;
    QRectF boxRect(int i) const; // kodun i. hanesi
    QRectF onMap(const QRectF& r) const; // ekran yeri sayfasında o dikdörtgenin çizildiği yer

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void keyPressEvent(QKeyEvent* e) override;

private:
    enum Spot { Nothing = -1, Close = 100, Left, Right };
    int spotAt(QPointF p) const;
    void open(Page page, int height);
    void dismiss(); // kullanıcı kapattı
    void type(const QString& text);
    QRect snapped(const QRectF& r) const;
    void paintPlace(QPainter& p) const;
    QString leftText() const;
    QString rightText() const;

    Page m_page = Page::Search;
    QString m_title, m_text, m_trouble, m_code;
    QList<Row> m_rows;
    bool m_canSort = false, m_wide = false;
    bool m_open = false, m_held = false, m_drag = false;
    int m_hover = Nothing;
    double m_age = 0;
    QList<QRect> m_mine;
    QRect m_other;
    std::optional<QRectF> m_carried; // sürüklenirken
    QPointF m_grab;
    QPointF m_dragOff, m_feet;
    double m_S = 1;
    QRect m_screen;
};
