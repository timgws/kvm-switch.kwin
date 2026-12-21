#include "edge.h"
#include <cstdlib>
#include <iostream>

#define CHECK(expr) do { if (!(expr)) { std::cerr << "Failed at line " << __LINE__ << ": " #expr "\n"; return EXIT_FAILURE; } } while (false)

static int oneEntryAcrossRecovery()
{
    EdgeLatch latch;
    CHECK(latch.update(0, 50, 200, 100) == Edge::Left);
    CHECK(latch.update(0, 51, 200, 100) == Edge::None);

    // The tray drops the next entry while paused. KWin keeps the same latch.
    CHECK(latch.update(50, 50, 200, 100) == Edge::None);
    CHECK(latch.update(0, 50, 200, 100) == Edge::Left);
    CHECK(latch.update(0, 51, 200, 100) == Edge::None); // reconnecting
    CHECK(latch.update(0, 52, 200, 100) == Edge::None); // resumed
    CHECK(latch.update(1, 52, 200, 100) == Edge::None);
    CHECK(latch.update(0, 52, 200, 100) == Edge::Left);
    CHECK(latch.update(0, 53, 200, 100) == Edge::None);
    return EXIT_SUCCESS;
}

int main()
{
    CHECK(oneEntryAcrossRecovery() == EXIT_SUCCESS);
    EdgeLatch latch;
    auto move = [&](double x, double y) { return latch.update(x, y, 3840, 1080); };

    CHECK(move(120, 100) == Edge::None);
    CHECK(move(0, 100) == Edge::Left);
    for (int y = 100; y < 900; ++y)
        CHECK(move(0, y) == Edge::None);
    CHECK(move(0, 0) == Edge::None);
    CHECK(move(200, 0) == Edge::None);
    CHECK(move(200, 1) == Edge::None);
    CHECK(move(200, 0) == Edge::Top);
    CHECK(move(1919, 320) == Edge::None);
    CHECK(move(1920, 320) == Edge::None);
    CHECK(move(3838, 320) == Edge::None);
    CHECK(move(3839.5, 320) == Edge::Right);
    CHECK(move(3839, 450) == Edge::None);
    CHECK(move(3838, 450) == Edge::None);
    CHECK(move(3839, 450) == Edge::Right);
    CHECK(move(200, 1078) == Edge::None);
    CHECK(move(200, 1079) == Edge::Bottom);
    CHECK(move(400, 400) == Edge::None);
    CHECK(move(0, 0) == Edge::Left);
    CHECK(move(0, 0) == Edge::None);
    CHECK(move(200, 200) == Edge::None);
    CHECK(latch.update(0, 0, 0, 0) == Edge::None);
    CHECK(move(-1, 300) == Edge::None);
}
