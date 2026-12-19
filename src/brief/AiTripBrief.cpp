#include "brief/AiTripBrief.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <httplib.h>
#include <iterator>
#include <nlohmann/json.hpp>
#include <sstream>
#include <iomanip>

namespace {

const std::string kModel = "@cf/ibm-granite/granite-4.0-h-micro";

constexpr char kSystemPrompt[] =
    "You write the opening of an English route report for a Taichung day-trip "
    "planner. Output exactly two sentences of plain ASCII prose, no Markdown, "
    "no lists, no headings, no emoji, at most 300 characters. Use only " 
    "the facts supplied. Never invent opening hours, prices, availability, "
    "history, or transit details, and never add numbers that were not given. "
    "You may let the stated traveller focus colour the wording, but do not "
    "name or score it. "
    "Sound like a calm local guide, not a brochure. End with a full stop.";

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

std::string trimmed(const std::string& value) {
    const auto first = std::find_if_not(value.begin(), value.end(),
                                        [](unsigned char character) {
                                            return std::isspace(character);
                                        });
    const auto last = std::find_if_not(value.rbegin(), value.rend(),
                                       [](unsigned char character) {
                                           return std::isspace(character);
                                       }).base();
    return std::string(first, last);
}

std::string clockHhMm(int minutes) {
    const int rest = ((minutes % 1440) + 1440) % 1440;
    std::ostringstream out;
    out << std::setfill('0') << std::setw(2) << rest / 60 << ':' << std::setw(2)
        << rest % 60;
    return out.str();
}

std::string minutesText(int minutes) {
    const int hours = minutes / 60;
    const int rest = minutes % 60;
    if (hours > 0 && rest == 0) return std::to_string(hours) + " hr";
    std::ostringstream out;
    if (hours > 0) out << hours << " hr ";
    out << rest << " min";
    return out.str();
}

std::string kmText(double km) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(1) << km;
    return out.str();
}

std::string tidy(std::string text) {
    for (std::size_t i = 1; i < text.size();) {
        if (text[i] == ' ' && text[i - 1] == ' ') {
            text.erase(i, 1);
            continue;
        }
        if ((text[i] == '.' || text[i] == ',' || text[i] == ';') &&
            text[i - 1] == ' ') {
            text.erase(i - 1, 1);
            --i;
            continue;
        }
        ++i;
    }
    while (text.size() > 1 && text.back() == '.' &&
           text[text.size() - 2] == '.') {
        text.pop_back();
    }
    return trimmed(text);
}

bool isUsableBrief(const std::string& text) {
    if (text.size() < 60 || text.size() > 500) return false;
    for (unsigned char character : text) {
        if (character < 32 || character > 126) return false;
    }
    if (text.find('\n') != std::string::npos) return false;
    if (text.find("  ") != std::string::npos) return false;
    for (char character : std::string("*#`_[]")) {
        if (text.find(character) != std::string::npos) return false;
    }
    if (text.find("..") != std::string::npos) return false;
    if (text.back() != '.') return false;

    int sentences = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '.') continue;
        // skip decimal points
        const bool decimal = i > 0 && i + 1 < text.size() &&
                             std::isdigit(static_cast<unsigned char>(text[i - 1])) &&
                             std::isdigit(static_cast<unsigned char>(text[i + 1]));
        if (!decimal) ++sentences;
    }
    return sentences >= 1 && sentences <= 3;
}

std::string fitBrief(const std::string& text, std::size_t limit) {
    if (text.size() <= limit) return text;
    std::size_t cut = 0;
    for (std::size_t i = 1; i + 2 < text.size(); ++i) {
        if (text[i] != '.' || text[i + 1] != ' ') continue;
        const bool decimal =
            std::isdigit(static_cast<unsigned char>(text[i - 1])) &&
            std::isdigit(static_cast<unsigned char>(text[i + 2]));
        if (decimal) continue;
        if (i + 1 > limit) break;
        cut = i + 1;
    }
    if (cut == 0) return "";
    return trimmed(text.substr(0, cut));
}

bool extractModelText(const std::string& body, std::string& text) {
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
    if (result.contains("response") && result["response"].is_string()) {
        text = result["response"].get<std::string>();
        return true;
    }
    if (result.contains("choices") && result["choices"].is_array() &&
        !result["choices"].empty()) {
        const nlohmann::json& first = result["choices"][0];
        if (first.is_object() && first.contains("message") &&
            first["message"].is_object() &&
            first["message"].contains("content") &&
            first["message"]["content"].is_string()) {
            text = first["message"]["content"].get<std::string>();
            return true;
        }
    }
    return false;
}

const char* dominantInterest(const Interest& interest) {
    struct Axis {
        const char* label;
        double value;
    };
    const Axis axes[] = {{"nature", interest.nature},
                         {"culture", interest.culture},
                         {"food", interest.food},
                         {"urban", interest.urban},
                         {"art", interest.art}};
    int best = 0;
    for (int i = 1; i < 5; ++i) {
        if (axes[i].value > axes[best].value) best = i;
    }
    return axes[best].label;
}

}  // namespace

AiTripBrief::AiTripBrief()
    : accountId_(getenvOrEmpty("CF_ACCOUNT_ID")),
      apiToken_(getenvOrEmpty("CF_API_TOKEN")),
      baseUrl_(getenvOrEmpty("CF_API_BASE_URL")) {
    if (apiToken_.empty()) {
        apiToken_ = tokenFromFile(getenvOrEmpty("CF_API_TOKEN_FILE"));
    }
    if (baseUrl_.empty()) {
        baseUrl_ = "https://api.cloudflare.com";
    }
}

AiTripBrief::ApiReply AiTripBrief::callApi(
    const std::string& userPrompt) const {
    ApiReply reply;
    try {
        nlohmann::json requestBody;
        requestBody["messages"] = nlohmann::json::array({
            {{"role", "system"}, {"content", kSystemPrompt}},
            {{"role", "user"}, {"content", userPrompt}},
        });
        requestBody["max_tokens"] = 320;
        requestBody["temperature"] = 0.4;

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
            reply.retryable = (response.error() == httplib::Error::Read);
            return reply;
        }
        if (response->status != 200 || response->body.size() > 65536) {
            return reply;
        }
        reply.body = response->body;
        return reply;
    } catch (...) {
        return reply;
    }
}

TripBrief AiTripBrief::write(const UserProfile& profile, const Route& route,
                             const std::vector<Attraction>& attractions) const {
    TripBrief brief;
    if (route.attractionIndices.empty() || accountId_.empty() ||
        apiToken_.empty()) {
        return brief;
    }

    std::ostringstream facts;
    facts << "Region: " << (route.region.empty() ? "Taichung" : route.region)
          << ". Travel mode: " << route.transportation << ". Start: "
          << clockHhMm(route.departureMinutes) << ". End: "
          << clockHhMm(route.departureMinutes + route.totalMinutes)
          << ". Total: " << minutesText(route.totalMinutes) << ". Distance: "
          << kmText(route.travelKm) << " km. Stops in order: ";
    bool firstStop = true;
    for (int index : route.attractionIndices) {
        if (index < 0 || index >= static_cast<int>(attractions.size())) continue;
        const Attraction& stop = attractions[static_cast<std::size_t>(index)];
        if (!firstStop) facts << "; ";
        facts << stop.name << " (" << stop.district << ", "
              << minutesText(stop.visitDurationMin) << ")";
        firstStop = false;
    }
    if (route.overBudgetMinutes > 0) {
        facts << ". The plan runs " << minutesText(route.overBudgetMinutes)
              << " past the available time";
    }
    facts << ". Traveller focus: " << dominantInterest(profile.interest)
          << ". Write exactly two sentences opening the route report. Use the "
             "given time and distance strings exactly as written; do not convert "
             "units, add numbers, or invent facts.";

    // Retry once if the reply was unusable (not on network errors).
    for (int attempt = 0; attempt < 2; ++attempt) {
        const ApiReply reply = callApi(facts.str());
        usage_.recordReply(reply.body);
        if (reply.body.empty()) {
            if (reply.retryable) continue;
            return brief;
        }

        std::string text;
        if (!extractModelText(reply.body, text)) continue;
        text = fitBrief(tidy(text), 420);
        if (!isUsableBrief(text)) continue;

        brief.text = text;
        brief.fromCloudflare = true;
        return brief;
    }
    return brief;
}