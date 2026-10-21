#include "Robot.h"

#include <functional>

namespace {

std::vector<MoodDef> buildMoods()
{
    std::vector<MoodDef> v;
    auto add = [&v](Mood m, const char* key, const char* label, const std::function<void(FaceParams&)>& fn,
                    EyeShape shape = EyeShape::Rect, QChar glyph = {}, Emit emitter = Emit::None, bool noBlink = false) {
        MoodDef d;
        d.mood = m;
        d.key = key;
        d.label = QString::fromUtf8(label);
        fn(d.p);
        d.shape = shape;
        d.glyph = glyph;
        d.emitter = emitter;
        d.noBlink = noBlink;
        v.push_back(d);
    };

    // Sıra Mood enum'u ile aynı olmalı.
    add(Mood::Calm, "sakin", "Sakin", [](FaceParams&) {});
    add(Mood::Happy, "mutlu", "Mutlu", [](FaceParams& p) {
        p.L.lidB = p.R.lidB = .38;
        p.L.curve = p.R.curve = 1;
        p.mouthCurve = 1; p.mouthW = 13; p.blush = .6;
        p.armL = p.armR = 28; p.bob = 1.5;
    });
    add(Mood::Love, "sevgi", "Sevgi", [](FaceParams& p) {
        p.eyeCol = {255, 122, 178}; p.blush = 1; p.mouthCurve = .9; p.tilt = 7;
        p.armL = p.armR = 18;
    }, EyeShape::Heart, {}, Emit::Heart);
    add(Mood::Laugh, "kahkaha", "Kahkaha", [](FaceParams& p) {
        p.mouthOpen = .85; p.mouthCurve = 1; p.blush = .55;
        p.armL = p.armR = 42; p.jiggle = 1;
    }, EyeShape::Squeeze);
    add(Mood::Wink, "sakaci", "Şakacı", [](FaceParams& p) {
        p.R.lidB = .38; p.R.curve = 1; p.L.s = 1.06;
        p.mouthCurve = .9; p.mouthW = 12; p.tilt = -8; p.blush = .3;
    });
    add(Mood::Curious, "merak", "Meraklı", [](FaceParams& p) {
        p.L.s = 1.12;
        p.R.lidT = .3; p.R.slant = .25; p.R.s = .92;
        p.mouthCurve = 0; p.mouthW = 6; p.tilt = -12;
        p.lookX = .6; p.lookY = -.5; p.lookLock = .8; p.glyphA = 1;
    }, EyeShape::Rect, QChar('?'));
    add(Mood::Surprised, "saskin", "Şaşkın", [](FaceParams& p) {
        p.eyeW = 30; p.eyeH = 38; p.eyeR = 1; p.L.s = p.R.s = 1.12;
        p.mouthOpen = .65; p.mouthCurve = 0; p.armL = p.armR = 38; p.glyphA = 1;
    }, EyeShape::Rect, QChar('!'));
    add(Mood::Alert, "dikkat", "Dikkat", [](FaceParams& p) {
        p.eyeCol = {255, 196, 77}; p.eyeH = 38; p.mouthCurve = .15;
        p.armL = p.armR = 20; p.glyphA = 1; p.lookY = -.1; p.lookLock = .5;
    }, EyeShape::Rect, QChar('!'));
    add(Mood::Angry, "kizgin", "Kızgın", [](FaceParams& p) {
        p.L.lidT = p.R.lidT = .34; p.L.slant = p.R.slant = 1;
        p.eyeCol = {255, 104, 72}; p.tint = 1; p.mouthCurve = -.8; p.mouthW = 10;
        p.armL = p.armR = 4; p.jiggle = .6;
    });
    add(Mood::Sad, "uzgun", "Üzgün", [](FaceParams& p) {
        p.L.lidT = p.R.lidT = .26; p.L.slant = p.R.slant = -1;
        p.eyeH = 30; p.eyeCol = {125, 192, 255}; p.mouthCurve = -1; p.mouthW = 9;
        p.armL = p.armR = 2; p.lookY = .55; p.lookLock = .7; p.dim = .15; p.bob = .7;
    }, EyeShape::Rect, {}, Emit::Tear);
    add(Mood::Bored, "sikilmis", "Sıkılmış", [](FaceParams& p) {
        p.L.lidT = p.R.lidT = .5; p.mouthCurve = 0; p.mouthW = 8;
        p.lookX = -.85; p.lookY = .15; p.lookLock = .85; p.tilt = -5; p.bob = .5;
    });
    add(Mood::Sleepy, "uykulu", "Uykulu", [](FaceParams& p) {
        p.L.lidT = p.R.lidT = .56; p.L.slant = p.R.slant = -.35;
        p.tilt = 9; p.mouthOpen = .15; p.mouthCurve = 0; p.dim = .25; p.bob = .6;
        p.lookY = .3; p.lookLock = .5;
    }, EyeShape::Rect, {}, Emit::Z);
    add(Mood::Asleep, "uyuyor", "Uyuyor", [](FaceParams& p) {
        p.L.sy = p.R.sy = .09; p.tilt = 13; p.mouthCurve = .1; p.mouthW = 6; p.mouthA = .5;
        p.dim = .5; p.bob = 1.6; p.breath = 1.1; p.lookY = .4; p.lookLock = 1;
        p.armL = p.armR = 3;
    }, EyeShape::Rect, {}, Emit::Z, true);
    add(Mood::Dizzy, "sersem", "Başı dönmüş", [](FaceParams& p) {
        p.mouthCurve = -.3; p.mouthOpen = .3; p.armL = 34; p.armR = 30; p.wobble = 1; p.lookLock = 1;
    }, EyeShape::Spiral);
    return v;
}

} // namespace

const MoodDef& moodDef(Mood m)
{
    static const std::vector<MoodDef> table = buildMoods();
    return table[static_cast<size_t>(m)];
}

std::optional<Mood> moodFromKey(const QString& key)
{
    for (int i = 0; i < int(Mood::Count); ++i) {
        if (key == QLatin1String(moodDef(Mood(i)).key))
            return Mood(i);
    }
    return std::nullopt;
}
