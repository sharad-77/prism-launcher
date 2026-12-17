cmake_minimum_required(VERSION 3.20)
project(prism-launcher VERSION 1.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS
    Core
    Gui
    Widgets
    Quick
    QuickControls2
    Svg
    Network
)
find_package(X11 REQUIRED)

qt_standard_project_setup()

set(SOURCES
    src/main.cpp
    src/x11_hotkey.cpp
    src/icon_provider.cpp
    src/calculator_engine.cpp
    src/desktop_apps.cpp
    src/clipboard_manager.cpp
    src/window_manager.cpp
    src/project_scanner.cpp
    src/settings_manager.cpp
    src/launcher_controller.cpp
)

set(HEADERS
    src/env_utils.h
    src/x11_hotkey.h
    src/icon_provider.h
    src/calculator_engine.h
    src/desktop_apps.h
    src/clipboard_manager.h
    src/window_manager.h
    src/project_scanner.h
    src/settings_manager.h
    src/launcher_controller.h
)

add_executable(prism-launcher
    ${SOURCES}
    ${HEADERS}
    resources/resources.qrc
)

target_include_directories(prism-launcher PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${X11_INCLUDE_DIR}
)

target_link_libraries(prism-launcher PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Svg
    Qt6::Network
    ${X11_LIBRARIES}
    ${X11_Xi_LIB}
)

install(TARGETS prism-launcher RUNTIME DESTINATION bin)
install(FILES packaging/prism-launcher.desktop DESTINATION share/applications)
install(FILES resources/icons/prism-launcher.svg DESTINATION share/icons/hicolor/scalable/apps)
