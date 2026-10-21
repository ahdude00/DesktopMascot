// gardi-notify: Claude Code hook'larından çağrılır, olayı Gardi'ye iletir.
//
//   gardi-notify.exe <stop|notify|question|prompt|resume>
//
// Hook'un stdin'den verdiği JSON'u okur ve \\.\pipe\gardi-<kullanıcı> borusuna tek satır olarak yazar.
// Gardi çalışmıyorsa sessizce çıkar. Claude'u asla bekletmez ve hiçbir şey yazdırmaz,
// çünkü bazı hook'larda stdout Claude'un bağlamına eklenir.

#include <windows.h>

#include <string>

namespace {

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
        if (data.size() > (1u << 20))
            break;
    }
    return data;
}

std::string trim(const std::string& s)
{
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos)
        return {};
    const auto e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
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

} // namespace

int wmain(int argc, wchar_t** argv)
{
    const std::string ev = eventName(argc, argv);
    std::string payload = readStdin();
    if (payload.compare(0, 3, "\xEF\xBB\xBF") == 0) // UTF-8 BOM (ör. PowerShell'den gelen girdi)
        payload.erase(0, 3);
    payload = trim(payload);
    // Tek satır olmalı: JSON içindeki satır sonları zaten kaçışlıdır, ham olanlar boşluk olur.
    for (char& c : payload) {
        if (c == '\n' || c == '\r')
            c = ' ';
    }
    if (payload.empty() || (payload.front() != '{'))
        payload = "null";

    wchar_t user[256] = L"";
    GetEnvironmentVariableW(L"USERNAME", user, 256);
    const std::wstring pipe = std::wstring(L"\\\\.\\pipe\\gardi-") + user;

    if (!WaitNamedPipeW(pipe.c_str(), 300))
        return 0; // Gardi çalışmıyor
    HANDLE h = CreateFileW(pipe.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    const std::string line = "{\"event\":\"" + ev + "\",\"payload\":" + payload + "}\n";
    DWORD written = 0;
    WriteFile(h, line.data(), DWORD(line.size()), &written, nullptr);
    CloseHandle(h);
    return 0;
}
