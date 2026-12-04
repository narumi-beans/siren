# Windows: one folder with Siren.exe, the Qt DLLs and plugins, libmariadb.dll and the MSVC
# runtime, packed as a ZIP and as an NSIS installer. NOT VERIFIED on a Windows machine yet.

find_program(SIREN_WINDEPLOYQT windeployqt HINTS ${SIREN_QT_BIN_DIR})

install(TARGETS Siren RUNTIME DESTINATION .)
if(TARGET libmariadb)
    install(FILES $<TARGET_FILE:libmariadb> DESTINATION .)
endif()
siren_install_licenses(licenses)
# windeployqt would merge the catalogues into qt_<code>.qm, but Translations.cpp loads qtbase_<code>.qm.
siren_install_qt_translations(translations)

# The MSVC runtime DLLs go next to Siren.exe, so that no separate vc_redist has to run.
set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
include(InstallRequiredSystemLibraries)

install(CODE "
    execute_process(
        COMMAND \"${SIREN_WINDEPLOYQT}\" --release --no-compiler-runtime --no-translations
                \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/Siren.exe\"
        COMMAND_ERROR_IS_FATAL ANY)
")

set(CPACK_GENERATOR "ZIP;NSIS")
# The licence page of the installer.
set(CPACK_RESOURCE_FILE_LICENSE ${CMAKE_SOURCE_DIR}/LICENSE)
set(CPACK_PACKAGE_FILE_NAME Siren-${PROJECT_VERSION}-windows-x64)
set(CPACK_PACKAGE_INSTALL_DIRECTORY Siren)
# The Start menu shortcut. CPack looks for the executable in bin/ unless told otherwise.
set(CPACK_PACKAGE_EXECUTABLES "Siren;Siren")
set(CPACK_NSIS_EXECUTABLES_DIRECTORY .)
set(CPACK_NSIS_PACKAGE_NAME Siren)
# Name and version in "Apps & features".
set(CPACK_NSIS_DISPLAY_NAME "Siren ${PROJECT_VERSION}")
set(CPACK_NSIS_INSTALLED_ICON_NAME Siren.exe)
set(CPACK_NSIS_MUI_ICON ${CMAKE_SOURCE_DIR}/resources/platform/siren.ico)
set(CPACK_NSIS_MUI_UNIICON ${CMAKE_SOURCE_DIR}/resources/platform/siren.ico)
set(CPACK_NSIS_URL_INFO_ABOUT ${SIREN_HOMEPAGE})
set(CPACK_NSIS_HELP_LINK ${SIREN_HOMEPAGE}/issues)
set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
set(CPACK_NSIS_MANIFEST_DPI_AWARE ON)
