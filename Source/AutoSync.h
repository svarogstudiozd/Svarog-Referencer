#pragma once

#include <juce_dsp/juce_dsp.h>
#include <vector>

namespace AutoSync
{
    struct Result
    {
        double offsetSeconds     = 0.0;   // value to write into follow_offset_<slot>
        double referencePosition = 0.0;   // where in the reference the DAW capture was found
        float  confidence        = 0.0f;  // 0..1 — peak height relative to second-best
        bool   valid             = false; // true if a clear peak was found
    };

    // Estimate the time offset between `daw` (a capture starting at
    // DAW transport position `dawCurrentSeconds`) and the full reference
    // audio `refFull`. Returns:
    //   - referencePosition: the position (in seconds) in the reference
    //     where the DAW capture best matches
    //   - offsetSeconds: dawCurrentSeconds - referencePosition, ready to
    //     write into the follow_offset parameter
    //
    // The two buffers may be at different sample rates (`dawSampleRate`
    // and `refSampleRate`); each is mono-mixed and resampled to 8 kHz
    // before the FFT-based cross-correlation runs.
    Result findOffsetSeconds (const juce::AudioBuffer<float>& daw,
                              const juce::AudioBuffer<float>& refFull,
                              double dawSampleRate,
                              double refSampleRate,
                              double dawCurrentSeconds);
}