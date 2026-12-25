#pragma once

#include "Animal.h"

// Bal porsuğu: lacivert gövde, alnından kuyruğuna uzanan beyaz örtü. Kalın sesli, korkusuz, kazmayı sever.
class Badger final : public Animal {
public:
    QString id() const override { return QStringLiteral("porsuk"); }
    QString name() const override { return QStringLiteral("Porsuk"); }
    QString hello() const override;
    QStringList jokes() const override;
    QStringList petLines() const override;
    QStringList hatchLines() const override;
    Sculpt::Part egg() const override { return Sculpt::Part::PawEgg; }
    std::optional<Sound::Fx> moodSound(Mood m) const override;
    double voice(Sound::Fx fx) const override;

protected:
    const AnimalShape& shape() const override;
};
