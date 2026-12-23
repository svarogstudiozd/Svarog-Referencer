#include "SlotTile.h"
#include "Theme.h"
#include "ReferenceMaxLookAndFeel.h"

//==============================================================================
// Nested custom × button - self-contained hover handling.
//==============================================================================

class SlotTile::DeleteButton : public juce::Component
{
public:
    DeleteButton()
    {
        setInterceptsMouseClicks (true, false);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    std::function<void()> onClick;

    void paint (juce::Graphics& g) override
    {
        const auto colour = hovered ? Theme::greyLight : Theme::textSecondary;

        g.setColour (colour);
        g.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterBold()).withHeight (16.0f * scale)));

        g.drawFittedText (juce::String::charToString ((juce::juce_wchar) 0x00D7),
                          getLocalBounds(),
                          juce::Justification::centred,
                          1);
    }

    void mouseEnter (const juce::MouseEvent&) override
    {
        hovered = true;
        repaint();
    }

    void setScale (float newScale) { scale = newScale; repaint(); }

    void mouseExit (const juce::MouseEvent&) override
    {
        hovered = false;
        repaint();
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        if (onClick != nullptr)
            onClick();
    }

private:
    float scale = 1.0f;
    bool hovered = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeleteButton)
};

//==============================================================================
// SlotTile
//==============================================================================

SlotTile::SlotTile (int logicalIndex)
    : logical (logicalIndex)
{
    setInterceptsMouseClicks (true, true);

    deleteButton = std::make_unique<DeleteButton>();
    deleteButton->onClick = [this]
    {
        if (onDeleted != nullptr)
            onDeleted (logical);
    };
    addAndMakeVisible (*deleteButton);
}

SlotTile::~SlotTile() = default;

//==============================================================================

void SlotTile::setScale (float newScale)
{
    scale = newScale;

    if (deleteButton != nullptr)
        deleteButton->setScale (newScale);

    resized();
    repaint();
}

//==============================================================================

void SlotTile::updateStatus()
{
    // Force the parent (SlotGrid) to refresh this tile's data 
    // if it has a callback for it, or simply repaint if 
    // the parent updates the internal variables.
    repaint();
}

void SlotTile::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    // Get the LookAndFeel so we can use the shared depth helpers.
    auto* lf = dynamic_cast<ReferenceMaxLookAndFeel*> (&getLookAndFeel());


    // Determine the base fill colour for this tile, based on state.
    juce::Colour base;

    if (selected)
        base = Theme::surfaceHover.interpolatedWith (Theme::accentRed, 0.25f);
    else if (hovered || draggingOver)
        base = Theme::surfaceCard.darker (0.25f).brighter (0.02f);
    else
        base = Theme::surfaceCard.darker (0.25f);

    if (selected && lf != nullptr)
    {
        // Dim red gradient for the selected tile. Previously the centre
        // was accentRed.brighter(0.15) — bright red, hard to miss. Now
        // the centre sits at accentRed and the edge sinks further into
        // accentRedDeep, so the whole tile reads as a dark, subdued red.
        const auto centre = bounds.getCentre();
        const auto radius = juce::jmax (bounds.getWidth(),
                                        bounds.getHeight()) * 0.55f;

        const auto glowCentre = Theme::accentRed.withAlpha (0.65f);
        const auto glowEdge   = Theme::accentRedDeep.withAlpha (0.35f);

        juce::ColourGradient glow (glowCentre,
                                   centre.x, centre.y,
                                   glowEdge,
                                   centre.x + radius, centre.y,
                                   true);
        g.setGradientFill (glow);
        g.fillRoundedRectangle (bounds, Radius::control);
    }
    else if (lf != nullptr)
    {
        lf->drawRaisedControl (g, bounds, base, hovered || draggingOver, false, false);
    }
    else
    {
        g.setColour (base);
        g.fillRoundedRectangle (bounds, Radius::control);
    }
    // Left accent bar for loaded tiles.
    if (loaded || missing)
    {
        const auto indicatorColour = missing ? Theme::accentRedBright
                                             : Theme::accentRed;
        g.setColour (indicatorColour.withAlpha (selected ? 1.0f : 0.7f));
        g.fillRoundedRectangle (
            juce::Rectangle<float> (bounds.getX() + 1.0f,
                                    bounds.getY() + 5.0f,
                                    3.0f,
                                    bounds.getHeight() - 10.0f),
            2.0f);
    }

    // Border: selected tiles get the accent, others get a subtle outline.
    if (selected)
    {
        g.setColour (Theme::accentRedBright.withAlpha (0.6f));
        g.drawRoundedRectangle (bounds.reduced (0.5f), Radius::control, 1.5f);
    }
    else
    {
        g.setColour (Theme::borderSubtle);
        g.drawRoundedRectangle (bounds.reduced (0.5f), Radius::control, 1.0f);
    }

    // --- Text ---
    auto textArea = getLocalBounds().reduced (juce::roundToInt (10.0f * scale), 0);
    textArea.removeFromRight (juce::roundToInt (24.0f * scale));

    auto refArea = textArea.removeFromLeft (juce::roundToInt (48.0f * scale));
    g.setColour (loaded ? Theme::greyLight : Theme::textSecondary);
    g.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterBold()).withHeight ((Typography::bodySize + 1.0f) * scale)));
    g.drawFittedText ("REF " + juce::String (logical + 1),
                      refArea,
                      juce::Justification::centredLeft,
                      1);

        // Filename — bright white for selected tiles, red for missing files, 
    // otherwise the standard light/dim grey based on load state.
    if (missing)
        g.setColour (Theme::warningAmber);
    else if (selected)
        g.setColour (juce::Colours::white);
    else
        g.setColour (loaded ? Theme::greyLight : Theme::textPrimary);

    g.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterRegular()).withHeight ((Typography::bodySize + 1.0f) * scale)));

    juce::String display = status;
    if (loading)
        display = "Loading...";

    g.drawFittedText (display,
                      textArea,
                      juce::Justification::centredLeft,
                      1);
}

void SlotTile::resized()
{
    auto bounds = getLocalBounds().reduced (juce::roundToInt (6.0f * scale), 0);

    const int buttonSize = juce::roundToInt (20.0f * scale);
    auto rightArea = bounds.removeFromRight (buttonSize + juce::roundToInt (4.0f * scale));

    if (deleteButton != nullptr)
        deleteButton->setBounds (rightArea.withSizeKeepingCentre (buttonSize, buttonSize));
}

//==============================================================================

void SlotTile::mouseEnter (const juce::MouseEvent&)
{
    hovered = true;
    repaint();
}

void SlotTile::mouseExit (const juce::MouseEvent&)
{
    hovered = false;
    repaint();
}

void SlotTile::mouseDown (const juce::MouseEvent& e)
{
    if (e.eventComponent == deleteButton.get())
        return;

    if (onSelected != nullptr)
        onSelected (logical);
}

//==============================================================================

bool SlotTile::isInterestedInFileDrag (const juce::StringArray& files)
{
    return AudioFileSupport::containsSupportedFile (files);
}

void SlotTile::fileDragEnter (const juce::StringArray&, int, int)
{
    draggingOver = true;
    repaint();
}

void SlotTile::fileDragExit (const juce::StringArray&)
{
    draggingOver = false;
    repaint();
}

void SlotTile::filesDropped (const juce::StringArray& files, int, int)
{
    draggingOver = false;
    repaint();

    for (const auto& path : files)
    {
        const juce::File file (path);

        if (AudioFileSupport::isSupportedFile (file))
        {
            if (onFileDropped != nullptr)
                onFileDropped (logical, file);
            break;
        }
    }
}

