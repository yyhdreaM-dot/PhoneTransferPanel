cmake_minimum_required(VERSION 3.21)

project(PhoneTransferPanel
    VERSION 1.1.1
    DESCRIPTION "A lightweight LAN file receiver for Omarchy"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Qt Widgets + QTcpServer are all the runtime needs. QZXing is used only to
# render the receiver URL as a QR code.
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Network Widgets)

qt_standard_project_setup(REQUIRES 6.5)

# QZXing is vendored in third_party/ so the project remains buildable offline.
# Its wrapper compiles only the encoder, not the much larger decoder.
add_subdirectory(third_party/qzxing)

qt_add_executable(PhoneTransferPanel
    main.cpp
    mainwindow.cpp
    mainwindow.h
    httpserver.cpp
    httpserver.h
    multipartparser.cpp
    multipartparser.h
    theme.cpp
    theme.h
    uploadpage.h
)

target_link_libraries(PhoneTransferPanel
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Network
        Qt6::Widgets
        qzxing
)

# Keep warnings useful for project code; third-party QZXing is not noisy.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(PhoneTransferPanel PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
endif()

# Keep the package/CLI name lowercase while the window and tray keep the
# PhoneTransferPanel display name. The Omarchy bar plugin calls this name.
set_target_properties(PhoneTransferPanel PROPERTIES
    OUTPUT_NAME "phonetransferpanel"
)

target_compile_definitions(PhoneTransferPanel PRIVATE
    PHONETRANSFERPANEL_VERSION="${PROJECT_VERSION}"
)

include(GNUInstallDirs)

install(TARGETS PhoneTransferPanel
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(FILES
    packaging/io.github.dartist.PhoneTransferPanel.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
)

install(FILES
    packaging/icons/io.github.dartist.PhoneTransferPanel.svg
    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
)

install(FILES
    packaging/io.github.dartist.PhoneTransferPanel.metainfo.xml
    DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo
)

install(FILES LICENSE
    DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/${PROJECT_NAME}
    RENAME LICENSE
)

install(FILES third_party/qzxing/LICENSE
    DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/${PROJECT_NAME}
    RENAME LICENSE.QZXing
)
