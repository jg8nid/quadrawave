// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "device_display_name.hpp"
#include "test_support.hpp"
int main() {
    check(qw::deviceDisplayName({{"manufacturer","RTLSDRBlog"},{"product","Blog V4"},{"serial","123"}})=="RTL-SDR Blog V4 :: 123","RTL-SDR name");
    check(qw::deviceDisplayName({{"label","Receiver"}})=="Receiver","Driver label");
    check(qw::deviceDisplayName({})=="Unnamed device","Empty device name");
}
