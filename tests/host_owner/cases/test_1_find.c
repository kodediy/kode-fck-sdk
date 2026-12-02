/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_1_find.c
 * @brief Finding the module: what the owner does to a header before it knows
 *        what is on it (fck_aos.h, "Finding a module").
 *
 * The rule under test: until a chip at 0x21 has read like the F*CK's expander
 * and kept the power-loss mark, nothing is written to the module and no line
 * of it is driven. A Mesh module, a camera or a board of the user's own may
 * be on J3, and it is theirs. Every case looks at the wire log, which lists
 * what reached a chip.
 *
 * The cases share one owner and run in the order of the file.
 */
#include <string.h>

#include "unity.h"

#include "fck.h"
#include "fck_core.h"
#include "fck_bsp.h"
#include "fck_aos.h"

#include "fake_world.h"

#define PULLUPS ((uint8_t)FCK_BSP_EXPANDER_PULLUPS_MASK)
#define P2      ((uint8_t)(1U << FCK_BSP_EXPANDER_GNSS_RST))
#define P6      ((uint8_t)(1U << FCK_BSP_EXPANDER_NRF_RST))

static uint32_t generation(void)
{
    fck_status_t i;
    fck_core_status(&i);
    return i.generation;
}

/* Nothing in the log or the wire may say a module was written, or driven. */
static void assert_untouched(const char *why)
{
    TEST_ASSERT_EQUAL_MESSAGE(0, sim_wire_count(SIM_W_WRITE), why);
    TEST_ASSERT_EQUAL_MESSAGE(0, sim_wire_count(SIM_W_BLIND), why);
    TEST_ASSERT_EQUAL_MESSAGE(-1, sim_wire_first_write(), why);
    TEST_ASSERT_EQUAL_MESSAGE(0, sim_c5_resets(), why);
    TEST_ASSERT_FALSE_MESSAGE(fck_aos_present(), why);
}

TEST_CASE("an empty header is looked at and nothing more", "[find]")
{
    sim_begin_empty();
    sim_sleep(1000U);
    TEST_ASSERT_EQUAL_UINT(0, sim_wire_n());
    assert_untouched("an empty header");
}

TEST_CASE("a module that NAKs 0x21 is probed and never touched", "[find]")
{
    sim_begin_empty();
    sim_plug(SIM_DEV_NONE, false);
    sim_sleep(7500U);       /* J3 switched off and on once (1.5 s), its grace (4 s), then told */
    TEST_ASSERT_EQUAL_UINT(0, sim_wire_count(SIM_W_READ));
    TEST_ASSERT_TRUE(sim_wire_count(SIM_W_PROBE) >= 2U);
    TEST_ASSERT_TRUE_MESSAGE(sim_log_has("nothing answers at 0x21: not an F*CK"), "it is called what it is");
    assert_untouched("a clean NAK");
}

TEST_CASE("a held bus that answers nothing is not driven when nobody was identified", "[find]")
{
    sim_begin_empty();
    sim_plug(SIM_DEV_STUCK, true);
    sim_sleep(9000U);       /* J3 off and on (1.5 s), its grace (4 s), the first ask, and the second, 3 s later */
    TEST_ASSERT_EQUAL_UINT(0, sim_wire_count(SIM_W_READ));
    TEST_ASSERT_TRUE(sim_wire_count(SIM_W_PROBE) >= 1U);
    TEST_ASSERT_TRUE_MESSAGE(sim_log_has("nothing is written or driven"), "it says why it waits");
    TEST_ASSERT_EQUAL_MESSAGE(1U, sim_log_count("nothing is written or driven"),
                              "and says it once");
    assert_untouched("a bus nobody acknowledges");
}

TEST_CASE("a chip that takes the register byte for its port is read once and left", "[find]")
{
    sim_begin_empty();
    sim_plug(SIM_DEV_PCF8574, false);
    sim_sleep(1500U);
    /* The only thing it was sent is INPUT's number: a byte for its port. */
    TEST_ASSERT_TRUE(sim_wire_count(SIM_W_READ) >= 2U);
    for (size_t i = 0U; i < sim_wire_n(); i++) {
        const sim_wire_t *const w = sim_wire_at(i);
        if (w->kind == SIM_W_READ) {
            TEST_ASSERT_EQUAL_HEX8(FCK_BSP_EXPANDER_REGISTER_INPUT, w->reg);
        }
    }
    TEST_ASSERT_EQUAL_HEX8(0x00, sim_pcf_port());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(sim_wire_count(SIM_W_READ), sim_pcf_writes(),
                                     "one byte per read, and no other");
    TEST_ASSERT_TRUE_MESSAGE(sim_log_has("is not the F*CK's expander"), "it is ruled out");
    assert_untouched("a PCF8574");
}

TEST_CASE("a chip whose pins read low at 0x21 is not written at all", "[find]")
{
    sim_begin_empty();
    sim_plug_t const p = { .dev = SIM_DEV_LOOKALIKE, .pins = 0x00 };
    sim_plug_ex(&p);
    sim_sleep(1500U);
    TEST_ASSERT_TRUE(sim_wire_count(SIM_W_READ) >= 2U);
    TEST_ASSERT_EQUAL_UINT(0, sim_wire_count(SIM_W_WRITE));
    assert_untouched("pins that read low");
}

TEST_CASE("a chip that reads like the expander but keeps no POLARITY gets one write", "[find]")
{
    sim_begin_empty();
    sim_plug(SIM_DEV_LOOKALIKE, false);
    sim_sleep(1500U);
    /* One look reads INPUT, writes the mark and reads it back; the next does
     * the same. Nothing else is ever written. */
    size_t writes = 0U;
    for (size_t i = 0U; i < sim_wire_n(); i++) {
        const sim_wire_t *const w = sim_wire_at(i);
        if (w->kind == SIM_W_WRITE) {
            writes++;
            TEST_ASSERT_EQUAL_HEX8(FCK_BSP_EXPANDER_REGISTER_POLARITY, w->reg);
            TEST_ASSERT_EQUAL_HEX8(FCK_BSP_EXPANDER_CANARY_BIT, w->val);
        }
    }
    TEST_ASSERT_TRUE(writes >= 1U && writes <= 3U);
    TEST_ASSERT_EQUAL_UINT32(sim_wire_count(SIM_W_WRITE), writes);
    TEST_ASSERT_EQUAL_UINT(0, sim_wire_count(SIM_W_BLIND));
    TEST_ASSERT_EQUAL_UINT(0, sim_c5_resets());
    TEST_ASSERT_FALSE(fck_aos_present());
    TEST_ASSERT_TRUE(sim_log_has("is not the F*CK's expander"));
}

TEST_CASE("the F*CK is read, then marked, and only then set up", "[find]")
{
    sim_begin_empty();
    uint32_t const gen = generation();
    sim_plug(SIM_DEV_EXPANDER, false);
    TEST_ASSERT_TRUE_MESSAGE(sim_wait_present(2000U), "found");

    /* The order on the wire: an address, INPUT, and the first write is the
     * power-loss mark in POLARITY. */
    TEST_ASSERT_EQUAL(SIM_W_PROBE, sim_wire_at(0)->kind);
    TEST_ASSERT_EQUAL(SIM_W_READ, sim_wire_at(1)->kind);
    TEST_ASSERT_EQUAL_HEX8(FCK_BSP_EXPANDER_REGISTER_INPUT, sim_wire_at(1)->reg);
    TEST_ASSERT_TRUE_MESSAGE((sim_wire_at(1)->val & PULLUPS) != 0U, "the pull-ups read high");
    TEST_ASSERT_EQUAL_INT(2, sim_wire_first_write());
    TEST_ASSERT_EQUAL_HEX8(FCK_BSP_EXPANDER_REGISTER_POLARITY, sim_wire_at(2)->reg);
    TEST_ASSERT_EQUAL_HEX8(FCK_BSP_EXPANDER_CANARY_BIT, sim_wire_at(2)->val);
    TEST_ASSERT_EQUAL_UINT(0, sim_wire_count(SIM_W_BLIND));

    /* The module as fck_aos.h says it is left. */
    TEST_ASSERT_EQUAL_UINT32(gen + 1U, generation());
    TEST_ASSERT_FALSE_MESSAGE(sim_gnss_running(), "the receiver is in reset");
    TEST_ASSERT_EQUAL_HEX8(0x00, (uint8_t)(sim_exp_cfg() & P2));
    TEST_ASSERT_EQUAL_HEX8(0x00, (uint8_t)(sim_exp_out() & P2));
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(FCK_BSP_EXPANDER_SW0_MASK, (uint8_t)(sim_exp_out() & FCK_BSP_EXPANDER_SW0_MASK),
                                   "SW0 rests high: 433's leg, and 868 and 915's");
    TEST_ASSERT_EQUAL_HEX8(0x00, (uint8_t)(sim_exp_cfg() & FCK_BSP_EXPANDER_SW0_MASK));
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(1U << FCK_BSP_EXPANDER_HOST_WP_NRF,
                                   (uint8_t)(sim_exp_cfg() & (1U << FCK_BSP_EXPANDER_HOST_WP_NRF)),
                                   "the nRF's wake line (P4) is left an input");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(P6, (uint8_t)(sim_exp_cfg() & P6), "the nRF's reset is let go");
    TEST_ASSERT_EQUAL_HEX8(FCK_BSP_EXPANDER_CANARY_BIT, sim_exp_pol());
    fck_status_t info;
    fck_core_status(&info);
    TEST_ASSERT_TRUE(info.present && info.c5_on && info.nrf_on && info.cc1101_ok);
    TEST_ASSERT_FALSE(info.gnss_running);
    TEST_ASSERT_TRUE(sim_log_has("F*CK found"));
}

TEST_CASE("an F*CK plugged in while its receiver boots is found before it takes SDA", "[find]")
{
    sim_begin_empty();
    sim_plug(SIM_DEV_EXPANDER, true);   /* standard firmware: SDA at 420 ms */
    TEST_ASSERT_TRUE_MESSAGE(sim_wait_present(2000U), "found");
    sim_sleep(800U);
    TEST_ASSERT_FALSE_MESSAGE(sim_bus_dead(), "its receiver was in reset in time");
    TEST_ASSERT_EQUAL_UINT(0, sim_wire_count(SIM_W_BLIND));
    TEST_ASSERT_TRUE(fck_aos_present());
}

TEST_CASE("an F*CK whose receiver still holds SDA after J3 is switched is not found, and not driven", "[find]")
{
    sim_begin_empty();
    /* The app restarted without parking, the receiver had been left running, and switching J3
     * off and on does not reach it here (the model's J3 does not cut the module). */
    sim_plug_t const p = { .dev = SIM_DEV_EXPANDER, .gnss_standard_fw = true,
                           .gnss_age_ms = 1000U, .pins = 0xF7 };
    sim_plug_ex(&p);
    TEST_ASSERT_TRUE(sim_bus_dead());
    sim_sleep(6500U);       /* J3 off and on (1.5 s) and its grace (4 s) */
    TEST_ASSERT_TRUE(sim_bus_dead());
    TEST_ASSERT_EQUAL_UINT(0, sim_wire_count(SIM_W_READ));
    assert_untouched("a dead bus nobody was identified on");
    TEST_ASSERT_TRUE(sim_log_has("is not found until it is unplugged"));
}

TEST_CASE("it is found again once it is unplugged and plugged in", "[find]")
{
    sim_begin_empty();
    sim_plug_t const old = { .dev = SIM_DEV_EXPANDER, .gnss_standard_fw = true,
                             .gnss_age_ms = 1000U, .pins = 0xF7 };
    sim_plug_ex(&old);
    sim_sleep(700U);
    sim_unplug();
    sim_sleep(700U);
    sim_plug(SIM_DEV_EXPANDER, true);
    TEST_ASSERT_TRUE_MESSAGE(sim_wait_present(2000U), "found when plugged in");
    TEST_ASSERT_FALSE(sim_gnss_running());
    TEST_ASSERT_EQUAL_UINT(0, sim_wire_count(SIM_W_BLIND));
}

TEST_CASE("an F*CK whose receiver already holds SDA is found once J3 is switched off and on", "[find][j3]")
{
    sim_begin_empty();
    sim_exp_power_cuts_module(true);
    uint32_t const calls = sim_exp_power_calls();
    /* J3 was on when the app started: the receiver took SDA long before the first look. */
    sim_plug_t const p = { .dev = SIM_DEV_EXPANDER, .gnss_standard_fw = true,
                           .gnss_age_ms = 1000U, .pins = 0xF7 };
    sim_plug_ex(&p);
    TEST_ASSERT_TRUE(sim_bus_dead());
    TEST_ASSERT_TRUE_MESSAGE(sim_wait_present(6000U), "found after J3 was switched off and on");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(calls + 2U, sim_exp_power_calls(), "off once and on once");
    TEST_ASSERT_TRUE(sim_exp_power_on());
    TEST_ASSERT_TRUE(sim_log_has("switched off and on once"));
    sim_sleep(800U);
    TEST_ASSERT_FALSE_MESSAGE(sim_bus_dead(), "its receiver was put in reset in time");
    TEST_ASSERT_EQUAL_UINT(0, sim_wire_count(SIM_W_BLIND));
    fck_status_t info;
    fck_core_status(&info);
    TEST_ASSERT_EQUAL_UINT8(FCK_J3_ON, info.j3_supply);
}

TEST_CASE("an F*CK that answers late after J3 is on again is found and never called another module", "[find][j3]")
{
    /* Seen on a Kode (02-12): with J3 off and in the first ~2.4 s after it is on again the
     * header reads a NAK at 0x21. Before, a look in between said "not an F*CK" (wrong_module). */
    sim_begin_empty();
    sim_exp_power_cuts_module(true);
    sim_exp_power_comes_late(2400U);
    uint32_t const calls = sim_exp_power_calls();
    sim_plug_t const p = { .dev = SIM_DEV_EXPANDER, .gnss_standard_fw = true,
                           .gnss_age_ms = 1000U, .pins = 0xF7 };
    sim_plug_ex(&p);
    TEST_ASSERT_TRUE_MESSAGE(sim_wait_present(8000U), "found once it answers");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(calls + 2U, sim_exp_power_calls(), "off once and on once");
    TEST_ASSERT_EQUAL_MESSAGE(0U, sim_log_count("not an F*CK"), "nothing ruled out while it came up");
    TEST_ASSERT_EQUAL_UINT(0, sim_wire_count(SIM_W_BLIND));
}

TEST_CASE("a module that NAKs after J3 is switched off and on is told once the grace is over", "[find][j3]")
{
    sim_begin_empty();
    sim_exp_power_cuts_module(true);
    sim_plug(SIM_DEV_NONE, false);
    sim_sleep(1000U);
    TEST_ASSERT_EQUAL_MESSAGE(0U, sim_log_count("not an F*CK"), "not while J3 is switched");
    sim_sleep(6500U);
    TEST_ASSERT_FALSE(fck_aos_present());
    TEST_ASSERT_EQUAL_MESSAGE(1U, sim_log_count("not an F*CK"), "told once, after the grace");
    assert_untouched("a clean NAK, J3 switched off and on");
}

TEST_CASE("an answer of J3's supply that never comes ends the switch, and J3 is asked on again", "[find][j3]")
{
    sim_begin_empty();
    sim_exp_power_cuts_module(true);
    uint32_t const calls = sim_exp_power_calls();
    sim_exp_power_mute(1U);                 /* the "off" is done, and its answer lost */
    sim_plug_t const p = { .dev = SIM_DEV_EXPANDER, .gnss_standard_fw = true,
                           .gnss_age_ms = 1000U, .pins = 0xF7 };
    sim_plug_ex(&p);
    sim_sleep(1500U);
    TEST_ASSERT_FALSE_MESSAGE(sim_exp_power_on(), "J3 was switched off");
    TEST_ASSERT_TRUE_MESSAGE(sim_wait_present(8000U), "found once J3 is asked on again");
    TEST_ASSERT_TRUE(sim_exp_power_on());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(calls + 2U, sim_exp_power_calls(), "off, and on once the wait is over");
    TEST_ASSERT_TRUE(sim_log_has("did not answer"));
}

TEST_CASE("J3 refused on again after the switch is asked on once more", "[find][j3]")
{
    sim_begin_empty();
    sim_exp_power_cuts_module(true);
    uint32_t const calls = sim_exp_power_calls();
    sim_plug_t const p = { .dev = SIM_DEV_EXPANDER, .gnss_standard_fw = true,
                           .gnss_age_ms = 1000U, .pins = 0xF7 };
    sim_exp_power_refuses(1U);              /* the Dot's C5 refuses the switch's "on" */
    sim_plug_ex(&p);
    TEST_ASSERT_TRUE_MESSAGE(sim_wait_present(8000U), "found once the second ask is taken");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(calls + 3U, sim_exp_power_calls(), "off, on refused, on again");
}

TEST_CASE("a module that holds the pair is not ruled out before J3's supply answers", "[find][j3]")
{
    sim_begin_empty();
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_end());
    sim_log_clear();
    sim_exp_power_mute(1U);                 /* the start's "on" is taken and not answered */
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_begin());
    sim_plug(SIM_DEV_NONE, false);
    sim_sleep(2000U);
    size_t const early = sim_log_count("not an F*CK");
    sim_sleep(5000U);                       /* the wait (3 s here) is over: two looks, 3 s apart */
    size_t const late = sim_log_count("not an F*CK");
    /* J3's supply as the next cases expect it: asked on, and answered. */
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_end());
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_begin());
    sim_sleep(400U);
    TEST_ASSERT_EQUAL_MESSAGE(0U, early, "not while J3's supply is awaited");
    TEST_ASSERT_EQUAL_MESSAGE(1U, late, "told once the wait is over");
}

TEST_CASE("a way home while J3 is switched off asks it on again", "[find][j3]")
{
    sim_begin_empty();
    sim_exp_power_cuts_module(true);
    uint32_t const calls = sim_exp_power_calls();
    sim_plug_t const p = { .dev = SIM_DEV_EXPANDER, .gnss_standard_fw = true,
                           .gnss_age_ms = 1000U, .pins = 0xF7 };
    sim_plug_ex(&p);
    sim_sleep(800U);
    TEST_ASSERT_FALSE_MESSAGE(sim_exp_power_on(), "J3 was switched off");
    sim_ao_home();
    sim_sleep(100U);
    bool const on = sim_exp_power_on();
    uint32_t const asked = sim_exp_power_calls() - calls;
    sim_sleep(2000U);
    uint32_t const later = sim_exp_power_calls() - calls;
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_end());
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_begin());
    sim_sleep(400U);
    TEST_ASSERT_TRUE_MESSAGE(on, "J3 is left as the app found it");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(2U, asked, "off, and on at the way home");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(2U, later, "and the switch is not carried on after it");
}

TEST_CASE("J3 is switched off and on once only: a module that still does not answer is left alone", "[find][j3]")
{
    sim_begin_empty();
    sim_exp_power_cuts_module(true);
    uint32_t const calls = sim_exp_power_calls();
    sim_plug(SIM_DEV_STUCK, true);
    sim_sleep(6000U);
    TEST_ASSERT_FALSE(fck_aos_present());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(calls + 2U, sim_exp_power_calls(), "one cycle, not one per look");
    TEST_ASSERT_TRUE(sim_exp_power_on());
    assert_untouched("a module that never answered");
}

TEST_CASE("a module plugged in again gets its own switch off and on", "[find][j3]")
{
    sim_begin_empty();
    sim_exp_power_cuts_module(true);
    sim_plug(SIM_DEV_STUCK, true);
    sim_sleep(4000U);
    uint32_t const calls = sim_exp_power_calls();
    sim_unplug();
    sim_sleep(700U);
    sim_plug_t const p = { .dev = SIM_DEV_EXPANDER, .gnss_standard_fw = true,
                           .gnss_age_ms = 1000U, .pins = 0xF7 };
    sim_plug_ex(&p);
    TEST_ASSERT_TRUE_MESSAGE(sim_wait_present(6000U), "the second module is found");
    TEST_ASSERT_EQUAL_UINT32(calls + 2U, sim_exp_power_calls());
}

TEST_CASE("with no radio J3 is not switched: an F*CK whose receiver holds SDA is not found, as before", "[find][j3]")
{
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_end());
    sim_exp_no_radio(true);
    sim_exp_power_cuts_module(true);
    sim_begin_empty();
    sim_plug_t const p = { .dev = SIM_DEV_EXPANDER, .gnss_standard_fw = true,
                           .gnss_age_ms = 1000U, .pins = 0xF7 };
    sim_plug_ex(&p);
    sim_sleep(3600U);
    TEST_ASSERT_FALSE(fck_aos_present());
    TEST_ASSERT_TRUE(sim_bus_dead());
    TEST_ASSERT_TRUE(sim_log_has("is not found until it is unplugged"));
    sim_exp_no_radio(false);
}

TEST_CASE("an F*CK that was identified is rescued when its receiver takes the bus", "[find]")
{
    sim_begin_fck(NULL, NULL);
    uint32_t const gen = generation();
    /* The receiver is let out of reset by something else, and takes SDA; the
     * pair stays held: it is the same module. */
    sim_gnss_take_bus();
    TEST_ASSERT_TRUE(sim_bus_dead());
    /* It finds the bus gone, and the module again, in one go. */
    TEST_ASSERT_TRUE_MESSAGE(sim_wait_generation(gen + 1U, 6000U), "the module is set up again");
    TEST_ASSERT_TRUE(fck_aos_present());
    TEST_ASSERT_TRUE(sim_wire_count(SIM_W_BLIND) >= 2U);
    TEST_ASSERT_FALSE_MESSAGE(sim_bus_dead(), "its receiver is back in reset");
    TEST_ASSERT_FALSE(sim_gnss_running());
    TEST_ASSERT_EQUAL_UINT32(gen + 1U, generation());
}

TEST_CASE("a module that left is forgotten: its successor on a dead bus is not driven", "[find]")
{
    sim_begin_fck(NULL, NULL);
    sim_unplug();
    TEST_ASSERT_TRUE(sim_wait_absent(5000U));
    sim_sleep(800U);        /* looks at an empty header forget it */
    sim_wire_clear();
    sim_plug(SIM_DEV_STUCK, true);
    sim_sleep(1500U);
    assert_untouched("another module on the header");
}

TEST_CASE("an F*CK that lost power for a moment is set up again", "[find]")
{
    sim_begin_fck(NULL, NULL);
    uint32_t const gen = generation();
    sim_blip();
    TEST_ASSERT_TRUE_MESSAGE(sim_wait_generation(gen + 1U, 4000U), "the module is set up again");
    TEST_ASSERT_TRUE(fck_aos_present());
    TEST_ASSERT_TRUE(sim_log_has("lost power for a moment"));
    TEST_ASSERT_EQUAL_UINT32(gen + 1U, generation());
    TEST_ASSERT_FALSE(sim_gnss_running());
    TEST_ASSERT_EQUAL_HEX8(FCK_BSP_EXPANDER_CANARY_BIT, sim_exp_pol());
    TEST_ASSERT_EQUAL_UINT(0, sim_wire_count(SIM_W_BLIND));
}

TEST_CASE("with no I2C controller free nothing is attempted, and the owner says so", "[find]")
{
    sim_begin_empty();
    sim_no_i2c_controller(true);
    sim_plug(SIM_DEV_EXPANDER, false);
    sim_sleep(1000U);
    TEST_ASSERT_EQUAL_UINT(0, sim_wire_n());
    TEST_ASSERT_FALSE(fck_aos_present());
    TEST_ASSERT_TRUE(sim_log_has("no I2C controller is free"));
    sim_no_i2c_controller(false);
}
