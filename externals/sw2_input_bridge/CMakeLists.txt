# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

find_program(SW2_CARGO_EXECUTABLE cargo HINTS "$ENV{USERPROFILE}/.cargo/bin" "$ENV{HOME}/.cargo/bin")
if (NOT SW2_CARGO_EXECUTABLE)
    message(FATAL_ERROR "ENABLE_SW2_NATIVE_CONTROLLERS requires Rust/cargo in PATH")
endif()

if (WIN32)
    if (DEFINED ENV{RUNNER_TEMP} AND NOT "$ENV{RUNNER_TEMP}" STREQUAL "")
        file(TO_CMAKE_PATH "$ENV{RUNNER_TEMP}/sw2" SW2_RUST_TARGET_DIR)
    else()
        set(SW2_RUST_TARGET_DIR "${CMAKE_BINARY_DIR}/sw2")
    endif()
    set(SW2_RUST_DLL "${SW2_RUST_TARGET_DIR}/release/sw2_input_bridge_core.dll")
    set(SW2_RUST_IMPLIB "${SW2_RUST_TARGET_DIR}/release/sw2_input_bridge_core.dll.lib")
    set(SW2_RUST_STAGED_DLL "${CMAKE_BINARY_DIR}/bin/sw2_input_bridge_core.dll")
    set(SW2_CARGO_ENV "CARGO_TARGET_DIR=${SW2_RUST_TARGET_DIR}")
    set(SW2_MSVC_LINKER "$ENV{CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_LINKER}")
    if (NOT SW2_MSVC_LINKER AND DEFINED ENV{VCToolsInstallDir})
        file(TO_CMAKE_PATH "$ENV{VCToolsInstallDir}/bin/Hostx64/x64/link.exe" SW2_VC_LINK)
        if (EXISTS "${SW2_VC_LINK}")
            set(SW2_MSVC_LINKER "${SW2_VC_LINK}")
        endif()
    endif()
    if (NOT SW2_MSVC_LINKER AND CMAKE_LINKER AND NOT CMAKE_LINKER MATCHES "/usr/bin/link")
        set(SW2_MSVC_LINKER "${CMAKE_LINKER}")
    endif()
    if (SW2_MSVC_LINKER)
        list(APPEND SW2_CARGO_ENV "CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_LINKER=${SW2_MSVC_LINKER}")
    endif()
    add_custom_command(
        OUTPUT "${SW2_RUST_DLL}" "${SW2_RUST_IMPLIB}" "${SW2_RUST_STAGED_DLL}"
        COMMAND ${CMAKE_COMMAND} -E env ${SW2_CARGO_ENV}
            "${SW2_CARGO_EXECUTABLE}" build --release --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/bin"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SW2_RUST_DLL}" "${SW2_RUST_STAGED_DLL}"
        DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/lib.rs"
        COMMENT "Building sw2_input_bridge_core Rust cdylib"
        VERBATIM
    )
    add_custom_target(sw2_input_bridge_rust_build DEPENDS "${SW2_RUST_IMPLIB}" "${SW2_RUST_STAGED_DLL}")
    add_library(sw2_input_bridge_core SHARED IMPORTED GLOBAL)
    set_target_properties(sw2_input_bridge_core PROPERTIES
        IMPORTED_LOCATION "${SW2_RUST_STAGED_DLL}"
        IMPORTED_IMPLIB "${SW2_RUST_IMPLIB}"
    )
    add_dependencies(sw2_input_bridge_core sw2_input_bridge_rust_build)
else()
    set(SW2_RUST_TARGET_DIR "${CMAKE_CURRENT_BINARY_DIR}/rust_target")
    set(SW2_CARGO_EXTRA_ARGS "")
    set(SW2_CARGO_ENV "CARGO_TARGET_DIR=${SW2_RUST_TARGET_DIR}")
    if (ANDROID)
        if (ANDROID_ABI STREQUAL "arm64-v8a")
            set(SW2_RUST_TRIPLE "aarch64-linux-android")
        elseif (ANDROID_ABI STREQUAL "armeabi-v7a")
            set(SW2_RUST_TRIPLE "armv7-linux-androideabi")
        else()
            set(SW2_RUST_TRIPLE "x86_64-linux-android")
        endif()
        set(SW2_RUST_ARCHIVE "${SW2_RUST_TARGET_DIR}/${SW2_RUST_TRIPLE}/release/libsw2_input_bridge_core.a")
        set(SW2_CARGO_EXTRA_ARGS --target "${SW2_RUST_TRIPLE}")
        string(TOUPPER "${SW2_RUST_TRIPLE}" SW2_RUST_TRIPLE_UPPER)
        string(REPLACE "-" "_" SW2_RUST_TRIPLE_ENV "${SW2_RUST_TRIPLE_UPPER}")
        list(APPEND SW2_CARGO_ENV "CARGO_TARGET_${SW2_RUST_TRIPLE_ENV}_LINKER=${CMAKE_C_COMPILER}")
        list(APPEND SW2_CARGO_ENV "AR_${SW2_RUST_TRIPLE_ENV}=${CMAKE_AR}")
    else()
        set(SW2_RUST_ARCHIVE "${SW2_RUST_TARGET_DIR}/release/libsw2_input_bridge_core.a")
    endif()
    set(SW2_POST_BUILD_CMD "")
    if (UNIX AND NOT APPLE AND NOT ANDROID)
        find_program(SW2_OBJCOPY_EXECUTABLE objcopy)
        if (SW2_OBJCOPY_EXECUTABLE)
            set(SW2_POST_BUILD_CMD COMMAND "${SW2_OBJCOPY_EXECUTABLE}" --localize-symbol=rust_eh_personality "${SW2_RUST_ARCHIVE}")
        endif()
    endif()
    add_custom_command(
        OUTPUT "${SW2_RUST_ARCHIVE}"
        COMMAND ${CMAKE_COMMAND} -E env ${SW2_CARGO_ENV}
            "${SW2_CARGO_EXECUTABLE}" build --release ${SW2_CARGO_EXTRA_ARGS} --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml"
        ${SW2_POST_BUILD_CMD}
        DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/lib.rs"
        COMMENT "Building sw2_input_bridge_core Rust staticlib"
        VERBATIM
    )
    add_custom_target(sw2_input_bridge_rust_build DEPENDS "${SW2_RUST_ARCHIVE}")
    add_library(sw2_input_bridge_core STATIC IMPORTED GLOBAL)
    set_target_properties(sw2_input_bridge_core PROPERTIES IMPORTED_LOCATION "${SW2_RUST_ARCHIVE}")
    add_dependencies(sw2_input_bridge_core sw2_input_bridge_rust_build)
endif()

set(SW2_BRIDGE_SOURCES
    include/sw2_input_bridge.h
    sw2_bridge_runtime.cpp
    sw2_bridge_runtime.h
)

if (WIN32)
    list(APPEND SW2_BRIDGE_SOURCES
        platform/win/sw2_win_ble.cpp
        platform/win/sw2_win_ble.h
        platform/win/sw2_win_hci.cpp
        platform/win/sw2_win_hci.h
        platform/win/sw2_win_usb.cpp
        platform/win/sw2_win_usb.h
    )
elseif (APPLE)
    list(APPEND SW2_BRIDGE_SOURCES
        platform/macos/sw2_mac_ble.h
        platform/macos/sw2_mac_ble.mm
        platform/posix/sw2_posix_usb.cpp
        platform/posix/sw2_posix_usb.h
    )
elseif (ANDROID)
    list(APPEND SW2_BRIDGE_SOURCES
        platform/android/sw2_android_ble.cpp
        platform/android/sw2_android_ble.h
        platform/android/sw2_android_usb.cpp
        platform/android/sw2_android_usb.h
    )
elseif (UNIX)
    list(APPEND SW2_BRIDGE_SOURCES
        platform/linux/sw2_linux_ble.cpp
        platform/linux/sw2_linux_ble.h
        platform/posix/sw2_posix_usb.cpp
        platform/posix/sw2_posix_usb.h
    )
endif()

add_library(sw2_input_bridge STATIC ${SW2_BRIDGE_SOURCES})
target_include_directories(sw2_input_bridge PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(sw2_input_bridge PUBLIC sw2_input_bridge_core)

if (WIN32)
    target_link_libraries(sw2_input_bridge PRIVATE
        runtimeobject
        windowsapp
        winusb
        hid
        setupapi
        ws2_32
        userenv
        bcrypt
        ntdll
        advapi32
    )
    if (ENABLE_LIBUSB AND TARGET libusb::usb)
        target_link_libraries(sw2_input_bridge PRIVATE libusb::usb)
        target_compile_definitions(sw2_input_bridge PRIVATE SW2_ENABLE_LIBUSB)
    endif()
elseif (APPLE)
    set_source_files_properties(platform/macos/sw2_mac_ble.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    find_library(SW2_COREBLUETOOTH_FRAMEWORK CoreBluetooth REQUIRED)
    find_library(SW2_FOUNDATION_FRAMEWORK Foundation REQUIRED)
    target_link_libraries(sw2_input_bridge PRIVATE
        "${SW2_COREBLUETOOTH_FRAMEWORK}"
        "${SW2_FOUNDATION_FRAMEWORK}"
    )
    if (ENABLE_LIBUSB AND TARGET libusb::usb)
        target_link_libraries(sw2_input_bridge PRIVATE libusb::usb)
        target_compile_definitions(sw2_input_bridge PRIVATE SW2_ENABLE_LIBUSB)
    endif()
elseif (ANDROID)
    target_link_libraries(sw2_input_bridge PRIVATE log)
elseif (UNIX)
    find_package(PkgConfig QUIET)
    if (PkgConfig_FOUND)
        pkg_check_modules(SW2_DBUS QUIET dbus-1)
        if (SW2_DBUS_FOUND)
            target_include_directories(sw2_input_bridge PRIVATE ${SW2_DBUS_INCLUDE_DIRS})
            target_link_libraries(sw2_input_bridge PRIVATE ${SW2_DBUS_LIBRARIES})
            target_compile_definitions(sw2_input_bridge PRIVATE SW2_ENABLE_DBUS)
        endif()
    endif()
    target_link_libraries(sw2_input_bridge PRIVATE pthread dl m)
    if (ENABLE_LIBUSB AND TARGET libusb::usb)
        target_link_libraries(sw2_input_bridge PRIVATE libusb::usb)
        target_compile_definitions(sw2_input_bridge PRIVATE SW2_ENABLE_LIBUSB)
    endif()
endif()
