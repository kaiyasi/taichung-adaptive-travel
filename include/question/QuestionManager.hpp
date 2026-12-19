#pragma once

#include <random>
#include <utility>

#include "profile/UserProfile.hpp"
#include "question/Question.hpp"

class QuestionManager {
public:
    QuestionManager();

    Question getNextQuestion(const UserProfile& profile);
    bool hasNextQuestion(const UserProfile& profile) const;

private:
    int currentIndex_;
    std::mt19937 rng_;
    static const int kBroadCount = 5;
    static const int kMaxQuestions = 10;
    static const int kExtraQuestions = 3;
    static constexpr double kDecisiveThreshold = 0.2;

    Question buildBroadQuestion(int index);
    Question buildRefineQuestion(const UserProfile& profile);
    static std::pair<InterestDimension, InterestDimension> mostUncertainPair(
        const UserProfile& profile);
    static double smallestPairGap(const UserProfile& profile);
    QuestionOption makeLeanOption(InterestDimension lean);
    static QuestionOption makeMixOption(InterestDimension x, InterestDimension y,
                                        double xValue, double yValue);
    static void setInterestValue(Interest& interest, InterestDimension dim,
                                 double value);
    static double interestValue(const Interest& interest, InterestDimension dim);
    static InterestDimension dimensionAt(int index);
    double sampleInRange(double low, double high);
    bool passesConstraintCheck(const Question& question, InterestDimension x,
                               InterestDimension y) const;
    static double dimensionSpread(const Question& question,
                                  InterestDimension dim);
};
