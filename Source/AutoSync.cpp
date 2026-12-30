#include "AutoSync.h"
#include <algorithm>
#include <cmath>

namespace AutoSync
{
    namespace
    {
        // Mix to mono and resample to `targetRate` via linear
        // interpolation. This handles arbitrary source rates (e.g. a
        // 44.1 kHz reference against a 48 kHz session) without assuming an
        // integer downsample factor.
        std::vector<float> resampleMono (const juce::AudioBuffer<float>& src,
                                         int sourceRate,
                                         int targetRate)
        {
            const int inLen = src.getNumSamples();
            const int chans = juce::jmax (1, src.getNumChannels());

            if (inLen <= 0 || sourceRate <= 0 || targetRate <= 0)
                return {};

            const double ratio  = (double) sourceRate / (double) targetRate;
            const int    outLen = juce::jmax (1, (int) std::ceil ((double) inLen / ratio));

            std::vector<float> out ((size_t) outLen, 0.0f);

            for (int i = 0; i < outLen; ++i)
            {
                const double srcPos = (double) i * ratio;
                const int    i0     = (int) srcPos;
                const float  frac   = (float) (srcPos - (double) i0);
                const int    i1     = juce::jmin (inLen - 1, i0 + 1);

                float sum0 = 0.0f;
                float sum1 = 0.0f;
                for (int ch = 0; ch < chans; ++ch)
                {
                    sum0 += src.getReadPointer (ch)[i0];
                    sum1 += src.getReadPointer (ch)[i1];
                }

                const float inv = 1.0f / (float) chans;
                out[(size_t) i] = (sum0 * (1.0f - frac) + sum1 * frac) * inv;
            }

            return out;
        }
    }

    Result findOffsetSeconds (const juce::AudioBuffer<float>& daw,
                              const juce::AudioBuffer<float>& refFull,
                              double dawSampleRate,
                              double refSampleRate,
                              double dawCurrentSeconds)
    {
        Result r;

        if (daw.getNumSamples() <= 0 || refFull.getNumSamples() <= 0)
            return r;

        // Guard: a capture that's all silence can't be correlated — bail
        // early with an invalid result rather than letting the FFT produce
        // a bogus peak.
        {
            const float mag = daw.getMagnitude (0, daw.getNumSamples());
            if (mag < 0.005f)
                return r;
        }

        const int nominalRate = 8000;
        const int dawRate     = (int) juce::roundToInt (dawSampleRate);
        const int refRate     = (int) juce::roundToInt (refSampleRate);

        auto dawDs = resampleMono (daw, dawRate, nominalRate);
        auto refDs = resampleMono (refFull, refRate, nominalRate);

        const int dawLen = (int) dawDs.size();
        const int refLen = (int) refDs.size();

        if (dawLen < 8 || refLen <= dawLen)
            return r;

        // Correlation of an M-sample daw against an N-sample ref has
        // length M + N - 1. We need an FFT size big enough to hold that
        // without wrap-around.
        const int corrLen = dawLen + refLen - 1;

        int fftSize  = 1;
        int fftOrder = 0;
        while (fftSize < corrLen) { fftSize <<= 1; ++fftOrder; }

        std::vector<float> a ((size_t) fftSize * 2, 0.0f);
        std::vector<float> b ((size_t) fftSize * 2, 0.0f);

        // A: DAW capture, padded to fftSize.
        for (int i = 0; i < dawLen; ++i)
            a[(size_t) i] = dawDs[(size_t) i];

        // B: full reference. Performed as-is; the FFT will zero-pad
        // beyond refLen.
        for (int i = 0; i < refLen; ++i)
            b[(size_t) i] = refDs[(size_t) i];

        juce::dsp::FFT fft (fftOrder);
        fft.performRealOnlyForwardTransform (a.data(), true);
        fft.performRealOnlyForwardTransform (b.data(), true);

        // Correlation theorem: r = IFFT( conj(FFT(x)) * FFT(y) ), where
        //   r[lag] = sum_m x[m] * y[m + lag]
        // is the dot-product of the capture with the reference shifted so
        // the capture starts at reference index `lag`. (Conjugating y
        // instead of x flips the lag sign and puts the peak at the wrong
        // end of the reference.)
        //
        // `true` above = onlyCalculateNonNegativeFrequencies, so the array
        // holds (size/2 + 1) interleaved [re, im] bins.
        const int bins = fftSize / 2 + 1;

        std::vector<float> c ((size_t) fftSize * 2, 0.0f);

        for (int k = 0; k < bins; ++k)
        {
            const float aRe = a[(size_t) (k * 2)];
            const float aIm = a[(size_t) (k * 2 + 1)];
            const float bRe = b[(size_t) (k * 2)];
            const float bIm = b[(size_t) (k * 2 + 1)];

            // conj(a) * b = (aRe - j aIm) * (bRe + j bIm)
            c[(size_t) (k * 2)]     = aRe * bRe + aIm * bIm;
            c[(size_t) (k * 2 + 1)] = aRe * bIm - aIm * bRe;
        }

        // Inverse FFT to get the correlation.
        fft.performRealOnlyInverseTransform (c.data());

        // Peak over the lags where the capture fully overlaps the
        // reference. Lags beyond this use fewer summed terms and can't be
        // the true alignment for a capture that sits inside the reference.
        const int maxLag = refLen - dawLen;

        float peakVal = c[(size_t) 0];
        int   peakLag = 0;

        for (int i = 1; i <= maxLag; ++i)
        {
            const float v = c[(size_t) i];
            if (v > peakVal)
            {
                peakVal = v;
                peakLag = i;
            }
        }

        // referencePosition = where the DAW capture starts in the reference.
        r.referencePosition = (double) peakLag / (double) nominalRate;
        r.offsetSeconds     = dawCurrentSeconds - r.referencePosition;

        // Confidence: how far the peak sits above the correlation floor.
        // A genuine match stands well above the noise; an unrelated pair of
        // signals produces a roughly flat correlation whose maximum is only
        // a few standard deviations above the mean.
        double sum   = 0.0;
        double sumSq = 0.0;

        for (int i = 0; i <= maxLag; ++i)
        {
            const double v = (double) c[(size_t) i];
            sum   += v;
            sumSq += v * v;
        }

        const double count  = (double) (maxLag + 1);
        const double mean   = sum / count;
        const double var    = (sumSq / count) - mean * mean;
        const double stdDev = std::sqrt (juce::jmax (0.0, var));

        const float zScore = stdDev > 0.0
                               ? (float) ((peakVal - mean) / stdDev)
                               : 0.0f;

        r.confidence = juce::jlimit (0.0f, 1.0f, zScore / 20.0f);
        r.valid      = (zScore > 6.0f);

        return r;
    }
}