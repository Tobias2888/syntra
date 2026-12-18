#pragma once

#include <array>
#include <optional>
#include <vector>

namespace syntra
{
class BeatShow final
{
public:
    static constexpr int kNumRows = 4;
    static constexpr int kNumSteps = 16;

    using Beat = std::array<std::array<float, static_cast<std::size_t> (kNumSteps)>, static_cast<std::size_t> (kNumRows)>;

    struct Look
    {
        float velocity = 0.0f;
        float lift = 0.0f;
        float scale = 1.0f;
        float alpha = 1.0f;
        float glow = 0.0f;
    };

    struct Change
    {
        int row = 0;
        int step = 0;
        float velocity = 0.0f;
    };

    explicit BeatShow (const Beat& original);

    std::vector<Change> advance (double playedSteps, double now);
    const Beat& getBeat() const { return shown; }
    std::vector<Look> getLooks (int row, int step, double now) const;
    void finish (double now);
    bool isFinishing() const { return finishedAt.has_value(); }
    bool isOver (double now) const;

private:
    struct Swap
    {
        float previous = 0.0f;
        double time = -1000.0;
    };

    void swap (int row, int step, float velocity, double time);

    Beat original;
    Beat shown;
    std::array<std::array<Swap, static_cast<std::size_t> (kNumSteps)>, static_cast<std::size_t> (kNumRows)> swaps;
    int numColumnsSwapped = 0;
    std::optional<double> finishedAt;
};
} // namespace syntra
