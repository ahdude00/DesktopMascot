#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <system_error>
#include <thread>
#include <utility>

// Yavaş olabilen tek bir işi ayrı bir iş parçacığında yapar; sonucu ana döngüde take() ile alınır.
// İş yalnızca kendine verilen kopyalara dokunmalı (this, Qt pencereleri, Robot yakalanmaz). Program kapanırken ya da
// Job yıkılınca beklenmez, sonucu atılır. İş istisna atarsa sonuç T{} olur.
template <typename T>
class Job {
public:
    bool start(std::function<T()> work) // öncekinin sonucu alınmadıysa false
    {
        if (m_box)
            return false;
        const auto box = std::make_shared<Box>();
        try {
            std::thread([box, work = std::move(work)] {
                T out{};
                try {
                    out = work();
                } catch (...) {
                    out = T{};
                }
                const std::lock_guard<std::mutex> hold(box->lock);
                box->out = std::move(out);
            }).detach();
        } catch (const std::system_error&) {
            return false;
        }
        m_box = box;
        return true;
    }
    bool running() const { return bool(m_box); } // sonucu alınana kadar
    std::optional<T> take()                      // bitince bir kez dolu döner
    {
        if (!m_box)
            return std::nullopt;
        std::optional<T> out;
        {
            const std::lock_guard<std::mutex> hold(m_box->lock);
            out = std::move(m_box->out);
        }
        if (out)
            m_box.reset();
        return out;
    }
    void forget() { m_box.reset(); } // iş yine biter ama sonucu artık istenmiyor

private:
    struct Box {
        std::mutex lock;
        std::optional<T> out;
    };
    std::shared_ptr<Box> m_box;
};
