cmake_minimum_required(VERSION 3.22)
project(Quadrawave VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(QUADRAWAVE_WITH_SOAPYSDR "Build the real SoapySDR backend" ON)
set(QUADRAWAVE_TRANSLATION_LANGUAGES "ja" CACHE STRING
    "Semicolon-separated Qt translation languages (e.g. ja;de;fr;zh_CN; empty disables catalog generation)")

find_package(Qt6 6.4.2 REQUIRED COMPONENTS Widgets)
find_package(Threads REQUIRED)
# The real-time multirate DSP must keep up even in GUI debugging builds.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set_source_files_properties(src/am_demod.cpp PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Debug>:-O2>")
endif()

add_executable(quadrawave
    src/main.cpp src/main_window.cpp src/main_window.hpp src/ui_language.cpp src/sigmf_recorder.cpp src/device_profile.cpp src/device_worker.cpp src/tuning_controller.cpp src/am_demod.cpp src/af_output.cpp
)
set_target_properties(quadrawave PROPERTIES AUTOMOC ON)
target_link_libraries(quadrawave PRIVATE Qt6::Widgets Threads::Threads)
if(QUADRAWAVE_WITH_SOAPYSDR)
    find_package(SoapySDR 0.8 REQUIRED CONFIG)
    target_sources(quadrawave PRIVATE src/soapy_backend.cpp)
    if(TARGET SoapySDR::SoapySDR)
        target_link_libraries(quadrawave PRIVATE SoapySDR::SoapySDR)
    else()
        target_link_libraries(quadrawave PRIVATE SoapySDR)
    endif()
else()
    target_sources(quadrawave PRIVATE src/simulated_backend.cpp)
    target_compile_definitions(quadrawave PRIVATE QUADRAWAVE_SIMULATION=1)
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(quadrawave PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wformat=2 -Wdouble-promotion)
elseif(MSVC)
    target_compile_options(quadrawave PRIVATE /W4 /permissive-)
endif()
install(TARGETS quadrawave RUNTIME DESTINATION bin)

# TS files are editable source files; explicitly update them with lupdate.
# Ordinary builds compile existing catalogs without rewriting TS files.
if(QUADRAWAVE_TRANSLATION_LANGUAGES)
    find_package(Qt6 6.4.2 REQUIRED COMPONENTS LinguistTools)
    set(translation_dir "${CMAKE_CURRENT_SOURCE_DIR}/translations")
    # Staging avoids copying a file onto itself on single-config generators.
    set(qm_stage_dir "${CMAKE_CURRENT_BINARY_DIR}/i18n-qm/$<CONFIG>")
    set(qm_files "")
    set(translation_languages ${QUADRAWAVE_TRANSLATION_LANGUAGES})
    list(REMOVE_DUPLICATES translation_languages)
    add_custom_target(update_translations)
    foreach(lang IN LISTS translation_languages)
        if(NOT lang MATCHES "^[a-z][a-z][a-z]?(_[A-Za-z0-9]+)*$")
            message(FATAL_ERROR "Invalid translation language '${lang}' (e.g. ja or zh_CN)")
        endif()
        set(ts_file "${translation_dir}/quadrawave_${lang}.ts")
        set(qm_file "${qm_stage_dir}/quadrawave_${lang}.qm")

        add_custom_target(update_ts_${lang}
            COMMAND ${CMAKE_COMMAND} -E make_directory "${translation_dir}"
            COMMAND Qt6::lupdate
                -source-language en -target-language "${lang}"
                -locations relative
                "${CMAKE_CURRENT_SOURCE_DIR}/src" -ts "${ts_file}"
            COMMENT "Updating ${lang} translation source"
            VERBATIM
        )
        add_dependencies(update_translations update_ts_${lang})
        if(NOT EXISTS "${ts_file}")
            message(STATUS "Missing ${ts_file}: build target update_ts_${lang} before the normal build")
        endif()

        add_custom_command(
            OUTPUT "${qm_file}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${qm_stage_dir}"
            COMMAND Qt6::lrelease "${ts_file}" -qm "${qm_file}"
            DEPENDS "${ts_file}" Qt6::lrelease
            COMMENT "Compiling ${lang} translation catalog"
            VERBATIM
        )
        list(APPEND qm_files "${qm_file}")
    endforeach()

    # TARGET_FILE_DIR is evaluated for the selected configuration (e.g. Debug).
    # This works also when building only the application's target.
    add_custom_target(quadrawave_translations
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:quadrawave>/translations"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${qm_files}
            "$<TARGET_FILE_DIR:quadrawave>/translations"
        DEPENDS ${qm_files}
        COMMENT "Copying translation catalogs next to Quadrawave"
        VERBATIM
    )
    add_dependencies(quadrawave quadrawave_translations)
    install(FILES ${qm_files} DESTINATION bin/translations)
endif()

include(CTest)
if(BUILD_TESTING AND NOT QUADRAWAVE_WITH_SOAPYSDR)
    find_package(Qt6 6.4.2 REQUIRED COMPONENTS Test)
    add_executable(quadrawave_gui_test tests/gui_test.cpp src/main_window.cpp src/ui_language.cpp src/sigmf_recorder.cpp src/device_profile.cpp src/device_worker.cpp src/tuning_controller.cpp src/am_demod.cpp src/af_output.cpp src/simulated_backend.cpp)
    set_target_properties(quadrawave_gui_test PROPERTIES AUTOMOC ON)
    target_include_directories(quadrawave_gui_test PRIVATE src)
    target_compile_definitions(quadrawave_gui_test PRIVATE QUADRAWAVE_SIMULATION=1)
    target_link_libraries(quadrawave_gui_test PRIVATE Qt6::Widgets Qt6::Test Threads::Threads)
    add_test(NAME simulated_gui COMMAND quadrawave_gui_test)
    set_tests_properties(simulated_gui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_tuning_test tests/tuning_test.cpp src/tuning_controller.cpp)
    target_include_directories(quadrawave_tuning_test PRIVATE src)
    add_test(NAME tuning_policy COMMAND quadrawave_tuning_test)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_iq_queue_test tests/iq_queue_test.cpp)
    target_include_directories(quadrawave_iq_queue_test PRIVATE src)
    target_link_libraries(quadrawave_iq_queue_test PRIVATE Threads::Threads)
    add_test(NAME iq_queue COMMAND quadrawave_iq_queue_test)
    set_tests_properties(iq_queue PROPERTIES TIMEOUT 10)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_am_test tests/am_test.cpp src/am_demod.cpp)
    target_include_directories(quadrawave_am_test PRIVATE src)
    target_link_libraries(quadrawave_am_test PRIVATE Qt6::Core)
    add_test(NAME am_demod COMMAND quadrawave_am_test)
    set_tests_properties(am_demod PROPERTIES TIMEOUT 20)
endif()
