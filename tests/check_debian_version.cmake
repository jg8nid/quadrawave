# SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
# SPDX-License-Identifier: GPL-3.0-or-later

if(NOT DEFINED PROJECT_VERSION OR NOT DEFINED CHANGELOG OR NOT DEFINED DPKG_PARSECHANGELOG)
    message(FATAL_ERROR "PROJECT_VERSION, CHANGELOG and DPKG_PARSECHANGELOG are required")
endif()
execute_process(
    COMMAND "${DPKG_PARSECHANGELOG}" -l "${CHANGELOG}" -S Version
    RESULT_VARIABLE result OUTPUT_VARIABLE debian_version ERROR_VARIABLE error
    OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT result EQUAL 0 OR debian_version STREQUAL "")
    message(FATAL_ERROR "Cannot read Debian version: ${error}")
endif()
# Ignore the optional epoch and Debian/Ubuntu revision. Snapshot suffixes are
# allowed after the exact project version, e.g. 0.2.1+git... or 0.2.1~rc1.
string(REGEX REPLACE "^[0-9]+:" "" upstream_version "${debian_version}")
string(REGEX REPLACE "-[^-]+$" "" upstream_version "${upstream_version}")
string(FIND "${upstream_version}" "${PROJECT_VERSION}+" plus_suffix)
string(FIND "${upstream_version}" "${PROJECT_VERSION}~" tilde_suffix)
if(NOT upstream_version STREQUAL PROJECT_VERSION AND NOT plus_suffix EQUAL 0 AND NOT tilde_suffix EQUAL 0)
    message(FATAL_ERROR "Debian upstream version ${upstream_version} does not match project version ${PROJECT_VERSION}")
endif()
message(STATUS "Project ${PROJECT_VERSION} matches Debian version ${debian_version}")
