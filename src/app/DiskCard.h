#pragma once

#include "DiskScan.h"

#include <QWidget>
#include <functional>

// En çok yer kaplayanların listesi: satıra tıklayınca Explorer'da gösterilir. Hiçbir şey silmez. Çarpıya ya da Esc'e
// basınca, bir süre dokunulmayınca kapanır.
class DiskCard : public QWidget {
public:
    std::function<void(const QString& path)> onPick;

    DiskCard();
    void present(const DiskScan::Found& found, qint64 free, QPointF feet, double S, const QRect& screen);
    void tick(double dt);
    QRectF rowRect(int i) const;
    QRectF closeRect() const;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent*) override;

private:
    int spotAt(QPointF p) const; // satır, kClose ya da -1

    DiskScan::Found m_found;
    qint64 m_free = 0;
    QVector<bool> m_seen; // tıklananlar
    int m_hover = -1;
    double m_age = 0, m_leftT = 0;
};
