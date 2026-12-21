#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace fengyin {
class PracticeOutput {
public:
    void setEqualizer(int high, int mid, int low) noexcept {
        constexpr int maximumTenthsDb = 200;
        targets[0].store(std::clamp(low, -maximumTenthsDb, maximumTenthsDb));
        targets[1].store(std::clamp(mid, -maximumTenthsDb, maximumTenthsDb));
        targets[2].store(std::clamp(high, -maximumTenthsDb, maximumTenthsDb));
    }

    void setMetronome(bool enabled, int bpm, int meter, int volume) noexcept {
        const auto next = static_cast<unsigned>(std::clamp(bpm, 30, 240))
            | (static_cast<unsigned>(std::clamp(meter, 0, 3)) << 8)
            | (static_cast<unsigned>(std::clamp(volume, 0, 100)) << 10)
            | (static_cast<unsigned>(enabled) << 17);
        metro.store(next);
        if (!enabled) visibleBeat.store(0);
    }
    int beat() const noexcept { return visibleBeat.load(); }

    void prepare(double sampleRate) noexcept {
        rate = std::max(8000.0, sampleRate);
        constexpr std::array<double, 3> centers{150, 2000, 8000};
        for (std::size_t i = 0; i < centers.size(); ++i) {
            const auto angle = 2 * pi * std::min(centers[i], rate * .45) / rate;
            cosine[i] = std::cos(angle);
            sine[i] = std::sin(angle);
        }
        for (auto& band : filters) band = {};
        levels = {};
        remaining = 0;
        pulse = 0;
        wasRunning = false;
        visibleBeat.store(0);
        clickLength = std::min(clicks[0].size(), static_cast<std::size_t>(rate * .052));
        for (std::size_t accent = 0; accent < clicks.size(); ++accent) {
            const auto hz = std::array<double, 3>{860, 1170, 1570}[accent];
            const auto accentGain = .64 + .16 * accent;
            for (std::size_t i = 0; i < clickLength; ++i) {
                const auto t = i / rate;
                const auto phase = 2 * pi * hz * t;
                const auto envelope = std::min(1.0, t / .002) * (1.0 - double(i) / double(clickLength)) * std::exp(-95 * t);
                clicks[accent][i] = static_cast<float>(envelope * (.8 * std::sin(phase) + .2 * std::sin(phase * 1.87)) * accentGain);
            }
        }
    }

    void applyEQ(float* const* outputs, int channels, int frames) noexcept {
        const auto count = std::min(channels, 2);
        if (!outputs || count <= 0 || frames <= 0) return;
        for (std::size_t band = 0; band < filters.size(); ++band) {
            const auto target = targets[band].load() * .1;
            auto& level = levels[band];
            if (target == 0 && level == 0) continue;
            for (int offset = 0; offset < frames; offset += 32) {
                const auto length = std::min(32, frames - offset);
                level += (target - level) * (1 - std::exp(-length / (rate * .012)));
                if (std::abs(target - level) < .001) level = target;
                const auto coeff = coefficients(band, level);
                for (int channel = 0; channel < count; ++channel) {
                    if (!outputs[channel]) continue;
                    auto& memory = filters[band][channel];
                    if (level == 0) { memory = {}; continue; }
                    for (int frame = offset; frame < offset + length; ++frame) {
                        auto& value = outputs[channel][frame];
                        const auto input = std::isfinite(value) ? value : 0.f;
                        const auto out = coeff[0] * input + memory.first;
                        memory.first = coeff[1] * input - coeff[3] * out + memory.second;
                        memory.second = coeff[2] * input - coeff[4] * out;
                        if (std::isfinite(out) && std::isfinite(memory.first) && std::isfinite(memory.second))
                            value = static_cast<float>(out);
                        else { memory = {}; value = 0; }
                    }
                }
            }
        }
    }

    void mixMetronome(float* const* outputs, int channels, int frames) noexcept {
        const auto state = metro.load();
        if (!(state & (1u << 17))) { wasRunning = false; return; }
        if (!outputs || channels <= 0 || frames <= 0) return;
        if (!wasRunning) { pulse = 0; remaining = 0; clickIndex = clickLength; wasRunning = true; }
        const auto volume = ((state >> 10) & 127u) * .01f;
        constexpr std::array<int, 4> lengths{2, 3, 4, 6};
        for (int frame = 0; frame < frames; ++frame) {
            if (remaining <= 0) {
                if (!pulse) actualMeter = static_cast<int>((state >> 8) & 3u);
                const bool compound = actualMeter == 3;
                accentIndex = pulse == 0 ? 2 : compound && pulse != 3 ? 0 : 1;
                clickIndex = 0;
                visibleBeat.store(1 + pulse + 8 * actualMeter);
                pulse = (pulse + 1) % lengths[actualMeter];
                remaining += 60.0 * rate / std::max(30u, state & 255u) / (compound ? 3.0 : 1.0);
            }
            if (clickIndex < clickLength) {
                const auto sample = clicks[accentIndex][clickIndex++] * volume;
                for (int channel = 0; channel < channels; ++channel)
                    if (outputs[channel]) outputs[channel][frame] += sample;
            }
            remaining -= 1;
        }
    }

private:
    std::array<double,5> coefficients(std::size_t band, double db) const noexcept {
        const auto a = std::pow(10.0, db / 40);
        const auto c = cosine[band];
        if (band == 1) {
            const auto alpha = sine[band] / 1.6;
            const auto a0 = 1 + alpha / a;
            return {(1 + alpha*a)/a0, -2*c/a0, (1-alpha*a)/a0, -2*c/a0, (1-alpha/a)/a0};
        }
        const auto plus = a + 1, minus = a - 1;
        const auto slope = std::sqrt(a) * sine[band] * std::sqrt((a + 1/a)*.25 + 2);
        if (band == 0) {
            const auto a0 = plus + minus*c + slope;
            return {a*(plus-minus*c+slope)/a0, 2*a*(minus-plus*c)/a0, a*(plus-minus*c-slope)/a0,
                    -2*(minus+plus*c)/a0, (plus+minus*c-slope)/a0};
        }
        const auto a0 = plus - minus*c + slope;
        return {a*(plus+minus*c+slope)/a0, -2*a*(minus+plus*c)/a0, a*(plus+minus*c-slope)/a0,
                2*(minus-plus*c)/a0, (plus-minus*c-slope)/a0};
    }

    static constexpr double pi = 3.14159265358979323846;
    struct History { double first = 0, second = 0; };
    std::array<std::array<History, 2>, 3> filters{};
    std::array<std::atomic<int>, 3> targets{};
    std::array<double, 3> cosine{}, sine{}, levels{};
    double rate = 48000, remaining = 0;
    std::array<std::array<float, 4096>,3> clicks{};
    std::atomic<unsigned> metro{0};
    std::atomic<int> visibleBeat{0};
    std::size_t clickLength = 0, clickIndex = 0;
    int actualMeter = 0, pulse = 0, accentIndex = 0;
    bool wasRunning = false;
};
}
