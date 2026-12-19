#include "../src/ReviewSchedule.h"
#include <cassert>
#include <iostream>

int main() {
    const int expectedWrong[] = {0, 0, 0, 1, 3};
    const int expectedCorrect[] = {1, 2, 3, 4, 4};
    const long long expectedDays[] = {1, 3, 7, 14, 14};
    for (int previous = 0; previous <= 4; ++previous) {
        assert(nextMastery(previous, ReviewResult::Wrong) == expectedWrong[previous]);
        assert(nextMastery(previous, ReviewResult::Partial) == previous);
        const int next = nextMastery(previous, ReviewResult::Correct);
        assert(next == expectedCorrect[previous]);
        assert(reviewDelaySeconds(next, ReviewResult::Correct) == expectedDays[previous] * 86400);
        assert(reviewDelaySeconds(previous, ReviewResult::Partial) == 86400);
        assert(reviewDelaySeconds(expectedWrong[previous], ReviewResult::Wrong) == 600);
    }
    assert(nextMastery(-4, ReviewResult::Wrong) == 0);
    assert(nextMastery(99, ReviewResult::Correct) == 4);
    std::cout << "All 15 review transitions, limits and intervals passed.\n";
}
