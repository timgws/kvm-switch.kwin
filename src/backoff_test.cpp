#include "backoff.h"
#include <array>
#include <cstdlib>
#include <iostream>

#define CHECK(expr) do { if (!(expr)) { std::cerr << "Failed at line " << __LINE__ << ": " #expr "\n"; std::exit(EXIT_FAILURE); } } while (false)

void backoffSequence()
{
    Backoff policy;
    const std::array expectedDelays{250, 500, 1000, 2000, 4000, 8000, 16000, 30000};
    std::array<int, 8> nextEightAtZeroJitter{};
    for (int &delay : nextEightAtZeroJitter)
        delay = policy.nextMs(0);
    CHECK(nextEightAtZeroJitter == expectedDelays);
    const int firstAtMinus20 = Backoff{}.nextMs(-20);
    const int firstAtPlus20 = Backoff{}.nextMs(20);
    CHECK(firstAtMinus20 == 200 && firstAtPlus20 == 300);
}

void capAndReset()
{
    Backoff policy;
    for (int i = 1; i < 1000; ++i)
        CHECK(policy.nextMs(20) <= 30000);
    const int thousandthAtPlus20 = policy.nextMs(20);
    CHECK(thousandthAtPlus20 == 30000);
    CHECK(policy.nextMs(-20) == 24000);
    policy.reset();
    CHECK(policy.nextMs(0) == 250);
}

int main()
{
    backoffSequence();
    capAndReset();
    CHECK(!Backoff::stable(29999, true));
    CHECK(!Backoff::stable(30000, false));
    CHECK(Backoff::stable(30000, true));
    CHECK(Backoff::stable(31000, true));
}
