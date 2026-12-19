#pragma once

#include "profile/UserProfile.hpp"
#include "question/Question.hpp"

class PreferenceEngine {
public:
    void applyAnswer(UserProfile& profile, const Question& question,
                     int selectedIndex);

private:
    static constexpr double kLearningRate = 0.2;
    static constexpr double kChoiceSharpness = 0.5;

    Interest computeEvidence(const UserProfile& profile, const Question& question,
                             int selectedIndex) const;
    void applyEvidence(UserProfile& profile, const Interest& evidence) const;
    static double clampScore(double value);
};
