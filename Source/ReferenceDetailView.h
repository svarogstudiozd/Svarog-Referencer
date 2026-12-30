#pragma once

#include "ReferenceSlot.h"
#include "WaveformView.h"
#include "AudioFileSupport.h"
#include "PluginProcessor.h"
#include "Theme.h"
#include <memory>
#include <functional>
#include "GainSlider.h"

class ReferenceDetailView : public juce::Component,
                            public juce::FileDragAndDropTarget,
                            public juce::ChangeListener,
                            public juce::AudioProcessorValueTreeState::Listener,
                            private juce::Timer
{
public:
    ReferenceDetailView (ReferenceMaxAudioProcessor& processor);
    ~ReferenceDetailView() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    void changeListenerCallback (juce::ChangeBroadcaster* source) override;

    void parameterChanged (const juce::String& parameterID, float newValue) override;

    void setSlot (int logicalIndex);
    int  getSlot() const noexcept { return currentLogicalIndex; }

    void openChooserForCurrentSlot();

    void refresh();

    void paintOverChildren (juce::Graphics& g) override;

    void setScale (float newScale);

private:
    // A TextButton that also fires a callback on double-click. Used by the
    // Match and Offset buttons, which have single-click and double-click
    // actions with different meanings.
    class DoubleClickableButton : public juce::TextButton,
                                  private juce::Timer
    {
    public:
        using juce::TextButton::TextButton;

        std::function<void()> onSingleClick;
        std::function<void()> onDoubleClick;

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            juce::ignoreUnused (e);

            // A double-click cancels the pending single-click action.
            stopTimer();

            if (onDoubleClick != nullptr)
                onDoubleClick();
        }

        void clicked() override
        {
            // Defer the single-click so a quick second click can cancel it
            // and be treated as a double-click instead.
            startTimer (juce::MouseEvent::getDoubleClickTimeout());
        }

        void timerCallback() override
        {
            stopTimer();

            if (onSingleClick != nullptr)
                onSingleClick();
        }
    };

    void timerCallback() override;
    void updateTimeDisplay();
    void updateFollowButton();
    void updateLoopButtonEnabledState (bool followIsOn);
    void updateReplaceButtonLabel();
    void openFileChooser();
    void attachToSlot();
    void updateGainFromParameter();
    void pushGainToParameter (double newValueDb);
    void toggleFollow();
    void loadFilesIntoSlots (const juce::Array<juce::File>& files, int startLogicalSlot);

    // Format a dB value as "±X.X dB". Shared by the two functions that
    // write to gainValueLabel.
    static juce::String formatGainDb (float valueDb);

    void onMatchButtonClicked();
    void startLearning();
    void cancelLearning();
    void finishLearningIfDone();
    void setMatchEnabled (bool shouldMatch);
    void updateMatchButtonText();
    void updateMatchButtonPulse();
    void updateSyncButtonPulse();

    void onOffsetButtonClicked();
    void onOffsetButtonDoubleClicked();
    void updateOffsetButtonState();
    void updateOffsetTooltip();
    juce::RangedAudioParameter* activeOffsetParam() const noexcept;

    bool isNoSlotMode() const;

    ReferenceMaxAudioProcessor& processor;
    int currentLogicalIndex = 0;

    // Which physical slot the view is currently attached to. Tracked so
    // setSlot() can detect when a slot removal has re-mapped the current
    // logical index to a different underlying slot, even though the
    // logical index itself hasn't changed.
    int currentPhysicalIndex = -1;

    // The slot we are currently listening to. Tracked directly (rather
    // than via logical index) because slot reordering can make the
    // previously-attached slot unreachable through getSlot(logicalIndex).
    ReferenceSlot* attachedSlot = nullptr;

    juce::Label titleLabel;
    juce::Label fileLabel;
    juce::TextButton replaceButton { "Replace" };
    juce::TextButton addButton { "Add +" };
    juce::TextButton loopButton { "Loop" };
    juce::TextButton followButton { "Follow" };
    juce::TextButton autoSyncButton { "A" };
    DoubleClickableButton matchButton;
    DoubleClickableButton offsetButton { "Sync" };
    GainSlider gainSlider;
  
    juce::Label  gainLabel;
    juce::Label  gainValueLabel;

    juce::String statusText;
    juce::Colour statusTextColour { 0xffd8d8d8 };

    juce::RangedAudioParameter* currentGainParam = nullptr;
    juce::RangedAudioParameter* currentFollowParam = nullptr;
    juce::RangedAudioParameter* currentMatchParam = nullptr;
    juce::RangedAudioParameter* currentOffsetParam = nullptr;
    juce::RangedAudioParameter* currentManualOffsetParam = nullptr;

    std::unique_ptr<WaveformView> waveform;

    juce::Label playheadTimeLabel;
    juce::Label timeSeparatorLabel;

    juce::Rectangle<int> statusRect;

    bool draggingOver = false;
    std::unique_ptr<juce::FileChooser> chooser;

    bool   isLearning = false;
    double learningEndMs = 0.0;
    double learningPulseStartMs = 0.0;
    double syncPulseStartMs = 0.0;
    double learningAccum = 0.0;
    int    learningSamples = 0;
    bool   learningAutoEngage = true;

    // In-progress loop preview (from WaveformView during a drag).
    // -1 means "not previewing".
    float previewLoopStart = -1.0f;
    float previewLoopEnd   = -1.0f;

    float currentScale = 1.0f;

    static constexpr double learningDurationMs = 3500.0;
    static constexpr double pulseHz = 1.2;

    // --- Layout knobs (logical px; everything is multiplied by the UI scale) ---
    // Height of the control row at the bottom of the panel (Loop / Follow /
    // Offset / status / Match / gain). The buttons inside it are
    // controlRowHeight - 2 * controlRowInset tall, so 29 -> 25 px buttons,
    // 32 -> 28 px (the height of the filter bar's buttons).
    static constexpr float controlRowHeight = 29.0f;
    static constexpr float controlRowInset  = 2.0f;
    // Whatever the control row does not use goes to the waveform, so nudging
    // these values only trades canvas height for button height.

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReferenceDetailView)
};