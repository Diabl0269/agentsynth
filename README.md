# Agent Synth

[![Build and Release](https://github.com/Diabl0269/agentsynth/actions/workflows/build-artifacts.yml/badge.svg?branch=main)](https://github.com/Diabl0269/agentsynth/actions/workflows/build-artifacts.yml)
[![Latest release](https://img.shields.io/github/v/release/Diabl0269/agentsynth)](https://github.com/Diabl0269/agentsynth/releases/latest)
[![License: MIT](https://img.shields.io/github/license/Diabl0269/agentsynth)](LICENSE)

A free, open-source modular synth. Patch oscillators, filters, envelopes and effects
together in a node graph, play it from a keyboard or sequencer, and use it standalone
or as a VST3/AU plugin in your DAW.

![A four-module chain (Oscillator, Filter, Delay, Audio Output) in Agent Synth's node graph: turning the Filter's cutoff knob sweeps the live frequency response curve beneath it](assets/readme/hero.webp)

*Turning a filter cutoff with Show Response on. A [full patching walkthrough](https://youtu.be/Ot4gqm3FoaE) is on YouTube.*

Built by one person, MIT-licensed, early but shipping. macOS 26 or later (Apple silicon),
Windows 10 or later, and Linux (experimental). There's an optional AI assistant that builds a patch from a text description
and refines it through chat; the synth doesn't depend on it.

**Get it:** [latest release](https://github.com/Diabl0269/agentsynth/releases/latest) — app + plugin zips, installer, `SHA256SUMS.txt`. Or [build from source](#building). Site: https://agentsynth.app.

## What's in the box

Agent Synth provides a visual patching environment where audio modules can be freely connected to create complex sounds. Each module processes audio and/or control signals, enabling everything from simple subtractive synthesis to elaborate modulation chains.

### Sound sources
- **Oscillator**: Anti-aliased waveform generator (Sine, Saw, Square, Triangle).
- **Wavetable Oscillator**: Morphing wavetables with warp modes, FM and unison.
- **Sampler**: Plays your own samples and sound packs (SFZ).
- **Drum Kit**: Pads with built-in drum voices and recorded samples.
- **Pluck** and **Mallet**: Plucked-string and struck-bar instruments.
- **Noise**: A noise source for textures and percussion.

### Shaping and control
- **Filter**: Resonant filter with several types, including a ladder, a notch and a custom type whose response you draw.
- **VCA**: Voltage Controlled Amplifier with parameter smoothing.
- **ADSR**: Envelope generator for amplitude/filter modulation.
- **LFO**: Modulation oscillator with glide, S&H modes and custom shapes.
- **Sequencer**: Step sequencer for melodic patterns.
- **MIDI Keyboard**: Interactive on-screen keyboard for real-time performance.
- **Utilities**: Math, comparator, envelope follower, sample & hold and more, for building your own modulation.

### FX Modules
- **Time and space**: Delay, Reverb, Chorus, Flanger, Phaser.
- **Tone and colour**: Distortion (2x oversampled), Bitcrusher, Ring Modulator, Pitch Shifter, Parametric EQ.
- **Dynamics**: Compressor, Multiband Compressor, Gate, Limiter.

### Polyphony
- **Poly MIDI**: 8-voice voice management with LRU allocation.
- **Poly Sequencer**: Multi-voice pattern sequencing.

### Modulation System
Agent Synth uses a hidden **Attenuverter** node architecture for modulation routing:
- **Smart Cables**: CV connections display an interactive depth knob at the cable midpoint. Drag to adjust depth (bipolar ±100%), double-click to delete.
- **Mod Matrix Panel**: A panel listing all active CV connections with labelled sliders. Fully synced with the smart cable knobs in real time.
- **Panel Toggles**: Top-bar **Hide AI** and **Hide Matrix** buttons collapse panels to give the graph more space.

## Screenshots

![The Timeline with four tracks (drums, bass, arp, chords), each holding three clips of notes](assets/readme/timeline.png)

*Timeline: clips on tracks, with the playhead moving over a 12-bar song.*

![The Mixer with a channel strip per track, inserts, pan, faders and live level meters, plus the master](assets/readme/mixer.png)

*Mixer: a strip per track with inserts, pan, fader and meters, and a master channel.*

![The Piano Roll editing an arpeggio clip, with the notes on a pitch grid and a velocity lane below](assets/readme/piano-roll.png)

*Piano Roll: double-click a clip to edit its notes and velocities.*

![The MIDI Remote panel showing a controller's knobs, faders and pads, with the first eight controls labelled by the parameter each one drives](assets/readme/midi-remote.png)

*MIDI Remote: map a hardware controller's knobs and faders to any parameter; each control shows its target.*

## AI assistant (optional)
> **Note**: The assistant is still early and may not always get it right. You stay in control: every change it proposes is shown first and applied only when you accept it, as one undo step. There are plans to move the AI harness into a separate, closed-source project in the future. The core Agent Synth engine and modular synth will remain open-source forever, and none of it needs the assistant.

- **Describe a sound**: Say what you want in plain words and the assistant proposes the patch (modules, parameters and connections).
- **Refine it in chat**: Ask for changes to the patch you already have ("darker", "slower attack", "add a delay") and it edits that patch instead of starting over.
- **One-click apply**: Accept a proposal and it lands in the graph editor.
- **Hosted or local**: Use the hosted option (a monthly allowance of requests; see [pricing](https://agentsynth.app/pricing)), or point it at a local [Ollama](https://ollama.com) model and keep your prompts and patches on your machine.

## Help build it

Agent Synth is free and open source, built by one person. The most helpful contribution right
now is towards development time, one-off or monthly, at https://agentsynth.app/contribute: it lets
me put more hours into this instead of other work, and hopefully one day most of them. Sharing
it with someone who'd use it, opening an issue with feedback, starring the repo, following the
[YouTube channel](https://www.youtube.com/@DiabolusLark), and code contributions (see
[CONTRIBUTING.md](CONTRIBUTING.md)) genuinely help too. No pressure, it stays free either way. To share patches, ask questions and give feedback, join the
Discord at https://agentsynth.app/discord.

## Building

Agent Synth uses CMake for its build system.

### Prerequisites
-   A C++20 compatible compiler (e.g., Clang, GCC, MSVC)
-   CMake (version 3.15 or newer)
-   JUCE (handled by CMake's FetchContent, no manual download needed)

### Steps

1.  **Clone the repository:**
    ```bash
    git clone https://github.com/Diabl0269/agentsynth.git
    cd agentsynth
    ```

2.  **Configure CMake:**
    Create a build directory and configure CMake. You can choose `Debug` or `Release` build types.

    *   **Debug Build (for development):**
        ```bash
        cmake -Bbuild -S. -DCMAKE_BUILD_TYPE=Debug
        ```
    *   **Release Build (for deployment):**
        ```bash
        cmake -Bbuild -S. -DCMAKE_BUILD_TYPE=Release
        ```

3.  **Build the application:**
    ```bash
    cmake --build build --target AgentSynth
    ```
    This will compile the application. On macOS, the executable will be found at `build/AgentSynth_artefacts/<BuildType>/Agent Synth.app`. On other platforms, the path might vary (e.g., `build/<BuildType>/Agent Synth`).

4.  **Run the application:**
    *   **macOS:**
        ```bash
        open "build/AgentSynth_artefacts/Release/Agent Synth.app"
        # or
        open "build/AgentSynth_artefacts/Debug/Agent Synth.app"
        ```
    *   **Linux/Windows (example for Release):**
        ```bash
        "./build/Release/Agent Synth"
        ```

> **Plugin builds**: The same build also produces VST3 (Linux/macOS/Windows) and AU (macOS) audio-plugin bundles wrapping the same engine and UI as the standalone app. Prebuilt plugin bundles ship alongside the app in every [release](https://github.com/Diabl0269/agentsynth/releases).

<details>
<summary>Development & Testing</summary>

### Project Structure
- `Source/`: Main source code
    - `Modules/`: Audio processing modules (Core, FX, Poly)
    - `UI/`: Graph editor and visual components
- `Tests/`: GoogleTest suite
- `docs/`: **Technical Documentation (Architecture, Module Specs)**
- `GEMINI.md`: **Developer Guide & Contribution Standards**

### Testing

Agent Synth uses GoogleTest for unit testing.

#### Running Unit Tests

By default, builds skip tests to save time. To build the test suite, configure with `-DENABLE_TESTS=ON`:

1.  **Configure CMake with tests enabled:**
    ```bash
    cmake -Bbuild -S. -DCMAKE_BUILD_TYPE=Release -DENABLE_TESTS=ON
    ```

2.  **Build the test suite:**
    ```bash
    cmake --build build --target Tests
    ```

3.  **Execute the tests:**
    ```bash
    ./build/Tests/Tests
    ```

#### Code Coverage

To generate a code coverage report (requires `llvm-cov` and `llvm-profdata`):

```bash
bash scripts/coverage.sh
```
This script will build the project with coverage flags, run the tests, and generate a detailed coverage report.

</details>

<details>
<summary>Roadmap</summary>

### UI/UX & Workflow
- [x] **FX Suite**: Delay, Distortion, Reverb.
- [x] **Anti-Aliasing**: High-quality oscillators.
- [x] **Patch Saving/Loading**: Full state persistence for complex graphs.
- [x] **Smart Cables & Mod Matrix**: Inline modulation depth control + matrix overview panel.
- [x] **Panel Toggles**: Hide/show AI and Mod Matrix panels from the top bar.
- [ ] **Drag-and-Drop Patching**: Improved visual connection workflow.

### Advanced Features
- [x] **Wavetable Synthesis**: Custom wavetables, morphing and warp modes.
- **Polyphonic Modulation**: Route LFOs/envelopes per voice.

### Vision: AI-Powered Sound Design
*Note: This roadmap for AI features will be fulfilled by a separate closed-source project in the future. Agent Synth itself remains the open-source foundation.*

- [x] **Local AI Integration**: Support for Ollama and local models.
- [x] **Hosted AI**: Optional hosted option with a monthly request allowance.
- [x] **Natural Language Patching**: Text-to-patch generation.
- [x] **Conversational Refinement**: Iterate on patches via chat.
- [ ] **Parameter Learning**: Train models on user sound preferences.

</details>

## License
MIT
