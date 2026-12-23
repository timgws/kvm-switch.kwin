cmake_minimum_required(VERSION 3.22)
project(FenceWayland LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(CTest)
if(BUILD_TESTING)
    add_executable(fence-edge-test src/edge_test.cpp)
    add_test(NAME edge-latch COMMAND fence-edge-test)
    add_executable(fence-backoff-test src/backoff_test.cpp)
    add_test(NAME backoff-test COMMAND fence-backoff-test)
endif()

option(FENCE_BUILD_EFFECT "Build the KWin 6 Wayland effect" ON)
option(FENCE_BUILD_TRAY "Build the Qt 6 WebSocket and tray companion" ON)
if(FENCE_BUILD_EFFECT OR FENCE_BUILD_TRAY)
    set(CMAKE_AUTOMOC ON)
    find_package(Qt6 REQUIRED COMPONENTS Core DBus)
endif()
if(FENCE_BUILD_EFFECT)
    find_package(ECM REQUIRED NO_MODULE)
    list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH} ${ECM_KDE_MODULE_DIR})
    include(KDEInstallDirs6)
    find_package(KF6CoreAddons REQUIRED)
    find_package(KWin 6.4 REQUIRED COMPONENTS kwineffects)
    kcoreaddons_add_plugin(fence SOURCES src/effect.cpp INSTALL_NAMESPACE "kwin/effects/plugins")
    target_link_libraries(fence PRIVATE KWin::kwin KF6::CoreAddons Qt6::DBus)
endif()
if(FENCE_BUILD_TRAY)
    include(GNUInstallDirs)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Network WebSockets)
    find_package(KF6GlobalAccel REQUIRED)
    find_package(KF6Wallet REQUIRED)
    add_library(fence-client STATIC
        src/autostart.cpp src/autostart.h
        src/wallet.cpp src/wallet.h
        src/connection.cpp src/connection.h
        src/availability.cpp src/availability.h
        src/settings.cpp src/settings.h
        src/effectmonitor.cpp src/effectmonitor.h
        src/menu.cpp src/menu.h
        src/details.cpp src/details.h
        src/status.cpp src/status.h
        src/notifications.cpp src/notifications.h)
    target_link_libraries(fence-client PUBLIC Qt6::Widgets Qt6::Network Qt6::WebSockets PRIVATE Qt6::DBus KF6::Wallet)
    add_executable(fence-tray src/tray.cpp)
    target_link_libraries(fence-tray PRIVATE fence-client Qt6::Widgets Qt6::DBus KF6::GlobalAccel)
    install(TARGETS fence-tray RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if(BUILD_TESTING AND FENCE_BUILD_TRAY)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    find_program(DBUS_RUN_SESSION dbus-run-session REQUIRED)
    add_executable(fence-connection-test src/connection_test.cpp)
    target_link_libraries(fence-connection-test PRIVATE fence-client Qt6::Test)
    add_test(NAME connection COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:fence-connection-test>)
    add_executable(fence-availability-test src/availability_test.cpp)
    target_link_libraries(fence-availability-test PRIVATE fence-client Qt6::Test)
    add_test(NAME availability COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:fence-availability-test>)
    add_executable(fence-settings-test src/settings_test.cpp)
    target_link_libraries(fence-settings-test PRIVATE fence-client Qt6::DBus Qt6::Widgets Qt6::Test)
    add_dependencies(fence-settings-test fence-tray)
    add_test(NAME settings COMMAND ${CMAKE_COMMAND} -E env QT_QPA_PLATFORM=offscreen
        "FENCE_TEST_TRAY=$<TARGET_FILE:fence-tray>"
        ${DBUS_RUN_SESSION} -- $<TARGET_FILE:fence-settings-test>)
    add_executable(fence-effect-monitor-test src/effectmonitor_test.cpp)
    target_link_libraries(fence-effect-monitor-test PRIVATE fence-client Qt6::DBus Qt6::Test)
    add_test(NAME effect-monitor COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:fence-effect-monitor-test>)
    add_executable(fence-menu-test src/menu_test.cpp)
    target_link_libraries(fence-menu-test PRIVATE fence-client Qt6::Test)
    add_test(NAME menu COMMAND ${CMAKE_COMMAND} -E env QT_QPA_PLATFORM=offscreen
        ${DBUS_RUN_SESSION} -- $<TARGET_FILE:fence-menu-test>)
    add_executable(fence-notifications-test src/notifications_test.cpp)
    target_link_libraries(fence-notifications-test PRIVATE fence-client Qt6::Test)
    add_test(NAME notifications COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:fence-notifications-test>)
    function(add_tray_test name target)
        add_executable(${target} src/tray_test.cpp)
        target_link_libraries(${target} PRIVATE Qt6::Network Qt6::WebSockets Qt6::DBus Qt6::Test)
        add_dependencies(${target} fence-tray)
        add_test(NAME ${name} COMMAND ${CMAKE_COMMAND} -E env
            "FENCE_TEST_TRAY=$<TARGET_FILE:fence-tray>"
            ${DBUS_RUN_SESSION} -- $<TARGET_FILE:${target}>)
    endfunction()
    add_tray_test(tray-protocol fence-tray-test)
    add_tray_test(desktop-smoke fence-desktop-smoke-test)
    target_compile_definitions(fence-desktop-smoke-test PRIVATE FENCE_DESKTOP_SMOKE)
    set_tests_properties(menu tray-protocol desktop-smoke PROPERTIES TIMEOUT 30)
endif()
