# Install, deploy and CPack rules for every platform. The top-level CMakeLists.txt includes
# this file after the Siren target exists.
#
#   macOS    cmake --install gives a self-contained, signed Siren.app. cpack gives a dmg.
#   Windows  cmake --install gives a folder that runs on a clean machine. cpack gives a ZIP and an NSIS installer.
#   Linux    cmake --install gives the /usr layout. cpack gives a DEB that depends on the distro's Qt 6.
#
# docs/RELEASING.md has the commands.

# Reverse-DNS id of the desktop file, the AppStream metainfo and the Flatpak manifest.
set(SIREN_APP_ID io.github.narumi_beans.Siren)
set(SIREN_HOMEPAGE https://github.com/narumi-beans/siren)
target_compile_definitions(Siren PRIVATE SIREN_APP_ID="${SIREN_APP_ID}")

# Japanese is the source language. Every other language has a i18n/siren_<code>.ts.
set(SIREN_LANGUAGES ja)
foreach(ts ${SIREN_TS_FILES})
    get_filename_component(name ${ts} NAME_WE)
    string(REPLACE "siren_" "" code ${name})
    list(APPEND SIREN_LANGUAGES ${code})
endforeach()

if(NOT EXISTS ${CMAKE_SOURCE_DIR}/packaging/flatpak/${SIREN_APP_ID}.yml)
    message(FATAL_ERROR "SIREN_APP_ID is ${SIREN_APP_ID}, but packaging/flatpak/${SIREN_APP_ID}.yml does not exist. "
                        "Rename the Flatpak manifest and its app-id together with SIREN_APP_ID.")
endif()

set(SIREN_LICENSE_FILES ${CMAKE_SOURCE_DIR}/LICENSE)
foreach(name THIRD_PARTY_LICENSES THIRD_PARTY_LICENSES.md THIRD_PARTY_LICENSES.txt)
    list(APPEND SIREN_OPTIONAL_LICENSE_FILES ${CMAKE_SOURCE_DIR}/${name})
endforeach()

# Installs LICENSE, the third-party notices if the repository has them, and the LGPL text
# of the bundled Connector/C.
function(siren_install_licenses destination)
    install(FILES ${SIREN_LICENSE_FILES} DESTINATION ${destination})
    install(FILES ${SIREN_OPTIONAL_LICENSE_FILES} DESTINATION ${destination} OPTIONAL)
    install(DIRECTORY ${CMAKE_SOURCE_DIR}/licenses/ DESTINATION ${destination} OPTIONAL)
    if(TARGET libmariadb)
        install(FILES ${mariadb_connector_c_SOURCE_DIR}/COPYING.LIB DESTINATION ${destination}
                RENAME MariaDB-Connector-C-LGPL-2.1.txt)
    endif()
endfunction()

# Installs Qt's own catalogue (standard buttons, dialogs) for each UI language of Siren.
function(siren_install_qt_translations destination)
    foreach(code ${SIREN_LANGUAGES})
        install(FILES ${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}/qtbase_${code}.qm DESTINATION ${destination})
    endforeach()
endfunction()

set(SIREN_QT_BIN_DIR ${QT6_INSTALL_PREFIX}/${QT6_INSTALL_BINS})

set(CPACK_PACKAGE_NAME Siren)
set(CPACK_PACKAGE_VENDOR "narumi-beans")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "MySQL and MariaDB client")
set(CPACK_PACKAGE_HOMEPAGE_URL ${SIREN_HOMEPAGE})
set(CPACK_PACKAGE_CONTACT "narumi-beans (${SIREN_HOMEPAGE}/issues)")
set(CPACK_PACKAGE_CHECKSUM SHA256)

if(APPLE)
    include(${CMAKE_CURRENT_LIST_DIR}/PackagingMacOS.cmake)
elseif(WIN32)
    include(${CMAKE_CURRENT_LIST_DIR}/PackagingWindows.cmake)
else()
    include(${CMAKE_CURRENT_LIST_DIR}/PackagingLinux.cmake)
endif()

include(CPack)
