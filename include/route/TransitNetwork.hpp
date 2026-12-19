#pragma once

#include <string>
#include <vector>

#include "common/Location.hpp"

struct TransitStation {
    std::string id;
    std::string name;
    std::string mode;
    Location location;
};

struct MetroConnection {
    std::string from;
    std::string to;
    int travelSeconds = 0;
    int stopSeconds = 0;
};

class TransitNetwork {
public:
    TransitNetwork();

    int estimateTravelMinutes(const std::string& transportation,
                              const Location& from,
                              const Location& to) const;

    static double distanceKm(const Location& from, const Location& to);
    static double routeDistanceKm(const Location& from, const Location& to);

private:
    std::vector<TransitStation> trainStations_;
    std::vector<TransitStation> metroStations_;
    std::vector<MetroConnection> metroConnections_;

    void loadStations();
    void loadMetroConnections();

    static int walkingMinutes(double distanceKm);
    static std::string normalizeMode(const std::string& transportation);

    int estimateTrainMinutes(const Location& from, const Location& to) const;
    int estimateMetroMinutes(const Location& from, const Location& to) const;
    int metroRideMinutes(const std::string& fromStation,
                         const std::string& toStation) const;
    int nearestStation(const std::vector<TransitStation>& stations,
                       const Location& location) const;
};
