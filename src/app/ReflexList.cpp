#include "Guest.h"
#include "Reflexes.h"

// Bütün huylar; menüdeki sıraları da budur. Her huyun dosyası bir makeXxx() verir: burada bir bildirim, aşağıda bir satır.
//   std::unique_ptr<Reflex> makeXxx();
std::unique_ptr<Reflex> makeGuest();
std::unique_ptr<Reflex> makeSorter();
std::unique_ptr<Reflex> makeLink();
std::unique_ptr<Reflex> makeFiles();
std::unique_ptr<Reflex> makeArrived();
std::unique_ptr<Reflex> makeDisk();
std::unique_ptr<Reflex> makeMusic();
std::unique_ptr<Reflex> makePause();
std::unique_ptr<Reflex> makeMeeting();
std::unique_ptr<Reflex> makeTyping();
std::unique_ptr<Reflex> makeTrash();
std::unique_ptr<Reflex> makeUsb();
std::unique_ptr<Reflex> makePower();
std::unique_ptr<Reflex> makeLoad();
std::unique_ptr<Reflex> makeNet();
std::unique_ptr<Reflex> makeWindows();
std::unique_ptr<Reflex> makeNight();
std::unique_ptr<Reflex> makePajamas();

std::vector<std::unique_ptr<Reflex>> allReflexes()
{
    std::vector<std::unique_ptr<Reflex>> all;
    if (Guest::active()) { // başkasının bilgisayarında kendiliğinden hiçbir şeye karışmaz
        all.push_back(makeGuest());
        return all;
    }
    all.push_back(makeSorter());
    all.push_back(makeLink());
    all.push_back(makeFiles());
    all.push_back(makeArrived());
    all.push_back(makeDisk());
    all.push_back(makeMusic());
    all.push_back(makePause());
    all.push_back(makeMeeting());
    all.push_back(makeTyping());
    all.push_back(makeTrash());
    all.push_back(makeUsb());
    all.push_back(makePower());
    all.push_back(makeLoad());
    all.push_back(makeNet());
    all.push_back(makeWindows());
    all.push_back(makeNight());
    all.push_back(makePajamas());
    return all;
}
