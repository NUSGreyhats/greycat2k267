#include "../led_effects.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    LedPetState pet = {0};
    led_pet_enter(&pet);
    led_pet_update(&pet, 1, 0);
    assert(led_pet_output(&pet, 1) == 1); // Press-to-light works even before latching.
    led_pet_update(&pet, 1, 2000000);
    assert(!pet.on[0]); // A held while entering the mode must first be released.
    led_pet_update(&pet, 0, 2000001);
    assert(led_pet_output(&pet, 0) == 0);
    led_pet_update(&pet, 2, 2100000);
    assert(led_pet_output(&pet, 2) == 2 && !pet.on[1]);
    led_pet_update(&pet, 0, 2500000);
    assert(led_pet_output(&pet, 0) == 0); // A short B press lights only while held.
    led_pet_update(&pet, 1, 3000000);
    led_pet_update(&pet, 1, 3999999);
    assert(!pet.on[0] && !pet.on[1]);
    led_pet_update(&pet, 1, 4000000);
    assert(pet.on[0] && !pet.on[1]);
    led_pet_update(&pet, 1, 6000000);
    assert(pet.on[0]); // Holding longer never repeats the toggle.
    led_pet_update(&pet, 0, 6000001);
    assert(led_pet_output(&pet, 0) == 1); // A long hold stays lit after release.
    led_pet_update(&pet, 1, 7000000);
    led_pet_update(&pet, 0, 7500000);
    assert(pet.on[0]); // A short press leaves the latch unchanged.
    led_pet_update(&pet, 1, 8000000);
    led_pet_update(&pet, 1, 9000000);
    assert(!pet.on[0]);
    assert(led_pet_output(&pet, 1) == 1); // Unlatched, but still physically pressed.
    led_pet_update(&pet, 0, 9000001);
    assert(led_pet_output(&pet, 0) == 0);
    led_pet_update(&pet, 2, 10000000);
    led_pet_update(&pet, 2, 11000000);
    assert(!pet.on[0] && pet.on[1]);
    led_pet_update(&pet, 0, 11000001);
    led_pet_update(&pet, 1, 12000000);
    led_pet_update(&pet, 3, 12500000);
    led_pet_update(&pet, 3, 15000000);
    assert(led_pet_output(&pet, 3) == 3); // Meow lights both without changing latches.
    led_pet_update(&pet, 1, 18000000);
    assert(!pet.on[0] && pet.on[1]); // Meow blocks both latches until release.
    led_pet_update(&pet, 0, 18000001);
    led_pet_update(&pet, 1, 19000000);
    led_pet_update(&pet, 1, 20000000);
    assert(pet.on[0] && pet.on[1]);
    led_pet_enter(&pet);
    assert(pet.on[0] && pet.on[1]); // Latches survive leaving/re-entering the mode.

    assert(led_breath_level(0) == 0 && led_breath_level(1000000) == 255);
    assert(led_breath_level(2000000) == 0);
    uint8_t previous = 0;
    for (uint64_t t = 0; t <= 1000000; t += 1000)
    {
        uint8_t level = led_breath_level(t);
        assert(level >= previous);
        assert(level == led_breath_level(2000000 - t));
        assert(level == led_breath_level(t + 2000000));
        previous = level;
    }
    assert(led_pong_left(0) && led_pong_left(499999));
    assert(!led_pong_left(500000) && !led_pong_left(999999));
    assert(led_pong_left(1000000));
    assert(led_reaction_pattern(0) == 3 && led_reaction_pattern(99999) == 3);
    assert(led_reaction_pattern(100000) == 0 && led_reaction_pattern(999999) == 0);
    assert(led_reaction_pattern(1000000) == 3);
    puts("PASS: momentary eyes, one-second latches, meow suppression, breathing, Pong alternation and idle patterns");
    return 0;
}
