// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <map>
#include <string>

namespace qw {
// Only apply a model-specific spelling when the driver explicitly identifies
// both manufacturer and product. Device selection and profile IDs are separate.
inline std::string deviceDisplayName(const std::map<std::string,std::string>& args) {
    const auto get=[&](const char* key) -> std::string {const auto it=args.find(key);return it==args.end()?std::string{}:it->second;};
    const auto manufacturer=get("manufacturer"),product=get("product"),serial=get("serial");
    if(manufacturer=="RTLSDRBlog" && product=="Blog V4")
        return std::string("RTL-SDR Blog V4")+(serial.empty()?std::string{}:" :: "+serial);
    if(const auto name=get("label");!name.empty()) return name;
    if(!product.empty()) {
        std::string name=product;
        if(!manufacturer.empty() && product.find(manufacturer)==std::string::npos) name=manufacturer+" "+product;
        if(!serial.empty()) name+=" :: "+serial;
        return name;
    }
    std::string result;
    for(const auto& [key,value]:args) {if(!result.empty())result+=", ";result+=key+"="+value;}
    return result.empty()?"Unnamed device":result;
}
}
