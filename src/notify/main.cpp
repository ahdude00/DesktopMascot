// gardi-notify: Claude Code hook'larından çağrılır, olayı Gardi'ye iletir.
//
//   gardi-notify.exe <stop|notify|question|prompt|resume|fail|error|end>
//
// Hook'un stdin'den verdiği JSON'u okur, gereken alanlarını \\.\pipe\gardi-<kullanıcı> borusuna tek satır olarak yazar.
// Gardi çalışmıyorsa sessizce çıkar. Claude'u asla bekletmez ve hiçbir şey yazdırmaz,
// çünkü bazı hook'larda stdout Claude'un bağlamına eklenir.

#include "Payload.h"

#include <windows.h>

#include <string>

namespace {

constexpr size_t kMaxInput = 64u << 20;
constexpr DWORD kWriteTimeoutMs = 500;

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

} // namespace

int wmain(int argc, wchar_t** argv)
{
    const std::string ev = eventName(argc, argv);
    std::string payload = readStdin();
    if (payload.compare(0, 3, "\xEF\xBB\xBF") == 0) // UTF-8 BOM (ör. PowerShell'den gelen girdi)
        payload.erase(0, 3);
    payload = Payload::compact(payload);

    wchar_t user[256] = L"";
    GetEnvironmentVariableW(L"USERNAME", user, 256);
    const std::wstring pipe = std::wstring(L"\\\\.\\pipe\\gardi-") + user;

    if (!WaitNamedPipeW(pipe.c_str(), 300))
        return 0; // Gardi çalışmıyor
    HANDLE h = CreateFileW(pipe.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    const std::string line = "{\"event\":\"" + ev + "\",\"payload\":" + payload + "}\n";
    writeWithTimeout(h, line);
    CloseHandle(h);
    return 0;
}
