#pragma once

#include <QString>
#include <QVector>
#include <memory>
#include <optional>

// Bilgisayarda hangi programın ses çıkardığını, hangi çaların çaldığını ve mikrofonun kullanılıp kullanılmadığını izler.
// Yalnızca yükseklik ölçülür: sesin kendisi, şarkının adı, konuşulan kişi okunmaz.
namespace Audio {

struct Sound {
    QString program;     // "spotify.exe", küçük harf; öğrenilemediyse boş
    double peak = 0;     // o anki yükseklik, 0..1
    bool active = false; // akışı açık; o an sessiz olabilir
};
struct Track { // Windows'un ortam denetimindeki bir çalar
    enum class Kind { Unknown, Music, Video, Image };
    enum class Status { Playing, Paused, Changing, Other };
    QString app; // uygulama kimliği, küçük harf: "spotify.exe", "spotifyab.spotifymusic_…"
    Status status = Status::Other;
    Kind kind = Kind::Unknown;
    bool canPause = false, canPlay = false;
    double at = -1; // şarkının kaçıncı saniyesinde; bilinmiyorsa eksi
};
struct Mic {
    QString program;  // yalnızca aynısı mı diye karşılaştırmak için; hiçbir yerde yazılmaz
    double secs = -1; // ne zamandır açık; bilinmiyorsa eksi
};
struct Now {
    double t = 0;                              // Audio::clock()
    bool soundsOk = false, tracksOk = false;   // okunabildi; okunamadıysa liste boştur
    QVector<Sound> sounds;                     // program başına bir tane; Gardi ve sistem sesleri yok
    QVector<Track> tracks;
    QVector<Mic> mics;
};

enum Need { Sounds = 1, Tracks = 2, Mics = 4 };

double clock(); // saniye, hiç geri gitmez

} // namespace Audio

// Windows'a dokunan yüz (AudioWin.cpp). Kurulduğu iş parçacığında kullanılır ve yıkılır.
class AudioSource {
public:
    static std::unique_ptr<AudioSource> open(); // hep dolu; okunamayan şey boş kalır
    virtual ~AudioSource() = default;
    virtual bool list(int needs, Audio::Now* out) = 0; // false: ses hizmeti yok, bir süre sonra yeniden açılmalı
    virtual bool peaks(Audio::Now* now) = 0;           // son listedekilerin yüksekliği; false: liste eskidi (aygıt çıktı)
    virtual bool command(const QString& app, bool play) = 0; // yalnızca o çalara; true: kabul etti
    virtual QString status() const { return {}; }      // --reflex-test için
};

// Bir huyun kulağı. Bütün kulakları tek bir iş parçacığı besler; dinleyen yoksa uyur.
class AudioWatch {
public:
    AudioWatch();
    ~AudioWatch();
    AudioWatch(const AudioWatch&) = delete;
    AudioWatch& operator=(const AudioWatch&) = delete;

    // needs: Audio::Need'lerin toplamı, 0 bırakır. every: yükseklik kaç saniyede bir okunsun; listeler hep ~2 saniyede bir
    void listen(int needs, double every = 2);
    QVector<Audio::Now> take(); // son çağrıdan beri okunanlar, eskiden yeniye

    // Çaları duraklatır/sürdürür. Komuttan hemen önce yeniden bakılır; durum beklenen gibi değilse hiçbir şey yapılmaz.
    void command(const QString& app, bool play);
    std::optional<bool> answer(); // komut bitince bir kez dolu

    static QString selfTest();

private:
    struct Hub;
    struct Ear;
    static const std::shared_ptr<Hub>& hub();
    static void run(const std::shared_ptr<Hub>& h);
    std::shared_ptr<Ear> m_ear;
    int m_needs = 0;
    double m_every = 0;
};
