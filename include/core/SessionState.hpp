#pragma once

enum class SessionPhase {
    INIT,
    LANGUAGE_SELECT,
    QUESTIONING,
    PLANNING,
    RESULT,
    DONE
};

struct SessionState {
    SessionPhase phase = SessionPhase::INIT;
    int questionCount = 0;
};
