"""Convert a WAV file into 8-bit PWM duty samples for the GreyCat buzzer.

Usage:
    python wav_to_samples.py INPUT.wav OUTPUT.h [--name meow] [--rate 11025]
                             [--peak 0.45] [--source TEXT] [--licence TEXT]

Python standard library only (runs on Python 3.6+). Steps:
  1. Read PCM WAV (8/16-bit, mono or stereo -> mono).
  2. High-pass ~300 Hz: the 7.5 mm buzzer cannot reproduce low frequencies,
     and they would only waste GPIO current.
  3. Low-pass below the new Nyquist frequency, then resample to --rate.
  4. Trim leading/trailing quiet parts, fade 10 ms in and out, normalise.
  5. Map to PWM duty 0..255 around a midpoint, peaking at --peak of full duty.
     Keep --peak modest: BZ1 is driven straight from GP25 without a transistor.
"""
import argparse
import math
import struct
import wave


def read_wav(path):
    with wave.open(path, 'rb') as w:
        channels, width, rate, frames = (w.getnchannels(), w.getsampwidth(), w.getframerate(),
                                         w.getnframes())
        raw = w.readframes(frames)
    if width == 1:
        values = [(b - 128) / 128.0 for b in raw]
    elif width == 2:
        values = [v / 32768.0 for v in struct.unpack('<%dh' % (len(raw) // 2), raw)]
    else:
        raise SystemExit('Only 8-bit or 16-bit PCM WAV is supported')
    mono = [sum(values[i:i + channels]) / channels for i in range(0, len(values), channels)]
    return mono, rate


def high_pass(samples, rate, cutoff):
    # First-order RC high-pass.
    rc = 1.0 / (2 * math.pi * cutoff)
    alpha = rc / (rc + 1.0 / rate)
    out, previous_in, previous_out = [], 0.0, 0.0
    for x in samples:
        previous_out = alpha * (previous_out + x - previous_in)
        previous_in = x
        out.append(previous_out)
    return out


def low_pass_fir(samples, rate, cutoff, taps=101):
    # Windowed-sinc (Blackman) low-pass.
    fc = cutoff / rate
    middle = taps // 2
    kernel = []
    for n in range(taps):
        k = n - middle
        sinc = 2 * fc if k == 0 else math.sin(2 * math.pi * fc * k) / (math.pi * k)
        window = 0.42 - 0.5 * math.cos(2 * math.pi * n / (taps - 1)) + 0.08 * math.cos(
            4 * math.pi * n / (taps - 1))
        kernel.append(sinc * window)
    total = sum(kernel)
    kernel = [k / total for k in kernel]
    padded = [0.0] * middle + samples + [0.0] * middle
    return [sum(kernel[j] * padded[i + j] for j in range(taps)) for i in range(len(samples))]


def resample(samples, rate, new_rate):
    count = int(len(samples) * new_rate / rate)
    out = []
    for i in range(count):
        position = i * rate / new_rate
        index = int(position)
        fraction = position - index
        a = samples[index]
        b = samples[min(index + 1, len(samples) - 1)]
        out.append(a + (b - a) * fraction)
    return out


def trim_and_fade(samples, rate, threshold=0.04, pad_s=0.02, fade_s=0.01):
    peak = max(abs(s) for s in samples) or 1.0
    loud = [i for i, s in enumerate(samples) if abs(s) >= threshold * peak]
    pad = int(pad_s * rate)
    start, end = max(loud[0] - pad, 0), min(loud[-1] + pad, len(samples) - 1)
    samples = samples[start:end + 1]
    fade = int(fade_s * rate)
    for i in range(min(fade, len(samples))):
        gain = i / float(fade)
        samples[i] *= gain
        samples[-1 - i] *= gain
    peak = max(abs(s) for s in samples) or 1.0
    return [s / peak for s in samples]


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('input')
    parser.add_argument('output')
    parser.add_argument('--name', default='meow')
    parser.add_argument('--rate', type=int, default=11025)
    parser.add_argument('--peak', type=float, default=0.45)
    parser.add_argument('--drive', type=float, default=1.0,
                        help='soft-clip gain (tanh); >1 makes quiet parts louder, 1 = off')
    parser.add_argument('--source', default='')
    parser.add_argument('--licence', default='')
    args = parser.parse_args()
    if not 0.05 <= args.peak <= 1.0:
        raise SystemExit('--peak must be between 0.05 and 1.0')

    samples, rate = read_wav(args.input)
    samples = high_pass(samples, rate, 300.0)
    samples = low_pass_fir(samples, rate, 0.45 * args.rate)
    samples = resample(samples, rate, args.rate)
    samples = trim_and_fade(samples, args.rate)
    if args.drive > 1.0:
        # Soft clipping raises the average level for a louder buzzer.
        scale = math.tanh(args.drive)
        samples = [math.tanh(args.drive * s) / scale for s in samples]

    # Silence sits at the midpoint so the waveform can swing both ways; the
    # midpoint (and therefore the average GPIO current) scales with --peak.
    full = 255 * args.peak
    duty = [max(0, min(255, int(round(full * (s + 1) / 2)))) for s in samples]
    # Ramp the midpoint up from and back down to 0% over 10 ms, so starting
    # and stopping do not click, and end on 0% so the pin is low afterwards.
    ramp = max(1, args.rate // 100)
    duty = ([int(round(duty[0] * i / ramp)) for i in range(ramp)] + duty +
            [int(round(duty[-1] * (ramp - 1 - i) / ramp)) for i in range(ramp)] + [0])

    name = args.name
    lines = [
        '#pragma once',
        '// Generated by audio/wav_to_samples.py -- do not edit by hand.',
        '// Source: %s' % (args.source or args.input),
        '// Licence: %s' % (args.licence or 'see audio/README.md'),
        '// %d samples, %d Hz, %.2f s; PWM duty 0..255 (8-bit), peak %.0f%% of full duty, '
        'drive %.1f.' % (len(duty), args.rate, len(duty) / float(args.rate), args.peak * 100,
                         args.drive),
        '#include <stdint.h>',
        '#define %s_SAMPLE_RATE %d' % (name.upper(), args.rate),
        '#define %s_SAMPLE_COUNT %d' % (name.upper(), len(duty)),
        'static const uint8_t %s_samples[%s_SAMPLE_COUNT] = {' % (name, name.upper()),
    ]
    for i in range(0, len(duty), 20):
        lines.append('    ' + ', '.join('%d' % d for d in duty[i:i + 20]) + ',')
    lines.append('};')
    with open(args.output, 'w', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    print('%s: %d samples, %.2f s at %d Hz, peak duty %.0f%%' % (
        args.output, len(duty), len(duty) / float(args.rate), args.rate, args.peak * 100))


if __name__ == '__main__':
    main()
