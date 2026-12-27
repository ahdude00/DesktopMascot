#include "FileSys.h"

#include <windows.h>
// WIN32_LEAN_AND_MEAN bunları getirmez; kabuk başlıkları ondan sonra gelmeli
#include <ole2.h>

#include <shlobj.h>

#include <QDir>
#include <QStandardPaths>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#ifndef FILE_ATTRIBUTE_RECALL_ON_OPEN
#define FILE_ATTRIBUTE_RECALL_ON_OPEN 0x00040000
#endif
#ifndef FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS
#define FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS 0x00400000
#endif

#ifndef IO_REPARSE_TAG_CLOUD
#define IO_REPARSE_TAG_CLOUD 0x9000001AL
#endif

namespace {

struct Handle {
    HANDLE h;
    explicit Handle(HANDLE x) : h(x) {}
    ~Handle()
    {
        if (h != INVALID_HANDLE_VALUE)
            CloseHandle(h);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    explicit operator bool() const { return h != INVALID_HANDLE_VALUE; }
};

// \\?\ : uzun yol, sondaki nokta ya da boşluk, "con" gibi adlar olduğu gibi kalır, Windows hiçbirini düzeltmez
std::wstring native(const QString& path)
{
    return L"\\\\?\\" + QDir::toNativeSeparators(path).toStdWString();
}

qint64 ms(quint64 ticks) { return (qint64(ticks) - 116444736000000000LL) / 10000; } // 1601'den beri 100 ns -> 1970'ten beri ms
quint64 wide(DWORD high, DWORD low) { return quint64(high) << 32 | low; }

// e.size ve e.onDisk önceden dolmuş olmalı. tag: a'da FILE_ATTRIBUTE_REPARSE_POINT varsa anlamlıdır
void setKind(FileSys::Entry& e, DWORD a, DWORD tag)
{
    e.dir = a & FILE_ATTRIBUTE_DIRECTORY;
    e.hidden = a & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_TEMPORARY | FILE_ATTRIBUTE_DEVICE);
    e.link = a & FILE_ATTRIBUTE_REPARSE_POINT;
    e.cloud = a & (FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_OPEN | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS);
    e.readOnly = a & FILE_ATTRIBUTE_READONLY;
    if (e.link && (tag & 0xFFFF0FFF) == DWORD(IO_REPARSE_TAG_CLOUD)) { // IO_REPARSE_TAG_CLOUD_1..F de
        e.cloud = e.cloud || (!e.dir && e.onDisk < e.size); // bir parçası inmemiş olabilir
        e.synced = !e.cloud;
    }
}

std::optional<FileSys::Entry> lookAt(HANDLE h)
{
    BY_HANDLE_FILE_INFORMATION i{};
    FILE_BASIC_INFO b{};
    if (!GetFileInformationByHandle(h, &i) || !GetFileInformationByHandleEx(h, FileBasicInfo, &b, sizeof b))
        return std::nullopt;
    FILE_ATTRIBUTE_TAG_INFO t{};
    FILE_STANDARD_INFO s{};
    FileSys::Entry e;
    e.size = e.onDisk = qint64(wide(i.nFileSizeHigh, i.nFileSizeLow));
    if ((i.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && GetFileInformationByHandleEx(h, FileAttributeTagInfo, &t, sizeof t)
        && GetFileInformationByHandleEx(h, FileStandardInfo, &s, sizeof s))
        e.onDisk = s.AllocationSize.QuadPart;
    setKind(e, i.dwFileAttributes, t.ReparseTag);
    e.id = qint64(wide(i.nFileIndexHigh, i.nFileIndexLow));
    e.born = ms(quint64(b.CreationTime.QuadPart));
    e.changed = ms(quint64(b.LastWriteTime.QuadPart));
    e.touched = ms(quint64(b.ChangeTime.QuadPart));
    return e;
}

FileSys::Moved why(DWORD error)
{
    switch (error) {
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION: return FileSys::Moved::Busy;
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS: return FileSys::Moved::Taken;
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND: return FileSys::Moved::Gone;
    default: return FileSys::Moved::No;
    }
}

constexpr DWORD kAnyone = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

class Opened final : public FileSys::Reader {
public:
    Opened(HANDLE h, const FileSys::Stamp& was) : m_file(h), m_was(was) {}
    qint64 read(qint64 at, char* to, qint64 count) override
    {
        OVERLAPPED o{};
        o.Offset = DWORD(quint64(at) & 0xFFFFFFFF);
        o.OffsetHigh = DWORD(quint64(at) >> 32);
        DWORD got = 0;
        if (at < 0 || !ReadFile(m_file.h, to, DWORD(std::clamp<qint64>(count, 0, 1 << 20)), &got, &o))
            return at >= 0 && GetLastError() == ERROR_HANDLE_EOF ? 0 : -1;
        return got;
    }
    bool same() const override
    {
        const std::optional<FileSys::Entry> now = m_file ? lookAt(m_file.h) : std::nullopt;
        return now && !now->dir && now->here() && *now == m_was;
    }

private:
    const Handle m_file;
    const FileSys::Stamp m_was;
};

} // namespace

namespace FileSys {

QString downloads() { return QStandardPaths::writableLocation(QStandardPaths::DownloadLocation); }

bool usable(const QString& dir, bool synced)
{
    if (dir.size() < 4 || dir[1] != QLatin1Char(':') || dir[2] != QLatin1Char('/'))
        return false; // ağ yolu ya da sürücünün kökü
    if (GetDriveTypeW(QDir::toNativeSeparators(dir.left(3)).toStdWString().c_str()) != DRIVE_FIXED)
        return false;
    const Handle h(CreateFileW(native(dir).c_str(), FILE_READ_ATTRIBUTES, kAnyone, nullptr, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    wchar_t fs[32] = L"";
    FILE_REMOTE_PROTOCOL_INFO remote{};
    if (!h || !GetVolumeInformationByHandleW(h.h, nullptr, 0, nullptr, nullptr, nullptr, fs, 32)
        || GetFileInformationByHandleEx(h.h, FileRemoteProtocolInfo, &remote, sizeof remote)) // ancak ağdaysa cevap verir
        return false;
    const std::optional<Entry> e = lookAt(h.h);
    return e && e->dir && (synced ? e->here() : e->plain()) && (!lstrcmpiW(fs, L"NTFS") || !lstrcmpiW(fs, L"ReFS"));
}

std::optional<Entry> look(const QString& path)
{
    const Handle h(CreateFileW(native(path).c_str(), FILE_READ_ATTRIBUTES, kAnyone, nullptr, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_OPEN_NO_RECALL, nullptr));
    std::optional<Entry> e = h ? lookAt(h.h) : std::nullopt;
    if (e)
        e->name = path.mid(path.lastIndexOf(QLatin1Char('/')) + 1);
    return e;
}

std::optional<QVector<Entry>> list(const QString& dir)
{
    const Handle h(CreateFileW(native(dir).c_str(), FILE_LIST_DIRECTORY, kAnyone, nullptr, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!h)
        return std::nullopt;
    QVector<Entry> out;
    std::vector<quint64> buf(8192);
    while (GetFileInformationByHandleEx(h.h, FileIdBothDirectoryInfo, buf.data(), DWORD(buf.size() * sizeof(quint64)))) {
        for (const char* at = reinterpret_cast<const char*>(buf.data());;) {
            const auto* f = reinterpret_cast<const FILE_ID_BOTH_DIR_INFO*>(at);
            Entry e;
            e.name = QString::fromWCharArray(f->FileName, int(f->FileNameLength / sizeof(wchar_t)));
            if (e.name != QLatin1String(".") && e.name != QLatin1String("..")) {
                e.size = f->EndOfFile.QuadPart;
                e.onDisk = f->AllocationSize.QuadPart;
                setKind(e, f->FileAttributes, f->EaSize); // bağda EaSize etiketin kendisidir (MS-FSCC)
                e.id = f->FileId.QuadPart;
                e.born = ms(quint64(f->CreationTime.QuadPart));
                e.changed = ms(quint64(f->LastWriteTime.QuadPart));
                e.touched = ms(quint64(f->ChangeTime.QuadPart));
                out.append(e);
            }
            if (!f->NextEntryOffset)
                break;
            at += f->NextEntryOffset;
        }
    }
    if (GetLastError() != ERROR_NO_MORE_FILES)
        return std::nullopt;
    return out;
}

bool fromWeb(const QString& file)
{
    return GetFileAttributesW((native(file) + L":Zone.Identifier").c_str()) != INVALID_FILE_ATTRIBUTES;
}

Moved move(const QString& from, const QString& to, const Stamp& same)
{
    // Paylaşımsız açılıyorsa onu başka hiç kimse açık tutmuyor demektir; biz tutarken de kimse açamaz. Çalışan bir
    // programın dosyası ise ancak yazma hakkı istenince kendini belli eder (hiçbir şey yazılmaz).
    const auto open = [name = native(from)](DWORD more) {
        return CreateFileW(name.c_str(), DELETE | FILE_READ_ATTRIBUTES | more, 0, nullptr, OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_OPEN_NO_RECALL, nullptr);
    };
    HANDLE file = open(FILE_WRITE_DATA);
    const bool writable = file != INVALID_HANDLE_VALUE;
    if (!writable && GetLastError() == ERROR_ACCESS_DENIED)
        file = open(0); // salt okunur dosya yazma hakkı vermez; öyle olup olmadığına aşağıda, elimizdeyken bakılır
    if (file == INVALID_HANDLE_VALUE)
        return why(GetLastError());
    const Handle h(file);
    const std::optional<Entry> now = lookAt(h.h);
    if (!now || now->dir || !now->here() || !(*now == same))
        return Moved::Changed;
    // Yazma hakkı başka nedenle verilmediyse dokunulmaz. Salt okunur programın çalışıp çalışmadığı da anlaşılmaz.
    if (!writable && (!now->readOnly || from.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive)))
        return Moved::No;

    // MoveFile diskler arasında kopyala+sil yapar (QFile ve QDir::rename de ona dayanır). Bu ise yalnızca dizin kaydını
    // değiştirir: başka diske ERROR_NOT_SAME_DEVICE, dolu ada ERROR_ALREADY_EXISTS ile durur.
    const std::wstring target = native(to);
    const size_t bytes = target.size() * sizeof(wchar_t);
    std::vector<quint64> buf((sizeof(FILE_RENAME_INFO) + bytes) / sizeof(quint64) + 1);
    auto* info = reinterpret_cast<FILE_RENAME_INFO*>(buf.data());
    info->ReplaceIfExists = FALSE;
    info->RootDirectory = nullptr;
    info->FileNameLength = DWORD(bytes);
    std::memcpy(info->FileName, target.data(), bytes);
    if (!SetFileInformationByHandle(h.h, FileRenameInfo, info, DWORD(buf.size() * sizeof(quint64))))
        return why(GetLastError());
    return Moved::Yes;
}

std::unique_ptr<Reader> open(const QString& path, const Stamp& same)
{
    // Yalnızca açmak hiçbir şey indirmez; okumadan önce aynı tutamaçta içeriğin burada olduğuna bakılır
    auto f = std::make_unique<Opened>(CreateFileW(native(path).c_str(), FILE_READ_DATA | FILE_READ_ATTRIBUTES, kAnyone, nullptr, OPEN_EXISTING,
                                                    FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_OPEN_NO_RECALL, nullptr), same);
    return f->same() ? std::move(f) : nullptr;
}

bool reveal(const QString& path)
{
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)))
        return false;
    PIDLIST_ABSOLUTE item = nullptr;
    HRESULT hr = SHParseDisplayName(QDir::toNativeSeparators(path).toStdWString().c_str(), nullptr, &item, 0, nullptr);
    if (SUCCEEDED(hr)) {
        AllowSetForegroundWindow(ASFW_ANY); // tıklama bizde oldu; Explorer öne gelebilsin
        hr = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
        CoTaskMemFree(item);
    }
    CoUninitialize();
    return SUCCEEDED(hr);
}

Space systemDisk()
{
    ULARGE_INTEGER mine{}, total{};
    wchar_t dir[MAX_PATH] = L"";
    if (!GetSystemWindowsDirectoryW(dir, MAX_PATH) || !GetDiskFreeSpaceExW(dir, &mine, &total, nullptr))
        return {};
    return {qint64(mine.QuadPart), qint64(total.QuadPart)};
}

void background() { SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN); }

} // namespace FileSys
