#include "DesktopIcons.h"

#include <windows.h>
// WIN32_LEAN_AND_MEAN bunu getirmez; kabuk başlıkları ondan sonra gelmeli
#include <ole2.h>

#include <exdisp.h>
#include <servprov.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace {

// Küçük bir COM işaretçisi
template <typename T>
struct Com {
    T* p = nullptr;
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com()
    {
        if (p)
            p->Release();
    }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

// Masaüstünü gösteren Explorer görünümü (IShellWindows üzerinden, belgelenmiş yol)
bool desktopView(Com<IFolderView2>& view, HWND* list)
{
    Com<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&windows.p))))
        return false;
    VARIANT where{}, empty{};
    where.vt = VT_I4;
    where.lVal = CSIDL_DESKTOP;
    long handle = 0;
    Com<IDispatch> found;
    if (windows->FindWindowSW(&where, &empty, SWC_DESKTOP, &handle, SWFO_NEEDDISPATCH, &found.p) != S_OK || !found)
        return false;
    Com<IServiceProvider> provider;
    Com<IShellBrowser> browser;
    Com<IShellView> shell;
    if (FAILED(found->QueryInterface(IID_PPV_ARGS(&provider.p)))
        || FAILED(provider->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser.p)))
        || FAILED(browser->QueryActiveShellView(&shell.p)) || !shell || FAILED(shell->QueryInterface(IID_PPV_ARGS(&view.p))))
        return false;
    HWND parent = nullptr;
    if (FAILED(shell->GetWindow(&parent)))
        return false;
    *list = FindWindowExW(parent, nullptr, L"SysListView32", nullptr);
    return *list != nullptr;
}

} // namespace

QVector<QRect> DesktopIcons::read()
{
    QVector<QRect> out;
    Com<IFolderView2> view;
    HWND list = nullptr;
    if (!desktopView(view, &list) || !IsWindowVisible(list)) // "Masaüstü simgelerini göster" kapalı olabilir
        return out;
    FOLDERVIEWMODE mode = FVM_ICON;
    int size = 48, count = 0;
    if (FAILED(view->GetViewModeAndIconSize(&mode, &size)) || size < 16 || size > 512)
        size = 48;
    size = MulDiv(size, int(GetDpiForWindow(list)), 96); // ayar %100 ölçek içindir
    if (FAILED(view->ItemCount(SVGIO_ALLVIEW, &count)))
        return out;
    for (int i = 0; i < std::min(count, 400); ++i) {
        PITEMID_CHILD item = nullptr;
        POINT at{};
        if (FAILED(view->Item(i, &item)))
            continue;
        const bool ok = SUCCEEDED(view->GetItemPosition(item, &at)) && ClientToScreen(list, &at);
        CoTaskMemFree(item);
        if (ok)
            out.append(QRect(at.x, at.y, size, size));
    }
    return out;
}

struct DesktopIcons::State {
    std::mutex lock;
    std::condition_variable wake;
    bool wanted = false, alive = true;
    int version = 0;
    QVector<QRect> icons;
};

DesktopIcons::DesktopIcons()
    : m_state(std::make_shared<State>())
{
    // Program kapanırken Explorer cevap vermiyorsa beklenmez: iş parçacığı yalnızca paylaşılan kutuya dokunur
    std::thread([s = m_state] {
        std::unique_lock<std::mutex> hold(s->lock);
        while (s->alive) {
            if (!s->wanted) {
                s->wake.wait(hold);
                continue;
            }
            hold.unlock();
            QVector<QRect> now;
            if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {
                now = read();
                CoUninitialize();
            }
            hold.lock();
            if (now != s->icons) {
                s->icons = std::move(now);
                ++s->version;
            }
            s->wake.wait_for(hold, std::chrono::milliseconds(1500));
        }
    }).detach();
}

DesktopIcons::~DesktopIcons()
{
    const std::lock_guard<std::mutex> hold(m_state->lock);
    m_state->alive = false;
    m_state->wake.notify_all();
}

void DesktopIcons::watch(bool on)
{
    const std::lock_guard<std::mutex> hold(m_state->lock);
    if (m_state->wanted == on)
        return;
    m_state->wanted = on;
    m_seen = -1; // yeniden açılınca bilinen yerler hemen bir kez daha verilir
    m_state->wake.notify_all();
}

bool DesktopIcons::changed(QVector<QRect>* out)
{
    const std::lock_guard<std::mutex> hold(m_state->lock);
    if (m_state->version == m_seen)
        return false;
    m_seen = m_state->version;
    *out = m_state->icons;
    return true;
}
