#pragma once

#include <string>

#include "common/Location.hpp"

struct Interest {
    double nature = 0.5;
    double culture = 0.5;
    double food = 0.5;
    double urban = 0.5;
    double art = 0.5;
};

struct TravelStyle {
    double activity = 0.5;
    double travelTolerance = 0.5;
    double stayDuration = 0.5;
};

struct TravelContext {
    std::string transportation;
    std::string preferredRegion;
    int availableHours = 0;
    Location startLocation;
    std::string startLocationName;
    bool hasStartLocation = false;
};

struct UserProfile {
    Interest interest;
    TravelStyle travelstyle;
    TravelContext travelcontext;
};
