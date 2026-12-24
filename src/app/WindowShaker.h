#pragma once

#include <cstdint>

// Seni bekleyen terminal penceresini sallar. Pencere kısa süreliğine öne gelir ama etkinleşmez: klavye,
// yazdığın pencerede kalır. Ekranı kaplıyorsa önce biraz küçülür. Bitince yeri, boyutu ve sırası geri verilir.
class WindowShaker {
public:
    ~WindowShaker() { finish(); }

    // Görev çubuğundaki düğmeyi de yanıp söndürür. Pencere sallanamıyorsa (küçültülmüş, kapanmış, yönetici olarak
    // açılmış ya da o an fareyle bir şey sürüklüyorsun) false döner.
    // hold: pencere öne gelir ama go() denene kadar sallanmaz (Gardi tırmanıp tutunuyor).
    bool start(std::uintptr_t hwnd, bool hold = false);
    void go() { m_hold = false; }
    void tick(double dt);
    void finish(); // hemen bitirir, her şeyi eski yerine koyar
    bool running() const { return m_hwnd != 0; }

private:
    struct Rect {
        int x = 0, y = 0, w = 0, h = 0;
    };
    std::uintptr_t m_hwnd = 0;
    std::uintptr_t m_above = 0; // öne gelmeden önce hemen üstünde duran pencere
    bool m_raised = false, m_big = false, m_zoomed = false, m_hold = false;
    Rect m_orig, m_base;
    double m_t = 0, m_wait = 0, m_amp = 14;
};
