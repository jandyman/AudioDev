"""Plot a capture dumped from the adc_capture firmware (step 4).

Dump g_capture from the debugger first, with the session halted. In
STM32CubeIDE's Debugger Console (the GDB console):

    dump binary value <capture_path> g_capture

The file holds 2048 frames x 8 slots of 32-bit little-endian words, exactly as
the codecs sent them. Values are converted to microvolts at the converter
input the same way the firmware does: digital full scale is 2.828 V peak at
0 dB gain.

Prints per-slot statistics (they should match g_capture_test) and plots each
slot against time, plus its spectrum.
"""

from pathlib import Path

import matplotlib.pyplot as plt
import numpy as np

SAMPLE_RATE = 32000
CHANNELS = 8
FULL_SCALE_PEAK_V = 2.828427
# Slots 0–3: codec A on the "Pickup 1" header; slots 4–7: codec B on "Pickup 2".
# Each codec's channel 1 is header pin 7, counting down to channel 4 on pin 4
# (pin 2 is the reference, 3 the analog rail, 1 ground).
CHANNEL_NAMES = [f"P{p} pin {pin}" for p in (1, 2) for pin in (7, 6, 5, 4)]


def load_capture(path, gain_db):
    raw = np.fromfile(path, dtype="<i4")
    if raw.size % CHANNELS:
        raise ValueError(f"{path}: {raw.size} words is not a whole number of frames")
    frames = raw.reshape(-1, CHANNELS)
    uv_per_count = FULL_SCALE_PEAK_V * 1e6 / 2**31 / 10 ** (gain_db / 20)
    return frames.astype(np.float64) * uv_per_count


def print_stats(uv):
    print(f"{'channel':<16}{'mean uV':>12}{'min uV':>12}{'max uV':>12}{'rms uV':>10}")
    for ch in range(CHANNELS):
        x = uv[:, ch]
        print(f"{CHANNEL_NAMES[ch]:<16}{x.mean():12.1f}{x.min():12.1f}{x.max():12.1f}"
              f"{x.std():10.2f}")


def plot(uv, title):
    t_ms = np.arange(uv.shape[0]) / SAMPLE_RATE * 1e3
    fig, axes = plt.subplots(CHANNELS, 2, figsize=(13, 14), sharex="col")
    fig.suptitle(title)
    window = np.hanning(uv.shape[0])
    freqs = np.fft.rfftfreq(uv.shape[0], 1 / SAMPLE_RATE)

    for ch in range(CHANNELS):
        x = uv[:, ch]
        axes[ch, 0].plot(t_ms, x, linewidth=0.7)
        axes[ch, 0].set_ylabel(f"{CHANNEL_NAMES[ch]}\nuV")
        axes[ch, 0].grid(True, alpha=0.3)

        spectrum = np.abs(np.fft.rfft((x - x.mean()) * window)) * 2 / window.sum()
        axes[ch, 1].semilogy(freqs[1:], spectrum[1:] + 1e-3, linewidth=0.7)
        axes[ch, 1].set_ylabel("uV peak")
        axes[ch, 1].grid(True, which="both", alpha=0.3)

    axes[-1, 0].set_xlabel("time (ms)")
    axes[-1, 1].set_xlabel("frequency (Hz)")
    axes[0, 0].set_title("signal (DC included)")
    axes[0, 1].set_title("spectrum (DC removed, Hann window)")
    fig.tight_layout()
    plt.show()


def main(capture_path, gain_db):
    path = Path(capture_path)
    uv = load_capture(path, gain_db)
    print(f"{path.name}: {uv.shape[0]} frames, {uv.shape[0] / SAMPLE_RATE * 1e3:.1f} ms, "
          f"gain {gain_db} dB")
    print_stats(uv)
    plot(uv, f"{path.name} — both codecs, gain {gain_db} dB")


capture_path = Path(__file__).resolve().parent.parent / "captures" / "capture.bin"
gain_db = 0  # must match codec_gain_db in src/codec.h

main(capture_path, gain_db)
