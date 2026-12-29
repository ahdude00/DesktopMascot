#include "DeskSys.h"

#include <windows.h>
#include <dwmapi.h>
#include <shellscalingapi.h>

#include <algorithm>
#include <iterator>
#include <vector>

namespace {

// Karşı pencere donmuşsa beklememek için hep ASYNC; hiçbir çağrı pencereyi etkinleştirmez.
constexpr UINT kQuiet = SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS | SWP_NOOWNERZORDER | SWP_NOZORDER;
constexpr UINT kPatience = 150; // ms, bir pencereye soru sorarken

HWND hwndOf(quintptr h) { return reinterpret_cast<HWND>(h); }
QRect rectOf(const RECT& r) { return {int(r.left), int(r.top), int(r.right - r.left), int(r.bottom - r.top)}; }
bool same(const QRect& a, const QRect& b, int by = 2)
{
    return std::abs(a.x() - b.x()) <= by && std::abs(a.y() - b.y()) <= by && std::abs(a.width() - b.width()) <= by && std::abs(a.height() - b.height()) <= by;
}

bool shown(HWND h)
{
    if (!IsWindowVisible(h) || IsIconic(h))
        return false;
    DWORD cloaked = 0; // başka sanal masaüstünde ya da askıda
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    return cloaked == 0;
}

// Görünen çerçeve; görünmez kenarlıklar DPI ile büyür ama birkaç pikseldir, saçma bir ölçü sayılmaz
QMargins shadowOf(HWND h, const RECT& outer)
{
    RECT f;
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &f, sizeof f)))
        return {};
    const auto fit = [](LONG v) { return v > 0 && v < 48 ? int(v) : 0; };
    return {fit(f.left - outer.left), fit(f.top - outer.top), fit(outer.right - f.right), fit(outer.bottom - f.bottom)};
}

// Yönetici olarak açılmış programın penceresini Windows bize oynattırmaz. Bütünlük düzeyi okunamıyorsa öyle sayılır.
std::optional<DWORD> integrity(HANDLE process)
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token))
        return std::nullopt;
    alignas(TOKEN_MANDATORY_LABEL) BYTE buf[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE];
    DWORD n = 0;
    std::optional<DWORD> out;
    if (GetTokenInformation(token, TokenIntegrityLevel, buf, sizeof buf, &n)) {
        const PSID sid = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(buf)->Label.Sid;
        out = *GetSidSubAuthority(sid, DWORD(*GetSidSubAuthorityCount(sid) - 1));
    }
    CloseHandle(token);
    return out;
}

bool allowed(DWORD pid)
{
    static const std::optional<DWORD> mine = integrity(GetCurrentProcess());
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p)
        return false;
    const std::optional<DWORD> its = integrity(p);
    CloseHandle(p);
    return mine && its && *its <= *mine;
}

struct Look {
    std::vector<HMONITOR> monitors;
    Layout::World world;
    std::vector<HWND> owners; // açık iletişim kutusu olan pencereler
    std::wstring only;
    bool limits = false;
};

bool plain(HWND h) // sıradan, boyu değişen bir uygulama penceresi mi
{
    const LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE), ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    return (style & WS_THICKFRAME) && (style & WS_MAXIMIZEBOX) && !(style & (WS_CHILD | WS_DISABLED)) && !(ex & WS_EX_TOPMOST) && !GetWindow(h, GW_OWNER);
}

// Pencerenin kendi söylediği sınırlar. Donmuş ya da meşgulse kısa süre beklenir, yanıtsız kalan dizilmez.
bool askLimits(HWND h, const Layout::Screen& s, Layout::Window* w)
{
    MINMAXINFO m{};
    m.ptMinTrackSize = {GetSystemMetrics(SM_CXMINTRACK), GetSystemMetrics(SM_CYMINTRACK)};
    m.ptMaxTrackSize = {GetSystemMetrics(SM_CXMAXTRACK), GetSystemMetrics(SM_CYMAXTRACK)};
    m.ptMaxSize = {s.whole.width(), s.whole.height()};
    DWORD_PTR result = 0;
    if (IsHungAppWindow(h) || !SendMessageTimeoutW(h, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&m), SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT, kPatience, &result))
        return false;
    // Ekranın ölçeğini bilmeyen eski programlar kendi pikselleriyle yanıtlar
    const UINT dpi = GetDpiForWindow(h);
    const double k = dpi > 0 ? std::max(1.0, s.scale * 96 / dpi) : 1;
    const QMargins& b = w->shadow;
    const auto frame = [&](const POINT& p) { return QSize(int(double(p.x) * k) - b.left() - b.right(), int(double(p.y) * k) - b.top() - b.bottom()); };
    w->least = frame(m.ptMinTrackSize).expandedTo({1, 1});
    w->most = frame(m.ptMaxTrackSize);
    return true;
}

BOOL CALLBACK collectOwner(HWND h, LPARAM param)
{
    if (const HWND o = GetWindow(h, GW_OWNER); o && IsWindowVisible(h) && !IsIconic(h) && !(GetWindowLongPtrW(h, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)))
        reinterpret_cast<Look*>(param)->owners.push_back(GetAncestor(o, GA_ROOT));
    return TRUE;
}

BOOL CALLBACK collectWindow(HWND h, LPARAM param)
{
    Look& l = *reinterpret_cast<Look*>(param);
    DWORD pid = 0;
    const DWORD thread = GetWindowThreadProcessId(h, &pid);
    RECT r;
    if (!shown(h) || pid == GetCurrentProcessId() || !GetWindowRect(h, &r) || IsRectEmpty(&r))
        return TRUE;
    const LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (ex & (WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE) || GetWindowTextLengthW(h) == 0) // başlıksızlar yardımcı penceredir
        return TRUE;
    wchar_t cls[64] = L"";
    GetClassNameW(h, cls, 64);
    for (const wchar_t* skip : {L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"Windows.UI.Core.CoreWindow"})
        if (wcscmp(cls, skip) == 0)
            return TRUE;
    if (!l.only.empty()) {
        wchar_t name[64] = L"";
        GetWindowTextW(h, name, 64);
        if (std::wstring(name).compare(0, l.only.size(), l.only) != 0)
            return TRUE;
    }

    Layout::Window w;
    w.id = reinterpret_cast<quintptr>(h);
    w.thread = thread;
    const auto at = std::find(l.monitors.begin(), l.monitors.end(), MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST));
    if (at == l.monitors.end())
        return TRUE;
    w.screen = int(at - l.monitors.begin());
    const Layout::Screen& s = l.world.screens[w.screen];
    w.zoomed = IsZoomed(h) != FALSE;
    const QRect outer = rectOf(r);
    w.shadow = shadowOf(h, r);
    w.frame = outer.marginsRemoved(w.shadow);
    if (w.zoomed) { // kenarları ekranın dışına taşar
        w.frame = w.frame.intersected(s.whole);
        WINDOWPLACEMENT p{};
        p.length = sizeof p;
        if (!GetWindowPlacement(h, &p))
            return TRUE;
        const RECT& n = p.rcNormalPosition; // görev çubuğunun payı düşülmüştür
        w.normal = rectOf(n).translated(s.work.topLeft() - s.whole.topLeft());
    }
    w.full = !w.zoomed && outer.contains(s.whole) && (GetWindowLongPtrW(h, GWL_STYLE) & WS_CAPTION) != WS_CAPTION;
    w.movable = !w.full && plain(h) && allowed(pid) && std::find(l.owners.begin(), l.owners.end(), h) == l.owners.end();
    if (l.limits && w.movable)
        w.movable = askLimits(h, s, &w);
    l.world.windows.append(w);
    return TRUE;
}

BOOL CALLBACK collectMonitor(HMONITOR m, HDC, LPRECT, LPARAM param)
{
    Look& l = *reinterpret_cast<Look*>(param);
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    UINT dx = 96, dy = 96;
    if (!GetMonitorInfoW(m, &mi))
        return TRUE;
    GetDpiForMonitor(m, MDT_EFFECTIVE_DPI, &dx, &dy);
    l.monitors.push_back(m);
    l.world.screens.append({rectOf(mi.rcMonitor), rectOf(mi.rcWork), std::max(1.0, dx / 96.0)});
    return TRUE;
}

// Hep üstte duranın arkasına konan pencere de hep üstte olurdu: onlar sıraya hiç girmez
QVector<quintptr> stack()
{
    QVector<quintptr> all;
    EnumWindows([](HWND h, LPARAM p) -> BOOL {
        if (IsWindowVisible(h) && !IsIconic(h) && !(GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST))
            reinterpret_cast<QVector<quintptr>*>(p)->append(reinterpret_cast<quintptr>(h));
        return TRUE;
    }, reinterpret_cast<LPARAM>(&all));
    return all;
}

// Pencere, açık iletişim kutularıyla birlikte; en altta kendisi
QVector<quintptr> groupOf(quintptr id, const QVector<quintptr>& order)
{
    QVector<quintptr> out;
    for (quintptr h : order)
        if (h != id && GetAncestor(hwndOf(h), GA_ROOTOWNER) == hwndOf(id))
            out.append(h);
    out.append(id);
    return out;
}

constexpr UINT kReorder = SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS | SWP_NOOWNERZORDER | SWP_NOMOVE | SWP_NOSIZE;

void placeAfter(quintptr after, const QVector<quintptr>& group)
{
    for (quintptr h : group) {
        SetWindowPos(hwndOf(h), hwndOf(after), 0, 0, 0, 0, kReorder);
        after = h;
    }
}

// Az önce istenen, daha yerine gelmemiş bir büyütme ya da indirme pencereyi öne getirecek: hemen arkasından, aynı
// kuyrukta yerine yollanır ki önde hiç görünmesin
void placeRaised(quintptr id, const QVector<quintptr>& above)
{
    const QVector<quintptr> now = stack(), group = groupOf(id, now);
    if (const quintptr after = Layout::behind(group + now, above, group))
        placeAfter(after, group);
}

struct Raised {
    quintptr id;
    QVector<quintptr> above; // önceden üstünde duranlar
};

// Ekranı kaplamak pencereyi öne getirir ve etkinleştirir: sırası ve öndeki pencere eski hâline döner. İstekler bekletmeden
// yollandığı için sonuç birkaç kez yoklanır. Bu arada başka bir pencereye geçtiysen ona karışılmaz.
void settle(const QVector<Raised>& raised, HWND front)
{
    for (int tries = 0; tries < 12; ++tries) {
        Sleep(60);
        const HWND now = GetForegroundWindow();
        const bool stolen = now != front && (!now || std::any_of(raised.begin(), raised.end(), [now](const Raised& r) { return hwndOf(r.id) == now; }));
        bool right = !front || !IsWindow(front) || !stolen;
        if (!right)
            SetForegroundWindow(front);
        for (const Raised& r : raised) // üstteki önce: alttaki onun arkasına geçebilsin
            right = DeskSys::tuck(r.id, r.above) && IsZoomed(hwndOf(r.id)) && right;
        if (right)
            return;
    }
}

} // namespace

namespace DeskSys {

Layout::World look(bool limits, const QString& only)
{
    Look l;
    l.limits = limits;
    l.only = only.toStdWString();
    EnumDisplayMonitors(nullptr, nullptr, collectMonitor, reinterpret_cast<LPARAM>(&l));
    EnumWindows(collectOwner, reinterpret_cast<LPARAM>(&l));
    EnumWindows(collectWindow, reinterpret_cast<LPARAM>(&l));
    return l.world;
}

QVector<Layout::Screen> screens()
{
    Look l;
    EnumDisplayMonitors(nullptr, nullptr, collectMonitor, reinterpret_cast<LPARAM>(&l));
    return l.world.screens;
}

std::optional<Spot> spot(quintptr id, quint32 thread)
{
    const HWND h = hwndOf(id);
    RECT r;
    if (!IsWindow(h) || GetWindowThreadProcessId(h, nullptr) != thread || !shown(h) || !GetWindowRect(h, &r))
        return std::nullopt;
    return Spot{rectOf(r), shadowOf(h, r), IsZoomed(h) != FALSE};
}

bool held(quintptr id)
{
    POINT p;
    return ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000) && GetCursorPos(&p) && GetAncestor(WindowFromPoint(p), GA_ROOT) == hwndOf(id);
}

void move(quintptr id, const QRect& r, bool resize)
{
    SetWindowPos(hwndOf(id), nullptr, r.x(), r.y(), r.width(), r.height(), kQuiet | (resize ? 0 : SWP_NOSIZE));
}

QVector<quintptr> order() { return stack(); }

void unzoom(quintptr id, const QRect& r, const QVector<quintptr>& above)
{
    ShowWindowAsync(hwndOf(id), SW_SHOWNOACTIVATE); // SW_RESTORE etkinleştirirdi
    move(id, r, true);
    placeRaised(id, above);
}

bool tuck(quintptr id, const QVector<quintptr>& above)
{
    const QVector<quintptr> now = stack(), group = groupOf(id, now);
    const quintptr after = Layout::behind(now, above, group);
    if (after)
        placeAfter(after, group);
    return after == 0;
}

int putBack(const QVector<Before>& all)
{
    // Sıra, dizmeden öncekidir (inenler hemen arkaya dönmüştü) ama arada senin öne getirdiklerin de yerinde kalır
    const QVector<quintptr> order = stack();
    const HWND front = GetForegroundWindow();
    QVector<Raised> raised;
    int n = 0;
    for (const Before& b : all) {
        const HWND h = hwndOf(b.id);
        const std::optional<Spot> s = spot(b.id, b.thread);
        if (!s || s->zoomed || held(b.id) || !(same(s->outer, b.now) || same(s->outer, b.sent))) // elle oynattığın yerinde kalır
            continue;
        if (b.zoomed) {
            // Küçülünce döneceği yer de eskisi olur; başka ekranda kalmışsa olmaz, orada büyürdü
            const RECT n0{b.normal.left(), b.normal.top(), b.normal.x() + b.normal.width(), b.normal.y() + b.normal.height()};
            if (!b.normal.isEmpty() && MonitorFromRect(&n0, MONITOR_DEFAULTTONEAREST) == MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST))
                move(b.id, b.normal, true);
            ShowWindowAsync(h, SW_SHOWMAXIMIZED);
            Raised r{b.id, Layout::aboveOf(order, b.id) + b.owed};
            placeRaised(b.id, r.above);
            raised.append(r);
        } else if (!SetWindowPos(h, nullptr, b.outer.x(), b.outer.y(), b.outer.width(), b.outer.height(), kQuiet)) {
            continue;
        }
        ++n;
    }
    std::sort(raised.begin(), raised.end(), [&order](const Raised& a, const Raised& b) { return order.indexOf(a.id) < order.indexOf(b.id); });
    if (!raised.isEmpty())
        settle(raised, front);
    return n;
}

namespace {
const wchar_t* const kPersonalize = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
const wchar_t* const kApps = L"AppsUseLightTheme";
const wchar_t* const kSystem = L"SystemUsesLightTheme";

int readLight(const wchar_t* name)
{
    DWORD v = 0, n = sizeof v;
    return RegGetValueW(HKEY_CURRENT_USER, kPersonalize, name, RRF_RT_REG_DWORD, nullptr, &v, &n) == ERROR_SUCCESS ? int(v != 0) : -1;
}
bool writeLight(const wchar_t* name, int light)
{
    const DWORD v = light ? 1 : 0;
    return light < 0 || RegSetKeyValueW(HKEY_CURRENT_USER, kPersonalize, name, REG_DWORD, &v, sizeof v) == ERROR_SUCCESS;
}
} // namespace

Theme theme() { return {readLight(kApps), readLight(kSystem)}; }

bool setTheme(const Theme& t)
{
    const bool system = writeLight(kSystem, t.system), apps = writeLight(kApps, t.apps);
    // Yazı işaretçisi taşıyan ileti beklemeden yayınlanamaz (SendNotifyMessage reddeder): pencere başına en çok 100 ms
    DWORD_PTR result = 0;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"ImmersiveColorSet"), SMTO_ABORTIFHUNG, 100, &result);
    return system && apps;
}

} // namespace DeskSys
