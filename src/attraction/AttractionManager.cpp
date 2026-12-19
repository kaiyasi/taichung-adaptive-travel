#include "attraction/AttractionManager.hpp"

#include <fstream>

#include <nlohmann/json.hpp>

std::vector<Attraction> AttractionManager::loadFromFile(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) return {};

    nlohmann::json data;
    try {
        file >> data;
    } catch (const nlohmann::json::exception&) {
        return {};
    }

    if (!data.is_object() || !data.contains("attractions") ||
        !data["attractions"].is_array()) {
        return {};
    }

    std::vector<Attraction> attractions;
    for (const auto& item : data["attractions"]) {
        try {
            Attraction attraction;
            attraction.name = item.at("name").get<std::string>();
            attraction.address = item.at("address").get<std::string>();
            attraction.district = item.value("district", std::string{});
            attraction.location.latitude =
                item.at("location").at("latitude").get<double>();
            attraction.location.longitude =
                item.at("location").at("longitude").get<double>();
            attraction.interests.nature =
                item.at("interests").at("nature").get<double>();
            attraction.interests.culture =
                item.at("interests").at("culture").get<double>();
            attraction.interests.food =
                item.at("interests").at("food").get<double>();
            attraction.interests.urban =
                item.at("interests").at("urban").get<double>();
            attraction.interests.art =
                item.at("interests").at("art").get<double>();
            attraction.activity = item.at("activity").get<double>();
            attraction.visitDurationMin = item.at("visitDurationMin").get<int>();
            attraction.openingHours = item.at("openingHours").get<std::string>();
            attraction.hook = item.value("hook", std::string{});
            attractions.push_back(attraction);
        } catch (const nlohmann::json::exception&) {
            continue;
        }
    }
    return attractions;
}
