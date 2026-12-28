cmake_minimum_required(VERSION 3.21)
project(dice VERSION 0.1.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(_dice_version_header "${CMAKE_CURRENT_SOURCE_DIR}/include/dice/version.hpp")
file(READ "${_dice_version_header}" _dice_version_hpp)
foreach(_dice_define IN ITEMS
    "#define DICE_VERSION_MAJOR ${PROJECT_VERSION_MAJOR}"
    "#define DICE_VERSION_MINOR ${PROJECT_VERSION_MINOR}"
    "#define DICE_VERSION_PATCH ${PROJECT_VERSION_PATCH}"
    "#define DICE_VERSION \"${PROJECT_VERSION}\""
)
    string(FIND "${_dice_version_hpp}" "${_dice_define}" _dice_define_pos)
    if(_dice_define_pos EQUAL -1)
        message(FATAL_ERROR
            "${_dice_version_header} is missing '${_dice_define}'. "
            "Keep it in sync with project(dice VERSION ${PROJECT_VERSION}).")
    endif()
endforeach()

find_package(odds 0.1.1 QUIET)
if(NOT odds_FOUND)
    set(_dice_odds_candidates
        "${DICE_ODDS_ROOT}"
        "${CMAKE_CURRENT_SOURCE_DIR}/../odds"
    )
    foreach(_dice_odds_root IN LISTS _dice_odds_candidates)
        if(_dice_odds_root AND EXISTS "${_dice_odds_root}/CMakeLists.txt")
            set(_dice_odds_version_header "${_dice_odds_root}/include/odds/version.hpp")
            if(NOT EXISTS "${_dice_odds_version_header}")
                message(FATAL_ERROR
                    "odds checkout at '${_dice_odds_root}' is missing ${_dice_odds_version_header}")
            endif()
            file(READ "${_dice_odds_version_header}" _dice_odds_version_hpp)
            if(NOT _dice_odds_version_hpp MATCHES "#define ODDS_VERSION \"([0-9]+\\.[0-9]+\\.[0-9]+)\"")
                message(FATAL_ERROR
                    "odds checkout at '${_dice_odds_root}' has an unreadable ODDS_VERSION")
            endif()
            set(_dice_odds_source_version "${CMAKE_MATCH_1}")
            if(_dice_odds_source_version VERSION_LESS "0.1.1")
                message(FATAL_ERROR
                    "odds ${_dice_odds_source_version} at '${_dice_odds_root}' is too old; "
                    "dice requires odds 0.1.1 or newer.")
            endif()
            add_subdirectory("${_dice_odds_root}" "${CMAKE_CURRENT_BINARY_DIR}/odds")
            set(odds_FOUND TRUE)
            break()
        endif()
    endforeach()
endif()
if(NOT TARGET odds::odds)
    message(FATAL_ERROR
        "odds 0.1.1 was not found. Install it, or set DICE_ODDS_ROOT to a checkout.")
endif()

add_library(dice INTERFACE)
add_library(dice::dice ALIAS dice)
target_include_directories(dice INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(dice INTERFACE cxx_std_20)
target_link_libraries(dice INTERFACE odds::odds)

function(dice_enable_warnings target)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

option(DICE_BUILD_TESTS "Build dice tests" ${PROJECT_IS_TOP_LEVEL})
option(DICE_BUILD_CLI "Build the dice command-line tool" ${PROJECT_IS_TOP_LEVEL})

if(DICE_BUILD_CLI)
    add_executable(dice_cli src/main.cpp)
    set_target_properties(dice_cli PROPERTIES OUTPUT_NAME dice)
    target_link_libraries(dice_cli PRIVATE dice)
    dice_enable_warnings(dice_cli)
    install(TARGETS dice_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if(DICE_BUILD_TESTS)
    add_executable(dice_bigint_test tests/bigint_test.cpp)
    target_link_libraries(dice_bigint_test PRIVATE dice)
    target_include_directories(dice_bigint_test PRIVATE tests)
    dice_enable_warnings(dice_bigint_test)

    add_executable(dice_analyze_build_test tests/analyze_build_test.cpp)
    target_link_libraries(dice_analyze_build_test PRIVATE dice)
    target_include_directories(dice_analyze_build_test PRIVATE tests
        ${CMAKE_CURRENT_SOURCE_DIR}/src)
    dice_enable_warnings(dice_analyze_build_test)

    add_executable(dice_long_double_test tests/long_double_test.cpp)
    target_link_libraries(dice_long_double_test PRIVATE dice)
    target_include_directories(dice_long_double_test PRIVATE tests)
    dice_enable_warnings(dice_long_double_test)

    enable_testing()
    add_test(NAME dice_bigint_test COMMAND dice_bigint_test)
    add_test(NAME dice_long_double_test COMMAND dice_long_double_test)
    add_test(NAME dice_analyze_build_test COMMAND dice_analyze_build_test)

    if(DICE_BUILD_CLI)
        add_executable(dice_cli_test tests/cli_test.cpp)
        target_link_libraries(dice_cli_test PRIVATE dice)
        target_include_directories(dice_cli_test PRIVATE tests)
        dice_enable_warnings(dice_cli_test)
        add_test(NAME dice_cli_test COMMAND dice_cli_test $<TARGET_FILE:dice_cli>)

        find_program(DICE_PYTHON3 NAMES python3)
        if(DICE_PYTHON3)
            add_test(
                NAME dice_analyze_json
                COMMAND ${DICE_PYTHON3}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/validate_analyze_json.py
                    $<TARGET_FILE:dice_cli>
            )
            add_test(
                NAME dice_odds_json
                COMMAND ${DICE_PYTHON3}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/validate_odds_json.py
                    $<TARGET_FILE:dice_cli>
            )
        endif()
    endif()
endif()

install(TARGETS dice
    EXPORT diceTargets
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY include/dice
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    FILES_MATCHING PATTERN "*.hpp"
)
install(EXPORT diceTargets
    FILE diceTargets.cmake
    NAMESPACE dice::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/dice
)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/diceConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/diceConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/dice
)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/diceConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/diceConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/diceConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/dice
)
