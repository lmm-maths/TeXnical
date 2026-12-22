add_subdirectory(lexers)

target_sources(TeXnical
    PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/ltxbibapis.cpp
    ${CMAKE_CURRENT_LIST_DIR}/ltxbibapis.h
    ${CMAKE_CURRENT_LIST_DIR}/ltxcolorscheme.cpp
    ${CMAKE_CURRENT_LIST_DIR}/ltxcolorscheme.h
    ${CMAKE_CURRENT_LIST_DIR}/ltxcwlapis.cpp
    ${CMAKE_CURRENT_LIST_DIR}/ltxcwlapis.h
    ${CMAKE_CURRENT_LIST_DIR}/ltxcwldatabase.cpp
    ${CMAKE_CURRENT_LIST_DIR}/ltxcwldatabase.h
    ${CMAKE_CURRENT_LIST_DIR}/ltxeditor.cpp
    ${CMAKE_CURRENT_LIST_DIR}/ltxeditor.h
    ${CMAKE_CURRENT_LIST_DIR}/ltxlexerfactory.cpp
    ${CMAKE_CURRENT_LIST_DIR}/ltxlexerfactory.h
    ${CMAKE_CURRENT_LIST_DIR}/ltxspellchecker.cpp
    ${CMAKE_CURRENT_LIST_DIR}/ltxspellchecker.h
)

