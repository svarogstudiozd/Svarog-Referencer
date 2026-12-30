#pragma once

#include "AudioFileSupport.h"
#include "ReferenceSlot.h"
#include "FilterProcessor.h"
#include "SpectrumAnalyzer.h"
#include "LevelMeterSource.h"
#include "LufsMeter.h"
#include "SessionTimer.h"        // <-- ADDED
#include <array>
#include <atomic>
#include <memory>
#include "AutoSync.h"

class ReferenceMaxAudioProcessor : public juce::AudioProcessor,
                                   public juce::AudioProcessorValueTreeState::Listener,
                                   public juce::ChangeListener
{
public:
    ReferenceMaxAudioProcessor();
    ~ReferenceMaxAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;

    ReferenceSlot& getSlot (int logicalIndex);
    const ReferenceSlot& getSlot (int logicalIndex) const;

    int physicalIndexFor (int logicalIndex) const noexcept;
    int logicalIndexFor (int physicalIndex) const noexcept;
    int paramNumberFor (int logicalIndex) const noexcept;

    bool isListeningToReference() const;
    int getSoloSlot() const;
    int getNumVisibleSlots() const;

    void addSlot();
    void removeSlot (int logicalIndex);

    void resetSlotForNewFile (int logicalIndex);

    void syncPlaybackState();
    void syncPlaybackState (bool dawIsPlayingKnown);

    void setSavedEditorSize (int width, int height);
    int getSavedEditorWidth() const noexcept;
    int getSavedEditorHeight() const noexcept;

    SpectrumAnalyzer& getDawAnalyzer() noexcept { return dawAnalyzer; }
    SpectrumAnalyzer& getRefAnalyzer() noexcept { return refAnalyzer; }
    LevelMeterSource& getOutputMeter() noexcept { return outputMeter; }
    LufsMeter& getLufsMeter() noexcept { return lufsMeter; }
    LufsMeter& getDawLufsMeter() noexcept { return dawLufsMeter; }

    SessionTimer& getSessionTimer() noexcept { return sessionTimer; }   // <-- ADDED

    float getMatchTargetLufs() const noexcept;
    void setMatchTargetLufs (float lufs);
    float captureMatchTargetFromDaw();
    void clearMatchTarget();

    double getLastKnownDawSeconds() const noexcept
    {
        return lastKnownDawSeconds.load();
    }

        // Called by the UI when the user presses Sync in Auto mode.
    // Starts capture, then (on the message thread) grabs the reference
    // window, runs the correlator, and writes the offset into
    // follow_offset_<slot> for the current slot.
    void startAutoSync();

    // Internal: called from processBlock to advance the capture.
    void advanceAutoSyncCapture (const juce::AudioBuffer<float>& buffer, int n) noexcept;

    // Internal: called on the message thread when capture completes.
    void finishAutoSync (int captureSampleRate);

    // Auto-sync state — polled by the detail view's timer to know when
    // the audio-thread capture has finished and the correlator can run.
    bool getAutoSyncCaptureActive() const noexcept { return autoSyncCaptureActive.load(); }
    bool getAutoSyncJobInFlight()   const noexcept { return autoSyncJobInFlight.load(); }
    int  getAutoSyncCaptureSampleRate() const noexcept { return autoSyncCaptureSampleRate; }
    double getAutoSyncCaptureSeconds() const noexcept { return autoSyncCaptureSeconds; }
    bool isAutoSyncMode() const noexcept { return autoSyncParam != nullptr && autoSyncParam->load() >= 0.5f; }

    // Called by the worker thread from finishAutoSync with the correlator
    // result. Writes the offset into the follow_offset parameter (on the
    // message thread) and stores the last-result metadata.
    void storeAutoSyncResult (const AutoSync::Result& result);

    juce::AudioProcessorValueTreeState apvts;

    static constexpr int maxReferenceSlots = ReferenceSlot::maxSlots;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    juce::AudioFormatManager formatManager;
    juce::AudioThumbnailCache thumbnailCache { 32 };
    juce::TimeSliceThread readAheadThread { "ReferenceMax read-ahead" };
    juce::ThreadPool loadPool { 1 };
    std::array<std::unique_ptr<ReferenceSlot>, maxReferenceSlots> slots;

    std::array<std::atomic<int>, maxReferenceSlots> slotOrder;

    std::atomic<float>* listenMode = nullptr;
    std::atomic<float>* soloSlot = nullptr;
    std::atomic<float>* numVisibleSlots = nullptr;
    std::array<std::atomic<float>*, maxReferenceSlots> gainParams {};
    std::array<std::atomic<float>*, maxReferenceSlots> followParams {};
    std::array<std::atomic<float>*, maxReferenceSlots> offsetParams {};
    std::array<std::atomic<float>*, maxReferenceSlots> manualOffsetParams {};
    std::array<std::atomic<float>*, maxReferenceSlots> matchParams {};



    std::atomic<float>* matchTargetParam = nullptr;

    std::atomic<float>* filterSolo   = nullptr;
    std::atomic<float>* filterLowXover  = nullptr;
    std::atomic<float>* filterHighXover = nullptr;

    std::atomic<float>* monoParam   = nullptr;
    std::atomic<float>* sidesParam = nullptr;   // bool as 0/1
    std::atomic<float>* swapLRParam = nullptr;
    std::atomic<float>* autoPauseMinutesParam = nullptr; 

    juce::LinearSmoothedValue<float> gainSmoothed;

    FilterProcessor dawFilter;
    FilterProcessor refFilter;

    SpectrumAnalyzer dawAnalyzer;
    SpectrumAnalyzer refAnalyzer;

    LevelMeterSource outputMeter;
    LufsMeter lufsMeter;
    LufsMeter dawLufsMeter;

    SessionTimer sessionTimer;   // <-- ADDED

    juce::AudioBuffer<float> refAnalysisBuffer;
    juce::AudioBuffer<float> analyserScratch;   // for feeding the analyser in Sides mode

        // ---- Auto-sync capture ----------------------------------------------
    //
    // When the user presses Sync in Auto mode, the audio thread starts
    // accumulating the DAW's incoming audio into this buffer while the
    // message thread grabs a matching window from the reference slot
    // and runs the correlator. Capture stops after a fixed duration.
    //
    // The capture is done on the audio thread (no allocations, just
    // copies into a pre-allocated buffer) so it doesn't glitch the
    // audio path.
    static constexpr double autoSyncCaptureSeconds = 5.0;
    static constexpr double autoSyncMinConfidence  = 0.35;  // 0..1, see below

    juce::AudioBuffer<float> autoSyncCaptureBuffer;   // mono, sized in prepareToPlay
    std::atomic<int>         autoSyncCaptureWrite { 0 };   // write pos in samples
    std::atomic<bool>        autoSyncCaptureActive { false };
    std::atomic<int>         autoSyncCaptureLength { 0 };   // samples to capture
    int                      autoSyncCaptureSampleRate = 0;  // plugin rate
    int                      autoSyncCaptureNominalRate = 8000;  // downsampled rate for correlation
    std::atomic<double>      autoSyncCaptureStartSeconds { -1.0 };  // DAW position at capture start

    // Result of the last auto-sync run (for the UI to display).
    std::atomic<float> autoSyncLastOffsetSeconds { 0.0f };
    std::atomic<float> autoSyncLastConfidence    { 0.0f };
    std::atomic<bool>  autoSyncLastRunValid      { false };

    // True while a worker-thread auto-sync job is running. Prevents
    // re-entry if the user clicks Sync multiple times in quick
    // succession. Also keeps getAutoSyncCaptureActive() returning true
    // while the worker computes, so the UI shows "Syncing..." for the
    // full duration.
    std::atomic<bool> autoSyncJobInFlight { false };

    std::atomic<float>* autoSyncParam = nullptr;   // bool as 0/1

    // One block of input delay. Placed *before* the filters so the
    // filters never see a transport jump as a step input. Reported to
    // the host as latency so PDC compensates automatically.
    juce::AudioBuffer<float> inputDelayBuffer;
    bool inputDelayPrimed = false;

    enum class DeclickReason { None, ModeSwitch, TransportToggle, TransportJump };

    enum class DeclickPhase { idle, fadingOut, fadingIn };

    DeclickPhase declickPhase  = DeclickPhase::idle;
    DeclickReason declickReason = DeclickReason::None;
    float        outFade       = 1.0f;

    // After a fade-out completes and the pending state change has been
    // applied, hold the envelope at zero for one block so the change is
    // heard at exactly envelope = 0.
    bool declickHoldFadeIn = false;

    float slowStep = 0.0f;   // 20 ms
    float medStep  = 0.0f;   // one block

    int  pendingModeChange        = -1;
    bool pendingTransportStop     = false;
    bool effectiveIsReferenceMode = false;

    bool   lastDawIsPlaying        = true;
    double lastDawPositionSeen     = -1.0;
    int    lastListenModeIndex     = 0;
    int    lastRefSourcePhysical   = -1;

    double lastSessionBpm          = -1.0;   // <-- ADDED
    double lastSessionPosition     = -1.0;   // <-- ADDED

    float refSlotFade     = 1.0f;
    float refSlotFadeStep = 0.0f;

        // ---- Fixed-block I/O ring (FL Studio / variable-block hosts) ----

    // Processing block size. Every call to processBlockInternal runs
    // with this many samples, regardless of what the host hands us.
    // Set to the host's reported samplesPerBlock in prepareToPlay.
    int processingBlockSize = 512;

    // Input ring: hosts write n samples, we read processingBlockSize
    // at a time. Output ring: we write processingBlockSize, hosts read
    // n at a time.
    //
    // Both are sized to hold at least one full block. Capacity is
    // rounded up to a power of two so the index arithmetic is cheap.
    juce::AudioBuffer<float> inputRing;
    juce::AudioBuffer<float> outputRing;
    int inputWritePos  = 0;
    int inputReadPos   = 0;
    int inputFill      = 0;   // samples currently in input ring (not yet processed)

    int outputWritePos = 0;
    int outputReadPos  = 0;
    int outputFill     = 0;   // samples currently in output ring (not yet delivered)

    // Scratch buffer for the "process exactly one full block" path.
    // The existing per-block code operates on this instead of the
    // host's buffer.
    juce::AudioBuffer<float> processBuffer;

    // Move all the current processBlock body into this method, which
    // is called only when the rings have a full processing block ready.
    void processBlockInternal (juce::AudioBuffer<float>& buffer,
                               juce::MidiBuffer& midi);

    // Ring helpers. All called from the audio thread only.
    void pushInputRing  (const juce::AudioBuffer<float>& src, int numSamples);
    void pullOutputRing (juce::AudioBuffer<float>& dst, int numSamples);

    std::atomic<double> lastKnownDawSeconds { -1.0 };

    static void applyMono (juce::AudioBuffer<float>& buffer, int n) noexcept;
    // Mid/Side solo: encode L/R -> M/S, optionally zero one channel,
    // then decode M/S -> L/R. mode: 0=off, 1=solo Mid, 2=solo Side.
    static void applySides (juce::AudioBuffer<float>& buffer, int n) noexcept;
    static void applySwapLR (juce::AudioBuffer<float>& buffer, int n) noexcept;

    void resetSlotOrderToIdentity() noexcept;
    void clampSoloSlotToVisible();

    void startDeclick (DeclickReason reason) noexcept
    {
        if (declickPhase != DeclickPhase::idle)
        {
            if (reason == DeclickReason::TransportJump
                && declickReason != DeclickReason::TransportJump
                && declickPhase == DeclickPhase::fadingOut)
            {
                declickReason = DeclickReason::TransportJump;
            }
            return;
        }

        declickReason = reason;
        declickPhase  = DeclickPhase::fadingOut;
        outFade       = 1.0f;
    }

    void requestModeSwitch (int newMode) noexcept
    {
        pendingModeChange = newMode;

        if (declickPhase == DeclickPhase::idle)
            startDeclick (DeclickReason::ModeSwitch);
    }

    void requestTransportFade (bool wasJump) noexcept
    {
        if (declickPhase == DeclickPhase::idle)
            startDeclick (wasJump ? DeclickReason::TransportJump
                                  : DeclickReason::TransportToggle);
    }

    float currentStep() const noexcept
    {
        if (declickPhase == DeclickPhase::fadingIn)
            return slowStep;

        switch (declickReason)
        {
            case DeclickReason::ModeSwitch:
            case DeclickReason::TransportToggle:
                return slowStep;
            case DeclickReason::TransportJump:
                return medStep;
            case DeclickReason::None:
            default:
                return slowStep;
        }
    }

    void applyOutputDeclick (juce::AudioBuffer<float>& buffer, int n) noexcept
    {
        if (n <= 0)
            return;

        if (declickPhase == DeclickPhase::idle)
            return;

        const bool isFadingOut = (declickPhase == DeclickPhase::fadingOut);
        const int  chans = buffer.getNumChannels();

        if (! isFadingOut && declickHoldFadeIn)
        {
            buffer.clear();
            declickHoldFadeIn = false;
            return;
        }

        const float step = currentStep();
        float env = outFade;

        for (int s = 0; s < n; ++s)
        {
            for (int ch = 0; ch < chans; ++ch)
                buffer.getWritePointer (ch)[s] *= env;

            if (isFadingOut)
                env = juce::jmax (0.0f, env - step);
            else
                env = juce::jmin (1.0f, env + step);
        }

        outFade = env;

         if (isFadingOut && outFade <= 1.0e-6f)
        {
            outFade = 0.0f;

            if (pendingModeChange >= 0)
            {
                effectiveIsReferenceMode = (pendingModeChange == 1);
                pendingModeChange = -1;

                // Integrated loudness is measured per listen. Reset when
                // the source changes so the value always reflects the
                // current source only.
                lufsMeter.reset();
            }

            if (pendingTransportStop)
            {
                pendingTransportStop = false;
                syncPlaybackState (false);
            }

            declickPhase      = DeclickPhase::fadingIn;
            declickHoldFadeIn = true;
        }
        else if (! isFadingOut && outFade >= 1.0f - 1.0e-6f)
        {
            outFade       = 1.0f;
            declickPhase  = DeclickPhase::idle;
            declickReason = DeclickReason::None;
        }
    }

    void swapInputWithDelayBuffer (juce::AudioBuffer<float>& buffer, int n) noexcept
    {
        if (inputDelayBuffer.getNumSamples() < n)
            return;

        const int chans = juce::jmin (buffer.getNumChannels(),
                                      inputDelayBuffer.getNumChannels());

        for (int ch = 0; ch < chans; ++ch)
        {
            auto* b = buffer.getWritePointer (ch);
            auto* d = inputDelayBuffer.getWritePointer (ch);

            for (int s = 0; s < n; ++s)
                std::swap (b[s], d[s]);
        }
    }

    void loadEditorSizeFromSettings();
    void saveEditorSizeToSettings (int width, int height);
    std::unique_ptr<juce::PropertiesFile> createEditorSettingsFile() const;

    // Bumped whenever the default window size changes, so sizes stored by
    // older builds are ignored once and the new default takes effect.
    static constexpr int currentLayoutVersion = 2;

    std::atomic<int> savedEditorWidth  { 920 };
    std::atomic<int> savedEditorHeight { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReferenceMaxAudioProcessor)
};