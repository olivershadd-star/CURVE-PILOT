#pragma once

#include "StepSequencer.h"

class SequenceEditor final : public juce::Component, private juce::Timer
{
public:
    explicit SequenceEditor(StepSequencer& target) : sequencer(target)
    {
        for (auto* control : std::initializer_list<juce::Component*>{
                 &enabled, &length, &page, &active, &pitch, &velocity, &gate, &chance, &repeat, &condition})
            addAndMakeVisible(control);
        enabled.setToggleState(true, juce::dontSendNotification);
        enabled.onClick = [this] { pattern.enabled = enabled.getToggleState(); publish(); };
        for (int i = 1; i <= 4; ++i)
        {
            length.addItem(juce::String(i) + (i == 1 ? " mesure" : " mesures"), i);
            page.addItem("Mesure " + juce::String(i), i);
        }
        length.setSelectedId(1, juce::dontSendNotification);
        page.setSelectedId(1, juce::dontSendNotification);
        length.onChange = [this]
        {
            pattern.bars = length.getSelectedId();
            page.setSelectedId(juce::jmin(page.getSelectedId(), pattern.bars), juce::dontSendNotification);
            updatePages();
            refresh();
            publish();
        };
        page.onChange = [this] { refresh(); };
        active.onClick = [this] { selected().enabled = active.getToggleState(); publish(); };

        configure(pitch, 0, 127, [this] { selected().note = static_cast<int>(pitch.getValue()); });
        pitch.textFromValueFunction = [](double value)
        {
            return juce::MidiMessage::getMidiNoteName(static_cast<int>(value), true, true, 4);
        };
        pitch.valueFromTextFunction = [this](const juce::String& text)
        {
            for (int note = 0; note < 128; ++note)
                if (juce::MidiMessage::getMidiNoteName(note, true, true, 4).equalsIgnoreCase(text.trim()))
                    return static_cast<double>(note);
            return pitch.getValue();
        };
        configure(velocity, 1, 127, [this] { selected().velocity = static_cast<int>(velocity.getValue()); });
        configure(gate, 5, 100, [this] { selected().gate = static_cast<int>(gate.getValue()); });
        configure(chance, 0, 100, [this] { selected().probability = static_cast<int>(chance.getValue()); });
        configure(repeat, 1, 4, [this] { selected().repeat = static_cast<int>(repeat.getValue()); });
        gate.setTextValueSuffix(" %");
        chance.setTextValueSuffix(" %");

        condition.addItem("Chaque tour", 1);
        condition.addItem("1 tour sur 2", 2);
        condition.addItem("2e tour sur 2", 3);
        condition.addItem("Premier tour", 4);
        condition.onChange = [this] { selected().condition = condition.getSelectedId() - 1; publish(); };

        for (int i = 0; i < StepSequencer::stepsPerBar; ++i)
        {
            auto& button = steps[static_cast<size_t>(i)];
            button.setClickingTogglesState(false);
            button.onClick = [this, i]
            {
                if (cursor == i || !at(i).enabled)
                    at(i).enabled = !at(i).enabled;
                cursor = i;
                refresh();
                publish();
            };
            addAndMakeVisible(button);
        }
        updatePages();
        refresh();
        startTimerHz(15);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(6);
        auto top = area.removeFromTop(34);
        enabled.setBounds(top.removeFromLeft(125));
        length.setBounds(top.removeFromLeft(120).reduced(3));
        page.setBounds(top.removeFromLeft(120).reduced(3));
        area.removeFromTop(12);
        const auto grid = area.removeFromTop(58);
        for (int i = 0; i < StepSequencer::stepsPerBar; ++i)
        {
            const auto left = grid.getWidth() * i / StepSequencer::stepsPerBar;
            const auto right = grid.getWidth() * (i + 1) / StepSequencer::stepsPerBar;
            steps[static_cast<size_t>(i)].setBounds(grid.getX() + left + 2, grid.getY(), right - left - 4, grid.getHeight());
        }
        area.removeFromTop(27);
        auto row = area.removeFromTop(34);
        active.setBounds(row.removeFromLeft(87));
        const int width = row.getWidth() / 6;
        for (auto* control : std::initializer_list<juce::Component*>{&pitch, &velocity, &gate, &chance, &repeat, &condition})
            control->setBounds(row.removeFromLeft(width).reduced(3));
    }

    void paint(juce::Graphics& g) override
    {
        g.setColour(juce::Colours::white);
        const std::array<const char*, 6> names{"Note", "Vélocité", "Durée du pas", "Probabilité", "Retrigs", "Condition"};
        const std::array<juce::Component*, 6> controls{&pitch, &velocity, &gate, &chance, &repeat, &condition};
        for (size_t i = 0; i < names.size(); ++i)
        {
            auto box = controls[i]->getBounds().translated(0, -23).withHeight(20);
            g.drawFittedText(names[i], box, juce::Justification::centredLeft, 1);
        }
    }

    int getBars() const noexcept { return pattern.bars; }
    bool isSequenceEnabled() const noexcept { return pattern.enabled; }
    std::function<void()> changed;

private:
    StepSequencer& sequencer;
    StepSequencer::Pattern pattern;
    std::array<juce::TextButton, StepSequencer::stepsPerBar> steps;
    juce::ToggleButton enabled{"Séquence active"}, active{"Pas actif"};
    juce::ComboBox length, page, condition;
    juce::Slider pitch, velocity, gate, chance, repeat;
    int cursor = 0;
    int displayedStep = -1;

    StepSequencer::Step& at(int step) { return pattern.steps[(page.getSelectedId() - 1) * StepSequencer::stepsPerBar + step]; }
    StepSequencer::Step& selected() { return at(cursor); }

    void configure(juce::Slider& control, int minimum, int maximum, std::function<void()> edit)
    {
        control.setSliderStyle(juce::Slider::IncDecButtons);
        control.setRange(minimum, maximum, 1);
        control.onValueChange = [this, edit = std::move(edit)] { edit(); refreshSteps(); publish(); };
    }

    void updatePages()
    {
        for (int i = 1; i <= 4; ++i)
            page.setItemEnabled(i, i <= pattern.bars);
    }

    void publish()
    {
        sequencer.setPattern(pattern);
        if (changed)
            changed();
    }

    void refresh()
    {
        const auto& step = selected();
        active.setToggleState(step.enabled, juce::dontSendNotification);
        pitch.setValue(step.note, juce::dontSendNotification);
        velocity.setValue(step.velocity, juce::dontSendNotification);
        gate.setValue(step.gate, juce::dontSendNotification);
        chance.setValue(step.probability, juce::dontSendNotification);
        repeat.setValue(step.repeat, juce::dontSendNotification);
        condition.setSelectedId(step.condition + 1, juce::dontSendNotification);
        refreshSteps();
    }

    void refreshSteps()
    {
        for (int i = 0; i < StepSequencer::stepsPerBar; ++i)
        {
            const auto& step = at(i);
            auto& button = steps[static_cast<size_t>(i)];
            const auto absolute = (page.getSelectedId() - 1) * StepSequencer::stepsPerBar + i;
            auto label = step.enabled ? juce::MidiMessage::getMidiNoteName(step.note, true, true, 4)
                                      : juce::String(i + 1);
            if (i == cursor)
                label = "[" + label + "]";
            button.setButtonText(label);
            button.setColour(juce::TextButton::buttonColourId, juce::Colour(
                displayedStep == absolute ? 0xff91612a : step.enabled ? 0xff246457 : 0xff222f43));
        }
    }

    void timerCallback() override
    {
        const auto step = sequencer.currentStep.load(std::memory_order_relaxed);
        if (isShowing() && displayedStep != step)
        {
            displayedStep = step;
            refreshSteps();
        }
    }
};
