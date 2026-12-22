#pragma once

#include "DraggableValueBox.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>

class FilterBar : public juce::Component,
                  public juce::AudioProcessorValueTreeState::Listener
{
public:
    FilterBar (juce::AudioProcessorValueTreeState& apvts);
    ~FilterBar() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void parameterChanged (const juce::String& parameterID, float newValue) override;

        void setScale (float newScale);

private:
    juce::AudioProcessorValueTreeState& apvtsRef;

    juce::Label titleLabel;
    juce::TextButton lowButton  { "Low"  };
    juce::TextButton midButton  { "Mid"  };
    juce::TextButton highButton { "High" };

    DraggableValueBox lowXoverBox;
    DraggableValueBox highXoverBox;

    juce::TextButton monoButton { "Mono" };
    juce::TextButton sidesButton { "Sides" };
    juce::TextButton swapButton { "Swap L/R" };

    juce::AudioProcessorValueTreeState::ButtonAttachment monoAttachment;
    juce::AudioProcessorValueTreeState::ButtonAttachment swapAttachment;
    juce::AudioProcessorValueTreeState::ButtonAttachment sidesAttachment;

    int currentMidSide = 0;   // 0=Off, 1=Mid, 2=Side

    int currentSolo = 0;

    void updateButtonStates();
    void updateCrossoverClamps();
    void toggleSoloChoice (int choice);
    void onMonoClicked();
    void onSidesClicked();

    float currentScale = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FilterBar)
};