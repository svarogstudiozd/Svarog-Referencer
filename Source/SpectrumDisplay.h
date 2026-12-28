#pragma once

#include "SpectrumAnalyzer.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include <vector>


// ---- Free-standing class, defined BEFORE SpectrumDisplay ----
class ExpandIconButton : public juce::TextButton
{
public:
    ExpandIconButton()
        : juce::TextButton ("Expand")
    {
        setClickingTogglesState (true);
    }

    void paintButton (juce::Graphics& g,
                      bool shouldDrawButtonAsHighlighted,
                      bool /*shouldDrawButtonAsDown*/) override;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ExpandIconButton)
};

class SpectrumDisplay : public juce::Component,
                        private juce::Timer
{
public:
    SpectrumDisplay();
    ~SpectrumDisplay() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;

    void setAnalyzers (SpectrumAnalyzer* dawAnalyzer,
                       SpectrumAnalyzer* refAnalyzer);

    void setScale (float newScale);

    // Connect to the APVTS so we can read the filter state, and write
    // the crossover frequencies when the user drags them.
    void setApvts (juce::AudioProcessorValueTreeState* apvts);

    // Expand toggle. Fires when the user clicks the expand button.
    // The editor is responsible for actually resizing/hiding layout;
    // this component only reports the intent and displays the state.
    std::function<void (bool)> onExpandToggled;

    // Used by the editor to sync the button state if it changes expanded
    // mode for any reason other than the button (e.g. state restore).
    void setExpanded (bool shouldBeExpanded);
    bool isExpanded() const noexcept { return expanded; }

private:

    enum class LegendEntry { none, daw, ref };

    LegendEntry legendEntryAt (juce::Point<int> position) const;

    juce::Rectangle<int> getDawLegendBounds() const;
    juce::Rectangle<int> getRefLegendBounds() const;

    bool dawVisible = true;
    bool refVisible = true;
    LegendEntry hoveredLegend = LegendEntry::none;

    
    enum class DragTarget { none, lowXover, highXover };

    void timerCallback() override;
    void drawGrid (juce::Graphics& g, juce::Rectangle<float> area) const;

    // Which analyzer trace a curve is drawn from:
    //
    //   display  — the fast fill trace (attack, slow release)
    //   peakHold — the stroked peak-hold line (hold, then slow release)
    //   delta    — the delta view's own trace (quick attack, plain release)
    enum class TraceKind { display, peakHold, delta };

    void drawCurve (juce::Graphics& g,
                    juce::Rectangle<float> area,
                    const SpectrumAnalyzer& analyzer,
                    juce::Colour colour,
                    TraceKind trace,
                    bool strokeOnly = false) const;

    // Build the smoothed, screen-space path for one trace of `analyzer`.
    // Shared by the stroked curves and the delta fill so the shaded band
    // and the outlines are the exact same geometry — the fill's edge and
    // the trace can never drift apart. Also extends the curve out to both
    // plot edges, so a coarse (low) fold that puts its first drawn bin a
    // few hertz in from 20 Hz no longer leaves a notch at the far left.
    void buildTracePath (juce::Rectangle<float> area,
                         const SpectrumAnalyzer& analyzer,
                         TraceKind trace,
                         juce::Path& out) const;

    void drawDeltaFill (juce::Graphics& g,
                        juce::Rectangle<float> area) const;

    void drawLegend (juce::Graphics& g, juce::Rectangle<float> area) const;
    void drawFilterDimming (juce::Graphics& g, juce::Rectangle<float> area) const;

    // Hover tooltip: frequency + DAW and Ref peak dB at the cursor.
    void drawHoverTooltip (juce::Graphics& g) const;

    float xForCrossoverHz (juce::Rectangle<float> plot, float hz) const;
    DragTarget crossoverAtX (float x, juce::Rectangle<float> plot) const;

    void setCursorForHover (DragTarget target);
    void writeCrossover (DragTarget target, float hz, bool sendGesture);

    juce::Rectangle<float> getPlotBounds() const;
    juce::Rectangle<int>   getLegendBounds() const;

    SpectrumAnalyzer* daw = nullptr;
    SpectrumAnalyzer* ref = nullptr;

    juce::AudioProcessorValueTreeState* apvtsRef = nullptr;

    // Cached filter state, refreshed each frame.
    int   filterSoloIndex = 0;
    float filterLowHz     = 250.0f;
    float filterHighHz    = 4000.0f;

    // Drag state.
    DragTarget dragging = DragTarget::none;
    DragTarget hovered  = DragTarget::none;

    // Hover state for the tooltip.
    bool               hoverInPlot = false;
    juce::Point<float> hoverPos;

    static constexpr float grabRadiusPx = 8.0f;
    static constexpr float minRatio = 2.0f;

    juce::Point<float> lastHoverPos;
    juce::uint32 hoverDwellStartMs = 0;   // when the mouse settled here
    static constexpr juce::uint32 hoverDwellMs = 1000;


    // Display-mode buttons.
    juce::TextButton deltaButton;
    std::unique_ptr<ExpandIconButton> expandButton;

    // Displayed low-frequency detail. Cycles low -> mid -> max when the
    // small resolution button is clicked. The analysis window is fixed
    // (see SpectrumAnalyzer::analysisOrder), so all three modes move at the
    // same speed; each step only changes how many points are drawn:
    //
    //   low -> fold 3 (682 points, smoothest)
    //   mid -> fold 2 (1024 points)  [default]
    //   max -> fold 1 (2048 points, every raw bin)
    enum class GraphResolution { low, mid, max };

    juce::TextButton resolutionButton;
    GraphResolution  resolution = GraphResolution::mid;

    // Map the resolution step to a bin-fold factor and push it onto both
    // analyzers. Called on a button press and whenever the analyzers are
    // (re)connected so they match the current button state.
    static int  detailFactorFor (GraphResolution r) noexcept;
    static GraphResolution resolutionForDetailFactor (int factor) noexcept;
    void        applyResolution();

    bool deltaMode = false;
    bool expanded  = false;

    // Scratch for the plotted points of the curve being drawn. Drawing
    // collects one point per pixel (plus one per sparse low-end bin) and
    // then joins them with a smooth spline, so this is reused every frame
    // instead of allocating inside drawCurve().
    mutable std::vector<juce::Point<float>> curveScratch;

    float scale = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectrumDisplay)
};