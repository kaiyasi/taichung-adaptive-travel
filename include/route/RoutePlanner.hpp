#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "attraction/Attraction.hpp"
#include "profile/UserProfile.hpp"
#include "route/Route.hpp"
#include "route/TransitNetwork.hpp"

class RoutePlanner {
public:
    Route plan(const UserProfile& profile,
               const std::vector<Attraction>& attractions) const;

    // Rebuild a route from a fixed stop order (used for the runner-up).
    Route materialize(const UserProfile& profile,
                      const std::vector<Attraction>& attractions,
                      const std::vector<int>& attractionIndices) const;

    double matchScore(const UserProfile& profile,
                      const Attraction& attraction) const;

private:
    static constexpr double kTravelPenalty = 0.001;
    static constexpr double kOverBudgetPenalty = 0.004;
    static constexpr double kFillWeight = 0.2;
    static constexpr double kMaxVisitMinutes = 240.0;
    // Route length is limited by time; these are just safety caps.
    static constexpr int kMaxStops = 12;
    static constexpr double kTimeTolerance = 0.10;
    static constexpr int kMinToleranceMinutes = 15;
    static constexpr std::size_t kMaxSearchNodes = 3000000;
    static constexpr std::size_t kMaxCandidates = 16;

    TransitNetwork transitNetwork_;

    struct SearchContext;

    void search(SearchContext& context,
                std::vector<int>& current,
                std::vector<bool>& used,
                std::vector<int>& legMinutes,
                std::vector<double>& legKm,
                int travelMinutes,
                int visitMinutes,
                double matchScore) const;

    std::string chooseRegion(const UserProfile& profile,
                             const std::vector<Attraction>& attractions) const;
    static double cosineSimilarity(const Interest& user, const Interests& attraction);
};
