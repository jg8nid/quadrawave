cmake_minimum_required(VERSION 3.22)
project(Quadrawave VERSION 0.4.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(QUADRAWAVE_WITH_SOAPYSDR "Build the real SoapySDR backend" ON)
# Select audio I/O at configure time, never in the GUI or DSP.
set(default_pulse_audio OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(default_pulse_audio ON)
endif()
option(QUADRAWAVE_WITH_PULSE_AUDIO "Enable the Linux PulseAudio-compatible backend" ${default_pulse_audio})
if(QUADRAWAVE_WITH_PULSE_AUDIO)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "The PulseAudio backend is currently supported only on Linux")
    endif()
    set(quadrawave_audio_source src/pulse_sink.cpp)
else()
    # Windows: replace this source with the future WASAPI implementation.
    set(quadrawave_audio_source src/unsupported_af_sink.cpp)
    message(STATUS "System audio output disabled; internal Null output available")
endif()
if(WIN32)
    add_compile_definitions(NOMINMAX)
endif()
if(MSVC)
    # Source and test strings include Japanese and Unicode symbols.
    add_compile_options(/utf-8 /Zc:__cplusplus)
endif()
set(QUADRAWAVE_TRANSLATION_LANGUAGES "ja;de;fr" CACHE STRING
    "Semicolon-separated Qt translation languages (e.g. ja;de;fr;zh_CN; empty disables catalog generation)")

find_package(Qt6 6.4.2 REQUIRED COMPONENTS Widgets Network)
find_package(Threads REQUIRED)
# The real-time multirate DSP must keep up even in GUI debugging builds.
if(NOT MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set_source_files_properties(src/am_demod.cpp src/fm_demod.cpp src/ssb_demod.cpp src/cw_demod.cpp src/ecss_demod.cpp src/spectrum_analyzer.cpp PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Debug>:-O2>")
endif()

# Vendored PocketFFT (BSD-3-Clause): no system package or network fetch.
set(pocketfft_dir "${CMAKE_CURRENT_SOURCE_DIR}/third_party/pocketfft")
foreach(file pocketfft_hdronly.h LICENSE.md NOTICE.txt)
    if(NOT EXISTS "${pocketfft_dir}/${file}")
        message(FATAL_ERROR "Missing vendored PocketFFT file: ${pocketfft_dir}/${file}")
    endif()
endforeach()
add_library(quadrawave_spectrum STATIC src/spectrum_analyzer.cpp)
target_include_directories(quadrawave_spectrum SYSTEM PRIVATE "${pocketfft_dir}")
target_compile_definitions(quadrawave_spectrum PRIVATE POCKETFFT_NO_MULTITHREADING POCKETFFT_CACHE_SIZE=4)
target_link_libraries(quadrawave_spectrum PRIVATE Threads::Threads)
if(MSVC)
    target_compile_options(quadrawave_spectrum PRIVATE /W4 /permissive-)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(quadrawave_spectrum PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wformat=2 -Wdouble-promotion)
endif()
# The header's notices include additional copyright holders not in LICENSE.md.
install(FILES "${pocketfft_dir}/LICENSE.md" "${pocketfft_dir}/NOTICE.txt"
    DESTINATION share/doc/quadrawave/pocketfft)

set(quadrawave_common_sources
    src/main_window.cpp src/main_window_rig.cpp src/main_window.hpp src/rig_control.cpp src/ui_language.cpp
    src/audio_recorder.cpp src/sigmf_recorder.cpp src/sigmf_backend.cpp
    src/device_profile.cpp src/device_setting_policy.cpp src/device_worker.cpp src/tuning_controller.cpp
    src/am_demod.cpp src/fm_demod.cpp src/ssb_demod.cpp src/cw_demod.cpp src/ecss_demod.cpp src/dsp_agc.cpp
    src/af_output.cpp ${quadrawave_audio_source} src/spectrum_widget.cpp src/waterfall_widget.cpp
    src/band_plan.cpp src/bookmarks.cpp src/data_transfer.cpp src/frequency_edit.cpp src/s_meter_widget.cpp
    assets/quadrawave.qrc
)
add_executable(quadrawave src/main.cpp ${quadrawave_common_sources})
set_target_properties(quadrawave PROPERTIES AUTOMOC ON AUTORCC ON)
target_compile_definitions(quadrawave PRIVATE QUADRAWAVE_VERSION="${PROJECT_VERSION}")
target_link_libraries(quadrawave PRIVATE Qt6::Widgets Qt6::Network Threads::Threads quadrawave_spectrum)
if(QUADRAWAVE_WITH_SOAPYSDR)
    find_package(SoapySDR 0.8 REQUIRED CONFIG)
    target_sources(quadrawave PRIVATE src/soapy_backend.cpp src/soapy_stream_setup.cpp src/stream_buffer_policy.cpp)
    if(TARGET SoapySDR::SoapySDR)
        target_link_libraries(quadrawave PRIVATE SoapySDR::SoapySDR)
    else()
        target_link_libraries(quadrawave PRIVATE SoapySDR)
    endif()
else()
    target_sources(quadrawave PRIVATE src/simulated_backend.cpp)
    target_compile_definitions(quadrawave PRIVATE QUADRAWAVE_SIMULATION=1)
endif()
if(MSVC)
    target_compile_options(quadrawave PRIVATE /W4 /permissive-)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(quadrawave PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wformat=2 -Wdouble-promotion)
endif()
if(WIN32)
    enable_language(RC)
    target_sources(quadrawave PRIVATE assets/quadrawave.rc)
    set_source_files_properties(assets/quadrawave.rc PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/assets")
endif()
install(TARGETS quadrawave RUNTIME DESTINATION bin)
install(FILES LICENSE COPYRIGHT DESTINATION share/doc/quadrawave)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    install(FILES assets/quadrawave.desktop DESTINATION share/applications)
    install(FILES assets/quadrawave.png DESTINATION share/icons/hicolor/256x256/apps)
    install(FILES assets/quadrawave.svg DESTINATION share/icons/hicolor/scalable/apps)
endif()
# Device-specific live change policies are external, not compiled into the GUI.
# Copy the maintained source on normal builds, or refresh it independently.
add_custom_target(quadrawave_device_settings
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:quadrawave>"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/config/device-settings.json"
        "$<TARGET_FILE_DIR:quadrawave>/device-settings.json"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/config/device-settings.json"
    COMMENT "Copying device setting policies next to Quadrawave"
    VERBATIM)
add_dependencies(quadrawave quadrawave_device_settings)
install(FILES config/device-settings.json DESTINATION share/quadrawave)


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
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        install(FILES ${qm_files} DESTINATION share/quadrawave/translations)
    else()
        install(FILES ${qm_files} DESTINATION bin/translations)
    endif()
endif()

include(CTest)
if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/debian/changelog")
    find_program(DPKG_PARSECHANGELOG_EXECUTABLE dpkg-parsechangelog)
    if(DPKG_PARSECHANGELOG_EXECUTABLE)
        add_test(NAME debian_version_consistency
            COMMAND "${CMAKE_COMMAND}"
                "-DPROJECT_VERSION=${PROJECT_VERSION}"
                "-DCHANGELOG=${CMAKE_CURRENT_SOURCE_DIR}/debian/changelog"
                "-DDPKG_PARSECHANGELOG=${DPKG_PARSECHANGELOG_EXECUTABLE}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_debian_version.cmake")
    endif()
endif()
if(BUILD_TESTING AND NOT QUADRAWAVE_WITH_SOAPYSDR)
    find_package(Qt6 6.4.2 REQUIRED COMPONENTS Test)
    add_executable(quadrawave_gui_test tests/gui_test.cpp ${quadrawave_common_sources} src/simulated_backend.cpp)
    set_target_properties(quadrawave_gui_test PROPERTIES AUTOMOC ON AUTORCC ON)
    target_include_directories(quadrawave_gui_test PRIVATE src)
    target_compile_definitions(quadrawave_gui_test PRIVATE QUADRAWAVE_SIMULATION=1)
    target_link_libraries(quadrawave_gui_test PRIVATE Qt6::Widgets Qt6::Network Qt6::Test Threads::Threads quadrawave_spectrum)
    add_dependencies(quadrawave_gui_test quadrawave_device_settings)
    if(TARGET quadrawave_translations)
        add_dependencies(quadrawave_gui_test quadrawave_translations)
    endif()
    add_test(NAME simulated_gui COMMAND quadrawave_gui_test)
    set_tests_properties(simulated_gui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 40)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_tuning_test tests/tuning_test.cpp src/tuning_controller.cpp)
    target_include_directories(quadrawave_tuning_test PRIVATE src)
    add_test(NAME tuning_policy COMMAND quadrawave_tuning_test)
endif()

if(BUILD_TESTING AND QUADRAWAVE_WITH_SOAPYSDR)
    add_executable(quadrawave_soapy_backend_test tests/soapy_backend_test.cpp src/soapy_backend.cpp
        src/soapy_stream_setup.cpp src/stream_buffer_policy.cpp src/device_setting_policy.cpp src/device_profile.cpp src/tuning_controller.cpp)
    target_include_directories(quadrawave_soapy_backend_test PRIVATE src)
    target_link_libraries(quadrawave_soapy_backend_test PRIVATE Qt6::Core)
    if(TARGET SoapySDR::SoapySDR)
        target_link_libraries(quadrawave_soapy_backend_test PRIVATE SoapySDR::SoapySDR)
    else()
        target_link_libraries(quadrawave_soapy_backend_test PRIVATE SoapySDR)
    endif()
    add_test(NAME soapy_backend_hf_override COMMAND quadrawave_soapy_backend_test)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/test-empty-soapy")
    set_tests_properties(soapy_backend_hf_override PROPERTIES
        ENVIRONMENT "SOAPY_SDR_ROOT=${CMAKE_CURRENT_BINARY_DIR}/test-empty-soapy")
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_iq_queue_test tests/iq_queue_test.cpp)
    target_include_directories(quadrawave_iq_queue_test PRIVATE src)
    target_link_libraries(quadrawave_iq_queue_test PRIVATE Threads::Threads)
    add_test(NAME iq_queue COMMAND quadrawave_iq_queue_test)
    set_tests_properties(iq_queue PROPERTIES TIMEOUT 10)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_iq_level_test tests/iq_level_test.cpp)
    target_include_directories(quadrawave_iq_level_test PRIVATE src)
    add_test(NAME iq_level COMMAND quadrawave_iq_level_test)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_am_test tests/am_test.cpp src/am_demod.cpp)
    target_include_directories(quadrawave_am_test PRIVATE src)
    target_link_libraries(quadrawave_am_test PRIVATE Qt6::Core)
    add_test(NAME am_demod COMMAND quadrawave_am_test)
    set_tests_properties(am_demod PROPERTIES TIMEOUT 20)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_af_output_test tests/af_output_test.cpp src/af_output.cpp ${quadrawave_audio_source})
    target_include_directories(quadrawave_af_output_test PRIVATE src)
    target_link_libraries(quadrawave_af_output_test PRIVATE Qt6::Core Threads::Threads)
    add_test(NAME af_output_switch COMMAND quadrawave_af_output_test)
    set_tests_properties(af_output_switch PROPERTIES TIMEOUT 20)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_fm_test tests/fm_test.cpp src/fm_demod.cpp)
    target_include_directories(quadrawave_fm_test PRIVATE src)
    target_link_libraries(quadrawave_fm_test PRIVATE Qt6::Core)
    add_test(NAME fm_demod COMMAND quadrawave_fm_test)
    set_tests_properties(fm_demod PROPERTIES TIMEOUT 30)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_device_policy_test tests/device_setting_policy_test.cpp src/device_setting_policy.cpp)
    target_include_directories(quadrawave_device_policy_test PRIVATE src)
    target_link_libraries(quadrawave_device_policy_test PRIVATE Qt6::Core)
    add_dependencies(quadrawave_device_policy_test quadrawave_device_settings)
    add_test(NAME device_setting_policy COMMAND quadrawave_device_policy_test)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_ssb_test tests/ssb_test.cpp src/ssb_demod.cpp)
    target_include_directories(quadrawave_ssb_test PRIVATE src)
    target_link_libraries(quadrawave_ssb_test PRIVATE Qt6::Core)
    add_test(NAME ssb_demod COMMAND quadrawave_ssb_test)
    set_tests_properties(ssb_demod PROPERTIES TIMEOUT 20)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_nbfm_test tests/nbfm_test.cpp src/fm_demod.cpp)
    target_include_directories(quadrawave_nbfm_test PRIVATE src)
    target_link_libraries(quadrawave_nbfm_test PRIVATE Qt6::Core)
    add_test(NAME nbfm_demod COMMAND quadrawave_nbfm_test)
    set_tests_properties(nbfm_demod PROPERTIES TIMEOUT 20)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_dsp_agc_test tests/dsp_agc_test.cpp src/dsp_agc.cpp src/am_demod.cpp src/ssb_demod.cpp)
    target_include_directories(quadrawave_dsp_agc_test PRIVATE src)
    target_link_libraries(quadrawave_dsp_agc_test PRIVATE Qt6::Core)
    add_test(NAME dsp_agc COMMAND quadrawave_dsp_agc_test)
    set_tests_properties(dsp_agc PROPERTIES TIMEOUT 20)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_ecss_test tests/ecss_test.cpp src/ecss_demod.cpp)
    target_include_directories(quadrawave_ecss_test PRIVATE src)
    target_link_libraries(quadrawave_ecss_test PRIVATE Qt6::Core)
    add_test(NAME ecss_demod COMMAND quadrawave_ecss_test)
    set_tests_properties(ecss_demod PROPERTIES TIMEOUT 20)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_spectrum_test tests/spectrum_test.cpp)
    target_link_libraries(quadrawave_spectrum_test PRIVATE quadrawave_spectrum)
    target_include_directories(quadrawave_spectrum_test PRIVATE src)
    add_test(NAME spectrum_fft COMMAND quadrawave_spectrum_test)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_sro_test tests/sro_test.cpp)
    target_include_directories(quadrawave_sro_test PRIVATE src)
    target_link_libraries(quadrawave_sro_test PRIVATE Qt6::Core)
    add_test(NAME sro_control COMMAND quadrawave_sro_test)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_sigmf_backend_test tests/sigmf_backend_test.cpp src/sigmf_backend.cpp src/sigmf_recorder.cpp)
    target_include_directories(quadrawave_sigmf_backend_test PRIVATE src)
    target_link_libraries(quadrawave_sigmf_backend_test PRIVATE Qt6::Core Threads::Threads)
    add_test(NAME sigmf_backend COMMAND quadrawave_sigmf_backend_test)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_s_meter_test tests/s_meter_test.cpp src/am_demod.cpp src/ssb_demod.cpp src/cw_demod.cpp src/ecss_demod.cpp src/fm_demod.cpp)
    target_include_directories(quadrawave_s_meter_test PRIVATE src)
    target_link_libraries(quadrawave_s_meter_test PRIVATE Qt6::Core)
    add_test(NAME s_meter COMMAND quadrawave_s_meter_test)
    set_tests_properties(s_meter PROPERTIES TIMEOUT 30)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_device_display_name_test tests/device_display_name_test.cpp)
    target_include_directories(quadrawave_device_display_name_test PRIVATE src)
    add_test(NAME device_display_name COMMAND quadrawave_device_display_name_test)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_cw_test tests/cw_test.cpp src/cw_demod.cpp)
    target_include_directories(quadrawave_cw_test PRIVATE src)
    target_link_libraries(quadrawave_cw_test PRIVATE Qt6::Core)
    add_test(NAME cw_demod COMMAND quadrawave_cw_test)
    set_tests_properties(cw_demod PROPERTIES TIMEOUT 30)
endif()

if(BUILD_TESTING)
    add_executable(quadrawave_stream_buffer_test tests/stream_buffer_test.cpp src/stream_buffer_policy.cpp)
    target_include_directories(quadrawave_stream_buffer_test PRIVATE src)
    add_test(NAME stream_buffer_policy COMMAND quadrawave_stream_buffer_test)
endif()

if(BUILD_TESTING AND QUADRAWAVE_WITH_SOAPYSDR)
    add_executable(quadrawave_soapy_stream_test tests/soapy_stream_test.cpp src/soapy_stream_setup.cpp src/stream_buffer_policy.cpp)
    target_include_directories(quadrawave_soapy_stream_test PRIVATE src)
    if(TARGET SoapySDR::SoapySDR)
        target_link_libraries(quadrawave_soapy_stream_test PRIVATE SoapySDR::SoapySDR)
    else()
        target_link_libraries(quadrawave_soapy_stream_test PRIVATE SoapySDR)
    endif()
    add_test(NAME soapy_stream_setup COMMAND quadrawave_soapy_stream_test)
endif()
