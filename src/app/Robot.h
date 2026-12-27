#pragma once

#include <QChar>
#include <QColor>
#include <QPixmap>
#include <QPointF>
#include <QString>
#include <optional>
#include <vector>

class QPainter;
class QPainterPath;
class Character;

struct RGB {
    double r = 0, g = 0, b = 0;
    QColor toColor(double alpha = 1.0) const;
};
RGB mix(const RGB& a, const RGB& b, double k);

struct EyeParams {
    double lidT = 0, lidB = 0, curve = 0, slant = 0, s = 1, sy = 1;
};

// Yüzün ve duruşun tüm sürekli parametreleri. Duygular bu yapının hedef değerleridir;
// Robot her karede mevcut değerleri hedefe doğru yumuşakça yaklaştırır.
struct FaceParams {
    double eyeW = 24, eyeH = 34, eyeR = .5;
    EyeParams L, R;
    double mouthCurve = .25, mouthOpen = 0, mouthW = 11, mouthA = .9;
    double blush = 0, tilt = 0, armL = 8, armR = 8;
    RGB eyeCol{95, 243, 231};
    double tint = 0;
    RGB tintCol{255, 70, 50};
    double dim = 0, lookX = 0, lookY = 0, lookLock = 0;
    double bob = 1, breath = 2.2, jiggle = 0, wobble = 0, glyphA = 0;
};
void approach(FaceParams& p, const FaceParams& target, double k);

enum class Mood { Calm, Happy, Love, Laugh, Wink, Curious, Surprised, Alert, Angry, Sad, Bored, Sleepy, Asleep, Dizzy, Count };
enum class EyeShape { Rect, Heart, Spiral, Squeeze };
enum class Emit { None, Z, Heart, Tear };
enum class Held { None, Cocktail, Flowers, Coffee, Broom, Snowball }; // elinde tuttuğu şey

struct MoodDef {
    Mood mood = Mood::Calm;
    const char* key = "";
    QString label;
    FaceParams p;
    EyeShape shape = EyeShape::Rect;
    QChar glyph;
    Emit emitter = Emit::None;
    bool noBlink = false;
};
const MoodDef& moodDef(Mood m);
std::optional<Mood> moodFromKey(const QString& key);

// Üstüne giydikleri ve hâli. Huylar hedefi verir (wearTo, condTo), Robot yumuşakça yaklaştırır; hepsi 0..1.
struct Wear {
    double phones = 0, nightcap = 0, party = 0; // kulaklık, gece başlığı, parti şapkası
    double cap = 0;                             // kazandığı/seçilen şapka
    int capKind = 0;                            // hangisi; numaralarını çizen belirler
    int capRank = 0;                            // 1: elle seçti, Noel şapkasının önüne geçer; 2: yeni kazanıyor, hepsinin
    double glasses = 0;
    int glassKind = 0;
};
struct Cond {
    double hunger = 0, sweat = 0, bloat = 0, tiptoe = 0; // acıkma, terleme, şişme, parmak ucunda durma
};
// Başında aynı anda tek şey durur
enum class Head { Bare, Witch, Party, Phones, Nightcap, Santa, Cap };

struct Particle { // z, kalp ya da gözyaşı
    Emit type;
    double x, y, vx, vy, life, max, size;
    int side;
};

// Dört ayaklıların kendi hareketleri; hepsi yumuşakça değişir (Animal::live)
struct Beast {
    double turn = -1, turnTo = -1; // -1 sola, 1 sağa bakıyor; dönerken aradan geçer
    double sit = 0, rest = 0;      // oturuyor, yatıyor
    double low = 0;                // başı önde (yürürken)
    double back = 0;               // başını çevirip arkasına bakıyor
    double gallop = 0, dig = 0, climb = 0, wag = 0, wagPh = 0;
    double idleT = 0, behindT = 0;
    // Hayvana özgü hareketler, 0..1
    double bend = 0, spin = 0;     // top gibi kıvrılır, döner (derece)
    double flat = 0, dance = 0;    // karnının üstünde kayar; kamburunu çıkarıp yan yan zıplar
    double curl = 0;               // yatağında halka olmuş
    double stand = 0, standT = 0;  // arka ayaklarının üstünde etrafı kollar; T: kalan saniye
    double wave = 0, shakeT = 0;   // silkelenir
    double fluff = 0, kickBack = 0; // kuyruğu kabarır; kazdığını arka ayaklarıyla savurur
};

// Karakterin bir kareyi çizerken baktığı anlık durum
struct Look {
    const FaceParams& f;
    double t;       // saniye; kendi kendine salınan şeyler için
    QPointF gaze;   // baktığı yön, -1..1
    double blink;   // 0 açık .. 1 kapalı
    EyeShape eyeL, eyeR;
    double antenna; // yayın açısı, radyan; anten, kuyruk, ponpon gibi sallananlar için
    RGB led;        // bildirim ışığı ve parlaklığı
    double ledOn;
    double santa, shades; // santa: başka bir şey örtüyorsa 0
    const Wear& wear;     // başındakilerden yalnızca biri görünür; ötekiler kendiliğinden 0'a iner
    const Cond& cond;
    const std::vector<Particle>& particles;
};

// Masaüstündeki karakterin kuklası: duygu parametreleri, göz kırpma, bakış, anten yayı, ezilme-uzama ve çizim.
// Görünümünü ve kişiliğini Character verir; duruş ve hareketler bütün karakterlerde ortaktır.
// Koordinatlar ayak ortası (0,0) olan yerel birimlerdedir; robot yaklaşık 235 birim boyundadır.
class Robot {
public:
    explicit Robot(Mood mood = Mood::Calm);

    void setCharacter(const Character& c); // c program boyunca yaşamalı
    const Character& character() const { return *m_char; }

    void setMood(Mood mood, bool instant = false);
    Mood mood() const { return m_mood; }

    void update(double dt);
    void paint(QPainter& p, QPointF feet, double S) const;
    void aim(QPointF target, QPointF head, bool active, double dt);
    void lookDir(double x, double y) { m_lookIn = {x, y}; }
    void wave(double sec) { m_waveT = sec; }
    void squashImpulse(double v) { m_sqV += v; }
    void antennaKick(double v) { m_antV += v; }

    static QPixmap renderIcon(int size, const Character& c, bool santaHat = false);

    // Tutan elin ucu, ayak ortasına göre ve ölçeksiz (grabSide tarafındaki el)
    QPointF handLocal() const;

    // Sahibi (PetWindow) tarafından her karede ayarlanan fiziksel girdiler
    double ax = 0, stretch = 0, air = 0, walking = 0, walkPh = 0, lean = 0;
    double grab = 0;  // 0..1: bir kolunu kaldırıp imleci tutuyor
    double pet = 0;   // 0..1: başı okşanıyor; gözlerini kısar, kızarır, başını ele sürter
    int grabSide = 1; // tutan kol: -1 sol, 1 sağ
    bool fx = true;   // parçacıklar (z, kalp) çizilsin mi; yataktayken onları yatak çizer
    Held held = Held::None;
    int heldSide = 1;            // hangi eli: 1 sağ, -1 sol; armPose da o kolu oynatır
    std::vector<QColor> bouquet; // Held::Flowers iken buketteki çiçeklerin renkleri
    double armPose = 0;          // 0..1: sağ kol armAngle açısına gelir (0 aşağı, 90 yana, 180 yukarı)
    double armAngle = 60;
    bool armBoth = false;        // armPose iki kolu birden oynatır
    double kick = 0;             // 0..1: kickSide tarafındaki ayağını kaldırıp ileri savurur
    int kickSide = 1;
    double shades = 0;           // 0..1: güneş gözlüğü yukarıdan iner
    double earCup = 0;           // 0..1: kolları uzayıp iki elini kulaklarına götürür (Icardi sevinci)
    double desk = 0;             // 0..1: önünde küçük bir masa ve dizüstü bilgisayar, yazı yazar
    double deskGaze = 0;         // 0..1: gözleri ekranda (başını kaldırınca 0)
    double gape = 0;             // 0..1: ağzını açar (yerken, geğirirken, hapşırırken)
    double hug = 0;              // 0..1: iki kolunu önünde toplar (kucağındakini tutar)
    double drum = 0;             // 0..1: önünde küçük davullar; sen yazdıkça tıkırdatır
    void tap(int side) { m_tap[side > 0] = 1; }
    double tapping(int side) const { return m_tap[side > 0]; } // eli havada 1 .. davulun üstünde 0
    double santa = 0;            // 0..1: yılbaşı şapkası; ponponu bildirim ışığını taşır
    double hat = 0;              // 0..1: cadı şapkası (süpürgeyle uçarken) zıplayarak belirir
    Wear wear, wearTo;           // şu anki ve hedef; hedefi Reflexes her karede yazar
    Cond cond, condTo;
    int heading = 0;             // yürüdüğü yön; 0 duruyor
    double run = 1;              // hızı, yürüyüşün katı
    bool climbing = false, lying = false; // pencereye tutunuyor, yatakta yatıyor
    bool sitting = false, digging = false; // oyun istedi
    Beast beast;
    RGB led{95, 243, 231};
    double ledTarget = 0;

    Look look() const;
    Head head() const; // başında ne durmalı

private:
    double santaNow() const; // örten şey geldikçe iner
    double blinkAmount() const;
    void armAngles(double& aL, double& aR) const;
    void spawn(Emit type);
    void paintFeet(QPainter& p, const Look& v, double liftL, double liftR) const;
    void paintArm(QPainter& p, const Look& v, int side, double angle, double len) const;
    void paintFx(QPainter& p) const;
    void paintHeld(QPainter& p, QPointF hand) const;
    void paintHat(QPainter& p) const;
    void paintDesk(QPainter& p) const;
    double gathered() const;
    double shoulderX() const; // şişince kolları açılır

    const Character* m_char;
    Mood m_mood = Mood::Calm;
    FaceParams m_p, m_target;
    double m_time = 0;
    EyeShape m_shapeL = EyeShape::Rect, m_shapeR = EyeShape::Rect;
    std::optional<EyeShape> m_pendShape;
    QChar m_glyph;
    double m_blinkPh = -1, m_nextBlink = 2;
    bool m_dbl = false;
    QPointF m_look, m_lookIn;
    double m_sacT = 0;
    double m_antA = 0, m_antV = 0, m_sq = 0, m_sqV = 0, m_waveT = 0;
    double m_ledOn = 0, m_emitT = 0;
    double m_tap[2] = {0, 0};
    double m_bare = 0;         // yeni şapkası gelirken başındakileri çıkarır
    mutable double m_res = 0;  // en son çizildiği ölçek; giysiler görünmeden önce ona göre yontulur
    std::vector<Particle> m_parts;
};
