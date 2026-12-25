#pragma once

#include <QRect>
#include <QString>
#include <QVector>
#include <QWidget>
#include <functional>

// "Süslerin yerini ayarla": ağacı, evi ve tabelayı fareyle yana kaydırmak için geçici bir katman. Süslerin kendi
// pencereleri tıklamayı geçirdiğinden fareyi bu katman yakalar; kapanınca her şey eskisi gibi tıklanmaz olur.
class Arrange : public QWidget {
public:
    struct Thing {
        QString name;
        double x, half, height; // ekrandaki ortası, yarı genişliği ve yüksekliği, piksel
    };
    std::function<QVector<Thing>()> things;
    std::function<void(int, double)> move; // sürüklenen, yeni ortası
    std::function<void()> reset, done;

    Arrange();
    void open(const QRect& area); // ekranın kullanılabilir alanı
    void finish();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;

private:
    QRectF frame(const Thing& t) const; // pencere koordinatında
    int at(QPointF p) const;
    QRectF okButton() const;
    QRectF resetButton() const;

    QRect m_area;
    int m_held = -1, m_hover = -1;
    double m_grab = 0;
};
