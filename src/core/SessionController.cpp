#include "core/SessionController.hpp"

#include "attraction/AttractionManager.hpp"
#include "ui/StatsPanel.hpp"
#include "ui/TerminalUI.hpp"

SessionController::SessionController() {
    state_.phase = SessionPhase::INIT;
}

void SessionController::run() {
    loadAttractions();
    TerminalUI::showBanner(attractions_.size());
    if (attractions_.empty()) {
        TerminalUI::showCatalogMissing();
        state_.phase = SessionPhase::DONE;
        return;
    }
    TerminalUI::showCatalogLoaded(attractions_.size());

    try {
        askTravelContext();
        runQuestionLoop();
        planAndShowRoute();
        collectFeedback();
    } catch (const StatsPanelRequested&) {
        runStatsPanel(stats_);
    } catch (const TerminalInputClosed&) {
        TerminalUI::showInputEnded();
    }
    state_.phase = SessionPhase::DONE;
}

void SessionController::loadAttractions() {
    AttractionManager manager;
    attractions_ = manager.loadFromFile("data/attractions.json");
}

void SessionController::askTravelContext() {
    profile_.travelcontext.preferredRegion =
        TerminalUI::askRegion(attractions_);
    stats_.append({{"type", "start"}, {"sid", sessionId_}, {"ts", StatsStore::now()}});
    const StartSelection start = TerminalUI::askStartLocation();
    profile_.travelcontext.startLocation = start.location;
    profile_.travelcontext.startLocationName = start.name;
    profile_.travelcontext.hasStartLocation = true;
    profile_.travelcontext.transportation = TerminalUI::askTransportation();
    profile_.travelcontext.availableHours = TerminalUI::askAvailableHours();
    departureMinutes_ = TerminalUI::askDepartureMinutes();
}

void SessionController::runQuestionLoop() {
    state_.phase = SessionPhase::QUESTIONING;
    int questionNumber = 1;
    bool fallbackAnnounced = false;
    while (questionManager_.hasNextQuestion(profile_)) {
        Question question = questionManager_.getNextQuestion(profile_);
        const QuestionGenerationSource source =
            aiGenerator_.generate(question, questionNumber, "Taichung day trip");
        if (source == QuestionGenerationSource::LOCAL_FALLBACK &&
            !fallbackAnnounced && !aiGenerator_.providerAvailable()) {
            TerminalUI::showAiFallback();
            fallbackAnnounced = true;
        }

        TerminalUI::showQuestion(question, questionNumber, aiGenerator_.themeTitle());
        const int selected = TerminalUI::readAnswer();
        preferenceEngine_.applyAnswer(profile_, question, selected);
        TerminalUI::clearScreen();
        ++questionNumber;
        ++state_.questionCount;
    }
    TerminalUI::showProfileSummary(profile_.interest);
    recordUsage();
}

// Empty route = no route found.
Route SessionController::planRoute() {
    state_.phase = SessionPhase::PLANNING;
    Route route = routePlanner_.plan(profile_, attractions_);
    if (route.attractionIndices.empty()) return route;
    route.departureMinutes = departureMinutes_;
    state_.phase = SessionPhase::RESULT;
    return route;
}

std::string SessionController::makeBrief(const Route& route) {
    if (!aiGenerator_.providerAvailable() || briefUnavailable_ ||
        briefCalls_ >= 3) {
        return "";
    }
    ++briefCalls_;
    const TripBrief brief = briefWriter_.write(profile_, route, attractions_);
    if (!brief.fromCloudflare) {
        briefUnavailable_ = true;
        return "";
    }
    return brief.text;
}

void SessionController::planAndShowRoute() {
    Route route = planRoute();
    if (route.attractionIndices.empty()) {
        TerminalUI::showNoRoute();
        return;
    }
    TerminalUI::showRoute(route, attractions_, profile_.interest,
                          makeBrief(route));
    recordCompletion(route);

    // Let the user tweak one input and replan without redoing the questions.
    while (true) {
        const TerminalUI::ReplanChoice choice =
            TerminalUI::askReplanAction(route);
        if (choice == TerminalUI::ReplanChoice::FINISH) return;

        if (choice == TerminalUI::ReplanChoice::TAKE_RUNNER_UP) {
            Route alternative = routePlanner_.materialize(
                profile_, attractions_, route.runnerUp.attractionIndices);
            if (alternative.attractionIndices.empty()) {
                TerminalUI::clearScreen();
                continue;
            }
            alternative.trace = route.trace;
            alternative.departureMinutes = departureMinutes_;
            route = alternative;
        } else {
            switch (choice) {
                case TerminalUI::ReplanChoice::CHANGE_TIME:
                    profile_.travelcontext.availableHours =
                        TerminalUI::askAvailableHours(true);
                    departureMinutes_ = TerminalUI::askDepartureMinutes();
                    break;
                case TerminalUI::ReplanChoice::CHANGE_TRANSPORT:
                    profile_.travelcontext.transportation =
                        TerminalUI::askTransportation(true);
                    break;
                case TerminalUI::ReplanChoice::CHANGE_REGION:
                    profile_.travelcontext.preferredRegion =
                        TerminalUI::askRegion(attractions_, true);
                    break;
                case TerminalUI::ReplanChoice::TAKE_RUNNER_UP:
                case TerminalUI::ReplanChoice::FINISH:
                    break;
            }
            route = planRoute();
            if (route.attractionIndices.empty()) {
                TerminalUI::showNoRoute();
                return;
            }
        }
        TerminalUI::clearScreen();
        TerminalUI::showRoute(route, attractions_, profile_.interest,
                              makeBrief(route));
    }
}

void SessionController::recordUsage() {
    if (!stats_.enabled()) return;
    AiUsage total = aiGenerator_.usage();
    total.add(briefWriter_.usage());
    stats_.append({{"type", "usage"},
                   {"sid", sessionId_},
                   {"ts", StatsStore::now()},
                   {"calls", total.calls},
                   {"answered", total.answered},
                   {"promptTokens", total.promptTokens},
                   {"completionTokens", total.completionTokens},
                   {"neurons", total.neurons},
                   {"fallbackQuestions", total.fallbackQuestions},
                   {"failures", total.failures}});
}

// Logged once per session, not per replan.
void SessionController::recordCompletion(const Route& route) {
    recordUsage();
    if (!stats_.enabled() || completionRecorded_) return;
    completionRecorded_ = true;
    const Interest& interest = profile_.interest;
    stats_.append(
        {{"type", "done"},
         {"sid", sessionId_},
         {"ts", StatsStore::now()},
         {"region", route.region.empty() ? "Planner choice" : route.region},
         {"transport", route.transportation},
         {"hours", profile_.travelcontext.availableHours},
         {"stops", route.attractionIndices.size()},
         {"km", route.travelKm},
         {"minutes", route.totalMinutes},
         {"questions", state_.questionCount},
         {"axes", {interest.nature, interest.culture, interest.food, interest.urban,
                   interest.art}}});
}

void SessionController::collectFeedback() {
    if (!stats_.enabled() || !completionRecorded_) return;
    const FeedbackAnswers answers = TerminalUI::askFeedback();
    if (!answers.any()) return;
    const long id = stats_.nextFeedbackId();
    if (id > 0) {
        stats_.append({{"type", "feedback"},
                       {"id", id},
                       {"sid", sessionId_},
                       {"ts", StatsStore::now()},
                       {"overall", answers.overall},
                       {"fit", answers.routeFit},
                       {"clarity", answers.clarity},
                       {"comment", answers.comment}});
    }
    TerminalUI::showFeedbackThanks(id);
}
