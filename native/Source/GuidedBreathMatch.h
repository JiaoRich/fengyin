#pragma once

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstdint>

namespace fengyin
{
class GuidedBreathMatch
{
public:
    enum class Event { noteOn, noteOff, controller, pressure, bend, reset };
    enum class Phase { waiting, listening, ambiguous, matched };
    struct Result { Phase phase = Phase::waiting; int controller = -1; };
    struct Packet
    {
        int ms = 0, channel = 0;
        Event type = Event::controller;
        int controller = -1, value = 0;
        bool mapped = false;
    };
    struct History
    {
        std::array<Packet, 256> packets {};
        unsigned total = 0;
    };

    void observe(Event event, int channel, int number, int value, bool mapped, double now)
    {
        if (firstEvent < 0) firstEvent = now;
        history.packets[history.total++ % history.packets.size()] = {
            static_cast<int>(std::clamp(now - firstEvent, 0., 2147483647.)), channel, event,
            event == Event::controller ? number : -1, value, mapped };
        if (channel < 1 || channel > 16) return;
        if (event == Event::noteOn)
        {
            if (notes.none())
            {
                controllers = {};
                pairs.fill(0);
                aliasSamples = 0;
                previousCC = -1;
                phraseChannel = channel;
                onset = now;
                release = -1;
            }
            if (channel == phraseChannel)
                notes.set(static_cast<std::size_t>(number));
        }
        if (channel != phraseChannel) return;
        if (event == Event::noteOff || event == Event::reset)
        {
            if (event == Event::reset) notes.reset();
            else notes.reset(static_cast<std::size_t>(number));
            if (notes.none() && release < 0) release = now;
        }
        if (event != Event::controller || notes.none() || number < 0 || number >= 120) return;
        auto& signal = controllers[static_cast<std::size_t>(number)];
        signal.values.set(static_cast<std::size_t>(value));
        signal.low = std::min(signal.low, value);
        signal.high = std::max(signal.high, value);
        signal.last = value;
        signal.mapped |= mapped;
        signal.time = now;
        if (previousCC >= 0 && std::abs(previousCC - number) == 32
            && std::min(previousCC, number) < 32 && now - previousTime <= 14)
            ++pairs[static_cast<std::size_t>(std::min(previousCC, number))];
        previousCC = number;
        previousTime = now;
        if (number == 2 || number == 11)
        {
            const auto& other = controllers[number == 2 ? 11 : 2];
            if (other.time > pairedAliasTime && now - other.time <= 18 && std::abs(other.last - value) <= 2)
            {
                ++aliasSamples;
                pairedAliasTime = now;
            }
        }
    }

    [[nodiscard]] Result result(double now, int preferred, bool usb) const
    {
        if (onset < 0) return {};
        if (now - onset < 500 && release < 0) return { Phase::listening };
        const auto qualifies = [&](int cc)
        {
            const auto& signal = controllers[static_cast<std::size_t>(cc)];
            if (cc == 0 || cc == 32 || (cc >= 64 && cc <= 69) || (cc >= 96 && cc <= 101)) return false;
            if (cc >= 32 && cc < 64 && pairs[static_cast<std::size_t>(cc - 32)] >= 4) return false;
            const auto range = signal.high - signal.low;
            return (signal.values.count() >= 4 && range >= 12)
                || (cc < 32 && pairs[static_cast<std::size_t>(cc)] >= 4 && range >= 2
                    && signal.values.count() >= 2);
        };
        const bool alias = aliasSamples >= 4 && qualifies(2) && qualifies(11)
            && std::abs(controllers[2].low - controllers[11].low) <= 4
            && std::abs(controllers[2].high - controllers[11].high) <= 4
            && std::abs(controllers[2].last - controllers[11].last) <= 4;
        int ordinary = -1, recovered = -1, ordinaryCount = 0, recoveredCount = 0;
        for (int cc = 0; cc < 120; ++cc)
        {
            if ((alias && cc == (preferred == 11 ? 2 : 11)) || !qualifies(cc)) continue;
            if (controllers[static_cast<std::size_t>(cc)].mapped)
            {
                if (usb) { recovered = cc; ++recoveredCount; }
                continue;
            }
            ordinary = cc;
            ++ordinaryCount;
        }
        if (ordinaryCount > 1 || (ordinaryCount == 0 && recoveredCount > 1)) return { Phase::ambiguous };
        const auto selected = ordinaryCount == 1 ? ordinary : recovered;
        // Avoid committing a coincident initial controller burst before the first phrase settles.
        if (selected >= 0 && (now - onset >= 800 || (release >= 0 && release - onset >= 200)))
            return { Phase::matched, selected };
        return { Phase::listening };
    }

    History history;
    std::bitset<128> notes;
    int phraseChannel = 0;

private:
    struct Signal
    {
        std::bitset<128> values;
        int low = 127, high = 0, last = -1;
        bool mapped = false;
        double time = -1;
    };
    std::array<Signal, 128> controllers {};
    std::array<unsigned, 32> pairs {};
    int previousCC = -1;
    unsigned aliasSamples = 0;
    double firstEvent = -1, onset = -1, release = -1, previousTime = -1, pairedAliasTime = -1;
};
}
