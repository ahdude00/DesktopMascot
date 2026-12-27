#pragma once

#include "Sorting.h"

#include <QWidget>
#include <functional>

// Klasör düzenlemenin planı: dört yoldan biri seçilir, hangi dosyanın nereye gideceği görülür, "Düzenle" denince yapılır.
// Kendiliğinden kapanmaz; "Vazgeç" ya da çarpı kapatır. Başlığından tutulup kenara çekilebilir.
class PlanCard : public QWidget {
public:
    std::function<void(Sorting::Way)> onGo;
    std::function<void()> onCancel;

    PlanCard();
    void present(const Sorting::Survey& s, QPointF feet, double S, const QRect& screen);
    void close();             // cevapsız
    bool isOpen() const { return m_open; }
    void setHeld(bool on);    // tam ekranda ve izin kartı açıkken görünmez, sonra kaldığı yerden döner
    void tick(double dt);
    Sorting::Way way() const { return m_way; }
    double untouched() const { return m_leftT; } // imleç üstünden ayrılalı geçen saniye

    QRectF tabRect(int i) const;
    QRectF goRect() const;
    QRectF cancelRect() const;
    QRectF closeRect() const;
    QRectF rowRect(int i) const; // i. klasör, pencere koordinatında; kaydırılınca listenin dışına taşabilir

    static QString tabText(Sorting::Way w);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void leaveEvent(QEvent*) override;

private:
    enum Spot { Nothing = -1, Go = 1000, Cancel, Close, Tab }; // Tab + i; 0'dan başlayanlar klasörler
    int spotAt(QPointF p) const;
    const Sorting::Proposal& now() const { return m_survey.ways[int(m_way)]; }
    void choose(Sorting::Way w);
    void layOut();           // satırların yerleri
    QRectF listRect() const;
    QRectF gripRect() const; // kaydırma çubuğu; gerekmiyorsa boş
    double maxScroll() const;
    void scrollTo(double y);
    QString headline() const;
    QString hint() const;
    void paintList(QPainter& p) const;

    Sorting::Survey m_survey;
    Sorting::Way m_way = Sorting::Way::Kind;
    QVector<bool> m_unfolded;
    QVector<double> m_top;   // satırların listedeki yeri; sonuncusu toplam boy
    double m_scroll = 0, m_age = 0, m_leftT = 0;
    int m_hover = Nothing;
    bool m_open = false, m_held = false;
    enum class Drag { None, Card, Grip } m_drag = Drag::None;
    QPointF m_dragOff;
};
