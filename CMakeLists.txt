cmake_minimum_required(VERSION 3.21)
project(myGuard VERSION 0.1.0 LANGUAGES CXX)

# Yayın alırken etiketten gelir: -DGARDI_VERSION=1.2.3 (ya da 1.2.3-beta1)
if(NOT GARDI_VERSION)
    set(GARDI_VERSION ${PROJECT_VERSION})
endif()
string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+" GARDI_VERSION_NUMBER "${GARDI_VERSION}")
if(NOT GARDI_VERSION_NUMBER)
    message(FATAL_ERROR "GARDI_VERSION 1.2.3 biciminde olmali: ${GARDI_VERSION}")
endif()
string(REPLACE "." "," GARDI_VERSION_COMMAS "${GARDI_VERSION_NUMBER},0")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

if(MSVC)
    add_compile_options(/utf-8 /W3)
endif()
add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network Multimedia)
qt_standard_project_setup()

# Öbür bilgisayarla bağlantı: ayrı repo, submodule. Karsilayici.exe de oradan çıkar, Gardi'nin yanında durur.
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/gardi-link/CMakeLists.txt")
    message(FATAL_ERROR "gardi-link klasoru bos. Once sunu calistir: git submodule update --init")
endif()
option(GARDI_LINK_KARSILAYICI "" ${WIN32})
add_subdirectory(gardi-link EXCLUDE_FROM_ALL)

# Gardi: masaüstü robotu
add_executable(Gardi WIN32
    src/app/main.cpp
    src/app/Util.h
    src/app/Robot.h src/app/Robot.cpp
    src/app/Moods.cpp
    src/app/PaintKit.h
    src/app/Character.h src/app/Character.cpp
    src/app/Animal.h src/app/Animal.cpp
    src/app/Badger.h src/app/Badger.cpp
    src/app/Sculpt.h src/app/Sculpt.cpp
    src/app/PetWindow.h src/app/PetWindow.cpp
    src/app/Bubble.h src/app/Bubble.cpp
    src/app/Ring.h src/app/Ring.cpp
    src/app/AskCard.h src/app/AskCard.cpp
    src/app/BedWindow.h src/app/BedWindow.cpp
    src/app/Dreams.h src/app/Dreams.cpp
    src/app/Sound.h src/app/Sound.cpp
    src/app/Play.h src/app/PlayCore.h src/app/Play.cpp src/app/SnowPlay.cpp src/app/AnimalPlay.cpp src/app/EggPlay.cpp
    src/app/Brain.h src/app/Brain.cpp
    src/app/Mind.h src/app/Mind.cpp
    src/app/Reflex.h src/app/Reflexes.h src/app/Reflexes.cpp src/app/ReflexList.cpp src/app/Job.h
    src/app/AudioWatch.h src/app/AudioWatch.cpp src/app/AudioWin.cpp src/app/Music.h src/app/Music.cpp
    src/app/MusicReflex.cpp src/app/MeetingReflex.cpp src/app/Dance.h src/app/DancePlay.cpp
    src/app/TypingReflex.cpp
    src/app/Health.h src/app/Health.cpp src/app/HealthWin.cpp src/app/HealthPlay.h src/app/HealthPlay.cpp
    src/app/PowerReflex.cpp src/app/LoadReflex.cpp src/app/NetReflex.cpp
    src/app/DeskSys.h src/app/DeskWin.cpp src/app/Layout.h src/app/Layout.cpp src/app/Shover.h src/app/Shover.cpp
    src/app/DeskPlay.h src/app/DeskPlay.cpp src/app/WindowsReflex.cpp src/app/Night.h src/app/Night.cpp src/app/NightReflex.cpp
    src/app/Pomodoro.h
    src/app/FileSys.h src/app/FilesWin.cpp src/app/Tidy.h src/app/Tidy.cpp
    src/app/Sorting.h src/app/Sorting.cpp src/app/SortRules.h src/app/SortRules.cpp src/app/Photo.h src/app/Photo.cpp
    src/app/DiskScan.h src/app/DiskScan.cpp src/app/FilesPlay.h src/app/FilesPlay.cpp
    src/app/DiskCard.h src/app/DiskCard.cpp src/app/FilesReflex.cpp src/app/DiskReflex.cpp
    src/app/Drives.h src/app/DrivesWin.cpp src/app/Trash.cpp src/app/TrashReflex.cpp src/app/UsbReflex.cpp
    src/app/DrivePlay.h src/app/DrivePlay.cpp src/app/PlayStage.h src/app/PaperKit.h
    src/app/Sorting.h src/app/SortReflex.cpp src/app/PlanCard.h src/app/PlanCard.cpp src/app/CardKit.h src/app/SortPlay.h src/app/SortPlay.cpp
    src/app/LinkCard.h src/app/LinkCard.cpp src/app/LinkPlay.h src/app/LinkPlay.cpp src/app/LinkReflex.cpp src/app/Guest.h src/app/Guest.cpp src/app/GuestReflex.cpp src/app/Helm.h src/app/Helm.cpp
    src/app/ScreenView.h src/app/ScreenView.cpp
    src/app/Tree.h src/app/Tree.cpp
    src/app/Snow.h src/app/Snow.cpp
    src/app/Arrange.h src/app/Arrange.cpp
    src/app/ClaudeSetup.h src/app/ClaudeSetup.cpp
    src/app/BrainInbox.cpp src/app/Inbox.h src/app/Inbox.cpp src/app/InboxWin.cpp
    src/app/SnowPaint.h src/app/SnowPaint.cpp
    src/app/DesktopIcons.h src/app/DesktopIcons.cpp
    src/app/Festive.h src/app/Festive.cpp
    src/app/ClaudeBridge.h src/app/ClaudeBridge.cpp
    src/app/WinSys.h src/app/WinSys.cpp
    src/app/WindowShaker.h src/app/WindowShaker.cpp
    src/app/Wordle.h src/app/Wordle.cpp
)
if(WIN32)
    configure_file(src/app/gardi.rc.in gardi.rc @ONLY)
    target_sources(Gardi PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/gardi.rc)
endif()
target_link_libraries(Gardi PRIVATE gardi_link Qt6::Widgets Qt6::Network Qt6::Multimedia user32 shell32 ole32 oleaut32 uuid dwmapi advapi32 shcore runtimeobject
                      iphlpapi powrprof psapi version)

if(TARGET Karsilayici) # Gardi'yi derleyen onu da derlesin
    add_dependencies(Gardi Karsilayici GardiKumanda)
endif()

# gardi-notify: Claude Code hook'larının çağırdığı, Qt'siz küçük istemci
add_executable(gardi-notify src/notify/main.cpp src/notify/Payload.h)

# Qt DLL'lerini exe'nin yanına kopyala
find_program(WINDEPLOYQT windeployqt HINTS "${Qt6_DIR}/../../../bin")
if(WINDEPLOYQT)
    add_custom_command(TARGET Gardi POST_BUILD
        COMMAND "${WINDEPLOYQT}" --no-translations --no-system-d3d-compiler --no-opengl-sw
                --no-compiler-runtime $<IF:$<CONFIG:Debug>,--debug,--release> "$<TARGET_FILE:Gardi>"
        COMMENT "windeployqt")
endif()
