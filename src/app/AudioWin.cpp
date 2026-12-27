#include "AudioWatch.h"

#include <windows.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <roapi.h>
#include <tlhelp32.h>
#include <winstring.h>
#include <wrl/client.h>

#include <algorithm>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

// Windows'un ortam denetimi başlığı SDK 10.0.17763'ten beri vardır; yoksa çalarların durumu "bilinmiyor" olur.
#if defined(__has_include)
#if __has_include(<windows.media.control.h>)
#define GARDI_SMTC 1
#include <windows.foundation.collections.h>
#include <windows.foundation.h>
#include <windows.media.control.h>
#include <windows.media.h>
#endif
#endif

#ifdef __MINGW32__ // başlığında bu arayüzün yalnızca adı var; söz dizimi denetlenebilsin diye. MSVC kendi başlığını kullanır
MIDL_INTERFACE("c02216f6-8c67-4b5b-9d00-d008e73e0064")
IAudioMeterInformation : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE GetPeakValue(float* peak) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMeteringChannelCount(UINT* count) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetChannelsPeakValues(UINT32 count, float* peaks) = 0;
    virtual HRESULT STDMETHODCALLTYPE QueryHardwareSupport(DWORD* mask) = 0;
};
__CRT_UUID_DECL(IAudioMeterInformation, 0xc02216f6, 0x8c67, 0x4b5b, 0x9d, 0x00, 0xd0, 0x08, 0xe7, 0x3e, 0x00, 0x64)
#endif

using Microsoft::WRL::ComPtr;

namespace {

QString nameOf(const wchar_t* path)
{
    const QString p = QString::fromWCharArray(path);
    return p.mid(std::max(p.lastIndexOf(QLatin1Char('\\')), p.lastIndexOf(QLatin1Char('/'))) + 1).toLower();
}

QString programOf(DWORD pid)
{
    HANDLE p = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
    if (!p)
        return {};
    wchar_t path[1024];
    DWORD n = DWORD(std::size(path));
    const bool ok = QueryFullProcessImageNameW(p, 0, path, &n) != FALSE;
    CloseHandle(p);
    return ok ? nameOf(path) : QString();
}

bool isRunning(const QString& program)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return true; // bilinmiyor
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    bool found = false;
    for (BOOL more = Process32FirstW(snap, &e); more && !found; more = Process32NextW(snap, &e))
        found = nameOf(e.szExeFile) == program;
    CloseHandle(snap);
    return found;
}

// ---- mikrofon: Windows'un gizlilik kaydı (Ayarlar > Gizlilik > Mikrofon'daki "şu anda kullanımda")

double secondsSince(ULONGLONG filetime)
{
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    const ULONGLONG now = (ULONGLONG(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    return now > filetime ? double(now - filetime) * 1e-7 : 0;
}

bool readTime(HKEY key, const wchar_t* name, ULONGLONG* out)
{
    DWORD type = 0, size = sizeof *out;
    return RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(out), &size) == ERROR_SUCCESS && type == REG_QWORD && size == sizeof *out;
}

void readConsent(HKEY root, bool packaged, const QString& self, QVector<Audio::Mic>* out)
{
    wchar_t name[512];
    for (DWORD i = 0;; ++i) {
        DWORD n = DWORD(std::size(name));
        const LSTATUS r = RegEnumKeyExW(root, i, name, &n, nullptr, nullptr, nullptr, nullptr);
        if (r == ERROR_MORE_DATA)
            continue;
        if (r != ERROR_SUCCESS)
            return;
        HKEY key;
        if (RegOpenKeyExW(root, name, 0, KEY_READ, &key) != ERROR_SUCCESS)
            continue;
        ULONGLONG from = 0, to = 1;
        const bool open = readTime(key, L"LastUsedTimeStart", &from) && readTime(key, L"LastUsedTimeStop", &to) && from != 0 && to == 0;
        RegCloseKey(key);
        if (!open) // paketli olmayanlar bir alt anahtardadır; onun kendisinde bu değerler yoktur
            continue;
        const double secs = secondsSince(from);
        if (secs > double(GetTickCount64()) / 1000 + 60)
            continue; // bilgisayar o sırada kapanmış, kayıt öyle kalmış
        QString program = QString::fromWCharArray(name).toLower();
        if (!packaged) { // "C:#Program Files#x#y.exe"
            program = program.mid(program.lastIndexOf(QLatin1Char('#')) + 1);
            if (program == self || !isRunning(program))
                continue;
        }
        const auto same = std::find_if(out->begin(), out->end(), [&](const Audio::Mic& m) { return m.program == program; });
        if (same == out->end())
            out->append({program, secs});
        else
            same->secs = std::max(same->secs, secs);
    }
}

void readConsent(QVector<Audio::Mic>* out)
{
    static const wchar_t path[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\microphone";
    const QString self = programOf(GetCurrentProcessId());
    HKEY root;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, path, 0, KEY_READ, &root) != ERROR_SUCCESS)
        return;
    readConsent(root, true, self, out);
    HKEY rest;
    if (RegOpenKeyExW(root, L"NonPackaged", 0, KEY_READ, &rest) == ERROR_SUCCESS) {
        readConsent(rest, false, self, out);
        RegCloseKey(rest);
    }
    RegCloseKey(root);
}

// ---- çalarlar

#ifdef GARDI_SMTC
namespace Wf = ABI::Windows::Foundation;
namespace Wm = ABI::Windows::Media;
namespace Wc = ABI::Windows::Media::Control;

// Sonucu en çok ms kadar bekler; olmazsa vazgeçer
template <typename Op, typename Out>
HRESULT finish(Op* op, Out out, DWORD ms)
{
    ComPtr<IAsyncInfo> info;
    HRESULT hr = op->QueryInterface(IID_PPV_ARGS(info.GetAddressOf()));
    if (FAILED(hr))
        return hr;
    const ULONGLONG end = GetTickCount64() + ms;
    for (;;) {
        AsyncStatus st = AsyncStatus::Started;
        hr = info->get_Status(&st);
        if (FAILED(hr))
            return hr;
        if (st == AsyncStatus::Completed) {
            hr = op->GetResults(out);
            info->Close();
            return hr;
        }
        if (st != AsyncStatus::Started) {
            HRESULT why = E_FAIL;
            info->get_ErrorCode(&why);
            info->Close();
            return FAILED(why) ? why : E_ABORT;
        }
        if (GetTickCount64() > end) {
            info->Cancel();
            return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        }
        Sleep(5);
    }
}

class Players {
public:
    HRESULT open()
    {
        static const wchar_t name[] = L"Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager";
        HSTRING_HEADER head;
        HSTRING cls = nullptr;
        HRESULT hr = WindowsCreateStringReference(name, UINT32(std::size(name) - 1), &head, &cls);
        if (FAILED(hr))
            return hr;
        ComPtr<Wc::IGlobalSystemMediaTransportControlsSessionManagerStatics> make;
        hr = RoGetActivationFactory(cls, IID_PPV_ARGS(make.GetAddressOf()));
        if (FAILED(hr))
            return hr;
        ComPtr<Wf::IAsyncOperation<Wc::GlobalSystemMediaTransportControlsSessionManager*>> op;
        hr = make->RequestAsync(op.GetAddressOf());
        if (FAILED(hr))
            return hr;
        if (!op)
            return E_POINTER;
        hr = finish(op.Get(), m_manager.ReleaseAndGetAddressOf(), 3000);
        return FAILED(hr) ? hr : m_manager ? S_OK : E_POINTER;
    }
    HRESULT list(QVector<Audio::Track>* out)
    {
        std::vector<Session> all;
        const HRESULT hr = sessions(&all);
        if (FAILED(hr))
            return hr;
        for (const Session& s : all)
            out->append(describe(s.app, s.session.Get()));
        return S_OK;
    }
    bool command(const QString& app, bool play)
    {
        std::vector<Session> all;
        if (FAILED(sessions(&all)))
            return false;
        const auto same = [&](const Session& s) { return s.app == app; };
        const auto at = std::find_if(all.begin(), all.end(), same);
        if (at == all.end() || std::count_if(all.begin(), all.end(), same) != 1)
            return false;
        ComPtr<Wf::IAsyncOperation<bool>> op;
        const HRESULT hr = play ? at->session->TryPlayAsync(op.GetAddressOf()) : at->session->TryPauseAsync(op.GetAddressOf());
        boolean done = 0;
        return SUCCEEDED(hr) && op && SUCCEEDED(finish(op.Get(), &done, 3000)) && done;
    }
    void close() { m_manager.Reset(); }
    bool ready() const { return m_manager != nullptr; }

private:
    using ISession = Wc::IGlobalSystemMediaTransportControlsSession;
    struct Session {
        QString app;
        ComPtr<ISession> session;
    };

    HRESULT sessions(std::vector<Session>* out)
    {
        if (!m_manager)
            return E_POINTER;
        ComPtr<Wf::Collections::IVectorView<Wc::GlobalSystemMediaTransportControlsSession*>> view;
        HRESULT hr = m_manager->GetSessions(view.GetAddressOf());
        if (FAILED(hr))
            return hr;
        unsigned int n = 0;
        if (!view || FAILED(hr = view->get_Size(&n)))
            return FAILED(hr) ? hr : E_POINTER;
        for (unsigned int i = 0; i < n; ++i) {
            ComPtr<ISession> s;
            HSTRING id = nullptr;
            if (FAILED(view->GetAt(i, s.GetAddressOf())) || !s || FAILED(s->get_SourceAppUserModelId(&id)))
                continue; // o sırada kapandı
            UINT32 len = 0;
            const wchar_t* text = WindowsGetStringRawBuffer(id, &len);
            out->push_back({QString::fromWCharArray(text, int(len)).toLower(), s});
            WindowsDeleteString(id);
        }
        return S_OK;
    }
    static Audio::Track describe(const QString& app, ISession* s)
    {
        using Status = Wc::GlobalSystemMediaTransportControlsSessionPlaybackStatus;
        Audio::Track t;
        t.app = app;
        ComPtr<Wc::IGlobalSystemMediaTransportControlsSessionPlaybackInfo> info;
        Status st{};
        if (FAILED(s->GetPlaybackInfo(info.GetAddressOf())) || !info || FAILED(info->get_PlaybackStatus(&st)))
            return t;
        t.status = st == Status::GlobalSystemMediaTransportControlsSessionPlaybackStatus_Playing    ? Audio::Track::Status::Playing
                 : st == Status::GlobalSystemMediaTransportControlsSessionPlaybackStatus_Paused   ? Audio::Track::Status::Paused
                 : st == Status::GlobalSystemMediaTransportControlsSessionPlaybackStatus_Changing ? Audio::Track::Status::Changing
                                                                                                   : Audio::Track::Status::Other;
        ComPtr<Wf::IReference<Wm::MediaPlaybackType>> type; // çoğu çalar bildirir, bildirmeyende boştur
        Wm::MediaPlaybackType kind{};
        if (SUCCEEDED(info->get_PlaybackType(type.GetAddressOf())) && type && SUCCEEDED(type->get_Value(&kind)))
            t.kind = kind == Wm::MediaPlaybackType::MediaPlaybackType_Music ? Audio::Track::Kind::Music
                   : kind == Wm::MediaPlaybackType::MediaPlaybackType_Video ? Audio::Track::Kind::Video
                   : kind == Wm::MediaPlaybackType::MediaPlaybackType_Image ? Audio::Track::Kind::Image
                                                                            : Audio::Track::Kind::Unknown;
        ComPtr<Wc::IGlobalSystemMediaTransportControlsSessionPlaybackControls> can;
        boolean pause = 0, play = 0;
        if (SUCCEEDED(info->get_Controls(can.GetAddressOf())) && can) {
            t.canPause = SUCCEEDED(can->get_IsPauseEnabled(&pause)) && pause;
            t.canPlay = SUCCEEDED(can->get_IsPlayEnabled(&play)) && play;
        }
        ComPtr<Wc::IGlobalSystemMediaTransportControlsSessionTimelineProperties> line;
        Wf::TimeSpan at{};
        if (SUCCEEDED(s->GetTimelineProperties(line.GetAddressOf())) && line && SUCCEEDED(line->get_Position(&at)))
            t.at = std::max(0.0, double(at.Duration) * 1e-7);
        return t;
    }

    ComPtr<Wc::IGlobalSystemMediaTransportControlsSessionManager> m_manager;
};
#else
struct Players {
    HRESULT open() { return E_NOTIMPL; }
    HRESULT list(QVector<Audio::Track>*) { return E_NOTIMPL; }
    bool command(const QString&, bool) { return false; }
    void close() {}
    bool ready() const { return false; }
};
#endif

// ---- ses oturumları

class WinSource final : public AudioSource {
public:
    WinSource()
    {
        m_com = RoInitialize(RO_INIT_MULTITHREADED); // CoInitializeEx'i de kapsar
        if (SUCCEEDED(m_com))
            m_devicesHr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(m_devices.GetAddressOf()));
    }
    ~WinSource() override
    {
        m_meters.clear();
        m_devices.Reset();
        m_players.close();
        if (SUCCEEDED(m_com))
            RoUninitialize();
    }

    bool list(int needs, Audio::Now* out) override
    {
        if (needs & Audio::Mics)
            readConsent(&out->mics);
        if (FAILED(m_com))
            return false;
        if (needs & Audio::Tracks) {
            if (!m_players.ready() && m_tries > 0) {
                --m_tries; // bu Windows'ta yoksa boşuna uğraşma
                m_playersHr = m_players.open();
            }
            if (m_players.ready()) {
                m_playersHr = m_players.list(&out->tracks);
                out->tracksOk = SUCCEEDED(m_playersHr);
                if (out->tracksOk) {
                    m_tries = kTries;
                } else {
                    out->tracks.clear();
                    m_players.close();
                }
            }
        }
        if (!m_devices)
            return false;
        if (needs & Audio::Mics)
            readCapture(&out->mics);
        m_meters.clear();
        if (needs & Audio::Sounds)
            readSounds(out);
        return !(needs & Audio::Sounds) || m_outputs >= 0;
    }

    bool peaks(Audio::Now* now) override
    {
        for (Audio::Sound& s : now->sounds)
            s.peak = 0;
        for (const Meter& m : m_meters) {
            float v = 0;
            if (FAILED(m.meter->GetPeakValue(&v))) // AUDCLNT_E_DEVICE_INVALIDATED: kulaklık çıktı, aygıt değişti
                return false;
            if (!m.muted && m.sound < now->sounds.size())
                now->sounds[m.sound].peak = std::max(now->sounds[m.sound].peak, double(v));
        }
        return true;
    }

    bool command(const QString& app, bool play) override { return m_players.command(app, play); }

    QString status() const override
    {
        const auto hex = [](HRESULT hr) { return QString::number(quint32(hr), 16); };
        return QStringLiteral("com=%1 aygıtlar=%2 çıkış=%3 denetim=%4").arg(hex(m_com), hex(m_devicesHr)).arg(m_outputs).arg(hex(m_playersHr));
    }

private:
    struct Meter {
        ComPtr<IAudioMeterInformation> meter;
        qsizetype sound; // Now::sounds'daki yeri
        bool muted;
    };

    // Açık aygıtların her oturumu. Aygıtlar her seferinde baştan alınır: takılıp çıkarılan kendiliğinden doğru olur.
    // Hiç aygıt yoksa hiçbir şey çağrılmaz.
    template <typename Fn>
    int eachSession(EDataFlow flow, Fn fn)
    {
        ComPtr<IMMDeviceCollection> all;
        UINT n = 0;
        m_devicesHr = m_devices->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, all.GetAddressOf());
        if (FAILED(m_devicesHr) || !all || FAILED(m_devicesHr = all->GetCount(&n)))
            return -1;
        for (UINT i = 0; i < n; ++i) {
            ComPtr<IMMDevice> device;
            ComPtr<IAudioSessionManager2> manager;
            ComPtr<IAudioSessionEnumerator> list;
            int count = 0;
            if (FAILED(all->Item(i, device.GetAddressOf())) || !device)
                continue;
            const HRESULT hr = device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast<void**>(manager.GetAddressOf()));
            if (FAILED(hr) || !manager) {
                m_devicesHr = hr;
                continue;
            }
            if (FAILED(manager->GetSessionEnumerator(list.GetAddressOf())) || !list || FAILED(list->GetCount(&count)) || count == 0)
                continue;
            BOOL silent = FALSE; // hoparlör sessizde: çalan duyulmuyor
            ComPtr<IAudioEndpointVolume> volume;
            if (SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast<void**>(volume.GetAddressOf()))) && volume)
                volume->GetMute(&silent);
            for (int k = 0; k < count; ++k) {
                ComPtr<IAudioSessionControl> session;
                ComPtr<IAudioSessionControl2> more;
                AudioSessionState state = AudioSessionStateExpired;
                DWORD pid = 0;
                if (FAILED(list->GetSession(k, session.GetAddressOf())) || !session || FAILED(session->GetState(&state)) || state == AudioSessionStateExpired
                    || FAILED(session.As(&more)) || more->IsSystemSoundsSession() == S_OK)
                    continue;
                if (FAILED(more->GetProcessId(&pid)) || pid == GetCurrentProcessId())
                    continue; // kendi sesimiz sayılmaz
                fn(session.Get(), pid, state == AudioSessionStateActive, silent != FALSE);
            }
        }
        return int(n);
    }

    void readSounds(Audio::Now* out)
    {
        const int devices = eachSession(eRender, [&](IAudioSessionControl* session, DWORD pid, bool active, bool silent) {
            if (!active)
                return; // çalmayanın ne ölçüsü ne adı gerekir
            const QString program = programOf(pid);
            const auto at = std::find_if(out->sounds.begin(), out->sounds.end(), [&](const Audio::Sound& s) { return s.program == program; });
            const qsizetype i = at - out->sounds.begin();
            if (at == out->sounds.end())
                out->sounds.append(Audio::Sound{program, 0, true});
            BOOL muted = FALSE;
            ComPtr<ISimpleAudioVolume> volume;
            if (SUCCEEDED(session->QueryInterface(IID_PPV_ARGS(volume.GetAddressOf()))) && volume)
                volume->GetMute(&muted);
            Meter m{nullptr, i, silent || muted};
            if (SUCCEEDED(session->QueryInterface(IID_PPV_ARGS(m.meter.GetAddressOf()))) && m.meter)
                m_meters.push_back(m);
        });
        m_outputs = devices;
        out->soundsOk = devices >= 0;
        if (!peaks(out))
            out->soundsOk = false;
    }

    // Kayıtta görünmeyenler için: akışı açık bir mikrofon oturumu
    void readCapture(QVector<Audio::Mic>* out)
    {
        eachSession(eCapture, [&](IAudioSessionControl*, DWORD pid, bool active, bool) {
            const QString program = active ? programOf(pid) : QString();
            if (!program.isEmpty() && std::none_of(out->begin(), out->end(), [&](const Audio::Mic& m) { return m.program == program; }))
                out->append({program, -1});
        });
    }

    HRESULT m_com = E_FAIL, m_devicesHr = E_FAIL, m_playersHr = E_FAIL;
    ComPtr<IMMDeviceEnumerator> m_devices;
    std::vector<Meter> m_meters;
    Players m_players;
    static constexpr int kTries = 5;
    int m_tries = kTries, m_outputs = -1;
};

} // namespace

std::unique_ptr<AudioSource> AudioSource::open() { return std::make_unique<WinSource>(); }
