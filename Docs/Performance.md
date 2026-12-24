# Performance baseline

Run the Release test executable from the NAM example model directory.

```powershell
cmake --build --preset release --target PedalRackTests
Push-Location External/NeuralAmpModelerCore/example_models
try { & ../../../Build/Release/PedalRackTests.exe --profile }
finally { Pop-Location }
```

The audio measurements use 48 kHz, 64 and 256 frames, two channels, 128 warmup buffers and 512 timed buffers per case. The profiler reports median, 99th percentile and maximum elapsed time as a percentage of the buffer deadline. At 64 frames, 100% is 1.33 ms. The timer excludes input generation and includes the engine, except for the isolated FIR test. The runs are offline, with no audio driver, host or open editor. Scheduling affects outliers. Compare several runs on the same machine before judging a change.

## Ryzen 7 7800X3D, Windows x64, MSVC Release

Representative medians at 64 frames, rounded to two decimal places. Bypass is measured after the fade completes.

| Case | Active | Bypassed |
| --- | ---: | ---: |
| Empty | 0.03% | |
| 4x FIR up and down only | 0.85% | |
| Overdrive | 1.12% | 1.12% |
| Distortion | 1.27% | 1.28% |
| Fuzz | 1.91% | 1.91% |
| Phaser | 0.16% | 0.16% |
| Hall reverb | 0.26% | 0.02% |
| 2048-sample IR | 0.86% | 0.86% |
| LSTM | 0.71% | 0.71% |
| Two LSTMs | 1.39% | |
| WaveNet | 1.04% | 1.03% |
| Two WaveNets | 2.15% | |
| A2 Lite | 3.42% | |
| A2 full | 11.62% | 11.55% |
| Two full A2s | 23.12% | |
| One 10-block lane | 4.18% | 3.76% |
| Two 10-block lanes | 8.52% | 7.69% |

Two-model tests use serial instances. Each long lane contains compressor, overdrive, distortion, LSTM, EQ, phaser, chorus, flanger, analog delay and hall reverb. The bypass column toggles each block individually. At 256 frames, two full A2s used 21.16% and the two long lanes used 8.82%.

## Other work

On Windows the idle test counts process-wide CPU cycles over two seconds with loaded IRs and no audio callbacks. The run measured 0.18 million cycles with zero IRs, 5.15 million with one, and 65.76 million with sixteen. Each loader polls every 10 ms. These counts include other process threads and exclude file decoding and initial preparation.

The editor requests meter repaints at 30 Hz and refreshes the rack every sixth tick. With ten phasers, rendering both meter regions into a software image averaged 1.54 ms in Classic and 0.95 ms in Minimalistic across 30 paints. Full paints averaged 2.36 and 1.34 ms. This measures drawing only. It excludes timer dispatch, rack refresh, native window compositing and GPU presentation.

## Optimization priorities

1. Investigate suspending expensive wet processing after bypass fades. Preserve dry latency, model state, tails and click-free reactivation. Compare against the current warm bypass before shipping changes.
2. Measure the effect of skipping unrelated painting for meter clips. The current paint path still calls the chain and panel drawing functions.
3. Consider waking idle IR loaders on demand. Check replacement, retired convolution cleanup and shutdown without blocking the audio thread.
4. Keep the existing oversampling quality until audio comparisons justify a change. The drive circuits call tanh at the oversampled rate in overdrive and fuzz. Phaser computes exp2 and tan per sample. These are inspection findings, not individual function timings.
