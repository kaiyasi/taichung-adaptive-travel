#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "attraction/Attraction.hpp"
#include "common/Location.hpp"
#include "profile/UserProfile.hpp"
#include "question/Question.hpp"
#include "route/Route.hpp"

class TerminalInputClosed final {};

// Thrown when STATS_KEYWORD is entered at the first prompt.
class StatsPanelRequested final {};

struct FeedbackAnswers {
    int overall = 0;
    int routeFit = 0;
    int clarity = 0;
    std::string comment;
    bool any() const {
        return overall > 0 || routeFit > 0 || clarity > 0 || !comment.empty();
    }
};

struct StartSelection {
    Location location;
    std::string name;
};

class TerminalUI {
public:
    // Post-report menu.
    enum class ReplanChoice {
        FINISH,
        CHANGE_TIME,
        CHANGE_TRANSPORT,
        CHANGE_REGION,
        TAKE_RUNNER_UP
    };

    static void showBanner(std::size_t attractionCount);
    static void showCatalogLoaded(std::size_t count);
    static void showCatalogMissing();
    static void showAiFallback();
    static void showInputEnded();
    static std::string askRegion(const std::vector<Attraction>& attractions,
                                 bool replan = false);
    static StartSelection askStartLocation();
    static std::string askTransportation(bool replan = false);
    static int askAvailableHours(bool replan = false);
    static int askDepartureMinutes();
    static void showQuestion(const Question& question, int questionNumber,
                             const std::string& sceneTitle);
    static int readAnswer();
    static void clearScreen();
    static void showProfileSummary(const Interest& interest);
    static void showRoute(const Route& route, const std::vector<Attraction>& attractions,
                          const Interest& interest, const std::string& aiBrief);
    static ReplanChoice askReplanAction(const Route& route);
    static void showNoRoute();
    static FeedbackAnswers askFeedback();
    static void showFeedbackThanks(long feedbackId);
};
