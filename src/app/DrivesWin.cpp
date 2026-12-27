#include "Drives.h"
#include "FileSys.h"

#include <windows.h>
// WIN32_LEAN_AND_MEAN bunları getirmez
#include <winioctl.h>

#include <dbt.h>
#include <ole2.h>
#include <sddl.h>
#include <shellapi.h>

#include <QStringList>
#include <cstddef>
#include <string>
#include <vector>

namespace {

// Boş kart yuvasına bakınca "sürücüde disk yok" penceresi açılmasın
struct Hushed {
    DWORD old = 0;
    Hushed() { SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &old); }
    ~Hushed() { SetThreadErrorMode(old, nullptr); }
    Hushed(const Hushed&) = delete;
    Hushed& operator=(const Hushed&) = delete;
};

struct Com {
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    Com() = default;
    ~Com()
    {
        if (SUCCEEDED(hr))
            CoUninitialize();
    }
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
};

std::wstring rootOf(const QString& drive) { return drive.toStdWString() + L"\\"; }

struct Device {
    UINT type = DRIVE_UNKNOWN;
    bool known = false; // gerçek bir aygıt; sanal sürücü, bulut diski, bağlanmış dosya değil
    int bus = 0, number = -1;
};

// Yalnızca sürücü yazılımına sorar: hak istemeden açılan tutamaç ortama dokunmaz, uyuyan diski uyandırmaz
Device deviceOf(const QString& drive)
{
    Device d;
    d.type = GetDriveTypeW(rootOf(drive).c_str());
    if (d.type != DRIVE_FIXED && d.type != DRIVE_REMOVABLE)
        return d;
    const HANDLE h = CreateFileW((L"\\\\.\\" + drive.toStdWString()).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return d;
    STORAGE_PROPERTY_QUERY ask{};
    ask.PropertyId = StorageDeviceProperty;
    ask.QueryType = PropertyStandardQuery;
    std::vector<quint64> buf(128);
    DWORD got = 0;
    if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &ask, sizeof ask, buf.data(), DWORD(buf.size() * sizeof(quint64)), &got, nullptr)
        && got >= offsetof(STORAGE_DEVICE_DESCRIPTOR, RawPropertiesLength)) {
        d.bus = int(reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*>(buf.data())->BusType);
        d.known = d.bus != BusTypeUnknown && d.bus != BusTypeiScsi && d.bus != BusTypeFileBackedVirtual;
    }
    STORAGE_DEVICE_NUMBER n{};
    if (DeviceIoControl(h, IOCTL_STORAGE_GET_DEVICE_NUMBER, nullptr, 0, &n, sizeof n, &got, nullptr))
        d.number = int(n.DeviceNumber);
    CloseHandle(h);
    return d;
}

QString systemDrive()
{
    wchar_t dir[MAX_PATH] = L"";
    return GetSystemWindowsDirectoryW(dir, MAX_PATH) ? QString::fromWCharArray(dir, 2).toUpper() : QString();
}

bool plugged(const QString& drive, const Device& d)
{
    return d.known && drive != systemDrive() && (d.bus == BusTypeUsb || d.bus == BusType1394 || d.type == DRIVE_REMOVABLE);
}

QStringList letters()
{
    QStringList out;
    const DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i)
        if (mask & (1u << i))
            out << QLatin1Char(char('A' + i)) + QStringLiteral(":");
    return out;
}

QString mySid()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return {};
    std::vector<quint64> buf(64);
    DWORD got = 0;
    wchar_t* text = nullptr;
    QString out;
    if (GetTokenInformation(token, TokenUser, buf.data(), DWORD(buf.size() * sizeof(quint64)), &got)
        && ConvertSidToStringSidW(reinterpret_cast<const TOKEN_USER*>(buf.data())->User.Sid, &text)) {
        out = QString::fromWCharArray(text);
        LocalFree(text);
    }
    CloseHandle(token);
    return out;
}

// ---- takma/çıkarma habercisi: hiç görünmeyen bir pencere. Yalnızca üst düzey pencereler haber alır (HWND_MESSAGE almaz).
int g_changes = 0;
HWND g_ear = nullptr;

LRESULT CALLBACK heard(HWND h, UINT msg, WPARAM w, LPARAM l)
{
    if (msg != WM_DEVICECHANGE)
        return DefWindowProcW(h, msg, w, l);
    if ((w == DBT_DEVICEARRIVAL || w == DBT_DEVICEREMOVECOMPLETE) && l
        && reinterpret_cast<const DEV_BROADCAST_HDR*>(l)->dbch_devicetype == DBT_DEVTYP_VOLUME)
        ++g_changes;
    return TRUE; // "çıkarayım mı?" diye de sorar: hiç engel olmaz
}

} // namespace

namespace Drives {

QVector<Bin> bins()
{
    const Hushed hushed;
    const QString system = systemDrive();
    QVector<Bin> out;
    for (const QString& drive : letters()) {
        const Device d = deviceOf(drive);
        if (d.type != DRIVE_FIXED || (drive != system && (!d.known || plugged(drive, d))))
            continue;
        if (const std::optional<Bin> b = bin(drive); b && b->items > 0)
            out << *b;
    }
    return out;
}

std::optional<Bin> bin(const QString& drive)
{
    const Hushed hushed;
    const Com com;
    SHQUERYRBINFO info{};
    info.cbSize = sizeof info;
    const bool read = SUCCEEDED(SHQueryRecycleBinW(rootOf(drive).c_str(), &info));
    Bin b;
    b.drive = drive;
    if (read && info.i64NumItems <= 0)
        return b;
    b.bytes = info.i64Size;
    b.items = info.i64NumItems;
    // Silinen her şeyin bir "$I…" kaydı vardır; adı rastgeledir ve bir daha kullanılmaz
    const QString sid = mySid();
    const auto all = sid.isEmpty() ? std::nullopt : FileSys::list(drive + QStringLiteral("/$Recycle.Bin/") + sid);
    if (!all)
        return std::nullopt;
    for (const FileSys::Entry& e : *all)
        if (e.name.startsWith(QLatin1String("$I"), Qt::CaseInsensitive))
            b.names << e.name;
    // Boş çöpte hata dönen Windows'lar var: kayıt da yoksa boştur. Biri var öbürü yoksa neyi boşaltacağımızı bilmiyoruz.
    if (read == b.names.isEmpty())
        return std::nullopt;
    return b;
}

bool emptyBin(const QString& drive)
{
    const Hushed hushed;
    const Com com;
    return SUCCEEDED(SHEmptyRecycleBinW(nullptr, rootOf(drive).c_str(), SHERB_NOCONFIRMATION | SHERB_NOPROGRESSUI | SHERB_NOSOUND));
}

QVector<Stick> sticks()
{
    const Hushed hushed;
    QVector<Stick> out;
    for (const QString& drive : letters()) {
        const Device d = deviceOf(drive);
        if (!plugged(drive, d))
            continue;
        Stick s;
        s.drive = drive;
        s.device = d.number;
        wchar_t label[MAX_PATH + 1] = L"";
        DWORD serial = 0;
        if (GetVolumeInformationW(rootOf(drive).c_str(), label, MAX_PATH + 1, &serial, nullptr, nullptr, nullptr, 0)) {
            s.label = QString::fromWCharArray(label);
            s.serial = serial;
        } else if (const DWORD e = GetLastError(); e == ERROR_NOT_READY || e == ERROR_NO_MEDIA_IN_DRIVE || e == ERROR_PATH_NOT_FOUND || e == ERROR_FILE_NOT_FOUND) {
            continue; // boş kart yuvası ya da o sırada çekilmiş; kilitli ve biçimsiz bellek başka hata verir
        }
        out << s;
    }
    return out;
}

bool watch(bool on)
{
    if (on == bool(g_ear))
        return true;
    if (!on) {
        DestroyWindow(g_ear);
        g_ear = nullptr;
        return true;
    }
    WNDCLASSW c{};
    c.lpfnWndProc = heard;
    c.hInstance = GetModuleHandleW(nullptr);
    c.lpszClassName = L"GardiSurucu";
    RegisterClassW(&c); // ikincisinde zaten vardır
    g_ear = CreateWindowExW(0, c.lpszClassName, L"Gardi sürücü", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, c.hInstance, nullptr);
    return g_ear != nullptr;
}

int changes() { return g_changes; }

} // namespace Drives
