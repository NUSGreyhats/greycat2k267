/*
 * Facilitator-only diagnostics for the RP2350's memory-mapped U6 flash bus.
 * This is not the reader badge's separate SPI1 peripheral.
 *
 * Save two register snapshots around SDK clock initialization, before USB is
 * available. Print them later with the USB command "clocks". These snapshots
 * cannot observe the boot ROM's earlier probing or intermediate clock changes
 * inside runtime_init_clocks(). The AD3 remains the physical timing evidence.
 */
#include <stdio.h>

#include "hardware/clocks.h"
#include "hardware/structs/clocks.h"
#include "hardware/structs/qmi.h"
#include "pico/runtime_init.h"
#include "clock_diagnostics.h"

typedef struct
{
    uint32_t flash_timing;
    uint32_t read_format;
    uint32_t read_command;
    uint32_t system_clock_control;
    uint32_t system_clock_divider;
} ClockSnapshot;

static ClockSnapshot before_sdk_clocks;
static ClockSnapshot after_sdk_clocks;

static void capture_snapshot(ClockSnapshot *snapshot)
{
    // Read-only accesses: no mode changes, reset commands or flash writes.
    snapshot->flash_timing = qmi_hw->m[0].timing;
    snapshot->read_format = qmi_hw->m[0].rfmt;
    snapshot->read_command = qmi_hw->m[0].rcmd;
    snapshot->system_clock_control = clocks_hw->clk[clk_sys].ctrl;
    snapshot->system_clock_divider = clocks_hw->clk[clk_sys].div;
}

static void capture_before_sdk_clocks(void)
{
    capture_snapshot(&before_sdk_clocks);
}

static void capture_after_sdk_clocks(void)
{
    capture_snapshot(&after_sdk_clocks);
}

// SDK 2.3.1 initializes clocks at priority "00500". Neither hook prints,
// waits for a peripheral, nor relies on the not-yet-initialized USB console.
PICO_RUNTIME_INIT_FUNC(capture_before_sdk_clocks, "00499");
PICO_RUNTIME_INIT_FUNC(capture_after_sdk_clocks, "00501");

static uint32_t flash_clock_divider(uint32_t timing)
{
    uint32_t encoded = (timing & QMI_M0_TIMING_CLKDIV_BITS) >> QMI_M0_TIMING_CLKDIV_LSB;
    // The register encodes a divider of 256 as zero.
    return encoded == 0 ? 256 : encoded;
}

static const char *lane_width_name(uint32_t encoded)
{
    switch (encoded)
    {
    case 0:
        return "single (1 pin)";
    case 1:
        return "dual (2 pins)";
    case 2:
        return "quad (4 pins)";
    default:
        return "reserved encoding";
    }
}

static void print_snapshot(const char *label, const ClockSnapshot *snapshot)
{
    printf("%s: QMI_TIMING=0x%08lX divider=%lu RFMT=0x%08lX RCMD=0x%08lX\r\n", label,
           (unsigned long)snapshot->flash_timing,
           (unsigned long)flash_clock_divider(snapshot->flash_timing),
           (unsigned long)snapshot->read_format, (unsigned long)snapshot->read_command);
    printf("  SYS_CTRL=0x%08lX SYS_DIV=0x%08lX (raw startup registers)\r\n",
           (unsigned long)snapshot->system_clock_control,
           (unsigned long)snapshot->system_clock_divider);
}

void print_clock_diagnostics(void)
{
    ClockSnapshot current;
    capture_snapshot(&current);

    // clock_get_hz() reports the SDK's bookkeeping. FC0 counts the real clock
    // against clk_ref, whose frequency the SDK has configured. Report both so
    // a software frequency assumption is not mistaken for a measurement.
    uint32_t sdk_system_hz = clock_get_hz(clk_sys);
    uint32_t measured_system_khz = frequency_count_khz(CLOCKS_FC0_SRC_VALUE_CLK_SYS);
    uint32_t divider = flash_clock_divider(current.flash_timing);
    uint32_t estimated_flash_hz = ((uint64_t)measured_system_khz * 1000) / divider;

    printf("CLOCKS: target U6 / QMI memory window 0\r\n");
    printf("System clock, SDK record: %lu Hz\r\n", (unsigned long)sdk_system_hz);
    printf("System clock, hardware counter: %lu kHz (relative to clk_ref)\r\n",
           (unsigned long)measured_system_khz);
    printf("Flash clock divider, running register: %lu\r\n", (unsigned long)divider);
    printf("Flash SCK, calculated while clocking: approximately %lu Hz\r\n",
           (unsigned long)estimated_flash_hz);
    printf("  Calculation is measured system clock / divider; excludes pauses.\r\n");

    uint32_t format = current.read_format;
    uint32_t prefix_width =
        (format & QMI_M0_RFMT_PREFIX_WIDTH_BITS) >> QMI_M0_RFMT_PREFIX_WIDTH_LSB;
    uint32_t address_width = (format & QMI_M0_RFMT_ADDR_WIDTH_BITS) >> QMI_M0_RFMT_ADDR_WIDTH_LSB;
    uint32_t data_width = (format & QMI_M0_RFMT_DATA_WIDTH_BITS) >> QMI_M0_RFMT_DATA_WIDTH_LSB;
    bool has_prefix = (format & QMI_M0_RFMT_PREFIX_LEN_BITS) != 0;

    // "Mode 0" describes clock polarity/phase. Single/dual/quad describe
    // the number of data pins. These are separate aspects of SPI operation.
    printf("SPI clock timing: mode 0 (CPOL=0, CPHA=0), QMI memory-mapped interface\r\n");
    printf("Read command: %s; configured prefix=0x%02lX; prefix lanes=%s\r\n",
           has_prefix ? "prefix enabled" : "no prefix sent (continuous-read format)",
           (unsigned long)(current.read_command & QMI_M0_RCMD_PREFIX_BITS),
           lane_width_name(prefix_width));
    printf("Read address: %s; read data: %s; rate: %s\r\n", lane_width_name(address_width),
           lane_width_name(data_width),
           (format & QMI_M0_RFMT_DTR_BITS) ? "double transfer rate" : "single transfer rate");

    print_snapshot("Before SDK clock init", &before_sdk_clocks);
    print_snapshot("After SDK clock init", &after_sdk_clocks);
    print_snapshot("Now", &current);
    printf("Snapshots do not capture boot-ROM probing or every startup transition.\r\n");
    printf("This command reads configuration; use the AD3 to verify pin timing.\r\n");
}
