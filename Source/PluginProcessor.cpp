#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "AutoSync.h"

ReferenceMaxAudioProcessor::ReferenceMaxAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", createParameterLayout())
{
    AudioFileSupport::registerFormats (formatManager);
    readAheadThread.startThread();

    for (int i = 0; i < maxReferenceSlots; ++i)
    {
        slots[(size_t) i] = std::make_unique<ReferenceSlot> (formatManager,
                                                             thumbnailCache,
                                                             readAheadThread,
                                                             loadPool);
        slots[(size_t) i]->addChangeListener (this);
        gainParams[(size_t) i]   = apvts.getRawParameterValue ("gain_" + juce::String (i + 1));
        followParams[(size_t) i] = apvts.getRawParameterValue ("follow_" + juce::String (i + 1));
        offsetParams[(size_t) i]       = apvts.getRawParameterValue ("follow_offset_" + juce::String (i + 1));
        manualOffsetParams[(size_t) i] = apvts.getRawParameterValue ("follow_offset_manual_" + juce::String (i + 1));
        matchParams[(size_t) i]        = apvts.getRawParameterValue ("match_" + juce::String (i + 1));
    }

    matchTargetParam = apvts.getRawParameterValue ("match_target_lufs");

    resetSlotOrderToIdentity();

    listenMode      = apvts.getRawParameterValue ("listen_mode");
    soloSlot        = apvts.getRawParameterValue ("solo_slot");
    numVisibleSlots = apvts.getRawParameterValue ("num_visible_slots");

    filterSolo      = apvts.getRawParameterValue ("filter_solo");
    filterLowXover  = apvts.getRawParameterValue ("filter_low_xover");
    filterHighXover = apvts.getRawParameterValue ("filter_high_xover");

    monoParam   = apvts.getRawParameterValue ("mono");
    swapLRParam = apvts.getRawParameterValue ("swap_lr");
    sidesParam = apvts.getRawParameterValue ("sides");
    autoSyncParam = apvts.getRawParameterValue ("auto_sync");
    autoPauseMinutesParam = apvts.getRawParameterValue ("session_auto_pause_minutes");

    apvts.addParameterListener ("listen_mode", this);
    apvts.addParameterListener ("solo_slot", this);
    apvts.addParameterListener ("num_visible_slots", this);
    apvts.addParameterListener ("filter_solo", this);
    apvts.addParameterListener ("filter_low_xover", this);
    apvts.addParameterListener ("filter_high_xover", this);
    apvts.addParameterListener ("mono", this);
    apvts.addParameterListener ("swap_lr", this);
    apvts.addParameterListener ("sides", this);
    apvts.addParameterListener ("auto_sync", this);
    apvts.addParameterListener ("session_auto_pause_minutes", this);

    for (int i = 0; i < maxReferenceSlots; ++i)
    {
        apvts.addParameterListener ("follow_" + juce::String (i + 1), this);
        apvts.addParameterListener ("follow_offset_" + juce::String (i + 1), this);
    }

    addSlot();
    loadEditorSizeFromSettings();
}

std::unique_ptr<juce::PropertiesFile> ReferenceMaxAudioProcessor::createEditorSettingsFile() const
{
    juce::PropertiesFile::Options options;
    options.applicationName     = "SvarogReferencerPlus";
    options.filenameSuffix      = "settings";
    options.osxLibrarySubFolder = "Application Support";
    options.folderName          = "Svarog Studio/Svarog Referencer +";
    options.storageFormat       = juce::PropertiesFile::storeAsXML;

    return std::make_unique<juce::PropertiesFile> (options);
}

void ReferenceMaxAudioProcessor::loadEditorSizeFromSettings()
{
    if (auto props = createEditorSettingsFile())
    {
        // Sizes written by builds before the 30%-taller default are stored as
        // layout version 1: ignore them once so the new default is used.
        if (props->getIntValue ("layoutVersion", 1) < currentLayoutVersion)
            return;

        const int w = props->getIntValue ("editorWidth", 920);
        const int h = props->getIntValue ("editorHeight", 0);

        if (w > 0)
            savedEditorWidth.store (w, std::memory_order_relaxed);
        if (h > 0)
            savedEditorHeight.store (h, std::memory_order_relaxed);
    }
}

void ReferenceMaxAudioProcessor::saveEditorSizeToSettings (int width, int height)
{
    if (auto props = createEditorSettingsFile())
    {
        if (width > 0)
            props->setValue ("editorWidth", width);
        if (height > 0)
            props->setValue ("editorHeight", height);
        props->setValue ("layoutVersion", currentLayoutVersion);
        props->saveIfNeeded();
    }
}

void ReferenceMaxAudioProcessor::setSavedEditorSize (int width, int height)
{
    if (width > 0)  savedEditorWidth.store (width, std::memory_order_relaxed);
    if (height > 0) savedEditorHeight.store (height, std::memory_order_relaxed);

    saveEditorSizeToSettings (savedEditorWidth.load (std::memory_order_relaxed),
                              savedEditorHeight.load (std::memory_order_relaxed));
}

int ReferenceMaxAudioProcessor::getSavedEditorWidth() const noexcept
{
    return savedEditorWidth.load (std::memory_order_relaxed);
}

int ReferenceMaxAudioProcessor::getSavedEditorHeight() const noexcept
{
    return savedEditorHeight.load (std::memory_order_relaxed);
}

ReferenceMaxAudioProcessor::~ReferenceMaxAudioProcessor()
{
    apvts.removeParameterListener ("listen_mode", this);
    apvts.removeParameterListener ("solo_slot", this);
    apvts.removeParameterListener ("num_visible_slots", this);
    apvts.removeParameterListener ("filter_solo", this);
    apvts.removeParameterListener ("filter_low_xover", this);
    apvts.removeParameterListener ("filter_high_xover", this);
    apvts.removeParameterListener ("mono", this);
    apvts.removeParameterListener ("swap_lr", this);
    apvts.removeParameterListener ("sides", this);
    apvts.removeParameterListener ("auto_sync", this);
    apvts.removeParameterListener ("session_auto_pause_minutes", this);

    for (int i = 0; i < maxReferenceSlots; ++i)
    {
        apvts.removeParameterListener ("follow_" + juce::String (i + 1), this);
        apvts.removeParameterListener ("follow_offset_" + juce::String (i + 1), this);
    }

    for (auto& slot : slots)
        if (slot != nullptr)
            slot->removeChangeListener (this);

    loadPool.removeAllJobs (true, 8000);

    for (auto& slot : slots)
        slot.reset();

    readAheadThread.stopThread (2000);
}
//==============================================================================

void ReferenceMaxAudioProcessor::resetSlotOrderToIdentity() noexcept
{
    for (int i = 0; i < maxReferenceSlots; ++i)
        slotOrder[(size_t) i].store (i, std::memory_order_relaxed);
}

int ReferenceMaxAudioProcessor::physicalIndexFor (int logicalIndex) const noexcept
{
    if (logicalIndex < 0)
        logicalIndex = 0;
    if (logicalIndex >= maxReferenceSlots)
        logicalIndex = maxReferenceSlots - 1;

    return slotOrder[(size_t) logicalIndex].load (std::memory_order_relaxed);
}

int ReferenceMaxAudioProcessor::logicalIndexFor (int physicalIndex) const noexcept
{
    for (int i = 0; i < maxReferenceSlots; ++i)
        if (slotOrder[(size_t) i].load (std::memory_order_relaxed) == physicalIndex)
            return i;

    return -1;
}

int ReferenceMaxAudioProcessor::paramNumberFor (int logicalIndex) const noexcept
{
    return physicalIndexFor (logicalIndex) + 1;
}

//==============================================================================

float ReferenceMaxAudioProcessor::getMatchTargetLufs() const noexcept
{
    if (matchTargetParam == nullptr)
        return -70.0f;

    return matchTargetParam->load();
}

void ReferenceMaxAudioProcessor::setMatchTargetLufs (float lufs)
{
    lufs = juce::jlimit (-70.0f, 0.0f, lufs);

    if (auto* p = apvts.getParameter ("match_target_lufs"))
    {
        const auto range = p->getNormalisableRange();
        const float normalised = range.convertTo0to1 (lufs);

        p->beginChangeGesture();
        p->setValueNotifyingHost (normalised);
        p->endChangeGesture();
    }
}

float ReferenceMaxAudioProcessor::captureMatchTargetFromDaw()
{
    const float current = dawLufsMeter.getShortTermLufs();

    if (current <= -40.0f)
        return -70.0f;

    setMatchTargetLufs (current);
    return current;
}

void ReferenceMaxAudioProcessor::clearMatchTarget()
{
    setMatchTargetLufs (-70.0f);
}

//==============================================================================

void ReferenceMaxAudioProcessor::addSlot()
{
    const int current = getNumVisibleSlots();
    if (current >= maxReferenceSlots)
        return;

    bool used[maxReferenceSlots] = {};
    for (int i = 0; i < current; ++i)
        used[slotOrder[(size_t) i].load (std::memory_order_relaxed)] = true;

    int nextPhysical = -1;
    for (int p = 0; p < maxReferenceSlots; ++p)
    {
        if (! used[p])
        {
            nextPhysical = p;
            break;
        }
    }

    if (nextPhysical < 0)
        return;

    slotOrder[(size_t) current].store (nextPhysical, std::memory_order_relaxed);

    if (auto* p = apvts.getParameter ("num_visible_slots"))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 ((float) (current + 1)));
        p->endChangeGesture();
    }

    if (auto* p = apvts.getParameter ("solo_slot"))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 ((float) current));
        p->endChangeGesture();
    }
}

void ReferenceMaxAudioProcessor::removeSlot (int logicalIndex)
{
    const int current = getNumVisibleSlots();

    if (current <= 0)
        return;

    if (logicalIndex < 0 || logicalIndex >= current)
        return;

    const int freedPhysical = slotOrder[(size_t) logicalIndex].load (std::memory_order_relaxed);

    for (int i = logicalIndex; i < current - 1; ++i)
        slotOrder[(size_t) i].store (slotOrder[(size_t) (i + 1)].load (std::memory_order_relaxed),
                                     std::memory_order_relaxed);

    slotOrder[(size_t) (current - 1)].store (current - 1, std::memory_order_relaxed);

    if (slots[(size_t) freedPhysical] != nullptr)
        slots[(size_t) freedPhysical]->reset();

    if (auto* p = apvts.getParameter ("gain_" + juce::String (freedPhysical + 1)))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (0.0f));
        p->endChangeGesture();
    }

    if (auto* p = apvts.getParameter ("follow_" + juce::String (freedPhysical + 1)))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (0.0f);
        p->endChangeGesture();
    }

    if (auto* p = apvts.getParameter ("follow_offset_" + juce::String (freedPhysical + 1)))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (0.0f));
        p->endChangeGesture();
    }

    if (auto* p = apvts.getParameter ("match_" + juce::String (freedPhysical + 1)))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (0.0f);
        p->endChangeGesture();
    }

    if (auto* p = apvts.getParameter ("num_visible_slots"))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 ((float) (current - 1)));
        p->endChangeGesture();
    }

    int newSolo = 0;
    if (current - 1 > 0)
    {
        newSolo = logicalIndex;
        if (newSolo > current - 2)
            newSolo = current - 2;
        if (newSolo < 0)
            newSolo = 0;
    }

    if (auto* p = apvts.getParameter ("solo_slot"))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 ((float) newSolo));
        p->endChangeGesture();
    }

    syncPlaybackState();
}

void ReferenceMaxAudioProcessor::resetSlotForNewFile (int logicalIndex)
{
    const int physical = physicalIndexFor (logicalIndex);

    if (slots[(size_t) physical] != nullptr)
        slots[(size_t) physical]->reset();

    const int paramNum = physical + 1;

    auto setFloatParam = [this] (const juce::String& id, float value)
    {
        if (auto* p = apvts.getParameter (id))
        {
            const auto range = p->getNormalisableRange();
            p->beginChangeGesture();
            p->setValueNotifyingHost (range.convertTo0to1 (value));
            p->endChangeGesture();
        }
    };

    setFloatParam ("gain_" + juce::String (paramNum), 0.0f);
    setFloatParam ("follow_" + juce::String (paramNum), 0.0f);
    setFloatParam ("follow_offset_" + juce::String (paramNum), 0.0f);
    setFloatParam ("match_" + juce::String (paramNum), 0.0f);

    syncPlaybackState();
}

void ReferenceMaxAudioProcessor::clampSoloSlotToVisible()
{
    const auto visible = getNumVisibleSlots();

    if (visible <= 0)
        return;

    const auto solo = getSoloSlot();

    if (solo >= visible)
    {
        if (auto* p = apvts.getParameter ("solo_slot"))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 ((float) (visible - 1)));
            p->endChangeGesture();
        }
    }
}

//==============================================================================

juce::AudioProcessorValueTreeState::ParameterLayout ReferenceMaxAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterChoice> (
    juce::ParameterID { "listen_mode", 1 },
    "Listen",
    juce::StringArray { "DAW", "Reference" },
    0));

    layout.add (std::make_unique<juce::AudioParameterBool> (
    juce::ParameterID { "sides", 1 },
    "Sides",
    false));

    layout.add (std::make_unique<juce::AudioParameterBool> (
    juce::ParameterID { "auto_sync", 1 },
    "Auto Sync",
    true));

    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "solo_slot", 1 },
        "Solo Slot",
        0, maxReferenceSlots - 1, 0));

    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "num_visible_slots", 1 },
        "Visible Slots",
        0, maxReferenceSlots, 0));

    for (int i = 0; i < maxReferenceSlots; ++i)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "gain_" + juce::String (i + 1), 1 },
            "Ref " + juce::String (i + 1) + " Gain",
            juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f),
            0.0f,
            juce::AudioParameterFloatAttributes().withLabel ("dB")));
    }

    for (int i = 0; i < maxReferenceSlots; ++i)
    {
        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { "follow_" + juce::String (i + 1), 1 },
            "Ref " + juce::String (i + 1) + " Follow",
            false));
    }

    for (int i = 0; i < maxReferenceSlots; ++i)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "follow_offset_" + juce::String (i + 1), 1 },
            "Ref " + juce::String (i + 1) + " Offset",
            juce::NormalisableRange<float> (-120.0f, 120.0f, 0.001f),
            0.0f,
            juce::AudioParameterFloatAttributes().withLabel ("s")));
    }

    for (int i = 0; i < maxReferenceSlots; ++i)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "follow_offset_manual_" + juce::String (i + 1), 1 },
            "Ref " + juce::String (i + 1) + " Manual Offset",
            juce::NormalisableRange<float> (-120.0f, 120.0f, 0.001f),
            0.0f,
            juce::AudioParameterFloatAttributes().withLabel ("s")));
    }

    for (int i = 0; i < maxReferenceSlots; ++i)
    {
        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { "match_" + juce::String (i + 1), 1 },
            "Ref " + juce::String (i + 1) + " Match",
            false));
    }

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "match_target_lufs", 1 },
        "Match Target",
        juce::NormalisableRange<float> (-70.0f, 0.0f, 0.1f),
        -70.0f,
        juce::AudioParameterFloatAttributes().withLabel ("LUFS")));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "filter_solo", 1 },
        "Filter Solo",
        juce::StringArray { "Off", "Low", "Mid", "High" },
        0));

    {
        juce::NormalisableRange<float> lowRange (20.0f, 2000.0f, 0.0f, 0.3f);
        lowRange.setSkewForCentre (250.0f);
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "filter_low_xover", 1 },
            "Filter Low Xover",
            lowRange,
            250.0f,
            juce::AudioParameterFloatAttributes().withLabel ("Hz")));
    }

    {
        juce::NormalisableRange<float> highRange (500.0f, 20000.0f, 0.0f, 0.3f);
        highRange.setSkewForCentre (4000.0f);
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "filter_high_xover", 1 },
            "Filter Mid/High Xover",
            highRange,
            4000.0f,
            juce::AudioParameterFloatAttributes().withLabel ("Hz")));
    }

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "mono", 1 },
        "Mono",
        false));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "swap_lr", 1 },
        "Swap L/R",
        false));



        // Auto-pause threshold for the session timer. Stored in minutes
    // (1..60). Read as a raw atomic; the SessionStrip field edits it via
    // a DraggableValueBox, which is why it lives in the APVTS instead of
    // inside SessionTimer. SessionTimer caches the value in an atomic
    // each time it changes — see the parameter listener below.
    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "session_auto_pause_minutes", 1 },
        "Auto Pause After",
        1, 60, 5));   // 1..60 minutes, default 5

    return layout;
}

const juce::String ReferenceMaxAudioProcessor::getName() const { return JucePlugin_Name; }
bool ReferenceMaxAudioProcessor::acceptsMidi() const { return false; }
bool ReferenceMaxAudioProcessor::producesMidi() const { return false; }
bool ReferenceMaxAudioProcessor::isMidiEffect() const { return false; }
double ReferenceMaxAudioProcessor::getTailLengthSeconds() const { return 0.0; }

int ReferenceMaxAudioProcessor::getNumPrograms() { return 1; }
int ReferenceMaxAudioProcessor::getCurrentProgram() { return 0; }
void ReferenceMaxAudioProcessor::setCurrentProgram (int) {}
const juce::String ReferenceMaxAudioProcessor::getProgramName (int) { return {}; }
void ReferenceMaxAudioProcessor::changeProgramName (int, const juce::String&) {}

void ReferenceMaxAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const auto numChannels = juce::jmax (1, getTotalNumOutputChannels());

    // ---- Slots ----
    for (auto& slot : slots)
    {
        if (slot != nullptr)
            slot->prepare (sampleRate, samplesPerBlock, numChannels);
    }

    // ---- Gain smoothing ----
    gainSmoothed.reset (sampleRate, 0.005);
    gainSmoothed.setCurrentAndTargetValue (1.0f);

    // ---- Filters ----
    // Read the parameters once (with null-guards for the case where
    // the parameter IDs haven't been registered yet in some host).
    const float lowHz  = filterLowXover  ? filterLowXover->load()  : 250.0f;
    const float highHz = filterHighXover ? filterHighXover->load() : 4000.0f;
    const int   solo   = filterSolo      ? (int) filterSolo->load() : 0;

    dawFilter.prepare (sampleRate, samplesPerBlock, numChannels);
    dawFilter.setCrossovers (lowHz, highHz);
    dawFilter.setSolo (solo);

    refFilter.prepare (sampleRate, samplesPerBlock, numChannels);
    refFilter.setCrossovers (lowHz, highHz);
    refFilter.setSolo (solo);

    // ---- Analysers & meters ----
    dawAnalyzer.prepare (sampleRate);
    refAnalyzer.prepare (sampleRate);

    outputMeter.reset();
    lufsMeter.prepare (sampleRate, samplesPerBlock);
    dawLufsMeter.prepare (sampleRate, samplesPerBlock);

    // ---- Reference processing buffers ----
    refAnalysisBuffer.setSize (numChannels,
                               juce::jmax (1, samplesPerBlock),
                               false, true, true);

    analyserScratch.setSize (numChannels,
                              juce::jmax (1, samplesPerBlock),
                              false, true, true);

    autoSyncCaptureSampleRate = (int) juce::roundToInt (sampleRate);
    autoSyncCaptureLength.store (
        juce::jmax (1, (int) juce::roundToInt (autoSyncCaptureSeconds * sampleRate)));
    autoSyncCaptureBuffer.setSize (1, autoSyncCaptureLength.load(),
                                    false, true, true);
    autoSyncCaptureBuffer.clear();
    autoSyncCaptureWrite.store (0);
    autoSyncCaptureActive.store (false);                          

    // ---- One-block input delay (existing) ----
    inputDelayBuffer.setSize (numChannels,
                              juce::jmax (1, samplesPerBlock),
                              false, true, true);
    inputDelayBuffer.clear();
    inputDelayPrimed = false;

    // ---- Fixed-block I/O ring (FL Studio / variable-block hosts) ----
    //
    // The audio pipeline downstream assumes a stable block size. If a
    // host delivers variable-size blocks (FL Studio can send as small
    // as 1-sample blocks), we accumulate incoming audio in a ring until
    // we have a full `processingBlockSize` chunk, process that, and
    // drain the output ring back to the host in whatever size it asks.
    //
    // This costs one block of latency (reported below) — additive to
    // the input delay line already in place.
    processingBlockSize = juce::jmax (1, samplesPerBlock);

    const int ringCapacity = processingBlockSize * 2;   // two full blocks

    inputRing.setSize (numChannels, ringCapacity, false, true, true);
    inputRing.clear();

    outputRing.setSize (numChannels, ringCapacity, false, true, true);
    outputRing.clear();

    processBuffer.setSize (numChannels, processingBlockSize, false, true, true);
    processBuffer.clear();

    inputWritePos  = 0;
    inputReadPos   = 0;
    inputFill      = 0;

    outputWritePos = 0;
    outputReadPos  = 0;
    outputFill     = 0;

    // ---- Reported latency ----
    // Two blocks: one for the input delay line, one for the fixed-block
    // FIFO. The host's PDC compensates automatically.
    setLatencySamples (2 * processingBlockSize);

    // ---- Declick envelope rates ----
    // 20 ms fade for mode switches and transport toggles.
    slowStep = 1.0f / (0.005f * (float) juce::jmax (1.0, sampleRate));
    // One block, for the transport-jump fade that must complete within
    // the headroom the input delay line gives us.
    medStep  = 1.0f / (float) juce::jmax (1, samplesPerBlock);

    // ---- Declick state reset ----
    declickPhase      = DeclickPhase::idle;
    declickReason     = DeclickReason::None;
    declickHoldFadeIn = false;
    outFade           = 1.0f;
    pendingModeChange    = -1;
    pendingTransportStop = false;

    effectiveIsReferenceMode = listenMode ? (listenMode->load() >= 0.5f) : false;

    // ---- Reference-slot fade ----
    refSlotFade     = 1.0f;
    refSlotFadeStep = slowStep;

    // ---- Transport tracking ----
    lastDawIsPlaying      = true;
    lastDawPositionSeen   = -1.0;
    lastListenModeIndex   = listenMode ? (int) listenMode->load() : 0;
    lastRefSourcePhysical = -1;

    lastSessionBpm        = -1.0;
    lastSessionPosition   = -1.0;

    lastKnownDawSeconds.store (-1.0);

    // ---- Per-slot follow mode (restore from APVTS) ----
    for (int i = 0; i < maxReferenceSlots; ++i)
        slots[(size_t) i]->setFollowMode (followParams[(size_t) i]->load() >= 0.5f);

    // ---- Playback state sync ----
    syncPlaybackState();
}

void ReferenceMaxAudioProcessor::releaseResources()
{
    for (auto& slot : slots)
        slot->releaseResources();

    dawFilter.reset();
    refFilter.reset();
    dawAnalyzer.reset();
    refAnalyzer.reset();
    outputMeter.reset();
    lufsMeter.reset();
    dawLufsMeter.reset();
    inputRing.clear();
    outputRing.clear();
    processBuffer.clear();
    inputWritePos  = 0;
    inputReadPos   = 0;
    inputFill      = 0;
    outputWritePos = 0;
    outputReadPos  = 0;
    outputFill     = 0;
}

bool ReferenceMaxAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
        && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    return layouts.getMainOutputChannelSet() == layouts.getMainInputChannelSet();
}

void ReferenceMaxAudioProcessor::applyMono (juce::AudioBuffer<float>& buffer, int n) noexcept
{
    if (buffer.getNumChannels() < 2 || n <= 0)
        return;

    auto* L = buffer.getWritePointer (0);
    auto* R = buffer.getWritePointer (1);

    for (int i = 0; i < n; ++i)
    {
        const float m = (L[i] + R[i]) * 0.5f;
        L[i] = m;
        R[i] = m;
    }
}

void ReferenceMaxAudioProcessor::applySides (juce::AudioBuffer<float>& buffer,
                                             int n) noexcept
{
    if (buffer.getNumChannels() < 2 || n <= 0)
        return;

    auto* L = buffer.getWritePointer (0);
    auto* R = buffer.getWritePointer (1);

    // Encode to M/S, zero M, keep S, decode back to L/R.
    //   M = 0.5 * (L + R)
    //   S = 0.5 * (L - R)
    //   L' = +S
    //   R' = -S
    for (int i = 0; i < n; ++i)
    {
        const float s = 0.5f * (L[i] - R[i]);
        L[i] =  s;
        R[i] = -s;
    }
}

void ReferenceMaxAudioProcessor::applySwapLR (juce::AudioBuffer<float>& buffer, int n) noexcept
{
    if (buffer.getNumChannels() < 2 || n <= 0)
        return;

    auto* L = buffer.getWritePointer (0);
    auto* R = buffer.getWritePointer (1);

    for (int i = 0; i < n; ++i)
        std::swap (L[i], R[i]);
}

void ReferenceMaxAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                                juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const int n = buffer.getNumSamples();
    if (n <= 0)
        return;

    // Push the host's incoming audio into the input ring.
    pushInputRing (buffer, n);

    advanceAutoSyncCapture (buffer, n);

    // Process every full block currently available in the input ring.
    // Usually this runs once per call (if n == processingBlockSize) or
    // not at all (if n < processingBlockSize and we're still filling).
    // If the host sends a burst larger than one block, the loop catches
    // up.
    while (inputFill >= processingBlockSize)
    {
        // Pull a full block from the input ring into processBuffer.
        for (int ch = 0; ch < processBuffer.getNumChannels(); ++ch)
        {
            auto* dst = processBuffer.getWritePointer (ch);
            auto* src = inputRing.getReadPointer (juce::jmin (ch, inputRing.getNumChannels() - 1));

            for (int s = 0; s < processingBlockSize; ++s)
                dst[s] = src[(inputReadPos + s) % inputRing.getNumSamples()];
        }

        inputReadPos = (inputReadPos + processingBlockSize) % inputRing.getNumSamples();
        inputFill   -= processingBlockSize;

        // Run the existing pipeline on the fixed-size block.
        processBlockInternal (processBuffer, midi);

        // Push the processed block into the output ring.
        for (int ch = 0; ch < outputRing.getNumChannels(); ++ch)
        {
            auto* dst = outputRing.getWritePointer (ch);
            auto* src = processBuffer.getReadPointer (juce::jmin (ch, processBuffer.getNumChannels() - 1));

            for (int s = 0; s < processingBlockSize; ++s)
                dst[(outputWritePos + s) % outputRing.getNumSamples()] = src[s];
        }

        outputWritePos = (outputWritePos + processingBlockSize) % outputRing.getNumSamples();
        outputFill    += processingBlockSize;
    }

    // Pull `n` samples out of the output ring for the host. On the very
    // first few blocks of a session the output ring is empty and we
    // output silence — that's the one-block latency.
    pullOutputRing (buffer, n);
}

void ReferenceMaxAudioProcessor::advanceAutoSyncCapture (
    const juce::AudioBuffer<float>& buffer, int n) noexcept
{
    if (! autoSyncCaptureActive.load())
        return;

    const int len  = autoSyncCaptureLength.load();
    const int pos  = autoSyncCaptureWrite.load();

    if (pos >= len)
    {
        // Capture complete — flag it, the message thread picks it up.
        autoSyncCaptureActive.store (false);
        return;
    }

    // Record the DAW transport position that the capture's first sample
    // corresponds to. The correlator must use the *start* of the capture,
    // not the position at the end of the capture window — otherwise the
    // computed offset is wrong by the whole capture duration.
    if (pos == 0)
    {
        double startSeconds = -1.0;

        if (auto* ph = getPlayHead())
        {
            auto info = ph->getPosition();
            if (info.hasValue())
                if (auto t = info->getTimeInSeconds())
                    startSeconds = *t;
        }

        autoSyncCaptureStartSeconds.store (startSeconds);
    }

    const int chans = juce::jmin (buffer.getNumChannels(),
                                  autoSyncCaptureBuffer.getNumChannels());
    const int toCopy = juce::jmin (n, len - pos);

    // Mix to mono (mean of channels) into the capture buffer.
    auto* dst = autoSyncCaptureBuffer.getWritePointer (0);
    for (int s = 0; s < toCopy; ++s)
    {
        float sum = 0.0f;
        for (int ch = 0; ch < chans; ++ch)
            sum += buffer.getReadPointer (ch)[s];
        dst[pos + s] = sum / (float) juce::jmax (1, chans);
    }

    autoSyncCaptureWrite.store (pos + toCopy);

    if (pos + toCopy >= len)
        autoSyncCaptureActive.store (false);
}

void ReferenceMaxAudioProcessor::startAutoSync()
{
    if (autoSyncCaptureActive.load())
        return;   // already capturing

    autoSyncCaptureWrite.store (0);
    autoSyncCaptureBuffer.clear();
    autoSyncCaptureStartSeconds.store (-1.0);
    autoSyncLastRunValid.store (false);
    autoSyncCaptureActive.store (true);
}

void ReferenceMaxAudioProcessor::finishAutoSync (int captureSampleRate)
{
    if (autoSyncCaptureActive.load())
        return;

    if (autoSyncLastRunValid.load())
        return;

    if (autoSyncJobInFlight.load())
        return;

    const int len = autoSyncCaptureLength.load();
    const int written = autoSyncCaptureWrite.load();

    if (written < len)
        return;

    const int slotIndex = getSoloSlot();
    auto& refSlot = *slots[(size_t) physicalIndexFor (slotIndex)];

    if (! refSlot.isLoaded())
        return;

    const auto refFile = refSlot.getFile();

    if (! refFile.existsAsFile())
        return;

    const double dawPos = autoSyncCaptureStartSeconds.load();

    if (dawPos < 0.0)
        return;

    // Snapshot the capture buffer, because the audio thread will overwrite
    // it on the next auto-sync. We copy it now on the message thread (fast
    // — 8 s × 48 kHz is only 384 k floats = 1.5 MB), then hand it to the
    // worker.
    juce::AudioBuffer<float> captureCopy;
    captureCopy.makeCopyOf (autoSyncCaptureBuffer, false);

    autoSyncJobInFlight.store (true);

    struct AutoSyncJob : juce::ThreadPoolJob
    {
        AutoSyncJob (ReferenceMaxAudioProcessor& p,
                     juce::AudioBuffer<float> capture,
                     juce::File file,
                     int captureSR,
                     double dawPos)
            : juce::ThreadPoolJob ("AutoSync"),
              processor (p),
              captureBuffer (std::move (capture)),
              referenceFile (std::move (file)),
              sampleRate (captureSR),
              dawPosition (dawPos)
        {}

        JobStatus runJob() override
        {
            // Read the entire reference directly from disk with a
            // fresh AudioFormatReader — independent of the slot's
            // AudioTransportSource, so no audio-thread lock is touched.
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();

            std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (referenceFile));

            if (reader == nullptr)
            {
                processor.autoSyncJobInFlight.store (false);
                return jobHasFinished;
            }

            const int numSamples = (int) juce::jmin (
                (juce::int64) (reader->lengthInSamples),
                (juce::int64) juce::roundToInt (
                    reader->sampleRate * 600.0));   // cap at 10 min

            juce::AudioBuffer<float> refBuffer (1, numSamples);
            refBuffer.clear();

            // Read in chunks — one big read() can stall on slow disks.
            juce::AudioBuffer<float> chunk (reader->numChannels, 65536);
            int destPos = 0;

            while (destPos < numSamples)
            {
                const int toRead = juce::jmin (65536, numSamples - destPos);
                chunk.clear();
                reader->read (&chunk, 0, toRead, destPos, true, true);

                // Mix to mono into refBuffer.
                auto* dst = refBuffer.getWritePointer (0);
                for (int s = 0; s < toRead; ++s)
                {
                    float sum = 0.0f;
                    for (int ch = 0; ch < chunk.getNumChannels(); ++ch)
                        sum += chunk.getReadPointer (ch)[s];
                    dst[destPos + s] = sum / (float) juce::jmax (1, chunk.getNumChannels());
                }

                destPos += toRead;
            }

            // Now run the correlator. The reference was read at its own
            // native rate, so pass both rates so the correlation resamples
            // them to a common rate before matching.
            const double refSampleRate = reader->sampleRate;

            auto result = AutoSync::findOffsetSeconds (captureBuffer, refBuffer,
                                                       (double) sampleRate,
                                                       refSampleRate,
                                                       dawPosition);

            processor.storeAutoSyncResult (result);

            processor.autoSyncJobInFlight.store (false);
            return jobHasFinished;
        }

        ReferenceMaxAudioProcessor& processor;
        juce::AudioBuffer<float> captureBuffer;
        juce::File referenceFile;
        int sampleRate = 0;
        double dawPosition = 0.0;
    };

    loadPool.addJob (new AutoSyncJob (*this, std::move (captureCopy),
                                      refFile, captureSampleRate, dawPos),
                     true);
}

void ReferenceMaxAudioProcessor::storeAutoSyncResult (const AutoSync::Result& result)
{
    // Called from the worker thread — but this method is executed
    // synchronously from the job, then the message thread picks up
    // `autoSyncLastRunValid` on its next timer tick. Use atomics so the
    // handoff is safe.
    autoSyncLastOffsetSeconds.store ((float) result.offsetSeconds);
    autoSyncLastConfidence.store (result.confidence);
    autoSyncLastRunValid.store (true);

    // Also queue the write to the follow_offset parameter — that has to
    // happen on the message thread because it notifies the host.
    juce::MessageManager::callAsync (
        [this, offset = result.offsetSeconds, valid = result.valid]()
        {
            if (! valid)
                return;

            const int slotIndex = getSoloSlot();
            const int slotParamNum = physicalIndexFor (slotIndex) + 1;
            const juce::String id = "follow_offset_" + juce::String (slotParamNum);

            if (auto* p = apvts.getParameter (id))
            {
                const auto& range = p->getNormalisableRange();
                const float clamped = juce::jlimit ((float) range.start,
                                                    (float) range.end,
                                                    (float) offset);
                const float norm = range.convertTo0to1 (clamped);

                p->beginChangeGesture();
                p->setValueNotifyingHost (norm);
                p->endChangeGesture();
            }
        });
}

void ReferenceMaxAudioProcessor::pushInputRing (const juce::AudioBuffer<float>& src,
                                                int numSamples)
{
    const int ringSize = inputRing.getNumSamples();
    const int chans    = juce::jmin (src.getNumChannels(), inputRing.getNumChannels());

    for (int ch = 0; ch < chans; ++ch)
    {
        auto* dstRing = inputRing.getWritePointer (ch);
        const auto* srcPtr = src.getReadPointer (ch);

        for (int s = 0; s < numSamples; ++s)
            dstRing[(inputWritePos + s) % ringSize] = srcPtr[s];
    }

    // Any extra input channels beyond what the ring holds: skip. Ring
    // is sized to the plugin's channel count; host buffers can't have
    // more channels than that at the top level.

    inputWritePos = (inputWritePos + numSamples) % ringSize;
    inputFill    += numSamples;
}

void ReferenceMaxAudioProcessor::pullOutputRing (juce::AudioBuffer<float>& dst,
                                                 int numSamples)
{
    const int ringSize = outputRing.getNumSamples();
    const int chans    = juce::jmin (dst.getNumChannels(), outputRing.getNumChannels());

    const int toRead = juce::jmin (numSamples, outputFill);

    for (int ch = 0; ch < chans; ++ch)
    {
        auto* dstPtr = dst.getWritePointer (ch);
        const auto* srcRing = outputRing.getReadPointer (ch);

        for (int s = 0; s < toRead; ++s)
            dstPtr[s] = srcRing[(outputReadPos + s) % ringSize];

        for (int s = toRead; s < numSamples; ++s)
            dstPtr[s] = 0.0f;   // underrun (startup): silence
    }

    // Clear any remaining channels the host buffer has that we didn't
    // fill above (mono host, stereo plugin, etc.).
    for (int ch = chans; ch < dst.getNumChannels(); ++ch)
        dst.clear (ch, 0, numSamples);

    outputReadPos = (outputReadPos + toRead) % ringSize;
    outputFill   -= toRead;
}

void ReferenceMaxAudioProcessor::processBlockInternal (juce::AudioBuffer<float>& buffer,
                                                       juce::MidiBuffer& midi)
{
    
    juce::ignoreUnused (midi);
    juce::ScopedNoDenormals noDenormals;

    const auto totalNumInputChannels = getTotalNumInputChannels();
    const auto totalNumOutputChannels = getTotalNumOutputChannels();

    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    // --- Session tracking: audio activity ---------------------------------
    // Check the raw input magnitude before any gain, muting, or mode
    // switching. This answers "is there audio flowing in from the DAW",
    // which is what the timer cares about, not "is the plugin emitting
    // sound".
    {
        const int n = buffer.getNumSamples();
        if (n > 0 && buffer.getNumChannels() > 0)
        {
            const auto mag = buffer.getMagnitude (0, n);
            if (mag > 0.005f)
                sessionTimer.reportAudioActivity();
        }
    }

    
    const int filterSoloIndex = (int) filterSolo->load();
    const float lowHz  = filterLowXover->load();
    const float highHz = filterHighXover->load();

    dawFilter.setSolo (filterSoloIndex);
    dawFilter.setCrossovers (lowHz, highHz);

    refFilter.setSolo (filterSoloIndex);
    refFilter.setCrossovers (lowHz, highHz);

    const bool monoOn = monoParam->load() >= 0.5f;
    const bool swapOn = swapLRParam->load() >= 0.5f;
    const bool sidesOn = sidesParam->load() >= 0.5f;

    const bool isInReferenceMode = effectiveIsReferenceMode;
    const int  visible = getNumVisibleSlots();

    bool dawIsPlaying = true;
    double dawPositionSeconds = -1.0;

    if (auto* ph = getPlayHead())
    {
        auto pos = ph->getPosition();

        if (pos.hasValue())
        {
            dawIsPlaying = pos->getIsPlaying();

            if (auto time = pos->getTimeInSeconds())
                dawPositionSeconds = *time;

            // --- Session tracking: transport activity --------------------
            // Three signals count as transport activity:
            //   1. isPlaying() is true
            //   2. playhead position advanced since last block
            //   3. BPM changed since last block
            // Same rules as Svarog Project Timer.
            {
                bool transportActive = false;

                if (dawIsPlaying)
                    transportActive = true;

                if (dawPositionSeconds >= 0.0
                    && std::abs (dawPositionSeconds - lastSessionPosition) > 0.001)
                {
                    transportActive = true;
                }

                if (auto bpmOpt = pos->getBpm())
                {
                    const double bpm = *bpmOpt;
                    if (bpm > 0.0
                        && std::abs (bpm - lastSessionBpm) > 0.01)
                    {
                        transportActive = true;
                    }
                    lastSessionBpm = bpm;
                }



                if (dawPositionSeconds >= 0.0)
                    lastSessionPosition = dawPositionSeconds;

                if (transportActive)
                    sessionTimer.reportTransportActivity();
            }
        }
    }

    if (dawPositionSeconds >= 0.0)
        lastKnownDawSeconds.store (dawPositionSeconds);

    // Mode switch: deferred flip, slow fade both ways.
    {
        const int listenModeIndex = (int) listenMode->load();

        if (listenModeIndex != lastListenModeIndex)
        {
            lastListenModeIndex = listenModeIndex;
            requestModeSwitch (listenModeIndex);
        }
    }

    // Transport toggle: only declick on stop, never on start.
    {
        if (dawIsPlaying != lastDawIsPlaying)
        {
            lastDawIsPlaying = dawIsPlaying;

            if (! dawIsPlaying)
            {
                pendingTransportStop = true;
                requestTransportFade (false);

                // Pause every reference slot immediately, so no reference
                // audio is emitted on the stop block. In AU/Standalone hosts
                // the audio buffer still contains data on the stop block,
                // and letting the reference play through it produces an
                // audible fragment.
                syncPlaybackState (false);
            }
            else
            {
                syncPlaybackState (true);
            }
        }
    }

    // Transport jump: detect from the host's position report, fade out
    // the block *currently in the input delay buffer* (which is the
    // previous block's audio, continuous with what came before).
    {
        if (dawIsPlaying && dawPositionSeconds >= 0.0)
        {
            if (lastDawPositionSeen >= 0.0)
            {
                const double expectedNext = lastDawPositionSeen
                                          + (double) buffer.getNumSamples()
                                            / juce::jmax (1.0, getSampleRate());

                const double drift = std::abs (dawPositionSeconds - expectedNext);

                if (drift > 0.050)
                    requestTransportFade (true);
            }

            lastDawPositionSeen = dawPositionSeconds;
        }
        else
        {
            lastDawPositionSeen = -1.0;
        }
    }

    const int n = buffer.getNumSamples();
    if (n <= 0)
        return;

    // --- One-block input delay ------------------------------------------
    //
    // Swap the freshly-received input with the delay buffer BEFORE any
    // processing. `buffer` now holds the previous block's input, which
    // we will process and emit. The current input is stored for next
    // call. This means the filters never see a transport jump as a
    // step input: they always see audio that is continuous with what
    // came before.

    if (inputDelayBuffer.getNumSamples() >= n)
    {
        if (inputDelayPrimed)
        {
            swapInputWithDelayBuffer (buffer, n);
        }
        else
        {
            const int chans = juce::jmin (buffer.getNumChannels(),
                                          inputDelayBuffer.getNumChannels());

            for (int ch = 0; ch < chans; ++ch)
                inputDelayBuffer.copyFrom (ch, 0, buffer, ch, 0, n);

            buffer.clear();
            inputDelayPrimed = true;
        }
    }

dawFilter.process (buffer);

if (swapOn) applySwapLR (buffer, n);
if (monoOn) applyMono (buffer, n);
if (sidesOn) applySides (buffer, n);

// Analyser input: in Sides mode the mono-sum the analyser computes
// would cancel to zero (L = +S, R = −S), so feed it a scratch copy
// with both channels set to L (= +S). That makes the analyser's sum
// return the Side signal instead of silence. The output buffer is
// untouched, so the host and the meters still see the real L/R.
if (sidesOn)
{
    analyserScratch.makeCopyOf (buffer, false);
    if (analyserScratch.getNumChannels() >= 2)
        analyserScratch.copyFrom (1, 0, analyserScratch, 0, 0, n);
    dawAnalyzer.pushSamples (analyserScratch, 0, n);
}
else
{
    dawAnalyzer.pushSamples (buffer, 0, n);
}

dawLufsMeter.pushSamples (buffer, 0, n);

    bool refHasAudio = false;

    if (visible > 0)
    {
        const auto solo = getSoloSlot();
        const auto soloPhysical = physicalIndexFor (solo);
        auto& soloRefSlot = *slots[(size_t) soloPhysical];

        refHasAudio = soloRefSlot.isLoaded();

        if (refHasAudio)
        {
            if (soloPhysical != lastRefSourcePhysical)
            {
                refSlotFade = 0.0f;
                lastRefSourcePhysical = soloPhysical;

                // New reference source: restart the integrated loudness
                // measurement so it reflects only this track.
                lufsMeter.reset();
            }

            if (soloRefSlot.isFollowMode() && dawPositionSeconds >= 0.0)
            {
                const auto& offsetSource = isAutoSyncMode() ? offsetParams : manualOffsetParams;
                const double offset = (double) offsetSource[(size_t) soloPhysical]->load();
                soloRefSlot.setFollowTargetSeconds (dawPositionSeconds - offset);
            }

            // Size the reference buffer to exactly `n` samples so FilterProcessor
            // (which processes buffer.getNumSamples() samples) doesn't see trailing
            // silence past n. If the host delivers blocks smaller than
            // samplesPerBlock — which is normal on many hosts — the old code was
            // feeding the filter a block of audio followed by silence, creating a
            // step at every block boundary that the LR4 filter turned into an
            // audible buzz once a filter was engaged.
            refAnalysisBuffer.setSize (refAnalysisBuffer.getNumChannels(),
                                    n,
                                    false,   // don't keep existing content
                                    false,   // don't clear extra space
                                    true);   // avoid reallocating — already sized to samplesPerBlock

            refAnalysisBuffer.clear();

            juce::AudioSourceChannelInfo info (&refAnalysisBuffer, 0, n);
            soloRefSlot.getNextAudioBlock (info);

            float gainDb = gainParams[(size_t) soloPhysical]->load();

            if (matchParams[(size_t) soloPhysical]->load() >= 0.5f)
            {
                const float targetLufs = matchTargetParam->load();
                const float refLufs = soloRefSlot.getIntegratedLufs();

                if (targetLufs > -69.5f && refLufs > -69.5f)
                    gainDb += (targetLufs - refLufs);
            }

            gainSmoothed.setTargetValue (juce::Decibels::decibelsToGain (gainDb));
            gainSmoothed.applyGain (refAnalysisBuffer, n);

            {
                const int chans = refAnalysisBuffer.getNumChannels();
                float env = refSlotFade;

                for (int s = 0; s < n; ++s)
                {
                    for (int ch = 0; ch < chans; ++ch)
                        refAnalysisBuffer.getWritePointer (ch)[s] *= env;

                    if (env < 1.0f)
                        env = juce::jmin (1.0f, env + refSlotFadeStep);
                }

                refSlotFade = env;
            }

refFilter.process (refAnalysisBuffer);

if (swapOn) applySwapLR (refAnalysisBuffer, n);
if (monoOn) applyMono (refAnalysisBuffer, n);
if (sidesOn) applySides (refAnalysisBuffer, n);

if (sidesOn)
{
    analyserScratch.makeCopyOf (refAnalysisBuffer, false);
    if (analyserScratch.getNumChannels() >= 2)
        analyserScratch.copyFrom (1, 0, analyserScratch, 0, 0, n);
    refAnalyzer.pushSamples (analyserScratch, 0, n);
}
else
{
    refAnalyzer.pushSamples (refAnalysisBuffer, 0, n);
}
        }
    }

    const bool effectivelyPlaying = dawIsPlaying || pendingTransportStop;

    if (isInReferenceMode)
    {
        buffer.clear();

        if (effectivelyPlaying && refHasAudio
            && refAnalysisBuffer.getNumSamples() >= n)
        {
            const int outChans = buffer.getNumChannels();
            const int srcChans = refAnalysisBuffer.getNumChannels();

            for (int ch = 0; ch < outChans; ++ch)
            {
                const int srcCh = juce::jmin (ch, srcChans - 1);
                buffer.copyFrom (ch, 0, refAnalysisBuffer, srcCh, 0, n);
            }
        }
    }

    applyOutputDeclick (buffer, n);

    outputMeter.pushSamples (buffer, 0, n);
    lufsMeter.pushSamples (buffer, 0, n);
}

bool ReferenceMaxAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* ReferenceMaxAudioProcessor::createEditor()
{
    return new ReferenceMaxAudioProcessorEditor (*this);
}

void ReferenceMaxAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();

    for (int i = 0; i < maxReferenceSlots; ++i)
        state.setProperty ("slotOrder_" + juce::String (i),
                           slotOrder[(size_t) i].load (std::memory_order_relaxed),
                           nullptr);

    for (int i = 0; i < maxReferenceSlots; ++i)
    {
        auto& slot = *slots[(size_t) i];
        state.setProperty ("file_" + juce::String (i), slot.getFile().getFullPathName(), nullptr);
        state.setProperty ("pos_" + juce::String (i), slot.getNormalizedPosition(), nullptr);
        state.setProperty ("loopEnabled_" + juce::String (i), slot.isLoopEnabled(), nullptr);

        const int numRegions = slot.getNumLoopRegions();
        const int activeIdx  = slot.getActiveLoopIndex();

        state.setProperty ("loopCount_" + juce::String (i), numRegions, nullptr);
        state.setProperty ("activeLoop_" + juce::String (i), activeIdx, nullptr);

        for (int r = 0; r < numRegions; ++r)
        {
            const auto& region = slot.getLoopRegion (r);
            const auto prefix = "loop_" + juce::String (i) + "_" + juce::String (r);

            state.setProperty (prefix + "_start", region.startNorm, nullptr);
            state.setProperty (prefix + "_end",   region.endNorm,   nullptr);
        }

            // Persist the analyser detail factor (the "Q:" setting). Both
            // analysers are driven together by the Q button, so save the DAW
            // one's factor; on load the same value is applied to both.
            state.setProperty ("analyserDetailFactor",
                            dawAnalyzer.getDetailFactor(),
                            nullptr);

    sessionTimer.writeToTree (state);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}
}
void ReferenceMaxAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        auto state = juce::ValueTree::fromXml (*xml);

        if (state.hasType (apvts.state.getType()))
            apvts.replaceState (state);

        resetSlotOrderToIdentity();

        bool orderRestored[maxReferenceSlots] = {};
        int  restoredCount = 0;

        for (int i = 0; i < maxReferenceSlots; ++i)
        {
            const auto prop = state.getProperty ("slotOrder_" + juce::String (i));

            if (prop.isVoid())
                continue;

            const int p = (int) prop;

            if (p < 0 || p >= maxReferenceSlots || orderRestored[p])
                continue;

            slotOrder[(size_t) i].store (p, std::memory_order_relaxed);
            orderRestored[p] = true;
            ++restoredCount;
        }

        if (restoredCount < maxReferenceSlots)
        {
            int nextFree = 0;
            for (int i = 0; i < maxReferenceSlots; ++i)
            {
                if (orderRestored[slotOrder[(size_t) i].load (std::memory_order_relaxed)])
                    continue;

                while (nextFree < maxReferenceSlots && orderRestored[nextFree])
                    ++nextFree;

                if (nextFree >= maxReferenceSlots)
                    break;

                slotOrder[(size_t) i].store (nextFree, std::memory_order_relaxed);
                orderRestored[nextFree] = true;
                ++nextFree;
            }
        }

        for (int i = 0; i < maxReferenceSlots; ++i)
        {
            const auto path = state.getProperty ("file_" + juce::String (i)).toString();
            const auto pos = (float) state.getProperty ("pos_" + juce::String (i), 0.0f);
const auto loopEnabled = (bool) state.getProperty ("loopEnabled_" + juce::String (i), false);

auto& slot = *slots[(size_t) i];

// Restore the multi-region data if present.
const auto loopCountProp = state.getProperty ("loopCount_" + juce::String (i));
const int loopCount = loopCountProp.isVoid() ? -1 : (int) loopCountProp;

if (loopCount > 0)
{
    // New format: read each region and re-add it.
    for (int r = 0; r < loopCount; ++r)
    {
        const auto prefix = "loop_" + juce::String (i) + "_" + juce::String (r);

        const auto s = (float) state.getProperty (prefix + "_start", 0.0f);
        const auto e = (float) state.getProperty (prefix + "_end",   1.0f);

        slot.addLoopRegion (s, e);
    }

    // addLoopRegion makes each new one active, so the last added is
    // active. Restore the saved active index if it's valid.
    const int savedActive = (int) state.getProperty ("activeLoop_" + juce::String (i), loopCount - 1);

    if (savedActive >= 0 && savedActive < slot.getNumLoopRegions())
        slot.selectLoopRegion (savedActive);
    }
    else if (loopCount == 0)
    {
        // New format, explicitly zero regions (e.g. user deleted them all
        // and saved). Nothing to restore.
    }
    else
    {
        // Legacy format (loopCount is void): the session was saved before
        // multi-region support. Migrate the single loop into one region if
        // a non-default range was stored.
        const auto loopStart = (float) state.getProperty ("loopStart_" + juce::String (i), 0.0f);
        const auto loopEnd   = (float) state.getProperty ("loopEnd_"   + juce::String (i), 1.0f);

        if (loopEnd - loopStart >= 0.001f && ! (loopStart <= 0.0f && loopEnd >= 1.0f))
            slot.addLoopRegion (loopStart, loopEnd);
    }

    slot.setLoopEnabled (loopEnabled);

            if (path.isNotEmpty())
            {
                slot.setPendingNormalizedPosition (pos);
                slot.loadFileAsync (juce::File (path));
            }
        }

        clampSoloSlotToVisible();

        for (int i = 0; i < maxReferenceSlots; ++i)
            slots[(size_t) i]->setFollowMode (followParams[(size_t) i]->load() >= 0.5f);

        syncPlaybackState();

        for (int i = 0; i < maxReferenceSlots; ++i)
            slots[(size_t) i]->sendChangeMessage();

        sessionTimer.readFromTree (state);   // <-- ADDED

                // Restore the analyser detail factor. Older sessions don't have
        // this property, so fall back to the default 2 (mid).
        {
            const int savedDetail =
                (int) state.getProperty ("analyserDetailFactor", 2);

            dawAnalyzer.setDetailFactor (juce::jlimit (1, 8, savedDetail));
            refAnalyzer.setDetailFactor (juce::jlimit (1, 8, savedDetail));
        }

        // Push the restored minutes value into the SessionTimer.
        if (autoPauseMinutesParam != nullptr)
        {
            const int minutes = juce::jlimit (1, 60,
                juce::roundToInt (autoPauseMinutesParam->load()));
            sessionTimer.setAutoPauseThresholdMinutes (minutes);
        }
    }
}

void ReferenceMaxAudioProcessor::parameterChanged (const juce::String& parameterID, float)
{
       if (parameterID == "session_auto_pause_minutes")   // <-- ADDED
    {
        if (autoPauseMinutesParam != nullptr)
        {
            const int minutes = juce::jlimit (1, 60,
                juce::roundToInt (autoPauseMinutesParam->load()));
            sessionTimer.setAutoPauseThresholdMinutes (minutes);
        }
        return;
    }
if (parameterID == "filter_solo"
    || parameterID == "filter_low_xover"
    || parameterID == "filter_high_xover"
    || parameterID == "swap_lr")
    return;

// Mono and Sides are mutually exclusive. Enforce it here too so host
// automation / state restore cannot leave both engaged. The FilterBar
// does the same at click time so the UI updates immediately, but the
// parameter values are the source of truth and must be kept consistent
// regardless of who changed them.
if (parameterID == "mono")
{
    if (monoParam->load() >= 0.5f && sidesParam->load() >= 0.5f)
    {
        if (auto* p = apvts.getParameter ("sides"))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (0.0f);
            p->endChangeGesture();
        }
    }
    return;
}

if (parameterID == "sides")
{
    if (sidesParam->load() >= 0.5f && monoParam->load() >= 0.5f)
    {
        if (auto* p = apvts.getParameter ("mono"))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (0.0f);
            p->endChangeGesture();
        }
    }
    return;
}

    if (parameterID.startsWith ("match_"))
        return;

    if (parameterID.startsWith ("follow_") && ! parameterID.startsWith ("follow_offset_"))
    {
        const int physical = parameterID.fromLastOccurrenceOf ("_", false, false).getIntValue() - 1;
        if (physical >= 0 && physical < maxReferenceSlots)
            slots[(size_t) physical]->setFollowMode (followParams[(size_t) physical]->load() >= 0.5f);
        return;
    }

    if (parameterID.startsWith ("follow_offset_"))
        return;

    if (parameterID == "num_visible_slots")
        clampSoloSlotToVisible();

    syncPlaybackState();
}

void ReferenceMaxAudioProcessor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    syncPlaybackState();
}

ReferenceSlot& ReferenceMaxAudioProcessor::getSlot (int logicalIndex)
{
    return *slots[(size_t) physicalIndexFor (logicalIndex)];
}

const ReferenceSlot& ReferenceMaxAudioProcessor::getSlot (int logicalIndex) const
{
    return *slots[(size_t) physicalIndexFor (logicalIndex)];
}

bool ReferenceMaxAudioProcessor::isListeningToReference() const
{
    return listenMode != nullptr && listenMode->load() >= 0.5f;
}

int ReferenceMaxAudioProcessor::getSoloSlot() const
{
    if (soloSlot == nullptr) return 0;
    return juce::jlimit (0, maxReferenceSlots - 1, juce::roundToInt (soloSlot->load()));
}

int ReferenceMaxAudioProcessor::getNumVisibleSlots() const
{
    if (numVisibleSlots == nullptr) return 0;
    return juce::jlimit (0, maxReferenceSlots,
                         juce::roundToInt (numVisibleSlots->load()));
}

void ReferenceMaxAudioProcessor::syncPlaybackState()
{
    bool dawIsPlaying = true;

    if (auto* ph = getPlayHead())
    {
        auto pos = ph->getPosition();
        if (pos.hasValue())
            dawIsPlaying = pos->getIsPlaying();
    }

    syncPlaybackState (dawIsPlaying);
}

void ReferenceMaxAudioProcessor::syncPlaybackState (bool dawIsPlayingKnown)
{
    const auto visible = getNumVisibleSlots();

    lastDawIsPlaying = dawIsPlayingKnown;

    if (visible <= 0)
    {
        for (auto& slot : slots)
        {
            if (slot != nullptr)
            {
                if (slot->isPlaying() || slot->isPausedByTransport())
                    slot->transportPaused();
            }
        }
        return;
    }

    const auto solo = getSoloSlot();
    const auto soloPhysical = physicalIndexFor (solo);

    for (int i = 0; i < maxReferenceSlots; ++i)
    {
        auto& slot = *slots[(size_t) i];

        const bool shouldPlay =
            dawIsPlayingKnown &&
            i == soloPhysical &&
            slot.isLoaded();

        if (shouldPlay)
        {
            if (slot.isPausedByTransport())
                slot.transportResumed();
            else
                slot.setPlaying (true);
        }
        else
        {
             if (slot.isPlaying() || slot.isPausedByTransport())
                slot.transportPaused();
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ReferenceMaxAudioProcessor();
}