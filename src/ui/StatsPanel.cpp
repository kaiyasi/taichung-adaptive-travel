#include "ui/StatsPanel.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <unistd.h>
#include <vector>

#include "stats/AiUsage.hpp"

namespace {

constexpr std::size_t kWidth = 80;
constexpr std::size_t kPageLines = 21;
constexpr double kFreeNeuronsPerDay = 10000.0;
constexpr double kUsdPerNeuron = 0.011 / 1000.0;

const char* const kAxisNames[5] = {"Nature", "Culture", "Food", "Urban", "Art"};
const char* const kPersonas[5] = {"OPEN-AIR WANDERER", "THE HISTORIAN", "FOOD FIRST",
                                  "CITY STRIDER", "THE GALLERY WALKER"};

struct Session {
    std::string sid;
    long ts = 0;
    std::string region;
    std::string transport;
    int hours = 0;
    int stops = 0;
    int minutes = 0;
    int questions = 0;
    double km = 0.0;
    std::array<double, 5> axes{};
};

struct Feedback {
    long id = 0;
    long ts = 0;
    int overall = 0;
    int fit = 0;
    int clarity = 0;
    std::string comment;
};

struct Snapshot {
    long ts = 0;
    AiUsage usage;
};

struct Data {
    std::set<std::string> started;
    std::vector<Session> sessions;
    std::vector<Feedback> feedback;
    std::map<std::string, Snapshot> usage;
};

std::string taipeiTime(long ts) {
    const std::time_t shifted = static_cast<std::time_t>(ts + 8 * 3600);
    std::tm parts{};
    gmtime_r(&shifted, &parts);
    char buffer[24];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M", &parts);
    return buffer;
}

std::string taipeiDay(long ts) {
    return taipeiTime(ts).substr(0, 10);
}

std::string fixed(double value, int digits) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.*f", digits, value);
    return buffer;
}

std::string withCommas(long value) {
    std::string text = std::to_string(value);
    for (int i = static_cast<int>(text.size()) - 3; i > 0; i -= 3) text.insert(static_cast<std::size_t>(i), ",");
    return text;
}

std::string bar(double value) {
    const int filled = std::clamp(static_cast<int>(value * 10.0 + 0.5), 0, 10);
    return "[" + std::string(static_cast<std::size_t>(filled), '#') +
           std::string(static_cast<std::size_t>(10 - filled), '.') + "]";
}

std::string rating(int value) {
    return value > 0 ? std::to_string(value) : "-";
}

std::string padRight(const std::string& text, std::size_t width) {
    return text.size() >= width ? text : text + std::string(width - text.size(), ' ');
}

std::vector<std::string> wrap(const std::string& text, std::size_t width) {
    std::vector<std::string> lines;
    std::string current;
    std::size_t i = 0;
    while (i < text.size()) {
        std::size_t end = i + 1;
        while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) ++end;
        current += text.substr(i, end - i);
        i = end;
        if (current.size() >= width) {
            const std::size_t space = current.rfind(' ');
            if (space != std::string::npos && space > 0 && i < text.size()) {
                lines.push_back(current.substr(0, space));
                current = current.substr(space + 1);
            } else {
                lines.push_back(current);
                current.clear();
            }
        }
    }
    if (!current.empty()) lines.push_back(current);
    if (lines.empty()) lines.push_back("");
    return lines;
}

Data load(const StatsStore& store) {
    Data data;
    for (const nlohmann::json& event : store.readAll()) {
        try {
            const std::string type = event.value("type", "");
            const std::string sid = event.value("sid", "");
            if (type == "start") {
                data.started.insert(sid);
            } else if (type == "done") {
                Session session;
                session.sid = sid;
                session.ts = event.value("ts", 0L);
                session.region = event.value("region", "");
                session.transport = event.value("transport", "");
                session.hours = event.value("hours", 0);
                session.stops = event.value("stops", 0);
                session.minutes = event.value("minutes", 0);
                session.questions = event.value("questions", 0);
                session.km = event.value("km", 0.0);
                if (event.contains("axes") && event["axes"].is_array()) {
                    for (std::size_t k = 0; k < 5 && k < event["axes"].size(); ++k) {
                        session.axes[k] = event["axes"][k].get<double>();
                    }
                }
                data.started.insert(sid);
                data.sessions.push_back(session);
            } else if (type == "usage") {
                Snapshot snapshot;
                snapshot.ts = event.value("ts", 0L);
                snapshot.usage.calls = event.value("calls", 0);
                snapshot.usage.answered = event.value("answered", 0);
                snapshot.usage.promptTokens = event.value("promptTokens", 0L);
                snapshot.usage.completionTokens = event.value("completionTokens", 0L);
                snapshot.usage.neurons = event.value("neurons", 0.0);
                // -1 = old record without this field
                snapshot.usage.fallbackQuestions = event.value("fallbackQuestions", -1);
                if (event.contains("failures") && event["failures"].is_array()) {
                    for (const nlohmann::json& reason : event["failures"]) {
                        if (reason.is_string()) snapshot.usage.failures.push_back(reason.get<std::string>());
                    }
                }
                Snapshot& stored = data.usage[sid];
                if (snapshot.usage.calls >= stored.usage.calls) stored = snapshot;
            } else if (type == "feedback") {
                Feedback entry;
                entry.id = event.value("id", 0L);
                entry.ts = event.value("ts", 0L);
                entry.overall = event.value("overall", 0);
                entry.fit = event.value("fit", 0);
                entry.clarity = event.value("clarity", 0);
                entry.comment = event.value("comment", "");
                data.feedback.push_back(entry);
            }
        } catch (...) {
        }
    }
    std::sort(data.sessions.begin(), data.sessions.end(),
              [](const Session& a, const Session& b) { return a.ts > b.ts; });
    std::sort(data.feedback.begin(), data.feedback.end(),
              [](const Feedback& a, const Feedback& b) { return a.id > b.id; });
    return data;
}

double average(const std::vector<int>& values) {
    long sum = 0;
    int count = 0;
    for (int value : values) {
        if (value > 0) {
            sum += value;
            ++count;
        }
    }
    return count == 0 ? 0.0 : static_cast<double>(sum) / count;
}

std::vector<std::string> overviewLines(const Data& data) {
    std::vector<std::string> out;
    const std::size_t started = data.started.size();
    const std::size_t done = data.sessions.size();
    out.push_back("PEOPLE        started " + std::to_string(started) + "   completed " +
                  std::to_string(done) + "   completion " +
                  (started == 0 ? std::string("-") : std::to_string(done * 100 / started) + "%"));
    std::vector<int> overall, fit, clarity;
    for (const Feedback& f : data.feedback) {
        overall.push_back(f.overall);
        fit.push_back(f.fit);
        clarity.push_back(f.clarity);
    }
    out.push_back("FEEDBACK      " + std::to_string(data.feedback.size()) + " entries   overall " +
                  fixed(average(overall), 2) + "   route fit " + fixed(average(fit), 2) +
                  "   clarity " + fixed(average(clarity), 2));
    out.push_back("");
    out.push_back("AVERAGE PREFERENCE  (" + std::to_string(done) + " completed sessions)");
    std::array<double, 5> mean{};
    for (const Session& s : data.sessions) {
        for (std::size_t k = 0; k < 5; ++k) mean[k] += s.axes[k];
    }
    for (std::size_t k = 0; k < 5; ++k) {
        const double value = done == 0 ? 0.0 : mean[k] / static_cast<double>(done);
        out.push_back("  " + padRight(kAxisNames[k], 9) + bar(value) + "  " + fixed(value, 2));
    }
    out.push_back("");
    std::array<int, 5> personas{};
    std::map<std::string, int> regions, transports;
    long hours = 0;
    for (const Session& s : data.sessions) {
        const std::size_t top = static_cast<std::size_t>(
            std::max_element(s.axes.begin(), s.axes.end()) - s.axes.begin());
        ++personas[top];
        ++regions[s.region];
        ++transports[s.transport];
        hours += s.hours;
    }
    out.push_back("PERSONAS");
    for (std::size_t k = 0; k < 5; ++k) {
        out.push_back("  " + padRight(kPersonas[k], 20) + std::to_string(personas[k]));
    }
    const auto inlineCounts = [](const std::string& label, const std::map<std::string, int>& counts) {
        std::string line = padRight(label, 14);
        bool first = true;
        for (const auto& [name, count] : counts) {
            line += (first ? "" : "   ") + name + " " + std::to_string(count);
            first = false;
        }
        return counts.empty() ? line + "-" : line;
    };
    out.push_back(inlineCounts("REGIONS", regions));
    out.push_back(inlineCounts("TRAVEL MODES", transports));
    out.push_back(padRight("TIME BUDGET", 14) + "average " +
                  (done == 0 ? std::string("-") : fixed(static_cast<double>(hours) / static_cast<double>(done), 1) + " hr"));
    return out;
}

std::vector<std::string> sessionLines(const Data& data) {
    std::vector<std::string> out;
    if (data.sessions.empty()) out.push_back("No completed sessions yet.");
    for (const Session& s : data.sessions) {
        out.push_back(taipeiTime(s.ts) + "  " + s.region + " / " + s.transport + " / " +
                      std::to_string(s.stops) + " stops / " + std::to_string(s.hours) + " hr / " +
                      fixed(s.km, 1) + " km");
        std::string line = "   ";
        const char letters[5] = {'N', 'C', 'F', 'U', 'A'};
        for (std::size_t k = 0; k < 5; ++k) line += std::string(1, letters[k]) + " " + fixed(s.axes[k], 2) + "  ";
        const auto usage = data.usage.find(s.sid);
        if (usage != data.usage.end()) {
            const AiUsage& ai = usage->second.usage;
            line += " AI " + (ai.fallbackQuestions < 0 ? std::string("n/a")
                                                       : std::to_string(std::max(0, s.questions - ai.fallbackQuestions)) + "/" +
                                                             std::to_string(s.questions)) +
                    " questions  " + std::to_string(ai.answered) + "/" +
                    std::to_string(ai.calls) + " calls  " + fixed(ai.neurons, 1) + " neurons";
        }
        out.push_back(line);
        if (usage != data.usage.end() && !usage->second.usage.failures.empty()) {
            std::string issues = "   issues: ";
            for (std::size_t i = 0; i < usage->second.usage.failures.size(); ++i) {
                issues += (i == 0 ? "" : "; ") + usage->second.usage.failures[i];
            }
            for (const std::string& piece : wrap(issues, 74)) out.push_back(piece);
        }
        out.push_back("");
    }
    return out;
}

std::vector<std::string> feedbackLines(const Data& data) {
    std::vector<std::string> out;
    if (data.feedback.empty()) out.push_back("No feedback yet.");
    for (const Feedback& f : data.feedback) {
        char id[16];
        std::snprintf(id, sizeof(id), "FB-%04ld", f.id);
        out.push_back(std::string(id) + "  " + taipeiTime(f.ts) + "   overall " + rating(f.overall) +
                      "   route fit " + rating(f.fit) + "   clarity " + rating(f.clarity));
        if (!f.comment.empty()) {
            for (const std::string& piece : wrap(f.comment, 70)) out.push_back("   " + piece);
        }
        out.push_back("");
    }
    return out;
}

std::vector<std::string> apiLines(const Data& data) {
    std::vector<std::string> out;
    AiUsage total;
    std::map<std::string, double> perDay;
    for (const auto& [sid, snapshot] : data.usage) {
        total.add(snapshot.usage);
        perDay[taipeiDay(snapshot.ts)] += snapshot.usage.neurons;
    }
    out.push_back("CALLS        " + std::to_string(total.calls) + " total   " + std::to_string(total.answered) +
                  " answered   " + std::to_string(data.usage.size()) + " sessions");
    std::map<std::string, int> askedBySession;
    for (const Session& session : data.sessions) askedBySession[session.sid] = session.questions;
    int askedQuestions = 0;
    int fallbackQuestions = 0;
    int unknownSessions = 0;
    for (const auto& [sid, snapshot] : data.usage) {
        if (snapshot.usage.fallbackQuestions < 0) {
            ++unknownSessions;
            continue;
        }
        fallbackQuestions += snapshot.usage.fallbackQuestions;
        const auto asked = askedBySession.find(sid);
        if (asked != askedBySession.end()) askedQuestions += asked->second;
    }
    out.push_back("QUESTIONS    " + std::to_string(std::max(0, askedQuestions - fallbackQuestions)) +
                  " by AI   " + std::to_string(fallbackQuestions) + " from the built-in set" +
                  (unknownSessions > 0 ? "   (" + std::to_string(unknownSessions) + " older session n/a)" : std::string()));
    out.push_back("TOKENS       prompt " + withCommas(total.promptTokens) + "   completion " +
                  withCommas(total.completionTokens));
    out.push_back("NEURONS      " + fixed(total.neurons, 1) + " total   " +
                  (data.usage.empty() ? std::string("-")
                                      : fixed(total.neurons / static_cast<double>(data.usage.size()), 1)) +
                  " per session");
    double billable = 0.0;
    for (const auto& [day, neurons] : perDay) billable += std::max(0.0, neurons - kFreeNeuronsPerDay);
    out.push_back("LIST PRICE   US$" + fixed(total.neurons * kUsdPerNeuron, 4) +
                  "   (US$0.011 per 1,000 neurons, before the free allowance)");
    out.push_back("BILLABLE     US$" + fixed(billable * kUsdPerNeuron, 4) +
                  "   (only usage above 10,000 neurons per day)");
    out.push_back("");
    out.push_back("PER DAY (UTC+8)       neurons   of free 10,000");
    for (auto it = perDay.rbegin(); it != perDay.rend(); ++it) {
        out.push_back("  " + padRight(it->first, 14) + padRight(fixed(it->second, 1), 12) +
                      fixed(it->second * 100.0 / kFreeNeuronsPerDay, 1) + "%");
    }
    out.push_back("");
    out.push_back("Estimated from the usage field of each Workers AI response. The Cloudflare");
    out.push_back("dashboard is the authoritative figure.");
    return out;
}

bool clearEnabled() {
    const char* term = std::getenv("TERM");
    return term != nullptr && *term != '\0' && std::string(term) != "dumb" && isatty(STDOUT_FILENO) != 0 &&
           std::getenv("NO_COLOR") == nullptr;
}

}  // namespace

void runStatsPanel(const StatsStore& store) {
    if (!store.enabled()) {
        std::cout << "\n  Statistics are not configured on this server.\n\n";
        return;
    }
    Data data = load(store);
    int tab = 1;
    int page = 0;
    while (true) {
        std::vector<std::string> lines;
        const char* title = "OVERVIEW";
        switch (tab) {
            case 1: lines = overviewLines(data); title = "OVERVIEW"; break;
            case 2: lines = sessionLines(data); title = "SESSIONS"; break;
            case 3: lines = feedbackLines(data); title = "FEEDBACK"; break;
            default: lines = apiLines(data); title = "API USAGE"; break;
        }
        const int pages = std::max(1, static_cast<int>((lines.size() + kPageLines - 1) / kPageLines));
        page = std::clamp(page, 0, pages - 1);

        if (clearEnabled()) std::cout << "\033[2J\033[H";
        const std::string head = "  +-- STATISTICS / " + std::string(title) + " ";
        const std::string tail = " page " + std::to_string(page + 1) + "/" + std::to_string(pages) + " --+";
        std::cout << head << std::string(kWidth > head.size() + tail.size() ? kWidth - head.size() - tail.size() : 1, '=')
                  << tail << "\n\n";
        const std::size_t first = static_cast<std::size_t>(page) * kPageLines;
        for (std::size_t i = first; i < lines.size() && i < first + kPageLines; ++i) {
            std::cout << "  " << lines[i] << '\n';
        }
        std::cout << "\n  [1] Overview  [2] Sessions  [3] Feedback  [4] API usage\n"
                  << "  [n] next page  [p] previous page  [r] reload  [q] quit\n"
                  << "  >> ";
        std::string input;
        if (!std::getline(std::cin, input)) return;
        input.erase(0, input.find_first_not_of(" \t"));
        if (input.empty()) continue;
        const char command = static_cast<char>(std::tolower(static_cast<unsigned char>(input[0])));
        if (command == 'q') return;
        if (command >= '1' && command <= '4') {
            tab = command - '0';
            page = 0;
        } else if (command == 'n') {
            ++page;
        } else if (command == 'p') {
            --page;
        } else if (command == 'r') {
            data = load(store);
        }
    }
}
