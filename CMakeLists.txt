cmake_minimum_required(VERSION 3.16)
project(persic_prime VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Disable Qt6 auto-MOC/UIC due to Flatpak/host glibc mismatch
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

# Qt 6
find_package(Qt6 REQUIRED COMPONENTS Widgets Network Concurrent Sql)
qt_standard_project_setup()

# JSON: nlohmann/json (header-only)
# SQLite: bundled as header-only for simplicity
# Keyring: libsecret (Linux)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SECRET REQUIRED libsecret-1)

# Sources
set(CORE_SOURCES
    src/core/error.cpp
    src/core/utils.cpp
)

set(CORE_HEADERS
    src/core/error.h
    src/core/config.h
    src/core/utils.h
)

set(AI_SOURCES
    src/ai/soul.cpp
    src/ai/memory.cpp
    src/ai/accounts.cpp
    src/ai/gemini.cpp
    src/ai/brain.cpp
    src/ai/tools.cpp
    src/ai/agent.cpp
    src/ai/engine.cpp
    src/ai/registry.cpp
)

set(AI_HEADERS
    src/ai/soul.h
    src/ai/memory.h
    src/ai/accounts.h
    src/ai/gemini.h
    src/ai/brain.h
    src/ai/tools.h
    src/ai/agent.h
    src/ai/engine.h
    src/ai/registry.h
    src/ai/mod.h
)

set(GUI_SOURCES
    src/gui/mainwindow.cpp
    src/gui/chatwidget.cpp
    src/gui/fractalorb.cpp
    src/gui/dossierwidget.cpp
    src/gui/memorywidget.cpp
    src/gui/settingswidget.cpp
    src/gui/converterwidget.cpp
    src/gui/discordwidget.cpp
    src/gui/discordproc.h
    src/net/mobile_bridge.cpp
)

set(GUI_HEADERS
    src/gui/mainwindow.h
    src/gui/chatwidget.h
    src/gui/fractalorb.h
    src/gui/dossierwidget.h
    src/gui/memorywidget.h
    src/gui/settingswidget.h
    src/gui/converterwidget.h
    src/gui/discordwidget.h
    src/net/mobile_bridge.h
)

set(EXECUTABLE_SOURCES
    src/main.cpp
    src/cli.cpp
)

set(EXECUTABLE_HEADERS
    src/cli.h
)

add_executable(${PROJECT_NAME}
    ${EXECUTABLE_SOURCES}
    ${CORE_SOURCES}
    ${CORE_HEADERS}
    ${AI_SOURCES}
    ${AI_HEADERS}
    ${GUI_SOURCES}
    ${GUI_HEADERS}
)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    Qt6::Widgets
    Qt6::Network
    Qt6::Concurrent
    Qt6::Sql
    ${SECRET_LIBRARIES}
)

target_compile_options(${PROJECT_NAME} PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang,Intel>:-Wall -Wextra -Wpedantic>
    $<$<CXX_COMPILER_ID:MSVC>:/W4>
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    $<$<CONFIG:Release>:QT_NO_DEBUG_OUTPUT>
    $<$<CONFIG:Release>:QT_NO_INFO_OUTPUT>
)

# Install
install(TARGETS ${PROJECT_NAME} DESTINATION bin)
