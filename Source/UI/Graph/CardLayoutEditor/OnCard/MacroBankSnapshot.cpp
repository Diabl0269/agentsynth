#include "MacroBankSnapshot.h"
#include "Modules/MacroControlModule.h"
#include "Modules/ModCurve.h"
#include "Modules/ModuleBase.h"

namespace synth::ui {

struct MacroBankSnapshot::Knob {
    juce::String name;
    bool bipolar = false;
    synth::ModCurve curve;
};

MacroBankSnapshot::MacroBankSnapshot() = default;
MacroBankSnapshot::MacroBankSnapshot(const MacroBankSnapshot&) = default;
MacroBankSnapshot::MacroBankSnapshot(MacroBankSnapshot&&) noexcept = default;
MacroBankSnapshot& MacroBankSnapshot::operator=(const MacroBankSnapshot&) = default;
MacroBankSnapshot& MacroBankSnapshot::operator=(MacroBankSnapshot&&) noexcept = default;
MacroBankSnapshot::~MacroBankSnapshot() = default;

MacroBankSnapshot MacroBankSnapshot::capture(const MacroControlModule& bank) {
    MacroBankSnapshot snapshot;
    snapshot.count = bank.getMacroCount();
    for (int i = 0; i < MacroControlModule::kMaxMacros; ++i)
        snapshot.knobs.push_back({bank.getMacroName(i), bank.isBipolar(i), bank.getMacroCurve(i)});
    return snapshot;
}

void MacroBankSnapshot::restore(MacroControlModule& bank) const {
    for (int i = 0; i < (int)knobs.size(); ++i) {
        const auto& [name, bipolar, curve] = knobs[(size_t)i];
        if (bank.getMacroName(i) != name)
            bank.setMacroName(i, name);
        if (bank.isBipolar(i) != bipolar)
            if (auto* param = bank.getBipolarParameter(i))
                param->setValueNotifyingHost(bipolar ? 1.0f : 0.0f);
        if (!(bank.getMacroCurve(i) == curve))
            bank.setMacroCurve(i, curve);
    }
    if (bank.getMacroCount() != count)
        if (auto* param = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&bank, "macroCount")))
            param->setValueNotifyingHost(param->convertTo0to1((float)count));
}

} // namespace synth::ui
