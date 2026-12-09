cmake_minimum_required(VERSION 3.16)

project(Linux2Phone
    VERSION 0.1.0
    DESCRIPTION "Transmit Linux audio to Android devices"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Quick QuickControls2)
find_package(PkgConfig REQUIRED)

pkg_check_modules(PIPEWIRE REQUIRED libpipewire-0.3)
pkg_check_modules(OPUS REQUIRED opus)

add_executable(linux2phone
    src/main.cpp
    src/AppController.cpp
    shared/common/AudioConfig.h
    shared/common/ConnectionState.h
    linux/playback/OpusAudioReceiver.cpp
    linux/playback/OpusAudioReceiver.h
    linux/playback/PipeWirePlayback.cpp
    linux/playback/PipeWirePlayback.h
    shared/network/AudioProtocol.cpp
    shared/network/AudioProtocol.h
    shared/network/OpusAudioSender.cpp
    shared/network/OpusAudioSender.h
    linux/capture/PipeWireCapture.cpp
    linux/capture/PipeWireCapture.h
    ui/linux/qml.qrc
)

target_include_directories(linux2phone PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PIPEWIRE_INCLUDE_DIRS}
    ${OPUS_INCLUDE_DIRS}
)

target_link_libraries(linux2phone PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::Quick
    Qt6::QuickControls2
    ${PIPEWIRE_LIBRARIES}
    ${OPUS_LIBRARIES}
)

include(GNUInstallDirs)
install(TARGETS linux2phone RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

include(CTest)
if(BUILD_TESTING)
    add_executable(linux2phone_network_test
        tests/NetworkTest.cpp
        shared/network/AudioProtocol.cpp
        shared/network/OpusAudioSender.cpp
    )
    target_include_directories(linux2phone_network_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${OPUS_INCLUDE_DIRS}
    )
    target_link_libraries(linux2phone_network_test PRIVATE
        Qt6::Core
        ${OPUS_LIBRARIES}
    )
    add_test(NAME linux2phone_network_test COMMAND linux2phone_network_test)
endif()
