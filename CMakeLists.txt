cmake_minimum_required(VERSION 3.16)

project(TeXnical VERSION 0.7.0 LANGUAGES C CXX)

if (CMAKE_SYSTEM_NAME STREQUAL "Windows")
    set(TEXNICAL_OS "win32")
elseif (CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    set(TEXNICAL_OS "darwin")
elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(TEXNICAL_OS "linux")
else ()
    message(STATUS "You're using ${CMAKE_SYSTEM_NAME}")
    message(FATAL_ERROR "TeXnical can only be built on win32, darwin or linux.")
endif ()

set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/bin/${TEXNICAL_OS}")

find_package(Qt6 REQUIRED COMPONENTS Widgets Network Pdf PdfWidgets Concurrent)

set(TEXNICAL_RESOURCES
    "${CMAKE_CURRENT_LIST_DIR}/rsc/TeXnical.qrc")

# if (WIN32)
#     list(APPEND TEXNICAL_RESOURCES "${CMAKE_CURRENT_LIST_DIR}/rsc/TeXnical.rc")
# endif ()

qt_add_executable(TeXnical
    MANUAL_FINALIZATION
    ${TEXNICAL_RESOURCES})

add_subdirectory(src)

# target_compile_definitions(TeXnical PRIVATE LTX_USE_NAMESPACE)

target_include_directories(TeXnical PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/src"
    "${CMAKE_CURRENT_LIST_DIR}/lib/QScintilla/include"
    "${CMAKE_CURRENT_LIST_DIR}/lib/hunspell/include"
    "${CMAKE_CURRENT_LIST_DIR}/lib/libgit2/include"
    "${CMAKE_CURRENT_LIST_DIR}/lib/synctex")

if (TEXNICAL_OS STREQUAL "win32")
    set(QSCINTILLA_LIB "${CMAKE_CURRENT_LIST_DIR}/lib/QScintilla/win32/libqscintilla2_qt6.a")
    set(HUNSPELL_LIB   "${CMAKE_CURRENT_LIST_DIR}/lib/hunspell/win32/libhunspell.a")
    set(LIBGIT2_LIB    "${CMAKE_CURRENT_LIST_DIR}/lib/libgit2/win32/libgit2.a")
    set(ZLIB_LIB       "${CMAKE_CURRENT_LIST_DIR}/lib/zlib/win32/libz.a")
    target_include_directories(TeXnical PRIVATE "${CMAKE_CURRENT_LIST_DIR}/lib/zlib/include")
elseif (TEXNICAL_OS STREQUAL "darwin")
    set(QSCINTILLA_LIB "${CMAKE_CURRENT_LIST_DIR}/lib/QScintilla/darwin/libqscintilla2_qt6.15.2.1.dylib")
    set(HUNSPELL_LIB   "${CMAKE_CURRENT_LIST_DIR}/lib/hunspell/darwin/libhunspell.dylib")
    set(LIBGIT2_LIB    "${CMAKE_CURRENT_LIST_DIR}/lib/libgit2/darwin/libgit2.dylib")
    find_package(ZLIB REQUIRED)
    set(ZLIB_LIB ZLIB::ZLIB)
else ()
    set(QSCINTILLA_LIB "${CMAKE_CURRENT_LIST_DIR}/lib/QScintilla/linux/libqscintilla2_qt6.so.15")
    set(HUNSPELL_LIB   "${CMAKE_CURRENT_LIST_DIR}/lib/hunspell/linux/libhunspell-1.7.so.0")
    set(LIBGIT2_LIB    "${CMAKE_CURRENT_LIST_DIR}/lib/libgit2/linux/libgit2.so.2.0")
    find_package(ZLIB REQUIRED)
    set(ZLIB_LIB ZLIB::ZLIB)
endif (TEXNICAL_OS STREQUAL "win32")

option(TEXNICAL_BUNDLE_TINYTEX "Bundle TinyTeX in install output (Full Variant)" ON)
if (TEXNICAL_BUNDLE_TINYTEX AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/assets/texmf")
    install (DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/assets/texmf"
        DESTINATION "${CMAKE_INSTALL_BINDIR}/assets" USE_SOURCE_PERMISSIONS)
endif (TEXNICAL_BUNDLE_TINYTEX AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/assets/texmf")

message(STATUS "QScintilla library is at ${QSCINTILLA_LIB}")

target_sources(TeXnical PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/lib/synctex/synctex_parser.c"
    "${CMAKE_CURRENT_LIST_DIR}/lib/synctex/synctex_parser_utils.c")

target_link_libraries(TeXnical PRIVATE
    Qt6::Widgets
    Qt6::Network
    Qt6::Pdf
    Qt6::PdfWidgets
    Qt6::Concurrent
    "${QSCINTILLA_LIB}"
    "${ZLIB_LIB}")

target_link_libraries(TeXnical PRIVATE "${HUNSPELL_LIB}" "${LIBGIT2_LIB}")

include(CTest)
if (BUILD_TESTING)
    find_package(Qt6 COMPONENTS Test QUIET)
    if (Qt6Test_FOUND)
        add_subdirectory(tests)
    endif ()
endif ()

if (Qt6_VERSION VERSION_LESS 6.1.0)
    set(BUNDLE_ID_OPTION MACOSX_BUNDLE_GUI_IDENTIFIER com.jasoncai.texnical)
endif ()

set_target_properties(TeXnical PROPERTIES
    ${BUNDLE_ID_OPTION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}.${PROJECT_VERSION_PATCH}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE)

include(GNUInstallDirs)
install(TARGETS TeXnical
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if (WIN32)
    target_link_libraries(TeXnical PRIVATE shlwapi)
endif (WIN32)

qt_finalize_executable(TeXnical)
