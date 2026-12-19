#include "question/AiQuestionGenerator.hpp"

#include <algorithm>
#include <chrono>
#include <array>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <httplib.h>
#include <iterator>
#include <numeric>
#include <random>
#include <nlohmann/json.hpp>
#include <set>
#include <sstream>
#include <thread>
#include <utility>

const std::string AiQuestionGenerator::kModel = "@cf/ibm-granite/granite-4.0-h-micro";

namespace {

constexpr char kSystemPrompt[] =
    "You write one scenario-based multiple-choice question for a Taichung day-trip "
    "planner. Reply with one JSON object and nothing else, using exactly these "
    "string keys: scenario, question, optionA, optionB, optionC, optionD.\n"
    "Rules:\n"
    "1. scenario: one or two short second-person sentences describing a moment "
    "inside the given theme. question: one sentence ending with a question mark.\n"
    "2. Each option is one short first-person sentence starting with \"I\". "
    "The four options differ clearly and follow the order and meaning of the "
    "given profiles A to D. Never refer to the other options.\n"
    "3. Never write any proper noun except the word Taichung: no attraction, "
    "venue, shop, street, district, station, or other city. Describe general "
    "activity types only, and promise no opening hours or transport.\n"
    "4. No numbers, scores, Markdown, or extra keys. ASCII only.\n"
    "Example of the shape (content is only an illustration):\n"
    "{\"scenario\":\"The morning is quiet and your plans are open.\","
    "\"question\":\"Which would you do first?\","
    "\"optionA\":\"I would start with a calm walk among trees and water.\","
    "\"optionB\":\"I would start by hunting for a local snack.\","
    "\"optionC\":\"I would start by exploring lively streets and shops.\","
    "\"optionD\":\"I would start by visiting a creative space.\"}";

// Question templates, grouped so consecutive questions use different groups.
struct QuestionForm {
    int family;
    const char* stem;
};

constexpr std::array<QuestionForm, 36> kQuestionForms = {{
    {0, "Which would you do first?"},
    {0, "Which would you pick if you could only do one?"},
    {0, "Which would you do last?"},
    {0, "Which would you walk toward without a second thought?"},
    {0, "Which would you choose on a whim?"},
    {0, "Which would be your opening move for the day?"},
    {1, "If there were room for one more stop, which would you add?"},
    {1, "If time ran short, which would you keep?"},
    {1, "Which would you cut last from your plan?"},
    {1, "Which would you squeeze in before the day ends?"},
    {1, "Which would you be sorry to skip?"},
    {1, "Which would you swap something else out for?"},
    {2, "Which deserves the largest share of your time?"},
    {2, "Where would you happily lose track of time?"},
    {2, "Which would you linger at the longest?"},
    {2, "Which would you spend your best hours on?"},
    {2, "Which would you give an extra hour to?"},
    {2, "Where would you stay if nobody were waiting for you?"},
    {3, "Which sounds the most refreshing?"},
    {3, "Which would excite you the most?"},
    {3, "Which would make the day feel most rewarding?"},
    {3, "Which would help you relax the most?"},
    {3, "Which would put you in the best mood?"},
    {3, "Which would feel like the biggest treat?"},
    {4, "Which would you remember the longest?"},
    {4, "Which would you tell your friends about first?"},
    {4, "Which would you want a photo of?"},
    {4, "Which would you be proud to have chosen?"},
    {4, "Which would you most like to look back on?"},
    {4, "Which would make the best story later?"},
    {5, "Which would you recommend to a friend?"},
    {5, "Which would you switch your plan to?"},
    {5, "Which would you try if the plan fell through?"},
    {5, "Which would you save for another visit?"},
    {5, "Which would you suggest to a first-time visitor?"},
    {5, "Which would make the perfect ending to the day?"},
}};

// One theme per session.
struct QuestionTheme {
    const char* name;
    const char* sceneLine;
};

constexpr std::array<QuestionTheme, 14> kQuestionThemes = {{
    {"a slow weekend morning",
     "It is a slow weekend morning in Taichung and nothing is rushing you."},
    {"a rainy afternoon",
     "Rain has settled over Taichung for the afternoon."},
    {"your first time in the city",
     "This is your first visit to Taichung and everything feels new."},
    {"an evening after work or class",
     "The day's duties are done and the evening in Taichung is yours."},
    {"a day out with friends",
     "You are spending the day in Taichung with a group of friends."},
    {"a solo wander",
     "You are exploring Taichung on your own, at your own pace."},
    {"the last hours before leaving",
     "You only have a few hours left in Taichung before you head home."},
    {"a low-energy day",
     "You woke up tired, but you still want to make the most of Taichung."},
    {"a day with a visiting family member",
     "A family member is visiting and you are showing them around Taichung."},
    {"a golden-hour afternoon",
     "The afternoon light over Taichung is turning warm and golden."},
    {"a spontaneous day off",
     "You have an unexpected day off in Taichung and no fixed plans."},
    {"a day of chasing good photos",
     "You are out in Taichung with a camera, hoping to catch good scenes."},
    {"a quiet outing for two",
     "You are spending a calm, unhurried day in Taichung with one other person."},
    {"a day to treat yourself",
     "You decided today is for treating yourself in Taichung."},
}};

std::string normalized(const std::string& text);

std::vector<std::string> questionConcepts(const std::string& text) {
    static const std::set<std::string> ignored = {
        "a", "an", "and", "are", "can", "could", "do", "does", "for",
        "how", "if", "in", "is", "it", "of", "on", "the", "this", "to",
        "today", "what", "when", "where", "which", "who", "why", "with",
        "would", "you", "your", "most"};
    static const std::set<std::string> categoryWords = {
        "activity", "activities", "experience", "experiences", "kind", "kinds",
        "option", "options", "plan", "plans", "sort", "stop", "stops", "type",
        "types", "outing", "outings"};
    static const std::set<std::string> preferenceWords = {
        "appeal", "appealing", "choose", "choosing", "enjoy", "enjoying",
        "interest", "interested", "like", "liking", "prefer", "preferring",
        "want", "wanted"};

    std::vector<std::string> concepts;
    std::istringstream input(normalized(text));
    std::string word;
    while (input >> word) {
        if (ignored.count(word) != 0) continue;
        if (categoryWords.count(word) != 0) {
            concepts.push_back("activity-choice");
        } else if (preferenceWords.count(word) != 0) {
            concepts.push_back("preference");
        } else {
            concepts.push_back(word);
        }
    }
    std::sort(concepts.begin(), concepts.end());
    concepts.erase(std::unique(concepts.begin(), concepts.end()), concepts.end());
    return concepts;
}

std::vector<std::string> questionTrigrams(const std::string& text) {
    std::istringstream input(normalized(text));
    std::vector<std::string> words;
    std::string word;
    while (input >> word) words.push_back(word);

    std::vector<std::string> trigrams;
    for (std::size_t i = 0; i + 2 < words.size(); ++i) {
        trigrams.push_back(words[i] + " " + words[i + 1] + " " + words[i + 2]);
    }
    std::sort(trigrams.begin(), trigrams.end());
    trigrams.erase(std::unique(trigrams.begin(), trigrams.end()), trigrams.end());
    return trigrams;
}

bool repeatsQuestion(const std::string& candidate,
                     const std::vector<std::string>& previousQuestions) {
    const std::vector<std::string> candidateConcepts = questionConcepts(candidate);
    const std::vector<std::string> candidateTrigrams = questionTrigrams(candidate);
    for (const std::string& previous : previousQuestions) {
        if (normalized(candidate) == normalized(previous)) return true;

        const std::vector<std::string> previousConcepts = questionConcepts(previous);
        std::vector<std::string> sharedConcepts;
        std::set_intersection(candidateConcepts.begin(), candidateConcepts.end(),
                              previousConcepts.begin(), previousConcepts.end(),
                              std::back_inserter(sharedConcepts));
        const std::size_t conceptUnion = candidateConcepts.size() +
                                         previousConcepts.size() -
                                         sharedConcepts.size();
        if (sharedConcepts.size() >= 2 && conceptUnion > 0 &&
            static_cast<double>(sharedConcepts.size()) / conceptUnion >= 0.65) {
            return true;
        }

        const std::vector<std::string> previousTrigrams = questionTrigrams(previous);
        std::vector<std::string> sharedTrigrams;
        std::set_intersection(candidateTrigrams.begin(), candidateTrigrams.end(),
                              previousTrigrams.begin(), previousTrigrams.end(),
                              std::back_inserter(sharedTrigrams));
        const std::size_t smallerSet = std::min(candidateTrigrams.size(),
                                                previousTrigrams.size());
        if (sharedTrigrams.size() >= 3 && smallerSet > 0 &&
            static_cast<double>(sharedTrigrams.size()) / smallerSet >= 0.6) {
            return true;
        }
    }
    return false;
}

std::string getenvOrEmpty(const char* name) {
    const char* value = std::getenv(name);
    return value == nullptr ? "" : std::string(value);
}

std::string tokenFromFile(const std::string& path) {
    if (path.empty()) return "";
    std::ifstream input(path, std::ios::binary);
    if (!input) return "";
    std::string token((std::istreambuf_iterator<char>(input)),
                      std::istreambuf_iterator<char>());
    const auto first = std::find_if_not(token.begin(), token.end(),
                                        [](unsigned char character) {
                                            return std::isspace(character);
                                        });
    token.erase(token.begin(), first);
    const auto last = std::find_if_not(token.rbegin(), token.rend(),
                                       [](unsigned char character) {
                                           return std::isspace(character);
                                       }).base();
    token.erase(last, token.end());
    return token;
}

std::string trim(std::string value) {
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
    return value;
}

bool isConciseEnglish(const std::string& text, std::size_t minLength,
                      std::size_t maxLength) {
    if (text.size() < minLength || text.size() > maxLength) return false;
    for (unsigned char character : text) {
        if (character < 32 || character > 126) return false;
    }
    return true;
}

std::string normalized(const std::string& text) {
    std::string result;
    result.reserve(text.size());
    for (unsigned char character : text) {
        if (std::isalnum(character)) {
            result.push_back(static_cast<char>(std::tolower(character)));
        } else if (!result.empty() && result.back() != ' ') {
            result.push_back(' ');
        }
    }
    if (!result.empty() && result.back() == ' ') result.pop_back();
    return result;
}

// Extract the first {...} block (model output may have extra braces / code fences).
std::string firstJsonObject(const std::string& text) {
    const std::size_t start = text.find('{');
    if (start == std::string::npos) return "";
    int depth = 0;
    bool inString = false;
    bool escaped = false;
    for (std::size_t i = start; i < text.size(); ++i) {
        const char c = text[i];
        if (inString) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                inString = false;
            }
            continue;
        }
        if (c == '"') {
            inString = true;
        } else if (c == '{') {
            ++depth;
        } else if (c == '}' && --depth == 0) {
            return text.substr(start, i - start + 1);
        }
    }
    return "";
}

// Reject capitalized words mid-sentence (made-up place names), except Taichung.
bool namesProperNoun(const std::string& text) {
    static const std::set<std::string> allowed = {
        "I", "I'd", "I'll", "I'm", "I've", "Taichung", "Taiwan", "Taiwanese"};
    std::istringstream input(text);
    std::string word;
    bool sentenceStart = true;
    while (input >> word) {
        std::string core;
        for (unsigned char character : word) {
            if (std::isalpha(character) || character == '\'') core.push_back(static_cast<char>(character));
        }
        if (core.size() > 2 && core.compare(core.size() - 2, 2, "'s") == 0) {
            core.resize(core.size() - 2);
        }
        if (!core.empty() && !sentenceStart && std::isupper(static_cast<unsigned char>(core[0])) &&
            allowed.count(core) == 0) {
            return true;
        }
        const char last = word.back();
        sentenceStart = last == '.' || last == '?' || last == '!';
    }
    return false;
}

bool echoesProfileWording(const std::string& option) {
    const std::string text = normalized(option);
    static const char* const bannedStarts[] = {
        "mostly ", "equal parts", "a light mix", "a little of everything",
        "you ", "your "};
    for (const char* start : bannedStarts) {
        if (text.rfind(start, 0) == 0) return true;
    }
    static const char* const bannedPhrases[] = {
        "both options", "other options", "these options", "the options",
        "both of the above", "all of the above"};
    for (const char* phrase : bannedPhrases) {
        if (text.find(phrase) != std::string::npos) return true;
    }
    return false;
}

}  // namespace

AiQuestionGenerator::AiQuestionGenerator()
    : accountId_(getenvOrEmpty("CF_ACCOUNT_ID")),
      apiToken_(getenvOrEmpty("CF_API_TOKEN")),
      baseUrl_(getenvOrEmpty("CF_API_BASE_URL")),
      providerDisabled_(false) {
    if (apiToken_.empty()) {
        apiToken_ = tokenFromFile(getenvOrEmpty("CF_API_TOKEN_FILE"));
    }
    if (baseUrl_.empty()) {
        baseUrl_ = "https://api.cloudflare.com";
    }
    std::mt19937 rng{std::random_device{}()};
    themeIndex_ = static_cast<int>(rng() % kQuestionThemes.size());

    // 13 distinct forms, no same family back to back.
    std::vector<int> pool(kQuestionForms.size());
    std::iota(pool.begin(), pool.end(), 0);
    std::shuffle(pool.begin(), pool.end(), rng);
    int previousFamily = -1;
    for (std::size_t slot = 0; slot < formSequence_.size(); ++slot) {
        auto pick = std::find_if(pool.begin(), pool.end(), [&](int index) {
            return kQuestionForms[static_cast<std::size_t>(index)].family != previousFamily;
        });
        if (pick == pool.end()) pick = pool.begin();
        formSequence_[slot] = *pick;
        previousFamily = kQuestionForms[static_cast<std::size_t>(*pick)].family;
        pool.erase(pick);
    }
}

int AiQuestionGenerator::formIndexFor(int questionNumber) const {
    const int slot = std::clamp(questionNumber - 1, 0,
                                static_cast<int>(formSequence_.size()) - 1);
    return formSequence_[static_cast<std::size_t>(slot)];
}

std::string AiQuestionGenerator::themeTitle() const {
    std::string title = kQuestionThemes[static_cast<std::size_t>(themeIndex_)].name;
    if (!title.empty()) title[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(title[0])));
    return title;
}

std::string AiQuestionGenerator::sceneLine() const {
    return kQuestionThemes[static_cast<std::size_t>(themeIndex_)].sceneLine;
}

std::string AiQuestionGenerator::activityDescription(InterestDimension dim) {
    switch (dim) {
        case InterestDimension::NATURE: return "parks, gardens, and scenic walks";
        case InterestDimension::CULTURE: return "historic sites, temples, and local heritage";
        case InterestDimension::FOOD: return "local dishes, food markets, and cafes";
        case InterestDimension::URBAN: return "city districts, modern landmarks, and shopping streets";
        case InterestDimension::ART: return "galleries, public art, and creative spaces";
    }
    return "a variety of experiences";
}

double AiQuestionGenerator::optionValue(const QuestionOption& option,
                                        InterestDimension dim) {
    switch (dim) {
        case InterestDimension::NATURE: return option.attributes.nature;
        case InterestDimension::CULTURE: return option.attributes.culture;
        case InterestDimension::FOOD: return option.attributes.food;
        case InterestDimension::URBAN: return option.attributes.urban;
        case InterestDimension::ART: return option.attributes.art;
    }
    return 0.0;
}

std::string AiQuestionGenerator::describeOption(const QuestionOption& option) {
    std::array<std::pair<double, InterestDimension>, 5> ranked{};
    for (int i = 0; i < 5; ++i) {
        const InterestDimension dim = static_cast<InterestDimension>(i);
        ranked[static_cast<std::size_t>(i)] = {optionValue(option, dim), dim};
    }
    std::sort(ranked.begin(), ranked.end(), [](const auto& left, const auto& right) {
        return left.first > right.first;
    });

    if (ranked[0].first >= 0.65 && ranked[1].first >= 0.65) {
        return "equal parts " + activityDescription(ranked[0].second) +
               " and " + activityDescription(ranked[1].second);
    }
    if (ranked[0].first >= 0.65) {
        return "mostly " + activityDescription(ranked[0].second);
    }
    if (ranked[0].first >= 0.42 && ranked[1].first >= 0.42 &&
        ranked[0].first - ranked[1].first < 0.15) {
        return "a light mix of " + activityDescription(ranked[0].second) +
               " and " + activityDescription(ranked[1].second);
    }
    return "a little of everything";
}

std::string AiQuestionGenerator::buildUserPrompt(const Question& question,
                                                 int questionNumber,
                                                 const std::string& theme) const {
    const QuestionForm& form =
        kQuestionForms[static_cast<std::size_t>(formIndexFor(questionNumber))];
    std::string prompt = "Question " + std::to_string(questionNumber) + " of 13 (" +
                         theme + ").\n";
    prompt += "Theme of the whole outing: ";
    prompt += kQuestionThemes[static_cast<std::size_t>(themeIndex_)].name;
    prompt += ".\n";
    // Only send recent history to save tokens.
    const std::size_t keep = 2;
    const std::size_t first =
        previousScenarios_.size() > keep ? previousScenarios_.size() - keep : 0;
    if (first < previousScenarios_.size()) {
        prompt += "Previous moments (do not repeat; move the outing forward):\n";
        for (std::size_t i = first; i < previousScenarios_.size(); ++i) {
            prompt += "- " + previousScenarios_[i] + "\n";
        }
    }
    prompt += "Question to ask (adapt lightly to fit your scenario): ";
    prompt += form.stem;
    prompt += "\nProfiles:\n";
    const char labels[4] = {'A', 'B', 'C', 'D'};
    for (int i = 0; i < 4; ++i) {
        prompt += labels[i];
        prompt += ": ";
        prompt += describeOption(question.options[static_cast<std::size_t>(i)]);
        prompt += "\n";
    }
    return prompt;
}

AiQuestionGenerator::ApiReply AiQuestionGenerator::callApi(
    const std::string& userPrompt) const {
    ApiReply reply;
    try {
        nlohmann::json requestBody;
        requestBody["messages"] = nlohmann::json::array({
            {{"role", "system"}, {"content", kSystemPrompt}},
            {{"role", "user"}, {"content", userPrompt}},
        });
        requestBody["max_tokens"] = 288;
        requestBody["temperature"] = 0.35;

        httplib::Client cli(baseUrl_);
        cli.set_connection_timeout(5);
        cli.set_read_timeout(30);
        cli.set_write_timeout(5);
        const std::string path = "/client/v4/accounts/" + accountId_ +
                                 "/ai/run/" + kModel;
        const auto response = cli.Post(
            path,
            {{"Authorization", "Bearer " + apiToken_},
             {"Content-Type", "application/json"}},
            requestBody.dump(), "application/json");
        if (!response) {
            // read error = slow model, server is up
            reply.error = httplib::to_string(response.error());
            reply.retryable = (response.error() == httplib::Error::Read);
            return reply;
        }
        if (response->status != 200) {
            reply.error = "http " + std::to_string(response->status);
            const std::string& text = response->body;
            reply.quotaExhausted = text.find("allocation") != std::string::npos ||
                                   text.find("neurons") != std::string::npos ||
                                   text.find("4006") != std::string::npos;
            reply.authRefused = response->status == 401 || response->status == 403;
            reply.retryable = !reply.quotaExhausted && !reply.authRefused &&
                              (response->status == 429 || response->status >= 500);
            return reply;
        }
        if (response->body.size() > 65536) {
            reply.error = "oversized reply";
            return reply;
        }
        reply.body = response->body;
        return reply;
    } catch (...) {
        return reply;
    }
}

// Reject replies that leak numeric scores.
bool AiQuestionGenerator::containsDecimal(const std::string& text) {
    for (std::size_t i = 1; i + 1 < text.size(); ++i) {
        if (std::isdigit(static_cast<unsigned char>(text[i - 1])) &&
            text[i] == '.' &&
            std::isdigit(static_cast<unsigned char>(text[i + 1]))) {
            return true;
        }
    }
    return false;
}

bool AiQuestionGenerator::fillFromResponse(const std::string& body,
                                           Question& question) const {
    nlohmann::json outer;
    try {
        outer = nlohmann::json::parse(body);
    } catch (...) {
        return false;
    }
    if (!outer.is_object() || !outer.contains("success") ||
        !outer["success"].is_boolean() || !outer["success"].get<bool>() ||
        !outer.contains("result") || !outer["result"].is_object()) {
        return false;
    }

    const nlohmann::json& result = outer["result"];
    const nlohmann::json* modelContent = nullptr;
    if (result.contains("response") && result["response"].is_string()) {
        modelContent = &result["response"];
    }
    if (modelContent == nullptr && result.contains("choices") &&
        result["choices"].is_array() && !result["choices"].empty()) {
        const nlohmann::json& firstChoice = result["choices"][0];
        if (firstChoice.is_object() && firstChoice.contains("message") &&
            firstChoice["message"].is_object() &&
            firstChoice["message"].contains("content") &&
            firstChoice["message"]["content"].is_string()) {
            modelContent = &firstChoice["message"]["content"];
        }
    }
    if (modelContent == nullptr) return false;

    nlohmann::json inner;
    try {
        inner = nlohmann::json::parse(firstJsonObject(modelContent->get<std::string>()));
    } catch (...) {
        return false;
    }
    if (!inner.is_object() || inner.size() != 6) return false;

    const char* keys[] = {"scenario", "question", "optionA", "optionB", "optionC", "optionD"};
    for (const char* key : keys) {
        if (!inner.contains(key) || !inner[key].is_string()) return false;
    }

    const std::string scenario = trim(inner["scenario"].get<std::string>());
    const std::string q = trim(inner["question"].get<std::string>());
    const std::array<std::string, 4> options = {
        trim(inner["optionA"].get<std::string>()),
        trim(inner["optionB"].get<std::string>()),
        trim(inner["optionC"].get<std::string>()),
        trim(inner["optionD"].get<std::string>())};
    if (!isConciseEnglish(q, 12, 160) || q.find('?') == std::string::npos) {
        return false;
    }
    if (!isConciseEnglish(scenario, 20, 240) || containsDecimal(scenario)) return false;
    if (namesProperNoun(scenario) || namesProperNoun(q)) return false;
    if (repeatsQuestion(q, previousQuestions_)) return false;
    for (const std::string& option : options) {
        if (!isConciseEnglish(option, 10, 180) || containsDecimal(option)) return false;
        if (namesProperNoun(option) || echoesProfileWording(option)) return false;
        if (namesProperNoun(option) || echoesProfileWording(option)) return false;
    }
    if (containsDecimal(q)) return false;
    for (std::size_t i = 0; i < options.size(); ++i) {
        for (std::size_t j = i + 1; j < options.size(); ++j) {
            if (normalized(options[i]) == normalized(options[j])) return false;
        }
    }

    question.scenario = scenario;
    question.text = q;
    for (std::size_t i = 0; i < options.size(); ++i) {
        question.options[i].text = options[i];
    }
    return true;
}

void AiQuestionGenerator::fillFromFallback(Question& question, int questionNumber) const {
    question.scenario = questionNumber == 1 ? sceneLine() : std::string();
    question.text =
        kQuestionForms[static_cast<std::size_t>(formIndexFor(questionNumber))].stem;

    for (QuestionOption& option : question.options) {
        std::array<std::pair<double, InterestDimension>, 5> ranked{};
        for (int i = 0; i < 5; ++i) {
            const InterestDimension dim = static_cast<InterestDimension>(i);
            ranked[static_cast<std::size_t>(i)] = {optionValue(option, dim), dim};
        }
        std::sort(ranked.begin(), ranked.end(), [](const auto& left, const auto& right) {
            return left.first > right.first;
        });

        if (ranked[0].first >= 0.65 && ranked[1].first >= 0.65) {
            option.text = "I would make both " + activityDescription(ranked[0].second) +
                          " and " + activityDescription(ranked[1].second) +
                          " main highlights of the day.";
        } else if (ranked[0].first >= 0.65) {
            option.text = "I would focus on " + activityDescription(ranked[0].second) + ".";
        } else if (ranked[0].first >= 0.42 && ranked[1].first >= 0.42 &&
                   ranked[0].first - ranked[1].first < 0.15) {
            option.text = "I would split my time evenly between " +
                          activityDescription(ranked[0].second) + " and " +
                          activityDescription(ranked[1].second) + ".";
        } else {
            option.text = "I would enjoy a balanced day with a variety of experiences.";
        }
    }
}

QuestionGenerationSource AiQuestionGenerator::generate(Question& question,
                                                       int questionNumber,
                                                       const std::string& theme) {
    const std::string label = "Q" + std::to_string(questionNumber) + " ";
    if (providerAvailable() && skipQuestions_ > 0) {
        --skipQuestions_;
        usage_.noteFailure(label + "skipped after repeated connection failures");
    } else if (providerAvailable()) {
        const std::string basePrompt = buildUserPrompt(question, questionNumber, theme);
        constexpr int kAttempts = 3;
        bool lastRejected = false;
        bool lastTransport = false;
        for (int attempt = 0; attempt < kAttempts; ++attempt) {
            std::string prompt = basePrompt;
            if (lastRejected) {
                prompt += "\nYour previous reply was rejected. Name no place of any kind "
                          "(not even a district or city other than Taichung), start every "
                          "option with \"I\", and never mention the other options.";
            }
            const ApiReply reply = callApi(prompt);
            usage_.recordReply(reply.body);
            if (!reply.body.empty()) {
                if (fillFromResponse(reply.body, question)) {
                    transportFailureStreak_ = 0;
                    previousQuestions_.push_back(question.text);
                    previousScenarios_.push_back(question.scenario);
                    return QuestionGenerationSource::CLOUDFLARE;
                }
                usage_.noteFailure(label + "reply rejected");
                lastRejected = true;
                lastTransport = false;
                continue;
            }
            usage_.noteFailure(label + reply.error);
            lastRejected = false;
            lastTransport = true;
            if (reply.quotaExhausted || reply.authRefused) {
                providerDisabled_ = true;
                break;
            }
            // No retry on connection errors; retry after a short pause otherwise.
            if (!reply.retryable) break;
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        if (!providerDisabled_) {
            transportFailureStreak_ = lastTransport ? transportFailureStreak_ + 1 : 0;
            if (transportFailureStreak_ >= 3) {
                skipQuestions_ = 2;
                transportFailureStreak_ = 0;
            }
        }
    }
    fillFromFallback(question, questionNumber);
    ++usage_.fallbackQuestions;
    previousQuestions_.push_back(question.text);
    return QuestionGenerationSource::LOCAL_FALLBACK;
}
