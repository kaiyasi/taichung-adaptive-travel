#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <string>

namespace taichung {

// Based on the Taichung City Government regional map.
enum class Region {
    CENTRAL_CITY,
    TUN_DISTRICTS,
    MOUNTAIN_LINE,
    COASTAL_LINE,
    UNKNOWN,
};

inline constexpr std::array<Region, 4> kRegions = {
    Region::CENTRAL_CITY,
    Region::TUN_DISTRICTS,
    Region::MOUNTAIN_LINE,
    Region::COASTAL_LINE,
};

inline std::string regionLabel(Region region) {
    switch (region) {
        case Region::CENTRAL_CITY: return "Central City";
        case Region::TUN_DISTRICTS: return "Tun Districts";
        case Region::MOUNTAIN_LINE: return "Mountain Line";
        case Region::COASTAL_LINE: return "Coastal Line";
        case Region::UNKNOWN: return "";
    }
    return "";
}

inline std::string normalizeName(std::string value) {
    const auto first = std::find_if_not(value.begin(), value.end(),
                                        [](unsigned char character) {
                                            return std::isspace(character);
                                        });
    value.erase(value.begin(), first);
    const auto last = std::find_if_not(value.rbegin(), value.rend(),
                                       [](unsigned char character) {
                                           return std::isspace(character);
                                       }).base();
    value.erase(last, value.end());
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char character) {
                       return static_cast<char>(std::tolower(character));
                   });
    return value;
}

inline Region regionFromName(const std::string& name) {
    const std::string normalized = normalizeName(name);
    if (normalized == "central city" || normalized == "city center") {
        return Region::CENTRAL_CITY;
    }
    if (normalized == "tun districts" || normalized == "tun area") {
        return Region::TUN_DISTRICTS;
    }
    if (normalized == "mountain line") return Region::MOUNTAIN_LINE;
    if (normalized == "coastal line" || normalized == "coast line" ||
        normalized == "coastline") {
        return Region::COASTAL_LINE;
    }
    return Region::UNKNOWN;
}

inline Region regionForDistrict(const std::string& district) {
    std::string normalized = normalizeName(district);
    constexpr char kDistrictSuffix[] = " district";
    const std::string suffix = kDistrictSuffix;
    if (normalized.size() >= suffix.size() &&
        normalized.compare(normalized.size() - suffix.size(), suffix.size(),
                           suffix) == 0) {
        normalized.erase(normalized.size() - suffix.size());
    }

    if (normalized == "central" || normalized == "east" ||
        normalized == "west" || normalized == "south" ||
        normalized == "north") {
        return Region::CENTRAL_CITY;
    }
    if (normalized == "xitun" || normalized == "nantun" ||
        normalized == "beitun" || normalized == "taiping" ||
        normalized == "dali" || normalized == "wufeng" ||
        normalized == "wuri") {
        return Region::TUN_DISTRICTS;
    }
    if (normalized == "fengyuan" || normalized == "houli" ||
        normalized == "shengang" || normalized == "daya" ||
        normalized == "tanzi" || normalized == "shigang" ||
        normalized == "dongshi" || normalized == "xinshe" ||
        normalized == "heping") {
        return Region::MOUNTAIN_LINE;
    }
    if (normalized == "dajia" || normalized == "daan" ||
        normalized == "waipu" || normalized == "qingshui" ||
        normalized == "wuqi" || normalized == "shalu" ||
        normalized == "longjing" || normalized == "dadu") {
        return Region::COASTAL_LINE;
    }
    return Region::UNKNOWN;
}

}  // namespace taichung
