#pragma once

#include "ReferenceSlot.h"
#include <functional>

class WaveformView : public juce::Component,
                     public juce::ChangeListener,
                     private juce::Timer
{
public:
    explicit WaveformView (ReferenceSlot& slotToFollow);
    ~WaveformView() override;

    void paint (juce::Graphics& g) override;

    void mouseDown (const juce::MouseEvent& event) override;
    void mouseMove (const juce::MouseEvent& event) override;
    void mouseExit (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;
    void mouseWheelMove (const juce::MouseEvent& event,
                         const juce::MouseWheelDetails& wheel) override;

    void changeListenerCallback (
        juce::ChangeBroadcaster* source) override;

    // Fires when the user clicks on a slot that has no audio loaded.
    // Owner (ReferenceDetailView) uses this to open the file chooser.
    std::function<void()> onEmptyClicked;

    // Fires while the user is adjusting the loop (shift-drag to create,
    // or dragging an existing edge). Args are the in-progress normalized
    // (start, end) values. Fired with (-1, -1) when a preview ends
    // without committing (e.g. a too-small new selection), so the owner
    // can clear any preview display.
    std::function<void(float, float)> onLoopRangePreviewChanged;

    void setScale (float newScale) { scale = newScale; repaint(); }

private:
    enum class LoopEdge { none, start, end };

    // What the mouse is currently doing.
    enum class DragMode
    {
        none,
        seeking,          // plain click-drag on the waveform
        creatingRegion,   // shift+drag to add a new region
        resizingEdge      // dragging the start/end of an existing region
    };

    void timerCallback() override;
    void drawRuler (juce::Graphics& g, juce::Rectangle<float> bounds, float rulerHeight);

    juce::Rectangle<float> getWaveformBounds() const;

    // Hit-testing against the loop regions (in component coordinates).
    // The × hit-box of each region is checked first, then the region
    // body itself.
    struct RegionHit
    {
        int  regionIndex = -1;     // index into slot.loopRegions, or -1
        bool onCloseBox  = false;  // true if the hit was on the × box
        bool onStartEdge = false;  // true if the hit was on the start edge
        bool onEndEdge   = false;  // true if the hit was on the end edge
    };

    RegionHit hitTestRegions (juce::Point<float> pos) const;

    // Rectangle (in component coordinates) occupied by the × hit-box of
    // a given region. Returned empty if the region is too narrow to fit
    // one sensibly.
    juce::Rectangle<float> getCloseBoxBounds (int regionIndex) const;

    void seekToMouse (const juce::MouseEvent& event);

    // Creating a new region by shift-dragging.
    void beginCreatingRegion (const juce::MouseEvent& event);
    void updateCreatingRegion (const juce::MouseEvent& event);
    void finishCreatingRegion();

    // Resizing an existing region's edge.
    void startResizingEdge (int regionIndex, bool isStartEdge);
    void moveResizingEdge (const juce::MouseEvent& event);
    void finishResizingEdge();

    void refreshCursor();
    void fireLoopRangePreview();
    float xToNormalized (float x) const;

    ReferenceSlot& slot;

    // Mouse state machine.
    DragMode dragMode = DragMode::none;

    // Creating-a-region state.
    bool  creatingRegion = false;
    float createStart = 0.0f;
    float createEnd   = 0.0f;

    // Resizing-an-edge state.
    int   resizingRegionIndex = -1;
    bool  resizingStartEdge   = false;
    float resizeStart         = 0.0f;
    float resizeEnd           = 0.0f;

    // Hover state, for the resize cursor.
    LoopEdge hoveredEdge = LoopEdge::none;
    int      hoveredRegionIndex = -1;

    // How close (in pixels) the pointer must be to a region edge for it
    // to be treated as a grab.
    static constexpr float edgeGrabRadiusPx = 6.0f;

    // Size (in logical pixels, multiplied by `scale`) of the × hit-box.
    static constexpr float closeBoxSizePx = 14.0f;

    // Minimum region width, as a fraction of the file, when creating a
    // new region by shift-drag.
    static constexpr float minLoopWidthNorm = 0.01f;

    // Minimum width when resizing an existing region's edge.
    static constexpr float minEdgeDragWidthNorm = 0.001f;

    float scale = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WaveformView)
};