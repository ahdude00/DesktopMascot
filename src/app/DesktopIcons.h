#pragma once

#include <QRect>
#include <QVector>
#include <memory>

// Masaüstündeki bütün simgelerin (kısayol, klasör, dosya, Geri Dönüşüm Kutusu) yerleri. Explorer'a ayrı bir iş
// parçacığından sorulur: o meşgulse ya da donduysa Gardi beklemez.
class DesktopIcons {
public:
    DesktopIcons();
    ~DesktopIcons();

    void watch(bool on); // kapalıyken hiç sormaz
    // Son çağrıdan beri değiştiyse true; out: simge resimlerinin kareleri, fiziksel ekran pikseli.
    // Simgeler gizliyse boştur.
    bool changed(QVector<QRect>* out);

    static QVector<QRect> read(); // bir kez, çağıran iş parçacığında (test için)

private:
    struct State;
    std::shared_ptr<State> m_state;
    int m_seen = 0;
};
