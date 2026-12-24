# PedalRack

PedalRack is a guitar effects rack for Windows. Run it as a standalone app with ASIO support or load it as a VST3 effect in your DAW.

![Screenshot](Docs/Screenshot.png)

You can combine Neural Amp Modeler (NAM) captures, cabinet impulse responses and pedals in any order. The built-in effects include a noise gate, compressor, overdrive, distortion, fuzz, seven-band graphic EQ, chorus, phaser, flanger, analog delay and reverb.

## Getting started

If your guitar is plugged into the left input of your audio interface, leave PedalRack in **Mono (L)**. This is the default and sends your guitar to both outputs.

1. Click **+** and choose **NAM Amp Capture** or **NAM Pedal Capture** to load a `.nam` file. Both use the same processing. The artwork helps you tell them apart in the chain.
2. If the capture doesn't already include a cabinet, add **Cabinet IR** after it and load a `.wav` impulse response.
3. Use **+** at either end of the chain to add pedals. Try overdrive before the amp and reverb after the cabinet.

Select a pedal to adjust its controls or move it along the chain. Click its power button to hear the difference with the pedal bypassed.

Click **Tuner** to tune one string at a time. It listens to the left input before any effects. Set **A4 reference** between 400 and 480 Hz. Double-click the slider to return to 440 Hz. Turn on **Mute output** for silent tuning. Closing the tuner restores the sound.

Switch to **Stereo** to process the left and right inputs separately. Each lane has its own level, pan, mute and bypass controls. **Copy A to B** gives you the same starting point on both sides.

## Drive pedals

- **Blues Overdrive** (BLUES) is inspired by the Boss BD-2. Set Gain around halfway and roll back your guitar volume for a cleaner sound. Tone controls brightness and Level sets the output.
- **Transparent Overdrive** (GOLD) takes inspiration from the Klon Centaur. Start with Gain near zero for a clean boost. Raising Gain blends in more of the clipped signal. Treble adjusts brightness.
- **High-Gain Distortion** (HI-GAIN) follows the Pro Co RAT 2 layout. Turn Filter clockwise to tame the high end after clipping.
- **Metal Distortion** (METAL) uses two gain stages inspired by the Boss MT-2 Metal Zone. Start with Low, High and Middle at 5. Turn Middle down for a scoop or up for a boost, then sweep Mid Freq from 200 Hz to 5 kHz. At Middle 5 the frequency control has no effect.

These are approximate digital models. Match the volume against bypass before comparing sounds, especially with boosted EQ.

## NAM levels

**Input calibration** is off by default. Enable it separately on each NAM block that has input level metadata. The interface reference is shared across all captures. Set the interface reference to the input level in dBu that reaches 0 dBFS at your current gain setting.

Each NAM amp or pedal has its own **EQ** after the model. New captures start with EQ on and Bass, Middle and Treble at 5.0 (flat). Double-click a knob to return it to 5.0 (flat). Switching EQ off preserves the knob settings. Rack presets and host sessions remember them.

Choose an **Output mode** for each capture independently of input calibration.

- **Raw** leaves the model output unchanged. This is the default for new blocks.
- **Calibrated** uses the capture's output level in dBu and your interface reference.
- **Normalized** applies a fixed trim based on the capture's loudness metadata and a -18 dB target. It can raise the output considerably.

Trims are limited to ±24 dB. Modes requiring missing metadata are disabled. If a replacement capture lacks the selected metadata, the output stays raw.

## Cabinet IR

Use the arrows beside the filename to audition WAVs in the same folder. The list wraps at either end. If a WAV fails to load, the previous cabinet keeps playing.

Low Cut and High Cut each offer 6, 12, 18 or 24 dB/octave. The default is 12. **Invert polarity** flips the sign of the cabinet signal. **Full length** keeps the entire recording. Choose 1024, 2048 or 4096 to use only the first part of a longer WAV, counted in source samples before resampling. Rack presets and host sessions remember these settings.

## Presets

Select a pedal and click **Effect presets** to save or load your own settings. Loading a preset changes only that pedal's controls. NAM captures and Cabinet IR use their own file selectors.

**Rack presets** save both chains, input gain, noise gate settings, master output gain, stereo routing, lane controls, each capture's input calibration switch and output mode. NAM and IR files stay on disk, so keep them in their original locations. The interface dBu reference and tuner pitch stay as they are. Older presets leave the input gain, gate and master output unchanged if those settings are absent.

Choose **Save as...** to write a `.prpreset` file. Presets in the suggested folder appear in the menu. Use **Load file...** for presets saved elsewhere. **Restore previous rack** switches back to the rack you had before the last load while the editor is open.

## Building on Windows

The project uses C++20, JUCE and NeuralAmpModelerCore. Install Visual Studio 2026 with the Desktop development with C++ workload and a version of CMake that supports Visual Studio 2026. The project has been tested with CMake 4.3.1.

From the repository root, run these commands in PowerShell.

```powershell
git submodule update --init --recursive
cmake --preset vs2026
cmake --build --preset release
ctest --test-dir Build -C Release --output-on-failure
```

The build puts both targets under `Build/PedalRack_artefacts/Release/`.

- `Standalone/PedalRack.exe`
- `VST3/PedalRack.vst3`

The build leaves the VST3 in that folder. To use it in your DAW, copy the entire `PedalRack.vst3` folder to a location your DAW scans.

For a debug build, use `cmake --build --preset debug`.
