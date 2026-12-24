#pragma once

#include <QByteArray>
#include <QHash>
#include <QRect>
#include <QVector>
#include <memory>

// Masaüstündeki bütün simgelerin (kısayol, klasör, dosya, Geri Dönüşüm Kutusu) yerleri. Explorer'a ayrı bir iş
// parçacığından sorulur: o meşgulse ya da donduysa Gardi beklemez.
class DesktopIcons {
public:
    struct Icon {
        QRect at;           // simge resminin karesi, fiziksel ekran pikseli
        QVector<float> top; // resmin üst hattı: sütun sütun ilk dolu yer (0 tepe, 1 dip), boşsa -1; bilinmiyorsa boş
        bool operator==(const Icon& o) const { return at == o.at && top == o.top; }
        bool operator!=(const Icon& o) const { return !(*this == o); }
    };
    DesktopIcons();
    ~DesktopIcons();

    void watch(bool on); // kapalıyken hiç sormaz
    // Son çağrıdan beri değiştiyse true. Simgeler gizliyse boştur.
    bool changed(QVector<Icon>* out);

    using Shapes = QHash<QByteArray, QVector<float>>; // bilinen resimlerin üst hatları
    static QVector<Icon> read(Shapes* known); // bir kez, çağıran iş parçacığında

private:
    struct State;
    std::shared_ptr<State> m_state;
    int m_seen = 0;
};
