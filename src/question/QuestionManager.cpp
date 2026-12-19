#include "question/QuestionManager.hpp"

// 5 broad questions first, then narrow down the two closest interests.

#include <algorithm>

QuestionManager::QuestionManager() : currentIndex_(0), rng_(std::random_device{}()) {}

InterestDimension QuestionManager::dimensionAt(int index) {
    return static_cast<InterestDimension>(index);
}

void QuestionManager::setInterestValue(Interest& interest, InterestDimension dim, double value) {
    switch (dim) {
        case InterestDimension::NATURE: interest.nature = value; break;
        case InterestDimension::CULTURE: interest.culture = value; break;
        case InterestDimension::FOOD: interest.food = value; break;
        case InterestDimension::URBAN: interest.urban = value; break;
        case InterestDimension::ART: interest.art = value; break;
    }
}

double QuestionManager::interestValue(const Interest& interest, InterestDimension dim) {
    switch (dim) {
        case InterestDimension::NATURE: return interest.nature;
        case InterestDimension::CULTURE: return interest.culture;
        case InterestDimension::FOOD: return interest.food;
        case InterestDimension::URBAN: return interest.urban;
        case InterestDimension::ART: return interest.art;
    }
    return 0.0;
}

double QuestionManager::sampleInRange(double low, double high) {
    std::uniform_real_distribution<double> dist(low, high);
    return dist(rng_);
}

QuestionOption QuestionManager::makeLeanOption(InterestDimension lean) {
    QuestionOption option;
    option.attributes.nature = sampleInRange(0.1, 0.3);
    option.attributes.culture = sampleInRange(0.1, 0.3);
    option.attributes.food = sampleInRange(0.1, 0.3);
    option.attributes.urban = sampleInRange(0.1, 0.3);
    option.attributes.art = sampleInRange(0.1, 0.3);
    setInterestValue(option.attributes, lean, sampleInRange(0.7, 0.9));
    return option;
}

QuestionOption QuestionManager::makeMixOption(InterestDimension x, InterestDimension y,
                                              double xValue, double yValue) {
    QuestionOption option;
    option.attributes.nature = 0.4;
    option.attributes.culture = 0.4;
    option.attributes.food = 0.4;
    option.attributes.urban = 0.4;
    option.attributes.art = 0.4;
    setInterestValue(option.attributes, x, xValue);
    setInterestValue(option.attributes, y, yValue);
    return option;
}

double QuestionManager::dimensionSpread(const Question& question, InterestDimension dim) {
    double minValue = 1.0;
    double maxValue = 0.0;
    for (const auto& option : question.options) {
        double value = interestValue(option.attributes, dim);
        if (value < minValue) minValue = value;
        if (value > maxValue) maxValue = value;
    }
    return maxValue - minValue;
}

bool QuestionManager::passesConstraintCheck(const Question& question,
                                            InterestDimension x, InterestDimension y) const {
    double primarySpread = std::min(dimensionSpread(question, x), dimensionSpread(question, y));
    double secondarySpread = 0.0;
    for (int i = 0; i < 5; ++i) {
        InterestDimension dim = dimensionAt(i);
        if (dim == x || dim == y) continue;
        secondarySpread = std::max(secondarySpread, dimensionSpread(question, dim));
    }
    return primarySpread > secondarySpread;
}

Question QuestionManager::buildBroadQuestion(int index) {
    Question question;
    int slot = 0;
    for (int i = 0; i < 5; ++i) {
        if (i == index) continue;  
        question.options[slot++] = makeLeanOption(dimensionAt(i));
    }
    return question;
}

std::pair<InterestDimension, InterestDimension> QuestionManager::mostUncertainPair(
    const UserProfile& profile) {
    std::pair<InterestDimension, InterestDimension> best{InterestDimension::NATURE,
                                                         InterestDimension::CULTURE};
    double smallestDiff = 2.0;  
    for (int i = 0; i < 5; ++i) {
        for (int j = i + 1; j < 5; ++j) {
            double diff = interestValue(profile.interest, dimensionAt(i)) -
                          interestValue(profile.interest, dimensionAt(j));
            if (diff < 0) diff = -diff;  
            if (diff < smallestDiff) {
                smallestDiff = diff;
                best = {dimensionAt(i), dimensionAt(j)};
            }
        }
    }
    return best;
}

double QuestionManager::smallestPairGap(const UserProfile& profile) {
    auto pair = mostUncertainPair(profile);
    double diff = interestValue(profile.interest, pair.first) -
                  interestValue(profile.interest, pair.second);
    if (diff < 0) diff = -diff;
    return diff;
}

Question QuestionManager::buildRefineQuestion(const UserProfile& profile) {
    auto pair = mostUncertainPair(profile);
    InterestDimension x = pair.first;
    InterestDimension y = pair.second;
    Question question;
    question.options[0] = makeMixOption(x, y, sampleInRange(0.7, 0.9), sampleInRange(0.1, 0.3));
    question.options[1] = makeMixOption(x, y, sampleInRange(0.1, 0.3), sampleInRange(0.7, 0.9));
    question.options[2] = makeMixOption(x, y, sampleInRange(0.4, 0.6), sampleInRange(0.4, 0.6));
    question.options[3] = makeMixOption(x, y, sampleInRange(0.7, 0.9), sampleInRange(0.7, 0.9));
    if (!passesConstraintCheck(question, x, y)) {
        
        question.options[0] = makeMixOption(x, y, 0.8, 0.2);
        question.options[1] = makeMixOption(x, y, 0.2, 0.8);
        question.options[2] = makeMixOption(x, y, 0.5, 0.5);
        question.options[3] = makeMixOption(x, y, 0.8, 0.8);
    }
    return question;
}

Question QuestionManager::getNextQuestion(const UserProfile& profile) {
    Question question;
    if (currentIndex_ < kBroadCount) {
        question = buildBroadQuestion(currentIndex_);
    } else {
        question = buildRefineQuestion(profile);
    }
    ++currentIndex_;
    return question;
}

bool QuestionManager::hasNextQuestion(const UserProfile& profile) const {
    if (currentIndex_ < kBroadCount) {
        return true;  
    }
    
    
    if (smallestPairGap(profile) + 1e-9 >= kDecisiveThreshold) {
        return false;  
    }
    if (currentIndex_ < kMaxQuestions + kExtraQuestions) {
        return true;  
    }
    return false;  
}