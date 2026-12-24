# Pedal DSP measurements

Run these commands from the project root in PowerShell.

```powershell
cmake --build --preset release --target PedalRackTests
.\Build\Release\PedalRackTests.exe --quality > Build/quality.txt
```

The test processes isolated blocks at 48 kHz, stereo, 128 frames per callback. CTest runs it as DSPQuality. It checks for non-finite output, drive compensation, compressor overshoot, stacked EQ gain, interpolation loss, reverb decay and stereo balance. All levels are digital. Hardware matching, guitar pickup impedance, perceived loudness and listening tests remain open.

## Release measurements after tuning

| Probe | Baseline | Updated |
| --- | ---: | ---: |
| Distortion RMS gain at drive 50, -12 dBFS peak, 440 Hz | -8.29 dB | -2.29 dB |
| Compressor onset at -6 dBFS peak, 440 Hz | +1.43 dBFS | -0.62 dBFS |
| 800 Hz gain with all seven EQ bands at +15 | +23.54 dB | +17.46 dB |
| Flanger half-sample loss at 8 kHz | 1.25 dB | 0.23 dB |
| Flanger half-sample loss at 16 kHz | 6.02 dB | 3.25 dB |
| Room RT60 | 0.63 s | 0.74 s |
| Hall RT60 | 1.78 s | 2.10 s |
| Plate RT60 | 1.26 s | 1.48 s |

Existing presets retain their stored controls. Distortion plays 6 dB louder at the same non-muted output setting. Reduce its output by 6 dB to match the previous level where the control range allows. The compressor rounds peaks from makeup gain before output trim and retains 5 ms attack and 1 s release. Input overload, positive trim and stacked EQ boosts can still exceed full scale. Adjacent boosts above +6 dB narrow the overlapping EQ bells. Isolated bands retain their original response.

Room and Plate use longer delay lines. Their strongest local FFT peaks in the window described below fell to 13.83 and 12.38 dB respectively. All three measured modes stayed within 0.05 dB of stereo energy balance. The decay correction was calibrated at default settings. Tone, time and sample rate affect the result.

## Original baseline at 13b45cd

## Drive pedals

At drive 50/100 and default output settings, the table gives RMS gain in dB for a -60 dBFS peak sine. For each probe the first 250 ms settle the circuit and the next 250 ms are measured.

| Pedal | 100 Hz | 440 Hz | 1 kHz | 4 kHz | 8 kHz |
| --- | ---: | ---: | ---: | ---: | ---: |
| Overdrive | -4.03 | 0.25 | 2.35 | -0.40 | -4.89 |
| Distortion | 2.40 | 2.91 | 2.91 | 2.56 | 1.52 |
| Fuzz | 12.62 | 14.57 | 14.35 | 10.18 | 3.85 |

At 440 Hz with the same controls, removing DC and the fitted fundamental gives the following residual RMS as a percentage of fundamental RMS. This includes harmonics and any other residual energy.

| Input peak dBFS | Overdrive | Distortion | Fuzz |
| --- | ---: | ---: | ---: |
| -48 | 0.002% | 0.032% | 1.99% |
| -36 | 0.028% | 0.61% | 7.53% |
| -24 | 0.44% | 11.64% | 22.41% |
| -12 | 5.63% | 27.71% | 39.25% |
| -6 | 14.03% | 36.08% | 41.93% |

Overdrive emphasizes the midrange and clips progressively. With -12 dBFS input the RMS gains were -1.37 dB for overdrive, -8.29 dB for distortion and -1.37 dB for fuzz. The distortion output peak changed by only 0.09 dB as the input rose from -12 to -6 dBFS. Check output compensation on loud pickups before changing the diode model. These are whole-pedal measurements.

Fuzz cleans up as input falls. At maximum fuzz the residual was still 12.64% at -48 dBFS and 32.49% at -36 dBFS. The input sweep simulates attenuation without modeling a guitar volume pot or cable.

## Compressor and EQ

At sensitivity 5, a 0.25 amplitude step on one channel and a quiet gain probe on the other measured 5 ms attack and 1000 ms release to 63.2% of the gain change in dB. Open gain was +9 dB. For a -6 dBFS peak 440 Hz sine the initial output reached +1.43 dBFS and settled to -11.07 dB RMS gain. At -24 dBFS the settled gain was +3.47 dB. Floating point can carry the initial overshoot, but the next pedal or output may clip. Check transients before increasing makeup gain.

At 800 Hz, boosting that band by 15 dB gave exactly 15 dB. The same boost on 400, 800 and 1600 Hz gave 21.68 dB. All seven bands at +15 gave 23.54 dB with output trim at zero. The octave-wide filters overlap. Leave headroom when boosting several adjacent bands.

## Modulation

Gain ranges use 10 ms RMS windows over four seconds of 0.1 peak input, excluding the first 100 ms.

- Phaser swept from -20.33 to +1.28 dB at 1 kHz. With its fixed feedback the impulse tail fell below the -200 dBFS reporting floor by 100 ms.
- Flanger at maximum speed, width and regeneration stayed finite for the five test frequencies. Its impulse fell below the reporting floor in the last 100 ms of a two-second capture. At fixed manual 5 the centroid error after accounting for the low-pass filter was below 0.001 sample. Half-sample interpolation lost 0.02 dB at 1 kHz, 1.25 dB at 8 kHz and 6.02 dB at 16 kHz relative to integer delay. Evaluate the brightness change before replacing linear interpolation.
- Chorus ranged from -13.06 to +2.16 dB at 1 kHz and -5.12 to -0.33 dB at 8 kHz. After subtracting the dry contribution, the largest adjacent-sample step at 1 kHz was 54% of the maximum input step at defaults and 57% at maximum rate and depth. This screens for large jumps on a steady tone.

## Delay and reverb

With delay fully wet, modulation off and regeneration 8, the 500 Hz burst lost about 2.57 dB per repeat at 100 ms and 2.66 dB at 500 ms. At 8 kHz the losses were 11.84 and 17.30 dB per repeat respectively. Longer delays darken the repeats.

At default reverb time and tone, a dual-mono impulse produced these wet responses. Nominal time comes from the feedback equation. Measured RT60 extrapolates a linear fit to the stereo energy decay between -5 and -25 dB after removing the direct impulse.

| Mode | Nominal | Measured | L/R correlation | L/R energy difference | Strongest local peak |
| --- | ---: | ---: | ---: | ---: | ---: |
| Room | 0.75 s | 0.63 s | 0.011 | -0.02 dB | +15.16 dB at 2599 Hz |
| Hall | 2.13 s | 1.78 s | 0.006 | +0.04 dB | +10.23 dB at 554 Hz |
| Plate | 1.50 s | 1.26 s | 0.004 | +0.02 dB | +13.91 dB at 1245 Hz |

All three broadband decays were around 16% shorter than the undamped feedback target. Damping can account for shorter broadband decay. The tails were balanced with little zero-lag correlation. For resonance screening, a 16384-point Hann FFT on the left tail starting at 100 ms compares each bin from about 146 Hz to 5.86 kHz with the surrounding 20 bins on either side, excluding the closest two on each side. Check Room and Plate with listening tests and multiple time windows before attributing metallic coloration to these peaks.
