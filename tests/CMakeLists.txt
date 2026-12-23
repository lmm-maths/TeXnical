add_executable(TeXnicalTests
    ${CMAKE_CURRENT_LIST_DIR}/main_test.cpp
    ${CMAKE_CURRENT_LIST_DIR}/tst_core.cpp
    ${CMAKE_CURRENT_LIST_DIR}/tst_git.cpp
    ${CMAKE_CURRENT_LIST_DIR}/tst_compile_synctex.cpp

    # Units under test (kept out of TeXnical release binary linkage)
    ${CMAKE_SOURCE_DIR}/src/ltxcommandline.cpp
    ${CMAKE_SOURCE_DIR}/src/compile/ltxcompiler.cpp
    ${CMAKE_SOURCE_DIR}/src/compile/ltxlogparser.cpp
    ${CMAKE_SOURCE_DIR}/src/compile/ltxpackagemanager.cpp
    ${CMAKE_SOURCE_DIR}/src/compile/ltxsynctex.cpp
    ${CMAKE_SOURCE_DIR}/src/indexer/ltxprojectindexer.cpp
    ${CMAKE_SOURCE_DIR}/src/git/ltxgitmanager.cpp
    ${CMAKE_SOURCE_DIR}/src/editor/ltxbibapis.cpp
    ${CMAKE_SOURCE_DIR}/src/editor/lexers/ltxbiblexer.cpp
    ${CMAKE_SOURCE_DIR}/src/editor/ltxcolorscheme.cpp
    ${CMAKE_SOURCE_DIR}/src/editor/lexers/ltxconfiglexer.cpp
    ${CMAKE_SOURCE_DIR}/src/editor/ltxcwlapis.cpp
    ${CMAKE_SOURCE_DIR}/src/editor/ltxcwldatabase.cpp
    ${CMAKE_SOURCE_DIR}/src/editor/ltxeditor.cpp
    ${CMAKE_SOURCE_DIR}/src/editor/lexers/ltxistlexer.cpp
    ${CMAKE_SOURCE_DIR}/src/editor/lexers/ltxlatexlexer.cpp
    ${CMAKE_SOURCE_DIR}/src/editor/ltxlexerfactory.cpp
    ${CMAKE_SOURCE_DIR}/src/editor/lexers/ltxlsrlexer.cpp
    ${CMAKE_SOURCE_DIR}/src/editor/lexers/ltxnolexer.cpp
    ${CMAKE_SOURCE_DIR}/src/editor/ltxspellchecker.cpp
    ${CMAKE_SOURCE_DIR}/src/editor/lexers/ltxxmllexer.cpp
    ${CMAKE_SOURCE_DIR}/lib/synctex/synctex_parser.c
    ${CMAKE_SOURCE_DIR}/lib/synctex/synctex_parser_utils.c
    ${CMAKE_SOURCE_DIR}/rsc/TeXnical.qrc
)

target_include_directories(TeXnicalTests PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/lib/QScintilla/include"
    "${CMAKE_SOURCE_DIR}/lib/hunspell/include"
    "${CMAKE_SOURCE_DIR}/lib/libgit2/include"
    "${CMAKE_SOURCE_DIR}/lib/synctex"
)

if (TEXNICAL_OS STREQUAL "win32")
    target_include_directories(TeXnicalTests PRIVATE "${CMAKE_SOURCE_DIR}/lib/zlib/include")
    set(TEST_ZLIB_LIB "${ZLIB_LIB}")
else ()
    find_package(ZLIB REQUIRED)
    set(TEST_ZLIB_LIB ZLIB::ZLIB)
endif ()

target_link_libraries(TeXnicalTests PRIVATE
    Qt6::Test
    Qt6::Widgets
    Qt6::Pdf
    Qt6::PdfWidgets
    Qt6::Concurrent
    "${QSCINTILLA_LIB}"
    "${HUNSPELL_LIB}"
    "${LIBGIT2_LIB}"
    "${TEST_ZLIB_LIB}"
)

if (WIN32)
    target_link_libraries(TeXnicalTests PRIVATE shlwapi)
endif (WIN32)

set_target_properties(TeXnicalTests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
    MACOSX_BUNDLE FALSE
    WIN32_EXECUTABLE FALSE
)

add_test(NAME TeXnicalTests COMMAND TeXnicalTests)
if (UNIX AND NOT APPLE)
    set_tests_properties(TeXnicalTests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
endif ()
