#pragma once

#include <array>
#include <string>

#include "profile/UserProfile.hpp"

enum class InterestDimension {
    NATURE,
    CULTURE,
    FOOD,
    URBAN,
    ART
};

struct QuestionOption {
    Interest attributes;
    std::string scenario;
    std::string text;
};

struct Question {
    std::array<QuestionOption, 4> options;
    std::string scenario;
    std::string text;
};
