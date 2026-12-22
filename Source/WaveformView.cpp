#include "WaveformView.h"
#include "Theme.h"
#include "TimeFormat.h"
#include "ReferenceMaxLookAndFeel.h"

WaveformView::WaveformView (ReferenceSlot& slotToFollow)
    : slot (slotToFollow)
{
    slot.addChangeListener (this);
    slot.getThumbnail().addChangeListener (this);

    startTimerHz (30);
}

WaveformView::~WaveformView()
{
    stopTimer();

    slot.getThumbnail().removeChangeListener (this);
    slot.removeChangeListener (this);
}

//==============================================================================

juce::Rectangle<float> WaveformView::getWaveformBounds() const
{
    // Outer inset gives a small margin between the well's edge and the
    // waveform area. A few pixels here means the playhead at position
    // zero sits visibly inside the well, not flush with its border.
    auto bounds = getLocalBounds().toFloat().reduced (4.0f, 1.0f);

    const float rulerHeight = 20.0f * scale;
    auto waveformBounds = bounds;
    waveformBounds.removeFromBottom (rulerHeight);
    waveformBounds = waveformBounds.reduced (0, 2);

    return waveformBounds;
}

void WaveformView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    const float wellRadius = Radius::panel;

    g.setColour (Theme::surfaceRaised.darker (0.35f));
    g.fillRoundedRectangle (bounds, wellRadius);

    juce::Graphics::ScopedSaveState saveWaveform (g);
    juce::Path clipPath;
    clipPath.addRoundedRectangle (bounds.expanded (1.0f, 1.0f), wellRadius);
    g.reduceClipRegion (clipPath, {});


    // Unified gradient border
    {
        juce::Path borderPath;
        borderPath.addRoundedRectangle (bounds.reduced (0.4f),
                                        juce::jmax (0.0f, wellRadius - 0.5f));

        juce::Path outline;
        juce::PathStrokeType (1.0f,
                              juce::PathStrokeType::curved,
                              juce::PathStrokeType::butt)
            .createStrokedPath (outline, borderPath);

        juce::ColourGradient borderGrad (
            juce::Colours::white.withAlpha (0.15f),
            bounds.getX(), bounds.getY(),
            juce::Colours::white.withAlpha (0.5f),
            bounds.getX(), bounds.getBottom(),
            false);
        borderGrad.addColour (0.0, juce::Colours::grey.withAlpha (0.35f));

        g.setGradientFill (borderGrad);
        g.fillPath (outline);
    }


    auto& thumbnail = slot.getThumbnail();
    const float rulerHeight = 20.0f * scale;
    auto waveformBounds = getWaveformBounds();

    const bool hasWaveform = (thumbnail.getNumChannels() > 0 &&
                              thumbnail.getTotalLength() > 0.0);

    if (hasWaveform)
    {
        const auto drawArea = waveformBounds.reduced (4.0f, 4.0f);
        const int numSteps = juce::jmax (1, juce::roundToInt (drawArea.getWidth() * 2.0f));
        const double totalLen = thumbnail.getTotalLength();
        const float midY = drawArea.getCentreY();
        const float halfH = juce::jmax (1.0f, drawArea.getHeight() * 0.5f);

        juce::Path wavePath;
        bool pathStarted = false;

        std::vector<float> mins ((size_t) numSteps, 0.0f);
        std::vector<float> maxs ((size_t) numSteps, 0.0f);

        for (int i = 0; i < numSteps; ++i)
        {
            const double t0 = (totalLen * (double) i) / (double) numSteps;
            const double t1 = (totalLen * (double) (i + 1)) / (double) numSteps;

            float minVal = 0.0f;
            float maxVal = 0.0f;
            thumbnail.getApproximateMinMax (t0, t1, 0, minVal, maxVal);

            mins[(size_t) i] = juce::jlimit (-1.0f, 1.0f, minVal);
            maxs[(size_t) i] = juce::jlimit (-1.0f, 1.0f, maxVal);
        }

        for (int i = 0; i < numSteps; ++i)
        {
            const float x = drawArea.getX()
                          + (drawArea.getWidth() * (float) i) / (float) juce::jmax (1, numSteps - 1);
            const float yTop = midY - maxs[(size_t) i] * halfH;

            if (! pathStarted)
            {
                wavePath.startNewSubPath (x, yTop);
                pathStarted = true;
            }
            else
            {
                wavePath.lineTo (x, yTop);
            }
        }

        for (int i = numSteps - 1; i >= 0; --i)
        {
            const float x = drawArea.getX()
                          + (drawArea.getWidth() * (float) i) / (float) juce::jmax (1, numSteps - 1);
            const float yBot = midY - mins[(size_t) i] * halfH;
            wavePath.lineTo (x, yBot);
        }

        wavePath.closeSubPath();

        g.setColour (Theme::greyLight.withAlpha (0.85f));
        g.fillPath (wavePath);

        g.setColour (Theme::greyLight);
        g.strokePath (wavePath, juce::PathStrokeType (0.75f));
    }
    else
    {
        const bool isEmpty = ! slot.isLoaded() && ! slot.isLoading();
        g.setColour (isEmpty ? Theme::textSecondary : Theme::textFaint);
        g.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterRegular()).withHeight (14.0f * scale)));

        const juce::String placeholder =
            isEmpty ? juce::String ("Click to add a reference")
                    : slot.getStatusText();

        g.drawFittedText (placeholder,
                          waveformBounds.toNearestInt().reduced (8),
                          juce::Justification::centred,
                          2);
    }

const bool followActive = slot.isFollowMode();

if (! followActive && hasWaveform)
{
    auto drawOneRegion = [&] (float startNorm, float endNorm,
                              bool isActive, bool isHoveredOrResizing)
    {
        if (endNorm <= startNorm)
            return;

        const auto startX = waveformBounds.getX() + waveformBounds.getWidth() * startNorm;
        const auto endX   = waveformBounds.getX() + waveformBounds.getWidth() * endNorm;

        // Global loop state decides the colour family:
        //   loop enabled  -> red accent (as before)
        //   loop disabled -> neutral grey, so the regions stay visible
        //                    but read as "currently bypassed"
        const bool loopsOn = slot.isLoopEnabled();

        const juce::Colour fillColour = loopsOn
            ? Theme::accentRed
            : Theme::greyLight;

        const juce::Colour edgeColour = loopsOn
            ? Theme::accentRedBright
            : Theme::greyLight;

        // Body fill: brighter for the active region so it reads as
        // "this is the one playback is looping".
        const float fillAlpha = isActive ? 0.45f : 0.22f;
        g.setColour (fillColour.withAlpha (fillAlpha));
        g.fillRect (juce::Rectangle<float> (startX,
                                            waveformBounds.getY(),
                                            endX - startX,
                                            waveformBounds.getHeight()));

        // Edges: bright for active, dimmer for inactive. When the
        // region is hovered / being resized, thicken them so the user
        // can see what they're about to grab.
        const float edgeWidth = isHoveredOrResizing ? 3.0f : 2.0f;
        g.setColour (isActive ? edgeColour
                              : edgeColour.withAlpha (0.55f));
        g.drawLine (startX, waveformBounds.getY(), startX, waveformBounds.getBottom(), edgeWidth);
        g.drawLine (endX,   waveformBounds.getY(), endX,   waveformBounds.getBottom(), edgeWidth);
    };

    // Existing regions. Draw inactive ones first, then the active one
    // on top, so an overlapping active region is never hidden behind
    // an inactive one.
    const int activeIdx = slot.getActiveLoopIndex();
    const int numRegions = slot.getNumLoopRegions();

    for (int i = 0; i < numRegions; ++i)
    {
        if (i == activeIdx)
            continue;

        const auto& r = slot.getLoopRegion (i);
        const bool hovered = (i == hoveredRegionIndex)
                          || (resizingRegionIndex == i);
        drawOneRegion (r.startNorm, r.endNorm, false, hovered);
    }

    if (activeIdx >= 0 && activeIdx < numRegions)
    {
        const auto& r = slot.getLoopRegion (activeIdx);
        const bool hovered = (activeIdx == hoveredRegionIndex)
                          || (resizingRegionIndex == activeIdx);
        drawOneRegion (r.startNorm, r.endNorm, true, hovered);
    }

    // In-progress creation preview (shift-drag from scratch).
    if (creatingRegion)
    {
        const float s = juce::jmin (createStart, createEnd);
        const float e = juce::jmax (createStart, createEnd);
        drawOneRegion (s, e, true, true);
    }

    // In-progress resize preview.
    if (resizingRegionIndex >= 0)
    {
        const float s = juce::jmin (resizeStart, resizeEnd);
        const float e = juce::jmax (resizeStart, resizeEnd);
        drawOneRegion (s, e, true, true);
    }

    // × close boxes, drawn last so they sit on top of everything else
    // in the waveform area. Shown for every region when the pointer is
    // anywhere over the waveform area AND looping is enabled. When
    // looping is off, the regions are inert (clicks there just seek),
    // so the × would be misleading — hide it. Also not shown in Follow
    // mode, where regions are disabled.
    const bool pointerInWaveformArea =
        waveformBounds.contains (getMouseXYRelative().toFloat());

    if (pointerInWaveformArea && slot.isLoopEnabled())
    {
        for (int i = 0; i < numRegions; ++i)
        {
            const auto box = getCloseBoxBounds (i);

            if (box.isEmpty())
                continue;

            // Small rounded background so the × reads against the
            // waveform. Slightly brighter on the active region.
            const bool active = (i == activeIdx);
            g.setColour ((active ? Theme::accentRedBright : Theme::panel)
                             .withAlpha (0.85f));
            g.fillRoundedRectangle (box, 3.0f);

            g.setColour (active ? juce::Colours::white : Theme::greyLight);
            const float pad = box.getWidth() * 0.25f;
            const auto xArea = box.reduced (pad);
            g.drawLine (xArea.getX(), xArea.getY(),
                        xArea.getRight(), xArea.getBottom(), 1.6f);
            g.drawLine (xArea.getRight(), xArea.getY(),
                        xArea.getX(), xArea.getBottom(), 1.6f);
        }
    }
}

    const auto playheadX =
        waveformBounds.getX() +
        waveformBounds.getWidth() * slot.getNormalizedPosition();

    g.setColour (Theme::accentRedBright);
    g.drawLine (playheadX, waveformBounds.getY(), playheadX, waveformBounds.getBottom(), 2.0f);

    // Second top shadow (over the waveform, loop, and playhead)
    {
        juce::Graphics::ScopedSaveState save (g);
        juce::Path clip;
        clip.addRoundedRectangle (bounds, wellRadius);
        g.reduceClipRegion (clip, {});

        const float shadowHeight = 10.0f;
        juce::ColourGradient topShadow (
            juce::Colours::black.withAlpha (0.0f),
            bounds.getX(), bounds.getY(),
            juce::Colours::black.withAlpha (0.0f),
            bounds.getX(), bounds.getY() + shadowHeight,
            false);
        topShadow.addColour (0.15, juce::Colours::black.withAlpha (0.55f));
        topShadow.addColour (0.40, juce::Colours::black.withAlpha (0.30f));
        topShadow.addColour (0.70, juce::Colours::black.withAlpha (0.12f));
        g.setGradientFill (topShadow);
        g.fillRect (bounds.withHeight (shadowHeight + 1.0f));
    }

        // Inner shadow — all four sides, offset downward so the top reads
    // as the deepest edge, matching the analyser's recessed well.
    {
        juce::Graphics::ScopedSaveState save (g);

        juce::Path shadowClip;
        shadowClip.addRoundedRectangle (bounds, wellRadius);
        g.reduceClipRegion (shadowClip, {});

        const float topFade    = 14.0f;
        const float bottomFade = 10.0f;
        const float sideFade   = 12.0f;

        // Top: strongest shadow, darkens from the top edge downward.
        {
            juce::ColourGradient grad (
                juce::Colours::black.withAlpha (0.55f),
                bounds.getX(), bounds.getY(),
                juce::Colours::black.withAlpha (0.0f),
                bounds.getX(), bounds.getY() + topFade,
                false);
            grad.addColour (0.25, juce::Colours::black.withAlpha (0.30f));
            grad.addColour (0.60, juce::Colours::black.withAlpha (0.12f));
            g.setGradientFill (grad);
            g.fillRect (bounds.withHeight (topFade + 1.0f));
        }

        // Bottom: lighter shadow, fades upward. Slight darkening here
        // completes the rounded well feel.
        {
            juce::ColourGradient grad (
                juce::Colours::black.withAlpha (0.30f),
                bounds.getX(), bounds.getBottom(),
                juce::Colours::black.withAlpha (0.0f),
                bounds.getX(), bounds.getBottom() - bottomFade,
                false);
            grad.addColour (0.40, juce::Colours::black.withAlpha (0.08f));
            g.setGradientFill (grad);
            g.fillRect (juce::Rectangle<float> (
                bounds.getX(),
                bounds.getBottom() - bottomFade,
                bounds.getWidth(),
                bottomFade));
        }

        // Left side: shadow hugging the left edge, fading right.
        {
            juce::ColourGradient grad (
                juce::Colours::black.withAlpha (0.35f),
                bounds.getX(), bounds.getY(),
                juce::Colours::black.withAlpha (0.0f),
                bounds.getX() + sideFade, bounds.getY(),
                false);
            grad.addColour (0.35, juce::Colours::black.withAlpha (0.15f));
            g.setGradientFill (grad);
            g.fillRect (juce::Rectangle<float> (
                bounds.getX(),
                bounds.getY(),
                sideFade,
                bounds.getHeight()));
        }

        // Right side: shadow hugging the right edge, fading left.
        {
            juce::ColourGradient grad (
                juce::Colours::black.withAlpha (0.35f),
                bounds.getRight(), bounds.getY(),
                juce::Colours::black.withAlpha (0.0f),
                bounds.getRight() - sideFade, bounds.getY(),
                false);
            grad.addColour (0.35, juce::Colours::black.withAlpha (0.15f));
            g.setGradientFill (grad);
            g.fillRect (juce::Rectangle<float> (
                bounds.getRight() - sideFade,
                bounds.getY(),
                sideFade,
                bounds.getHeight()));
        }
    }

    drawRuler (g, bounds, rulerHeight);


}
    


//==============================================================================

void WaveformView::drawRuler (juce::Graphics& g, juce::Rectangle<float> bounds, float rulerHeight)
{
    auto rulerBounds = bounds;
    rulerBounds.removeFromTop (bounds.getHeight() - rulerHeight);
    rulerBounds = rulerBounds.reduced (4, 2);

    const double length = slot.getLengthSeconds();

    if (length <= 0.0)
    {
        g.setColour (Theme::textFaint);
        g.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterRegular()).withHeight (12.0f * scale)));
        g.drawFittedText ("--:--", rulerBounds.toNearestInt(), juce::Justification::centred, 1);
        return;
    }

    const double totalWidth = rulerBounds.getWidth();
    const double pixelsPerSecond = totalWidth / length;

    // Pick the smallest interval whose spacing exceeds ~40 px. If even
    // the largest interval is too dense, fall back to the largest.
    const double intervals[] = { 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0 };
    constexpr int numIntervals = (int) (sizeof (intervals) / sizeof (intervals[0]));

    double intervalSeconds = intervals[numIntervals - 1];

    for (int i = 0; i < numIntervals; ++i)
    {
        if (pixelsPerSecond * intervals[i] > 40.0)
        {
            intervalSeconds = intervals[i];
            break;
        }
    }

    g.setColour (Theme::textSecondary);
    g.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterBold()).withHeight (11.0f * scale)));

    const int labelBoxWidth = 60;
    const int labelBoxHeight = (int) (rulerBounds.getHeight() - 8.0f + 2);

    auto makeLabelRect = [&] (double tickX, int edgeBehavior) -> juce::Rectangle<int>
    {
        const int rulerLeft  = (int) rulerBounds.getX();
        const int rulerRight = (int) rulerBounds.getRight();

        int rectX;
        const int rectW = labelBoxWidth;

        if (edgeBehavior == 1)
            rectX = rulerLeft;
        else if (edgeBehavior == 2)
            rectX = rulerRight - labelBoxWidth;
        else
            rectX = (int) tickX - labelBoxWidth / 2;

        if (rectX < rulerLeft)
            rectX = rulerLeft;
        if (rectX + rectW > rulerRight)
            rectX = rulerRight - rectW;

        return juce::Rectangle<int> (rectX,
                                     (int) rulerBounds.getY() - 1,
                                     rectW,
                                     labelBoxHeight);
    };

    auto justificationForEdge = [] (int edgeBehavior) -> juce::Justification
    {
        switch (edgeBehavior)
        {
            case 1:  return juce::Justification::centredLeft;
            case 2:  return juce::Justification::centredRight;
            default: return juce::Justification::centred;
        }
    };

    double currentTime = 0.0;
    int tickCount = 0;

    while (currentTime < length - 0.001)
    {
        const double x = rulerBounds.getX() + (currentTime / length) * totalWidth;

        const bool isMajorTick = (tickCount % 5 == 0);
        const float tickHeight = isMajorTick ? 8.0f : 4.0f;
        const float tickAlpha = isMajorTick ? 0.7f : 0.4f;

        g.setColour (Theme::textSecondary.withMultipliedAlpha (tickAlpha));
        g.drawLine ((float) x,
                    rulerBounds.getBottom() - tickHeight,
                    (float) x,
                    rulerBounds.getBottom(),
                    1.5f);

        // Only draw a text label if this tick is far enough from
        // the right edge that it won't collide with the end label.
        const bool nearRightEdge = (length - currentTime) < (intervalSeconds * 1.5);

        if (isMajorTick && ! nearRightEdge)
        {
            const juce::String label = TimeFormat::mmSs (currentTime);

            g.setColour (Theme::textPrimary);
            g.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterBold()).withHeight (12.0f * scale)));

            int edgeBehavior = 0;
            if (tickCount == 0)
                edgeBehavior = 1;

            const auto labelRect = makeLabelRect (x, edgeBehavior);
            const auto just = justificationForEdge (edgeBehavior);

            g.drawFittedText (label, labelRect, just, 1);
        }

        currentTime += intervalSeconds;
        tickCount++;
    }

    // Single end-of-track label, always drawn at the right edge.
    {
        const double x = rulerBounds.getX() + totalWidth;
        const juce::String label = TimeFormat::mmSs (length);

        g.setColour (Theme::textPrimary);
        g.setFont (juce::Font (juce::FontOptions (ReferenceMaxLookAndFeel::getInterBold()).withHeight (12.0f * scale)));

        const auto labelRect = makeLabelRect (x, 2);
        g.drawFittedText (label, labelRect, juce::Justification::centredRight, 1);
    }
}

//==============================================================================

float WaveformView::xToNormalized (float x) const
{
    const auto width = (float) juce::jmax (1, getWidth());
    return juce::jlimit (0.0f, 1.0f, x / width);
}



void WaveformView::beginCreatingRegion (const juce::MouseEvent& event)
{
    dragMode = DragMode::creatingRegion;
    creatingRegion = true;
    createStart = xToNormalized (event.position.x);
    createEnd   = createStart;

    fireLoopRangePreview();
    repaint();
}

void WaveformView::updateCreatingRegion (const juce::MouseEvent& event)
{
    createEnd = xToNormalized (event.position.x);

    fireLoopRangePreview();
    repaint();
}

void WaveformView::finishCreatingRegion()
{
    dragMode = DragMode::none;
    creatingRegion = false;

    const float s = juce::jmin (createStart, createEnd);
    const float e = juce::jmax (createStart, createEnd);

    if (e - s >= minLoopWidthNorm)
    {
        slot.addLoopRegion (s, e);
        slot.setLoopEnabled (true);
    }
    else
    {
        // Too small to commit. Clear the owner's preview.
        if (onLoopRangePreviewChanged != nullptr)
            onLoopRangePreviewChanged (-1.0f, -1.0f);
    }

    refreshCursor();
    repaint();
}

void WaveformView::startResizingEdge (int regionIndex, bool isStartEdge)
{
    dragMode = DragMode::resizingEdge;
    resizingRegionIndex = regionIndex;
    resizingStartEdge   = isStartEdge;

    const auto& r = slot.getLoopRegion (regionIndex);
    resizeStart = r.startNorm;
    resizeEnd   = r.endNorm;

    fireLoopRangePreview();
}

void WaveformView::moveResizingEdge (const juce::MouseEvent& event)
{
    if (resizingRegionIndex < 0)
        return;

    const float x = xToNormalized (event.position.x);

    if (resizingStartEdge)
    {
        resizeStart = juce::jlimit (0.0f, 1.0f,
                                    juce::jmin (x, resizeEnd - minEdgeDragWidthNorm));
    }
    else
    {
        resizeEnd = juce::jlimit (0.0f, 1.0f,
                                  juce::jmax (x, resizeStart + minEdgeDragWidthNorm));
    }

    fireLoopRangePreview();
    repaint();
}

void WaveformView::finishResizingEdge()
{
    dragMode = DragMode::none;

    if (resizingRegionIndex >= 0)
    {
        // Remove the region and re-add it with the new bounds. Doing it
        // this way reuses the existing vector plumbing and keeps the
        // active index bookkeeping inside ReferenceSlot.
        const int idx = resizingRegionIndex;

        // addLoopRegion appends a new one and makes it active; we want
        // to keep the existing region at `idx`. Replace in place by
        // adding the new one and deleting the old one at the end.
        //
        // Simpler and clearer: call selectLoopRegion(idx) to make sure
        // it's active, then setLoopRangeNormalized() updates it in
        // place (see ReferenceSlot.cpp — that method edits the active
        // region if there is one).
        slot.selectLoopRegion (idx);
        slot.setLoopRangeNormalized (resizeStart, resizeEnd);
    }

    resizingRegionIndex = -1;
    resizingStartEdge   = false;

    refreshCursor();
    repaint();
}

//==============================================================================

void WaveformView::refreshCursor()
{
    if (dragMode == DragMode::resizingEdge)
        return;

    // Only show the resize cursor when the edge is actually grabbable,
    // i.e. when loops are enabled. When looping is off, regions are
    // inert, so the cursor stays neutral everywhere.
    const bool edgeGrabbable = slot.isLoopEnabled()
                            && hoveredEdge != LoopEdge::none;

    setMouseCursor (edgeGrabbable
                        ? juce::MouseCursor::LeftRightResizeCursor
                        : juce::MouseCursor::NormalCursor);
}

void WaveformView::fireLoopRangePreview()
{
    if (onLoopRangePreviewChanged == nullptr)
        return;

    // Preview values come from whichever gesture is in progress:
    // creating a new region, or resizing an existing one.
    if (creatingRegion)
    {
        const float s = juce::jmin (createStart, createEnd);
        const float e = juce::jmax (createStart, createEnd);
        onLoopRangePreviewChanged (s, e);
    }
    else if (resizingRegionIndex >= 0)
    {
        const float s = juce::jmin (resizeStart, resizeEnd);
        const float e = juce::jmax (resizeStart, resizeEnd);
        onLoopRangePreviewChanged (s, e);
    }
}

//==============================================================================

void WaveformView::mouseDown (const juce::MouseEvent& event)
{
    // Empty slot: any click opens the file chooser.
    if (! slot.isLoaded())
    {
        if (onEmptyClicked != nullptr)
            onEmptyClicked();

        return;
    }

    // Loop interaction is disabled while Follow is active; the only
    // thing left to do is seek. (Shift+drag is also blocked here — you
    // can't create regions while following.)
    if (slot.isFollowMode())
    {
        seekToMouse (event);
        return;
    }

    // Shift+drag always creates a new region, regardless of whether
    // Loop is currently enabled. This is the "draw a loop" gesture —
    // there's no reason to require the user to press Loop first, and
    // finishCreatingRegion() will auto-enable Loop after the drag
    // commits. Placed BEFORE the disabled-loop early-out so it works
    // when looping is off.
    if (event.mods.isShiftDown())
    {
        beginCreatingRegion (event);
        return;
    }

    // Loops disabled: regions are inert. Clicking anywhere — including
    // inside a region or on its edges / × — just seeks the playhead,
    // exactly as if no regions existed.
    if (! slot.isLoopEnabled())
    {
        dragMode = DragMode::seeking;
        seekToMouse (event);
        return;
    }

    // 1. × on a region: delete it.
    const auto hit = hitTestRegions (event.position);

    if (hit.onCloseBox)
    {
        slot.removeLoopRegion (hit.regionIndex);

        hoveredRegionIndex = -1;
        hoveredEdge = LoopEdge::none;
        refreshCursor();

        repaint();
        return;
    }

    // 2. Edge of a region: start resizing it. Also select it first, so
    //    the status text and the active highlight follow the drag.
    if (hit.regionIndex >= 0 && (hit.onStartEdge || hit.onEndEdge))
    {
        slot.selectLoopRegion (hit.regionIndex);
        startResizingEdge (hit.regionIndex, hit.onStartEdge);
        return;
    }

    // 3. Body of a region (no edge): select it. Does not seek; the
    //    playhead stays where it is.
    if (hit.regionIndex >= 0)
    {
        slot.selectLoopRegion (hit.regionIndex);
        repaint();
        return;
    }

    // 4. Anywhere else: seek the playhead. Start a seek-drag so the
    //    user can scrub.
    dragMode = DragMode::seeking;
    seekToMouse (event);
}

void WaveformView::mouseMove (const juce::MouseEvent& event)
{
    // Update hover state for cursor + × visibility.
    if (slot.isLoaded() && ! slot.isFollowMode() && slot.isLoopEnabled())
    {
        const auto hit = hitTestRegions (event.position);

        const int newHoveredRegion = hit.regionIndex;
        LoopEdge newHoveredEdge = LoopEdge::none;

        if (hit.onStartEdge)
            newHoveredEdge = LoopEdge::start;
        else if (hit.onEndEdge)
            newHoveredEdge = LoopEdge::end;

        if (newHoveredRegion != hoveredRegionIndex
            || newHoveredEdge != hoveredEdge)
        {
            hoveredRegionIndex = newHoveredRegion;
            hoveredEdge = newHoveredEdge;
            repaint();
        }
    }
    else if (hoveredRegionIndex != -1)
    {
        hoveredRegionIndex = -1;
        hoveredEdge = LoopEdge::none;
        repaint();
    }

    refreshCursor();
}

void WaveformView::mouseExit (const juce::MouseEvent&)
{
    if (dragMode != DragMode::none)
        return;

    hoveredRegionIndex = -1;
    hoveredEdge = LoopEdge::none;
    setMouseCursor (juce::MouseCursor::NormalCursor);
    repaint();
}

void WaveformView::mouseDrag (const juce::MouseEvent& event)
{
    switch (dragMode)
    {
        case DragMode::creatingRegion:
            updateCreatingRegion (event);
            return;

        case DragMode::resizingEdge:
            moveResizingEdge (event);
            return;

        case DragMode::seeking:
            seekToMouse (event);
            return;

        case DragMode::none:
        default:
            return;
    }
}

void WaveformView::mouseUp (const juce::MouseEvent&)
{
    switch (dragMode)
    {
        case DragMode::creatingRegion:
            finishCreatingRegion();
            return;

        case DragMode::resizingEdge:
            finishResizingEdge();
            return;

        case DragMode::seeking:
            dragMode = DragMode::none;
            refreshCursor();
            return;

        case DragMode::none:
        default:
            return;
    }
}

void WaveformView::mouseDoubleClick (const juce::MouseEvent&)
{
    if (! slot.isLoaded())
        return;

    if (slot.isFollowMode())
        return;

    // Double-click on empty waveform area (not on a region, not on the
    // ×): toggle loop enable/disable, matching the Loop button. This
    // preserves the old "double-click clears the loop" convenience in a
    // way that still makes sense with multiple regions.
    const auto hit = hitTestRegions (getMouseXYRelative().toFloat());

    if (hit.regionIndex >= 0)
        return;   // double-click on a region: ignore

    if (slot.isLoopEnabled())
        slot.setLoopEnabled (false);
    else
        slot.setLoopEnabled (true);

    refreshCursor();
    repaint();
}

void WaveformView::mouseWheelMove (const juce::MouseEvent&,
                                   const juce::MouseWheelDetails& wheel)
{
    if (slot.isLoaded() && wheel.deltaY != 0.0f)
    {
        const float newPos = juce::jlimit (0.0f, 1.0f,
            slot.getNormalizedPosition() + wheel.deltaY * 0.01f);
        slot.setNormalizedPosition (newPos);
        repaint();
    }
}

//==============================================================================

void WaveformView::seekToMouse (const juce::MouseEvent& event)
{
    if (! slot.isLoaded())
        return;

    const auto proportion = xToNormalized (event.position.x);
    slot.setNormalizedPosition (proportion);
    repaint();
}




juce::Rectangle<float> WaveformView::getCloseBoxBounds (int regionIndex) const
{
    if (regionIndex < 0 || regionIndex >= slot.getNumLoopRegions())
        return {};

    const auto& r = slot.getLoopRegion (regionIndex);
    const auto wf = getWaveformBounds();

    const float startX = wf.getX() + wf.getWidth() * r.startNorm;
    const float endX   = wf.getX() + wf.getWidth() * r.endNorm;

    const float boxSize = closeBoxSizePx * scale;

    // Too narrow to host a box that doesn't overlap the other edge or
    // fall outside the region: skip drawing it.
    if (endX - startX < boxSize + 4.0f * scale)
        return {};

    // Top-right corner of the region, inset slightly so it doesn't sit
    // flush against the region's end line.
    return juce::Rectangle<float> (endX - boxSize - 2.0f * scale,
                                   wf.getY() + 2.0f * scale,
                                   boxSize,
                                   boxSize);
}

WaveformView::RegionHit WaveformView::hitTestRegions (juce::Point<float> pos) const
{
    RegionHit hit;

    const int numRegions = slot.getNumLoopRegions();

    if (numRegions <= 0)
        return hit;

    // First pass: × boxes. They win over everything else, so a click on
    // the × of an inactive region deletes it without also selecting it.
    for (int i = numRegions - 1; i >= 0; --i)
    {
        const auto box = getCloseBoxBounds (i);

        if (! box.isEmpty() && box.contains (pos))
        {
            hit.regionIndex = i;
            hit.onCloseBox = true;
            return hit;
        }
    }

    const auto wf = getWaveformBounds();

    if (! wf.contains (pos))
        return hit;

    // Second pass: region bodies, topmost (active) first, then the rest
    // in reverse index order so the most recently drawn overlapping
    // region is the one picked.
    const int activeIdx = slot.getActiveLoopIndex();

    auto tryRegion = [&] (int i) -> bool
    {
        const auto& r = slot.getLoopRegion (i);
        const float startX = wf.getX() + wf.getWidth() * r.startNorm;
        const float endX   = wf.getX() + wf.getWidth() * r.endNorm;

        if (pos.x < startX || pos.x > endX)
            return false;

        hit.regionIndex = i;

        // Edge hit-test. Nearest edge wins when both are within reach.
        const float distStart = std::abs (pos.x - startX);
        const float distEnd   = std::abs (pos.x - endX);
        const bool onStart = distStart <= edgeGrabRadiusPx;
        const bool onEnd   = distEnd   <= edgeGrabRadiusPx;

        if (onStart && onEnd)
        {
            if (distStart <= distEnd)
                hit.onStartEdge = true;
            else
                hit.onEndEdge = true;
        }
        else if (onStart)
            hit.onStartEdge = true;
        else if (onEnd)
            hit.onEndEdge = true;

        return true;
    };

    if (activeIdx >= 0 && activeIdx < numRegions && tryRegion (activeIdx))
        return hit;

    for (int i = numRegions - 1; i >= 0; --i)
    {
        if (i == activeIdx)
            continue;

        if (tryRegion (i))
            return hit;
    }

    return hit;
}


//==============================================================================

void WaveformView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    repaint();
}

void WaveformView::timerCallback()
{
    if (slot.isLoaded() && slot.isPlaying())
        repaint();
    else if (! slot.isLoading())
        repaint();
}