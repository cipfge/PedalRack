# PedalRack audio engine

The processor owns the parameter tree before the engine, keeping cached atomic references valid for the engine lifetime. The seven host parameters are serialized as PedalRack XML version 1. Unknown roots and versions are ignored. Intermediate blocks and histories are not saved.

| ID | Range | Default |
| --- | --- | --- |
| inputGain | -24 to +24 dB | 0 dB |
| gateEnabled | off/on | off |
| gateThreshold | -90 to 0 dB | -60 dB |
| gateAttack | 0.1 to 100 ms | 2 ms |
| gateRelease | 5 to 1000 ms | 150 ms |
| gateHysteresis | 0 to 24 dB | 6 dB |
| outputGain | -60 to +12 dB | 0 dB |

Both gains ramp in linear amplitude over 20 ms, starting at the current setting on prepare/reset. Meters publish the last buffer's absolute peaks independently per channel after each gain, before gating at the input. Mono clears the second reading.

The gate follows the larger absolute channel sample with instant detection and 10 ms exponential envelope decay. Opening uses the threshold, closing uses threshold minus hysteresis. Both channels share one linear gain ramp. Attack and release specify full-scale travel times following detection. Disabling restores unity over at most 5 ms. There is no lookahead or limiting.

## Editing and lifetime

- Input and output belong directly to AudioEngine. Only intermediate blocks enter SignalChain. IDs are process-local and survive moves. Add and duplicate append, move uses a zero-based destination. Use the returned ID only on success. A duplicate copies control settings and bypass with a fresh ID and histories. Implement duplicate() using immutable or synchronized configuration only.
- Control operations serialize with a mutex. Never call them from process or reset. With audio suspended, prepare reconciles pending changes, reclaims unused slots and prepares the live blocks. Before prepare and after stop, edits activate synchronously. Stop and destruction require quiescent audio. Stop retains the configured chain for reuse.
- While running, the producer fills the inactive one of two orders and release-publishes its index. Each order lists up to 16 indices into 32 fixed unique ownership slots. Active slots cannot be reassigned. An acquire load at the start of the host callback selects one order for all chunks. The single consumer release-acknowledges that index after its last use of the previous order. It never waits or destroys a block.
- The producer must acquire the matching acknowledgement before reusing the former order or destroying removed blocks. Only one publication may be outstanding, so the two indices cannot cycle past a pending acknowledgement. A busy result means retry later on the control thread. Call collectRetired() periodically if prompt destruction matters. Otherwise the next structural edit, prepare, stop or destruction reclaims removed objects. A suspended host can leave a change pending until the next callback or lifecycle transition.
- Bypass is an independent atomic flag checked per chunk. Bypassed histories freeze. Abrupt bypass or routing changes can click. No crossfade or tail rendering is provided. New DSP implementations must keep process and reset bounded, allocation-free and non-blocking. Only the audio consumer may mutate live histories during playback. Serialize reset with processing.
- The host supplies matching mono or stereo channels. Oversized callbacks split into non-owning views bounded by the prepared maximum. A zero-length callback still accepts pending changes. Gain targets are sampled per callback and gate controls per chunk. The maximum chain length bounds work per sample.

## Verification

Run from the root with Visual Studio CMake on PATH.

    cmake --preset vs2026
    cmake --build --preset debug --parallel 4
    ctest --test-dir Build -C Debug --output-on-failure
    cmake --build --preset release --parallel 4
    ctest --test-dir Build -C Release --output-on-failure

The test executable uses synthetic buffers and test-only blocks. Stress testing exercises the handoff but does not prove freedom from races or guarantee device deadlines.

## Native NAM slot

The editor controls one intermediate NamBlock. Use Load NAM to append or replace it, Bypass NAM to freeze its histories and pass audio through, and Remove to retire it. The model and bypass selection are session-only. Loading and prewarming are synchronous on the control path and can briefly stall the editor. A parse error keeps the previous model. A rate mismatch or DSP failure leaves the selected block dry. Replacement takes effect at the next buffer boundary without a crossfade.

Use trusted mono-in/mono-out .nam files. Each host channel runs a separate float DSP with shared immutable configuration and independent histories. Fixed-rate models require matching device or DAW rates. Legacy models reporting a negative rate are assumed to use 48 kHz. There is no resampling, automatic output normalization or cabinet stage. Start at a low monitoring level.

NAM Core Reset may allocate, so the real-time reset hook leaves NAM history intact. Repreparing or reloading recreates and prewarms the DSP. The adapter preallocates output scratch space and falls back to dry on a processing exception or non-finite result. Third-party model implementations have not been independently audited for callback allocations.

CMake compiles the pinned core sources as an object library to retain all architecture registrations. Run CTest as above so the test process starts in External/NeuralAmpModelerCore/example_models and finds lstm.nam and wavenet.nam.
