#include "route/RoutePlanner.hpp"

#include "common/TaichungRegion.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

double RoutePlanner::cosineSimilarity(const Interest& user,
                                      const Interests& attraction) {
    const double dot = user.nature * attraction.nature +
                       user.culture * attraction.culture +
                       user.food * attraction.food +
                       user.urban * attraction.urban +
                       user.art * attraction.art;
    const double userNorm = std::sqrt(user.nature * user.nature +
                                      user.culture * user.culture +
                                      user.food * user.food +
                                      user.urban * user.urban +
                                      user.art * user.art);
    const double attractionNorm = std::sqrt(attraction.nature * attraction.nature +
                                            attraction.culture * attraction.culture +
                                            attraction.food * attraction.food +
                                            attraction.urban * attraction.urban +
                                            attraction.art * attraction.art);
    if (userNorm == 0.0 || attractionNorm == 0.0) return 0.0;
    return dot / (userNorm * attractionNorm);
}

double RoutePlanner::matchScore(const UserProfile& profile,
                                const Attraction& attraction) const {
    const double interestScore = cosineSimilarity(profile.interest,
                                                  attraction.interests);
    const double activityDifference =
        std::abs(profile.travelstyle.activity - attraction.activity);
    const double activityScore = 1.0 - activityDifference;

    const double visitNorm = std::min(attraction.visitDurationMin / kMaxVisitMinutes,
                                      1.0);
    const double durationDifference =
        std::abs(profile.travelstyle.stayDuration - visitNorm);
    const double durationScore = 1.0 - durationDifference;

    return 0.6 * interestScore + 0.2 * activityScore + 0.2 * durationScore;
}

std::string RoutePlanner::chooseRegion(
    const UserProfile& profile,
    const std::vector<Attraction>& attractions) const {
    int bestIndex = -1;
    double bestMatch = -1.0;
    int bestTravelMinutes = std::numeric_limits<int>::max();

    for (int i = 0; i < static_cast<int>(attractions.size()); ++i) {
        if (taichung::regionForDistrict(attractions[i].district) ==
            taichung::Region::UNKNOWN) {
            continue;
        }

        const double score = matchScore(profile, attractions[i]);
        const int travel = profile.travelcontext.hasStartLocation
                               ? transitNetwork_.estimateTravelMinutes(
                                     profile.travelcontext.transportation,
                                     profile.travelcontext.startLocation,
                                     attractions[i].location)
                               : 0;
        if (score > bestMatch ||
            (std::abs(score - bestMatch) < 1e-9 && travel < bestTravelMinutes)) {
            bestIndex = i;
            bestMatch = score;
            bestTravelMinutes = travel;
        }
    }

    if (bestIndex < 0) return "";
    return taichung::regionLabel(
        taichung::regionForDistrict(attractions[bestIndex].district));
}

// DFS state.
struct RoutePlanner::SearchContext {
    const std::vector<Attraction>* candidates = nullptr;
    const std::vector<int>* originalIndices = nullptr;
    const UserProfile* profile = nullptr;
    Location startLocation;
    bool hasStartLocation = false;
    int availableMinutes = 0;
    std::size_t routesCompared = 0;
    // Precomputed leg times/distances.
    std::vector<int> originMinutes;
    std::vector<double> originKm;
    std::vector<std::vector<int>> pairMinutes;
    std::vector<std::vector<double>> pairKm;
    Route bestWithin;
    Route bestOver;
    // Top routes within budget, used to pick a runner-up.
    std::vector<Route> bestRoutes;
};

namespace {

constexpr std::size_t kBestRoutesKept = 8;

// Minutes outside available time +/- 10% (min 15). 0 = fits.
int toleranceFor(int availableMinutes, double tolerance,
                 int minToleranceMinutes) {
    return std::max(minToleranceMinutes,
                    static_cast<int>(std::ceil(availableMinutes * tolerance)));
}

int minutesOutsideWindow(int totalMinutes, int availableMinutes,
                         double tolerance, int minToleranceMinutes) {
    const int slack =
        toleranceFor(availableMinutes, tolerance, minToleranceMinutes);
    if (totalMinutes > availableMinutes + slack) {
        return totalMinutes - (availableMinutes + slack);
    }
    if (totalMinutes < availableMinutes - slack) {
        return (availableMinutes - slack) - totalMinutes;
    }
    return 0;
}

bool sameStopSet(const std::vector<int>& left, const std::vector<int>& right) {
    if (left.size() != right.size()) return false;
    std::vector<int> a = left;
    std::vector<int> b = right;
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    return a == b;
}

void keepBestRoute(std::vector<Route>& routes, Route candidate) {
    auto position = std::find_if(
        routes.begin(), routes.end(), [&candidate](const Route& existing) {
            return candidate.score > existing.score;
        });
    routes.insert(position, std::move(candidate));
    if (routes.size() > kBestRoutesKept) routes.pop_back();
}

// score = avg match + time-fit bonus - travel penalty - overtime penalty
double routeScore(double matchSum, std::size_t stops, int travelMinutes,
                  int totalMinutes, int availableMinutes, double fillWeight,
                  double tolerance, int minToleranceMinutes,
                  double travelPenalty, double outsidePenalty) {
    if (stops == 0) return -1e9;
    const int slack = toleranceFor(availableMinutes, tolerance, minToleranceMinutes);
    const double closeness = std::max(
        0.0, 1.0 - std::abs(totalMinutes - availableMinutes) /
                       static_cast<double>(slack));
    return matchSum / static_cast<double>(stops) + fillWeight * closeness -
           travelPenalty * travelMinutes -
           outsidePenalty * minutesOutsideWindow(totalMinutes, availableMinutes,
                                                 tolerance, minToleranceMinutes);
}

}  // namespace

void RoutePlanner::search(SearchContext& context,
                          std::vector<int>& current,
                          std::vector<bool>& used,
                          std::vector<int>& legMinutes,
                          std::vector<double>& legKm,
                          int currentTravelMinutes,
                          int currentVisitMinutes,
                          double currentMatchScore) const {
    const std::vector<Attraction>& candidates = *context.candidates;

    const auto build = [&]() {
        Route route;
        route.attractionIndices.reserve(current.size());
        for (int position : current) {
            route.attractionIndices.push_back((*context.originalIndices)[position]);
        }
        route.legMinutes = legMinutes;
        route.legKm = legKm;
        route.transportation = context.profile->travelcontext.transportation;
        route.startLocationName =
            context.profile->travelcontext.startLocationName;
        route.availableMinutes = context.availableMinutes;
        route.travelMinutes = currentTravelMinutes;
        route.visitMinutes = currentVisitMinutes;
        route.totalMinutes = currentTravelMinutes + currentVisitMinutes;
        route.overBudgetMinutes =
            std::max(0, route.totalMinutes - context.availableMinutes);
        route.toleranceMinutes = toleranceFor(
            context.availableMinutes, kTimeTolerance, kMinToleranceMinutes);
        route.matchTotal = currentMatchScore;
        route.score = routeScore(currentMatchScore, current.size(),
                                 currentTravelMinutes, route.totalMinutes,
                                 context.availableMinutes, kFillWeight,
                                 kTimeTolerance, kMinToleranceMinutes,
                                 kTravelPenalty, kOverBudgetPenalty);
        double km = 0.0;
        for (double leg : legKm) km += leg;
        route.travelKm = km;
        return route;
    };

    if (!current.empty()) {
        ++context.routesCompared;
        const int totalMinutes = currentTravelMinutes + currentVisitMinutes;
        const int outsideMinutes = minutesOutsideWindow(
            totalMinutes, context.availableMinutes, kTimeTolerance,
            kMinToleranceMinutes);
        const double score = routeScore(
            currentMatchScore, current.size(), currentTravelMinutes,
            totalMinutes, context.availableMinutes, kFillWeight, kTimeTolerance,
            kMinToleranceMinutes, kTravelPenalty, kOverBudgetPenalty);

        // Skip building a Route unless it would make the list.
        if (outsideMinutes == 0) {
            if (score > context.bestWithin.score) {
                Route route = build();
                context.bestWithin = route;
                keepBestRoute(context.bestRoutes, std::move(route));
            } else if (context.bestRoutes.size() < kBestRoutesKept ||
                       score > context.bestRoutes.back().score) {
                keepBestRoute(context.bestRoutes, build());
            }
        } else if (score > context.bestOver.score) {
            context.bestOver = build();
        }
    }

    if (static_cast<int>(current.size()) >= kMaxStops) return;
    if (context.routesCompared >= kMaxSearchNodes) return;
    // Adding stops only adds time, so prune here.
    if (!current.empty() &&
        currentTravelMinutes + currentVisitMinutes >
            context.availableMinutes +
                std::max(kMinToleranceMinutes,
                         static_cast<int>(std::ceil(context.availableMinutes *
                                                    kTimeTolerance)))) {
        return;
    }

    for (int i = 0; i < static_cast<int>(candidates.size()); ++i) {
        if (used[i]) continue;

        int legMinutesForStop = 0;
        double legKmForStop = 0.0;
        if (current.empty()) {
            if (context.hasStartLocation) {
                legMinutesForStop = context.originMinutes[i];
                legKmForStop = context.originKm[i];
            }
        } else {
            legMinutesForStop = context.pairMinutes[current.back()][i];
            legKmForStop = context.pairKm[current.back()][i];
        }

        used[i] = true;
        current.push_back(i);
        legMinutes.push_back(legMinutesForStop);
        legKm.push_back(legKmForStop);
        search(context, current, used, legMinutes, legKm,
               currentTravelMinutes + legMinutesForStop,
               currentVisitMinutes + candidates[i].visitDurationMin,
               currentMatchScore + matchScore(*context.profile, candidates[i]));
        legKm.pop_back();
        legMinutes.pop_back();
        current.pop_back();
        used[i] = false;
    }
}

Route RoutePlanner::plan(const UserProfile& profile,
                         const std::vector<Attraction>& attractions) const {
    const int availableMinutes = std::max(0, profile.travelcontext.availableHours * 60);
    const std::string requestedRegion = profile.travelcontext.preferredRegion;
    const bool plannerChoseRegion = taichung::normalizeName(requestedRegion).empty();
    const taichung::Region selectedRegion =
        plannerChoseRegion ? taichung::regionFromName(chooseRegion(profile, attractions))
                           : taichung::regionFromName(requestedRegion);

    Route noRoute;
    noRoute.transportation = profile.travelcontext.transportation;
    noRoute.availableMinutes = availableMinutes;
    if (selectedRegion == taichung::Region::UNKNOWN) return noRoute;
    noRoute.region = taichung::regionLabel(selectedRegion);

    struct RankedCandidate {
        int originalIndex;
        double priority;
        int originMinutes;
    };
    std::vector<RankedCandidate> rankedCandidates;
    for (int i = 0; i < static_cast<int>(attractions.size()); ++i) {
        if (taichung::regionForDistrict(attractions[i].district) == selectedRegion) {
            const int originMinutes = profile.travelcontext.hasStartLocation
                                          ? transitNetwork_.estimateTravelMinutes(
                                                profile.travelcontext.transportation,
                                                profile.travelcontext.startLocation,
                                                attractions[i].location)
                                          : 0;
            rankedCandidates.push_back(
                {i,
                 matchScore(profile, attractions[i]) -
                     kTravelPenalty * originMinutes,
                 originMinutes});
        }
    }

    if (rankedCandidates.empty()) return noRoute;

    std::stable_sort(rankedCandidates.begin(), rankedCandidates.end(),
                     [](const RankedCandidate& left,
                        const RankedCandidate& right) {
                         if (left.priority == right.priority) {
                             return left.originalIndex < right.originalIndex;
                         }
                         return left.priority > right.priority;
                     });
    const std::size_t rankedStops = rankedCandidates.size();
    if (rankedCandidates.size() > kMaxCandidates) {
        rankedCandidates.resize(kMaxCandidates);
    }

    std::vector<Attraction> candidates;
    std::vector<int> originalIndices;
    candidates.reserve(rankedCandidates.size());
    originalIndices.reserve(rankedCandidates.size());
    for (const RankedCandidate& ranked : rankedCandidates) {
        candidates.push_back(attractions[ranked.originalIndex]);
        originalIndices.push_back(ranked.originalIndex);
    }

    SearchContext context;
    const std::size_t pool = candidates.size();
    context.originMinutes.assign(pool, 0);
    context.originKm.assign(pool, 0.0);
    context.pairMinutes.assign(pool, std::vector<int>(pool, 0));
    context.pairKm.assign(pool, std::vector<double>(pool, 0.0));
    for (std::size_t i = 0; i < pool; ++i) {
        if (profile.travelcontext.hasStartLocation) {
            context.originMinutes[i] = transitNetwork_.estimateTravelMinutes(
                profile.travelcontext.transportation,
                profile.travelcontext.startLocation, candidates[i].location);
            context.originKm[i] = TransitNetwork::routeDistanceKm(
                profile.travelcontext.startLocation, candidates[i].location);
        }
        for (std::size_t j = 0; j < pool; ++j) {
            if (i == j) continue;
            context.pairMinutes[i][j] = transitNetwork_.estimateTravelMinutes(
                profile.travelcontext.transportation, candidates[i].location,
                candidates[j].location);
            context.pairKm[i][j] = TransitNetwork::routeDistanceKm(
                candidates[i].location, candidates[j].location);
        }
    }
    context.candidates = &candidates;
    context.originalIndices = &originalIndices;
    context.profile = &profile;
    context.startLocation = profile.travelcontext.startLocation;
    context.hasStartLocation = profile.travelcontext.hasStartLocation;
    context.availableMinutes = availableMinutes;
    context.bestWithin.score = -std::numeric_limits<double>::infinity();
    context.bestOver.score = -std::numeric_limits<double>::infinity();

    std::vector<int> current;
    std::vector<bool> used(candidates.size(), false);
    std::vector<int> legMinutes;
    std::vector<double> legKm;
    search(context, current, used, legMinutes, legKm, 0, 0, 0.0);

    Route chosen;
    if (!context.bestWithin.attractionIndices.empty()) {
        chosen = context.bestWithin;
    } else if (!context.bestOver.attractionIndices.empty()) {
        chosen = context.bestOver;
    } else {
        return noRoute;
    }

    chosen.region = taichung::regionLabel(selectedRegion);
    chosen.trace.regionChosenByPlanner = plannerChoseRegion;
    chosen.trace.candidatesRanked = rankedStops;
    chosen.trace.candidatesSearched = candidates.size();
    chosen.trace.routesCompared = context.routesCompared;
    if (!rankedCandidates.empty()) {
        const Attraction& anchor = attractions[rankedCandidates.front().originalIndex];
        chosen.trace.anchorName = anchor.name;
        chosen.trace.anchorScore = matchScore(profile, anchor);
        chosen.trace.anchorOriginMinutes = rankedCandidates.front().originMinutes;
    }

    // Runner-up: prefer same stop count with different places.
    if (minutesOutsideWindow(chosen.totalMinutes, availableMinutes,
                             kTimeTolerance, kMinToleranceMinutes) == 0) {
        const Route* runnerUp = nullptr;
        for (const Route& candidate : context.bestRoutes) {
            if (sameStopSet(candidate.attractionIndices,
                            chosen.attractionIndices)) {
                continue;
            }
            if (runnerUp == nullptr) runnerUp = &candidate;
            if (candidate.attractionIndices.size() ==
                chosen.attractionIndices.size()) {
                runnerUp = &candidate;
                break;
            }
        }
        if (runnerUp != nullptr) {
            chosen.runnerUp.attractionIndices = runnerUp->attractionIndices;
            chosen.runnerUp.matchTotal = runnerUp->matchTotal;
            chosen.runnerUp.score = runnerUp->score;
            chosen.runnerUp.totalMinutes = runnerUp->totalMinutes;
            chosen.runnerUp.overBudgetMinutes = runnerUp->overBudgetMinutes;
        }
    }

    return chosen;
}

Route RoutePlanner::materialize(const UserProfile& profile,
                                const std::vector<Attraction>& attractions,
                                const std::vector<int>& attractionIndices) const {
    Route route;
    if (attractionIndices.empty()) return route;

    route.transportation = profile.travelcontext.transportation;
    route.startLocationName = profile.travelcontext.startLocationName;
    route.availableMinutes = std::max(0, profile.travelcontext.availableHours * 60);

    int travelMinutes = 0;
    int visitMinutes = 0;
    double travelKm = 0.0;
    double matchTotal = 0.0;
    for (std::size_t i = 0; i < attractionIndices.size(); ++i) {
        const int index = attractionIndices[i];
        if (index < 0 || index >= static_cast<int>(attractions.size())) {
            return Route{};
        }
        const Attraction& stop = attractions[static_cast<std::size_t>(index)];

        int legMinutes = 0;
        double legKm = 0.0;
        if (i > 0) {
            const Attraction& previous =
                attractions[static_cast<std::size_t>(attractionIndices[i - 1])];
            legMinutes = transitNetwork_.estimateTravelMinutes(
                route.transportation, previous.location, stop.location);
            legKm = TransitNetwork::routeDistanceKm(previous.location, stop.location);
        } else if (profile.travelcontext.hasStartLocation) {
            legMinutes = transitNetwork_.estimateTravelMinutes(
                route.transportation, profile.travelcontext.startLocation,
                stop.location);
            legKm = TransitNetwork::routeDistanceKm(
                profile.travelcontext.startLocation, stop.location);
        }

        route.attractionIndices.push_back(index);
        route.legMinutes.push_back(legMinutes);
        route.legKm.push_back(legKm);
        travelMinutes += legMinutes;
        travelKm += legKm;
        visitMinutes += stop.visitDurationMin;
        matchTotal += matchScore(profile, stop);

        const taichung::Region region = taichung::regionForDistrict(stop.district);
        if (region != taichung::Region::UNKNOWN) {
            route.region = taichung::regionLabel(region);
        }
    }

    route.travelMinutes = travelMinutes;
    route.visitMinutes = visitMinutes;
    route.totalMinutes = travelMinutes + visitMinutes;
    route.overBudgetMinutes = std::max(0, route.totalMinutes - route.availableMinutes);
    route.toleranceMinutes = toleranceFor(route.availableMinutes, kTimeTolerance,
                                          kMinToleranceMinutes);
    route.travelKm = travelKm;
    route.matchTotal = matchTotal;
    route.score = routeScore(matchTotal, attractionIndices.size(), travelMinutes,
                             route.totalMinutes, route.availableMinutes,
                             kFillWeight, kTimeTolerance, kMinToleranceMinutes,
                             kTravelPenalty, kOverBudgetPenalty);
    return route;
}
