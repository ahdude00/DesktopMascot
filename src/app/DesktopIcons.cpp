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
#include <vector>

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

// Simgenin ekrandaki resminin üst hattı. Önizlemesi (ör. fotoğraf) hazırsa o, değilse dosya türünün simgesi;
// hiçbir dosya açılmaz ya da indirilmez.
QVector<float> outline(PCUITEMID_CHILD item)
{
    constexpr int kColumns = 24, kSide = 48;
    QVector<float> top;
    Com<IShellFolder> desktop;
    Com<IShellItem> shell;
    Com<IShellItemImageFactory> images;
    if (FAILED(SHGetDesktopFolder(&desktop.p)) || FAILED(SHCreateItemWithParent(nullptr, desktop.p, item, IID_PPV_ARGS(&shell.p)))
        || FAILED(shell->QueryInterface(IID_PPV_ARGS(&images.p))))
        return top;
    HBITMAP bmp = nullptr;
    const SIZE want{kSide, kSide};
    if (FAILED(images->GetImage(want, SIIGBF_THUMBNAILONLY | SIIGBF_INCACHEONLY, &bmp)) && FAILED(images->GetImage(want, SIIGBF_ICONONLY, &bmp)))
        return top;
    BITMAP info{};
    GetObjectW(bmp, sizeof info, &info);
    const int w = info.bmWidth, h = std::abs(info.bmHeight);
    if (w > 0 && h > 0 && w <= 256 && h <= 256) {
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h; // yukarıdan aşağı
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        std::vector<unsigned> px(size_t(w) * size_t(h));
        HDC dc = GetDC(nullptr);
        const bool ok = GetDIBits(dc, bmp, 0, UINT(h), px.data(), &bi, DIB_RGB_COLORS) == h;
        ReleaseDC(nullptr, dc);
        if (ok) {
            const bool alpha = std::any_of(px.begin(), px.end(), [](unsigned c) { return (c >> 24) != 0; }); // saydamlığı olmayan resim doludur
            const int side = std::max({w, h, kSide}), dx = (side - w) / 2, dy = (side - h) / 2; // küçük resim karesinin ortasında durur
            top.fill(-1.f, kColumns);
            for (int c = 0; c < kColumns; ++c)
                for (int x = c * side / kColumns; x < (c + 1) * side / kColumns; ++x)
                    for (int y = 0; y < h && x >= dx && x < dx + w; ++y)
                        if (!alpha || (px[size_t(y) * size_t(w) + size_t(x - dx)] >> 24) > 110) {
                            const float v = float(dy + y) / float(side);
                            top[c] = top[c] < 0 ? v : std::min(top[c], v);
                            break;
                        }
        }
    }
    DeleteObject(bmp);
    return top;
}

} // namespace

QVector<DesktopIcons::Icon> DesktopIcons::read(Shapes* known)
{
    QVector<Icon> out;
    Com<IFolderView2> view;
    HWND list = nullptr;
    if (!desktopView(view, &list) || !IsWindowVisible(list)) // "Masaüstü simgelerini göster" kapalı olabilir
        return out;
    FOLDERVIEWMODE mode = FVM_ICON;
    int size = 48, count = 0;
    if (FAILED(view->GetViewModeAndIconSize(&mode, &size)) || size < 16 || size > 512)
        size = 48;
    const int dpi = int(GetDpiForWindow(list)), drop = MulDiv(5, dpi, 96); // resim, bildirilen yerin biraz altına çizilir (ölçüldü)
    size = MulDiv(size, dpi, 96); // ayar %100 ölçek içindir
    if (FAILED(view->ItemCount(SVGIO_ALLVIEW, &count)))
        return out;
    for (int i = 0; i < std::min(count, 400); ++i) {
        PITEMID_CHILD item = nullptr;
        POINT at{};
        if (FAILED(view->Item(i, &item)))
            continue;
        const bool ok = SUCCEEDED(view->GetItemPosition(item, &at)) && ClientToScreen(list, &at);
        if (ok) {
            const QByteArray id(reinterpret_cast<const char*>(item), int(ILGetSize(item)));
            auto it = known->find(id);
            if (it == known->end())
                it = known->insert(id, outline(item));
            out.append({QRect(at.x, at.y + drop, size, size), *it});
        }
        CoTaskMemFree(item);
    }
    if (known->size() > 1200) // silinip yenilenen dosyalar birikmesin
        known->clear();
    return out;
}

struct DesktopIcons::State {
    std::mutex lock;
    std::condition_variable wake;
    bool wanted = false, alive = true;
    int version = 0;
    QVector<Icon> icons;
};

DesktopIcons::DesktopIcons()
    : m_state(std::make_shared<State>())
{
    // Program kapanırken Explorer cevap vermiyorsa beklenmez: iş parçacığı yalnızca paylaşılan kutuya dokunur
    std::thread([s = m_state] {
        std::unique_lock<std::mutex> hold(s->lock);
        Shapes known;
        int round = 0;
        while (s->alive) {
            if (!s->wanted) {
                s->wake.wait(hold);
                continue;
            }
            hold.unlock();
            QVector<Icon> now;
            if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {
                if (++round % 40 == 0) // simgesi ya da önizlemesi değişen dosyalar için arada baştan bakılır
                    known.clear();
                now = read(&known);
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

bool DesktopIcons::changed(QVector<Icon>* out)
{
    const std::lock_guard<std::mutex> hold(m_state->lock);
    if (m_state->version == m_seen)
        return false;
    m_seen = m_state->version;
    *out = m_state->icons;
    return true;
}
