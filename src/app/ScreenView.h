#pragma once

#include "Screen.h"

#include <QImage>
#include <QTimer>
#include <QWidget>

#include <array>
#include <functional>
#include <memory>
#include <set>

// Öbür bilgisayarın ekranını gösteren pencere. Görünmezken (küçültülmüş, kapalı) karşısı hiçbir şey yollamaz.
//
// İçinden orası kullanılır da: pencere öndeyken üstündeki fare ve bütün tuşlar oraya gider. Ctrl+Alt+Esc bırakır, görüntüye
// tıklamak yeniden başlatır. Windows'un kendi tuşları (Windows tuşu, Alt+Sekme) burada kalır: çıkış yolu her zaman açık.
class ScreenView final : public QWidget {
public:
    // Station'ın iş parçacığından gelenlerin girdiği kapı; pencere yıkılınca kapanır, geç gelen düşer
    class Door {
    public:
        void heard(const gardi::Key& from, const gardi::Bytes& message);

    private:
        friend class ScreenView;
        std::mutex m_lock;
        gardi::ScreenViewer* m_viewer = nullptr;
    };

    ScreenView(const gardi::Key& host, const QString& name, gardi::ScreenWire wire);
    ~ScreenView() override;

    const gardi::Key& host() const { return m_host; }
    std::shared_ptr<Door> door() const { return m_door; }
    void setLinked(bool on);
    void setUsable(bool on); // oradaki Karşılayıcı pencereden kullanılmayı biliyor
    void setElsewhere(bool on); // fare ekranın kenarından bir bilgisayara geçti: buradan bir şey gitmez
    bool inUse() const { return m_using; }
    std::function<void()> onClosed; // pencere kapatıldı; içinden yıkılmamalı
    std::function<void(const std::string&)> say; // fare ve klavye satırı (Reach.h)
    std::function<void(bool)> onUse;             // kullanmaya başladı, bıraktı

    bool key(int vk, int scan, bool extended, bool down); // true: öbür bilgisayara gitti, burada bir şey yapmamalı

    QRectF pictureRect() const; // penceredeki yeri
    QString trouble() const;    // görüntünün yerine yazılacak; her şey yolundaysa boş
    QRectF barRect() const;     // üstteki çubuk; tam ekranda gizliyken boş
    QRectF useRect() const;     // çubuktaki anahtar
    QRectF fullRect() const;    // çubuktaki tam ekran düğmesi
    QString hint() const;       // çubuğun sağındaki söz

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void changeEvent(QEvent*) override;
    void closeEvent(QCloseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void leaveEvent(QEvent*) override;
    bool focusNextPrevChild(bool) override { return false; } // Sekme de bir tuş
    bool nativeEvent(const QByteArray& type, void* message, qintptr* result) override;

private:
    struct Latest; // arka plandan gelenin en yenisi: pencere yetişemezse aradakiler atlanır
    void refresh();
    void ask(); // karşısı penceredeki yere göre yollasın
    void count();
    void toggleFull();
    void steer();              // şu an kullanılıyor mu? değiştiyse söyler
    void point(QPointF at);    // imleci oraya götürür
    void flush();
    void cursor(QPointF at);
    bool onPicture(QPointF at) const;
    void paintBar(QPainter& p);

    const gardi::Key m_host;
    const QString m_name;
    const std::shared_ptr<Door> m_door = std::make_shared<Door>();
    const std::shared_ptr<Latest> m_latest;
    std::unique_ptr<gardi::ScreenViewer> m_viewer;
    std::shared_ptr<const gardi::Picture> m_picture;
    std::optional<gardi::ScreenState> m_state;
    gardi::Size m_screen;
    gardi::Pointer m_pointer;
    QImage m_look;
    QPoint m_hot;
    QTimer m_settle, m_second, m_edge, m_pace;
    bool m_linked = true;
    int m_delay = 0;

    bool m_usable = false, m_elsewhere = false, m_using = false;
    bool m_want = true;      // anahtar; saklanır
    bool m_released = false; // Ctrl+Alt+Esc ile bırakıldı, tıklanınca sürer
    bool m_bar = false;      // tam ekranda çubuk açıldı
    std::set<int> m_buttons; // orada basılı olanlar
    std::set<std::array<int, 3>> m_keys; // vk, tarama, ek
    std::optional<QPoint> m_spot, m_told; // öbür ekranın noktasıyla: sıradaki, son söylenen
    QPointF m_mouse{-1, -1};
};
