# Buzzer audio (TARGET)

TARGET plays a short recorded meow on the onboard buzzer:

- once at power-on
- on the USB console command `meow`
- in LED pet mode, when A and B are pressed together

It also gives short interface feedback: every A or B press plays a quiet 25 ms,
2.7 kHz chirp, and entering a different destination (a badge mode or a menu
screen) speaks its label through the synthesized-speech path. `audio/feedback.c`
tracks the current destination and pending announcement. A chirp is dropped rather
than queued when the buzzer is busy, and spoken announcements are suppressed during
reader tools and active games. See `feedback.h` for the destination and menu-event
mapping used by `target.c`.

## Hardware

BZ1 is a FUET-7525-3.6V (LCSC C417427): a passive electromagnetic buzzer, 7.5 mm, 2.7 kHz resonance. It is wired straight between GP25 and GND, with no transistor, resistor or flyback diode.

Comparable buzzers have a coil of roughly 16 ohms. An RP2350 pin is specified for 12 mA, so driving the coil directly is outside spec. The meow is deliberately generated at maximum loudness, and GP25 carries a large current for about 0.6 seconds each time it plays. Keep sounds short and occasional. A future board revision should drive BZ1 through a transistor with a flyback diode.

## How playback works

`audio.c` sets GP25 to PWM at about 586 kHz with 8-bit duty: 150 MHz divided by 256. A DMA channel, paced at 11,025 Hz by a DMA timer, writes one sample per tick into the PWM compare register. Neither core does any work during playback, and core 1 keeps driving the OLED. The buzzer's slow mechanics smooth the PWM into sound. When the clip ends, the main loop calls `audio_update()`, which returns GP25 to an undriven input.

The meow samples are stored in flash as 8-bit values (`meow_samples.h`, 6,666 bytes).
The PWM register needs 16-bit writes. Meow samples are expanded into the same
88,642-byte RAM buffer used for synthesized speech; only one sound plays at a time.

## Experimental robotic speech

On the TARGET USB console:

```text
say
say hello there
say feed me
status
```

`say` alone speaks "Hello. I am Grey Cat.". `say <text>` accepts up to 80 ASCII
characters: English letters, spaces, and `. , ! ? ' -`. Numbers, phoneme markup,
and other characters are rejected. Keep phrases short: utterances exceeding
four seconds of synthesized speech are rejected before playback, rather than
truncated. The final ramps add about 20 ms. Capitalized acronyms may be spelled
out; ordinary mixed-case English words give the most predictable pronunciation.

This is fully synthesized Klatt/formant speech, with English letter-to-sound
rules and no recorded speech clips, network connection, or host TTS at runtime.
See `third_party/README.md` for engine provenance and its retained licence notice.

Core 0 renders each phrase synchronously into signed PCM in RAM, then converts
that buffer in place to normalized, soft-clipped PWM duty with fades and ramps.
Buttons and USB processing pause during rendering; core 1 continues the OLED.
The USB response reports rendering time. Playback then uses DMA as for the meow,
and the main loop resumes. A busy player rejects both speech and meow requests;
it does not queue them. `status` reports whether audio is playing or idle.

Speech uses the existing full-volume pin settings. The narrow-band magnetic
buzzer is the main limit on intelligibility; pronunciation is approximate and
this feature needs listening tests on the badge. Power-on and A+B still meow.

Host-only synthesis tests (GCC, from the repository root):

```powershell
gcc -std=c11 -O2 -Wall -Wextra -Werror -isystem firmware/audio/third_party firmware/audio/speech.c firmware/audio/test_speech.c -o "$env:TEMP/test-speech.exe" -lm
& "$env:TEMP/test-speech.exe"
```

These cover audible PCM generation, duration, invalid inputs, output-buffer
guards, parser expansion, and recovery after rejection. They cannot establish
speech intelligibility through BZ1.

## The meow

"ANMLCat_Domestic Cat Meows 01_KVV AUDIO_FREE" by KVV_Audio:
https://freesound.org/people/KVV_Audio/sounds/728095/

Licence: CC0 1.0 (public domain dedication). The original is 4.281 s,
stereo, 24-bit, 96 kHz WAV. This firmware uses the public high-quality MP3
preview (48 kHz stereo), not the login-required original download:
https://cdn.freesound.org/previews/728/728095_12846320-hq.mp3

Preview SHA-256: `750cc8dc6b1dc3947381bc06fcb2422e74b75d5583634dee77a827e771372beb`.
Only the first complete meow is used: extract 0.000 through 0.700 s, which
includes its quiet tail before the next meow. The converter trims the quiet
ends and adds fades and ramps, producing 6,666 samples (0.605 s) at natural
pitch. Neither the downloaded preview nor the intermediate WAV is stored here.

## Regenerating the samples

`wav_to_samples.py` uses only the Python standard library. It:

1. Reads a PCM WAV.
2. High-passes at about 300 Hz.
3. Low-pass filters and resamples to 11,025 Hz.
4. Trims the quiet ends and fades in and out.
5. Normalises, optionally soft-clips (`--drive`), maps to PWM duty (`--peak`), and adds 10 ms ramps to avoid clicks.

The current meow was made with FFmpeg 7.1 and the commands below, run from
`firmware/audio`. FFmpeg converts the preview to mono 16-bit PCM without
changing playback speed; the Python converter performs the final resampling.
Use a scratch directory for the downloaded and intermediate files:

```powershell
$preview = Join-Path $env:TEMP 'kvv-728095-hq.mp3'
$clip = Join-Path $env:TEMP 'kvv-first-meow.wav'
curl.exe --fail -L 'https://cdn.freesound.org/previews/728/728095_12846320-hq.mp3' -o $preview
Get-FileHash -Algorithm SHA256 $preview # Compare with the hash above.
ffmpeg -y -i $preview -t 0.700 -ac 1 -ar 48000 -c:a pcm_s16le $clip
python wav_to_samples.py $clip meow_samples.h --name meow --rate 11025 --peak 1.0 --drive 3 --source "ANMLCat_Domestic Cat Meows 01_KVV AUDIO_FREE by KVV_Audio; https://freesound.org/people/KVV_Audio/sounds/728095/ ; HQ preview 0.000-0.700 s" --licence "CC0 1.0 (public domain dedication)"
```

For a quieter, gentler sound on GP25, regenerate with a lower `--peak`, for example 0.45, and without `--drive`.
