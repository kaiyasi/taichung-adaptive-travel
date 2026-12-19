#pragma once

#include <cstddef>
#include <string>
#include <vector>

struct PlanningTrace {
    bool regionChosenByPlanner = false;
    std::string anchorName;
    double anchorScore = 0.0;
    int anchorOriginMinutes = 0;
    std::size_t candidatesRanked = 0;
    std::size_t candidatesSearched = 0;
    std::size_t routesCompared = 0;
};

struct RouteSummary {
    std::vector<int> attractionIndices;
    double matchTotal = 0.0;
    double score = 0.0;
    int totalMinutes = 0;
    int overBudgetMinutes = 0;
};

struct Route {
    std::vector<int> attractionIndices;
    // legs[i]: previous point -> stop i
    std::vector<int> legMinutes;
    std::vector<double> legKm;
    std::string region;
    std::string transportation;
    std::string startLocationName;
    int availableMinutes = 0;
    // minutes after midnight
    int departureMinutes = 0;
    int travelMinutes = 0;
    int visitMinutes = 0;
    int totalMinutes = 0;
    int overBudgetMinutes = 0;
    // 10% of available time, min 15 min
    int toleranceMinutes = 0;
    double travelKm = 0.0;
    double matchTotal = 0.0;
    double score = 0.0;
    PlanningTrace trace;
    RouteSummary runnerUp;
};
