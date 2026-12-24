#pragma once

#include <QFont>
#include <QWidget>

// Gardi'nin konuşma balonu: fareye geçirgen, ayrı bir üst pencere.
class Bubble : public QWidget {
public:
    Bubble();

    void say(const QString& text);
    void hideBubble();
    void follow(QPointF feet, double S, const QRect& screen, bool left = false); // left: sığarsa solunda dursun
    void tick(double dt);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QString m_text;
    QFont m_font;
    QRectF m_textRect;
    double m_pop = 1;
    bool m_flip = false;
};
