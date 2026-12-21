#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

class Backoff {
public:
    int nextMs(int jitterPercent)
    {
        static constexpr std::array bases{250, 500, 1000, 2000, 4000, 8000, 16000, 30000};
        const int base = bases[m_index];
        if (m_index + 1 < bases.size())
            ++m_index;
        return std::min(bases.back(), base * (100 + std::clamp(jitterPercent, -20, 20)) / 100);
    }

    void reset() { m_index = 0; }

    static constexpr int stableMs = 30000;
    static bool stable(std::int64_t uptimeMs, bool receivedPong)
    {
        return receivedPong && uptimeMs >= stableMs;
    }

private:
    std::size_t m_index = 0;
};
