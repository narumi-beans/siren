# Builds the SQLite amalgamation (public domain) as a static library and exposes it as
# Siren::SQLite. Fetched rather than taken from the system so that every platform ships the
# same version with the same compile options.

# The amalgamation is C; the project itself is declared as C++ only.
enable_language(C)
include(FetchContent)

set(SIREN_SQLITE_VERSION 3510000 CACHE STRING "SQLite amalgamation version number")
set(SIREN_SQLITE_SHA256 1caf7116f2910600d04473ad69d37ec538fa62fa36adccd37b5e0e43647c98be
    CACHE STRING "SHA-256 of the SQLite amalgamation zip")

FetchContent_Declare(sqlite_amalgamation
    URL https://www.sqlite.org/2025/sqlite-amalgamation-${SIREN_SQLITE_VERSION}.zip
    URL_HASH SHA256=${SIREN_SQLITE_SHA256}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(sqlite_amalgamation)

add_library(siren_sqlite STATIC ${sqlite_amalgamation_SOURCE_DIR}/sqlite3.c)
target_include_directories(siren_sqlite SYSTEM PUBLIC ${sqlite_amalgamation_SOURCE_DIR})
target_compile_definitions(siren_sqlite PRIVATE
    # sqlite3_column_table_name and sqlite3_table_column_metadata: which table a result
    # column comes from, and whether it is part of the primary key.
    SQLITE_ENABLE_COLUMN_METADATA
    SQLITE_ENABLE_FTS5
    SQLITE_ENABLE_MATH_FUNCTIONS
    SQLITE_DQS=0
    SQLITE_THREADSAFE=1
    SQLITE_OMIT_LOAD_EXTENSION)
set_target_properties(siren_sqlite PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(siren_sqlite PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
endif()
if(MSVC)
    target_compile_options(siren_sqlite PRIVATE /w)
else()
    target_compile_options(siren_sqlite PRIVATE -w)
endif()
add_library(Siren::SQLite ALIAS siren_sqlite)
message(STATUS "SQLite: bundled amalgamation ${SIREN_SQLITE_VERSION}")
