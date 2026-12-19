#pragma once

#include <string>

#include "common/Location.hpp"

struct Interests {
    double nature = 0.0;
    double culture = 0.0;
    double food = 0.0;
    double urban = 0.0;
    double art = 0.0;
};

struct Attraction {
    std::string name;
    std::string address;
    std::string district;
    Location location;
    Interests interests;
    double activity = 0.0;
    int visitDurationMin = 0;
    std::string openingHours;
    // short tip shown under the stop name
    std::string hook;
};
