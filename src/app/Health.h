#pragma once

#include <QHash>
#include <QString>
#include <QVector>
#include <QtGlobal>
#include <optional>

// Bilgisayarın hâli: pil, işlemci ve bellek yükü, internet. Sayıları HealthWin.cpp okur; ne anlama geldiklerine
// aşağıdaki sınıflar (Health.cpp) karar verir. Onlar saat bilmez, zamanı okumanın yanında alır: testte ilerletilebilir.
namespace Health {

double clock(); // saniye; hiç geri gitmez, bilgisayar uyurken de ilerler

struct Battery {
    bool ok = false;      // okunabildi; değilse ötekilere bakılmaz
    bool present = false; // bilgisayarın kendi pili var (kesintisiz güç kaynağı sayılmaz)
    bool plugged = false;
    int percent = -1;     // bilinmiyorsa -1
};
Battery battery();

struct Load { // açılıştan beri biriken işlemci süreleri: bütün çekirdeklerin toplamı, saniye
    bool ok = false;
    double total = 0, idle = 0, own = 0; // own: Gardi'nin harcadığı
    int memory = -1;                     // kullanılan bellek, yüzde
    qint64 memorySize = 0;
    QString front;                       // öndeki program, istendiyse: "chrome.exe"
};
Load load(bool front);

struct Program {
    quint32 pid = 0;
    quint64 born = 0;  // pid'ler yeniden kullanılır, ikisi birlikte tektir
    QString name;      // "chrome.exe", küçük harf
    double cpu = 0;    // harcadığı işlemci süresi, saniye
    qint64 memory = 0; // yalnızca onun tuttuğu bellek
};
QVector<Program> programs(); // yalnızca bakılabilenler: Windows'un kendi hizmetleri çoğunlukla dışarıda kalır

struct Detail {
    QString title;     // dosyanın kendi açıklaması: "Google Chrome"
    bool game = false; // oyun mağazasının klasöründe
};
Detail detail(quint32 pid, quint64 born);
bool openTaskManager();

struct Net {
    bool ok = false;       // Windows'un ağ listesi okunabildi
    bool internet = false; // Windows'a göre internet var
    bool link = false;     // dışarı çıkabilecek bir bağlantı (ağ geçidi, telefon ağı, çevirmeli) var
    quint64 adapters = 0;  // bağlı bağdaştırıcıların özeti; yalnızca değişti mi diye
    quint64 received = 0;  // gerçek bağdaştırıcılara gelen bayt
};
Net net(); // dışarıya hiçbir şey göndermez

// ---------------------------------------------------------------- kararlar

class PowerSense {
public:
    enum class News { None, Hungry, Starving, Fed, Full };

    void clear() { *this = {}; }
    void feed(const Battery& b, double t);

    News news() const;     // söylenmeyi bekleyen; durum geçerse kendiliğinden kalkar
    void told(News n);
    int warned() const { return m_warned; } // bu boşalmada en son hangi eşikte uyardı: 0, 20, 10
    void restore(int warned) { m_warned = warned; }

    double hunger() const; // 0..1
    int percent() const { return m_percent; }

private:
    std::optional<bool> m_plugged; // birkaç saniyedir değişmeyen durum
    bool m_raw = false, m_low = false;
    int m_percent = -1, m_warned = 0;
    double m_t = -1, m_rawT = 0, m_lowT = 0, m_fullT = 0; // son okuma; durumun, düşüklüğün, doluluğun kaç saniyedir sürdüğü
    double m_fedAt = -1, m_ateAt = -1;                    // fişe takıldığı ve en son yediği an
};

class LoadSense {
public:
    enum class Why { None, Cpu, Memory };

    void clear() { *this = {}; }
    void feed(const Load& l, double t);

    Why why() const { return m_why; }  // terletiyorsa neden
    double sweat() const;              // 0..1
    double hotFor() const;             // saniye
    double busy() const { return m_busy; }
    double every() const;              // sonraki okuma kaç saniye sonra
    bool wantsFront() const { return m_busyT > 60 || m_why != Why::None; }
    double wantsPrograms() const;      // program listesi kaç saniyede bir okunsun; 0: gerekmez

    // Listeyi verir; sonra aşağıdakiler son iki listenin arasını anlatır
    void programs(QVector<Program> list, double t);
    std::optional<Program> culprit() const; // yükün belli başlı sorumlusu; emin değilse yok
    std::optional<Program> stuck() const;   // arkada, dakikalardır tek çekirdeği dolduran

    static bool known(const QString& name);     // ağır çalışması olağan (derleyici, video, sanal makine) ya da Windows'un kendisi
    static QString friendly(const QString& name, const QString& title); // "Chrome"

private:
    bool inFront(const QString& name, double within) const;

    std::optional<Load> m_last;
    double m_t = -1, m_busy = 0, m_cores = 0;
    double m_cpuT = 0, m_coolT = 0, m_memT = 0;    // ne zamandır yoğun, sakin, bellek dolu
    double m_busyT = 0;                            // en az bir çekirdek ne zamandır dolu
    Why m_why = Why::None;
    qint64 m_memorySize = 0;
    QHash<QString, double> m_front;                // program -> önde en son görüldüğü an
    QVector<Program> m_list, m_used;               // m_used: son aralıkta harcadıkları
    QHash<quint64, double> m_full;                 // süreç -> tek çekirdeği kaç saniyedir dolduruyor
    double m_listT = -1, m_span = 0;
};

class NetSense {
public:
    void clear() { *this = {}; }
    void feed(const Net& n, double t);

    bool gone() const { return m_gone; }          // koptu: kesin ve sürüyor
    bool online() const { return m_onT >= 4; }    // var; bir görünüp bir kaybolmuyor
    bool cable() const { return m_noLinkT > 0; }  // bağlantının kendisi yok (yoksa modem dışarı çıkamıyor)
    double every() const { return m_offT > 0 || m_gone ? 3 : 12; }

private:
    std::optional<Net> m_last;
    quint64 m_adapters = 0; // internet varken bağlı olanlar
    double m_t = -1, m_onT = 0, m_offT = 0, m_noLinkT = 0, m_stillT = 0;
    bool m_had = false, m_gone = false;
};

} // namespace Health
