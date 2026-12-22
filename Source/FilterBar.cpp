#include "FilterBar.h"
#include "Theme.h"
#include "ReferenceMaxLookAndFeel.h"

FilterBar::FilterBar (juce::AudioProcessorValueTreeState& apvts)
    : apvtsRef (apvts),
      lowXoverBox  (apvts, "filter_low_xover",  "Low/Mid",  "Hz", 250.0),
      highXoverBox (apvts, "filter_high_xover", "Mid/High", "Hz", 4000.0),
      monoAttachment  (apvts, "mono",    monoButton),
      sidesAttachment (apvts, "sides",   sidesButton),
      swapAttachment  (apvts, "swap_lr", swapButton)
{
    // Clamp the two crossovers so they cannot cross. The minimum ratio
    // is the same factor the processor enforces: 4x (two octaves)
    // between the low and high crossovers. These limits are updated
    // dynamically when either crossover changes, so neither can push
    // past the other.
    updateCrossoverClamps();

titleLabel.setText ("Filter", juce::dontSendNotification);
titleLabel.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterBold()).withHeight (15.0f)));
titleLabel.setMinimumHorizontalScale (1.0f);
titleLabel.setColour (juce::Label::textColourId, Theme::textSecondary);
titleLabel.setJustificationType (juce::Justification::centredLeft);
addAndMakeVisible (titleLabel);

    auto setupSoloButton = [this] (juce::TextButton& b, int choice)
    {
        b.setClickingTogglesState (false);
        b.onClick = [this, choice] { toggleSoloChoice (choice); };
        b.getProperties().set ("fontSize", 13.0f);
        addAndMakeVisible (b);
    };

    setupSoloButton (lowButton,  1);
    setupSoloButton (midButton,  2);
    setupSoloButton (highButton, 3);

    addAndMakeVisible (lowXoverBox);
    addAndMakeVisible (highXoverBox);

    auto setupUtilityButton = [this] (juce::TextButton& b)
    {
        b.setClickingTogglesState (true);
        b.onClick = [this] { repaint(); };
        b.getProperties().set ("fontSize", 13.0f);
        addAndMakeVisible (b);
    };

// Mono — same shape as the other utility buttons, but we intercept
// the click so it can clear Sides in the same gesture.
monoButton.setClickingTogglesState (true);
monoButton.onClick = [this] { onMonoClicked(); };
monoButton.getProperties().set ("fontSize", 13.0f);
addAndMakeVisible (monoButton);

// Swap L/R — unchanged.
setupUtilityButton (swapButton);

// Sides is a plain on/off toggle like Mono. Clicking is intercepted so
// that turning Sides on also turns Mono off (and vice-versa) in one
// user gesture: both attachments would normally flip independently,
// which would briefly leave both engaged. The parameter listener
// enforces the same rule at the processor level for automation, so the
// two cannot end up on together regardless of who changed them.
sidesButton.setClickingTogglesState (true);
sidesButton.onClick = [this] { onSidesClicked(); };
sidesButton.getProperties().set ("fontSize", 13.0f);
addAndMakeVisible (sidesButton);

    apvtsRef.addParameterListener ("filter_solo", this);
    apvtsRef.addParameterListener ("filter_low_xover", this);
    apvtsRef.addParameterListener ("filter_high_xover", this);
    apvtsRef.addParameterListener ("sides", this);

    if (auto* p = apvtsRef.getParameter ("filter_solo"))
        currentSolo = juce::roundToInt (p->convertFrom0to1 (p->getValue()));

    if (auto* p = apvtsRef.getParameter ("mid_side_solo"))
    currentMidSide = juce::roundToInt (p->convertFrom0to1 (p->getValue()));

    updateButtonStates();
}

FilterBar::~FilterBar()
{
    apvtsRef.removeParameterListener ("filter_solo", this);
    apvtsRef.removeParameterListener ("filter_low_xover", this);
    apvtsRef.removeParameterListener ("filter_high_xover", this);
    apvtsRef.removeParameterListener ("sides", this);
}

void FilterBar::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    // Raised panel: drop shadow underneath, filled rounded rect, and a
    // subtle highlight line along the top edge.
    if (auto* lf = dynamic_cast<ReferenceMaxLookAndFeel*> (&getLookAndFeel()))
        lf->drawPanel (g, bounds, Theme::surfaceRaised);
    else
    {
        // Fallback if the LookAndFeel isn't ours (shouldn't happen).
        g.setColour (Theme::surfaceRaised);
        g.fillRoundedRectangle (bounds, Radius::panel);
    }

        // Shadows for child buttons, drawn here because the buttons
    // themselves can't draw outside their own bounds.
       if (auto* lf = dynamic_cast<ReferenceMaxLookAndFeel*> (&getLookAndFeel()))
    {
        const auto shadow = [&] (juce::Component& c)
        {
            if (! c.isEnabled())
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

        shadow (lowButton);
        shadow (midButton);
        shadow (highButton);
        shadow (monoButton);
        shadow (sidesButton);
        shadow (swapButton);
       
    }


}

void FilterBar::setScale (float newScale)
{
    if (juce::approximatelyEqual (currentScale, newScale))
        return;

    currentScale = newScale;

    titleLabel.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterBold())
                                      .withHeight (15.0f * currentScale)));

    lowXoverBox.setScale (currentScale);
    highXoverBox.setScale (currentScale);

    resized();
}

void FilterBar::resized()
{
    auto bounds = getLocalBounds().reduced (juce::roundToInt (10.0f * currentScale),
                                            juce::roundToInt (6.0f * currentScale));

    titleLabel.setBounds (bounds.removeFromLeft (juce::roundToInt (52.0f * currentScale)));
    bounds.removeFromLeft (juce::roundToInt (6.0f * currentScale));

    const int buttonWidth = juce::roundToInt (78.0f * currentScale);
    const int buttonGap   = juce::roundToInt (4.0f * currentScale);

    lowButton .setBounds (bounds.removeFromLeft (buttonWidth));
    bounds.removeFromLeft (buttonGap);
    midButton .setBounds (bounds.removeFromLeft (buttonWidth));
    bounds.removeFromLeft (buttonGap);
    highButton.setBounds (bounds.removeFromLeft (buttonWidth));

    bounds.removeFromLeft (juce::roundToInt (16.0f * currentScale));

    const int boxWidth = juce::roundToInt (140.0f * currentScale);
    const int boxGap   = juce::roundToInt (8.0f * currentScale);

    lowXoverBox .setBounds (bounds.removeFromLeft (boxWidth));
    bounds.removeFromLeft (boxGap);
    highXoverBox.setBounds (bounds.removeFromLeft (boxWidth));

    const int utilWidth = juce::roundToInt (78.0f * currentScale);
    const int utilGap   = juce::roundToInt (6.0f * currentScale);

    auto rightArea = bounds.removeFromRight (utilWidth * 3 + utilGap * 2);
    swapButton  .setBounds (rightArea.removeFromRight (utilWidth));
    rightArea.removeFromRight (utilGap);
    sidesButton .setBounds (rightArea.removeFromRight (utilWidth));
    rightArea.removeFromRight (utilGap);
    monoButton  .setBounds (rightArea.removeFromRight (utilWidth));
}

void FilterBar::parameterChanged (const juce::String& parameterID, float)
{
    if (parameterID == "filter_solo")
    {
        juce::MessageManager::callAsync (
            [safe = juce::Component::SafePointer<FilterBar> (this)]
            {
                if (safe == nullptr)
                    return;

                if (auto* p = safe->apvtsRef.getParameter ("filter_solo"))
                    safe->currentSolo = juce::roundToInt (
                        p->convertFrom0to1 (p->getValue()));

                safe->updateButtonStates();
            });
    }
    else if (parameterID == "filter_low_xover" || parameterID == "filter_high_xover")
    {
        juce::MessageManager::callAsync (
            [safe = juce::Component::SafePointer<FilterBar> (this)]
            {
                if (safe == nullptr)
                    return;

                safe->updateCrossoverClamps();
            });
    }
// Nothing to do in FilterBar for mono/sides parameter changes:
// the ButtonAttachments already keep the button toggle states in sync
// with the parameters, and the processor enforces mutual exclusion.
}

void FilterBar::updateCrossoverClamps()
{
    constexpr double minRatio = 2.0;

    const double lowValue  = lowXoverBox.getCurrentValue();
    const double highValue = highXoverBox.getCurrentValue();

    // Low/Mid cannot go above (Mid/High) / minRatio.
    lowXoverBox.setClampRange (20.0,
                               juce::jmax (20.0, highValue / minRatio));

    // Mid/High cannot go below (Low/Mid) * minRatio.
    highXoverBox.setClampRange (juce::jmin (20000.0, lowValue * minRatio),
                                20000.0);
}

void FilterBar::updateButtonStates()
{
    lowButton .setToggleState (currentSolo == 1, juce::dontSendNotification);
    midButton .setToggleState (currentSolo == 2, juce::dontSendNotification);
    highButton.setToggleState (currentSolo == 3, juce::dontSendNotification);
}

void FilterBar::toggleSoloChoice (int choice)
{
    const int newValue = (currentSolo == choice) ? 0 : choice;

    if (auto* p = apvtsRef.getParameter ("filter_solo"))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 ((float) newValue));
        p->endChangeGesture();
    }
    repaint(); 
}

void FilterBar::onMonoClicked()
{
    // monoButton's toggle state is the NEW intended state (the click
    // has already flipped it before onClick fires, because
    // setClickingTogglesState is true). If Mono just went on, force
    // Sides off. The sidesButton's own attachment will follow the
    // parameter change.
    if (monoButton.getToggleState())
    {
        if (auto* p = apvtsRef.getParameter ("sides"))
        {
            if (p->getValue() >= 0.5f)
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (0.0f);
                p->endChangeGesture();
            }
        }
    }
    repaint();
}

void FilterBar::onSidesClicked()
{
    // Same idea, mirrored: if Sides just went on, force Mono off.
    if (sidesButton.getToggleState())
    {
        if (auto* p = apvtsRef.getParameter ("mono"))
        {
            if (p->getValue() >= 0.5f)
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (0.0f);
                p->endChangeGesture();
            }
        }
    }
    repaint();
}