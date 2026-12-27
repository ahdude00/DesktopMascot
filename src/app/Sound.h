#pragma once

#include <QString>
#include <vector>

// Gardi'nin sesleri. Hiçbiri dosya değildir: her ses çalınacağı an küçük bir sentezleyiciyle
// üretilir ve her seferinde biraz farklı çıkar. Çalma, ihtiyaç olunca açılıp birkaç saniye sessizlikten
// sonra kapanan tek bir ses çıkışında karıştırılarak yapılır.
namespace Sound {

enum class Fx {
    Talk,    // konuşma balonu: R2 tarzı bip bop
    Laugh,   // kahkaha
    Giggle,  // kıkırdama
    Cry,     // ağlama, sonunda burun çekme
    Oh,      // şaşırma
    Dizzy,   // başı dönüyor
    Grumble, // kızgın homurtu
    Aww,     // sevgi
    Yawn,    // esneme
    Chirp,   // mutlu cıvıltı
    Hmm,     // merak
    Sigh,    // sıkılma
    Hi,      // selam
    Boing,   // zıplama
    Bop,     // yere iniş
    Bonk,    // sert iniş
    Alert,   // Claude bekliyor / izin / soru
    Done,    // Claude işini bitirdi
    Nag,     // ısrarlı uyarı
    Snore,   // horlama
    Twinkle, // rüya başlıyor
    Tada,    // teşekkürler
    Whee,    // pencereyle birlikte kayıyor
    Kick,    // topa vuruş
    Goal,    // gol: düdük ve tezahürat
    Pop,     // çiçek koparma
    Sprout,  // çiçek açması
    Slurp,   // kokteylden bir yudum
    Waves,   // dalga sesi
    Gull,    // martı
    Roar,    // tribün coşkusu: "duyamıyorum!" deyince kabaran uğultu ve alkış
    Whoosh,  // süpürgeyle hızla geçerken rüzgâr
    Crunch,  // kıtır kıtır yeme
    Burp,    // geğirme
    Sniff,   // koklama: iki kısa çekiş
    Sneeze,  // hapşırma: "ha… hapşu!"
    Count
};

constexpr int kVolumes = 3; // 0 kısık, 1 normal, 2 yüksek

void init(); // QApplication'dan sonra bir kez; ayarları okur
bool enabled();
void setEnabled(bool on);
int volume();
void setVolume(int level);

// Sesi çalar. Ses kapalıysa ya da aynı ses az önce çaldıysa false döner.
// pitch: perde çarpanı (1 normal), gain: ek ses düzeyi çarpanı.
bool play(Fx fx, double pitch = 1.0, double gain = 1.0);
void setPurr(double level); // mırlama: 0 sessiz .. 1 tam; sürekli çalar, yumuşakça açılıp kısılır

QString name(Fx fx); // menü ve test için Türkçe ad
QString status();    // hata ayıklama: ses aygıtı, biçim ve çıkışın durumu

// Test için: sesi verilen örnekleme hızında üretir (-1..1) ya da WAV olarak yazar.
std::vector<float> render(Fx fx, double pitch, int rate);
bool saveWav(const QString& path, const std::vector<float>& samples, int rate);

} // namespace Sound
