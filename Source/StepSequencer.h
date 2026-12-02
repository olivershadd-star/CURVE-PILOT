#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>

class StepSequencer
{
public:
    static constexpr int stepsPerBar = 16;
    struct Step
    {
        bool enabled = false;
        int note = 60;
        int velocity = 100;
        int gate = 80;
        int probability = 100;
        int repeat = 1;
        int condition = 0;
    };

    struct Pattern
    {
        bool enabled = true;
        int bars = 1;
        std::array<Step, 4 * stepsPerBar> steps{};
    };

    void setPattern(const Pattern& next)
    {
        const juce::SpinLock::ScopedLockType guard(lock);
        pending = next;
        ++revision;
    }

    void reset() noexcept { note = -1; }
    std::atomic<int> currentStep{-1};

    void render(juce::MidiBuffer& midi, double beat, double beatsPerSample, int frames,
                bool playing, bool restart, bool panic)
    {
        if (const juce::SpinLock::ScopedTryLockType guard(lock); guard.isLocked() && revision != loadedRevision)
        {
            pattern = pending;
            loadedRevision = revision;
        }

        if (restart || panic || !playing || !pattern.enabled)
            stopNote(midi, 0);
        if (!playing || !pattern.enabled || panic || frames <= 0)
        {
            currentStep.store(-1, std::memory_order_relaxed);
            return;
        }

        constexpr double stepBeats = .25;
        constexpr double epsilon = 1e-10;
        const double end = beat + frames * beatsPerSample;
        const auto first = static_cast<int64_t>(std::floor((beat + epsilon) / stepBeats));
        const int length = pattern.bars * stepsPerBar;
        const auto offset = [=](double at)
        {
            return juce::jlimit(0, frames - 1, static_cast<int>(std::floor((at - beat) / beatsPerSample + .5)));
        };

        for (auto number = first; number * stepBeats < end - epsilon; ++number)
        {
            const auto& step = pattern.steps[static_cast<size_t>(number % length)];
            const auto pass = number / length;
            if (!step.enabled || (step.condition == 1 && pass % 2 != 0)
                              || (step.condition == 2 && pass % 2 != 1)
                              || (step.condition == 3 && pass != 0))
                continue;

            // Every repeat of a step shares the same deterministic probability decision.
            auto hash = static_cast<uint32_t>(number);
            hash = (hash ^ 61u) ^ (hash >> 16);
            hash *= 9u;
            hash ^= hash >> 4;
            hash *= 0x27d4eb2du;
            hash ^= hash >> 15;
            if (static_cast<int>(hash % 100u) >= step.probability)
                continue;

            const double interval = stepBeats / step.repeat;
            for (int repeat = 0; repeat < step.repeat; ++repeat)
            {
                const double at = number * stepBeats + repeat * interval;
                if (at < beat - epsilon || at >= end - epsilon)
                    continue;
                if (note >= 0)
                    stopNote(midi, offset(juce::jmin(offBeat, at)));
                midi.addEvent(juce::MidiMessage::noteOn(1, step.note, static_cast<juce::uint8>(step.velocity)), offset(at));
                note = step.note;
                offBeat = at + interval * step.gate / 100;
            }
        }

        if (note >= 0 && offBeat < end - epsilon)
            stopNote(midi, offset(offBeat));
        currentStep.store(static_cast<int>(first % length), std::memory_order_relaxed);
    }

private:
    juce::SpinLock lock;
    Pattern pending, pattern;
    unsigned revision = 0, loadedRevision = 0;
    int note = -1;
    double offBeat = 0;

    void stopNote(juce::MidiBuffer& midi, int offset)
    {
        if (note >= 0)
        {
            midi.addEvent(juce::MidiMessage::noteOff(1, note), offset);
            note = -1;
        }
    }
};
