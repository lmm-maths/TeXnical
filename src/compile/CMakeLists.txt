target_sources(TeXnical
    PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/ltxcompiler.cpp
    ${CMAKE_CURRENT_LIST_DIR}/ltxcompiler.h
    ${CMAKE_CURRENT_LIST_DIR}/ltxlogparser.cpp
    ${CMAKE_CURRENT_LIST_DIR}/ltxlogparser.h
    ${CMAKE_CURRENT_LIST_DIR}/ltxpackagemanager.cpp
    ${CMAKE_CURRENT_LIST_DIR}/ltxpackagemanager.h
    ${CMAKE_CURRENT_LIST_DIR}/ltxsynctex.cpp
    ${CMAKE_CURRENT_LIST_DIR}/ltxsynctex.h
    ${CMAKE_CURRENT_LIST_DIR}/ltxtexlivemanager.cpp
    ${CMAKE_CURRENT_LIST_DIR}/ltxtexlivemanager.h
)

