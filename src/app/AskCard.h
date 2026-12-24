#pragma once

#include <QJsonObject>
#include <QString>
#include <QTextDocument>
#include <QWidget>
#include <functional>

// Claude'un izin isteğinin insana gösterilecek hâli.
struct AskDetail {
    QString title;        // "Komut çalıştırmak istiyor"
    QString body;         // komutun ya da dosyanın kendisi
    QString note;         // Claude'un kendi açıklaması; karar buna göre verilmesin diye ayrı ve silik
    bool readAll = true;  // sonuna kadar görülmeden izin verilemez
    bool tooLong = false; // karta sığmaz, terminalde sorulsun
};
AskDetail describeAsk(const QString& tool, const QJsonObject& input);

// Gardi'nin yanında açılan izin kartı: ne istendiğini eksiksiz gösterir, altında üç düğme.
class AskCard : public QWidget {
public:
    enum class Choice { Allow, Deny, Terminal };

    AskCard();

    std::function<void(Choice)> onChoice;

    void present(const QString& project, const AskDetail& d, int waiting); // waiting: arkada bekleyen istek sayısı
    void setWaiting(int n);
    void place(QPointF feet, double S, const QRect& screen, bool left, bool steady);
    void tick(double dt);
    bool canAllow() const { return m_armT <= 0 && (!m_detail.readAll || m_seenEnd); }
    QRectF buttonRect(int i) const;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent*) override;
    void wheelEvent(QWheelEvent* e) override;

private:
    QRectF bodyRect() const;
    double maxScroll() const;
    void scrollBy(double dy);

    AskDetail m_detail;
    QString m_project;
    QTextDocument m_doc;
    int m_waiting = 0, m_hover = -1;
    double m_bodyH = 0, m_scroll = 0;
    bool m_seenEnd = false, m_placed = false;
    double m_armT = 0; // kart yeni belirdi ya da yer değiştirdi: bu süre dolmadan tıklama sayılmaz
};
