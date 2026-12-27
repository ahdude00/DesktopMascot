#pragma once

#include "Play.h"
#include "Shover.h"

#include <functional>
#include <memory>

// Pencere dizme ve gece huylarının oyunları. Yalnızca gösterirler; asıl iş huydadır.

// Pencereleri teker teker omzuyla (porsuk burnuyla) iter; pencereler Shover üzerinden onunla birlikte kayar. Üst sıraya
// makaslı bir platformla çıkar.
std::unique_ptr<Playground::Activity> makeArranging(Playground* pg, std::shared_ptr<Shover> shover);
double pushRoom(PetWindow& pet); // iterken pencerenin yanında kapladığı yer, mantıksal piksel

// Gece: esner, ipli lambayı çekip söndürür. Sabah: gerinir, güneşi doğurur. Işık değişirken switched bir kez çağrılır.
std::unique_ptr<Playground::Activity> makeLampOut(Playground* pg, std::function<void()> switched);
std::unique_ptr<Playground::Activity> makeSunUp(Playground* pg, std::function<void()> switched);
