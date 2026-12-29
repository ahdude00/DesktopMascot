#pragma once

#include "Mind.h"
#include "Play.h"
#include "Robot.h"
#include "Sound.h"

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

class PetWindow;
class Reflexes;
class ReflexCtx;

// Bir huy: bir şeyi fark eder, işi kendisi yapar, bunu oyuna çevirir. Her huy kendi dosyasındadır ve
// ReflexList.cpp'ye bir satırla eklenir. Ne zaman konuşup iş yapabileceğine, iznine ve ayarına Reflexes bakar.
class Reflex {
public:
    struct Action { // menüye ek satır; huy kapalıyken de görünür
        QString label;
        std::function<void()> run;
        bool enabled = true;
        QString group = {};    // doluysa bu adlı alt menüde durur
        bool ticked = false;   // yanında işaret
        QString icon = {};     // doluysa, kullanılabilirken Gardi'nin halkasında da durur
        QString brief = {};    // oradaki kısa adı
        QString what = {};     // iki huyun kısa adı aynı anda aynıysa onun yerine yazılır: "Pencereler"
        bool front = false;    // kendiliğinden yapılanların arasında değil, sağ tık menüsünün başında durur
        bool ring = false;     // yalnızca halkada; sağ tık menüsünde görünmez
    };

    virtual ~Reflex() = default;

    virtual QString id() const = 0;    // ayarlarda saklanır, değişmemeli: "dosya"
    virtual QString label() const = 0; // menü satırı: "İndirilenleri toplar"
    // İlk işten önce sorulacak cümle. Boşsa yalnızca seyreden bir huydur, izin istemez. Metin duruma göre değişebilir
    // ("14 dosya birikmiş, toplayayım mı?") ama bir huy hep dolu ya da hep boş döner.
    virtual QString asks() const { return {}; }
    virtual bool available() const { return true; } // bu bilgisayarda anlamı yoksa (pil yok) menüde görünmez

    // İzlemeyi başlatır/bırakır; yalnızca değişince çağrılır, başta kapalıdır. Kapalıyken hiçbir şeye bakılmaz.
    virtual void watch(bool on) = 0;
    // Açıkken her karede, tam ekranda da (durum güncel kalsın). Beklemez; ağır iş Job ile yapılır.
    virtual void tick(double dt, ReflexCtx& ctx) = 0;
    virtual bool working() const { return false; } // kapatılsa da bitene kadar tick almalı (süren taşıma, geri alma)

    virtual QList<Action> actions(ReflexCtx&) { return {}; }
    // Deneme menüsü: gerçek dosyaya/ayara dokunmadan sahte bir durum başlatır. Ardından 30 saniye tick alır (kapalıysa
    // bile), bütçe ve "şu an meşgul" sayılmaz.
    virtual void simulate(ReflexCtx&) {}
    // --reflex-test: tek seferlik okumanın özeti, tek satır. İzlemeden, doğrudan çağrılır; beklemesi sorun değildir.
    virtual QString selfTest() { return {}; }
};

// Huyun üstüne giydirdikleri ve hâli. Bir kez yazılır, değiştirilene ya da huy kapanana kadar geçerlidir.
struct ReflexLook {
    Wear wear;
    Cond cond;
    std::optional<Mood> mood; // sürekli ruh hâli; ancak kullanıcı "Sakin"i seçtiyse görünür
    int weight = 0;           // iki huy ayrı ruh hâli isterse büyük olan kazanır (pil 2, müzik 1)
};

// Huyun dış dünyası. Huy yaşadıkça geçerlidir: geri çağırmalar &ctx'i saklayabilir.
class ReflexCtx {
public:
    enum class Answer { Yes, No, Ignored, Dropped }; // Ignored: gördün, cevaplamadın. Dropped: araya başka şey girdi
    using Activity = Playground::Activity;

    // ---- iş
    // Bilgisayarda bir şeyi değiştirmeden hemen önce, işin varken her tick'te sor. true: izin var, an uygun ve sahne
    // birkaç saniye senin; hemen başla. false: bekle. İzin gerekiyorsa soruyu Reflexes sorar; işin kalkarsa sorma, soru
    // da kendiliğinden vazgeçilir.
    bool mayAct();

    // ---- söz. false dönerse SÖYLENMEDİ, sonraki tick'lerde yine dene.
    // Ortak bütçeden harcar. Bugün aynen söylenmiş söz tekrar söylenmez ama true döner; yeniden gereken uyarıda ve
    // kullanıcının istediği işin sonucunda again verilir: o zaman aynı söz de söylenir.
    bool offer(const QString& text, int ms = 4000, bool again = false);
    bool urgent(const QString& text, int ms = 7000); // bütçeye takılmaz: yalnızca gerçekten acil olan. Tekrarını sen önle
    void tell(const QString& text, int ms = 3000);   // menüden istediği bir şeyin cevabı: hemen, her zaman
    // Her seferinde sorulan soru (çöp). true: soruldu ve then bir kez çağrılacak; yalnızca Yes evet demektir.
    // now: kullanıcının az önce yaptığı bir işle ilgili (dosya verdi, kablo taktı); çalışıyor diye ertelenmez
    bool ask(const QString& question, const QString& yes, const QString& no, std::function<void(Answer)> then, bool now = false);

    // ---- oyun
    // İş canlandırmaya bağlı değildir: false dönerse (kenarda saklı, pencerenin üstünde…) canlandırma olmayacak demektir,
    // işi onsuz bitir. true dönerse after mutlaka bir kez çağrılır; whole=false: yarıda kesildi, kalan işi hemen tamamla.
    bool play(std::function<std::unique_ptr<Activity>(Playground*)> make, std::function<void(bool whole)> after = {});
    bool playing() const; // benim oyunum sürüyor

    // ---- ses, yüz, görünüm
    void sfx(Sound::Fx fx, double pitch = 1, double gain = 1); // çalışırken ve sessizde susar
    void feel(Mood m, double sec);                             // kısa süreli yüz
    ReflexLook& look() { return m_look; }
    // Kullanıcı ona bir iş verdi: uyuyorsa uyanır, oynuyorsa bırakır, saklandığı yerden çıkar
    void summon();
    // Kullanıcının cevabını beklerken her tick'te: sahne onundur, bu sırada kendi hâline dalmaz
    void hold();
    void clearBubble(); // sözü biter bitmez kapanır (yerine kart açılıyor); uyarı varsa o görünür
    void visiting(bool on); // öbür bilgisayarda: burada kimse yok diye uyumaya dönmez
    void absent(bool on); // ekranda değildir (misafirken gitmiş); hidden() da true olur
    void hush(bool on); // sürdükçe Gardi sessizdir (toplantı); kullanıcı "Konuş" derse bu seferlik geçersizdir

    // ---- durum
    bool free() const;       // sahne boş ve an uygun; küçük hareketler (pet().robot().wave…) bunun içinde
    bool quiet() const;      // sessiz
    bool hidden() const;     // tam ekran uygulama: Gardi görünmüyor
    bool asking() const;     // Claude'un izin kartı açık: başka kart onunla yarışmaz
    bool claude() const;     // Claude çalışıyor (Gardi masasının başında)
    bool fast() const;       // Deneme > Hızlı mod: beklemeleri kısalt
    double idle() const;     // son klavye/fare girdisinden beri saniye (yarım saniyede bir tazelenir)
    Mind::User user() const;
    QDateTime now() const;   // günle ilgili her şey için; testte ilerletilebilir
    PetWindow& pet();

private:
    friend class Reflexes;
    ReflexCtx(Reflexes& all, std::unique_ptr<Reflex> reflex)
        : m_all(all), m_reflex(std::move(reflex))
    {
    }

    Reflexes& m_all;
    std::unique_ptr<Reflex> m_reflex;
    bool m_on = false, m_granted = false;
    int m_asked = 0;     // izin sorusu kaç kez yanıtsız kaldı
    QDate m_askedOn;
    double m_want = 0;   // az önce izin istedi: bu kadar saniye daha geçerli
    int m_dropped = 0;   // sorusunun araya giren şeyler yüzünden kaç kez düştüğü
    QDateTime m_again;   // düşen sorudan sonra en erken
    ReflexLook m_look;
    bool m_hush = false, m_hushLifted = false;
};
