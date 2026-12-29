#pragma once

#include "Screen.h"

#include <QImage>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <memory>

// Öbür bilgisayarın ekranını gösteren pencere. Görünmezken (küçültülmüş, kapalı) karşısı hiçbir şey yollamaz.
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
    std::function<void()> onClosed; // pencere kapatıldı; içinden yıkılmamalı

    QRectF pictureRect() const; // penceredeki yeri
    QString trouble() const;    // görüntünün yerine yazılacak; her şey yolundaysa boş

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void changeEvent(QEvent*) override;
    void closeEvent(QCloseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;

private:
    struct Latest; // arka plandan gelenin en yenisi: pencere yetişemezse aradakiler atlanır
    void refresh();
    void ask(); // karşısı penceredeki yere göre yollasın
    void count();
    void toggleFull();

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
    QTimer m_settle, m_second;
    bool m_linked = true;
    int m_delay = 0;
};
