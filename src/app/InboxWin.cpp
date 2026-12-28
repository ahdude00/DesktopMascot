#include "Inbox.h"

#include <QDir>
#include <QFileInfo>

#include <windows.h>

// Windows'un kendi SQLite kütüphanesi (System32\winsqlite3.dll) kullanılır; ayrıca bir kütüphane taşımaya gerek kalmaz.
namespace {

struct sqlite3;
struct sqlite3_stmt;

struct Sqlite {
    int(WINAPI* open)(const char*, sqlite3**, int, const char*) = nullptr;
    int(WINAPI* close)(sqlite3*) = nullptr;
    int(WINAPI* timeout)(sqlite3*, int) = nullptr;
    int(WINAPI* prepare)(sqlite3*, const char*, int, sqlite3_stmt**, const char**) = nullptr;
    int(WINAPI* step)(sqlite3_stmt*) = nullptr;
    int(WINAPI* finalize)(sqlite3_stmt*) = nullptr;
    long long(WINAPI* number)(sqlite3_stmt*, int) = nullptr;
    const void*(WINAPI* blob)(sqlite3_stmt*, int) = nullptr;
    int(WINAPI* bytes)(sqlite3_stmt*, int) = nullptr;
    bool ok = false;

    Sqlite()
    {
        HMODULE lib = LoadLibraryExW(L"winsqlite3.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!lib)
            return;
        ok = get(lib, "sqlite3_open_v2", open) && get(lib, "sqlite3_close", close) && get(lib, "sqlite3_busy_timeout", timeout)
          && get(lib, "sqlite3_prepare_v2", prepare) && get(lib, "sqlite3_step", step) && get(lib, "sqlite3_finalize", finalize)
          && get(lib, "sqlite3_column_int64", number) && get(lib, "sqlite3_column_blob", blob) && get(lib, "sqlite3_column_bytes", bytes);
    }
    template <typename F>
    static bool get(HMODULE lib, const char* name, F& f)
    {
        f = reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(lib, name)));
        return f != nullptr;
    }
};

constexpr int kReadOnly = 1, kRow = 100, kDone = 101;

} // namespace

bool Inbox::read(QVector<Note>* out)
{
    static const Sqlite sql;
    out->clear();
    const QString path = QDir::fromNativeSeparators(qEnvironmentVariable("LOCALAPPDATA")) + QStringLiteral("/Microsoft/Windows/Notifications/wpndatabase.db");
    if (!sql.ok || !QFileInfo::exists(path))
        return false;
    sqlite3* db = nullptr;
    bool ok = false;
    if (sql.open(path.toUtf8().constData(), &db, kReadOnly, nullptr) == 0) {
        sql.timeout(db, 300);
        // Yalnızca ilgilendiğimiz uygulamaların kayıtları istenir; diğerlerinin içeriği hiç okunmaz
        // Sınır, listenin tamamını alacak kadar geniş: yenisi kapatılınca araya giren eski bir bildirim yeni sanılmasın
        static const char query[] = "SELECT n.Id, h.PrimaryId, n.Payload FROM Notification n JOIN NotificationHandler h ON h.RecordId = n.HandlerId "
                                    "WHERE n.Type = 'toast' AND (h.PrimaryId LIKE '%outlook%' OR h.PrimaryId LIKE '%teams%' OR h.PrimaryId LIKE '%windowslive.mail%' "
                                    "OR h.PrimaryId LIKE '%windowslive.calendar%') ORDER BY n.Id DESC LIMIT 300";
        sqlite3_stmt* row = nullptr;
        if (sql.prepare(db, query, -1, &row, nullptr) == 0) {
            int code;
            while ((code = sql.step(row)) == kRow) {
                const auto column = [&](int i) {
                    const void* p = sql.blob(row, i);
                    return p ? QByteArray(static_cast<const char*>(p), sql.bytes(row, i)) : QByteArray();
                };
                Note n;
                n.id = sql.number(row, 0);
                if (parse(QString::fromUtf8(column(1)), column(2), &n))
                    out->prepend(n);
            }
            ok = code == kDone;
        }
        sql.finalize(row);
    }
    sql.close(db);
    return ok;
}
