#include "SpectrumDisplay.h"
#include "Theme.h"
#include <vector>
#include "ReferenceMaxLookAndFeel.h"

namespace
{
    constexpr float minFreq = 20.0f;
    constexpr float maxFreq = 20000.0f;
    constexpr float minDb   = -90.0f;
    constexpr float maxDb   =   0.0f;

    constexpr float tiltSlopeDbPerOctave = 3.0f;

    constexpr float floorSnapDb = -119.0f;

    float freqToX (float freq)
    {
        const auto logMin = std::log10 (minFreq);
        const auto logMax = std::log10 (maxFreq);
        return (std::log10 (juce::jlimit (minFreq, maxFreq, freq)) - logMin) / (logMax - logMin);
    }

    float xToFreq (float x)
    {
        const auto logMin = std::log10 (minFreq);
        const auto logMax = std::log10 (maxFreq);
        const float logF = logMin + x * (logMax - logMin);
        return std::pow (10.0f, logF);
    }

    float dbToY (float db)
    {
        return 1.0f - juce::jlimit (0.0f, 1.0f, (db - minDb) / (maxDb - minDb));
    }

    juce::String formatFrequency (float hz)
    {
        if (hz < 1000.0f)
            return juce::String (hz, 1) + " Hz";

        return juce::String (hz / 1000.0f, 2) + " kHz";
    }

    // Append a smooth, non-overshooting cubic through `pts` (x strictly
    // increasing) to `path`. The tangents use the Fritsch-Carlson
    // monotone-cubic construction, which matters for a spectrum: every
    // segment is forced to stay between its two endpoints, so a real peak
    // is drawn as a peak and is never inflated into a phantom overshoot.
    //
    // Doing the smoothing in *screen space* is what makes the low end look
    // calm without losing information: below a few hundred hertz the log
    // axis spreads adjacent FFT bins across several pixels, so a straight
    // polyline shows a visible corner at every bin. The spline rounds
    // those corners while passing exactly through every plotted value, so
    // all the bin detail stays visible — unlike averaging bins together,
    // which flattens real peaks.
    void appendSmoothCurve (juce::Path& path,
                            const std::vector<juce::Point<float>>& pts)
    {
        const size_t n = pts.size();

        if (n == 0)
            return;

        path.startNewSubPath (pts.front().x, pts.front().y);

        if (n == 1)
            return;

        if (n == 2)
        {
            path.lineTo (pts[1].x, pts[1].y);
            return;
        }

        // Secant slope of each segment.
        std::vector<float> secant (n - 1, 0.0f);

        for (size_t i = 0; i + 1 < n; ++i)
        {
            const float h = pts[i + 1].x - pts[i].x;
            secant[i] = h > 0.0f ? (pts[i + 1].y - pts[i].y) / h : 0.0f;
        }

        // Initial tangents: one-sided at the ends, averaged inside.
        std::vector<float> tangent (n, 0.0f);
        tangent.front() = secant.front();
        tangent.back()  = secant.back();

        for (size_t i = 1; i + 1 < n; ++i)
            tangent[i] = 0.5f * (secant[i - 1] + secant[i]);

        // Clamp the tangents into the monotone region, so no segment can
        // leave the band between its endpoints.
        for (size_t i = 0; i + 1 < n; ++i)
        {
            const float d = secant[i];

            if (d == 0.0f)
            {
                tangent[i]     = 0.0f;
                tangent[i + 1] = 0.0f;
                continue;
            }

            const float a    = tangent[i]     / d;
            const float b    = tangent[i + 1] / d;
            const float len2 = a * a + b * b;

            if (len2 > 9.0f)
            {
                const float k = 3.0f / std::sqrt (len2);
                tangent[i]     = k * a * d;
                tangent[i + 1] = k * b * d;
            }
        }

        for (size_t i = 0; i + 1 < n; ++i)
        {
            const float h = pts[i + 1].x - pts[i].x;

            if (h <= 0.0f)
            {
                path.lineTo (pts[i + 1].x, pts[i + 1].y);
                continue;
            }

            const float third = h / 3.0f;

            path.cubicTo (pts[i].x + third,       pts[i].y + tangent[i]         * third,
                          pts[i + 1].x - third,   pts[i + 1].y - tangent[i + 1] * third,
                          pts[i + 1].x,           pts[i + 1].y);
        }
    }

    constexpr int smallButtonWidth  = 25;
    constexpr int smallButtonHeight = 20;
    constexpr int smallButtonRightMargin = 14;
    constexpr int smallButtonTopMargin   = 12;
    constexpr int smallButtonGap         = 6;
    constexpr int legendWidth            = 120;
    constexpr int legendHeight           = 18;
    constexpr int legendGapToButton      = 4;

    // "Q" glyph that labels the quality (low/mid/max detail) button. It sits
    // immediately to the left of that button, so the button reads as "Q" +
    // its current value.
    constexpr int qualityLabelWidth      = 12;
    constexpr int qualityLabelGap        = 4;
}

void ExpandIconButton::paintButton (juce::Graphics& g,
                                    bool shouldDrawButtonAsHighlighted,
                                    bool shouldDrawButtonAsDown)
{
    // Let the LookAndFeel draw the exact same background the delta
    // button uses (same gradient, top highlight, inner border).
    getLookAndFeel().drawButtonBackground (
        g, *this, findColour (juce::TextButton::buttonColourId),
        shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);

    // Draw the icon, centred in the button.
    const auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    const bool isOn = getToggleState();

    const float buttonSize = juce::jmin (bounds.getWidth(), bounds.getHeight());
const float pad    = isOn ? buttonSize * 0.36f
                              : buttonSize * 0.28f;
    const float armLen = isOn ? buttonSize * 0.14f
                              : buttonSize * 0.14f;
    const float strokeW    = 1.8f;

    const auto inner = bounds.withSizeKeepingCentre (buttonSize - pad * 2.0f,
                                                    buttonSize - pad * 2.0f);

    const float leftX   = inner.getX();
    const float rightX  = inner.getRight();
    const float topY    = inner.getY();
    const float bottomY = inner.getBottom();

    const float dir = isOn ? -1.0f : 1.0f;

    const auto iconColour = isOn ? juce::Colours::white
                                 : Theme::textPrimary;

    g.setColour (iconColour);

    g.drawLine (leftX, topY, leftX + armLen * dir, topY, strokeW);
    g.drawLine (leftX, topY, leftX, topY + armLen * dir, strokeW);

    g.drawLine (rightX, topY, rightX - armLen * dir, topY, strokeW);
    g.drawLine (rightX, topY, rightX, topY + armLen * dir, strokeW);

    g.drawLine (leftX, bottomY, leftX + armLen * dir, bottomY, strokeW);
    g.drawLine (leftX, bottomY, leftX, bottomY - armLen * dir, strokeW);

    g.drawLine (rightX, bottomY, rightX - armLen * dir, bottomY, strokeW);
    g.drawLine (rightX, bottomY, rightX, bottomY - armLen * dir, strokeW);
}

SpectrumDisplay::SpectrumDisplay()
{
    setInterceptsMouseClicks (true, false);

    deltaButton.setButtonText (juce::CharPointer_UTF8 ("\xe2\x96\xb3"));
    deltaButton.setClickingTogglesState (true);
    deltaButton.setColour (juce::TextButton::buttonColourId,   Theme::surfaceHover);
    deltaButton.setColour (juce::TextButton::buttonOnColourId, Theme::accentRed);
    deltaButton.setColour (juce::TextButton::textColourOffId,  Theme::textPrimary);
    deltaButton.setColour (juce::TextButton::textColourOnId,   juce::Colours::white);
    deltaButton.getProperties().set ("fontSize", 14.0f);
    deltaButton.getProperties().set ("cornerRadius", 4.0f);
    deltaButton.setTooltip ("Show only the differences between the DAW and "
                            "the reference curves.");

    deltaButton.onClick = [this]
    {
        deltaMode = deltaButton.getToggleState();
        repaint();
    };

    addAndMakeVisible (deltaButton);

    // Low-frequency resolution cycle button: low -> mid -> max.
    resolutionButton.setButtonText ("mid");
    resolutionButton.setClickingTogglesState (false);
    resolutionButton.setColour (juce::TextButton::buttonColourId,   Theme::surfaceHover);
    resolutionButton.setColour (juce::TextButton::buttonOnColourId, Theme::accentRed);
    resolutionButton.setColour (juce::TextButton::textColourOffId,  Theme::textPrimary);
    resolutionButton.setColour (juce::TextButton::textColourOnId,   juce::Colours::white);
    resolutionButton.getProperties().set ("fontSize", 11.0f);
    resolutionButton.getProperties().set ("cornerRadius", 4.0f);
    resolutionButton.setTooltip ("Analyzer resolution quality - low / mid / max change.");

    resolutionButton.onClick = [this]
    {
        switch (resolution)
        {
            case GraphResolution::low: resolution = GraphResolution::mid; break;
            case GraphResolution::mid: resolution = GraphResolution::max; break;
            case GraphResolution::max: resolution = GraphResolution::low; break;
        }

        resolutionButton.setButtonText (resolution == GraphResolution::low ? "low"
                                      : resolution == GraphResolution::mid ? "mid"
                                                                           : "max");

        // Re-fold the analysis so the button changes the drawn detail
        // (the underlying transform stays the same size for a constant
        // response speed).
        applyResolution();

        repaint();
    };

    addAndMakeVisible (resolutionButton);

expandButton = std::make_unique<ExpandIconButton>();
expandButton->setTooltip ("Expand the spectrum to fill the plugin window.");

// Match the delta button exactly.
expandButton->setColour (juce::TextButton::buttonColourId,   Theme::surfaceHover);
expandButton->setColour (juce::TextButton::buttonOnColourId, Theme::accentRed);
expandButton->setColour (juce::TextButton::textColourOffId,  Theme::textPrimary);
expandButton->setColour (juce::TextButton::textColourOnId,   juce::Colours::white);
expandButton->getProperties().set ("fontSize", 14.0f);
expandButton->getProperties().set ("cornerRadius", 4.0f);

expandButton->onClick = [this]
{
    expanded = expandButton->getToggleState();

    if (onExpandToggled)
        onExpandToggled (expanded);

    expandButton->repaint();
};

addAndMakeVisible (*expandButton);

    startTimerHz (60);
}

SpectrumDisplay::~SpectrumDisplay()
{
    stopTimer();
}

void SpectrumDisplay::setAnalyzers (SpectrumAnalyzer* dawAnalyzer,
                                    SpectrumAnalyzer* refAnalyzer)
{
    daw = dawAnalyzer;
    ref = refAnalyzer;

    // The editors get destroyed and rebuilt when the plugin window closes
    // and reopens, but the analyzers live on the processor and keep their
    // detail factor. Read it back so the new editor starts in sync with
    // what the analyzer is actually doing — otherwise `applyResolution()`
    // below would overwrite the analyzer's saved "max" (or "low") back
    // to the SpectrumDisplay's default "mid".
    if (daw != nullptr)
    {
        resolution = resolutionForDetailFactor (daw->getDetailFactor());
        resolutionButton.setButtonText (
            resolution == GraphResolution::low ? "low"
          : resolution == GraphResolution::mid ? "mid"
                                               : "max");
    }

    // Now push it back to the analyzers — a no-op when the value already
    // matches, and the correct value when it doesn't.
    applyResolution();
}

int SpectrumDisplay::detailFactorFor (GraphResolution r) noexcept
{
    switch (r)
    {
        case GraphResolution::low:  return 3;   // fold 3 -> 682 displayed pts
        case GraphResolution::mid:  return 2;   // fold 2 -> 1024 displayed pts
        case GraphResolution::max:  return 1;   // fold 1 -> 2048 displayed pts
    }

    return 2;
}

SpectrumDisplay::GraphResolution SpectrumDisplay::resolutionForDetailFactor (int factor) noexcept
{
    switch (factor)
    {
        case 3:  return GraphResolution::low;
        case 1:  return GraphResolution::max;
        case 2:
        default: return GraphResolution::mid;
    }
}

void SpectrumDisplay::applyResolution()
{
    // The analysis window is pinned to the fixed 4096-point transform so
    // every resolution moves at the same speed; only the bin-fold factor
    // changes what is drawn.
    const int order  = SpectrumAnalyzer::analysisOrder;
    const int factor = detailFactorFor (resolution);

    if (daw != nullptr)
    {
        daw->setFftOrder (order);
        daw->setDetailFactor (factor);
    }

    if (ref != nullptr)
    {
        ref->setFftOrder (order);
        ref->setDetailFactor (factor);
    }
}

void SpectrumDisplay::setApvts (juce::AudioProcessorValueTreeState* apvts)
{
    apvtsRef = apvts;
}

void SpectrumDisplay::setExpanded (bool shouldBeExpanded)
{
    expanded = shouldBeExpanded;

    if (expandButton->getToggleState() != expanded)
        expandButton->setToggleState (expanded, juce::dontSendNotification);
}

void SpectrumDisplay::timerCallback()
{
    // Dwell tracking: if the mouse has stopped moving, start a timer
    // so we can decide when to show the detailed peak values.
    if (hoverInPlot)
    {
        if (hoverPos != lastHoverPos)
        {
            lastHoverPos = hoverPos;
            hoverDwellStartMs = 0;   // reset — mouse is moving
        }
        else if (hoverDwellStartMs == 0)
        {
            hoverDwellStartMs = juce::Time::getMillisecondCounter();
        }
    }
    else
    {
        lastHoverPos = {};
        hoverDwellStartMs = 0;
    }

    if (apvtsRef != nullptr)
    {
        if (auto* p = apvtsRef->getParameter ("filter_solo"))
            filterSoloIndex = juce::roundToInt (p->convertFrom0to1 (p->getValue()));

        if (auto* p = apvtsRef->getParameter ("filter_low_xover"))
            filterLowHz = p->convertFrom0to1 (p->getValue());

        if (auto* p = apvtsRef->getParameter ("filter_high_xover"))
            filterHighHz = p->convertFrom0to1 (p->getValue());
    }

    if (daw != nullptr) daw->computeSpectrum();
    if (ref != nullptr) ref->computeSpectrum();

    repaint();
}

//==============================================================================
// Geometry helpers
//==============================================================================

juce::Rectangle<float> SpectrumDisplay::getPlotBounds() const
{
    auto bounds = getLocalBounds().toFloat();
    auto plot = bounds.reduced (10.0f * scale, 8.0f * scale);
    plot.removeFromLeft (34.0f * scale);
    plot.removeFromBottom (16.0f * scale);
    return plot;
}

juce::Rectangle<int> SpectrumDisplay::getLegendBounds() const
{
    auto bounds = getLocalBounds();
    const int rightMargin = juce::roundToInt ((float) smallButtonRightMargin * scale);
    const int buttonW     = juce::roundToInt ((float) smallButtonWidth      * scale);
    const int buttonGap   = juce::roundToInt ((float) smallButtonGap        * scale);
    const int gapToButton = juce::roundToInt ((float) legendGapToButton     * scale);
    const int legendW     = juce::roundToInt ((float) legendWidth           * scale);
    const int legendH     = juce::roundToInt ((float) legendHeight          * scale);
    const int topMargin   = juce::roundToInt ((float) smallButtonTopMargin  * scale);

    // The toolbar is Q · quality · delta · expand (three buttons plus the "Q"
    // label to the left of the quality button). Reserve all of that width so
    // the legend sits clear of the leftmost control.
    const int qWidth      = juce::roundToInt ((float) qualityLabelWidth     * scale);
    const int qGap        = juce::roundToInt ((float) qualityLabelGap       * scale);

    const int legendRight = bounds.getRight()
                          - rightMargin
                          - buttonW - buttonGap
                          - buttonW - buttonGap
                          - buttonW - qGap - qWidth
                          - gapToButton;

    return { legendRight - legendW,
             bounds.getY() + topMargin,
             legendW,
             legendH };
}


juce::Rectangle<int> SpectrumDisplay::getDawLegendBounds() const
{
    return getLegendBounds().withTrimmedLeft (4).withWidth (50);
}

juce::Rectangle<int> SpectrumDisplay::getRefLegendBounds() const
{
    return getLegendBounds().withTrimmedLeft (64).withWidth (50);
}

SpectrumDisplay::LegendEntry SpectrumDisplay::legendEntryAt (juce::Point<int> position) const
{
    if (getDawLegendBounds().contains (position))
        return LegendEntry::daw;

    if (getRefLegendBounds().contains (position))
        return LegendEntry::ref;

    return LegendEntry::none;
}


//==============================================================================
// Mouse handling
//==============================================================================

float SpectrumDisplay::xForCrossoverHz (juce::Rectangle<float> plot, float hz) const
{
    return plot.getX() + freqToX (hz) * plot.getWidth();
}

SpectrumDisplay::DragTarget SpectrumDisplay::crossoverAtX (float x,
                                                            juce::Rectangle<float> plot) const
{
    if (filterSoloIndex <= 0)
        return DragTarget::none;

    const float lowX  = xForCrossoverHz (plot, filterLowHz);
    const float highX = xForCrossoverHz (plot, filterHighHz);

    const float distLow  = std::abs (x - lowX);
    const float distHigh = std::abs (x - highX);

    const bool onLow  = distLow  <= grabRadiusPx;
    const bool onHigh = distHigh <= grabRadiusPx;

    if (onLow && onHigh)
        return distLow <= distHigh ? DragTarget::lowXover : DragTarget::highXover;

    if (onLow)  return DragTarget::lowXover;
    if (onHigh) return DragTarget::highXover;

    return DragTarget::none;
}

void SpectrumDisplay::setCursorForHover (DragTarget target)
{
    if (target == DragTarget::none)
        setMouseCursor (juce::MouseCursor::NormalCursor);
    else
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
}

void SpectrumDisplay::writeCrossover (DragTarget target, float hz, bool sendGesture)
{
    if (apvtsRef == nullptr || target == DragTarget::none)
        return;

    const juce::String id = (target == DragTarget::lowXover)
                              ? "filter_low_xover"
                              : "filter_high_xover";

    if (auto* p = apvtsRef->getParameter (id))
    {
        const auto range = p->getNormalisableRange();
        const float normalized = range.convertTo0to1 (hz);

        if (sendGesture)
            p->beginChangeGesture();

        p->setValueNotifyingHost (normalized);

        if (sendGesture)
            p->endChangeGesture();
    }
}

void SpectrumDisplay::mouseDown (const juce::MouseEvent& e)
{

        // Legend click: toggle visibility of that curve.
    const auto legendHit = legendEntryAt (e.getPosition());

    if (legendHit == LegendEntry::daw)
    {
        dawVisible = ! dawVisible;
        repaint();
        return;
    }

    if (legendHit == LegendEntry::ref)
    {
        refVisible = ! refVisible;
        repaint();
        return;
    }

    if (filterSoloIndex <= 0 || apvtsRef == nullptr)
        return;

    const auto plot = getPlotBounds();
    const auto target = crossoverAtX (e.position.x, plot);

    if (target != DragTarget::none)
    {
        dragging = target;

        const juce::String id = (target == DragTarget::lowXover)
                                  ? "filter_low_xover"
                                  : "filter_high_xover";

        if (auto* p = apvtsRef->getParameter (id))
            p->beginChangeGesture();
    }
}

void SpectrumDisplay::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging == DragTarget::none || apvtsRef == nullptr)
        return;

    const auto plot = getPlotBounds();

    const float normX = juce::jlimit (0.0f, 1.0f,
                                      (e.position.x - plot.getX()) / plot.getWidth());

    const float hz = xToFreq (normX);

    const juce::String id = (dragging == DragTarget::lowXover)
                              ? "filter_low_xover"
                              : "filter_high_xover";

    if (auto* p = apvtsRef->getParameter (id))
    {
        const auto range = p->getNormalisableRange();

        float value = juce::jlimit (range.start, range.end, hz);

        if (dragging == DragTarget::lowXover)
        {
            value = juce::jmin (value, filterHighHz / minRatio);
            value = juce::jmax (value, range.start);
        }
        else
        {
            value = juce::jmax (value, filterLowHz * minRatio);
            value = juce::jmin (value, range.end);
        }

        const float normalized = range.convertTo0to1 (value);
        p->setValueNotifyingHost (normalized);
    }
}

void SpectrumDisplay::mouseUp (const juce::MouseEvent&)
{
    if (dragging == DragTarget::none || apvtsRef == nullptr)
        return;

    const juce::String id = (dragging == DragTarget::lowXover)
                              ? "filter_low_xover"
                              : "filter_high_xover";

    if (auto* p = apvtsRef->getParameter (id))
        p->endChangeGesture();

    dragging = DragTarget::none;
    setCursorForHover (hovered);
}

void SpectrumDisplay::mouseMove (const juce::MouseEvent& e)
{
        // Legend hover: highlight the entry under the cursor and set a
    // pointing-hand cursor to signal clickability.
    {
        const auto newHover = legendEntryAt (e.getPosition());

        if (newHover != hoveredLegend)
        {
            hoveredLegend = newHover;

            if (hoveredLegend == LegendEntry::none)
                setMouseCursor (juce::MouseCursor::NormalCursor);
            else
                setMouseCursor (juce::MouseCursor::PointingHandCursor);

            repaint();
        }
    }
    
    {
        const auto plot = getPlotBounds();

        const bool insidePlot   = plot.contains (e.position);
        const bool insideLegend = getLegendBounds().contains (e.getPosition());
        const bool insideDelta  = deltaButton.getBounds().contains (e.getPosition());
        const bool insideExpand = expandButton->getBounds().contains (e.getPosition());
        const bool insideResolution = resolutionButton.getBounds().contains (e.getPosition());

        const bool newHover = insidePlot && ! insideLegend
                            && ! insideDelta && ! insideExpand && ! insideResolution;

        const bool entering = newHover && ! hoverInPlot;

        if (entering)
        {
            if (daw != nullptr) daw->resetPeaks();
            if (ref != nullptr) ref->resetPeaks();
        }

        if (newHover != hoverInPlot || (newHover && hoverPos != e.position))
        {
            hoverInPlot = newHover;
            hoverPos    = e.position;
            repaint();
        }
    }

    if (filterSoloIndex <= 0)
    {
        if (hovered != DragTarget::none)
        {
            hovered = DragTarget::none;
            setCursorForHover (hovered);
        }
        return;
    }

    const auto plot = getPlotBounds();
    const auto target = crossoverAtX (e.position.x, plot);

    if (hoveredLegend == LegendEntry::none && target != hovered)
    {
        hovered = target;
        setCursorForHover (hovered);
    }
}

void SpectrumDisplay::mouseExit (const juce::MouseEvent&)
{
    if (hoverInPlot)
    {
        hoverInPlot = false;
        repaint();
    }

    if (hoveredLegend != LegendEntry::none)
    {
        hoveredLegend = LegendEntry::none;
        repaint();
    }

    if (dragging != DragTarget::none)
        return;

    hovered = DragTarget::none;
    setCursorForHover (hovered);
}

//==============================================================================

void SpectrumDisplay::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    // Recessed well: the spectrum sits inside a sunken frame, so the
    // curves read as being drawn inside a physical plot area rather
    // than floating on the panel.



    if (auto* lf = dynamic_cast<ReferenceMaxLookAndFeel*> (&getLookAndFeel()))
        lf->drawWell (g, bounds, Theme::surfaceRaised.darker (0.75f));
    else
    {
        g.setColour (Theme::surfaceRaised.darker (0.35f));
        g.fillRoundedRectangle (bounds, Radius::panel);
    }

    auto plot = bounds.reduced (10.0f * scale, 8.0f * scale);

    auto leftAxis   = plot.removeFromLeft (34.0f * scale);
    auto bottomAxis = plot.removeFromBottom (16.0f * scale);

    drawGrid (g, plot);

    {
        g.setColour (Theme::textSecondary);
        g.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterRegular()).withHeight (11.5f * scale)));

         const float dbTicks[] = { 0.0f, -12.0f, -24.0f, -36.0f, -48.0f,
                                  -60.0f, -72.0f, -90.0f };

        for (float db : dbTicks)
        {
            const float y = plot.getY() + dbToY (db) * plot.getHeight();

            // Clamp the label box so it never extends above the plot's
            // top edge or below its bottom edge.
            const int labelHeight = juce::roundToInt (10.0f * scale);
            int labelY = (int) y - labelHeight / 2;

            const int plotTop    = (int) plot.getY();
            const int plotBottom = (int) plot.getBottom();

            if (labelY < plotTop)
                labelY = plotTop;

            if (labelY + labelHeight > plotBottom)
                labelY = plotBottom - labelHeight;

            g.drawFittedText (juce::String ((int) db),
                              juce::Rectangle<int> ((int) leftAxis.getX(),
                                                    labelY,
                                                    (int) leftAxis.getWidth() - 4,
                                                    labelHeight),
                              juce::Justification::centredRight, 1);
        }
    }

    {
        g.setColour (Theme::textSecondary);
        g.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterRegular()).withHeight (11.5f * scale)));

        const std::pair<float, const char*> freqTicks[] = {
            { 20.0f,    "20" },
            { 50.0f,    "50" },
            { 100.0f,   "100" },
            { 200.0f,   "200" },
            { 500.0f,   "500" },
            { 1000.0f,  "1k" },
            { 2000.0f,  "2k" },
            { 5000.0f,  "5k" },
            { 10000.0f, "10k" },
            { 20000.0f, "20k" }
        };

        for (auto [freq, label] : freqTicks)
        {
            const float x = plot.getX() + freqToX (freq) * plot.getWidth();

            // Clamp the label box so it never extends past the plot bounds.
            const int labelWidth = juce::roundToInt (15.0f * scale);
            int labelX = (int) x - labelWidth / 2;

            // Keep the box inside the plot's left and right edges.
            const int plotLeft  = (int) plot.getX();
            const int plotRight = (int) plot.getRight();

            if (labelX < plotLeft)
                labelX = plotLeft;

            if (labelX + labelWidth > plotRight)
                labelX = plotRight - labelWidth;

            g.drawFittedText (label,
                              juce::Rectangle<int> (labelX,
                                                    (int) bottomAxis.getY(),
                                                    labelWidth,
                                                    (int) bottomAxis.getHeight()),
                              juce::Justification::centred, 1);
        }
    }

    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (plot.toNearestInt());

        if (deltaMode)
        {
            // Draws the shaded band between the two delta curves and their
            // bright outlines from one shared geometry, so the fill and the
            // stroked lines can never mismatch.
            drawDeltaFill (g, plot);
        }
        else
        {
            if (ref != nullptr && refVisible)
            {
                drawCurve (g, plot, *ref, Theme::refTrace, TraceKind::peakHold);
                drawCurve (g, plot, *ref, Theme::refTrace, TraceKind::display);
            }

            if (daw != nullptr && dawVisible)
            {
                drawCurve (g, plot, *daw, Theme::dawTrace, TraceKind::peakHold);
                drawCurve (g, plot, *daw, Theme::dawTrace, TraceKind::display);
            }
        }

        drawFilterDimming (g, plot);
    }

    if (hoverInPlot && dragging == DragTarget::none)
    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (plot.toNearestInt());

        const float x = hoverPos.x;

        g.setColour (Theme::textFaint.withAlpha (0.85f));

        juce::Path line;
        line.startNewSubPath (x, plot.getY());
        line.lineTo (x, plot.getBottom());

        juce::Path dashed;
        const float dashes[] = { 4.0f, 4.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, line, dashes, 2);

        g.strokePath (dashed, juce::PathStrokeType (1.0f));
    }

    drawLegend (g, bounds);

    // "Q" glyph immediately to the left of the quality (low/mid/max) button,
    // so the control reads as "Q mid/low/max". Positioned from the button's
    // laid-out bounds so it stays aligned at any scale or layout.
    {
        const auto btn = resolutionButton.getBounds().toFloat();
        const float qW   = (float) qualityLabelWidth * scale;
        const float qGap = (float) qualityLabelGap   * scale;

        const juce::Rectangle<float> qArea (btn.getX() - qGap - qW,
                                            btn.getY(),
                                            qW,
                                            btn.getHeight());

        g.setColour (Theme::textPrimary);
        g.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterBold())
                                   .withHeight (12.5f * scale)));
        g.drawText ("Q:", qArea, juce::Justification::centredRight, false);
    }

    if (hoverInPlot && dragging == DragTarget::none)
        drawHoverTooltip (g);
}

void SpectrumDisplay::drawGrid (juce::Graphics& g, juce::Rectangle<float> area) const
{
    const float freqTicks[] = { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f };

    // Gridlines: brighter than before so they read against the well
    // background.
    g.setColour (juce::Colours::white.withAlpha (0.15f));
    for (float freq : freqTicks)
    {
        const float x = area.getX() + freqToX (freq) * area.getWidth();
        g.drawVerticalLine ((int) x, area.getY(), area.getBottom());
    }

    const float dbTicks[] = { -12.0f, -24.0f, -36.0f, -48.0f, -60.0f, -72.0f };

    for (float db : dbTicks)
    {
        const float y = area.getY() + dbToY (db) * area.getHeight();
        g.drawHorizontalLine ((int) y, area.getX(), area.getRight());
    }

    // Outer border of the plot area — slightly brighter than the
    // internal gridlines so the frame is defined.
    g.setColour (juce::Colours::white.withAlpha (0.20f));
    g.drawRect (area, 1.0f);
}

void SpectrumDisplay::buildTracePath (juce::Rectangle<float> area,
                                      const SpectrumAnalyzer& analyzer,
                                      TraceKind trace,
                                      juce::Path& out) const
{
    out.clear();

    const int numBins = analyzer.getNumBins();
    const double sr = analyzer.getSampleRate();
    if (numBins <= 1 || sr <= 0.0 || area.getWidth() <= 0.0f)
        return;

    const double binHz = analyzer.getBinHz();
    const float binHzF  = (float) binHz;

    // Read the requested trace for one displayed bin.
    auto readBin = [&] (int bin) -> float
    {
        switch (trace)
        {
            case TraceKind::peakHold: return analyzer.getPeakHoldDb (bin);
            case TraceKind::delta:    return analyzer.getDeltaDb (bin);

            case TraceKind::display:
            default:                  return analyzer.getDisplayDb (bin);
        }
    };

    // Convert a bin index to an x position on the plot.
    auto binToX = [&] (int bin) -> float
    {
        const float freq = (float) bin * binHzF;
        const float t = freqToX (freq);
        return area.getX() + t * area.getWidth();
    };

    // Inverse of the above: the bin index whose x position is at or before
    // x. The frequency axis is logarithmic and the FFT is dense, so one
    // pixel can cover thousands of bins; inverting the mapping once per
    // aggregated pixel keeps that walk free of a log10 per bin.
    auto binForX = [&] (float x) -> int
    {
        const float t = juce::jlimit (0.0f, 1.0f,
                                      (x - area.getX()) / area.getWidth());
        const float freq = xToFreq (t);
        return (int) std::floor (freq / binHzF);
    };

    // Determine the visible bin range from the plot's edges.
    const float freqLeft  = xToFreq (0.0f);
    const float freqRight = xToFreq (1.0f);

    int binFirst = juce::jmax (1, (int) std::floor (freqLeft  / binHzF) - 1);
    int binLast  = juce::jmin (numBins - 1, (int) std::ceil (freqRight / binHzF) + 1);

    if (binLast <= binFirst)
        return;

    // Collect the plotted points; they are joined with a smooth spline
    // below, so a sparse low end (few points, many pixels) no longer shows
    // a corner at every FFT bin.
    auto& points = curveScratch;
    points.clear();
    points.reserve ((size_t) juce::jmax (1, (int) area.getWidth()) * 2);

    int bin = binFirst;

    while (bin <= binLast)
    {
        const float x0 = binToX (bin);

        // Look ahead: how many bins fit within 1 pixel starting from
        // this bin? If the next bin is at least 1 pixel away, this is a
        // sparse region — plot one point per bin.
        const float xNext = (bin + 1 <= binLast) ? binToX (bin + 1) : x0 + 1.0f;

        if (xNext - x0 >= 1.0f)
        {
            // Sparse region (the low end): bins are at least 1 px apart, so
            // plot one point per real FFT bin. The transform size — chosen
            // by the low/mid/max button — sets how many bins land here, so
            // no extra resampling is needed to control detail.
            const float v = readBin (bin);
            const float freqForTilt = (float) bin * binHzF;
            const float octavesFrom1k =
                std::log2 (juce::jmax (1.0f, freqForTilt) / 1000.0f);
            const float tilted = v + tiltSlopeDbPerOctave * octavesFrom1k;
            const float y = area.getY() + dbToY (tilted) * area.getHeight();

            points.emplace_back (x0, y);

            ++bin;
        }
        else
        {
            // Dense region: aggregate bins until we've moved ~1 pixel.
            const float targetX = x0 + 1.0f;
            const int   binLimit = juce::jmin (binLast, binForX (targetX));

            float maxV = floorSnapDb;
            int count = 0;

            while (bin <= binLimit)
            {
                const float v = readBin (bin);
                if (v > maxV)
                    maxV = v;
                ++bin;
                ++count;
            }

            // If we somehow consumed nothing (shouldn't happen with
            // xNext - x0 < 1.0), advance one bin to avoid an infinite loop.
            if (count == 0)
            {
                ++bin;
                continue;
            }

            // Use the x of the middle of the aggregated range for tilt
            // and plotting.
            const float plotX = (x0 + targetX) * 0.5f;
            const float freq = (float) (bin - count / 2) * binHzF;
            const float octavesFrom1k = std::log2 (juce::jmax (1.0f, freq) / 1000.0f);
            const float tilted = maxV + tiltSlopeDbPerOctave * octavesFrom1k;
            const float y = area.getY() + dbToY (tilted) * area.getHeight();

            points.emplace_back (plotX, y);
        }
    }

    if (points.empty())
        return;

    // Extend the curve out to both plot edges. In coarse detail the lowest
    // drawn bin can sit a few hertz to the right of the 20 Hz edge (which
    // showed as a notch at the far left in "low"), and the final aggregated
    // column can stop just short of the right edge. Holding the end values
    // flat to the edges closes those gaps for both the fill and the line.
    if (points.front().x > area.getX())
        points.insert (points.begin(),
                       juce::Point<float> (area.getX(), points.front().y));

    if (points.back().x < area.getRight())
        points.emplace_back (area.getRight(), points.back().y);

    appendSmoothCurve (out, points);
}

void SpectrumDisplay::drawCurve (juce::Graphics& g,
                                 juce::Rectangle<float> area,
                                 const SpectrumAnalyzer& analyzer,
                                 juce::Colour colour,
                                 TraceKind trace,
                                 bool strokeOnly) const
{
    juce::Path path;
    buildTracePath (area, analyzer, trace, path);

    if (path.isEmpty())
        return;

    const bool shouldStroke = strokeOnly || trace != TraceKind::display;

    if (shouldStroke)
    {
        g.setColour (colour.withMultipliedAlpha (0.8f));
        g.strokePath (path, juce::PathStrokeType (2.0f,
                                                  juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
    }
    else
    {
        juce::Path filled = path;
        filled.lineTo (area.getRight(), area.getBottom());
        filled.lineTo (area.getX(),     area.getBottom());
        filled.closeSubPath();

        // Fill with a vertical gradient that fades to transparent
        // toward the bottom of the plot. Reads as the energy being
        // concentrated near the curve, tapering off toward the floor.
        const auto topColour    = colour.withMultipliedAlpha (0.55f);
        const auto bottomColour = colour.withMultipliedAlpha (0.0f);

        juce::ColourGradient fade (topColour,
                                   area.getX(), area.getY(),
                                   bottomColour,
                                   area.getX(), area.getBottom(),
                                   false);

        g.setGradientFill (fade);
        g.fillPath (filled);
    }
}

//==============================================================================
// Delta fill

void SpectrumDisplay::drawDeltaFill (juce::Graphics& g,
                                     juce::Rectangle<float> area) const
{
    if (daw == nullptr || ref == nullptr)
        return;

    if (area.getWidth() <= 0.0f)
        return;

    // Build the exact same smooth delta curves the stroked outlines use, so
    // the shaded band and the lines share one geometry and can never drift
    // apart. (Previously the fill was a hand-built per-column polyline while
    // the outlines were a spline, which left a visible fill/trace mismatch.)
    juce::Path refCurve, dawCurve;
    buildTracePath (area, *ref, TraceKind::delta, refCurve);
    buildTracePath (area, *daw, TraceKind::delta, dawCurve);

    if (refCurve.isEmpty() && dawCurve.isEmpty())
        return;

    // Turn an open curve into a filled area by closing it down to the bottom
    // ("under" the curve) or up to the top ("above" it). The shared closing
    // edge is the plot boundary, so the fill stays inside the frame.
    auto areaUnder = [&] (const juce::Path& curve)
    {
        juce::Path p (curve);
        p.lineTo (area.getRight(), area.getBottom());
        p.lineTo (area.getX(),     area.getBottom());
        p.closeSubPath();
        return p;
    };

    auto areaAbove = [&] (const juce::Path& curve)
    {
        juce::Path p (curve);
        p.lineTo (area.getRight(), area.getY());
        p.lineTo (area.getX(),     area.getY());
        p.closeSubPath();
        return p;
    };

    const auto refFillColour = Theme::refTrace.withMultipliedAlpha (0.40f);
    const auto dawFillColour = Theme::dawTrace.withMultipliedAlpha (0.40f);

    // Shade the band that is under `below`'s curve AND above the other
    // curve — i.e. exactly the area between the two curves for the side
    // that is on top. Two clip intersections keep the band's edges identical
    // to the stroked spline; where the curves overlap it collapses to empty.
    auto shadeBand = [&] (const juce::Path& below,
                          const juce::Path& above,
                          juce::Colour colour)
    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (area.toNearestInt());
        g.reduceClipRegion (below);
        g.reduceClipRegion (above);
        g.setColour (colour);
        g.fillRect (area.getX(), area.getY(), area.getWidth(), area.getHeight());
    };

    if (! refCurve.isEmpty() && ! dawCurve.isEmpty())
    {
        // Reference on top: under the reference, above the DAW.
        shadeBand (areaUnder (refCurve), areaAbove (dawCurve), refFillColour);
        // DAW on top: under the DAW, above the reference.
        shadeBand (areaUnder (dawCurve), areaAbove (refCurve), dawFillColour);
    }
    else if (! dawCurve.isEmpty())
    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (area.toNearestInt());
        g.reduceClipRegion (areaUnder (dawCurve));
        g.setColour (dawFillColour);
        g.fillRect (area.getX(), area.getY(), area.getWidth(), area.getHeight());
    }
    else
    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (area.toNearestInt());
        g.reduceClipRegion (areaUnder (refCurve));
        g.setColour (refFillColour);
        g.fillRect (area.getX(), area.getY(), area.getWidth(), area.getHeight());
    }

    // (The delta band is shaded from the shared smooth-curve paths above —
    //  no separate per-column polygon walk is needed any more.)

    // Bright outlines of both curves, drawn on the exact same paths the fill
    // was clipped to, so the shaded edges and the stroked lines line up.
    if (! refCurve.isEmpty())
    {
        g.setColour (Theme::refTrace.withMultipliedAlpha (0.8f));
        g.strokePath (refCurve, juce::PathStrokeType (2.0f,
                          juce::PathStrokeType::curved,
                          juce::PathStrokeType::rounded));
    }

    if (! dawCurve.isEmpty())
    {
        g.setColour (Theme::dawTrace.withMultipliedAlpha (0.8f));
        g.strokePath (dawCurve, juce::PathStrokeType (2.0f,
                          juce::PathStrokeType::curved,
                          juce::PathStrokeType::rounded));
    }
}

void SpectrumDisplay::drawFilterDimming (juce::Graphics& g, juce::Rectangle<float> area) const
{
    if (filterSoloIndex <= 0)
        return;

    const float lowX  = area.getX() + freqToX (filterLowHz)  * area.getWidth();
    const float highX = area.getX() + freqToX (filterHighHz) * area.getWidth();

    const auto dim = juce::Colours::black.withAlpha (0.55f);

    auto dimRect = [&] (float x1, float x2)
    {
        if (x2 <= x1) return;
        g.setColour (dim);
        g.fillRect (juce::Rectangle<float> (x1, area.getY(), x2 - x1, area.getHeight()));
    };

    switch (filterSoloIndex)
    {
        case 1:
            dimRect (lowX, area.getRight());
            break;
        case 2:
            dimRect (area.getX(), lowX);
            dimRect (highX, area.getRight());
            break;
        case 3:
            dimRect (area.getX(), highX);
            break;
        default:
            break;
    }

    const bool lowHovered  = (hovered == DragTarget::lowXover)
                          || (dragging == DragTarget::lowXover);
    const bool highHovered = (hovered == DragTarget::highXover)
                          || (dragging == DragTarget::highXover);

    const auto lowColour  = lowHovered
        ? Theme::accentRedBright
        : Theme::accentRedBright.withAlpha (0.7f);
    const auto highColour = highHovered
        ? Theme::accentRedBright
        : Theme::accentRedBright.withAlpha (0.7f);

    const float thickness = 1.0f;

    if (filterSoloIndex == 1 || filterSoloIndex == 2)
    {
        g.setColour (lowColour);
        g.drawLine (lowX, area.getY(), lowX, area.getBottom(), thickness);
    }

    if (filterSoloIndex == 2 || filterSoloIndex == 3)
    {
        g.setColour (highColour);
        g.drawLine (highX, area.getY(), highX, area.getBottom(), thickness);
    }
}

void SpectrumDisplay::drawLegend (juce::Graphics& g, juce::Rectangle<float> area) const
{
    juce::ignoreUnused (area);

    const auto legend = getLegendBounds();

    g.setColour (Theme::background.withAlpha (0.8f));
    g.fillRoundedRectangle (legend.toFloat(), 4.0f * scale);

g.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterRegular()).withHeight (11.0f * scale)));

    // Three visibility/emphasis states per entry:
    //   - visible + hovered  → brightest
    //   - visible            → normal
    //   - hidden             → dimmed
    //
    // In delta mode the legend entries show as "informational only" and
    // are dimmed regardless, since the delta view always draws both
    // curves. This mirrors the earlier behaviour.
       auto entryColours = [&] (bool visible, bool hovered,
                             juce::Colour dotBase)
    {
        float dotAlpha;
        juce::Colour textColour;
        juce::Colour dotColour = dotBase;

        if (deltaMode)
        {
            dotAlpha   = 0.40f;
            textColour = Theme::textPrimary.withMultipliedAlpha (0.40f);
        }
        else if (! visible)
        {
            dotAlpha   = 0.30f;
            textColour = Theme::textSecondary.withMultipliedAlpha (0.55f);
        }
                else if (hovered)
        {
            dotAlpha   = 1.0f;

            // The grey DAW dot brightens well toward white, but the red
            // Ref dot turns pale if we push it too far. Brighten it more
            // gently so it stays saturated.
            const bool isRefDot = dotBase.getRed() > dotBase.getGreen() * 2;
            dotColour  = dotBase.brighter (isRefDot ? 0.15f : 0.3f);

            textColour = juce::Colours::white;
        }
        else
        {
            dotAlpha   = 1.0f;
            textColour = Theme::textPrimary;
        }

        return std::make_pair (dotColour.withMultipliedAlpha (dotAlpha), textColour);
    };

    auto drawEntry = [&] (juce::Rectangle<int> entryBounds,
                          juce::Colour dotBase,
                          const juce::String& label,
                          bool visible,
                          bool hovered)
    {
        const auto [dotColour, textColour] = entryColours (visible, hovered, dotBase);

        // Dot.
        g.setColour (dotColour);
        const float dotSize = 6.0f * scale;
        g.fillEllipse ((float) entryBounds.getX() + 4.0f * scale,
                       (float) entryBounds.getCentreY() - dotSize * 0.5f,
                       dotSize, dotSize);

        // Label.
        g.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterBold())
                                   .withHeight (11.5f * scale)));
        g.setColour (textColour);
        g.drawText (label,
                    entryBounds.getX() + juce::roundToInt (14.0f * scale),
                    entryBounds.getY(),
                    juce::roundToInt (40.0f * scale),
                    entryBounds.getHeight(),
                    juce::Justification::centredLeft);
    };

    drawEntry (getDawLegendBounds(),
               Theme::dawTrace, "DAW",
               dawVisible,
               hoveredLegend == LegendEntry::daw);

    drawEntry (getRefLegendBounds(),
               Theme::refTrace, "Ref",
               refVisible,
               hoveredLegend == LegendEntry::ref);
}

//==============================================================================
// Hover tooltip

void SpectrumDisplay::drawHoverTooltip (juce::Graphics& g) const
{
    if (daw == nullptr || ref == nullptr)
        return;

    const auto plot = getPlotBounds();
    if (plot.getWidth() <= 0.0f)
        return;

    const double sr = daw->getSampleRate();
    if (sr <= 0.0)
        return;

    const float normX = juce::jlimit (0.0f, 1.0f,
                                      (hoverPos.x - plot.getX()) / plot.getWidth());
    const float freq = xToFreq (normX);

    // Dwell check: only show the detailed DAW/Ref values once the mouse
    // has stayed in the same position for a while. Until then, show
    // just the frequency so the tooltip doesn't block the view.
    const bool showDetails = (hoverDwellStartMs != 0
                              && juce::Time::getMillisecondCounter() - hoverDwellStartMs
                                     >= hoverDwellMs);

    const double binHz = daw->getBinHz();
    const int numBins = daw->getNumBins();
    int bin = juce::roundToInt (freq / (float) binHz);
    bin = juce::jlimit (1, numBins - 1, bin);

    const float octavesFrom1k = std::log2 (freq / 1000.0f);
    const float tilt = tiltSlopeDbPerOctave * octavesFrom1k;

    const juce::String freqText = formatFrequency (freq);

    const int paddingX   = juce::roundToInt (6.0f * scale);
    const int paddingY   = juce::roundToInt (6.0f * scale);
    const int lineHeight = juce::roundToInt (14.0f * scale);
    const int dotRadius  = juce::roundToInt (3.0f * scale);
    const int dotGap     = juce::roundToInt (4.0f * scale);
    const int labelGap   = juce::roundToInt (4.0f * scale);
    const int endGap     = juce::roundToInt (3.0f * scale);
    const int dotColumn  = dotRadius * 2 + dotGap;

    // Use one font instance for measuring and drawing so the boxes are
    // guaranteed to fit their contents at every UI scale.
    const juce::Font tooltipFont (juce::FontOptions (11.0f * scale, juce::Font::bold));

    auto textWidth = [&tooltipFont] (const juce::String& text)
    {
        return juce::GlyphArrangement::getStringWidthInt (tooltipFont, text);
    };

    const int numLines = showDetails ? 3 : 1;

    juce::String dawText;
    juce::String refText;

    // The label column is shared by both value lines and sized to the
    // wider of the two labels so the values stay aligned.
    const int labelWidth = juce::jmax (textWidth ("DAW"), textWidth ("Ref"));

    int contentWidth = 0;

    if (showDetails)
    {
        const float dawDb = daw->getPeakDb (bin);
        const float refDb = ref->getPeakDb (bin);

        const bool dawSilent = dawDb <= floorSnapDb;
        const bool refSilent = refDb <= floorSnapDb;

        dawText = dawSilent ? juce::String ("-")
                            : juce::String (dawDb + tilt, 1) + " dB";
        refText = refSilent ? juce::String ("-")
                            : juce::String (refDb + tilt, 1) + " dB";

        // Size the value column for the widest string it can ever show
        // ("-119.0 dB" is the meter floor) so the box does not resize
        // while the held peaks drift during the hover.
        const int valueWidth = juce::jmax (textWidth ("-119.0 dB"),
                                           juce::jmax (textWidth (dawText),
                                                       textWidth (refText)));

        contentWidth = dotColumn + dotGap + labelWidth + labelGap
                     + valueWidth + endGap;
    }
    else
    {
        // The collapsed tooltip is only as wide as its frequency label.
        contentWidth = textWidth (freqText) + endGap;
    }

    const int boxWidth  = contentWidth + paddingX * 2;
    const int boxHeight = lineHeight * numLines + paddingY * 2;

    auto bounds = getLocalBounds();

    int boxX = (int) hoverPos.x + 14;
    int boxY = (int) hoverPos.y - boxHeight - 14;

    if (boxX + boxWidth > bounds.getRight() - 4)
        boxX = (int) hoverPos.x - boxWidth - 14;

    if (boxY < bounds.getY() + 4)
        boxY = (int) hoverPos.y + 14;

    juce::Rectangle<int> box (boxX, boxY, boxWidth, boxHeight);

    g.setColour (Theme::background.withAlpha (0.66f));
    g.fillRoundedRectangle (box.toFloat(), 5.0f);
    g.setColour (Theme::borderSubtle.withAlpha (0.7f));
    g.drawRoundedRectangle (box.toFloat().reduced (0.5f), 5.0f, 1.0f);

    auto contentArea = box.reduced (paddingX, paddingY);

    g.setFont (tooltipFont);

    {
        auto line1 = contentArea.removeFromTop (lineHeight);
        g.setColour (Theme::textPrimary);
        g.drawText (freqText,
                    line1,
                    juce::Justification::centredLeft,
                    false);
    }

    if (showDetails)
    {
        auto drawValueLine = [&] (juce::Rectangle<int> line,
                                  juce::Colour dotColour,
                                  const juce::String& label,
                                  const juce::String& valueText)
        {
            auto dotArea = line.removeFromLeft (dotColumn);
            g.setColour (dotColour);
            g.fillEllipse ((float) dotArea.getX() + 2.0f,
                           (float) line.getCentreY() - (float) dotRadius,
                           (float) dotRadius * 2.0f,
                           (float) dotRadius * 2.0f);

            line.removeFromLeft (dotGap);

            g.setColour (Theme::textSecondary);
            g.drawText (label,
                        line.removeFromLeft (labelWidth),
                        juce::Justification::centredLeft,
                        false);

            line.removeFromLeft (labelGap);

            g.setColour (Theme::textPrimary);
            g.drawText (valueText,
                        line,
                        juce::Justification::centredLeft,
                        false);
        };

        {
            auto line2 = contentArea.removeFromTop (lineHeight);
            drawValueLine (line2, Theme::dawTrace, "DAW", dawText);
        }

        {
            auto line3 = contentArea.removeFromTop (lineHeight);
            drawValueLine (line3, Theme::refTrace, "Ref", refText);
        }
    }
}

//==============================================================================

void SpectrumDisplay::resized()
{
    auto bounds = getLocalBounds();

    const int rightMargin = juce::roundToInt ((float) smallButtonRightMargin * scale);
    const int buttonW     = juce::roundToInt ((float) smallButtonWidth      * scale);
    const int buttonH     = juce::roundToInt ((float) smallButtonHeight     * scale);
    const int topMargin   = juce::roundToInt ((float) smallButtonTopMargin   * scale);
    const int buttonGap   = juce::roundToInt ((float) smallButtonGap        * scale);

    const int rightEdge = bounds.getRight() - rightMargin;

    // Toolbar, right-anchored, left→right on screen:  Q · quality · delta · expand
    expandButton->setBounds (rightEdge - buttonW,
                             bounds.getY() + topMargin,
                             buttonW,
                             buttonH);

    deltaButton.setBounds (rightEdge - buttonW * 2 - buttonGap,
                           bounds.getY() + topMargin,
                           buttonW,
                           buttonH);

    resolutionButton.setBounds (rightEdge - buttonW * 3 - buttonGap * 2,
                                bounds.getY() + topMargin,
                                buttonW,
                                buttonH);
}

void SpectrumDisplay::setScale (float newScale)
{
    if (juce::approximatelyEqual (scale, newScale))
        return;

    scale = newScale;

    // Recompute the toolbar button and legend positions for the new scale.
    resized();
    repaint();
}