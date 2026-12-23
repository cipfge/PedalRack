# WAV impulse responses

Use **+ IR** to append an empty block, select it in the list and choose **Load WAV**. The order line shows the serial path. **Up** moves the selection towards Input and **Down** towards Output, including across NAM. The list numbers refer to editor slots. They can change after removal. Each block keeps its own instance ID, parameters, decoded audio and processing histories. The chain limit is 16 intermediate blocks including NAM.

The processor saves IR settings and absolute file paths in rack state version 2. They have no host automation IDs. The editor displays the filename, original channel count, sample rate, bit depth, frame count and duration. File selection captures the selected block's UUID and a safe editor pointer, so changing selection or deleting a block during a file dialog cannot redirect the load.

## Audio

- The loader accepts readable mono or stereo WAV files from 8 to 384 kHz, up to 10 seconds. An empty block passes input through exactly. A failed replacement retains the last valid response.
- A mono response filters left and right independently. A stereo response uses left on left and right on right. Mono hosts use the arithmetic mean of the stereo taps, which can cancel opposite-polarity content. No crossfeed or four-channel matrix convolution is applied.
- JUCE resamples to the host rate. Trimming and normalization are off by default. This preserves same-rate coefficients and leading silence. When resampling without normalization, JUCE compensates gain by the source/host rate ratio. Normalization uses JUCE's common energy scaling for both channels, not peak normalization.
- The signal passes through convolution, a 12 dB/octave high-pass (Low-cut), a 12 dB/octave low-pass (High-cut) and gain. Both filters start off. Low-cut spans 20 to 1000 Hz, High-cut 1000 to 20000 Hz. Both clamp to 49% of the host rate. Gain spans -60 to +24 dB and starts at unity. Cutoff, filter mix, gain and bypass ramp over 20 ms. Bypassed convolvers continue running to keep histories current. Start with low monitoring volume for unfamiliar files.
- Each prepared convolver is checked for zero added latency. The processor reports the chain's summed algorithmic latency at prepare. NAM conversion contributes latency when rates differ. An IR's internal delay remains audible. The host tail estimate sums source durations excluding the first tap, updated at audio buffer boundaries. It is approximate during transitions and does not include IIR decay.

## Loading and lifetime

Each prepared IR block owns one worker. A request changes the control generation. The worker polls every 10 ms, decodes explicit selections again even at the same path, and reuses cached samples for normalization. It builds a separate JUCE convolution, transfers a private buffer to loadImpulseResponse and calls prepare before publication. A stale completion is discarded. A successful status means prepared, with activation at the next available processing chunk. Repreparation with audio suspended rebuilds from cached samples.

The worker owns three fixed resource slots. One atomic index hands off exclusive access to a prepared slot. An exchange takes either the pending response or an empty sentinel. A newer publication may reclaim an unclaimed pending index. During replacement the audio thread uses both current and previous indices and linearly crossfades for 30 ms. The first load fades from dry. It release-marks the outgoing slot free only after its last read. The worker acquire-checks that flag before destroying or reusing the object. If all slots are occupied, the worker waits for a slot. The callback never waits. Scratch buffers are sized at prepare. IRBlock processes convolution in slices of at most 64 frames, limiting the FFT cost of short callbacks when a host advertises a large maximum. This trades some large-buffer efficiency for lower small-buffer cost.

Removing a block uses the normal chain acknowledgement. Reclamation joins the worker before destroying its slots. A slow file read can delay control-thread cleanup. DSP requests never retain editor pointers. The temporary dual processing during replacement increases CPU demand. Structural removal and reordering are immediate and can interrupt tails.

## Validation

Run the CTest commands in AudioEngine.md. The suite generates temporary 24-bit WAVs and checks impulse taps, stereo routing, fold-down, resampling, filters, gain, normalization, continuous replacement, bypass, failed reloads, removal, multiple instances and NAM ordering. Synthetic tests do not establish device deadlines.
