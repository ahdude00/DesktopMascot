#include "Health.h"

#include <windows.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <netlistmgr.h>
#include <objbase.h>
#include <powrprof.h>
#include <psapi.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwchar>
#include <iterator>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

quint64 ticks(const FILETIME& f) { return (quint64(f.dwHighDateTime) << 32) | f.dwLowDateTime; }
double seconds(const FILETIME& f) { return double(ticks(f)) * 1e-7; }

struct Closer {
    HANDLE h;
    ~Closer()
    {
        if (h && h != INVALID_HANDLE_VALUE)
            CloseHandle(h);
    }
};

HANDLE openToLook(DWORD pid) { return OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); }

std::wstring pathOf(HANDLE process)
{
    wchar_t path[1024];
    DWORD n = DWORD(std::size(path));
    return QueryFullProcessImageNameW(process, 0, path, &n) ? std::wstring(path, n) : std::wstring();
}

QString frontProgram()
{
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    if (!pid || pid == GetCurrentProcessId())
        return {};
    const Closer p{openToLook(pid)};
    const QString path = p.h ? QString::fromStdWString(pathOf(p.h)) : QString();
    return path.mid(path.lastIndexOf(QLatin1Char('\\')) + 1).toLower();
}

// Dosyanın "Açıklama" alanı; Görev Yöneticisi'nde görünen ad da odur
QString fileTitle(const std::wstring& path)
{
    DWORD none = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &none);
    if (!size)
        return {};
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data()))
        return {};
    struct Language {
        WORD language, codePage;
    };
    Language* languages = nullptr;
    UINT bytes = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&languages), &bytes) || bytes < sizeof(Language))
        return {};
    wchar_t key[64];
    std::swprintf(key, std::size(key), L"\\StringFileInfo\\%04x%04x\\FileDescription", unsigned(languages->language), unsigned(languages->codePage));
    wchar_t* text = nullptr;
    UINT chars = 0;
    if (!VerQueryValueW(data.data(), key, reinterpret_cast<void**>(&text), &chars) || !text || !chars)
        return {};
    return QString::fromWCharArray(text, int(wcsnlen(text, chars)));
}

} // namespace

namespace Health {

double clock() { return double(GetTickCount64()) / 1000; }

// ---------------------------------------------------------------- pil

Battery battery()
{
    Battery b;
    SYSTEM_POWER_STATUS s{};
    if (!GetSystemPowerStatus(&s) || s.BatteryFlag == 255 || s.ACLineStatus > 1)
        return b;
    b.ok = true;
    b.plugged = s.ACLineStatus == 1;
    b.present = !(s.BatteryFlag & 128);
    b.percent = s.BatteryLifePercent <= 100 ? int(s.BatteryLifePercent) : -1;
    SYSTEM_POWER_CAPABILITIES caps{};
    if (b.present && GetPwrCapabilities(&caps) && caps.BatteriesAreShortTerm) // USB'den bağlı kesintisiz güç kaynağı
        b.present = false;
    return b;
}

// ---------------------------------------------------------------- yük

Load load(bool front)
{
    Load l;
    FILETIME idle, kernel, user, born, dead;
    if (!GetSystemTimes(&idle, &kernel, &user))
        return l;
    l.ok = true;
    l.idle = seconds(idle);
    l.total = seconds(kernel) + seconds(user); // kernel boşta geçeni de içerir
    if (GetProcessTimes(GetCurrentProcess(), &born, &dead, &kernel, &user))
        l.own = seconds(kernel) + seconds(user);
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    if (GlobalMemoryStatusEx(&m)) {
        l.memory = int(m.dwMemoryLoad);
        l.memorySize = qint64(m.ullTotalPhys);
    }
    if (front)
        l.front = frontProgram();
    return l;
}

QVector<Program> programs()
{
    QVector<Program> out;
    const Closer snap{CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)};
    if (snap.h == INVALID_HANDLE_VALUE)
        return out;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    for (BOOL more = Process32FirstW(snap.h, &e); more; more = Process32NextW(snap.h, &e)) {
        const Closer p{e.th32ProcessID && e.th32ProcessID != GetCurrentProcessId() ? openToLook(e.th32ProcessID) : nullptr};
        FILETIME born, dead, kernel, user;
        if (!p.h || !GetProcessTimes(p.h, &born, &dead, &kernel, &user))
            continue;
        Program one;
        one.pid = e.th32ProcessID;
        one.born = ticks(born);
        one.name = QString::fromWCharArray(e.szExeFile).toLower();
        one.cpu = seconds(kernel) + seconds(user);
        PROCESS_MEMORY_COUNTERS_EX m{};
        m.cb = sizeof m;
        if (GetProcessMemoryInfo(p.h, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m))
            one.memory = qint64(std::min(m.PrivateUsage, m.WorkingSetSize));
        out.append(one);
    }
    return out;
}

Detail detail(quint32 pid, quint64 born)
{
    Detail d;
    const Closer p{openToLook(pid)};
    FILETIME start, dead, kernel, user;
    if (!p.h || !GetProcessTimes(p.h, &start, &dead, &kernel, &user) || ticks(start) != born)
        return d;
    const std::wstring path = pathOf(p.h);
    const QString place = QString::fromStdWString(path).toLower();
    for (const char* store : {"\\steamapps\\", "\\epic games\\", "\\xboxgames\\", "\\riot games\\", "\\gog games\\", "\\ea games\\", "\\ubisoft game launcher\\games\\"})
        d.game = d.game || place.contains(QLatin1String(store));
    d.title = fileTitle(path);
    return d;
}

bool openTaskManager()
{
    wchar_t folder[MAX_PATH];
    const UINT n = GetSystemDirectoryW(folder, MAX_PATH);
    if (!n || n >= MAX_PATH)
        return false;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const std::wstring path = std::wstring(folder, n) + L"\\Taskmgr.exe";
    const bool ok = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
    if (SUCCEEDED(com))
        CoUninitialize();
    return ok;
}

// ---------------------------------------------------------------- internet

namespace {

// Bilgisayar çevrimdışıysa Windows bunu zaten bilir; ağ listesi o bilgiyi verir, kendisi bir yere bağlanmaz.
bool windowsThinks(bool* internet)
{
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool ok = false;
    {
        ComPtr<INetworkListManager> list;
        NLM_CONNECTIVITY have = NLM_CONNECTIVITY_DISCONNECTED;
        ok = SUCCEEDED(CoCreateInstance(__uuidof(NetworkListManager), nullptr, CLSCTX_ALL, IID_PPV_ARGS(list.GetAddressOf())))
            && SUCCEEDED(list->GetConnectivity(&have));
        *internet = (have & (NLM_CONNECTIVITY_IPV4_INTERNET | NLM_CONNECTIVITY_IPV6_INTERNET)) != 0;
    }
    if (SUCCEEDED(com))
        CoUninitialize();
    return ok;
}

constexpr DWORD kWwanGsm = 243, kWwanCdma = 244; // IF_TYPE_WWANPP; eski başlıklarda yok

bool readAdapters(Net* n)
{
    constexpr ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_UNICAST | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    std::vector<quint64> room; // hizalı bellek
    ULONG size = 16 * 1024, r = ERROR_BUFFER_OVERFLOW;
    for (int i = 0; i < 4 && r == ERROR_BUFFER_OVERFLOW; ++i) {
        room.assign(size / sizeof(quint64) + 1, 0);
        r = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(room.data()), &size);
    }
    if (r == ERROR_NO_DATA) // hiç bağdaştırıcı yok
        return true;
    if (r != ERROR_SUCCESS)
        return false;
    for (const auto* a = reinterpret_cast<const IP_ADAPTER_ADDRESSES*>(room.data()); a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->TunnelType != TUNNEL_TYPE_NONE) // Teredo gibi geçiş tünelleri
            continue;
        // Telefon ağında ve çevirmelide ağ geçidi görünmeyebilir. VMware, Hyper-V ve WSL'nin kendi ağlarında hiç yoktur.
        const bool phone = a->IfType == IF_TYPE_PPP || a->IfType == kWwanGsm || a->IfType == kWwanCdma;
        n->link = n->link || phone || a->FirstGatewayAddress;
        n->adapters += (a->Luid.Value ^ 0x9E3779B97F4A7C15ull) * 0xBF58476D1CE4E5B9ull; // sıradan bağımsız
        MIB_IF_ROW2 row{};
        row.InterfaceLuid = a->Luid;
        if (GetIfEntry2(&row) == NO_ERROR && row.InterfaceAndOperStatusFlags.HardwareInterface)
            n->received += row.InOctets;
    }
    return true;
}

} // namespace

Net net()
{
    Net n;
    n.ok = readAdapters(&n) && windowsThinks(&n.internet);
    return n;
}

} // namespace Health
