"""The scenario setting `audio: {rate, block, latency}`: starts the silent test device at that setup.

It becomes the `audioDeviceState` setting, a juce::AudioDeviceManager DEVICESETUP of the Silent device type that a
silent launch restores (Source/MainComponent/MainComponentSetup.cpp). Every key is optional.

`inputs: [{name, transport}]` (transport: bluetooth, builtin or wired) gives the device fake microphones that record
silence; the first is the system default (Source/AudioEngine/SilentAudioDeviceInputs.h).

`outputs: N` (1 to 32, default 2) gives the device N outputs, numbered "Output 1".."Output N" past two, so a track's
Output menu lists 3/4 and up (docs/mixer/output-pairs.md).
"""

from scenario_checks import ScenarioError

DEFAULTS = {"rate": 44100, "block": 512, "latency": 0}
TRANSPORTS = ("bluetooth", "builtin", "wired")
SETUP = ('<DEVICESETUP deviceType="Silent" audioOutputDeviceName="Silent test output" audioDeviceRate="%d" '
         'audioDeviceBufferSize="%d" silentOutputLatency="%d"/>')


def apply_audio_setting(settings, name="scenario"):
    """Returns a copy of `settings` where an `audio` mapping is replaced by the `audioDeviceState` XML string."""
    if "audio" not in settings:
        return dict(settings)
    audio = settings["audio"]
    if not isinstance(audio, dict):
        raise ScenarioError("%s: `settings.audio` must be a mapping of rate, block and latency" % name)
    unknown = sorted(set(audio) - set(DEFAULTS) - {"inputs", "outputs"})
    if unknown:
        raise ScenarioError("%s: `settings.audio` takes rate, block, latency, inputs and outputs, not %s" % (
            name, ", ".join(map(str, unknown))))
    inputs = _inputs_attribute(audio.get("inputs", []), name)
    outputs = _outputs_attribute(audio.get("outputs"), name)
    values = dict(DEFAULTS, **{k: v for k, v in audio.items() if k not in ("inputs", "outputs")})
    for key, value in values.items():
        if isinstance(value, bool) or not isinstance(value, int) or value < (0 if key == "latency" else 1):
            raise ScenarioError("%s: `settings.audio.%s` must be a %s integer, got %r" % (
                name, key, "0 or more" if key == "latency" else "positive", value))
    result = {k: v for k, v in settings.items() if k != "audio"}
    setup = SETUP % (values["rate"], values["block"], values["latency"])
    result["audioDeviceState"] = setup[:-2] + inputs + outputs + "/>"
    return result


def _outputs_attribute(outputs, name):
    """The ` silentOutputs="N"` attribute, or "" when the setting leaves the device at its two outputs."""
    if outputs is None:
        return ""
    if isinstance(outputs, bool) or not isinstance(outputs, int) or not 1 <= outputs <= 32:
        raise ScenarioError("%s: `settings.audio.outputs` must be an integer from 1 to 32, got %r" % (name, outputs))
    return ' silentOutputs="%d"' % outputs


def _inputs_attribute(inputs, name):
    """The ` silentInputs="..."` attribute for a list of {name, transport}, or "" for none."""
    if not isinstance(inputs, list):
        raise ScenarioError("%s: `settings.audio.inputs` must be a list of {name, transport}" % name)
    items = []
    for item in inputs:
        device = item.get("name") if isinstance(item, dict) else None
        transport = item.get("transport", "wired") if isinstance(item, dict) else None
        if not isinstance(device, str) or not device or set(device) & set('|;<>&"') or transport not in TRANSPORTS:
            raise ScenarioError("%s: `settings.audio.inputs` needs a plain name and a transport of %s, got %r" % (
                name, ", ".join(TRANSPORTS), item))
        items.append("%s|%s" % (device, transport))
    return ' silentInputs="%s"' % ";".join(items) if items else ""
