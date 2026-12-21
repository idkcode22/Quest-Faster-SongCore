#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>

#include <fmt/core.h>

namespace SongCore::Utils::Profile {
    /// @brief the stages of loading one song that we measure, to see where the time goes
    enum Phase { Version, Parse, Verify, Hash, Length, Preview, BuildData, LoadTotal, DictAdd, PhaseCount };

    inline constexpr std::array<char const*, PhaseCount> PhaseNames = {
        "version", "parse", "verify", "hash", "length", "preview", "buildData", "loadTotal", "dictAdd"
    };

    inline std::array<std::atomic<uint64_t>, PhaseCount> totals{};

    struct Scoped {
        Phase phase;
        std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        explicit Scoped(Phase phase) : phase(phase) {}
        ~Scoped() {
            auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
            totals[phase].fetch_add(static_cast<uint64_t>(ns), std::memory_order_relaxed);
        }
    };

    /// @brief runs f, adding the time it took to the given phase, and returns its result
    template<typename F>
    inline auto Time(Phase phase, F&& f) {
        Scoped scope(phase);
        return f();
    }

    /// @brief builds a summary line of the time spent per phase (summed over all threads, in ms) and resets the counters
    inline std::string ReportAndReset() {
        std::string out;
        for (size_t i = 0; i < PhaseCount; i++) {
            auto ms = totals[i].exchange(0, std::memory_order_relaxed) / 1000000;
            out += fmt::format("{}{}={}ms", i ? ", " : "", PhaseNames[i], ms);
        }
        return out;
    }
}
