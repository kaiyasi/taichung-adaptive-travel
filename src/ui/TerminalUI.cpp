#include "ui/TerminalUI.hpp"

#include "ui/Logos.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#include "common/TaichungRegion.hpp"

// ANSI clear/color only on a real terminal; TERM=dumb, NO_COLOR or a pipe
// gets plain output. Layout is ASCII, 80 columns.

namespace {

constexpr std::size_t kWidth = 80;
constexpr std::size_t kPanelInner = kWidth - 4;
constexpr std::size_t kMaxQuestions = 13;
constexpr int kSetupSteps = 4;
constexpr std::size_t kLeaderWidth = 18;
constexpr std::size_t kStripCell = 19;
constexpr int kBudgetCells = 40;
struct StartPreset {
    const char* name;
    double latitude;
    double longitude;
};

const StartPreset kStartPresets[] = {
    {"Taichung TRA Station", 24.13728, 120.68691},
    {"Taichung City Hall MRT", 24.16199, 120.649035},
    {"HSR Taichung Station", 24.110119, 120.614053},
};

const char* const kTransportModes[] = {"Walk",  "Bike",  "Scooter", "Car",
                                       "Bus",   "Train", "Metro"};
constexpr int kTransportCount = 7;

std::string trim(const std::string& value) {
    const std::size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    const std::size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::string lower(std::string value) {
    for (char& character : value) {
        if (character >= 'A' && character <= 'Z') {
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
    return value;
}

std::string upper(std::string value) {
    for (char& character : value) {
        if (character >= 'a' && character <= 'z') {
            character = static_cast<char>(character - 'a' + 'A');
        }
    }
    return value;
}

std::string repeat(char character, std::size_t count) {
    return std::string(count, character);
}

// ---- Colors ----
// Applied after padding so escape codes don't affect width.

enum class Tone { PLAIN, ACCENT, DIM, GOOD, WARN };

const char* ansiCode(Tone tone) {
    switch (tone) {
        case Tone::ACCENT: return "\033[36m";
        case Tone::DIM:    return "\033[2m";
        case Tone::GOOD:   return "\033[32m";
        case Tone::WARN:   return "\033[33m";
        case Tone::PLAIN:  break;
    }
    return "";
}

bool colorEnabled() {
    static const bool enabled = [] {
        if (std::getenv("NO_COLOR") != nullptr) return false;
        const char* terminal = std::getenv("TERM");
        if (terminal == nullptr || *terminal == '\0') return false;
        const std::string name(terminal);
        if (name == "dumb" || name == "unknown") return false;
        return isatty(STDOUT_FILENO) != 0;
    }();
    return enabled;
}

std::string paint(const std::string& text, Tone tone) {
    if (tone == Tone::PLAIN || !colorEnabled()) return text;
    return std::string(ansiCode(tone)) + text + "\033[0m";
}

// 256-color, tent logo only.
std::string paint256(const std::string& text, int code) {
    if (!colorEnabled()) return text;
    return "\033[38;5;" + std::to_string(code) + "m" + text + "\033[0m";
}

int tentColorCode(char key) {
    switch (key) {
        case 'g': return 106;
        case 'y': return 214;
        case 'o': return 208;
        case 'r': return 160;
        case 'b': return 31;
        default:  return 7;
    }
}

std::string paintTentRow(std::size_t row) {
    const std::string chars = logo::kTent[row];
    const std::string colors = logo::kTentColors[row];
    std::string out;
    std::size_t i = 0;
    while (i < chars.size()) {
        std::size_t j = i;
        while (j < chars.size() && colors[j] == colors[i]) ++j;
        const std::string run = chars.substr(i, j - i);
        out += colors[i] == ' ' ? run : paint256(run, tentColorCode(colors[i]));
        i = j;
    }
    return out;
}

std::string padRight(const std::string& text, std::size_t width) {
    if (text.size() >= width) return text;
    return text + std::string(width - text.size(), ' ');
}

std::string centerIn(const std::string& text, std::size_t width) {
    if (text.size() >= width) return text;
    const std::size_t left = (width - text.size()) / 2;
    return std::string(left, ' ') + text +
           std::string(width - text.size() - left, ' ');
}

// STATS_KEYWORD opens the stats panel from the first prompt; unset disables it.
bool isStatsKeyword(const std::string& input) {
    const char* keyword = std::getenv("STATS_KEYWORD");
    if (keyword == nullptr || *keyword == '\0') return false;
    return lower(input) == lower(keyword);
}

// Reads one trimmed line; throws TerminalInputClosed at end of input.
std::string readLine(const std::string& prompt) {
    std::cout << prompt << std::flush;
    std::string line;
    if (!std::getline(std::cin, line)) {
        throw TerminalInputClosed{};
    }
    return trim(line);
}

std::vector<std::string> wrapText(const std::string& text, std::size_t width) {
    std::vector<std::string> lines;
    if (width < 1) width = 1;
    std::istringstream words(text);
    std::string word;
    std::string current;
    while (words >> word) {
        while (word.size() > width) {
            if (!current.empty()) {
                lines.push_back(current);
                current.clear();
            }
            lines.push_back(word.substr(0, width));
            word.erase(0, width);
        }
        if (current.empty()) {
            current = word;
        } else if (current.size() + 1 + word.size() <= width) {
            current += ' ';
            current += word;
        } else {
            lines.push_back(current);
            current = word;
        }
    }
    if (!current.empty()) lines.push_back(current);
    if (lines.empty()) lines.push_back("");
    return lines;
}

void printField(const std::string& indent, const std::string& label,
                const std::string& text, Tone labelTone = Tone::PLAIN) {
    const std::size_t prefix = indent.size() + label.size();
    const std::size_t width = kWidth > prefix + 10 ? kWidth - prefix : 10;
    const std::vector<std::string> lines = wrapText(text, width);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i == 0) {
            std::cout << indent << paint(label, labelTone) << lines[i] << '\n';
        } else {
            std::cout << indent << std::string(label.size(), ' ') << lines[i]
                      << '\n';
        }
    }
}

void printRibbon(const std::string& left, const std::string& right,
                 char fill = '-') {
    std::string prefix = "  +-- " + left + " ";
    std::string suffix = right.empty() ? " --+" : " " + right + " --+";
    if (prefix.size() + suffix.size() > kWidth) suffix = " --+";
    if (prefix.size() + suffix.size() > kWidth) {
        prefix.resize(kWidth - suffix.size());
    }
    std::cout << paint(prefix, Tone::ACCENT)
              << paint(repeat(fill, kWidth - prefix.size() - suffix.size()) +
                           suffix,
                       Tone::DIM)
              << '\n';
}

void printWayfindingRule(char fill = '-') {
    std::cout << "  ";
    for (std::size_t i = 0; i < kWidth - 2; ++i) {
        std::cout << (i % 13 == 0 ? '+' : fill);
    }
    std::cout << '\n';
}

void printCompassLine(const std::string& mark, const std::string& detail) {
    constexpr std::size_t kMarkWidth = 20;
    constexpr std::size_t kRightWidth = kWidth - 2 - kMarkWidth - 3;
    const std::vector<std::string> lines = wrapText(detail, kRightWidth);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        std::cout << "  "
                  << (i == 0 ? paint(padRight(mark, kMarkWidth), Tone::ACCENT)
                             : std::string(kMarkWidth, ' '))
                  << " | " << lines[i] << '\n';
    }
}

// ---- Cards ----

void printBorder(const std::string& left = "", const std::string& right = "",
                 char fill = '-', Tone tone = Tone::ACCENT) {
    std::string head = "+";
    head += fill;
    if (!left.empty()) head += "[ " + left + " ]";
    std::string tail;
    if (!right.empty()) tail = "[ " + right + " ]" + std::string(1, fill);
    if (head.size() + tail.size() > kWidth - 2) tail.clear();
    if (head.size() > kWidth - 2) head.resize(kWidth - 2);
    std::cout << paint(head, tone)
              << paint(repeat(fill, kWidth - 1 - head.size() - tail.size()) +
                           tail,
                       Tone::DIM)
              << "+\n";
}

void printPanelRaw(std::string text) {
    if (text.size() > kPanelInner) text.resize(kPanelInner);
    text += std::string(kPanelInner - text.size(), ' ');
    std::cout << "| " << text << " |\n";
}

void printPanelRow(const std::string& indent, const std::string& label,
                   const std::string& text) {
    const std::size_t prefix = indent.size() + label.size();
    const std::size_t width = kPanelInner > prefix + 10 ? kPanelInner - prefix : 10;
    const std::vector<std::string> lines = wrapText(text, width);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        std::string row = indent;
        row += i == 0 ? label : std::string(label.size(), ' ');
        row += lines[i];
        printPanelRaw(row);
    }
}

// "Label ..... " so values line up in a column of dots.
std::string leader(const std::string& label) {
    std::string out = label + " ";
    while (out.size() + 1 < kLeaderWidth) out += '.';
    return out + " ";
}

// ---- Profile ----

struct ProfileAxis {
    const char* label;
    double value;
    const char* title;
    const char* note;
};

using ProfileAxes = std::array<ProfileAxis, 5>;

ProfileAxes profileAxes(const Interest& interest) {
    return {{{"Nature", interest.nature, "OPEN-AIR WANDERER",
              "Parks, ridgelines, and open air carry the day."},
             {"Culture", interest.culture, "THE HISTORIAN",
              "Temples, old streets, and local heritage carry the day."},
             {"Food", interest.food, "FOOD FIRST",
              "Markets and local dishes lead; the next meal is a waypoint."},
             {"Urban", interest.urban, "CITY STRIDER",
              "Dense blocks, landmarks, and shopping streets carry the day."},
             {"Art", interest.art, "THE GALLERY WALKER",
              "Galleries, public art, and creative corners carry the day."}}};
}

std::size_t strongestAxis(const ProfileAxes& axes) {
    std::size_t best = 0;
    for (std::size_t i = 1; i < axes.size(); ++i) {
        if (axes[i].value > axes[best].value) best = i;
    }
    return best;
}

void printPersona(const Interest& interest) {
    const ProfileAxes axes = profileAxes(interest);
    const std::size_t top = strongestAxis(axes);
    std::size_t second = top == 0 ? 1 : 0;
    for (std::size_t i = 0; i < axes.size(); ++i) {
        if (i == top) continue;
        if (axes[i].value > axes[second].value) second = i;
    }

    std::cout << "  " << paint("TYPE  ", Tone::DIM)
              << paint(axes[top].title, Tone::ACCENT) << '\n';
    std::string note = axes[top].note;
    if (axes[top].value - axes[second].value < 0.10) {
        note += " ";
        note += axes[second].label;
        note += " runs close behind.";
    }
    printField("  ", "NOTE  ", note, Tone::DIM);
}

std::string personaTitle(const Interest& interest) {
    const ProfileAxes axes = profileAxes(interest);
    return axes[strongestAxis(axes)].title;
}

// ---- Regions ----

std::string regionGlyph(const std::string& label) {
    if (label == "Central City") return "|=| |=| |=|";
    if (label == "Tun Districts") return "_.-'-._.-'-._";
    if (label == "Mountain Line") return "/\\/\\ /\\/\\/\\";
    if (label == "Coastal Line") return "~  ~  ~  ~  ~";
    return "";
}

void printPanelStrip(bool withNames) {
    std::string glyphs;
    std::string names;
    for (taichung::Region region : taichung::kRegions) {
        const std::string label = taichung::regionLabel(region);
        glyphs += centerIn(regionGlyph(label), kStripCell);
        names += centerIn(upper(label), kStripCell);
    }
    std::cout << "  " << glyphs << '\n';
    if (withNames) std::cout << "  " << names << '\n';
}

struct RegionStyle {
    const char* texture;
    const char* tagline;
};

RegionStyle regionStyle(const std::string& label) {
    if (label == "Central City") {
        return {"+--", "old streets, dense blocks, lunch everywhere"};
    }
    if (label == "Tun Districts") {
        return {".-'-._", "low hills, big museums, unplanned corners"};
    }
    if (label == "Mountain Line") {
        return {"/\\ ", "ridges, orchards, and a longer horizon"};
    }
    if (label == "Coastal Line") {
        return {"~  ", "sea wind, harbor eats, wide open sky"};
    }
    return {"-", ""};
}

std::string textureLine(const std::string& unit, std::size_t width) {
    std::string line;
    while (line.size() < width) line += unit;
    line.resize(width);
    return line;
}

void printRegionBanner(const std::string& label) {
    const RegionStyle style = regionStyle(label);
    const std::size_t width = kWidth - 2;
    const std::string texture = textureLine(style.texture, width);
    std::cout << "  " << paint(texture, Tone::DIM) << '\n';
    std::string caption = "  " + padRight(upper(label), 16) + style.tagline;
    if (caption.size() > width) caption.resize(width);
    std::cout << paint(caption, Tone::ACCENT) << '\n';
    std::cout << "  " << paint(texture, Tone::DIM) << '\n';
}

// ---- Setup ----

// "[x] Region  >  [>] Start  >  [ ] Travel  >  [ ] Time" for the given step.
std::string setupTrail(int current) {
    static const char* const kNames[kSetupSteps] = {"Region", "Start", "Travel",
                                                    "Time"};
    std::string trail;
    for (int i = 0; i < kSetupSteps; ++i) {
        if (i > 0) trail += "  >  ";
        if (i + 1 < current) {
            trail += "[x] ";
        } else if (i + 1 == current) {
            trail += "[>] ";
        } else {
            trail += "[ ] ";
        }
        trail += kNames[i];
    }
    return trail;
}

void printStepOpen(int step, const std::string& title) {
    std::cout << '\n';
    printRibbon("SETUP / " + std::to_string(step) + " OF " +
                    std::to_string(kSetupSteps),
                title, step == 1 ? '=' : '-');
    printField("  ", "FLOW  ", setupTrail(step));
    std::cout << '\n';
}

void printCardClose() {
    std::cout << '\n';
}

void printReplanOpen(const std::string& title) {
    std::cout << '\n';
    printRibbon("REPLAN", title, '=');
    std::cout << '\n';
}

// ---- Notices ----

void printNotice(const std::string& text) {
    printField("  ", "[!] ", text, Tone::WARN);
}

void printCallout(const std::string& title, const std::string& text) {
    std::cout << '\n';
    printBorder("! " + title, "", '-', Tone::WARN);
    printPanelRow("", "[!] ", text);
    printBorder("", "", '-', Tone::WARN);
}

std::string formatMinutes(int minutes) {
    if (minutes < 0) minutes = 0;
    const int hours = minutes / 60;
    const int rest = minutes % 60;
    std::ostringstream out;
    if (hours > 0) out << hours << " hr ";
    out << rest << " min";
    if (hours > 0 && rest == 0) return std::to_string(hours) + " hr";
    return out.str();
}

std::string formatCoordinate(double value) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(6) << value;
    return out.str();
}

std::string formatKm(double km) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(1) << km;
    return out.str();
}

std::string formatScore(double value) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(2) << value;
    return out.str();
}

// 571456 -> 571,456
std::string formatCount(std::size_t value) {
    const std::string digits = std::to_string(value);
    std::string out;
    for (std::size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return out;
}

constexpr int kMinutesPerDay = 24 * 60;
// Always UTC+8, regardless of host TZ.
constexpr std::time_t kTaipeiUtcOffsetSeconds = 8 * 60 * 60;

std::tm taipeiTime(std::time_t now) {
    const std::time_t taipeiNow = now + kTaipeiUtcOffsetSeconds;
    std::tm time{};
#if defined(_WIN32)
    gmtime_s(&time, &taipeiNow);
#else
    gmtime_r(&taipeiNow, &time);
#endif
    return time;
}

std::string clockTime(int minutes) {
    int rest = minutes % kMinutesPerDay;
    if (rest < 0) rest += kMinutesPerDay;
    std::ostringstream out;
    out << std::setfill('0') << std::setw(2) << rest / 60 << ':' << std::setw(2)
        << rest % 60;
    return out.str();
}

std::string clockText(int minutes) {
    std::string text = clockTime(minutes);
    const int day = minutes / kMinutesPerDay;
    if (day > 0) text += " +" + std::to_string(day) + "d";
    return text;
}

// e.g. 01:06-02:06 +1d
std::string clockWindow(int arriveMinutes, int departMinutes) {
    const int arriveDay = arriveMinutes / kMinutesPerDay;
    const int departDay = departMinutes / kMinutesPerDay;
    if (arriveDay == departDay) {
        std::string text =
            clockTime(arriveMinutes) + "-" + clockTime(departMinutes);
        if (arriveDay > 0) text += " +" + std::to_string(arriveDay) + "d";
        return text;
    }
    return clockText(arriveMinutes) + "-" + clockText(departMinutes);
}

int nowMinutes() {
    const std::tm taipei = taipeiTime(std::time(nullptr));
    return taipei.tm_hour * 60 + taipei.tm_min;
}

std::string legSummary(int minutes, double km) {
    return formatMinutes(minutes) + "  /  " + formatKm(km) + " km";
}

// ---- Ticket ----

std::string clampText(const std::string& text, std::size_t width) {
    if (text.size() <= width) return text;
    if (width <= 2) return text.substr(0, width);
    return text.substr(0, width - 2) + "..";
}

std::string leftRight(const std::string& left, const std::string& right,
                      std::size_t width) {
    if (left.size() + right.size() + 1 > width) {
        const std::size_t room =
            width > right.size() + 2 ? width - right.size() - 2 : 0;
        return clampText(left, room) + "  " + right;
    }
    return left + std::string(width - left.size() - right.size(), ' ') + right;
}

std::string dateStamp() {
    const std::tm taipei = taipeiTime(std::time(nullptr));
    static const char* const kWeekdays[] = {"SUN", "MON", "TUE", "WED",
                                            "THU", "FRI", "SAT"};
    std::ostringstream out;
    out << std::setfill('0') << std::setw(4) << taipei.tm_year + 1900 << '-'
        << std::setw(2) << taipei.tm_mon + 1 << '-' << std::setw(2)
        << taipei.tm_mday << ' ' << kWeekdays[taipei.tm_wday % 7];
    return out.str();
}

// Fake barcode, seeded by the plan.
std::string barcodeLine(const std::string& seed, std::size_t width) {
    unsigned long long hash = 1469598103934665603ULL;
    for (unsigned char character : seed) {
        hash ^= character;
        hash *= 1099511628211ULL;
    }
    std::string out;
    while (out.size() + 5 < width) {
        hash = hash * 6364136223846793005ULL + 1442695040888963407ULL;
        const std::size_t bars = 1 + static_cast<std::size_t>((hash >> 33) % 4);
        out += std::string(bars, '|');
        out += ' ';
    }
    // resize() would pad with NUL.
    if (out.size() > width) {
        out.resize(width);
    } else {
        out.append(width - out.size(), ' ');
    }
    return out;
}

void printTripPass(const Route& route, const std::vector<Attraction>& attractions,
                   const std::string& persona) {
    constexpr std::size_t kLogoCols = logo::kRingCols;
    constexpr std::size_t kLogoRows = sizeof(logo::kRing) / sizeof(logo::kRing[0]);
    const std::size_t right = kPanelInner - 2 - kLogoCols - 3;

    std::cout << '\n';
    printBorder("", "", '=');
    printPanelRaw(leftRight("  TAICHUNG DAY PASS", dateStamp(), kPanelInner));
    printPanelRaw("");

    const std::string region =
        route.region.empty() ? std::string("Taichung") : route.region;
    std::string detail = route.transportation + " / " +
                         std::to_string(route.attractionIndices.size()) +
                         " stops / " + formatMinutes(route.availableMinutes);
    std::string distance = formatKm(route.travelKm) + " km";
    if (route.overBudgetMinutes > route.toleranceMinutes) {
        distance = "OVER " + formatMinutes(route.overBudgetMinutes);
    } else if (route.overBudgetMinutes > 0) {
        distance = "+" + formatMinutes(route.overBudgetMinutes);
    }
    const int endMinutes = route.departureMinutes + route.totalMinutes;

    std::vector<std::string> lines;
    lines.push_back(leftRight(upper(region), upper(persona), right));
    lines.push_back(leftRight(detail, distance, right));
    lines.push_back(leftRight(clockTime(route.departureMinutes) + " to " +
                                  clockText(endMinutes),
                              formatMinutes(route.totalMinutes) + " total", right));
    lines.push_back(std::string(right, '-'));

    const bool hasClock =
        route.legMinutes.size() == route.attractionIndices.size() &&
        route.legKm.size() == route.attractionIndices.size();
    const std::string startName =
        route.startLocationName.empty() ? std::string("Start") : route.startLocationName;
    lines.push_back(leftRight("(o) " + startName,
                              clockTime(route.departureMinutes), right));
    int cursor = route.departureMinutes;
    for (std::size_t position = 0; position < route.attractionIndices.size();
         ++position) {
        const int index = route.attractionIndices[position];
        if (index < 0 || index >= static_cast<int>(attractions.size())) continue;
        const Attraction& stop = attractions[static_cast<std::size_t>(index)];
        if (hasClock) {
            lines.push_back(" |  " + legSummary(route.legMinutes[position],
                                                 route.legKm[position]));
            cursor += route.legMinutes[position];
        }
        lines.push_back(clampText("[" + std::to_string(position + 1) + "] " +
                                      stop.name, right));
        const int arrive = cursor;
        cursor = arrive + stop.visitDurationMin;
        lines.push_back(clampText(" |  " + (hasClock ? clockTime(arrive) + "  " : std::string()) +
                                      "stay " + formatMinutes(stop.visitDurationMin), right));
    }
    lines.push_back(leftRight("(o) END", clockTime(endMinutes), right));

    const std::size_t rows = std::max(kLogoRows, lines.size());
    for (std::size_t row = 0; row < rows; ++row) {
        const std::string art = row < kLogoRows ? std::string(logo::kRing[row])
                                                : std::string();
        const std::string text = row < lines.size() ? lines[row] : std::string();
        printPanelRaw("  " + padRight(art, kLogoCols) + "   " + text);
    }

    printPanelRaw("");
    printPanelRaw("  " + barcodeLine(region + route.transportation +
                                         std::to_string(route.totalMinutes),
                                     kPanelInner - 2));
    printBorder("", "", '=');
}

// Used when the AI brief is unavailable.
std::string localBrief(const Route& route,
                       const std::vector<Attraction>& attractions) {
    if (route.attractionIndices.empty()) return "";
    const int firstIndex = route.attractionIndices.front();
    const int lastIndex = route.attractionIndices.back();
    if (firstIndex < 0 || firstIndex >= static_cast<int>(attractions.size()) ||
        lastIndex < 0 || lastIndex >= static_cast<int>(attractions.size())) {
        return "";
    }

    const std::string region =
        route.region.empty() ? std::string("Taichung") : route.region;
    const std::string mode = lower(route.transportation);
    const std::string start = clockText(route.departureMinutes);
    const std::string end =
        clockText(route.departureMinutes + route.totalMinutes);
    const std::size_t stops = route.attractionIndices.size();

    std::ostringstream out;
    if (stops == 1) {
        out << "A single " << mode << " stop in " << region << ", " << start
            << " to " << end << ", covering " << formatKm(route.travelKm)
            << " km.";
    } else {
        out << "A " << stops << "-stop " << mode << " day in " << region << ", "
            << start << " to " << end << ", with about "
            << formatKm(route.travelKm) << " km between stops.";
    }
    const Attraction& first = attractions[static_cast<std::size_t>(firstIndex)];
    const Attraction& last = attractions[static_cast<std::size_t>(lastIndex)];
    if (stops > 1) {
        out << " It opens at " << first.name << " and closes at " << last.name
            << ".";
    } else {
        out << " " << first.name << " is the whole route.";
    }
    if (route.overBudgetMinutes > 0) {
        out << " It runs " << formatMinutes(route.overBudgetMinutes)
            << " past your available time.";
    }
    return out.str();
}

// Time bar: ~ travel, # visit, . spare, ^ limit when over.
void printBudgetBar(const Route& route) {
    const int travel = std::max(route.travelMinutes, 0);
    const int visit = std::max(route.visitMinutes, 0);
    const int available = std::max(route.availableMinutes, 0);
    const int used = travel + visit;
    const int base = std::max(std::max(used, available), 1);
    const auto toCells = [base](int minutes) {
        return (minutes * kBudgetCells + base / 2) / base;
    };
    const int usedCells = std::min(toCells(used), kBudgetCells);
    int travelCells = std::min(toCells(travel), usedCells);
    if (travel > 0 && travelCells == 0 && usedCells > 0) travelCells = 1;
    const int limitCells = std::min(toCells(available), kBudgetCells);

    std::string travelBar;
    std::string visitBar;
    std::string spareBar;
    for (int i = 0; i < kBudgetCells; ++i) {
        if (i < travelCells) {
            travelBar += '~';
        } else if (i < usedCells) {
            visitBar += '#';
        } else {
            spareBar += '.';
        }
    }
    const std::string indent = "    ";
    const std::string gutter = "  Budget    [";
    std::cout << indent << gutter << paint(travelBar, Tone::DIM)
              << paint(visitBar, Tone::ACCENT) << spareBar << "]\n";
    if (used > available) {
        const int caret = std::max(limitCells, 1) - 1;
        std::cout << indent
                  << std::string(gutter.size() + static_cast<std::size_t>(caret),
                                 ' ')
                  << paint("^ available time", Tone::WARN) << '\n';
    }
    std::cout << indent << std::string(gutter.size(), ' ')
              << paint("~ travel", Tone::DIM) << "   "
              << paint("# visit", Tone::ACCENT) << "   "
              << paint(". spare time", Tone::DIM) << '\n';
}

bool parseInteger(const std::string& text, int& value) {
    if (text.empty() || text.size() > 6) return false;
    std::size_t start = 0;
    if (text[0] == '+' || text[0] == '-') start = 1;
    if (start == text.size()) return false;
    for (std::size_t i = start; i < text.size(); ++i) {
        if (text[i] < '0' || text[i] > '9') return false;
    }
    value = std::atoi(text.c_str());
    return true;
}

// Accepts 9:30, 09:30 and 0930 as 09:30.
bool parseClock(const std::string& text, int& hours, int& minutes) {
    std::string hourText;
    std::string minuteText;
    const std::size_t colon = text.find(':');
    if (colon != std::string::npos) {
        hourText = text.substr(0, colon);
        minuteText = text.substr(colon + 1);
    } else if (text.size() == 3 || text.size() == 4) {
        hourText = text.substr(0, text.size() - 2);
        minuteText = text.substr(text.size() - 2);
    } else {
        return false;
    }
    int h = 0;
    int m = 0;
    if (!parseInteger(hourText, h) || !parseInteger(minuteText, m)) return false;
    if (h < 0 || h > 23 || m < 0 || m > 59) return false;
    hours = h;
    minutes = m;
    return true;
}

// Maps a lowercase alias to its canonical mode name, or nullptr if unknown.
const char* canonicalTransportMode(const std::string& name) {
    struct Alias {
        const char* alias;
        const char* mode;
    };
    static const Alias kAliases[] = {
        {"walk", "Walk"},       {"walking", "Walk"},
        {"bike", "Bike"},       {"bicycle", "Bike"},     {"cycling", "Bike"},
        {"scooter", "Scooter"}, {"motorcycle", "Scooter"},
        {"car", "Car"},         {"driving", "Car"},
        {"bus", "Bus"},
        {"train", "Train"},     {"rail", "Train"},       {"tra", "Train"},
        {"metro", "Metro"},     {"mrt", "Metro"},        {"subway", "Metro"},
    };
    for (const Alias& entry : kAliases) {
        if (name == entry.alias) return entry.mode;
    }
    return nullptr;
}

std::string regionChoiceLabel(int index) {
    return taichung::regionLabel(taichung::kRegions[static_cast<std::size_t>(index)]);
}

}  // namespace

void TerminalUI::showBanner(std::size_t attractionCount) {
    constexpr std::size_t kRows = sizeof(logo::kTent) / sizeof(logo::kTent[0]);
    const std::size_t margin = kWidth > logo::kTentCols ? (kWidth - logo::kTentCols) / 2 : 0;

    std::cout << '\n';
    for (std::size_t row = 0; row < kRows; ++row) {
        std::cout << std::string(margin, ' ') << paintTentRow(row) << '\n';
    }
    std::cout << '\n';
    const std::string title = "TAICHUNG ADAPTIVE TRAVEL";
    std::cout << std::string((kWidth - title.size()) / 2, ' ')
              << paint(title, Tone::ACCENT) << "\n\n";

    const auto cell = [](const std::string& label, const std::string& value,
                         std::size_t width) {
        if (label.empty()) return std::string(width, ' ');
        const std::string plain = padRight(label, 8) + value;
        return paint(padRight(label, 8), Tone::ACCENT) + value +
               std::string(width > plain.size() ? width - plain.size() : 0, ' ');
    };
    const std::size_t columnWidth = 36;
    struct Pair {
        const char* leftLabel;
        const char* leftValue;
        const char* rightLabel;
        std::string rightValue;
    };
    const std::vector<Pair> rows = {
        {"Course", "Programming Design", "Task", "13 questions, 1 day route"},
        {"Level", "CS, Year 1", "Data", formatCount(attractionCount) + " attractions"},
        {"School", "NCHU, Dept. of CS", "Time",
         dateStamp() + " " + clockTime(nowMinutes())},
        {"Team", "Group 13", "", ""}};
    for (const Pair& pair : rows) {
        std::cout << "    " << cell(pair.leftLabel, pair.leftValue, columnWidth)
                  << cell(pair.rightLabel, pair.rightValue, columnWidth) << '\n';
    }
    std::cout << '\n';
    printField("  ", "START  ",
               "Answer a few quick questions and receive a custom route.");
    printField("  ", "LIMIT  ", "Up to " + std::to_string(kMaxQuestions) +
                                    " questions, followed by a route report.");
    std::cout << '\n';
}

void TerminalUI::showCatalogLoaded(std::size_t count) {
    std::cout << '\n';
    printField("  ", "[ok] Catalog   ",
               "Loaded " + std::to_string(count) + " attractions.", Tone::GOOD);
}

void TerminalUI::showCatalogMissing() {
    printCallout("ATTRACTION CATALOG",
                 "No attractions were loaded. Check data/attractions.json.");
}

void TerminalUI::showAiFallback() {
    printCallout("NOTICE",
                 "Cloudflare AI is unavailable or not configured. Built-in "
                 "questions will continue the questionnaire.");
}

void TerminalUI::showInputEnded() {
    printCallout("NOTICE", "Input ended. Exiting the planner.");
}

std::string TerminalUI::askRegion(const std::vector<Attraction>& attractions,
                                  bool replan) {
    (void)attractions;
    if (replan) {
        printReplanOpen("CHOOSE A REGION");
    } else {
        printStepOpen(1, "CHOOSE A REGION");
    }
    printField("  ", "", "Where would you like to explore?");
    std::cout << '\n';
    const int regionCount = static_cast<int>(taichung::kRegions.size());
    printField("   ", "[0]  ", "Let the planner choose");
    for (int i = 0; i < regionCount; ++i) {
        const std::string label = regionChoiceLabel(i);
        printField("   ", "[" + std::to_string(i + 1) + "]  ",
                   padRight(label, 16) + regionGlyph(label));
    }
    std::cout << '\n';
    printField("  ", "NOTE  ", "A chosen region is a firm boundary: every "
                                    "stop stays inside it.");
    printCardClose();

    while (true) {
        const std::string input = readLine("  >> Your choice (0-" +
                                           std::to_string(regionCount) +
                                           ", or name): ");
        if (!replan && isStatsKeyword(input)) throw StatsPanelRequested{};
        int number = 0;
        if (parseInteger(input, number)) {
            if (number == 0) return "";
            if (number >= 1 && number <= regionCount) {
                return regionChoiceLabel(number - 1);
            }
        } else {
            const std::string normalized = taichung::normalizeName(input);
            if (normalized == "let the planner choose" || normalized == "planner" ||
                normalized == "auto") {
                return "";
            }
            const taichung::Region region = taichung::regionFromName(input);
            if (region != taichung::Region::UNKNOWN) {
                return taichung::regionLabel(region);
            }
        }
        printNotice("Please enter a number from 0 to " +
                    std::to_string(regionCount) +
                    ", or type a region name.");
    }
}

StartSelection TerminalUI::askStartLocation() {
    printStepOpen(2, "WHERE DO YOU BEGIN?");
    printField("  ", "", "Are you already in Taichung?");
    std::cout << '\n';
    printField("   ", "[1]  ", "Yes, I am already in Taichung");
    printField("   ", "[2]  ", "No, I am traveling to Taichung");

    auto startAtPreset = [](int index) {
        const StartPreset& preset = kStartPresets[index];
        StartSelection selection;
        selection.location.latitude = preset.latitude;
        selection.location.longitude = preset.longitude;
        selection.name = preset.name;
        return selection;
    };
    auto showStartPresets = [] {
        printField("  ", "", "Choose a familiar starting point in Taichung:");
        std::cout << '\n';
        for (int i = 0; i < 3; ++i) {
            printField("   ", "[" + std::to_string(i + 1) + "]  ",
                       kStartPresets[i].name);
        }
    };
    auto readStartPreset = [&startAtPreset] {
        while (true) {
            const std::string input = readLine("  >> Your choice (1-3): ");
            std::cout << '\n';
            int number = 0;
            if (parseInteger(input, number) && number >= 1 && number <= 3) {
                return startAtPreset(number - 1);
            }
            printNotice("Please enter a number from 1 to 3.");
        }
    };

    while (true) {
        const std::string input = readLine("  >> Your status (1-2): ");
        std::cout << '\n';
        int number = 0;
        if (!parseInteger(input, number) || number < 1 || number > 2) {
            printNotice("Please enter 1 if you are here, or 2 if you are on your way.");
            continue;
        }
        StartSelection selection;
        if (number == 1) {
            showStartPresets();
            selection = readStartPreset();
        } else {
            printField("  ", "", "How will you arrive in Taichung?");
            std::cout << '\n';
            printField("   ", "[1]  ",
                       "TRA train (start at Taichung TRA Station)");
            printField("   ", "[2]  ",
                       "High-speed rail (start at HSR Taichung Station)");
            printField("   ", "[3]  ",
                       "Bus, car, or another way (choose a start point)");
            while (true) {
                const std::string arrival =
                    readLine("  >> Your choice (1-3): ");
                std::cout << '\n';
                int arrivalMode = 0;
                if (!parseInteger(arrival, arrivalMode) || arrivalMode < 1 ||
                    arrivalMode > 3) {
                    printNotice("Please enter a number from 1 to 3.");
                    continue;
                }
                if (arrivalMode == 1) {
                    selection = startAtPreset(0);
                } else if (arrivalMode == 2) {
                    selection = startAtPreset(2);
                } else {
                    printField("  ", "NOTE  ",
                               "Use the familiar place closest to your planned start.");
                    showStartPresets();
                    selection = readStartPreset();
                }
                break;
            }
        }

        printCardClose();
        return selection;
    }
}

std::string TerminalUI::askTransportation(bool replan) {
    if (replan) {
        printReplanOpen("HOW WILL YOU TRAVEL?");
    } else {
        printStepOpen(3, "HOW WILL YOU TRAVEL?");
    }
    printField("  ", "", "Choose your main way of getting around Taichung:");
    std::cout << '\n';
    // 1-4 left column, 5-7 right.
    const int rows = (kTransportCount + 1) / 2;
    for (int row = 0; row < rows; ++row) {
        std::string line = "   [" + std::to_string(row + 1) + "]  " +
                           padRight(kTransportModes[row], 14);
        const int right = row + rows;
        if (right < kTransportCount) {
            line += "[" + std::to_string(right + 1) + "]  " +
                    kTransportModes[right];
        }
        printField("   ", "", line);
    }
    printCardClose();

    while (true) {
        const std::string input = readLine("  >> Your choice (number or name): ");
        int number = 0;
        if (parseInteger(input, number)) {
            if (number >= 1 && number <= kTransportCount) {
                return kTransportModes[number - 1];
            }
        } else {
            const char* mode = canonicalTransportMode(lower(input));
            if (mode != nullptr) return mode;
        }
        printNotice("Please enter a number from 1 to " +
                    std::to_string(kTransportCount) + ", or a mode name.");
    }
}

int TerminalUI::askAvailableHours(bool replan) {
    if (replan) {
        printReplanOpen("TIME IN TAICHUNG");
    } else {
        printStepOpen(4, "TIME IN TAICHUNG");
    }
    printField("  ", "", "How much time do you have once your trip begins?");
    std::cout << '\n';
    printField("  ", "NOTE  ", "Whole hours only, from 1 to 24. City travel "
                                    "and visit time count; travel into Taichung "
                                    "is not estimated.");
    printCardClose();

    while (true) {
        const std::string input = readLine("  >> Available hours (1-24): ");
        int hours = 0;
        if (parseInteger(input, hours) && hours >= 1 && hours <= 24) {
            return hours;
        }
        printNotice("Please enter a whole number from 1 to 24.");
    }
}

int TerminalUI::askDepartureMinutes() {
    const int currentTaipeiMinutes = nowMinutes();
    std::cout << '\n';
    printField("  ", "START  ", "When does your day begin? Enter a 24-hour "
                                    "time, or press Enter to start now.");
    const std::string now = clockText(currentTaipeiMinutes);
    while (true) {
        const std::string input =
            readLine("  >> Start time (HH:MM, Enter for now ~ " + now + "): ");
        if (input.empty()) return nowMinutes();
        int hours = 0;
        int minutes = 0;
        if (parseClock(input, hours, minutes)) return hours * 60 + minutes;
        printNotice("Please enter a 24-hour time such as 09:00 or 14:30.");
    }
}

void TerminalUI::showQuestion(const Question& question, int questionNumber,
                              const std::string& sceneTitle) {
    const std::size_t shown = questionNumber < 1
                                  ? 1
                                  : static_cast<std::size_t>(questionNumber);
    const std::size_t current = shown > kMaxQuestions ? kMaxQuestions : shown;

    std::string track;
    for (std::size_t i = 1; i <= kMaxQuestions; ++i) {
        if (i < current) {
            track += '#';
        } else if (i == current) {
            track += '>';
        } else {
            track += '.';
        }
    }

    std::cout << '\n';
    printRibbon("QUESTION " + std::to_string(shown), "ADAPTIVE QUESTIONNAIRE", '=');
    printField("  ", "TRACK  ", "[" + track + "]  " +
                                    std::to_string(shown) + " / " +
                                    std::to_string(kMaxQuestions));
    if (!sceneTitle.empty()) printField("  ", "SCENE  ", sceneTitle, Tone::ACCENT);
    printWayfindingRule('~');
    std::cout << '\n';
    if (!question.scenario.empty()) {
        printField("  ", "~  ", question.scenario, Tone::DIM);
        std::cout << '\n';
    }
    printField("  ", "?  ", question.text);
    std::cout << '\n';
    const char labels[] = {'A', 'B', 'C', 'D'};
    for (std::size_t i = 0; i < question.options.size() && i < 4; ++i) {
        printField("   ", std::string("[") + labels[i] + "]  ",
                   question.options[i].text);
    }
    printCardClose();
}

int TerminalUI::readAnswer() {
    while (true) {
        const std::string input = lower(
            readLine("  >> Your answer (A-D/a-d or 1-4): "));
        if (input.size() == 1) {
            if (input[0] >= 'a' && input[0] <= 'd') {
                return input[0] - 'a';
            }
            if (input[0] >= '1' && input[0] <= '4') {
                return input[0] - '1';
            }
        }
        printNotice("Please answer with A-D, a-d, or 1-4.");
    }
}

void TerminalUI::clearScreen() {
    const char* terminal = std::getenv("TERM");
    if (terminal == nullptr || *terminal == '\0' ||
        std::string(terminal) == "dumb" ||
        std::string(terminal) == "unknown") {
        return;
    }

    std::cout << "\033[2J\033[H" << std::flush;
}

void TerminalUI::showProfileSummary(const Interest& interest) {
    std::cout << '\n';
    printRibbon("YOUR PROFILE", "HOW YOUR ANSWERS LANDED", '=');
    printPersona(interest);
}

void TerminalUI::showRoute(const Route& route,
                           const std::vector<Attraction>& attractions,
                           const Interest& interest,
                           const std::string& aiBrief) {
    std::cout << '\n';
    printCompassLine("        N", "ROUTE REPORT / TAICHUNG");
    printCompassLine("        |", "YOUR DAY TRIP, MAPPED IN ORDER");
    printCompassLine("    W---+---E", "REGION / " +
                                         (route.region.empty()
                                              ? std::string("Not specified")
                                              : route.region));
    printCompassLine("        |", "TRAVEL / " + route.transportation +
                                         "  /  START / " +
                                         clockText(route.departureMinutes));
    printCompassLine("        S", "STOPS / " +
                                        std::to_string(route.attractionIndices.size()) +
                                        "  /  AVAILABLE / " +
                                        formatMinutes(route.availableMinutes));
    printWayfindingRule('=');
    if (route.region.empty()) {
        printPanelStrip(true);
    } else {
        printRegionBanner(route.region);
    }

    std::cout << '\n';
    printRibbon("TRIP SNAPSHOT", regionGlyph(route.region), '-');
    printField("  ", leader("Region"),
               route.region.empty() ? "Not specified" : route.region);
    printField("  ", leader("Starting point"),
               route.startLocationName.empty() ? "Taichung" :
                                                 route.startLocationName);
    printField("  ", leader("Travel mode"), route.transportation);
    printField("  ", leader("Start time"), clockText(route.departureMinutes));
    printField("  ", leader("Available time"),
               formatMinutes(route.availableMinutes));
    printField("  ", leader("Distance"),
               formatKm(route.travelKm) + " km (estimated)");
    printField("  ", leader("Stops"),
               std::to_string(route.attractionIndices.size()));

    if (!aiBrief.empty()) {
        std::cout << '\n';
        printRibbon("TRIP BRIEF", "WRITTEN BY WORKERS AI", '.');
        printField("  ", "", aiBrief);
    } else {
        const std::string local = localBrief(route, attractions);
        if (!local.empty()) {
            std::cout << '\n';
            printRibbon("TRIP BRIEF", "LOCAL SUMMARY", '.');
            printField("  ", "", local);
        }
    }

    const bool hasClock = route.legMinutes.size() == route.attractionIndices.size() &&
                          route.legKm.size() == route.attractionIndices.size();
    std::cout << '\n';
    printRibbon("ROUTE", "WAYPOINTS IN ORDER", '=');
    if (hasClock && !route.startLocationName.empty()) {
        printField("    ", "Origin ", route.startLocationName + "  /  " +
                                     clockText(route.departureMinutes));
    }
    std::size_t validStops = 0;
    for (int index : route.attractionIndices) {
        if (index >= 0 && index < static_cast<int>(attractions.size())) {
            ++validStops;
        }
    }
    std::size_t stopNumber = 0;
    int clockCursor = route.departureMinutes;
    for (std::size_t position = 0; position < route.attractionIndices.size();
         ++position) {
        const int index = route.attractionIndices[position];
        if (index < 0 || index >= static_cast<int>(attractions.size())) continue;
        const Attraction& stop = attractions[static_cast<std::size_t>(index)];
        ++stopNumber;

        const int legMinutes = hasClock ? route.legMinutes[position] : 0;
        const double legKm = hasClock ? route.legKm[position] : 0.0;
        const int arriveMinutes = clockCursor + legMinutes;
        const int departMinutes = arriveMinutes + stop.visitDurationMin;
        clockCursor = departMinutes;

        std::cout << "    |";
        if (hasClock) std::cout << "  " << legSummary(legMinutes, legKm);
        std::cout << "\n    v\n";

        const std::string window =
            hasClock ? clockWindow(arriveMinutes, departMinutes)
                     : std::string("VISIT");
        printRibbon("WAYPOINT " + std::to_string(stopNumber) + " / " +
                        std::to_string(validStops),
                    window, '-');
        printField("    ", leader("Name"), stop.name);
        if (!stop.hook.empty()) {
            printField("    ", leader("Aside"), stop.hook, Tone::DIM);
        }
        printField("    ", leader("District"), stop.district);
        printField("    ", leader("Address"), stop.address);
        printField("    ", leader("Coordinates"),
                   formatCoordinate(stop.location.latitude) + ", " +
                       formatCoordinate(stop.location.longitude));
        printField("    ", leader("Visit time"),
                   formatMinutes(stop.visitDurationMin) + " (estimated)");
        printField("    ", leader("Hours/Notes"),
                   stop.openingHours.empty() ? "Not listed" : stop.openingHours);
    }

    std::cout << '\n';
    printRibbon("TIME SUMMARY", "ESTIMATED DURATION", '~');
    printField("  ", leader("Travel time"), formatMinutes(route.travelMinutes));
    printField("  ", leader("Visit time"), formatMinutes(route.visitMinutes));
    printField("  ", leader("Total time"), formatMinutes(route.totalMinutes));
    printField("  ", leader("Available time"),
               formatMinutes(route.availableMinutes));
    if (hasClock) {
        printField("  ", leader("End time"),
                   clockText(route.departureMinutes + route.totalMinutes));
    }
    if (route.overBudgetMinutes > route.toleranceMinutes) {
        printField("  ", leader("Over budget"),
                   formatMinutes(route.overBudgetMinutes));
    } else if (route.overBudgetMinutes > 0) {
        printField("  ", leader("Over budget"),
                   formatMinutes(route.overBudgetMinutes) +
                       " - within the +/-" +
                       formatMinutes(route.toleranceMinutes) +
                       " margin, so the route still fits.");
    } else {
        printField("  ", leader("Over budget"),
                   "None - the route fits your time.");
    }
    std::cout << '\n';
    printBudgetBar(route);
    std::cout << '\n';
    if (route.overBudgetMinutes > route.toleranceMinutes) {
        printCallout("OVER BUDGET",
                     "No route fit your available time, so this is the best "
                     "route in the selected region. It exceeds your time by " +
                         formatMinutes(route.overBudgetMinutes) + ".");
    }

    std::cout << '\n';
    printRibbon("WHY THIS ROUTE", "DECISION TRACE", '.');
    const std::string regionSource =
        route.region.empty()
            ? std::string("Not specified")
            : route.region + (route.trace.regionChosenByPlanner
                                  ? " (chosen by the planner)"
                                  : " (chosen by you)");
    printField("  ", leader("Region"), regionSource);
    if (!route.trace.anchorName.empty()) {
        printField("  ", leader("Top candidate"),
                   route.trace.anchorName + " / match " +
                       formatScore(route.trace.anchorScore) + " / " +
                       formatMinutes(route.trace.anchorOriginMinutes) +
                       " from start");
    }
    printField("  ", leader("Pool"),
               formatCount(route.trace.candidatesRanked) +
                   " stops in the region, best " +
                   formatCount(route.trace.candidatesSearched) + " ranked");
    printField("  ", leader("Search"),
               formatCount(route.trace.routesCompared) +
                   " route orders compared");
    if (!route.attractionIndices.empty()) {
        printField("  ", leader("Chosen"),
                   std::to_string(validStops) + " stops / " +
                       formatMinutes(route.totalMinutes) + " / score " +
                       formatScore(route.score));
    }
    if (!route.runnerUp.attractionIndices.empty()) {
        printField("  ", leader("Runner-up"),
                   std::to_string(route.runnerUp.attractionIndices.size()) +
                       " stops / " +
                       formatMinutes(route.runnerUp.totalMinutes) + " / score " +
                       formatScore(route.runnerUp.score));
    }
    printField("  ", leader("Ranking"),
               "route score is preference match minus travel and overtime "
               "penalties");

    std::cout << '\n';
    printRibbon("PLANNING NOTES", "GOOD TO KNOW", '.');
    printField("  ", "[i] ",
               "Times are estimates based on static distance and transit "
               "data. They do not include live traffic, live departures, "
               "complete bus routes, opening-day checks, or temporary "
               "closures.",
               Tone::DIM);
    printField("  ", "[i] ",
               "Route timing starts at the selected Taichung starting point. "
               "Travel into Taichung is not included.",
               Tone::DIM);
    std::cout << '\n';
    printField("  ", "[i] ",
               "Visit durations and notes are planning estimates. Check "
               "current venue information before you go.",
               Tone::DIM);

    std::cout << '\n';
    printTripPass(route, attractions, personaTitle(interest));

    std::cout << '\n';
    printWayfindingRule('=');
    printPanelStrip(false);
    printField("  ", "", "Enjoy your trip!");
    printWayfindingRule('=');
}

TerminalUI::ReplanChoice TerminalUI::askReplanAction(const Route& route) {
    const bool hasRunnerUp = !route.runnerUp.attractionIndices.empty();
    std::cout << '\n';
    printRibbon("NEXT", "ADJUST AND REPLAN", '-');
    printField("   ", "[1]  ", "Change available time");
    printField("   ", "[2]  ", "Change travel mode");
    printField("   ", "[3]  ", "Change region");
    if (hasRunnerUp) {
        printField("   ", "[4]  ",
                   "Take the runner-up route (" +
                       std::to_string(route.runnerUp.attractionIndices.size()) +
                       " stops)");
    }
    printField("   ", "[0]  ", "Finish");
    printCardClose();

    const std::string range = hasRunnerUp ? "0-4" : "0-3";
    while (true) {
        const std::string input = readLine("  >> Your choice (" + range + "): ");
        int number = 0;
        if (parseInteger(input, number)) {
            if (number == 0) return ReplanChoice::FINISH;
            if (number == 1) return ReplanChoice::CHANGE_TIME;
            if (number == 2) return ReplanChoice::CHANGE_TRANSPORT;
            if (number == 3) return ReplanChoice::CHANGE_REGION;
            if (number == 4 && hasRunnerUp) return ReplanChoice::TAKE_RUNNER_UP;
        }
        printNotice("Please enter a number from " + range + ".");
    }
}

void TerminalUI::showNoRoute() {
    printCallout("NO ROUTE FOUND",
                 "No route could be built from your answers. Please run the "
                 "planner again and try a different region, start, or travel "
                 "mode.");
}

namespace {

// Strip control chars without splitting UTF-8 sequences.
std::string cleanComment(const std::string& raw, std::size_t maxBytes) {
    std::string out;
    for (unsigned char character : raw) {
        if (character < 32 || character == 127) continue;
        out.push_back(static_cast<char>(character));
    }
    if (out.size() > maxBytes) {
        std::size_t cut = maxBytes;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) --cut;
        out.resize(cut);
    }
    return trim(out);
}

int askRating(const std::string& question) {
    printField("  ", "", question);
    while (true) {
        const std::string input = readLine("  >> 1 (low) to 5 (high), Enter to skip: ");
        if (input.empty()) return 0;
        int value = 0;
        if (parseInteger(input, value) && value >= 1 && value <= 5) return value;
        printNotice("Please enter a number from 1 to 5, or press Enter to skip.");
    }
}

}  // namespace

FeedbackAnswers TerminalUI::askFeedback() {
    std::cout << '\n';
    printRibbon("FEEDBACK", "FOR CLASS STATISTICS", '=');
    printField("  ", "NOTE  ",
               "Optional and anonymous. Answers are used only for course "
               "statistics. Press Enter to skip any question.",
               Tone::DIM);
    std::cout << '\n';
    FeedbackAnswers answers;
    answers.overall = askRating("How was the experience overall?");
    std::cout << '\n';
    answers.routeFit = askRating("Did the route fit your answers?");
    std::cout << '\n';
    answers.clarity = askRating("Were the questions clear and interesting?");
    std::cout << '\n';
    printField("  ", "", "Anything you would change? (one line)");
    answers.comment = cleanComment(readLine("  >> Comment, Enter to skip: "), 300);
    return answers;
}

void TerminalUI::showFeedbackThanks(long feedbackId) {
    std::cout << '\n';
    printRibbon("THANK YOU", "", '=');
    if (feedbackId > 0) {
        char id[16];
        std::snprintf(id, sizeof(id), "FB-%04ld", feedbackId);
        printField("  ", "ID     ", id, Tone::ACCENT);
        printField("  ", "NOTE   ", "Please write this ID on the signature sheet.");
    } else {
        printField("  ", "NOTE   ", "Your answers could not be saved this time.");
    }
    std::cout << '\n';
}
