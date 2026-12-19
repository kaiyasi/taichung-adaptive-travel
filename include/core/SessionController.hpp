#pragma once

#include <vector>

#include "attraction/Attraction.hpp"
#include "brief/AiTripBrief.hpp"
#include "core/SessionState.hpp"
#include "profile/PreferenceEngine.hpp"
#include "profile/UserProfile.hpp"
#include "question/AiQuestionGenerator.hpp"
#include "question/QuestionManager.hpp"
#include "route/RoutePlanner.hpp"
#include "stats/StatsStore.hpp"

class SessionController {
public:
    SessionController();
    void run();

private:
    SessionState state_;
    UserProfile profile_;
    QuestionManager questionManager_;
    AiQuestionGenerator aiGenerator_;
    PreferenceEngine preferenceEngine_;
    AiTripBrief briefWriter_;
    RoutePlanner routePlanner_;
    std::vector<Attraction> attractions_;
    int departureMinutes_ = 0;
    // Capped per session; disabled after the first failure.
    bool briefUnavailable_ = false;
    int briefCalls_ = 0;
    StatsStore stats_ = StatsStore::fromEnvironment();
    std::string sessionId_ = StatsStore::newSessionId();
    bool completionRecorded_ = false;

    void loadAttractions();
    void askTravelContext();
    void runQuestionLoop();
    Route planRoute();
    std::string makeBrief(const Route& route);
    void planAndShowRoute();
    void recordUsage();
    void recordCompletion(const Route& route);
    void collectFeedback();
};
