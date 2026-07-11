#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace tk84
{
// Factory bank + user presets (.tk84p XML) + two-slot A/B compare (spec §8).
// Factory presets (spec §8/§9): Bus Glue, Drum Bus, Parallel Crush, Limit,
// Transient Restore (+ a Default). PUBLIC API FROZEN.
class PresetManager
{
public:
    explicit PresetManager(juce::AudioProcessorValueTreeState& state);
    ~PresetManager();

    // Factory bank
    int getNumFactoryPresets() const;
    juce::String getFactoryPresetName(int index) const;
    void applyFactoryPreset(int index);          // sets params via the APVTS
    int getLastAppliedFactoryPreset() const;     // index, or 0 if none/custom

    // A/B compare (0 = A, 1 = B)
    int  getActiveSlot() const;
    void setActiveSlot(int slot);   // saves current params into the old slot,
                                    // recalls the new slot (no-op if same)
    void copyActiveToOther();       // A->B when A active, B->A when B active

    // .tk84p user preset IO (host-agnostic XML)
    bool saveToFile(const juce::File& file) const;
    bool loadFromFile(const juce::File& file);

    // Full plugin state: params + both A/B slots + active slot marker.
    void writeFullState(juce::MemoryBlock& dest) const;
    void readFullState(const void* data, int sizeInBytes);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetManager)
};
} // namespace tk84
