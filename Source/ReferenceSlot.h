#pragma once
#include <atomic>
#include <juce_audio_utils/juce_audio_utils.h>
#include <vector>

// A single loop region along the reference file, stored as normalized
// (0..1) start/end. Multiple regions can exist per slot; the "active"
// one is the one playback loops and the one the detail view's status
// text reflects.
struct LoopRegion
{
    float startNorm = 0.0f;
    float endNorm   = 1.0f;
};

class ReferenceSlot : public juce::ChangeBroadcaster
{
public:
    static constexpr int maxSlots = 8;

    ReferenceSlot (juce::AudioFormatManager& formats,
                   juce::AudioThumbnailCache& thumbnailCache,
                   juce::TimeSliceThread& readAheadThread,
                   juce::ThreadPool& loadPool);

    ~ReferenceSlot() override;

    void prepare (double sampleRate, int samplesPerBlock, int numChannels);
    void releaseResources();

    void loadFileAsync (const juce::File& file);
    void setPendingNormalizedPosition (float zeroToOne);

    void reset();

    void getNextAudioBlock (const juce::AudioSourceChannelInfo& info);

    void setPlaying (bool shouldPlay);
    bool isPlaying() const;
    bool isActive() const { return shouldBePlaying.load(); }
    bool isPausedByTransport() const { return pausedByTransport.load(); }

    void setNormalizedPosition (float zeroToOne);
    float getNormalizedPosition() const;

    void transportPaused();
    void transportResumed();
    void syncTransport (bool isPlaying);

    void setLoopEnabled (bool shouldLoop);
    bool isLoopEnabled() const;

    void setLoopRangeNormalized (float start, float end);
    float getLoopStartNormalized() const;
    float getLoopEndNormalized() const;

    // --- Multi-region loop API -------------------------------------------

// Append a new region and make it active. Returns the index of the new
// region, or -1 if the range was rejected (too small).
int addLoopRegion (float startNorm, float endNorm);

// Remove the region at `index`. If it was the active region, the nearest
// remaining one becomes active (or -1 if none left). Returns true if a
// region was actually removed.
bool removeLoopRegion (int index);

// Select the region at `index` as the active one (-1 = none).
void selectLoopRegion (int index);

int getNumLoopRegions() const;
const LoopRegion& getLoopRegion (int index) const;
int getActiveLoopIndex() const noexcept;

// Active region's start/end, or (0, 1) if there is no active region.
float getActiveLoopStartNorm() const;
float getActiveLoopEndNorm() const;

    void setFollowMode (bool shouldFollow);
    bool isFollowMode() const noexcept { return followMode.load(); }

    void setFollowTargetSeconds (double seconds) noexcept
    {
        followTargetSeconds.store (seconds);
    }

    bool isLoaded() const noexcept { return loaded.load(); }
    bool isLoading() const noexcept { return loading.load(); }
    bool isMissingFile() const noexcept { return missingFile.load(); }   // <-- ADDED

    // Measured integrated loudness of the loaded file, in LUFS.
    // -70 means "not measured / silent". Updated asynchronously after
    // a file is loaded.
    float getIntegratedLufs() const noexcept { return integratedLufs.load(); }

    juce::File getFile() const;
    juce::File getMissingFilePath() const; 
    juce::String getStatusText() const;
    double getLengthSeconds() const;

    juce::AudioThumbnail& getThumbnail() noexcept { return thumbnail; }

private:
    void finishLoad (const juce::File& file,
                     uint32_t token,
                     std::unique_ptr<juce::AudioFormatReader> reader);

    // Detect end-of-file and put the transport back into a usable
    // state so subsequent play attempts are audible.
    void handleTransportEnd();

    // If we are supposed to be playing, ensure the transport is
    // actually running. Safe to call after any position change.
    void ensureTransportRunning();

    friend struct LoadReferenceJob;
    friend struct MeasureLufsJob;

    juce::AudioFormatManager& formatManager;
    juce::TimeSliceThread& readAheadThread;
    juce::ThreadPool& loadPool;

    juce::AudioThumbnail thumbnail;
    juce::AudioTransportSource transport;
    std::unique_ptr<juce::AudioFormatReaderSource> readerSource;

    juce::SpinLock callbackLock;

    juce::File currentFile;
    juce::File missingFilePath;
    juce::String statusText { "Empty" };

    std::atomic<bool> loaded { false };
    std::atomic<bool> loading { false };
    std::atomic<bool> missingFile { false };
    std::atomic<uint32_t> loadToken { 0 };
    std::atomic<float> pendingPosition { -1.0f };

    std::atomic<bool> shouldBePlaying { false };
    std::atomic<bool> pausedByTransport { false };
    std::atomic<double> pausedPosition { 0.0 };
    std::atomic<bool> transportRunning { false };

    juce::AudioBuffer<float> lastBlockBuffer;
    bool                     hasLastBlock = false;
    std::atomic<bool>        pendingPauseFade { false };
    std::atomic<float>       pauseFadeLevel { 1.0f };

std::atomic<bool> loopEnabled { false };

// The loop regions. Written from the message thread (waveform drags,
// deletions, region selection), read from the audio thread in
// getNextAudioBlock. The callbackLock already guards the audio path,
// and all writes go through the setter methods below, so the vector
// stays consistent for the reader.
std::vector<LoopRegion> loopRegions;

// Index into loopRegions of the currently-active region (-1 = none).
// Written from the message thread; read from the audio thread inside
// callbackLock.
std::atomic<int> activeLoopIndex { -1 };

    std::atomic<bool> followMode { false };
    std::atomic<double> followTargetSeconds { -1.0 };

    std::atomic<float> integratedLufs { -70.0f };

    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;
    int currentNumChannels = 2;
    bool prepared = false;

    JUCE_DECLARE_WEAK_REFERENCEABLE (ReferenceSlot)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReferenceSlot)
};