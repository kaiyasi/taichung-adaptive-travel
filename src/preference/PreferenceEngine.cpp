#include "profile/PreferenceEngine.hpp"

#include <cmath>

double PreferenceEngine::clampScore(double value) {
    if (value < 0.0) return 0.0;
    if (value > 1.0) return 1.0;
    return value;
}

Interest PreferenceEngine::computeEvidence(const UserProfile& profile, const Question& question,
                                           int selectedIndex) const {
    const Interest& w = profile.interest;
    double utility[4];
    double maxUtility = -1e9;
    for (int i = 0; i < 4; ++i) {
        const Interest& a = question.options[i].attributes;
        utility[i] = kChoiceSharpness * ((w.nature - 0.5) * a.nature +
                                         (w.culture - 0.5) * a.culture +
                                         (w.food - 0.5) * a.food +
                                         (w.urban - 0.5) * a.urban +
                                         (w.art - 0.5) * a.art);
        if (utility[i] > maxUtility) maxUtility = utility[i];
    }
    double prob[4];
    double total = 0.0;
    for (int i = 0; i < 4; ++i) {
        prob[i] = std::exp(utility[i] - maxUtility);
        total += prob[i];
    }
    Interest expected;
    expected.nature = expected.culture = expected.food = expected.urban = expected.art = 0.0;
    for (int i = 0; i < 4; ++i) {
        const double p = prob[i] / total;
        const Interest& a = question.options[i].attributes;
        expected.nature += p * a.nature;
        expected.culture += p * a.culture;
        expected.food += p * a.food;
        expected.urban += p * a.urban;
        expected.art += p * a.art;
    }
    const Interest& s = question.options[selectedIndex].attributes;
    Interest evidence;
    evidence.nature = s.nature - expected.nature;
    evidence.culture = s.culture - expected.culture;
    evidence.food = s.food - expected.food;
    evidence.urban = s.urban - expected.urban;
    evidence.art = s.art - expected.art;
    return evidence;
}

void PreferenceEngine::applyEvidence(UserProfile& profile, const Interest& evidence) const {
    double* score[5] = {&profile.interest.nature, &profile.interest.culture,
                        &profile.interest.food, &profile.interest.urban,
                        &profile.interest.art};
    const double e[5] = {evidence.nature, evidence.culture, evidence.food,
                         evidence.urban, evidence.art};
    double total = 0.0;
    double meanEvidence = 0.0;
    for (int k = 0; k < 5; ++k) {
        total += *score[k];
        meanEvidence += e[k] / 5.0;
    }
    for (int k = 0; k < 5; ++k) {
        *score[k] += (e[k] - meanEvidence) * kLearningRate;
    }
    // Redistribute what clamping removed so the total stays constant.
    for (int round = 0; round < 8; ++round) {
        double sum = 0.0;
        for (int k = 0; k < 5; ++k) {
            *score[k] = clampScore(*score[k]);
            sum += *score[k];
        }
        const double residual = total - sum;
        if (std::fabs(residual) < 1e-12) break;
        int open = 0;
        for (int k = 0; k < 5; ++k) {
            if (residual > 0 ? *score[k] < 1.0 : *score[k] > 0.0) ++open;
        }
        if (open == 0) break;
        for (int k = 0; k < 5; ++k) {
            if (residual > 0 ? *score[k] < 1.0 : *score[k] > 0.0) *score[k] += residual / open;
        }
    }
}

void PreferenceEngine::applyAnswer(UserProfile& profile, const Question& question,
                                   int selectedIndex) {
    Interest evidence = computeEvidence(profile, question, selectedIndex);
    applyEvidence(profile, evidence);
}
