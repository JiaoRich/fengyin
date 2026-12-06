#pragma once

namespace fengyin
{
inline constexpr int windowsSharedSetupRevision = 14;

inline bool shouldRecheckLegacySharedPeriod(int savedRevision, double sampleRate,
                                          int requestedFrames, int runningFrames,
                                          int minimumOfferedFrames) noexcept
{
    if (savedRevision >= windowsSharedSetupRevision || sampleRate <= 0.0 || runningFrames <= 128)
        return false;

    // The older upgrade already handled defaults around 10 ms. Afterwards
    // keep a larger explicit setting when a lower ordinary period was offered.
    if (savedRevision < 13 && runningFrames >= sampleRate * 0.009)
        return true;
    return runningFrames == minimumOfferedFrames
        && (requestedFrames <= 0 || requestedFrames == runningFrames);
}
}
