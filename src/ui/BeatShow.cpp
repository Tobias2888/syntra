#include "ui/BeatShow.h"

#include <algorithm>
#include <cmath>

namespace syntra
{
namespace
{
    constexpr int kBarsPerBeat = 2;
    constexpr int kStepsBehind = 2;
    constexpr double kEnterDelay = 0.06;
    constexpr double kEnterSeconds = 0.45;
    constexpr double kGlowSeconds = 0.5;
    constexpr double kLeaveSeconds = 0.24;
    constexpr double kRowDelay = 0.035;
    constexpr double kFinishStepDelay = 0.014;
    constexpr double kFinishSeconds =
        kRowDelay * BeatShow::kNumRows + kFinishStepDelay * BeatShow::kNumSteps + kEnterDelay + kEnterSeconds + kGlowSeconds;
    constexpr float kOvershoot = 1.9f;

    using Steps = std::array<const char*, static_cast<std::size_t> (BeatShow::kNumRows)>;

    constexpr std::array<Steps, 3> kBeats{{{"x--x--x---x-----", "----x-------x---", "x-x-x-x-x-x-x-x-", "--------------x-"},
                                           {"x------x--x-----", "--------x-------", "xoxoxoxxxoxoooxx", "----------------"},
                                           {"x---------x-----", "----x--o-o--x---", "x-x-x-x-x-x-x-x-", "------x-------x-"}}};

    BeatShow::Beat createBeat (const Steps& steps)
    {
        BeatShow::Beat beat{};
        for (std::size_t row = 0; row < beat.size(); ++row)
        {
            for (std::size_t step = 0; step < beat[row].size(); ++step)
            {
                const char hit = steps[row][step];
                beat[row][step] = hit == 'x' ? 0.85f : (hit == 'o' ? 0.45f : 0.0f);
            }
        }

        return beat;
    }

    const std::array<BeatShow::Beat, kBeats.size()>& getBeats()
    {
        static const std::array<BeatShow::Beat, kBeats.size()> beats{createBeat (kBeats[0]), createBeat (kBeats[1]),
                                                                     createBeat (kBeats[2])};
        return beats;
    }

    float easeOut (float progress)
    {
        const float rest = 1.0f - progress;
        return 1.0f - rest * rest * rest;
    }

    float easeOutBack (float progress)
    {
        const float rest = progress - 1.0f;
        return 1.0f + (kOvershoot + 1.0f) * rest * rest * rest + kOvershoot * rest * rest;
    }
} // namespace

BeatShow::BeatShow (const Beat& shownBefore) : original (shownBefore), shown (shownBefore) {}

void BeatShow::swap (int row, int step, float velocity, double time)
{
    float& current = shown[static_cast<std::size_t> (row)][static_cast<std::size_t> (step)];
    swaps[static_cast<std::size_t> (row)][static_cast<std::size_t> (step)] = {current, time};
    current = velocity;
}

std::vector<BeatShow::Change> BeatShow::advance (double playedSteps, double now)
{
    std::vector<Change> changes;
    while (!isFinishing())
    {
        const int beat = numColumnsSwapped / kNumSteps;
        const int step = numColumnsSwapped % kNumSteps;
        if (playedSteps < static_cast<double> (beat * kBarsPerBeat * kNumSteps + step + kStepsBehind))
            break;

        const Beat& next = getBeats()[static_cast<std::size_t> (beat) % getBeats().size()];
        for (int row = 0; row < kNumRows; ++row)
        {
            const float velocity = next[static_cast<std::size_t> (row)][static_cast<std::size_t> (step)];
            if (velocity != shown[static_cast<std::size_t> (row)][static_cast<std::size_t> (step)])
            {
                swap (row, step, velocity, now + row * kRowDelay);
                changes.push_back ({row, step, velocity});
            }
        }
        ++numColumnsSwapped;
    }

    return changes;
}

std::vector<BeatShow::Look> BeatShow::getLooks (int row, int step, double now) const
{
    const float velocity = shown[static_cast<std::size_t> (row)][static_cast<std::size_t> (step)];
    const Swap& last = swaps[static_cast<std::size_t> (row)][static_cast<std::size_t> (step)];
    const double age = now - last.time;
    std::vector<Look> looks;
    const float gone = static_cast<float> (std::clamp (age / kLeaveSeconds, 0.0, 1.0));
    if (last.previous > 0.0f && gone < 1.0f)
    {
        looks.push_back ({last.previous, -gone * gone, 1.0f - 0.25f * gone, 1.0f - gone, 0.0f});
    }

    const double entered = age - kEnterDelay;
    if (velocity > 0.0f && entered >= 0.0)
    {
        const float progress = static_cast<float> (std::min (1.0, entered / kEnterSeconds));
        const float glow = static_cast<float> (std::clamp (1.0 - (entered - kEnterSeconds * 0.4) / kGlowSeconds, 0.0, 1.0));
        looks.push_back ({velocity, 1.0f - easeOut (progress), easeOutBack (progress), std::min (1.0f, progress * 3.0f), glow * glow});
    }
    return looks;
}

void BeatShow::finish (double now)
{
    if (isFinishing())
        return;

    finishedAt = now;
    for (int row = 0; row < kNumRows; ++row)
    {
        for (int step = 0; step < kNumSteps; ++step)
        {
            const float velocity = original[static_cast<std::size_t> (row)][static_cast<std::size_t> (step)];
            if (velocity != shown[static_cast<std::size_t> (row)][static_cast<std::size_t> (step)])
            {
                swap (row, step, velocity, now + row * kRowDelay + step * kFinishStepDelay);
            }
        }
    }
}

bool BeatShow::isOver (double now) const { return finishedAt.has_value() && now - *finishedAt > kFinishSeconds; }
} // namespace syntra
