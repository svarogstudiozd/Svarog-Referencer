#include "ReferenceDetailView.h"
#include "Theme.h"
#include "TimeFormat.h"
#include "ReferenceMaxLookAndFeel.h"
#include "SlotGrid.h"

ReferenceDetailView::ReferenceDetailView (ReferenceMaxAudioProcessor& p)
    : processor (p)
{
    setInterceptsMouseClicks (true, true);

    titleLabel.setText ("No reference", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterBold()).withHeight (16.0f)));
    titleLabel.setColour (juce::Label::textColourId, Theme::greyLight);
    titleLabel.setJustificationType (juce::Justification::centredLeft);
    titleLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (titleLabel);

    fileLabel.setText ("", juce::dontSendNotification);
    fileLabel.setColour (juce::Label::textColourId, Theme::greyLight);
    fileLabel.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterRegular()).withHeight (15.0f)));
    fileLabel.setMinimumHorizontalScale (0.6f);
    fileLabel.setJustificationType (juce::Justification::centredLeft);
    fileLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (fileLabel);


    // Replace button: neutral panel colour, matching the other
    // non-engaged buttons in the row.
    replaceButton.onClick = [this] { openFileChooser(); };
    replaceButton.setColour (juce::TextButton::buttonColourId, Theme::panel);
    replaceButton.setColour (juce::TextButton::textColourOffId, Theme::textPrimary);
    replaceButton.setColour (juce::TextButton::textColourOnId, Theme::greyLight);
    replaceButton.setInterceptsMouseClicks (true, true);
    addAndMakeVisible (replaceButton);

    replaceButton.getProperties().set ("fontSize", 13.0f);

    // Add button: appends a new empty slot.
    addButton.onClick = [this]
    {
        const int current = processor.getNumVisibleSlots();
        if (current >= ReferenceMaxAudioProcessor::maxReferenceSlots)
            return;

        processor.addSlot();

        const int newLogical = processor.getSoloSlot();
        setSlot (newLogical);
        refresh();

        // Refresh the parent's layout (height may have changed).
        if (auto* parent = getParentComponent())
            parent->resized();

        // --- NEW CODE: Launch the file chooser for the newly created slot ---
        // We use callAsync to ensure the UI has finished resizing and 
        // setting up the new slot before the file dialog opens.
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<ReferenceDetailView> (this)]
        {
            if (safe != nullptr)
                safe->openFileChooser();
        });
    };

    addButton.setColour (juce::TextButton::buttonColourId, Theme::panel);
    addButton.setColour (juce::TextButton::textColourOffId, Theme::textPrimary);
    addButton.setInterceptsMouseClicks (true, true);
    addButton.getProperties().set ("fontSize", 13.0f);
    addButton.setTooltip ("Add a new reference slot");
    addAndMakeVisible (addButton);

    

    loopButton.setClickingTogglesState (true);
    loopButton.onClick = [this]
    
    {
        processor.getSlot (currentLogicalIndex).setLoopEnabled (loopButton.getToggleState());
    };
    repaint(); 
    
    loopButton.setInterceptsMouseClicks (true, true);
    addAndMakeVisible (loopButton);

    loopButton.getProperties().set ("fontSize", 13.0f);

    followButton.setClickingTogglesState (false);
    followButton.onClick = [this] { toggleFollow(); };
    followButton.setInterceptsMouseClicks (true, true);
    addAndMakeVisible (followButton);
    followButton.getProperties().set ("fontSize", 13.0f);

    matchButton.setClickingTogglesState (false);
    matchButton.onSingleClick = [this] { onMatchButtonClicked(); };
    matchButton.onDoubleClick = [this]
    {
        if (! isLearning && ! isNoSlotMode())
        {
            learningAutoEngage = true;
            startLearning();
        }
    };
    matchButton.setTooltip (
        "Click to learn the DAW's loudness and match this reference to it.\n"
        "Click again to turn matching off.\n"
        "Double-click to re-learn the target level.");
    matchButton.setInterceptsMouseClicks (true, true);
    addAndMakeVisible (matchButton);

    matchButton.getProperties().set ("fontSize", 13.0f);

    offsetButton.setClickingTogglesState (false);
    offsetButton.onSingleClick = [this] { onOffsetButtonClicked(); };
    offsetButton.onDoubleClick = [this] { onOffsetButtonDoubleClicked(); };
    offsetButton.setInterceptsMouseClicks (true, true);
    addAndMakeVisible (offsetButton);

    offsetButton.getProperties().set ("fontSize", 13.0f);

    autoSyncButton.setClickingTogglesState (false);
    autoSyncButton.setTooltip ("Toggle auto-sync (correlate DAW and Reference audio) "
                                "or manual sync (use current transport position).");
    autoSyncButton.getProperties().set ("fontSize", 13.0f);
    autoSyncButton.setColour (juce::TextButton::buttonColourId, Theme::panel);
    autoSyncButton.setColour (juce::TextButton::buttonOnColourId, Theme::accentRed);
    autoSyncButton.setColour (juce::TextButton::textColourOffId, Theme::textPrimary);
    autoSyncButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    autoSyncButton.onClick = [this]
    {
        // Toggle the APVTS parameter; the label updates via the listener.
        if (auto* autoParam = processor.apvts.getParameter ("auto_sync"))
        {
            const bool newValue = ! (autoParam->getValue() >= 0.5f);
            autoParam->beginChangeGesture();
            autoParam->setValueNotifyingHost (newValue ? 1.0f : 0.0f);
            autoParam->endChangeGesture();
        }
    };
    addAndMakeVisible (autoSyncButton);

    processor.apvts.addParameterListener ("auto_sync", this);

    playheadTimeLabel.setText ("--:--", juce::dontSendNotification);
    playheadTimeLabel.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterBold()).withHeight (14.0f)));
    playheadTimeLabel.setColour (juce::Label::textColourId, Theme::greyLight);
    playheadTimeLabel.setJustificationType (juce::Justification::centredLeft);
    playheadTimeLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (playheadTimeLabel);

    timeSeparatorLabel.setText ("|", juce::dontSendNotification);
    timeSeparatorLabel.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterRegular()).withHeight (16.0f)));
    timeSeparatorLabel.setColour (juce::Label::textColourId, Theme::border);
    timeSeparatorLabel.setJustificationType (juce::Justification::centred);
    timeSeparatorLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (timeSeparatorLabel);

    gainLabel.setText ("Gain", juce::dontSendNotification);
    gainLabel.setJustificationType (juce::Justification::centredLeft);
    gainLabel.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterBold()).withHeight (13.0f)));
    gainLabel.setColour (juce::Label::textColourId, Theme::greyLight);
    gainLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (gainLabel);

    gainValueLabel.setText ("+0.0 dB", juce::dontSendNotification);
    gainValueLabel.setJustificationType (juce::Justification::centredRight);
    gainValueLabel.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterBold()).withHeight (13.0f)));
    gainValueLabel.setColour (juce::Label::textColourId, Theme::greyLight);
    gainValueLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (gainValueLabel);

    gainSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    gainSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    gainSlider.setRange (-24.0, 12.0, 0.1);
    gainSlider.setDoubleClickReturnValue (true, 0.0);
    gainSlider.setSliderSnapsToMousePosition (false);
    gainSlider.setInterceptsMouseClicks (true, true);
    gainSlider.setColour (juce::Slider::thumbColourId,        Theme::greyLight);
    gainSlider.setColour (juce::Slider::trackColourId,        Theme::accentRedBright);
    gainSlider.setColour (juce::Slider::backgroundColourId,   Theme::inset);
    gainSlider.onValueChange = [this]
    {
        pushGainToParameter (gainSlider.getValue());
    };
    addAndMakeVisible (gainSlider);

    statusTextColour = Theme::textPrimary;

    attachToSlot();

    startTimerHz (30);


    if (auto* autoParam = processor.apvts.getParameter ("auto_sync"))
        autoSyncButton.setButtonText (autoParam->getValue() >= 0.5f ? "A" : "M");
}

ReferenceDetailView::~ReferenceDetailView()
{
    stopTimer();

    if (waveform != nullptr)
        removeChildComponent (waveform.get());

    // Remove ourselves from the one slot we are actually listening to.
    // We track it directly (attachedSlot) rather than going through
    // getSlot(currentLogicalIndex), because after a reorder that call
    // may resolve to a different physical slot than the one we attached
    // to.
    if (attachedSlot != nullptr)
        attachedSlot->removeChangeListener (this);
}

//==============================================================================

bool ReferenceDetailView::isNoSlotMode() const
{
    return processor.getNumVisibleSlots() <= 0;
}

void ReferenceDetailView::setSlot (int logicalIndex)
{
    const int visible = processor.getNumVisibleSlots();

    if (visible <= 0)
    {
        refresh();
        return;
    }

    if (logicalIndex < 0 || logicalIndex >= visible)
        logicalIndex = 0;

    const int newPhysical = processor.physicalIndexFor (logicalIndex);

    // Re-attach if EITHER the logical index changed OR the physical slot
    // behind it changed. The latter happens after a slot removal has
    // re-mapped the remaining slots while the currently-viewed logical
    // index still points at the same number.
    if (logicalIndex == currentLogicalIndex
        && newPhysical == currentPhysicalIndex
        && currentGainParam != nullptr)
        return;

    currentLogicalIndex  = logicalIndex;
    currentPhysicalIndex = newPhysical;

    cancelLearning();

    attachToSlot();
    refresh();
}

void ReferenceDetailView::attachToSlot()
{
    if (processor.getNumVisibleSlots() <= 0)
        return;

    auto& slot = processor.getSlot (currentLogicalIndex);

    // Swap change listeners: remove from whatever we were previously
    // listening to (tracked directly) and attach to the new slot.
    if (attachedSlot != nullptr && attachedSlot != &slot)
        attachedSlot->removeChangeListener (this);

    attachedSlot = &slot;
    attachedSlot->addChangeListener (this);

    // Keep our cached physical index in sync even if attachToSlot is
    // called from somewhere other than setSlot.
    currentPhysicalIndex = processor.physicalIndexFor (currentLogicalIndex);

    waveform = std::make_unique<WaveformView> (slot);

    // Clicking on an empty waveform opens the file chooser.
    waveform->onEmptyClicked = [this] { openFileChooser(); };

    // Live preview of the loop range during a drag, so the "Loop In /
    // Loop Out" display updates as the user moves the mouse.
    waveform->onLoopRangePreviewChanged = [this] (float start, float end)
    {
        previewLoopStart = start;
        previewLoopEnd   = end;

        updateTimeDisplay();
        repaint (statusRect);
    };

    addAndMakeVisible (*waveform);
    resized();

    const int paramNum = processor.paramNumberFor (currentLogicalIndex);

    const juce::String gainParamID = "gain_" + juce::String (paramNum);
    currentGainParam = processor.apvts.getParameter (gainParamID);
    updateGainFromParameter();

    const juce::String followParamID = "follow_" + juce::String (paramNum);
    currentFollowParam = processor.apvts.getParameter (followParamID);

    updateFollowButton();

    const juce::String matchParamID = "match_" + juce::String (paramNum);
    currentMatchParam = processor.apvts.getParameter (matchParamID);

    const juce::String offsetParamID = "follow_offset_" + juce::String (paramNum);
    currentOffsetParam = processor.apvts.getParameter (offsetParamID);

    const juce::String manualOffsetParamID = "follow_offset_manual_" + juce::String (paramNum);
    currentManualOffsetParam = processor.apvts.getParameter (manualOffsetParamID);

    updateReplaceButtonLabel();
    updateMatchButtonText();
    updateOffsetButtonState();
    updateOffsetTooltip();

    titleLabel.setText ("REF " + juce::String (currentLogicalIndex + 1),
                        juce::dontSendNotification);
}

void ReferenceDetailView::updateReplaceButtonLabel()
{
    if (isNoSlotMode())
        return;

    auto& slot = processor.getSlot (currentLogicalIndex);

    if (slot.isLoading())
    {
        replaceButton.setButtonText ("Loading...");
        replaceButton.setEnabled (false);
    }
    else if (slot.isMissingFile())
    {
        replaceButton.setButtonText ("Locate");
        replaceButton.setEnabled (true);
    }
    else if (slot.isLoaded())
    {
        replaceButton.setButtonText ("Replace");
        replaceButton.setEnabled (true);
    }
    else
    {
        replaceButton.setButtonText ("Load");
        replaceButton.setEnabled (true);
    }
}

juce::String ReferenceDetailView::formatGainDb (float valueDb)
{
    juce::String num = juce::String (valueDb, 1);

    if (! num.startsWithChar ('-') && ! num.startsWithChar ('+'))
        num = "+" + num;

    return num + " dB";
}

void ReferenceDetailView::updateGainFromParameter()
{
    if (currentGainParam == nullptr)
        return;

    const auto& range = currentGainParam->getNormalisableRange();
    const float valueDb = range.convertFrom0to1 (currentGainParam->getValue());

    gainSlider.setValue ((double) valueDb, juce::dontSendNotification);

    gainValueLabel.setText (formatGainDb (valueDb), juce::dontSendNotification);
}

void ReferenceDetailView::pushGainToParameter (double newValueDb)
{
    if (currentGainParam == nullptr)
        return;

    const auto& range = currentGainParam->getNormalisableRange();
    const float normalized = range.convertTo0to1 ((float) newValueDb);

    currentGainParam->beginChangeGesture();
    currentGainParam->setValueNotifyingHost (normalized);
    currentGainParam->endChangeGesture();

    gainValueLabel.setText (formatGainDb ((float) newValueDb), juce::dontSendNotification);
}

void ReferenceDetailView::updateFollowButton()
{
    if (currentFollowParam == nullptr)
    {
        followButton.setToggleState (false, juce::dontSendNotification);
        followButton.setButtonText ("Follow");
        updateLoopButtonEnabledState (false);
        return;
    }

    const bool followOn = currentFollowParam->getValue() >= 0.5f;

    followButton.setToggleState (followOn, juce::dontSendNotification);
    followButton.setButtonText (followOn ? "Following" : "Follow");

    updateLoopButtonEnabledState (followOn);
}

void ReferenceDetailView::updateLoopButtonEnabledState (bool followIsOn)
{
    loopButton.setEnabled (! followIsOn);

    if (followIsOn)
    {
        // Loop is disabled while Follow is active. Clear the toggle
        // state so a previously-engaged Loop button doesn't keep
        // showing red under the disabled dim. Re-enabled later, the
        // toggle state is re-synced to the slot's actual loopEnabled.
        loopButton.setToggleState (false, juce::dontSendNotification);
        loopButton.setTooltip ("Loop is disabled while Follow is active.");
    }
    else
    {
        loopButton.setTooltip ("");

        // Restore the toggle state from the slot — the slot's loop
        // flag may still be true from before Follow was engaged.
        if (! isNoSlotMode())
        {
            auto& slot = processor.getSlot (currentLogicalIndex);
            loopButton.setToggleState (slot.isLoopEnabled(),
                                       juce::dontSendNotification);
        }
    }
}

void ReferenceDetailView::toggleFollow()
{
    if (currentFollowParam == nullptr)
        return;

    const bool currentlyOn = currentFollowParam->getValue() >= 0.5f;
    const bool newValue = ! currentlyOn;

    currentFollowParam->beginChangeGesture();
    currentFollowParam->setValueNotifyingHost (newValue ? 1.0f : 0.0f);
    currentFollowParam->endChangeGesture();

    followButton.setToggleState (newValue, juce::dontSendNotification);
    followButton.setButtonText (newValue ? "Following" : "Follow");

    updateLoopButtonEnabledState (newValue);

    updateOffsetButtonState();
    updateOffsetTooltip();
    updateTimeDisplay();

    if (waveform != nullptr)
    {
        waveform->repaint();
    }

    repaint();
}

//==============================================================================

void ReferenceDetailView::onMatchButtonClicked()
{
    if (isNoSlotMode() || currentMatchParam == nullptr)
        return;

    if (isLearning)
    {
        cancelLearning();
        return;
    }

    const bool currentlyMatched = currentMatchParam->getValue() >= 0.5f;

    if (currentlyMatched)
    {
        setMatchEnabled (false);
        return;
    }

    const float currentTarget = processor.getMatchTargetLufs();
    const bool hasTarget = currentTarget > -69.5f;

    if (hasTarget)
    {
        setMatchEnabled (true);
    }
    else
    {
        learningAutoEngage = true;
        startLearning();
    }
}

void ReferenceDetailView::startLearning()
{
    isLearning = true;
    learningEndMs = juce::Time::getMillisecondCounterHiRes() + learningDurationMs;
    learningPulseStartMs = juce::Time::getMillisecondCounterHiRes();
    learningAccum = 0.0;
    learningSamples = 0;

    updateMatchButtonText();
    updateMatchButtonPulse();
    repaint();
}

void ReferenceDetailView::cancelLearning()
{
    if (! isLearning)
        return;

    isLearning = false;
    learningAccum = 0.0;
    learningSamples = 0;

    matchButton.setColour (juce::TextButton::buttonOnColourId, Theme::accentRed);

    updateMatchButtonText();
    repaint();
}

void ReferenceDetailView::finishLearningIfDone()
{
    if (! isLearning)
        return;

    const float dawLufs = processor.getDawLufsMeter().getShortTermLufs();

    if (dawLufs > -40.0f)
    {
        learningAccum += (double) dawLufs;
        learningSamples++;
    }

    if (juce::Time::getMillisecondCounterHiRes() < learningEndMs)
        return;

    isLearning = false;

    matchButton.setColour (juce::TextButton::buttonOnColourId, Theme::accentRed);

    if (learningSamples > 0)
    {
        const float avg = (float) (learningAccum / (double) learningSamples);
        processor.setMatchTargetLufs (avg);

        if (learningAutoEngage)
            setMatchEnabled (true);
    }
    else
    {
        updateMatchButtonText();
    }

    learningAccum = 0.0;
    learningSamples = 0;
    repaint();
}

void ReferenceDetailView::setMatchEnabled (bool shouldMatch)
{
    if (currentMatchParam == nullptr)
        return;

    currentMatchParam->beginChangeGesture();
    currentMatchParam->setValueNotifyingHost (shouldMatch ? 1.0f : 0.0f);
    currentMatchParam->endChangeGesture();

    updateMatchButtonText();
    repaint();
}

void ReferenceDetailView::updateMatchButtonText()
{
    if (isNoSlotMode() || currentMatchParam == nullptr)
    {
        matchButton.setButtonText ("Match");
        matchButton.setToggleState (false, juce::dontSendNotification);
        return;
    }

    if (isLearning)
    {
        matchButton.setButtonText ("Matching");
        matchButton.setToggleState (true, juce::dontSendNotification);
        return;
    }

    const bool matchOn = currentMatchParam->getValue() >= 0.5f;

    if (matchButton.getToggleState() != matchOn)
        matchButton.setToggleState (matchOn, juce::dontSendNotification);

    const float target = processor.getMatchTargetLufs();
    const bool hasTarget = target > -69.5f;

    if (! hasTarget)
    {
        matchButton.setButtonText ("Match");
        return;
    }

    if (! matchOn)
    {
        matchButton.setButtonText ("Match");
        return;
    }

    const float refLufs = processor.getSlot (currentLogicalIndex).getIntegratedLufs();

    if (refLufs <= -69.5f)
    {
        matchButton.setButtonText ("Match");
        return;
    }

    const float appliedGainDb = target - refLufs;

    matchButton.setButtonText ("Match " + formatGainDb (appliedGainDb));
}

void ReferenceDetailView::updateMatchButtonPulse()
{
    if (! isLearning)
        return;

    const double elapsedMs = juce::Time::getMillisecondCounterHiRes() - learningPulseStartMs;
    const double phase = elapsedMs / 1000.0 * juce::MathConstants<double>::twoPi * pulseHz;
    const float  t = (float) ((std::sin (phase) + 1.0) * 0.5);
    const float  brightness = 0.55f + 0.45f * t;

    const auto pulsed = Theme::accentRed.withMultipliedBrightness (brightness);
    matchButton.setColour (juce::TextButton::buttonOnColourId, pulsed);
}

void ReferenceDetailView::updateSyncButtonPulse()
{
    // Same pulse as the Match button, but drives the Sync button while
    // auto-sync is capturing / correlating.
    const double elapsedMs = juce::Time::getMillisecondCounterHiRes() - syncPulseStartMs;
    const double phase = elapsedMs / 1000.0 * juce::MathConstants<double>::twoPi * pulseHz;
    const float  t = (float) ((std::sin (phase) + 1.0) * 0.5);
    const float  brightness = 0.55f + 0.45f * t;

    const auto pulsed = Theme::accentRed.withMultipliedBrightness (brightness);
    offsetButton.setColour (juce::TextButton::buttonOnColourId, pulsed);
}

//==============================================================================

static juce::String formatOffsetSeconds (float seconds)
{
    const float absV = std::abs (seconds);
    const juce::String sign = (seconds < 0.0f) ? "-" : "+";

    if (absV < 60.0f)
        return sign + juce::String (absV, 2);

    const int totalSeconds = (int) absV;
    const int minutes      = totalSeconds / 60;
    const int secs         = totalSeconds % 60;
    const int hundredths   = (int) std::round ((absV - (float) totalSeconds) * 100.0f);

    int h = juce::jlimit (0, 99, hundredths);

    return sign
         + juce::String (minutes)
         + ":" + juce::String (secs).paddedLeft ('0', 2)
         + "." + juce::String (h).paddedLeft ('0', 2);
}

juce::RangedAudioParameter* ReferenceDetailView::activeOffsetParam() const noexcept
{
    return processor.isAutoSyncMode() ? currentOffsetParam : currentManualOffsetParam;
}

void ReferenceDetailView::onOffsetButtonClicked()
{
    if (isNoSlotMode() || currentOffsetParam == nullptr || currentFollowParam == nullptr)
        return;

    if (currentFollowParam->getValue() < 0.5f)
        return;

    const bool autoMode = processor.apvts.getParameter ("auto_sync")->getValue() >= 0.5f;

    if (autoMode)
    {
        // Kick off the auto-sync capture. The processor will run the
        // correlator once the capture fills; the offset is written into
        // follow_offset_<slot> directly by the processor.
        syncPulseStartMs = juce::Time::getMillisecondCounterHiRes();
        processor.startAutoSync();
        return;
    }

    // Manual mode — existing behaviour.
    const double dawSeconds = processor.getLastKnownDawSeconds();

    if (dawSeconds < 0.0)
        return;

    const double clamped = juce::jlimit (-120.0, 120.0, dawSeconds);

    if (currentManualOffsetParam == nullptr)
        return;

    const auto& range = currentManualOffsetParam->getNormalisableRange();
    const float normalized = range.convertTo0to1 ((float) clamped);

    currentManualOffsetParam->beginChangeGesture();
    currentManualOffsetParam->setValueNotifyingHost (normalized);
    currentManualOffsetParam->endChangeGesture();

    updateOffsetButtonState();
    updateOffsetTooltip();
}

void ReferenceDetailView::onOffsetButtonDoubleClicked()
{
    auto* offsetParam = activeOffsetParam();

    if (isNoSlotMode() || offsetParam == nullptr)
        return;

    const auto& range = offsetParam->getNormalisableRange();
    const float normalized = range.convertTo0to1 (0.0f);

    offsetParam->beginChangeGesture();
    offsetParam->setValueNotifyingHost (normalized);
    offsetParam->endChangeGesture();

    updateOffsetButtonState();
    updateOffsetTooltip();
}

void ReferenceDetailView::updateOffsetButtonState()
{
    auto* offsetParam = activeOffsetParam();

    if (isNoSlotMode() || currentFollowParam == nullptr || offsetParam == nullptr)
    {
        offsetButton.setEnabled (false);
        offsetButton.setToggleState (false, juce::dontSendNotification);
        offsetButton.setButtonText ("Sync");
        return;
    }

    // Reset the pulse colour so a finished auto-sync leaves the button in
    // the standard engaged/neutral red, not the last pulsed shade.
    offsetButton.setColour (juce::TextButton::buttonOnColourId, Theme::accentRed);

    const bool followOn = currentFollowParam->getValue() >= 0.5f;
    const bool positionKnown = processor.getLastKnownDawSeconds() >= 0.0;

    const bool enabled = followOn && positionKnown;
    offsetButton.setEnabled (enabled);

    const auto& range = offsetParam->getNormalisableRange();
    const float offsetSec = range.convertFrom0to1 (offsetParam->getValue());

    // Only show the "engaged" (red) state when the button is enabled.
    // A disabled Offset button is a grey unavailable control — showing
    // it red while the user can't interact with it leaves a red tint
    // under the disabled dim that reads as "still active".
    const bool engaged = enabled && (std::abs (offsetSec) >= 0.05f);

    offsetButton.setToggleState (engaged, juce::dontSendNotification);

    offsetButton.setButtonText (engaged
        ? "Sync " + formatOffsetSeconds (offsetSec) + " s"
        : "Sync");

    // Repaint the parent so the button's shadow updates (an engaged button
    // casts a red glow; without this, that glow can linger after switching
    // A/M or after a sync finishes).
    repaint();
}

void ReferenceDetailView::updateOffsetTooltip()
{
    auto* offsetParam = activeOffsetParam();

    if (isNoSlotMode() || currentFollowParam == nullptr || offsetParam == nullptr)
    {
        offsetButton.setTooltip ("Enable Follow (Sync) first to set an offset.");
        return;
    }

    const bool followOn = currentFollowParam->getValue() >= 0.5f;

    if (! followOn)
    {
        offsetButton.setTooltip ("Enable Follow (Sync) first to set an offset.");
        return;
    }

    const auto& range = offsetParam->getNormalisableRange();
    const float offsetSec = range.convertFrom0to1 (offsetParam->getValue());

    const juce::String action = processor.isAutoSyncMode()
        ? "Click to auto-correlate against the reference."
        : "Click to capture the current DAW transport position.";

    offsetButton.setTooltip ("Sync set to: " + formatOffsetSeconds (offsetSec) + " s\n"
                             + action + "\n"
                             "Double-click to reset to 0.");
}

//==============================================================================

void ReferenceDetailView::refresh()
{
    // Any committed change to the slot invalidates the in-progress preview.
    // During a drag, refresh() isn't called (the waveform only commits on
    // mouse-up), so this only fires after a commit has already landed.
    previewLoopStart = -1.0f;
    previewLoopEnd   = -1.0f;

    const bool noSlots = isNoSlotMode();

    titleLabel.setVisible (true);
    fileLabel.setVisible (true);
    replaceButton.setVisible (! noSlots);
    loopButton.setVisible (! noSlots);
    followButton.setVisible (! noSlots);
    autoSyncButton.setVisible (! noSlots);
    matchButton.setVisible (! noSlots);
    offsetButton.setVisible (! noSlots);
    gainLabel.setVisible (! noSlots);
    gainValueLabel.setVisible (! noSlots);
    gainSlider.setVisible (! noSlots);
    playheadTimeLabel.setVisible (! noSlots);
    timeSeparatorLabel.setVisible (! noSlots);

    if (waveform != nullptr)
        waveform->setVisible (! noSlots);

    if (noSlots)
    {
        titleLabel.setText ("No reference - click + to add",
                            juce::dontSendNotification);
        fileLabel.setText ("", juce::dontSendNotification);
        statusText = "";
        resized();
        repaint();
        return;
    }

    auto& slot = processor.getSlot (currentLogicalIndex);

    titleLabel.setText ("REF " + juce::String (currentLogicalIndex + 1),
                        juce::dontSendNotification);
    fileLabel.setText (slot.getStatusText(), juce::dontSendNotification);

    // Amber file label for missing files so the problem stands out.
    fileLabel.setColour (juce::Label::textColourId,
                         slot.isMissingFile() ? Theme::warningAmber
                                              : Theme::greyLight);

    updateReplaceButtonLabel();

    const bool isLooping = slot.isLoopEnabled();
    if (loopButton.getToggleState() != isLooping)
        loopButton.setToggleState (isLooping, juce::dontSendNotification);

    updateFollowButton();

    updateMatchButtonText();
    updateOffsetButtonState();
    updateOffsetTooltip();

    updateGainFromParameter();
    updateTimeDisplay();

    resized();
    repaint();
}

//==============================================================================

void ReferenceDetailView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    // Raised panel, matching the filter bar. The fill brightens slightly
    // when a file is being dragged over the view.
    const auto fillColour = draggingOver ? Theme::surfaceHover
                                         : Theme::surfaceRaised;

    auto* lf = dynamic_cast<ReferenceMaxLookAndFeel*> (&getLookAndFeel());

    // Draw the panel background, top highlight, and outer border.
    if (lf != nullptr)
        lf->drawPanel (g, bounds, fillColour);
    else
    {
        g.setColour (fillColour);
        g.fillRoundedRectangle (bounds, Radius::panel);
    }

        // Draw shadows for the child buttons. Disabled buttons are drawn
    // recessed, so they don't cast a shadow.
    if (lf != nullptr)
    {
        const auto drawShadow = [&] (juce::Component& c)
        {
            if (! c.isVisible() || ! c.isEnabled())
                return;

            if (auto* button = dynamic_cast<juce::Button*> (&c))
            {
                if (button->getToggleState())
                {
                    lf->drawActiveControlShadow (g, c.getBounds().toFloat());
                    return;
                }
            }

            lf->drawControlShadow (g, c.getBounds().toFloat());
        };

        drawShadow (replaceButton);
        drawShadow (loopButton);
        drawShadow (followButton);
        drawShadow (offsetButton);
        drawShadow (matchButton);
        drawShadow (addButton);
    }


    if (! isNoSlotMode() && statusText.isNotEmpty())
    {
        g.setColour (statusTextColour);
        g.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterBold()).withHeight ((Typography::bodySize + 0.5f) * currentScale)));
        g.drawText (statusText,
                    statusRect,
                    juce::Justification::centredLeft,
                    false);
    }

        // A short horizontal dash between the Auto/Manual toggle and the
    // Sync button so the pair reads as "mode → action" (A/M feeds Sync).
    {
        const auto a = autoSyncButton.getBounds().toFloat();
        const auto s = offsetButton.getBounds().toFloat();

        const float gapW    = s.getX() - a.getRight();
        const float centreY = a.getCentreY();
        const float dashW   = juce::jmax (2.0f, juce::jmin (gapW - 2.0f, 6.0f * currentScale));
        const float dashX   = a.getRight() + (gapW - dashW) * 0.5f;

        g.setColour (Theme::greyMid);
        g.drawLine (dashX, centreY, dashX + dashW, centreY, 2.0f);
    }
}

void ReferenceDetailView::paintOverChildren (juce::Graphics& g)
{
    auto* lf = dynamic_cast<ReferenceMaxLookAndFeel*> (&getLookAndFeel());
    if (lf == nullptr)
        return;

    // Gain slider glow — drawn here, after the children, so the glow
    // sits over the slider's own fill rather than being covered by it.
            const float hoverAlpha = juce::jlimit (0.0f, 1.0f,
            (float) gainSlider.getProperties().getWithDefault ("hoverAlpha", 0.0f));

        if (hoverAlpha > 0.0f)
        {
            const auto wellX = (float) gainSlider.getProperties().getWithDefault ("wellX", 0.0f);
            const auto wellY = (float) gainSlider.getProperties().getWithDefault ("wellY", 0.0f);
            const auto wellH = (float) gainSlider.getProperties().getWithDefault ("wellH", 0.0f);
            const auto fillRight = (float) gainSlider.getProperties().getWithDefault ("fillRightX", 0.0f);

            // Translate from slider-local to detail-view coordinates.
            const auto offset = gainSlider.getPosition();
            const float ox = (float) offset.x;
            const float oy = (float) offset.y;

            juce::Rectangle<float> fillBounds (
                ox + wellX,
                oy + wellY,
                juce::jmax (0.0f, fillRight - wellX),
                wellH);

            if (fillBounds.getWidth() > 0.5f)
            {
                juce::Path glowPath;
                glowPath.addRoundedRectangle (fillBounds, Radius::control);

                juce::DropShadow glow (
                    Theme::accentRedBright.withAlpha (0.75f * hoverAlpha),
                    12,
                    { 0, 0 });
                glow.drawForPath (g, glowPath);
            }
        }
}

void ReferenceDetailView::setScale (float newScale)
{
    if (juce::approximatelyEqual (currentScale, newScale))
        return;

    currentScale = newScale;

    const auto bold    = ReferenceMaxLookAndFeel::getInterBold();
    const auto regular = ReferenceMaxLookAndFeel::getInterRegular();

    titleLabel.setFont (juce::Font (juce::FontOptions (bold).withHeight (16.0f * currentScale)));
    fileLabel.setFont  (juce::Font (juce::FontOptions (regular).withHeight (15.0f * currentScale)));
    playheadTimeLabel.setFont (juce::Font (juce::FontOptions (bold).withHeight (14.0f * currentScale)));
    timeSeparatorLabel.setFont (juce::Font (juce::FontOptions (regular).withHeight (16.0f * currentScale)));
    gainLabel.setFont (juce::Font (juce::FontOptions (bold).withHeight (13.0f * currentScale)));
    gainValueLabel.setFont (juce::Font (juce::FontOptions (bold).withHeight (13.0f * currentScale)));

    if (waveform != nullptr)
        waveform->setScale (currentScale);

    resized();
    repaint();
}

void ReferenceDetailView::resized()
{
    const float s = currentScale;

    auto bounds = getLocalBounds().reduced (juce::roundToInt (10.0f * s),
                                            juce::roundToInt (6.0f * s));

    auto header = bounds.removeFromTop (juce::roundToInt (30.0f * s));

    const bool noSlots = isNoSlotMode();

    if (noSlots)
    {
        const int addButtonWidth = juce::roundToInt (78.0f * s);
        addButton.setBounds (header.removeFromRight (addButtonWidth).reduced (0, juce::roundToInt (2.0f * s)));

        titleLabel.setBounds (header);
        fileLabel.setBounds ({});
        return;
    }
    else
    {
        const int addButtonWidth     = juce::roundToInt (78.0f * s);
        const int replaceButtonWidth = juce::roundToInt (78.0f * s);

        addButton.setBounds (header.removeFromRight (addButtonWidth).reduced (0, juce::roundToInt (2.0f * s)));
        header.removeFromRight (juce::roundToInt (6.0f * s));
        replaceButton.setBounds (header.removeFromRight (replaceButtonWidth).reduced (0, juce::roundToInt (2.0f * s)));

        titleLabel.setBounds (header.removeFromLeft (juce::roundToInt (56.0f * s)));
        header.removeFromLeft (juce::roundToInt (6.0f * s));

        fileLabel.setBounds (header);
    }

    bounds.removeFromTop (juce::roundToInt (4.0f * s));

    // Row of controls (Loop / Follow / Offset / status / Match / gain); its
    // height lives in controlRowHeight (ReferenceDetailView.h) and whatever
    // it does not use goes to the waveform above it.
    const int timeRowHeight = juce::roundToInt (controlRowHeight * s);
    auto timeRow = bounds.removeFromBottom (timeRowHeight);

    bounds.removeFromBottom (juce::roundToInt (6.0f * s));

    if (waveform != nullptr)
        waveform->setBounds (bounds);

    const int playheadWidth   = juce::roundToInt (44.0f * s);
    const int loopButtonW     = juce::roundToInt (92.0f * s);
    const int followButtonW   = juce::roundToInt (92.0f * s);
    const int autoSyncButtonW = juce::roundToInt (26.0f * s);   // small toggle
    const int offsetButtonW   = juce::roundToInt (92.0f * s);
    const int statusWidth     = juce::roundToInt (200.0f * s);
    const int statusLeftPad   = juce::roundToInt (12.0f * s);
    const int matchButtonW    = juce::roundToInt (95.0f * s);
    const int gainLabelW      = juce::roundToInt (34.0f * s);
    const int gainSliderW     = juce::roundToInt (105.0f * s);
    const int gainValueW      = juce::roundToInt (62.0f * s);
    const int tightGap        = juce::roundToInt (4.0f * s);
    const int normalGap       = juce::roundToInt (6.0f * s);
    const int gainLabelPad    = juce::roundToInt (4.0f * s);

    const int rowY = timeRow.getY() + juce::roundToInt (controlRowInset * s);
    const int rowH = timeRow.getHeight() - juce::roundToInt (controlRowInset * 2.0f * s);

    int rx = timeRow.getRight();

    rx -= gainValueW;
    gainValueLabel.setBounds (rx, rowY, gainValueW, rowH);

    rx -= normalGap + gainSliderW;
    gainSlider.setBounds (rx - juce::roundToInt (4.0f * s), rowY - juce::roundToInt (4.0f * s),
                          gainSliderW + juce::roundToInt (8.0f * s), rowH + juce::roundToInt (6.0f * s));

    rx -= normalGap + gainLabelW + gainLabelPad;
    gainLabel.setBounds (rx + gainLabelPad, rowY, gainLabelW, rowH);

    rx -= tightGap + matchButtonW;
    matchButton.setBounds (rx, rowY, matchButtonW, rowH);

    int lx = timeRow.getX();

    playheadTimeLabel.setBounds (lx + juce::roundToInt (2.0f * s), rowY, playheadWidth - juce::roundToInt (4.0f * s), rowH);
    lx += playheadWidth + normalGap;

    followButton.setBounds (lx, rowY, followButtonW, rowH);
    lx += followButtonW + normalGap;

    // Small A/M toggle sits immediately to the left of the Sync button,
    // with a small gap; the dash drawn in paint() connects them so the
    // pair reads as "mode → action".
    autoSyncButton.setBounds (lx, rowY, autoSyncButtonW, rowH);
    lx += autoSyncButtonW + juce::roundToInt (9.0f * s);


    offsetButton.setBounds (lx, rowY, offsetButtonW, rowH);
    lx += offsetButtonW + normalGap;

    loopButton.setBounds (lx, rowY, loopButtonW, rowH);
    lx += loopButtonW;

    lx += statusLeftPad;
    statusRect = juce::Rectangle<int> (lx, rowY, statusWidth, rowH);
}
//==============================================================================

void ReferenceDetailView::timerCallback()
{
    if (! isNoSlotMode())
    {
        finishLearningIfDone();
        updateMatchButtonPulse();
        updateTimeDisplay();
        updateMatchButtonText();
    }

    if (auto* parent = getParentComponent())
    {
        if (auto* grid = dynamic_cast<SlotGrid*>(parent))
            grid->refresh();
    }

    // Poll for auto-sync completion. The processor's capture runs on the
    // audio thread; when it finishes, we run the correlator here on the
    // message thread and write the resulting offset.
    if (! processor.getAutoSyncCaptureActive())
        processor.finishAutoSync (processor.getAutoSyncCaptureSampleRate());

    // The Sync button stays in its "calculating" state (pulsing red) for
    // the whole capture + correlate window, then reverts to the normal
    // Sync / Sync +X.XX s display once the job finishes.
    const bool autoSyncRunning = processor.getAutoSyncCaptureActive()
                              || processor.getAutoSyncJobInFlight();

    if (autoSyncRunning)
    {
        // Count down the capture window in whole seconds, then hold "1"
        // through the brief correlation that follows.
        const double captureSeconds = processor.getAutoSyncCaptureSeconds();
        const double elapsed = (juce::Time::getMillisecondCounterHiRes() - syncPulseStartMs) / 1000.0;
        const int remaining = juce::jmax (1, (int) std::ceil (captureSeconds - elapsed));

        offsetButton.setButtonText ("Syncing " + juce::String (remaining));
        offsetButton.setToggleState (true, juce::dontSendNotification);
        updateSyncButtonPulse();
    }
    else if (! isNoSlotMode())
    {
        updateOffsetButtonState();
    }
}

void ReferenceDetailView::updateTimeDisplay()
{
    if (isNoSlotMode())
        return;

    auto& slot = processor.getSlot (currentLogicalIndex);

    if (! slot.isLoaded())
    {
        playheadTimeLabel.setText ("--:--", juce::dontSendNotification);
        statusText = "";
        statusTextColour = Theme::textPrimary;
        return;
    }

    const double length = slot.getLengthSeconds();
    if (length <= 0.0)
    {
        playheadTimeLabel.setText ("--:--", juce::dontSendNotification);
        statusText = "";
        statusTextColour = Theme::textPrimary;
        return;
    }

    const double currentTime = slot.getNormalizedPosition() * length;
    playheadTimeLabel.setText (TimeFormat::mmSs (currentTime),
                               juce::dontSendNotification);

    // Use the in-progress preview values if a drag is active, otherwise
    // the committed loop values.
    const bool previewing = (previewLoopStart >= 0.0f && previewLoopEnd >= 0.0f);

    if (previewing || slot.isLoopEnabled())
    {
        const float startNorm = previewing ? previewLoopStart : slot.getLoopStartNormalized();
        const float endNorm   = previewing ? previewLoopEnd   : slot.getLoopEndNormalized();

        const double loopStart = (double) startNorm * length;
        const double loopEnd   = (double) endNorm   * length;

        statusText = "In: " + TimeFormat::mmSsTenths (loopStart)
                   + "   Out: " + TimeFormat::mmSsTenths (loopEnd);
        statusTextColour = Theme::greyLight;
    }
    else
    {
        statusText = "Total: " + TimeFormat::mmSs (length);
        statusTextColour = Theme::textPrimary;
    }
}

//==============================================================================

void ReferenceDetailView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refresh();
}

void ReferenceDetailView::parameterChanged (const juce::String& id, float)
{
    if (id == "auto_sync")
    {
        if (auto* p = processor.apvts.getParameter ("auto_sync"))
        {
            const bool autoOn = p->getValue() >= 0.5f;
            autoSyncButton.setButtonText (autoOn ? "A" : "M");
        }

        // The Sync button reflects the *active* mode's offset, so refresh
        // its label/state when A/M is toggled.
        updateOffsetButtonState();
        updateOffsetTooltip();
    }
}

//==============================================================================

bool ReferenceDetailView::isInterestedInFileDrag (const juce::StringArray& files)
{
    return ! isNoSlotMode() && AudioFileSupport::containsSupportedFile (files);
}

void ReferenceDetailView::fileDragEnter (const juce::StringArray&, int, int)
{
    draggingOver = true;
    repaint();
}

void ReferenceDetailView::fileDragExit (const juce::StringArray&)
{
    draggingOver = false;
    repaint();
}

void ReferenceDetailView::filesDropped (const juce::StringArray& files, int, int)
{
    draggingOver = false;
    repaint();

    if (isNoSlotMode())
        return;

    juce::Array<juce::File> fileArray;

    for (const auto& path : files)
    {
        const juce::File file (path);

        if (AudioFileSupport::isSupportedFile (file))
            fileArray.add (file);
    }

    loadFilesIntoSlots (fileArray, currentLogicalIndex);
}

//==============================================================================

void ReferenceDetailView::openFileChooser()
{
    if (isNoSlotMode())
        return;

    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<ReferenceDetailView> (this)]
    {
        if (safe == nullptr || safe->isNoSlotMode())
            return;

        // If the slot has a recorded missing path, start the chooser
        // there so the user can quickly re-pick the same file.
        juce::File startLocation;

        {
            auto& slot = safe->processor.getSlot (safe->currentLogicalIndex);
            const auto missing = slot.getMissingFilePath();

            if (missing != juce::File())
            {
                const auto folder = missing.getParentDirectory();

                if (folder.isDirectory())
                    startLocation = folder;
            }
        }

        safe->chooser = std::make_unique<juce::FileChooser> (
            "Load reference audio",
            startLocation,
            AudioFileSupport::fileChooserWildcard());

        const auto flags = juce::FileBrowserComponent::openMode
                         | juce::FileBrowserComponent::canSelectFiles
                         | juce::FileBrowserComponent::canSelectMultipleItems;

        const int startSlot = safe->currentLogicalIndex;

        safe->chooser->launchAsync (flags, [safe, startSlot] (const juce::FileChooser& fc)
        {
            if (safe == nullptr)
                return;

            const auto results = fc.getResults();

            if (results.isEmpty())
                return;

            safe->loadFilesIntoSlots (results, startSlot);
        });
    });
}

void ReferenceDetailView::loadFilesIntoSlots (const juce::Array<juce::File>& files,
                                              int startLogicalSlot)
{
    if (files.isEmpty())
        return;

    const int maxSlots = ReferenceMaxAudioProcessor::maxReferenceSlots;
    const int currentVisible = processor.getNumVisibleSlots();

    // Ordered list of target slot indices:
    //   1. The current slot (where the user clicked Load).
    //   2. Any other currently-visible, empty slots.
    //   3. New slots created as needed.
    std::vector<int> targetSlots;
    targetSlots.push_back (startLogicalSlot);

    for (int i = 0; i < currentVisible; ++i)
    {
        if (i == startLogicalSlot)
            continue;

        auto& slot = processor.getSlot (i);

        if (! slot.isLoaded() && ! slot.isLoading() && ! slot.isMissingFile())
            targetSlots.push_back (i);
    }

    size_t targetIndex = 0;

    for (const auto& file : files)
    {
        if (! AudioFileSupport::isSupportedFile (file))
            continue;

        if (targetIndex >= targetSlots.size())
        {
            const int currentlyVisible = processor.getNumVisibleSlots();

            if (currentlyVisible >= maxSlots)
                break;

            processor.addSlot();
            targetSlots.push_back (currentlyVisible);
        }

        if (targetIndex >= targetSlots.size())
            break;

        const int slotIndex = targetSlots[targetIndex];

        processor.resetSlotForNewFile (slotIndex);
        processor.getSlot (slotIndex).loadFileAsync (file);

        ++targetIndex;
    }

    // The editor picks up all subsequent changes automatically:
    //   - addSlot() fires the num_visible_slots parameter, which the
    //     editor listens to and responds to by refreshing the grid.
    //   - Each loadFileAsync() sends a change message from its slot,
    //     which the editor also listens for.
    // Nothing more to do here.
}

void ReferenceDetailView::openChooserForCurrentSlot()
{
    openFileChooser();
}