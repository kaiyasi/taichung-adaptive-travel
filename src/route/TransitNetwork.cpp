#include "route/TransitNetwork.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <exception>
#include <fstream>
#include <functional>
#include <limits>
#include <queue>
#include <unordered_map>

#include <nlohmann/json.hpp>

namespace {

constexpr double kEarthRadiusKm = 6371.0;
constexpr double kPi = 3.141592653589793;
constexpr double kWalkingSpeedKmh = 4.5;
constexpr double kWalkingRouteFactor = 1.25;
constexpr double kTrainRouteFactor = 1.35;
constexpr int kRailWaitBufferMinutes = 8;
constexpr int kBusWaitBufferMinutes = 10;

double toRadians(double degrees) {
    return degrees * kPi / 180.0;
}

int roundedUp(double minutes) {
    return static_cast<int>(std::ceil(minutes));
}

}  // namespace

TransitNetwork::TransitNetwork() {
    loadStations();
    loadMetroConnections();
}

void TransitNetwork::loadStations() {
    std::ifstream file("data/transit_stations.json");
    if (!file.is_open()) return;

    try {
        const nlohmann::json data = nlohmann::json::parse(file);
        for (const auto& item : data.at("stations")) {
            TransitStation station;
            station.id = item.at("id").get<std::string>();
            station.name = item.at("name").get<std::string>();
            station.mode = item.at("mode").get<std::string>();
            station.location.latitude = item.at("latitude").get<double>();
            station.location.longitude = item.at("longitude").get<double>();

            if (station.mode == "train") {
                trainStations_.push_back(station);
            } else if (station.mode == "metro") {
                metroStations_.push_back(station);
            }
        }
    } catch (const std::exception&) {
        trainStations_.clear();
        metroStations_.clear();
    }
}

void TransitNetwork::loadMetroConnections() {
    std::ifstream file("data/metro_connections.json");
    if (!file.is_open()) return;

    try {
        const nlohmann::json data = nlohmann::json::parse(file);
        for (const auto& item : data.at("connections")) {
            MetroConnection connection;
            connection.from = item.at("from").get<std::string>();
            connection.to = item.at("to").get<std::string>();
            connection.travelSeconds = item.at("travelSeconds").get<int>();
            connection.stopSeconds = item.at("stopSeconds").get<int>();
            metroConnections_.push_back(connection);
        }
    } catch (const std::exception&) {
        metroConnections_.clear();
    }
}

double TransitNetwork::distanceKm(const Location& from, const Location& to) {
    const double latitudeDifference = toRadians(to.latitude - from.latitude);
    const double longitudeDifference = toRadians(to.longitude - from.longitude);
    const double fromLatitude = toRadians(from.latitude);
    const double toLatitude = toRadians(to.latitude);
    const double arc = std::sin(latitudeDifference / 2.0) *
                           std::sin(latitudeDifference / 2.0) +
                       std::cos(fromLatitude) * std::cos(toLatitude) *
                           std::sin(longitudeDifference / 2.0) *
                           std::sin(longitudeDifference / 2.0);
    return kEarthRadiusKm * 2.0 *
           std::atan2(std::sqrt(arc), std::sqrt(1.0 - arc));
}

int TransitNetwork::walkingMinutes(double distance) {
    const double routeDistance = distance * kWalkingRouteFactor;
    return roundedUp(routeDistance / kWalkingSpeedKmh * 60.0);
}

double TransitNetwork::routeDistanceKm(const Location& from,
                                       const Location& to) {
    return distanceKm(from, to) * kWalkingRouteFactor;
}

std::string TransitNetwork::normalizeMode(const std::string& transportation) {
    std::string mode;
    mode.reserve(transportation.size());
    for (unsigned char character : transportation) {
        mode.push_back(static_cast<char>(std::tolower(character)));
    }

    if (mode.find("metro") != std::string::npos ||
        mode.find("mrt") != std::string::npos ||
        mode.find("subway") != std::string::npos) {
        return "metro";
    }
    if (mode.find("train") != std::string::npos ||
        mode.find("rail") != std::string::npos) {
        return "train";
    }
    if (mode.find("walk") != std::string::npos) return "walk";
    if (mode.find("bike") != std::string::npos ||
        mode.find("bicycle") != std::string::npos) {
        return "bike";
    }
    if (mode.find("scooter") != std::string::npos) return "scooter";
    if (mode.find("car") != std::string::npos) return "car";
    if (mode.find("bus") != std::string::npos) return "bus";
    return "other";
}

int TransitNetwork::estimateTravelMinutes(const std::string& transportation,
                                          const Location& from,
                                          const Location& to) const {
    const std::string mode = normalizeMode(transportation);
    if (mode == "train") return estimateTrainMinutes(from, to);
    if (mode == "metro") return estimateMetroMinutes(from, to);

    const double routeDistance = routeDistanceKm(from, to);
    double speedKmh = 20.0;
    if (mode == "walk") speedKmh = 4.5;
    if (mode == "bike") speedKmh = 15.0;
    if (mode == "scooter") speedKmh = 25.0;
    if (mode == "car") speedKmh = 30.0;
    if (mode == "bus") speedKmh = 18.0;

    int minutes = roundedUp(routeDistance / speedKmh * 60.0);
    if (mode == "bus") minutes += kBusWaitBufferMinutes;
    return minutes;
}

int TransitNetwork::estimateTrainMinutes(const Location& from,
                                         const Location& to) const {
    if (trainStations_.empty()) {
        const double fallbackDistance = distanceKm(from, to) * 1.6;
        return roundedUp(fallbackDistance / 40.0 * 60.0) + 20;
    }

    const int fromIndex = nearestStation(trainStations_, from);
    const int toIndex = nearestStation(trainStations_, to);
    const TransitStation& fromStation = trainStations_[fromIndex];
    const TransitStation& toStation = trainStations_[toIndex];

    const int accessMinutes = walkingMinutes(distanceKm(from, fromStation.location));
    const int egressMinutes = walkingMinutes(distanceKm(toStation.location, to));
    const double railDistance = distanceKm(fromStation.location, toStation.location) *
                                kTrainRouteFactor;
    const int rideMinutes = roundedUp(railDistance / 45.0 * 60.0);
    const int waitMinutes = railDistance > 0.0 ? kRailWaitBufferMinutes : 0;
    return accessMinutes + rideMinutes + egressMinutes + waitMinutes;
}

int TransitNetwork::estimateMetroMinutes(const Location& from,
                                         const Location& to) const {
    if (metroStations_.empty()) {
        const double fallbackDistance = distanceKm(from, to) * 1.6;
        return roundedUp(fallbackDistance / 35.0 * 60.0) + 20;
    }

    const int fromIndex = nearestStation(metroStations_, from);
    const int toIndex = nearestStation(metroStations_, to);
    const TransitStation& fromStation = metroStations_[fromIndex];
    const TransitStation& toStation = metroStations_[toIndex];

    const int accessMinutes = walkingMinutes(distanceKm(from, fromStation.location));
    const int egressMinutes = walkingMinutes(distanceKm(toStation.location, to));
    const int rideMinutes = metroRideMinutes(fromStation.id, toStation.id);
    const int waitMinutes = rideMinutes > 0 ? kRailWaitBufferMinutes : 0;
    return accessMinutes + rideMinutes + egressMinutes + waitMinutes;
}

int TransitNetwork::metroRideMinutes(const std::string& fromStation,
                                     const std::string& toStation) const {
    if (fromStation == toStation) return 0;

    std::unordered_map<std::string, int> stationIndices;
    for (int i = 0; i < static_cast<int>(metroStations_.size()); ++i) {
        stationIndices.emplace(metroStations_[i].id, i);
    }

    const auto from = stationIndices.find(fromStation);
    const auto to = stationIndices.find(toStation);
    if (from == stationIndices.end() || to == stationIndices.end()) return -1;

    std::vector<std::vector<std::pair<int, int>>> graph(metroStations_.size());
    for (const auto& connection : metroConnections_) {
        const auto start = stationIndices.find(connection.from);
        const auto end = stationIndices.find(connection.to);
        if (start == stationIndices.end() || end == stationIndices.end()) continue;

        const int seconds = connection.travelSeconds + connection.stopSeconds;
        const int minutes = std::max(1, roundedUp(seconds / 60.0));
        graph[start->second].push_back({end->second, minutes});
    }

    const int infinity = std::numeric_limits<int>::max();
    std::vector<int> bestMinutes(metroStations_.size(), infinity);
    using QueueEntry = std::pair<int, int>;
    std::priority_queue<QueueEntry, std::vector<QueueEntry>,
                        std::greater<QueueEntry>> pending;
    bestMinutes[from->second] = 0;
    pending.push({0, from->second});

    while (!pending.empty()) {
        const auto [minutes, station] = pending.top();
        pending.pop();
        if (minutes != bestMinutes[station]) continue;
        if (station == to->second) return minutes;

        for (const auto& edge : graph[station]) {
            const int candidateMinutes = minutes + edge.second;
            if (candidateMinutes >= bestMinutes[edge.first]) continue;
            bestMinutes[edge.first] = candidateMinutes;
            pending.push({candidateMinutes, edge.first});
        }
    }

    const double fallbackDistance =
        distanceKm(metroStations_[from->second].location,
                   metroStations_[to->second].location) * kTrainRouteFactor;
    return roundedUp(fallbackDistance / 35.0 * 60.0);
}

int TransitNetwork::nearestStation(const std::vector<TransitStation>& stations,
                                   const Location& location) const {
    int nearest = 0;
    double shortestDistance = std::numeric_limits<double>::max();
    for (int i = 0; i < static_cast<int>(stations.size()); ++i) {
        const double distance = distanceKm(location, stations[i].location);
        if (distance < shortestDistance) {
            shortestDistance = distance;
            nearest = i;
        }
    }
    return nearest;
}
