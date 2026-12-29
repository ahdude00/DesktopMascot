#pragma once

#include "Child.h"
#include "Reach.h"
#include "Station.h"

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

// Fareyi ve klavyeyi öbür bilgisayara geçiren yardımcı programın (GardiKumanda.exe) Gardi'deki ucu: onun söylediklerini
// bağlantıya, öbür bilgisayarın cevabını ona taşır. Fare ana döngüyü beklemesin diye hepsi arka planda olur.
class Helm {
public:
    using Key = gardi::Key;
    struct Events { // arka plandaki iş parçacıklarından
        std::function<void(const std::optional<Key>&)> moved; // fare şimdi orada; boş: burada
        std::function<void()> gone;                           // yardımcı kendiliğinden kapandı; stop() beklenir
    };

    ~Helm() { stop(); }
    bool start(const gardi::fs::path& exe, std::shared_ptr<gardi::Station> station, Events events);
    void stop();
    bool running() const { return m_child.running(); }
    // all: bağlı bilgisayarların ekranları, bununkinin çevresinde. shared: bununla aynı monitörde duran, kısayolla geçilir
    void setPlaces(const std::vector<std::pair<Key, gardi::Box>>& all, const std::optional<Key>& shared);
    void recall(); // fare oradaysa hemen geri
    void heard(const Key& from, const std::string& line);                          // Station'ın iş parçacığından

private:
    void said(const std::string& line);

    std::mutex m_lock;
    std::shared_ptr<gardi::Station> m_station;
    std::vector<Key> m_known; // numaraları: listeden çıkanınki başkasına verilmez
    std::vector<Key> m_open;  // şu an geçilebilenler
    std::optional<Key> m_next, m_at;
    Events m_events;
    gardi::Child m_child;
};
