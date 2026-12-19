#pragma once
#include "attraction/Attraction.hpp"
#include <string>
#include <vector>

class AttractionManager{
    public:
    std::vector<Attraction> loadFromFile(const std::string& path);
};