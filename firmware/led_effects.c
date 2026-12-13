#include "led_effects.h"

void led_pet_enter(LedPetState *state)
{
    state->active = state->fired = 0;
    state->blocked = 3;
}

void led_pet_update(LedPetState *state, uint8_t held, uint64_t now_us)
{
    held &= 3;
    if (held == 3)
    {
        // A+B is the meow gesture, never a pair of delayed LED toggles.
        state->blocked = 3;
        state->active = state->fired = 0;
        return;
    }
    for (uint8_t i = 0; i < 2; ++i)
    {
        uint8_t bit = (uint8_t)(1u << i);
        if (!(held & bit))
        {
            state->active &= (uint8_t)~bit;
            state->fired &= (uint8_t)~bit;
            state->blocked &= (uint8_t)~bit;
        }
        else if (!(state->blocked & bit))
        {
            if (!(state->active & bit))
            {
                state->started_us[i] = now_us;
                state->active |= bit;
            }
            if (!(state->fired & bit) && now_us - state->started_us[i] >= 1000000)
            {
                state->on[i] = !state->on[i];
                state->fired |= bit;
            }
        }
    }
}

uint8_t led_breath_level(uint64_t elapsed_us)
{
    uint32_t phase = (uint32_t)((elapsed_us / 1000) % 2000);
    uint32_t ramp = phase <= 1000 ? phase : 2000 - phase;
    uint32_t x = ramp * 255 / 1000;
    return (uint8_t)(x * x * (765 - 2 * x) / 65025); // Smoothstep, no floating point.
}

uint8_t led_pet_output(const LedPetState *state, uint8_t held)
{
    return (uint8_t)((held & 3u) | (state->on[0] ? 1u : 0u) | (state->on[1] ? 2u : 0u));
}

bool led_pong_left(uint64_t elapsed_us)
{
    return ((elapsed_us / 500000) & 1u) == 0;
}

uint8_t led_reaction_pattern(uint64_t elapsed_us)
{
    return elapsed_us % 1000000 < 100000 ? 3 : 0;
}
