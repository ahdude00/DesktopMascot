#include "WindowShaker.h"

#include <windows.h>

#include <algorithm>
#include <cmath>

namespace {

constexpr double kLead = .22;  // küçüldükten sonra sallanmadan önceki an
constexpr double kShake = 1.3, kRest = .15;
constexpr double kMaxHold = 3; // Gardi yetişemezse kendiliğinden sallanır
constexpr double kShrink = .92;
// Karşı pencere donmuşsa beklememek için hep ASYNC; hiçbir çağrı pencereyi etkinleştirmez.
constexpr UINT kQuiet = SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS | SWP_NOOWNERZORDER;

HWND hwndOf(std::uintptr_t h) { return reinterpret_cast<HWND>(h); }

bool topmost(HWND h) { return (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; }

bool mouseDown()
{
    return ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000) != 0;
}

// O an bu pencereyi mi tutuyorsun? Başka yere tıklaman sallanmayı bozmaz.
bool grabbedByUser(HWND h)
{
    POINT p;
    return mouseDown() && GetCursorPos(&p) && GetAncestor(WindowFromPoint(p), GA_ROOT) == h;
}

} // namespace

bool WindowShaker::start(std::uintptr_t hwnd, bool hold)
{
    HWND h = hwndOf(hwnd);
    if (running() || !h || !IsWindow(h) || !IsWindowVisible(h))
        return false;
    const bool front = GetForegroundWindow() == h;
    if (!front) {
        FLASHWINFO fi{sizeof(FLASHWINFO), h, FLASHW_TRAY, 6, 0};
        FlashWindowEx(&fi);
    }
    RECT r;
    if (IsIconic(h) || mouseDown() || !GetWindowRect(h, &r))
        return false;
    m_orig = m_base = {int(r.left), int(r.top), int(r.right - r.left), int(r.bottom - r.top)};

    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi);
    m_zoomed = IsZoomed(h) != FALSE;
    m_big = m_zoomed
         || (r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top && r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom);
    if (m_big) {
        // Büyütülmüş hâlinden çıkarmadan küçültür: "geri yükle" komutları pencereyi etkinleştirirdi.
        const RECT& a = mi.rcWork;
        m_base.w = int((a.right - a.left) * kShrink);
        m_base.h = int((a.bottom - a.top) * kShrink);
        m_base.x = a.left + ((a.right - a.left) - m_base.w) / 2;
        m_base.y = a.top + ((a.bottom - a.top) - m_base.h) / 2;
    }
    if (!SetWindowPos(h, nullptr, m_base.x, m_base.y, m_base.w, m_base.h, kQuiet | SWP_NOZORDER))
        return false; // ör. yönetici olarak açılmış pencere
    m_raised = false;
    if (!front && !topmost(h)) {
        m_above = reinterpret_cast<std::uintptr_t>(GetWindow(h, GW_HWNDPREV));
        m_raised = SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, kQuiet | SWP_NOMOVE | SWP_NOSIZE) != FALSE;
    }
    const UINT dpi = GetDpiForWindow(h);
    m_amp = 14.0 * (dpi ? dpi : 96) / 96;
    m_t = m_wait = 0;
    m_hold = hold;
    m_hwnd = hwnd;
    return true;
}

void WindowShaker::tick(double dt)
{
    if (!running())
        return;
    HWND h = hwndOf(m_hwnd);
    if (m_hold && (m_wait += dt) < kMaxHold) {
        if (!IsWindow(h) || grabbedByUser(h) || IsIconic(h) || (IsZoomed(h) != FALSE) != m_zoomed)
            finish();
        return;
    }
    m_t += dt;
    const double t = m_t - (m_big ? kLead : 0);
    if (!IsWindow(h) || grabbedByUser(h) || IsIconic(h) || (IsZoomed(h) != FALSE) != m_zoomed || t >= kShake + (m_big ? kRest : 0)) {
        finish(); // bitti ya da pencereye sen dokundun
        return;
    }
    const double u = t / kShake;
    const double fade = u <= 0 || u >= 1 ? 0 : std::min(1.0, u * 6) * (1 - u * u); // asılarak hızlanır
    const int dx = int(std::lround(std::sin(t * 2 * 3.14159265358979 * 7) * m_amp * fade));
    SetWindowPos(h, nullptr, m_base.x + dx, m_base.y, 0, 0, kQuiet | SWP_NOZORDER | SWP_NOSIZE);
}

void WindowShaker::finish()
{
    if (!running())
        return;
    HWND h = hwndOf(m_hwnd);
    m_hwnd = 0;
    if (!IsWindow(h))
        return;
    // Bu arada sen küçülttüysen ya da büyütme durumunu değiştirdiysen yerine karışmaz.
    if (!IsIconic(h) && (IsZoomed(h) != FALSE) == m_zoomed)
        SetWindowPos(h, nullptr, m_orig.x, m_orig.y, m_orig.w, m_orig.h, kQuiet | SWP_NOZORDER);
    if (!m_raised)
        return;
    m_raised = false;
    // Sen bu arada ona geçtiysen önde kalır; geçmediysen eski sırasına, öndeki pencerenin arkasına döner.
    HWND after = HWND_NOTOPMOST;
    if (HWND front = GetForegroundWindow(); front != h) {
        HWND above = hwndOf(m_above);
        if (above && IsWindow(above) && !topmost(above))
            after = above;
        else if (front && !topmost(front))
            after = front;
    }
    SetWindowPos(h, after, 0, 0, 0, 0, kQuiet | SWP_NOMOVE | SWP_NOSIZE);
}
