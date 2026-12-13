/*
 * PWM + DMA sample player for the GreyCat buzzer. See audio.h.
 */
#include "common.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "audio.h"
#include "meow_samples.h"
#include "speech.h"

#define PWM_WRAP 255 // 8-bit duty; 150 MHz / 256 = about 586 kHz carrier

// The PWM compare register takes 16-bit values, and DMA cannot widen bytes,
// so the 8-bit samples in flash are expanded here before each playback.
// A 16-bit write to the 32-bit CC register is replicated to both halves,
// which sets channel B (GP25) and harmlessly also channel A (GP24, not PWM).
#define AUDIO_RAMP (SPEECH_SAMPLE_RATE / 100u)
#define AUDIO_CAPACITY (SPEECH_MAX_SAMPLES + 2u * AUDIO_RAMP + 1u)
#define CHIRP_SAMPLES ((MEOW_SAMPLE_RATE * 25u + 500u) / 1000u)
#define CHIRP_FADE ((MEOW_SAMPLE_RATE * 2u + 500u) / 1000u)
_Static_assert(MEOW_SAMPLE_RATE == SPEECH_SAMPLE_RATE, "Audio rates must match");
_Static_assert(MEOW_SAMPLE_COUNT <= AUDIO_CAPACITY, "Meow exceeds audio buffer");
static uint16_t playback_buffer[AUDIO_CAPACITY];
static int dma_channel = -1;
static int dma_timer = -1;
static bool playing = false;

static void release_buzzer_pin(void)
{
    pwm_set_enabled(pwm_gpio_to_slice_num(BUZZER), false);
    gpio_init(BUZZER); // back to an undriven input, as at boot
}

static bool start_playback(size_t count)
{
    if (playing)
        return false;
    if (dma_channel < 0)
    {
        dma_channel = dma_claim_unused_channel(false);
        if (dma_channel < 0)
            return false;
        dma_timer = dma_claim_unused_timer(false);
        if (dma_timer < 0)
        {
            dma_channel_unclaim((uint)dma_channel);
            dma_channel = -1;
            return false;
        }
    }

    uint slice = pwm_gpio_to_slice_num(BUZZER);
    pwm_config config = pwm_get_default_config();
    pwm_config_set_wrap(&config, PWM_WRAP);
    pwm_config_set_clkdiv(&config, 1.0f);
    pwm_init(slice, &config, false);
    pwm_set_gpio_level(BUZZER, 0);
    // Loudest settings: strongest drive and fast edges. The samples use the
    // full duty range; keep clips short because GP25 drives the coil directly.
    gpio_set_drive_strength(BUZZER, GPIO_DRIVE_STRENGTH_12MA);
    gpio_set_slew_rate(BUZZER, GPIO_SLEW_RATE_FAST);
    gpio_set_function(BUZZER, GPIO_FUNC_PWM);
    pwm_set_enabled(slice, true);

    // One DMA transfer per sample: timer rate = clk_sys * 1 / divider.
    uint32_t divider = (clock_get_hz(clk_sys) + MEOW_SAMPLE_RATE / 2) / MEOW_SAMPLE_RATE;
    dma_timer_set_fraction((uint)dma_timer, 1, (uint16_t)divider);
    dma_channel_config dma_config = dma_channel_get_default_config((uint)dma_channel);
    channel_config_set_transfer_data_size(&dma_config, DMA_SIZE_16);
    channel_config_set_read_increment(&dma_config, true);
    channel_config_set_write_increment(&dma_config, false);
    channel_config_set_dreq(&dma_config, dma_get_timer_dreq((uint)dma_timer));
    dma_channel_configure((uint)dma_channel, &dma_config, &pwm_hw->slice[slice].cc,
                          playback_buffer, count, true);
    playing = true;
    return true;
}

bool audio_play_meow(void)
{
    if (playing)
        return false;
    for (uint i = 0; i < MEOW_SAMPLE_COUNT; i++)
        playback_buffer[i] = meow_samples[i];
    return start_playback(MEOW_SAMPLE_COUNT);
}

bool audio_play_chirp(void)
{
    if (playing)
        return false;
    // A small integer sine table avoids synthesis/allocation on button presses.
    static const int8_t sine[32] = {
        0, 25, 49, 71, 90, 106, 117, 125, 127, 125, 117, 106, 90, 71, 49, 25,
        0, -25, -49, -71, -90, -106, -117, -125, -127, -125, -117, -106, -90, -71, -49, -25
    };
    uint32_t phase = 0;
    const uint32_t step = (uint32_t)(((uint64_t)2700 << 32) / MEOW_SAMPLE_RATE);
    for (uint i = 0; i < CHIRP_SAMPLES; ++i)
    {
        int duty = 48 + sine[phase >> 27] * 48 / 127; // 0..96, below meow volume.
        uint envelope = i < CHIRP_FADE ? i : CHIRP_FADE;
        if (CHIRP_SAMPLES - 1 - i < envelope)
            envelope = CHIRP_SAMPLES - 1 - i;
        playback_buffer[i] = (uint16_t)(duty * (int)envelope / (int)CHIRP_FADE);
        phase += step;
    }
    return start_playback(CHIRP_SAMPLES);
}

AudioSpeechResult audio_say(const char *text)
{
    if (playing)
        return AUDIO_SPEECH_BUSY;
    // Render signed PCM into the same storage DMA will later read as duty.
    size_t count = speech_render(text, (int16_t *)(playback_buffer + AUDIO_RAMP),
                                 SPEECH_MAX_SAMPLES);
    if (!count)
        return AUDIO_SPEECH_INVALID;
    int32_t peak = 1;
    for (size_t i = 0; i < count; ++i)
    {
        int32_t sample = (int16_t)playback_buffer[AUDIO_RAMP + i];
        int32_t magnitude = sample < 0 ? -sample : sample;
        if (magnitude > peak)
            peak = magnitude;
    }
    for (size_t i = 0; i < count; ++i)
    {
        int32_t sample = (int16_t)playback_buffer[AUDIO_RAMP + i];
        int32_t value = sample * 127 / peak;
        // Rational soft clipping lifts quieter speech without a per-sample tanh.
        int32_t magnitude = value < 0 ? -value : value;
        value = value * 3 * 127 / (127 + 2 * magnitude);
        if (i < AUDIO_RAMP)
            value = value * (int32_t)i / (int32_t)AUDIO_RAMP;
        if (count - 1 - i < AUDIO_RAMP)
            value = value * (int32_t)(count - 1 - i) / (int32_t)AUDIO_RAMP;
        playback_buffer[AUDIO_RAMP + i] = (uint16_t)(128 + value);
    }
    for (uint i = 0; i < AUDIO_RAMP; ++i)
    {
        playback_buffer[i] = (uint16_t)(128u * i / AUDIO_RAMP);
        playback_buffer[AUDIO_RAMP + count + i] =
            (uint16_t)(128u * (AUDIO_RAMP - 1 - i) / AUDIO_RAMP);
    }
    playback_buffer[count + 2u * AUDIO_RAMP] = 0;
    return start_playback(count + 2u * AUDIO_RAMP + 1u) ?
           AUDIO_SPEECH_OK : AUDIO_SPEECH_UNAVAILABLE;
}

bool audio_is_playing(void)
{
    return playing;
}

void audio_update(void)
{
    if (playing && !dma_channel_is_busy((uint)dma_channel))
    {
        release_buzzer_pin();
        playing = false;
    }
}
