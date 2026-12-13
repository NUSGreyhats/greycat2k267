/*
 * PWM + DMA sample player for the GreyCat buzzer. See audio.h.
 */
#include "common.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "audio.h"
#include "meow_samples.h"

#define PWM_WRAP 255 // 8-bit duty; 150 MHz / 256 = about 586 kHz carrier

// The PWM compare register takes 16-bit values, and DMA cannot widen bytes,
// so the 8-bit samples in flash are expanded here before each playback.
// A 16-bit write to the 32-bit CC register is replicated to both halves,
// which sets channel B (GP25) and harmlessly also channel A (GP24, not PWM).
static uint16_t playback_buffer[MEOW_SAMPLE_COUNT];
static int dma_channel = -1;
static int dma_timer = -1;
static bool playing = false;

static void release_buzzer_pin(void)
{
    pwm_set_enabled(pwm_gpio_to_slice_num(BUZZER), false);
    gpio_init(BUZZER); // back to an undriven input, as at boot
}

bool audio_play_meow(void)
{
    if (playing)
        return false;
    if (dma_channel < 0)
    {
        dma_channel = dma_claim_unused_channel(false);
        dma_timer = dma_claim_unused_timer(false);
        if (dma_channel < 0 || dma_timer < 0)
            return false;
    }
    for (uint i = 0; i < MEOW_SAMPLE_COUNT; i++)
        playback_buffer[i] = meow_samples[i];

    uint slice = pwm_gpio_to_slice_num(BUZZER);
    pwm_config config = pwm_get_default_config();
    pwm_config_set_wrap(&config, PWM_WRAP);
    pwm_config_set_clkdiv(&config, 1.0f);
    pwm_init(slice, &config, false);
    pwm_set_gpio_level(BUZZER, 0);
    // Loudest settings: strongest drive and fast edges. The samples use the
    // full duty range, so GP25 carries a large current for the ~0.6 s clip.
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
                          playback_buffer, MEOW_SAMPLE_COUNT, true);
    playing = true;
    return true;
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
