#include "SpectrumAnalyzer.h"
#include "Theme.h"

namespace
{
    // The values below are the BASE ("max"-detail) ballistics. The per-detail
    // release multiplier further down slows the release for mid and low, so
    // the coarser, wider points fall more gently and the graph is calmer.
    // Attack is intentionally identical in every mode, so the first response
    // to a transient is always immediate.
    //
    // On top of that, the display fill's release is also frequency dependent
    // (see fillReleaseStretchForHz below): low bins keep these base times,
    // higher bins fall progressively more slowly. Its attack is never scaled.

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
    constexpr float displayReleaseMs     = 120.0f;
    constexpr float displaySlowReleaseMs = 20.0f;   // during hold (creeps down)

    // Frequency-dependent fill release — the "FabFilter Pro-Q" look.
    //
    // The fill's ATTACK is untouched: it still latches instantly to every new
    // high, at every frequency, so transients register just as fast as before.
    // Only the RELEASE is stretched, and only above `fillReleaseAnchorHz`:
    //
    //   f <= anchor  ->  stretch 1.0x  (exactly the old timing)
    //   f >  anchor  ->  stretch grows linearly with the octave number
    //
    // so a 10 kHz wobble falls far more slowly than a 100 Hz one. The bass
    // therefore keeps its snap while the top of the graph holds its shape a
    // moment longer, which is what makes the Pro-Q style analyser read so
    // calmly. The cap only guards against extreme sample rates; with these
    // values it is never reached inside the audible band.
    constexpr float fillReleaseAnchorHz        = 250.0f;
    constexpr float fillReleaseGrowthPerOctave = 0.7f;   // +70 % per octave
    constexpr float fillReleaseMaxStretch      = 8.0f;   // ceiling (x base)

    // Release-time multiplier for one frequency. Below the anchor it is
    // exactly 1.0 (so the low end moves at the speed it always has); above it
    // the octave distance from the anchor stretches the release.
    float fillReleaseStretchForHz (float hz) noexcept
    {
        if (! (hz > fillReleaseAnchorHz))
            return 1.0f;

        const float octaves = std::log2 (hz / fillReleaseAnchorHz);

        return juce::jmin (fillReleaseMaxStretch,
                           1.0f + fillReleaseGrowthPerOctave * octaves);
    }

    // Delta-view ballistics. The shaded delta region shows where the DAW
    // curve sits above or below the reference, so it should read as one
    // smooth gesture rather than the hold-and-drop of a peak meter. There
    // is no peak-hold line competing with it in delta mode, so it keeps a
    // gentle attack and a plain exponential release (no hold, no slow-decay
    // phase). The release is scaled by the detail setting like everything
    // else, so mid/low settle even more gently.
    constexpr float deltaAttackMs  = 10.0f;
    constexpr float deltaReleaseMs = 300.0f;

    // Temporal smoothing of the power spectrum — the single knob that keeps
    // the low end centred and gliding instead of jumping up and down.
    //
    // A one-pole average of the per-bin power across analysis ticks. Both the
    // fill and the peak line read this same smoothed measurement, so the two
    // move together and neither can run ahead of the other.
    //
    // Why it is needed: the transform runs on a SINGLE ~85 ms frame (no
    // overlap averaging — see computeSpectrum), so each bin's raw power is a
    // one-shot periodogram with high frame-to-frame variance. The fill is a
    // max-hold (instant attack), so it latches onto every upward noise spike
    // and then sags back — that is the rapid pumping this fixes. Averaging the
    // power first pulls the estimate toward the true running level, so the
    // fill sits centred on it and moves smoothly. ~40 ms is short enough that
    // ~75 ms double-kick hits still pump through (unlike the old ~600 ms
    // overlapping-frame smear), yet long enough to remove the per-tick jitter.
    //
    // Tuning: raise for a calmer, more centred low end; lower to keep more of
    // the fast double-kick snap.
    constexpr float magTimeAvgMs = 40.0f;

    // Per-detail release multiplier. The analysis window is identical for
    // every mode (see analysisOrder), so "smoothness" is purely a visual
    // choice layered on top of it: the coarser the drawn detail, the more
    // slowly its traces are allowed to fall. This is what makes mid read
    // smoother than max and low smoother still, without changing the speed
    // at which the graph reacts.
    //
    //   1 = max -> 1.0x  (every raw bin, base release)
    //   2 = mid -> 1.6x  (noticeably calmer)
    //   3 = low -> 2.1x  (calmest; the current "low" fold)
    //   4       -> 2.6x  (kept for completeness, one step calmer still)
    float releaseScaleForDetail (int detailFactor) noexcept
    {
        switch (detailFactor)
        {
            case 4:  return 2.6f;
            case 3:  return 2.1f;
            case 2:  return 1.6f;
            case 1:  return 1.0f;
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

    // New sample rate -> new bin frequencies -> stale fill-release table.
    // Flagged here (audio thread) but rebuilt on the UI thread inside
    // computeSpectrum(), so the table itself is never written down here.
    fillReleaseTableDirty = true;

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

    // binHz changed, so every bin maps to a different frequency and the
    // per-bin fill-release table has to be rebuilt (see
    // rebuildFillReleaseTable). Done lazily on the next computeSpectrum so
    // the audio thread never touches the table.
    fillReleaseTableDirty = true;
}

void SpectrumAnalyzer::setDetailFactor (int factor)
{
    factor = juce::jlimit (1, 8, factor);

    if (factor == detailFactor)
        return;

    detailFactor = factor;

    // The per-detail release multiplier applies to the fill's per-bin table
    // as well, so flag it for a rebuild on the next computeSpectrum.
    fillReleaseTableDirty = true;

    // Rebuild the folded traces immediately so the next repaint (which can
    // happen before the next computeSpectrum tick) is already correct. The
    // underlying transform, window, ring buffer and per-bin history are
    // untouched, so the speed is identical across factors.
    foldTraces();
}

void SpectrumAnalyzer::reset()
{
    ringBuffer.clear();
    writeIndex = 0;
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

void SpectrumAnalyzer::rebuildFillReleaseTable()
{
    // Precompute the fill's release coefficients, one per real FFT bin.
    //
    // Doing the std::exp here instead of in the per-bin loop of
    // computeSpectrum() means the 60 Hz analysis tick pays a single array
    // lookup per bin, while the (expensive) transcendental work happens only
    // when the transform size, sample rate or detail setting actually
    // changes — a handful of times per session.
    //
    // The shape of the curve:
    //   * low bins keep the base display ballistics exactly (stretch 1.0),
    //   * the release time is stretched as frequency rises above the anchor,
    //   * the per-detail multiplier still applies, so low/mid/max continues
    //     to calm every trace together.
    const float blockSeconds = Display::blockSeconds;
    const float releaseScale = releaseScaleForDetail (detailFactor);

    for (int bin = 0; bin < maxNumBins; ++bin)
    {
        const float hz      = (float) ((double) bin * binHz);
        const float stretch = fillReleaseStretchForHz (hz);

        // Post-hold release (the one that actually shapes the fill, because
        // displayHoldMs is 0 today).
        fillReleaseCoeff[(size_t) bin] =
            std::exp (-blockSeconds
                      / (displayReleaseMs * releaseScale * stretch * 0.001f));

        // In-hold creep, stretched in step so the two phases still blend
        // without a step if the hold is ever set above zero.
        fillSlowReleaseCoeff[(size_t) bin] =
            std::exp (-blockSeconds
                      / (displaySlowReleaseMs * stretch * 0.001f));
    }

    fillReleaseTableDirty = false;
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

    // Build the magnitude spectrum from the most recent Hann-windowed frame.
    //
    // An earlier build power-averaged four overlapping frames to make a pure
    // sine read rock-steady, but that (~600 ms of history) smeared fast
    // transients: double-kick hits ~75 ms apart at 60 Hz blended into a flat
    // plateau instead of pumping. This build analyses a single short ~85 ms
    // frame (see analysisOrder), short enough that a brief hit — a snare
    // around 200 Hz, say — survives instead of being averaged down under the
    // kick, and then runs a short temporal average of the power spectrum
    // (magTimeAvgMs) so the fill tracks the running level instead of snapping
    // up on every noisy bin. That keeps the low end centred and gliding while
    // still tracking the ~75 ms double-kick hits closely enough that the fill
    // pumps on each one.
    //
    // The frame is taken from a fixed ring-buffer offset regardless of the
    // DAW's block size or the 60 Hz repaint timer, so the estimate stays
    // immune to frame-to-frame timing jitter.
    auto* work = fftWork.data();
    const auto* src = ringBuffer.getReadPointer (0);
    // The active ring length is the transform size, NOT the buffer capacity.
    // pushSamples() wraps writeIndex at fftSize, so the most recent fftSize
    // samples always live in [0, fftSize). (The buffer is over-allocated to
    // maxFftSize so a larger transform can be switched in without reallocating,
    // but only the first fftSize slots are ever written.) Reading with
    // getNumSamples() here would slide the window into the untouched upper
    // region and splice in stale silence, giving a variable, partial window
    // instead of the full most-recent fftSize samples.
    const int ringSize = fftSize;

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

    // Single short frame (no overlap averaging): keeps the time resolution
    // sharp enough to resolve individual fast transients — see the note above.
    constexpr int numOverlaps = 1;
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

    // FFT magnitude calibration: dividing by fftSize makes the level
    // independent of the transform size, so the dB scale stays put when
    // analysisOrder changes. (Averaging fewer frames only affects transients,
    // not steady levels, so this is unchanged from before.)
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

    // Display-fill release phase. The fill's release is per-bin now: it is
    // stretched as frequency rises (see fillReleaseStretchForHz), which keeps
    // the low end's attack AND release exactly as they were while the top of
    // the graph falls more gently. The coefficient table is rebuilt only when
    // the transform, sample rate or detail setting changed, so below it is a
    // plain array lookup in the hot per-bin loop.
    if (fillReleaseTableDirty)
        rebuildFillReleaseTable();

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

        // Display fill — short max-hold with a frequency-dependent release.
        // It latches up, holds briefly, then releases; because it only ever
        // follows upward steps a steady tone's small wobble cannot pump it.
        // The release coefficient comes from the per-bin table, so the bass
        // falls at the old speed while the treble lingers.
        updateHeld (displayDb[(size_t) bin], displayHoldStartMs[(size_t) bin],
                    db, displayHoldMs,
                    fillSlowReleaseCoeff[(size_t) bin],
                    fillReleaseCoeff[(size_t) bin]);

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
    // This is the only thing the low/mid/max button changes: max shows
    // every bin (2048 points, fold 1), mid folds pairs (1024), low folds
    // triples (682). The analysis window is untouched, so all three move at
    // the same speed — only the drawn detail differs. Averaging (rather
    // than peaking) keeps the coarse modes calm; the corners a fold
    // would leave between points are rounded off in screen space by the
    // spline in SpectrumDisplay::drawCurve().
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