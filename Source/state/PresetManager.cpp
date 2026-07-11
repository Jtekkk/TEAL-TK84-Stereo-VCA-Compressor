// TEAL TK84 — preset management (agent S1).
// Factory bank (spec §8/§9 recipes), two-slot A/B compare, host-agnostic
// .tk84p user presets (plain XML), and full plugin state serialisation.
//
// Thread-safety: applyFactoryPreset / setActiveSlot / file IO run on the
// message thread; writeFullState / readFullState run on whatever thread the
// host uses for get/setStateInformation. APVTS copyState()/replaceState()
// are designed for exactly that use, so no additional locking is added here.
#include "PresetManager.h"
#include "../Parameters.h"

#include <array>

namespace tk84
{
namespace
{
namespace P = params;

//==============================================================================
// Choice-index derivation
//
// Presets are stored as CHOICE INDICES into the value tables in Parameters.h
// (all stepped params are AudioParameterChoice: raw value == choice index).
// Indices are derived from the physical values below — never hardcoded blind.

// threshold:  thresholdDb(i) = -40 + 2*i          =>  i = (dB - (-40)) / 2
constexpr int thresholdIndex (int dB)          { return (dB - (-40)) / 2; }
// trans lvl:  transLevelDb(i) = -12 + i           =>  i = dB - (-12)
constexpr int transLevelIndex (int dB)         { return dB - (-12); }
// intensity:  transIntensityFrac(i) = 0.05*i      =>  i = percent / 5
constexpr int transIntensityIndex (int percent){ return percent / 5; }
// output:     outputDb(i) = -20 + i               =>  i = dB - (-20)
constexpr int outputIndex (int dB)             { return dB - (-20); }

// params::ratioValues { 1.5, 2, 3, 4, 6, 8, 10, inf } : 1
enum RatioIndex   { ratio1_5 = 0, ratio2 = 1, ratio3 = 2, ratio4 = 3,
                    ratio6 = 4, ratio8 = 5, ratio10 = 6, ratioLimit = 7 };

// params::attackMsValues { 0.05, 0.1, 0.3, 1, 3, 10, 30, 100 } ms
enum AttackIndex  { atk0_05ms = 0, atk0_1ms = 1, atk0_3ms = 2, atk1ms = 3,
                    atk3ms = 4, atk10ms = 5, atk30ms = 6, atk100ms = 7 };

// params::releaseMsValues { 50, 100, 200, 400, 800, 1600, 2400 } ms + Auto
enum ReleaseIndex { rel50ms = 0, rel100ms = 1, rel200ms = 2, rel400ms = 3,
                    rel800ms = 4, rel1600ms = 5, rel2400ms = 6,
                    relAuto = P::kAutoReleaseIndex };

// params::scHpfHzValues { Off, 60, 90, 120, 185 } Hz
enum ScHpfIndex   { hpfOff = 0, hpf60Hz = 1, hpf90Hz = 2, hpf120Hz = 3, hpf185Hz = 4 };

//==============================================================================
// One complete front-panel + shift-layer snapshot, as choice indices / bools.
// Defaults mirror the parameter layout defaults (spec §3 / §10).
struct PresetValues
{
    int  threshold      = thresholdIndex (-10);      // -10 dBFS -> (−10+40)/2 = 15
    int  ratio          = ratio4;                    // 4:1
    int  attack         = atk10ms;                   // 10 ms
    int  release        = relAuto;                   // Auto
    int  transLevel     = transLevelIndex (0);       // 0 dB -> 12
    int  transIntensity = transIntensityIndex (50);  // 50 % -> 10
    int  output         = outputIndex (0);           // 0 dB -> 20
    bool bypass         = false;
    int  scHpf          = hpfOff;                    // Off
    int  stereoLink     = 0;                         // 100 % (linkValues[0])
    int  inputTrim      = 12;                        // inputTrimDb(i) = -6 + 0.5*i => 0 dB -> 12
    int  vuRef          = 1;                         // vuRefValues[1] = -18 dBFS
    int  grRange        = 0;                         // x1 (0.5–20 dB)
    int  vcaMode        = 0;                         // VCA (modelled)
    int  oversampling   = 0;                         // Off
    bool grPeakHold     = true;
};

struct FactoryPreset
{
    const char*  name;
    PresetValues values;
};

// Factory bank, spec §8: Default + bus glue, drum bus, parallel crush,
// limit, transient-restore. Settings derived from the §9 recipes; every
// parameter a recipe leaves unspecified stays at its §3 default.
const std::array<FactoryPreset, 6>& factoryBank()
{
    static const std::array<FactoryPreset, 6> bank = []
    {
        std::array<FactoryPreset, 6> b {};

        // 0 — Default: all parameters at their layout defaults.
        b[0] = { "Default", PresetValues {} };

        // 1 — Bus Glue (spec §9.2): ratio 2:1, attack 30 ms, release Auto,
        // threshold set for a gentle 1–3 dB on the GR ladder at the −18 dBFS
        // working point (§9.1) => −16 dBFS -> (−16+40)/2 = 12,
        // transient level +2 dB -> 2+12 = 14, intensity 40 % -> 40/5 = 8.
        {
            PresetValues v;
            v.ratio          = ratio2;
            v.attack         = atk30ms;
            v.release        = relAuto;
            v.threshold      = thresholdIndex (-16);
            v.transLevel     = transLevelIndex (+2);
            v.transIntensity = transIntensityIndex (40);
            b[1] = { "Bus Glue", v };
        }

        // 2 — Drum Bus Punch (spec §9.3): ratio 4:1, attack 10 ms,
        // release 200 ms, threshold for 4–6 dB GR at the working point
        // => −20 dBFS -> (−20+40)/2 = 10, transient level +6 dB -> 18,
        // intensity 65 % -> 13.
        {
            PresetValues v;
            v.ratio          = ratio4;
            v.attack         = atk10ms;
            v.release        = rel200ms;
            v.threshold      = thresholdIndex (-20);
            v.transLevel     = transLevelIndex (+6);
            v.transIntensity = transIntensityIndex (65);
            b[2] = { "Drum Bus Punch", v };
        }

        // 3 — Parallel Crush: aggressive 10:1, fast attack (0.1 ms — engages
        // automatic 4x sidechain oversampling, §3.3), deep threshold
        // −30 dBFS -> (−30+40)/2 = 5 (well below the −18 working point for
        // heavy sustained GR), make-up gain up +10 dB -> 10+20 = 30 to bring
        // the crushed signal back up for parallel blending.
        {
            PresetValues v;
            v.ratio     = ratio10;
            v.attack    = atk0_1ms;
            v.threshold = thresholdIndex (-30);
            v.output    = outputIndex (+10);
            b[3] = { "Parallel Crush", v };
        }

        // 4 — Limit (spec §9.4): inf:1 (knee auto-narrows to 1 dB, §5.3),
        // attack 0.05 ms (4x SC oversampling engages automatically),
        // release 100 ms. Threshold −6 dBFS -> (−6+40)/2 = 17: catches only
        // peaks well above the −18 dBFS working point; GR meter x0.5 range
        // off (grRange stays at x1) and watch the peak LEDs.
        {
            PresetValues v;
            v.ratio     = ratioLimit;
            v.attack    = atk0_05ms;
            v.release   = rel100ms;
            v.threshold = thresholdIndex (-6);
            b[4] = { "Limit", v };
        }

        // 5 — Transient Restore: the transient stage does the work while the
        // compressor idles — threshold 0 dBFS -> (0+40)/2 = 20 (essentially
        // no GR at the −18 working point), gentlest ratio 1.5:1, slowest
        // attack 100 ms (lets fronts through even if driven into GR),
        // release Auto; transient level +6 dB -> 18 restores attack energy,
        // intensity 60 % -> 12 for a broad onset window (§3.6).
        {
            PresetValues v;
            v.ratio          = ratio1_5;
            v.attack         = atk100ms;
            v.release        = relAuto;
            v.threshold      = thresholdIndex (0);
            v.transLevel     = transLevelIndex (+6);
            v.transIntensity = transIntensityIndex (60);
            b[5] = { "Transient Restore", v };
        }

        return b;
    }();

    return bank;
}

//==============================================================================
// Serialisation tags (.tk84p files and full plugin state).
constexpr const char* kPresetRootTag       = "TK84Preset";
constexpr const char* kStateRootTag        = "TK84State";
constexpr const char* kSlotTags[2]         = { "SlotA", "SlotB" };
constexpr const char* kVersionAttr         = "version";
constexpr const char* kNameAttr            = "name";
constexpr const char* kActiveSlotAttr      = "activeSlot";
constexpr const char* kLastFactoryAttr     = "lastFactoryPreset";
constexpr int         kStateVersion        = 1;
} // namespace

//==============================================================================
struct PresetManager::Impl
{
    juce::AudioProcessorValueTreeState& apvts;
    int lastPreset = 0;                 // last applied factory preset (0 if none)
    int activeSlot = 0;                 // 0 = A, 1 = B
    std::array<juce::ValueTree, 2> slots; // A/B captures; invalid until captured

    // Guards lastPreset/activeSlot/slots against the message thread (editor
    // timer, A/B clicks) racing the host's get/setStateInformation thread.
    // Never taken on the audio thread. Acquired before the APVTS lock only.
    juce::CriticalSection slotLock;

    explicit Impl (juce::AudioProcessorValueTreeState& s) : apvts (s) {}

    juce::Identifier paramsType() const { return apvts.state.getType(); } // "TK84"

    // Programmatic recall: setValueNotifyingHost with the choice index
    // converted to normalised (gestures are not required for preset recall).
    void setParam (const char* paramID, float plainValue)
    {
        if (auto* p = apvts.getParameter (paramID))
            p->setValueNotifyingHost (p->convertTo0to1 (plainValue));
    }

    void apply (const PresetValues& v)
    {
        setParam (P::threshold,      (float) v.threshold);
        setParam (P::ratio,          (float) v.ratio);
        setParam (P::attack,         (float) v.attack);
        setParam (P::release,        (float) v.release);
        setParam (P::transLevel,     (float) v.transLevel);
        setParam (P::transIntensity, (float) v.transIntensity);
        setParam (P::output,         (float) v.output);
        setParam (P::bypass,         v.bypass ? 1.0f : 0.0f);
        setParam (P::scHpf,          (float) v.scHpf);
        setParam (P::stereoLink,     (float) v.stereoLink);
        setParam (P::inputTrim,      (float) v.inputTrim);
        setParam (P::vuRef,          (float) v.vuRef);
        setParam (P::grRange,        (float) v.grRange);
        setParam (P::vcaMode,        (float) v.vcaMode);
        setParam (P::oversampling,   (float) v.oversampling);
        setParam (P::grPeakHold,     v.grPeakHold ? 1.0f : 0.0f);
    }
};

//==============================================================================
PresetManager::PresetManager (juce::AudioProcessorValueTreeState& s)
    : impl (std::make_unique<Impl> (s)) {}

PresetManager::~PresetManager() = default;

//==============================================================================
// Factory bank
int PresetManager::getNumFactoryPresets() const
{
    return (int) factoryBank().size();
}

juce::String PresetManager::getFactoryPresetName (int index) const
{
    const auto& bank = factoryBank();
    return bank[(size_t) juce::jlimit (0, (int) bank.size() - 1, index)].name;
}

void PresetManager::applyFactoryPreset (int index)
{
    const auto& bank = factoryBank();
    const int i = juce::jlimit (0, (int) bank.size() - 1, index); // clamp out-of-range
    impl->apply (bank[(size_t) i].values);
    const juce::ScopedLock sl (impl->slotLock);
    impl->lastPreset = i;
}

int PresetManager::getLastAppliedFactoryPreset() const
{
    const juce::ScopedLock sl (impl->slotLock);
    return impl->lastPreset;
}

//==============================================================================
// A/B compare
int PresetManager::getActiveSlot() const
{
    const juce::ScopedLock sl (impl->slotLock);
    return impl->activeSlot;
}

void PresetManager::setActiveSlot (int slot)
{
    const juce::ScopedLock sl (impl->slotLock);

    const int newSlot = juce::jlimit (0, 1, slot);
    if (newSlot == impl->activeSlot)
        return; // no-op

    // Capture the current settings into the slot we are leaving
    // (copyState() returns a fresh deep copy).
    impl->slots[(size_t) impl->activeSlot] = impl->apvts.copyState();
    impl->activeSlot = newSlot;

    // Recall the new slot if it has ever been captured; otherwise the current
    // settings simply become the new slot's starting point. Apply a deep copy
    // so subsequent edits never mutate the stored capture.
    if (impl->slots[(size_t) newSlot].isValid())
        impl->apvts.replaceState (impl->slots[(size_t) newSlot].createCopy());
}

void PresetManager::copyActiveToOther()
{
    const juce::ScopedLock sl (impl->slotLock);
    impl->slots[(size_t) (1 - impl->activeSlot)] = impl->apvts.copyState();
}

//==============================================================================
// .tk84p user presets — host-agnostic plain XML:
//   <TK84Preset version="1" name="...."> <TK84 .../> </TK84Preset>
bool PresetManager::saveToFile (const juce::File& file) const
{
    auto paramsXml = impl->apvts.copyState().createXml();
    if (paramsXml == nullptr)
        return false;

    juce::XmlElement root (kPresetRootTag);
    root.setAttribute (kVersionAttr, kStateVersion);
    root.setAttribute (kNameAttr, file.getFileNameWithoutExtension());
    root.addChildElement (paramsXml.release());

    file.getParentDirectory().createDirectory();
    return root.writeTo (file, {}); // pretty-printed XML
}

bool PresetManager::loadFromFile (const juce::File& file)
{
    if (! file.existsAsFile())
        return false;

    const auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! xml->hasTagName (kPresetRootTag))
        return false;

    const auto type = impl->paramsType();
    if (auto* paramsXml = xml->getChildByName (type.toString()))
    {
        auto tree = juce::ValueTree::fromXml (*paramsXml);
        if (tree.hasType (type)) // replaceState requires a matching root type
        {
            impl->apvts.replaceState (tree);
            impl->lastPreset = 0; // custom settings -> report program 0
            return true;
        }
    }

    return false;
}

//==============================================================================
// Full plugin state:
//   <TK84State version="1" activeSlot="0|1" lastFactoryPreset="n">
//     <TK84 .../>                    current params (always present)
//     <SlotA> <TK84 .../> </SlotA>   only if slot A has been captured
//     <SlotB> <TK84 .../> </SlotB>   only if slot B has been captured
//   </TK84State>
void PresetManager::writeFullState (juce::MemoryBlock& dest) const
{
    const juce::ScopedLock sl (impl->slotLock);

    juce::ValueTree root (kStateRootTag);
    root.setProperty (kVersionAttr, kStateVersion, nullptr);
    root.setProperty (kActiveSlotAttr, impl->activeSlot, nullptr);
    root.setProperty (kLastFactoryAttr, impl->lastPreset, nullptr);

    // copyState() hands back a fresh tree, safe to adopt directly.
    root.addChild (impl->apvts.copyState(), -1, nullptr);

    for (int s = 0; s < 2; ++s)
    {
        if (impl->slots[(size_t) s].isValid())
        {
            juce::ValueTree wrap (kSlotTags[s]);
            wrap.addChild (impl->slots[(size_t) s].createCopy(), -1, nullptr);
            root.addChild (wrap, -1, nullptr);
        }
    }

    if (auto xml = root.createXml())
        juce::AudioProcessor::copyXmlToBinary (*xml, dest);
}

void PresetManager::readFullState (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;

    const auto xml = juce::AudioProcessor::getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
        return; // corrupted / foreign blob — ignore gracefully

    const auto type = impl->paramsType();

    // Legacy blob: a bare APVTS "TK84" tree at the root — treat the whole
    // thing as the current params.
    if (xml->hasTagName (type.toString()))
    {
        auto tree = juce::ValueTree::fromXml (*xml);
        if (tree.hasType (type))
            impl->apvts.replaceState (tree);
        return;
    }

    if (! xml->hasTagName (kStateRootTag))
        return; // unknown root — ignore

    const juce::ScopedLock sl (impl->slotLock);

    impl->activeSlot = juce::jlimit (0, 1, xml->getIntAttribute (kActiveSlotAttr, 0));
    impl->lastPreset = juce::jlimit (0, (int) factoryBank().size() - 1,
                                     xml->getIntAttribute (kLastFactoryAttr, 0));

    for (int s = 0; s < 2; ++s)
    {
        impl->slots[(size_t) s] = juce::ValueTree(); // missing child -> slot empty
        if (auto* wrap = xml->getChildByName (kSlotTags[s]))
        {
            if (auto* inner = wrap->getChildByName (type.toString()))
            {
                auto tree = juce::ValueTree::fromXml (*inner);
                if (tree.hasType (type))
                    impl->slots[(size_t) s] = tree;
            }
        }
    }

    // Current params child (tolerate its absence).
    if (auto* paramsXml = xml->getChildByName (type.toString()))
    {
        auto tree = juce::ValueTree::fromXml (*paramsXml);
        if (tree.hasType (type))
            impl->apvts.replaceState (tree);
    }
}
} // namespace tk84
