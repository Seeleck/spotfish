cmake_minimum_required(VERSION 3.22)
project(spotfish VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(CutefishToolkit REQUIRED)
find_package(CutefishFiles REQUIRED)
find_package(Threads REQUIRED)

add_library(cutefish_spotlight_core STATIC
    src/calculator.cpp
    src/calculator.h
    src/search_engine.cpp
    src/search_engine.h
    src/spotlight_window.cpp
    src/spotlight_window.h
)

add_library(spotfish_core ALIAS cutefish_spotlight_core)
add_library(cutefish_spotfish_core ALIAS cutefish_spotlight_core)

target_include_directories(cutefish_spotlight_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(cutefish_spotlight_core
    PUBLIC
        Cutefish::Toolkit
        Cutefish::ToolkitBase
        Cutefish::Files
        Threads::Threads
)

add_executable(cutefish-spotlight
    src/main.cpp
)
add_executable(cutefish-spotfish
    src/main.cpp
)
add_executable(spotfish
    src/main.cpp
)

foreach(t cutefish-spotlight cutefish-spotfish spotfish)
    target_link_libraries(${t}
        PRIVATE
            cutefish_spotlight_core
    )
endforeach()

enable_testing()

add_executable(cutefish_spotlight_tests
    tests/test_spotlight.cpp
)

target_link_libraries(cutefish_spotlight_tests
    PRIVATE
        cutefish_spotlight_core
)

add_test(NAME cutefish_spotlight_tests COMMAND cutefish_spotlight_tests)

# Drives the window with the toolkit's TestDriver: clicks the result buttons
# and scrolls the results, which the plain headless test never does.
add_executable(spotfish_pointer_tests
    tests/test_pointer.cpp
)

target_link_libraries(spotfish_pointer_tests
    PRIVATE
        cutefish_spotlight_core
)

add_test(NAME spotfish_pointer_tests COMMAND spotfish_pointer_tests)

# Shows the launcher pre-filled with results, to screenshot the expanded
# state. A development tool, not installed.
add_executable(spotfish_preview tools/preview.cpp)
target_link_libraries(spotfish_preview PRIVATE cutefish_spotlight_core)

# A bare window with none of the launcher's chrome, to tell what the


include(GNUInstallDirs)

# Compile .po -> .mo and install them
find_program(MSGFMT_EXECUTABLE msgfmt)
if(MSGFMT_EXECUTABLE)
    # Every catalogue in po/ is built, so adding a language needs no change here.
    file(GLOB PO_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/po/*.po)
    set(MO_FILES)
    foreach(PO_FILE ${PO_FILES})
        get_filename_component(PO_NAME ${PO_FILE} NAME_WE)
        set(MO_DIR ${CMAKE_CURRENT_BINARY_DIR}/locale/${PO_NAME}/LC_MESSAGES)
        set(MO_FILE ${MO_DIR}/spotlight.mo)
        add_custom_command(
            OUTPUT ${MO_FILE}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${MO_DIR}
            COMMAND ${MSGFMT_EXECUTABLE} -o ${MO_FILE} ${PO_FILE}
            DEPENDS ${PO_FILE}
            COMMENT "Compiling ${PO_NAME}.po"
        )
        list(APPEND MO_FILES ${MO_FILE})
        install(FILES ${MO_FILE} DESTINATION ${CMAKE_INSTALL_LOCALEDIR}/${PO_NAME}/LC_MESSAGES/)
    endforeach()
    add_custom_target(translations ALL DEPENDS ${MO_FILES})
endif()

install(TARGETS cutefish-spotlight cutefish-spotfish spotfish RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/cutefish-spotlight.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/spotfish.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/icons/spotfish.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(PROGRAMS tools/spotfish-shortcut.py DESTINATION ${CMAKE_INSTALL_BINDIR})
