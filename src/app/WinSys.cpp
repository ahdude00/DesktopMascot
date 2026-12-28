#include "WinSys.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>

#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <iterator>
#include <string>

namespace {
const char* kRunKey = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";

bool frameRect(HWND h, RECT* r)
{
    if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, r, sizeof(RECT))))
        return true;
    return GetWindowRect(h, r) != FALSE;
}

bool isShown(HWND h)
{
    if (!IsWindowVisible(h) || IsIconic(h))
        return false;
    BOOL cloaked = FALSE; // başka sanal masaüstündeki ya da askıdaki uygulama pencereleri
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    return !cloaked;
}

// Üstüne çıkılabilecek sıradan bir uygulama penceresi mi?
bool isPlatformCandidate(HWND h)
{
    if (!isShown(h))
        return false;
    const LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (ex & (WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE))
        return false;
    if (GetWindowTextLengthW(h) == 0)
        return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId())
        return false;
    wchar_t cls[64] = L"";
    GetClassNameW(h, cls, 64);
    for (const wchar_t* skip : {L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd",
                                L"Windows.UI.Core.CoreWindow"}) {
        if (wcscmp(cls, skip) == 0)
            return false;
    }
    return true;
}

BOOL CALLBACK collectWindow(HWND h, LPARAM param)
{
    auto* out = reinterpret_cast<QVector<WinSys::NativeWindow>*>(param);
    RECT r;
    if (isPlatformCandidate(h) && frameRect(h, &r) && r.right - r.left >= 150 && r.bottom - r.top >= 80)
        out->append({reinterpret_cast<quintptr>(h), QRect(QPoint(r.left, r.top), QPoint(r.right - 1, r.bottom - 1))});
    return TRUE;
}
} // namespace

namespace WinSys {

QVector<NativeWindow> visibleWindows()
{
    QVector<NativeWindow> out;
    EnumWindows(collectWindow, reinterpret_cast<LPARAM>(&out));
    return out;
}

std::optional<QRect> windowRect(quintptr hwnd)
{
    HWND h = reinterpret_cast<HWND>(hwnd);
    RECT r;
    if (!IsWindow(h) || !isShown(h) || !frameRect(h, &r))
        return std::nullopt;
    return QRect(QPoint(r.left, r.top), QPoint(r.right - 1, r.bottom - 1));
}

void setTopmost(quintptr self, bool on)
{
    SetWindowPos(reinterpret_cast<HWND>(self), on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

void placeBelow(quintptr self, quintptr other)
{
    setTopmost(self, false);
    SetWindowPos(reinterpret_cast<HWND>(self), reinterpret_cast<HWND>(other), 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

bool acquireSingleInstance()
{
    static HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\myGuard-Gardi");
    return mutex && GetLastError() != ERROR_ALREADY_EXISTS;
}

quintptr foregroundWindow()
{
    HWND h = GetForegroundWindow();
    if (h)
        h = GetAncestor(h, GA_ROOTOWNER);
    return reinterpret_cast<quintptr>(h);
}

bool isOwnWindow(quintptr hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(reinterpret_cast<HWND>(hwnd), &pid);
    return pid == GetCurrentProcessId();
}

bool activateWindow(quintptr hwnd)
{
    HWND h = reinterpret_cast<HWND>(hwnd);
    if (!h || !IsWindow(h))
        return false;
    if (IsIconic(h))
        ShowWindow(h, SW_RESTORE);
    return SetForegroundWindow(h) != FALSE;
}

QString programOf(quintptr hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(reinterpret_cast<HWND>(hwnd), &pid);
    HANDLE p = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
    if (!p)
        return {};
    wchar_t path[1024];
    DWORD n = DWORD(std::size(path));
    const bool ok = QueryFullProcessImageNameW(p, 0, path, &n) != FALSE;
    CloseHandle(p);
    return ok ? QFileInfo(QDir::fromNativeSeparators(QString::fromWCharArray(path, int(n)))).fileName().toLower() : QString();
}

bool openApp(const QStringList& programs, const QString& launcher)
{
    struct Search {
        const QStringList* programs;
        HWND found = nullptr;
    } search{&programs};
    EnumWindows(
        [](HWND h, LPARAM param) -> BOOL {
            auto* s = reinterpret_cast<Search*>(param);
            // Küçültülmüş olabilir; başlıksız yardımcı pencereler sayılmaz
            if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER) || GetWindowTextLengthW(h) == 0 || (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)
                || !s->programs->contains(programOf(reinterpret_cast<quintptr>(h))))
                return TRUE;
            s->found = h;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&search));
    if (search.found)
        return activateWindow(reinterpret_cast<quintptr>(search.found));
    if (launcher.isEmpty())
        return false;
    const std::wstring target = (QStringLiteral("shell:AppsFolder\\") + launcher).toStdWString();
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

double idleSeconds()
{
    LASTINPUTINFO li{sizeof(LASTINPUTINFO), 0};
    if (!GetLastInputInfo(&li))
        return 0;
    return (GetTickCount() - li.dwTime) / 1000.0;
}

quint32 lastInput()
{
    LASTINPUTINFO li{sizeof(LASTINPUTINFO), 0};
    return GetLastInputInfo(&li) ? li.dwTime : 0;
}

bool userBusy()
{
    QUERY_USER_NOTIFICATION_STATE state;
    if (FAILED(SHQueryUserNotificationState(&state)))
        return false;
    return state == QUNS_BUSY || state == QUNS_RUNNING_D3D_FULL_SCREEN || state == QUNS_PRESENTATION_MODE;
}

void chime()
{
    MessageBeep(MB_ICONASTERISK);
}

bool startupEnabled()
{
    QSettings run(QString::fromLatin1(kRunKey), QSettings::NativeFormat);
    return run.contains(QStringLiteral("Gardi"));
}

void setStartupEnabled(bool on)
{
    QSettings run(QString::fromLatin1(kRunKey), QSettings::NativeFormat);
    if (on)
        run.setValue(QStringLiteral("Gardi"),
                     QLatin1Char('"') + QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) + QLatin1Char('"'));
    else
        run.remove(QStringLiteral("Gardi"));
}

void repairStartup()
{
    if (!startupEnabled())
        return;
    QString exe = QSettings(QString::fromLatin1(kRunKey), QSettings::NativeFormat).value(QStringLiteral("Gardi")).toString().trimmed();
    if (exe.startsWith(QLatin1Char('"')))
        exe = exe.section(QLatin1Char('"'), 1, 1);
    if (!QFileInfo::exists(exe)) // yerinde duruyorsa bu ikinci bir kopyadır, ona dokunulmaz
        setStartupEnabled(true);
}

bool mouseButtonDown()
{
    return (GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000;
}

bool escapeDown()
{
    return GetAsyncKeyState(VK_ESCAPE) & 0x8000;
}

} // namespace WinSys
