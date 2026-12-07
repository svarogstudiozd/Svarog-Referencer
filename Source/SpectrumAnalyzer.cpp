#include "SpectrumAnalyzer.h"
#include "Theme.h"

namespace
{
    // The values below are the BASE ("max"-detail) ballistics. The per-detail
    // release multiplier further down slows the release for mid and low, so
    // the coarser, wider points fall more gently and the graph is calmer.
    // Attack is intentionally identical in every mode, so the first response
    // to a transient is always immediate.

    // Peak-hold ballistics.
    //
    // During the hold, the peak decays very slowly (not frozen) so the
    // transition into the release phase is smooth rather than a tear.
    // After the hold elapses, the faster release takes over via a
    // cosine-blended coefficient.
    constexpr float peakHoldMs         = 800.0f;
    constexpr float peakReleaseMs      = 650.0f;     // slow overall release
    constexpr float peakSlowReleaseMs  = 12000.0f;   // very slow during hold

    // Display-fill ballistics — a short max-hold.
    //
    // The fill latches instantly to each new high (so its top edge never
    // sits below the real level), stays put for displayHoldMs, then releases.
    // This is the same hold-and-fall shape as the peak-hold line below, but
    // with a much shorter hold and a faster release, so the fill is always
    // quicker to settle than the peak line. Because it only ever follows
    // upward steps — a steady tone's small frame-to-frame wobble can only
    // push it *up* to the running peak, never pull it down between wobbles —
    // the fill stops pumping, which a plain attack/release follower could not
    // do without going sluggish.
    constexpr float displayHoldMs        = 0.0f;
    constexpr float displayReleaseMs     = 60.0f;
    constexpr float displaySlowReleaseMs = 20.0f;   // during hold (creeps down)

    // Delta-view ballistics. The shaded delta region shows where the DAW
    // curve sits above or below the reference, so it should read as one
    // smooth gesture rather than the hold-and-drop of a peak meter. There
    // is no peak-hold line competing with it in delta mode, so it keeps a
    // gentle attack and a plain exponential release (no hold, no slow-decay
    // phase). The release is scaled by the detail setting like everything
    // else, so mid/low settle even more gently.
    constexpr float deltaAttackMs  = 10.0f;
    constexpr float deltaReleaseMs = 500.0f;

    // Temporal smoothing of the (already phase-stable) power spectrum. A
    // short one-pole average removes the last of the cross-tick noise; both
    // the fill and the peak line read this same smoothed measurement, so
    // neither can run ahead of the other. Kept short so transients still
    // register quickly.
    constexpr float magTimeAvgMs = 0.0f;

    // Per-detail release multiplier. The analysis window is identical for
    // every mode (see analysisOrder), so "smoothness" is purely a visual
    // choice layered on top of it: the coarser the drawn detail, the more
    // slowly its traces are allowed to fall. This is what makes mid read
    // smoother than max and low smoother still, without changing the speed
    // at which the graph reacts.
    //
    //   2 = max -> 1.0x  (the most detail in this set, base release)
    //   4 = mid -> 1.6x  (noticeably calmer)
    //   8 = low -> 2.6x  (coarsest, silkiest)
    float releaseScaleForDetail (int detailFactor) noexcept
    {
        switch (detailFactor)
        {
            case 8:  return 2.6f;
            case 4:  return 1.6f;
            case 2:  return 1.0f;
            default: return 1.0f;
        }
    }

}

SpectrumAnalyzer::SpectrumAnalyzer()
{
    ringBuffer.setSize (1, maxFftSize);
    ringBuffer.clear();
    writeIndex = 0;

    // Build the FFT + window for the default order and clear the traces.
    setFftOrder (fftOrder);
}

void SpectrumAnalyzer::prepare (double newSampleRate)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;

    // binHz depends on the sample rate; fftSize is already valid from the
    // constructor / last setFftOrder().
    binHz = sampleRate / (double) fftSize;

    reset();
}

void SpectrumAnalyzer::setFftOrder (int order)
{
    order = juce::jlimit (minFftOrder, maxFftOrder, order);

    // Nothing to do if the transform is already built for this order.
    if (fft != nullptr && window != nullptr && order == fftOrder)
        return;

    fftOrder = order;
    fftSize  = 1 << order;
    numBins  = fftSize / 2;
    binHz    = sampleRate / (double) fftSize;

    fft    = std::make_unique<juce::dsp::FFT> (order);
    window = std::make_unique<juce::dsp::WindowingFunction<float>> (
                 (size_t) fftSize,
                 juce::dsp::WindowingFunction<float>::hann,
                 false);

    // Wipe the full (max-sized) traces so a size change never shows stale
    // bins from the previous transform. The snap-to-floor logic in
    // computeSpectrum() makes the new traces jump straight to real values
    // on the next frame, so there is no visible ramp.
    displayDb.fill (-120.0f);
    displayHoldStartMs.fill (0);
    deltaDb.fill (-120.0f);
    peakHoldDb.fill (-120.0f);
    peakHoldStartMs.fill (0);
    peakDb.fill (-120.0f);
    displayOutDb.fill (-120.0f);
    deltaOutDb.fill (-120.0f);
    peakHoldOutDb.fill (-120.0f);
    peakOutDb.fill (-120.0f);
    powerSmooth.fill (0.0f);
}

void SpectrumAnalyzer::setDetailFactor (int factor)
{
    factor = juce::jlimit (1, 8, factor);

    if (factor == detailFactor)
        return;

    detailFactor = factor;

    // Rebuild the folded traces immediately so the next repaint (which can
    // happen before the next computeSpectrum tick) is already correct. The
    // underlying transform, window, ring buffer and per-bin history are
    // untouched, so the speed is identical across factors.
    foldTraces();
}

void SpectrumAnalyzer::reset()
{
    ringBuffer.clear();
    fftWork.fill (0.0f);
    displayDb.fill (-120.0f);
    displayHoldStartMs.fill (0);
    deltaDb.fill (-120.0f);
    peakHoldDb.fill (-120.0f);
    peakHoldStartMs.fill (0);
    peakDb.fill (-120.0f);
    displayOutDb.fill (-120.0f);
    deltaOutDb.fill (-120.0f);
    peakHoldOutDb.fill (-120.0f);
    peakOutDb.fill (-120.0f);
    powerSmooth.fill (0.0f);
}

void SpectrumAnalyzer::resetPeaks()
{
    peakDb.fill (-120.0f);
}

void SpectrumAnalyzer::pushSamples (const juce::AudioBuffer<float>& buffer,
                                    int startSample,
                                    int numSamples)
{
    if (numSamples <= 0)
        return;

    const int numChannels = buffer.getNumChannels();
    if (numChannels <= 0)
        return;

    const int chans = juce::jmin (2, numChannels);
    auto* dst = ringBuffer.getWritePointer (0);

    for (int i = 0; i < numSamples; ++i)
    {
        float sum = 0.0f;
        for (int c = 0; c < chans; ++c)
            sum += buffer.getReadPointer (c)[startSample + i];
        sum /= (float) chans;

        dst[writeIndex] = sum;
        writeIndex = (writeIndex + 1) % fftSize;
    }
}

void SpectrumAnalyzer::computeSpectrum()
{
    if (fft == nullptr || window == nullptr || numBins <= 1)
        return;

    // Build the magnitude spectrum from several Hann-windowed frames at
    // equal sub-window offsets, then average their power. This is the trick
    // FabFilter-style analysers use to get a rock-steady reading on a pure
    // sine: a single Hann window's per-bin magnitude depends on where the
    // sine's phase happens to land inside the window, so as the window slides
    // forward the same tone's level breathes up and down. Averaging the power
    // of several evenly-offset windows cancels that phase dependence, so a
    // stable tone reads as one flat level. Four windows (quarter-window
    // offsets) also cancel the residual second-order leakage that two windows
    // left behind for tones sitting between bins.
    //
    // The windows are locked at fixed offsets regardless of the DAW's block
    // size or the 60 Hz repaint timer, so the estimate is also immune to the
    // frame-to-frame timing jitter that made the old single-window graph
    // flicker.
    auto* work = fftWork.data();
    const auto* src = ringBuffer.getReadPointer (0);
    const int ringSize = ringBuffer.getNumSamples();

    auto runWindow = [&] (int start)
    {
        // The transform works on an interleaved complex buffer: zero the
        // unused second half so the imaginary part starts at zero.
        std::fill (work + fftSize, work + fftSize * 2, 0.0f);

        const int tailLen = juce::jmin (fftSize, ringSize - start);
        std::copy (src + start, src + start + tailLen, work);

        if (tailLen < fftSize)
            std::copy (src, src + (fftSize - tailLen), work + tailLen);

        window->multiplyWithWindowingTable (work, (size_t) fftSize);
        fft->performFrequencyOnlyForwardTransform (work, true);   // -> magnitude
    };

    constexpr int numOverlaps = 4;
    const int overlapStep = fftSize / numOverlaps;

    for (int bin = 0; bin < numBins; ++bin)
        powerAccum[(size_t) bin] = 0.0f;

    for (int k = 0; k < numOverlaps; ++k)
    {
        int start = writeIndex - fftSize - k * overlapStep;
        start %= ringSize;
        if (start < 0)
            start += ringSize;

        runWindow (start);

        for (int bin = 0; bin < numBins; ++bin)
            powerAccum[(size_t) bin] += work[bin] * work[bin];   // magnitude^2
    }

    const float overlapInv = 1.0f / (float) numOverlaps;

    // FFT magnitude calibration (unchanged: each window is calibrated the
    // same way, and we average numOverlaps of them).
    const float magnitudeScale = 20.0f / (float) fftSize / 4.0f;

    // Fast trace ballistics (the translucent fill and the peak line).
    constexpr float floorSnapDb = -119.0f;

    const float blockSeconds = Display::blockSeconds;

    // Coarser detail settings fall more slowly (see releaseScaleForDetail),
    // which is what makes mid and low read smoother than max without changing
    // the analysis speed.
    const float releaseScale = releaseScaleForDetail (detailFactor);

    // Peak-hold line release phase (mode-scaled so low lingers longest).
    const float peakReleaseCoeff     = std::exp (-blockSeconds / (peakReleaseMs * releaseScale * 0.001f));
    const float peakSlowReleaseCoeff = std::exp (-blockSeconds / (peakSlowReleaseMs * 0.001f));

    // Display-fill release phase (shorter hold and quicker release than the
    // peak line, so the fill always settles first).
    const float displayReleaseCoeff     = std::exp (-blockSeconds / (displayReleaseMs * releaseScale * 0.001f));
    const float displaySlowReleaseCoeff = std::exp (-blockSeconds / (displaySlowReleaseMs * 0.001f));

    // Temporal smoothing of the power spectrum (see magTimeAvgMs). Both the
    // fill and the peak line read this same smoothed level, so the two move
    // together and neither can run ahead of the other.
    const float timeAvgCoeff = std::exp (-blockSeconds / (magTimeAvgMs * 0.001f));

    // Delta-view coefficients (gentle attack, plain mode-scaled release).
    const float deltaAttackCoeff  = std::exp (-blockSeconds / (deltaAttackMs  * 0.001f));
    const float deltaReleaseCoeff = std::exp (-blockSeconds / (deltaReleaseMs * releaseScale * 0.001f));

    const juce::int64 nowMs = juce::Time::currentTimeMillis();

    // Shared max-hold update: latch up to a new high instantly, hold for
    // holdMs, then blend from the slow (in-hold) release to the faster
    // (post-hold) release. The fill and the peak-hold line use this same
    // logic and differ only in their constants, so their shapes match — the
    // fill simply has a shorter hold and a faster release.
    auto updateHeld = [&] (float& held, juce::int64& holdStart,
                           float current, float holdMs,
                           float slowReleaseCoeff, float releaseCoeff)
    {
        if (current > held + 0.01f)
        {
            held = current;
            holdStart = nowMs;
            return;
        }

        const float elapsedSecs = (float) (nowMs - holdStart) / 1000.0f;
        const float holdSecs    = holdMs / 1000.0f;

        // Blend factor: 0 during the hold, ramping to 1 after.
        float blend = 0.0f;

        if (holdSecs <= 0.0f || elapsedSecs > holdSecs)
            blend = 1.0f;
        else
            blend = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi
                                           * (elapsedSecs / holdSecs));

        const float coeff = slowReleaseCoeff + blend * (releaseCoeff - slowReleaseCoeff);

        held = current + coeff * (held - current);

        if (held <= floorSnapDb && current <= floorSnapDb)
            held = floorSnapDb;
    };

    // ---- Per-bin pass: magnitude, fill (short max-hold), delta, peak ----
    for (int bin = 0; bin < numBins; ++bin)
    {
        // Overlap-averaged power for this bin, then a short temporal average
        // (adopt the first sample outright after a reset). Both the fill and
        // the peak line read this smoothed magnitude.
        const float p = powerAccum[(size_t) bin] * overlapInv;
        float& s = powerSmooth[(size_t) bin];
        s = (s <= 0.0f) ? p : (p + timeAvgCoeff * (s - p));

        const float mag = std::sqrt (s);
        const float db = juce::Decibels::gainToDecibels (mag * magnitudeScale, -120.0f);

        // Display fill — short max-hold. It latches up, holds briefly, then
        // releases; because it only ever follows upward steps a steady tone's
        // small wobble cannot pump it.
        updateHeld (displayDb[(size_t) bin], displayHoldStartMs[(size_t) bin],
                    db, displayHoldMs,
                    displaySlowReleaseCoeff, displayReleaseCoeff);

        // Delta view (quick attack, plain exponential release — no hold).
        {
            float& d = deltaDb[(size_t) bin];
            const float prev = d;

            if (prev <= floorSnapDb && db > floorSnapDb)
                d = db;
            else
            {
                const float coeff = db > prev ? deltaAttackCoeff : deltaReleaseCoeff;
                d = db + coeff * (prev - db);
            }
        }

        // Peak-hold line — long max-hold (same shape as the fill but with a
        // longer hold and slower release, so it lingers above the fill).
        updateHeld (peakHoldDb[(size_t) bin], peakHoldStartMs[(size_t) bin],
                    db, peakHoldMs,
                    peakSlowReleaseCoeff, peakReleaseCoeff);

        // Peak-since-reset (tooltip) — never releases.
        if (db > peakDb[(size_t) bin])
            peakDb[(size_t) bin] = db;
    }

    // There is deliberately no cross-bin averaging pass here any more.
    // Widening a kernel is what used to flatten the low end — and it
    // averaged away the real bass detail along with the jaggedness. The
    // calm, corner-free look is produced in the display instead:
    // SpectrumDisplay::drawCurve() joins these points with a monotone
    // cubic spline in *screen space*, which rounds the curve without
    // moving a single dB value.

    // ---- Pass 3: fold real bins into the displayed points ----
    foldTraces();
}

void SpectrumAnalyzer::foldTraces()
{
    // Average `detailFactor` adjacent real bins into one displayed value.
    // This is the only thing the low/mid/max button changes: max folds
    // pairs (4096 points), mid folds quads (2048), low folds octuples
    // (1024). The analysis window is untouched, so all three move at the
    // same speed — only the drawn detail differs. Averaging (rather than
    // peaking) keeps the coarse modes calm; the corners a wide fold would
    // leave between points are rounded off in screen space by the spline
    // in SpectrumDisplay::drawCurve().
    const int displayed = numBins / detailFactor;

    for (int d = 0; d < displayed; ++d)
    {
        const int lo = d * detailFactor;
        const int hi = juce::jmin (numBins, lo + detailFactor);
        const float inv = 1.0f / (float) (hi - lo);

        float dispSum = 0.0f;
        float deltaSum = 0.0f;
        float holdSum = 0.0f;
        float peakSum = 0.0f;

        for (int b = lo; b < hi; ++b)
        {
            dispSum  += displayDb[(size_t) b];
            deltaSum += deltaDb[(size_t) b];
            holdSum  += peakHoldDb[(size_t) b];
            peakSum  += peakDb[(size_t) b];
        }

        displayOutDb [(size_t) d] = dispSum * inv;
        deltaOutDb   [(size_t) d] = deltaSum * inv;
        peakHoldOutDb[(size_t) d] = holdSum * inv;
        peakOutDb    [(size_t) d] = peakSum * inv;
    }
}