#pragma once
#include "CapturePolicy.h"

namespace fengyin::screen {
// Single producer. Never derive packet spacing from callback arrival times:
// WASAPI can deliver several packets together after a scheduling delay.
class LoopbackTimeline {
    static constexpr std::int64_t limit = 5 * audioRate;
    static constexpr std::int64_t jitter = audioRate / 500; // 2 ms
    std::uint64_t nextPosition = 0;
    std::int64_t clockEnd = 0;
    bool started = false;
public:
    struct Plan {
        std::uint32_t gap = 0, skip = 0;
        template<class Push>
        bool enqueue(const std::int16_t* pcm, std::uint32_t count, bool silence, Push push) const {
            if (skip > count || (!silence && !pcm && count)) return false;
            if (gap && !push(nullptr, gap, true)) return false;
            return count == skip || push(silence ? nullptr : pcm + 2*skip, count-skip, silence);
        }
    };
    std::int64_t endStamp() const { return clockEnd ? clockEnd : origin + ticks(frames); }
    bool lostAudioAfter(std::int64_t videoStart) const {
        return lastMissingEnd > 0 && origin + ticks(lastMissingEnd) > videoStart;
    }
    std::int64_t origin = 0, frames = 0, lastMissingEnd = 0;
    std::uint64_t notices = 0, invalidTimes = 0, inserted = 0, duplicates = 0, resets = 0;
    static std::int64_t ticks(std::int64_t n) { return n * second / audioRate; }

    Plan packet(std::uint64_t position, std::int64_t stamp, std::uint32_t count,
                bool discontinuity, bool badTime, std::int64_t arrival) {
        Plan plan;
        if (!count) return plan;
        if (discontinuity) ++notices;
        // Reject corrupt absolute stamps before doing any timestamp arithmetic.
        const bool valid = !badTime && stamp > 0 && stamp <= arrival + second / 20
                           && stamp >= arrival - 10 * second;
        if (!valid) ++invalidTimes;
        if (!started) {
            origin = valid ? stamp : std::max<std::int64_t>(1, arrival - ticks(count));
            started = true;
        } else if (position != nextPosition || discontinuity) {
            const auto distance = position >= nextPosition ? position-nextPosition : nextPosition-position;
            const auto delta = distance > std::uint64_t(limit) ? limit+1
                : position >= nextPosition ? std::int64_t(distance) : -std::int64_t(distance);
            const bool clockUsable = valid && clockEnd > 0 && stamp >= clockEnd - 6*second
                                     && stamp <= clockEnd + 6*second;
            const auto dt = clockUsable ? (stamp-clockEnd)*audioRate : 0;
            const auto byClock = (dt + (dt < 0 ? -second/2 : second/2))/second;
            const bool agrees = clockUsable && byClock >= delta-jitter && byClock <= delta+jitter;
            // A discontinuity flag alone is common at startup. A reset of the
            // device counter must not discard subsequent audio or allocate a huge gap.
            if (delta > 0 && delta <= limit && (agrees || (!clockUsable && delta <= audioRate/10)))
                plan.gap = static_cast<std::uint32_t>(delta);
            else if (byClock > jitter && byClock <= limit && (distance != 0 || byClock > 2*jitter))
                plan.gap = static_cast<std::uint32_t>(byClock);
            else if (delta < 0 && agrees && byClock < 0 && -delta <= count)
                plan.skip = static_cast<std::uint32_t>(-delta);
            else if (distance != 0) ++resets;
        }
        if (plan.gap) lastMissingEnd = frames + plan.gap;
        frames += std::int64_t(plan.gap) + count - plan.skip;
        inserted += plan.gap;
        duplicates += plan.skip;
        if (plan.skip != count) {
            nextPosition = position + count;
            clockEnd = valid ? stamp + ticks(count)
                             : clockEnd ? clockEnd + ticks(std::int64_t(count)+plan.gap) : 0;
        }
        return plan;
    }
};
}
