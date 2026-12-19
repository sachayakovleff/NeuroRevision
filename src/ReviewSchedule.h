#pragma once
#include <algorithm>
#include <cstdint>

// Kept independent of Qt so the scoring and schedule can be unit tested.
enum class ReviewResult { Wrong, Partial, Correct };

inline int nextMastery(int previous, ReviewResult result) {
    previous = std::clamp(previous, 0, 4);
    switch (result) {
    case ReviewResult::Correct: return std::min(previous + 1, 4);
    case ReviewResult::Partial: return previous;
    case ReviewResult::Wrong: return std::max(0, previous - (previous == 4 ? 1 : 2));
    }
    return previous;
}

inline std::int64_t reviewDelaySeconds(int resultingMastery, ReviewResult result) {
    constexpr std::int64_t day = 24 * 60 * 60;
    if (result == ReviewResult::Wrong) return 10 * 60;
    if (result == ReviewResult::Partial) return day;
    constexpr int days[] = {1, 1, 3, 7, 14};
    return days[std::clamp(resultingMastery, 0, 4)] * day;
}
