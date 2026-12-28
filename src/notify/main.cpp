// gardi-notify: Claude Code hook'larından çağrılır, olayı Gardi'ye iletir.
//
//   gardi-notify.exe <stop|notify|question|prompt|resume|fail|error|end|ask>
//
// Hook'un stdin'den verdiği JSON'u okur, gereken alanlarını \\.\pipe\gardi-<kullanıcı> borusuna tek satır olarak yazar.
// Gardi çalışmıyorsa sessizce çıkar. Claude'u asla bekletmez ve hiçbir şey yazdırmaz,
// çünkü bazı hook'larda stdout Claude'un bağlamına eklenir.
//
// Tek istisna "ask" (PermissionRequest hook'u): Gardi'deki izin kartının cevabını bekler ve onu stdout'a yazar.
// Gardi kapalıysa, isteği üstlenmezse ya da cevap gelmezse hiçbir şey yazmaz; karar terminalde kalır.

#include "Payload.h"

#include <windows.h>

#include <string>

namespace {

constexpr size_t kMaxInput = 64u << 20;
constexpr DWORD kWriteTimeoutMs = 500;
constexpr DWORD kAckTimeoutMs = 1500;     // Gardi isteği üstlendiğini bu sürede bildirmeli
constexpr DWORD kAnswerTimeoutMs = 570000; // Claude Code'un 600 saniyelik sınırından önce

std::string readStdin()
{
    std::string data;
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    if (!in || in == INVALID_HANDLE_VALUE || GetFileType(in) == FILE_TYPE_CHAR)
        return data; // elle çalıştırıldı, konsoldan okuma
    char buf[4096];
    DWORD n = 0;
    while (ReadFile(in, buf, sizeof buf, &n, nullptr) && n > 0) {
        data.append(buf, n);
        if (data.size() > kMaxInput)
            break;
    }
    return data;
}

std::string eventName(int argc, wchar_t** argv)
{
    std::string ev;
    if (argc > 1) {
        for (const wchar_t* p = argv[1]; *p; ++p) {
            if (*p >= L'a' && *p <= L'z')
                ev.push_back(char(*p));
        }
    }
    return ev.empty() ? "notify" : ev;
}

// Gardi boruyu okumuyorsa (ör. donduysa) kısa bir süre sonra vazgeçer.
void writeWithTimeout(HANDLE h, const std::string& line)
{
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ov.hEvent)
        return;
    if (!WriteFile(h, line.data(), DWORD(line.size()), nullptr, &ov) && GetLastError() == ERROR_IO_PENDING
        && WaitForSingleObject(ov.hEvent, kWriteTimeoutMs) != WAIT_OBJECT_0) {
        CancelIo(h);
        DWORD n = 0;
        GetOverlappedResult(h, &ov, &n, TRUE); // iptal tamamlanana kadar line ve ov yaşamalı
    }
    CloseHandle(ov.hEvent);
}

// Bir satır okur; süre dolarsa ya da boru kapanırsa boş döner.
std::string readLine(HANDLE h, DWORD timeoutMs)
{
    std::string line;
    const ULONGLONG end = GetTickCount64() + timeoutMs;
    while (line.size() < 64) {
        OVERLAPPED ov{};
        ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!ov.hEvent)
            return {};
        char c = 0;
        DWORD n = 0;
        bool ok = ReadFile(h, &c, 1, nullptr, &ov) != FALSE;
        if (!ok && GetLastError() == ERROR_IO_PENDING) {
            const ULONGLONG now = GetTickCount64();
            ok = WaitForSingleObject(ov.hEvent, now < end ? DWORD(end - now) : 0) == WAIT_OBJECT_0;
            if (!ok)
                CancelIo(h);
        }
        const bool done = GetOverlappedResult(h, &ov, &n, TRUE) != FALSE;
        CloseHandle(ov.hEvent);
        if (!ok || !done || n == 0)
            return {};
        if (c == '\n')
            return line;
        line.push_back(c);
    }
    return {};
}

bool tokenUser(HANDLE process, BYTE (&buf)[256])
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token))
        return false;
    DWORD n = 0;
    const bool ok = GetTokenInformation(token, TokenUser, buf, sizeof buf, &n) != FALSE;
    CloseHandle(token);
    return ok;
}

// Borunun öbür ucundaki süreç bu kullanıcının mı? Aynı bilgisayardaki başka bir kullanıcı aynı adla boru açıp
// senin yerine izin veremesin, oturumunun bilgisini alamasın.
bool serverIsMine(HANDLE pipe)
{
    ULONG pid = 0;
    if (!GetNamedPipeServerProcessId(pipe, &pid))
        return false;
    HANDLE server = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!server)
        return false;
    alignas(TOKEN_USER) BYTE a[256];
    alignas(TOKEN_USER) BYTE b[256];
    const bool same = tokenUser(server, a) && tokenUser(GetCurrentProcess(), b)
                   && EqualSid(reinterpret_cast<TOKEN_USER*>(a)->User.Sid, reinterpret_cast<TOKEN_USER*>(b)->User.Sid);
    CloseHandle(server);
    return same;
}

void printDecision(const std::string& answer)
{
    std::string out = "{\"hookSpecificOutput\":{\"hookEventName\":\"PermissionRequest\",\"decision\":";
    if (answer == "allow")
        out += "{\"behavior\":\"allow\"}";
    else if (answer == "deny")
        out += "{\"behavior\":\"deny\",\"message\":\"The user denied this request from the Gardi desktop card.\"}";
    else
        return; // karar yok: terminalde sorulur
    out += "}}\n";
    DWORD n = 0;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), out.data(), DWORD(out.size()), &n, nullptr);
}

} // namespace

int wmain(int argc, wchar_t** argv)
{
    const std::string ev = eventName(argc, argv);
    std::string payload = readStdin();
    if (payload.compare(0, 3, "\xEF\xBB\xBF") == 0) // UTF-8 BOM (ör. PowerShell'den gelen girdi)
        payload.erase(0, 3);
    const bool ask = ev == "ask";
    payload = Payload::compact(payload, ask);

    wchar_t user[256] = L"";
    GetEnvironmentVariableW(L"USERNAME", user, 256);
    const std::wstring pipe = std::wstring(L"\\\\.\\pipe\\gardi-") + user;

    if (!WaitNamedPipeW(pipe.c_str(), 300))
        return 0; // Gardi çalışmıyor
    // SQOS: boruyu açan süreç bizim yerimize geçemez, yalnızca kim olduğumuzu görebilir
    HANDLE h = CreateFileW(pipe.c_str(), ask ? GENERIC_READ | GENERIC_WRITE : GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                           FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    if (!serverIsMine(h)) {
        CloseHandle(h);
        return 0;
    }
    const std::string line = "{\"event\":\"" + ev + "\",\"payload\":" + payload + "}\n";
    writeWithTimeout(h, line);
    if (ask && readLine(h, kAckTimeoutMs) == "wait")
        printDecision(readLine(h, kAnswerTimeoutMs));
    CloseHandle(h);
    return 0;
}
