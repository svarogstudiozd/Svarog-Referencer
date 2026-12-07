#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <memory>

class SpectrumAnalyzer
{
public:
    // The analysis uses ONE fixed transform size — a 16384-point (order 14)
    // window, ~340 ms at 48 kHz — for every resolution setting. Because the
    // window never changes, every mode moves at exactly the same speed and
    // reacts to transients identically. That is the whole point of the
    // FabFilter-style control: the low/mid/max button changes only how much
    // of that same analysis is drawn, not how fast it responds.
    //
    // "Detail" is controlled by how many real FFT bins are folded into one
    // displayed point (see setDetailFactor). The whole set sits one step
    // coarser than it used to, so "low" is roughly as detailed as the old
    // "mid" and the new "max" no longer shows per-bin detail:
    //
    //   low  -> factor 8  (2048-transform detail: 1024 points, ~23 Hz)
    //   mid  -> factor 4  (4096-transform detail: 2048 points, ~12 Hz)
    //   max  -> factor 2  (8192-transform detail: 4096 points, ~5.9 Hz)
    //
    // Folding adjacent bins by *averaging* coarsens the curve and keeps the
    // coarse modes calm. The fold is the ONLY thing that touches the data:
    // there is no wide cross-bin kernel any more, so real bass detail is
    // preserved. The rounded, corner-free look comes from the display,
    // which joins the folded points with a monotone cubic spline in screen
    // space (see SpectrumDisplay::drawCurve).
    //
    // The buffers below are sized for a 32768-point transform so the order
    // can still be changed at runtime without reallocating; only the active
    // numBins are processed each frame.
    static constexpr int maxFftOrder = 15;              // 32768
    static constexpr int maxFftSize  = 1 << maxFftOrder;
    static constexpr int maxNumBins  = maxFftSize / 2;  // 16384

    // Fixed analysis window used by the display for every resolution mode.
    // Everything above the display's detail fold runs at this size, so the
    // time response is identical for low, mid and max.
    static constexpr int analysisOrder = 14;            // 16384
    static constexpr int analysisSize  = 1 << analysisOrder;
    static constexpr int analysisBins  = analysisSize / 2;  // 8192

    // Smallest transform we will ever ask for. Below this the low end has
    // too few bins to be worth drawing.
    static constexpr int minFftOrder = 10;              // 1024

    SpectrumAnalyzer();

    void prepare (double sampleRate);
    void reset();

    // Switch the transform size at runtime. Rebuilds the FFT and window
    // with the new order and clears the traces so nothing stale shows
    // while the new transform refills. Cheap and infrequent (only on a
    // resolution-button press), so it is safe to call from the UI thread.
    void setFftOrder (int order);

    // Fold `factor` adjacent real FFT bins into one displayed point. This
    // is what the low/mid/max button drives: 8 = 2048 detail (low),
    // 4 = 4096 detail (mid), 2 = 8192 detail (max). The analysis window is
    // unaffected, so every factor moves at the same speed. Values are
    // clamped to [1, 8]; the display-facing getters below report the
    // folded (displayed) bin count and width.
    void setDetailFactor (int factor);
    int  getDetailFactor() const noexcept { return detailFactor; }

    void pushSamples (const juce::AudioBuffer<float>& buffer, int startSample, int numSamples);
    void computeSpectrum();

    // Peak-hold trace — the stroked line.
    //
    // Ballistics: instantaneous attack (jumps to a new higher value
    // immediately), a fixed hold at the peak for peakHoldMs, then a slow
    // release whose speed scales with the detail setting (see
    // releaseScaleForDetail): low lingers longest, max falls fastest. This
    // produces the "peak marker that lingers then falls" behaviour that DAW
    // peak meters use, and it tracks the fill closely the rest of the time.
    //
    // All of the display getters below take a *displayed* bin index, i.e.
    // an index in [0, getNumBins()), where adjacent real bins have already
    // been folded together by the current detail factor.
    float getPeakHoldDb (int bin) const noexcept { return peakHoldOutDb[(size_t) bin]; }

    // Peak-since-reset trace, used by the display's hover tooltip.
    // Independent of the peak-hold line: this one never releases, it
    // just keeps climbing until resetPeaks() is called.
    float getPeakDb (int bin) const noexcept { return peakOutDb[(size_t) bin]; }

    // Display fill trace — the top edge of the translucent fill.
    //
    // A short max-hold: it latches instantly to a new high (so it never
    // reads below what is really there), holds very briefly, then releases.
    // This is the same shape as the peak-hold line but with a shorter hold
    // and a faster release, so the fill settles quicker than the peak line —
    // and, because it only ever follows upward steps, it stops pumping on a
    // steady tone.
    float getDisplayDb (int bin) const noexcept { return displayOutDb[(size_t) bin]; }

    // Delta-view trace — used by the display only in delta mode.
    //
    // Deliberately *not* the peak-hold trace: it has a quick attack and a
    // plain exponential release, with no hold phase and no slow-decay phase.
    // The shaded delta region therefore swells on a change and then settles
    // smoothly, instead of hanging at the peak and dropping like a meter.
    // The release is scaled by the detail setting like everything else, so
    // mid/low settle even more gently (see releaseScaleForDetail).
    float getDeltaDb (int bin) const noexcept { return deltaOutDb[(size_t) bin]; }

    // Zero out the peak-since-reset trace. Called by the display when
    // the mouse enters the spectrum plot so the tooltip shows peaks
    // accumulated since entry.
    void resetPeaks();

    double getSampleRate() const noexcept { return sampleRate; }

    // Number of *displayed* bins and their width. These fold the real FFT
    // bins by the current detail factor, so the display sees a smaller,
    // coarser set of points for low/mid while the transform underneath is
    // always the same 16384-point window.
    int    getNumBins()    const noexcept { return numBins / detailFactor; }
    double getBinHz()      const noexcept { return binHz * (double) detailFactor; }

    // Real transform size (the fixed 16384-point analysis window).
    int    getFftSize()    const noexcept { return fftSize; }

private:
    double sampleRate = 48000.0;

    // Active transform size. fftSize == 1 << fftOrder; numBins ==
    // fftSize / 2; binHz == sampleRate / fftSize. These change only through
    // setFftOrder() / prepare(). The display keeps this pinned at
    // analysisOrder (16384) so the speed is constant across resolutions.
    int    fftOrder = analysisOrder;              // 14 — fixed analysis window
    int    fftSize  = 1 << analysisOrder;         // 16384
    int    numBins  = (1 << analysisOrder) / 2;   // 8192
    double binHz    = 48000.0 / (double) analysisSize;

    // How many real bins are folded into one displayed point. Defaults to
    // 4 (the display's default "mid" setting); 2 = max detail, 8 = low.
    int    detailFactor = 4;

    // The ring buffer always holds the largest transform's worth of history
    // so a larger FFT can be switched to at any time without losing the
    // recent past.
    juce::AudioBuffer<float> ringBuffer;   // mono, maxFftSize samples, rolling
    int writeIndex = 0;

    // Heap-owned so the transform and window can be rebuilt for a new
    // order at runtime. Recreated only on a resolution change.
    std::unique_ptr<juce::dsp::FFT> fft;
    std::unique_ptr<juce::dsp::WindowingFunction<float>> window;

    // The FFT runs in place: the time-domain frame is written into the
    // first fftSize slots of fftWork, windowed there, and the transform
    // overwrites them with the magnitude spectrum. Sized for the largest
    // transform. Several evenly-offset frames are processed per tick (see
    // computeSpectrum) and their power is averaged for a stable reading.
    std::array<float, maxFftSize * 2> fftWork {};

    // Scratch accumulator for the overlapped windows' magnitude-squared
    // (power) within one tick. powerSmooth holds the running temporal
    // average of this — the phase-stable magnitude estimate the traces are
    // drawn from.
    std::array<float, maxNumBins> powerAccum {};
    std::array<float, maxNumBins> powerSmooth {};

    // Traces, sized for the largest transform; only numBins are active.

    // Display-fill state — a short max-hold (see displayHoldMs in the .cpp).
    // The fill latches to each new high, holds briefly, then releases; its
    // hold is shorter than the peak-hold line's, so the fill settles faster.
    std::array<float, maxNumBins>       displayDb {};
    std::array<juce::int64, maxNumBins> displayHoldStartMs {};

    // Delta-view trace state (quick attack, plain release — no hold).
    std::array<float, maxNumBins> deltaDb {};

    // Peak-hold line state — a longer max-hold than the fill.
    std::array<float, maxNumBins>   peakHoldDb {};
    // Per-bin timestamp (ms) of the last time the peak-hold line
    // captured a new high. Used to know when the hold expires.
    std::array<juce::int64, maxNumBins> peakHoldStartMs {};

    // Peak-since-reset (tooltip) state.
    std::array<float, maxNumBins> peakDb {};

    // Folded, display-facing traces. The per-bin passes above fill the
    // arrays at the real FFT resolution; then adjacent bins are averaged
    // into these by the current detail factor (1/2/4). The display only
    // ever reads these, indexed by a displayed-bin index.
    std::array<float, maxNumBins> displayOutDb {};
    std::array<float, maxNumBins> deltaOutDb {};
    std::array<float, maxNumBins> peakHoldOutDb {};
    std::array<float, maxNumBins> peakOutDb {};

    // Rebuild the folded display traces from the per-bin traces using the
    // current detail factor. Called at the end of computeSpectrum() and
    // whenever the factor changes, so the first repaint after a resolution
    // change is already correct.
    void foldTraces();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectrumAnalyzer)
};