/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/*
 * Battery voltage demo: reading the battery voltage in mV, production calibration (single point or two points),
 * and storing the calibration in the flash OTP region.
 *
 * A product needs three battery functions:
 *   wise_asaradc_init();
 *   wise_asaradc_read_battery_mv(&mv);          any time; uses the best calibration available
 *   wise_asaradc_calibrate_battery(actual_mv);  production; once = single point, again = two points
 * plus wise_asaradc_get_battery_cal_data() / wise_asaradc_set_battery_cal_data() to store the calibration and to
 * load it at boot. wise_asaradc_config() is not needed: the battery read sets up the ADC itself. The battery is
 * read with hardware averaging inside the SDK (256 samples per read by default).
 *
 * Every boot:
 *   The last stored calibration block is loaded from OTP. Without one the nominal conversion is used.
 * Any time:
 *   "batt" prints the battery voltage, the method in use and its measured maximum error.
 *   "batt_mon <sec>" prints it periodically. "batt_cmp" converts one raw read with all three methods.
 * Production flow (one time per board):
 *   1. Supply the board with a known voltage and measure it at the battery pin with a meter.
 *   2. "batt_cal <mV>" calibrates at that voltage and appends the calibration block to OTP.
 *      Once: single-point calibration (recommended for low-battery notification).
 *   3. Optional, for two-point calibration: change the supply to a voltage at least 600 mV away
 *      (for example about 2.0 V and 3.0 V), measure it, and run "batt_cal <mV>" again.
 *
 * "batt_info" shows what is stored and in use, "batt_erase" erases the OTP sector to start again.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include "wise.h"
#include "wise_core.h"
#include "wise_tick_api.h"
#include "wise_sys_api.h"
#include "wise_flash_api.h"
#include "util.h"
#include "demo_app_common.h"

#define DEMO_APP_NAME "BATTERY"
#define DEMO_APP_PROMPT "BATT> "

/*
 * Where the calibration lives in the flash OTP region. Choose a location that suits the product.
 * The number of OTP sectors and their size depend on the flash device; "batt_info" prints them.
 * The SDK keeps its own boot information in the OTP region too: a sector that starts with 0x45 0x4D
 * belongs to the SDK and is never written or erased by this demo.
 */
#define DEMO_BATT_OTP_SECTOR 2
#define DEMO_BATT_OTP_OFFSET 0

/*
 * Storage layout: DEMO_BATT_OTP_SLOT_CNT slots of DEMO_BATT_SLOT_LEN bytes from DEMO_BATT_OTP_OFFSET. Every
 * calibration writes the WISE_ASARADC_BATT_CAL_DATA_T block, as it is, into the first blank slot, so a second
 * calibration point needs no erase. At boot the last slot that holds a valid block is loaded.
 *
 * Slot 0 may hold the 8-byte record of earlier versions of this demo (single point only): magic 'B' 'C',
 * cal_mv (LE), cal_raw (LE), checksum, format version 0x01, followed by blank bytes. It is still loaded, as a
 * single-point calibration, when no newer block follows. Calibrations taken by earlier versions used software
 * averaging; the hardware average differs by less than 0.3 code, so they stay valid.
 */
#define DEMO_BATT_SLOT_LEN ((uint32_t)sizeof(WISE_ASARADC_BATT_CAL_DATA_T))
#define DEMO_BATT_OTP_SLOT_CNT 8u

#define DEMO_BATT_OLD_REC_LEN 8
#define DEMO_BATT_OLD_REC_MAGIC0 0x42
#define DEMO_BATT_OLD_REC_MAGIC1 0x43
#define DEMO_BATT_OLD_REC_VERSION 0x01

/* Confirmation words for "batt_erase", in order. */
static const char *const s_erase_keywords[] = {"erase", "otp", "sector"};
#define DEMO_BATT_ERASE_KEYWORD_CNT (sizeof(s_erase_keywords) / sizeof(s_erase_keywords[0]))

/* Content of one storage slot. */
typedef enum {
    DEMO_BATT_SLOT_BLANK = 0, /* nothing stored */
    DEMO_BATT_SLOT_BLOCK,     /* WISE_ASARADC_BATT_CAL_DATA_T, valid or not */
    DEMO_BATT_SLOT_OLD_REC,   /* valid record of an earlier demo version (slot 0 only) */
} DEMO_BATT_SLOT_T;

static uint32_t s_monPeriodSec  = 0;
static uint32_t s_monElapsedSec = 0;
static uint32_t s_monLastTick   = 0;

static const char *_mode_name(WISE_ASARADC_BATT_CAL_MODE_T mode)
{
    switch (mode) {
    case ASARADC_BATT_CAL_2PT:
        return "two-point calibration";
    case ASARADC_BATT_CAL_1PT:
        return "single-point calibration";
    default:
        return "not calibrated, nominal conversion";
    }
}

static uint8_t _old_rec_checksum(const uint8_t *rec)
{
    return (uint8_t)(rec[0] + rec[1] + rec[2] + rec[3] + rec[4] + rec[5] + rec[7]);
}

/* true when the demo may use its OTP sector: it exists, is large enough and is not one of the SDK's own sectors. */
static bool _otp_sector_usable(void)
{
    FLASH_SHAD_RGN_INFO_T info = {0, 0};
    uint8_t head[2]            = {0, 0};

    if ((wise_flash_shadow_get_info(&info) != WISE_SUCCESS) || (DEMO_BATT_OTP_SECTOR >= info.sectorNum) ||
        ((DEMO_BATT_OTP_OFFSET + (DEMO_BATT_OTP_SLOT_CNT * DEMO_BATT_SLOT_LEN)) > info.sectorSize)) {
        return false;
    }
    if (wise_flash_shadow_read(DEMO_BATT_OTP_SECTOR, 0, head, sizeof(head)) != WISE_SUCCESS) {
        return false;
    }

    return !((head[0] == 0x45) && (head[1] == 0x4D));
}

static bool _otp_read_slot(uint32_t slot, uint8_t *buf)
{
    return (wise_flash_shadow_read(DEMO_BATT_OTP_SECTOR, DEMO_BATT_OTP_OFFSET + (slot * DEMO_BATT_SLOT_LEN), buf, DEMO_BATT_SLOT_LEN) ==
            WISE_SUCCESS);
}

static bool _bytes_blank(const uint8_t *buf, uint32_t len)
{
    uint32_t i;

    for (i = 0; i < len; i++) {
        if (buf[i] != 0xFF) {
            return false;
        }
    }

    return true;
}

static DEMO_BATT_SLOT_T _slot_kind(uint32_t slot, const uint8_t *buf)
{
    if (_bytes_blank(buf, DEMO_BATT_SLOT_LEN)) {
        return DEMO_BATT_SLOT_BLANK;
    }
    if ((slot == 0) && (buf[0] == DEMO_BATT_OLD_REC_MAGIC0) && (buf[1] == DEMO_BATT_OLD_REC_MAGIC1) && (buf[7] == DEMO_BATT_OLD_REC_VERSION) &&
        (buf[6] == _old_rec_checksum(buf)) && _bytes_blank(&buf[DEMO_BATT_OLD_REC_LEN], DEMO_BATT_SLOT_LEN - DEMO_BATT_OLD_REC_LEN)) {
        return DEMO_BATT_SLOT_OLD_REC;
    }

    return DEMO_BATT_SLOT_BLOCK;
}

/* Number of used slots: slots are filled in order, so the first blank slot ends the list. */
static bool _otp_used_slots(uint32_t *used)
{
    uint8_t buf[sizeof(WISE_ASARADC_BATT_CAL_DATA_T)];
    uint32_t i;

    for (i = 0; i < DEMO_BATT_OTP_SLOT_CNT; i++) {
        if (!_otp_read_slot(i, buf)) {
            return false;
        }
        if (_slot_kind(i, buf) == DEMO_BATT_SLOT_BLANK) {
            break;
        }
    }
    *used = i;

    return true;
}

/* true when every slot reads back blank (after an erase). */
static bool _otp_all_slots_blank(void)
{
    uint8_t buf[sizeof(WISE_ASARADC_BATT_CAL_DATA_T)];
    uint32_t i;

    for (i = 0; i < DEMO_BATT_OTP_SLOT_CNT; i++) {
        if (!_otp_read_slot(i, buf) || !_bytes_blank(buf, DEMO_BATT_SLOT_LEN)) {
            return false;
        }
    }

    return true;
}

/*
 * Load the newest valid calibration from OTP into the SDK. Returns the slot index, or -1 when nothing valid is
 * stored (the SDK is then left without calibration and uses the nominal conversion).
 */
static int32_t _otp_load_cal(void)
{
    WISE_ASARADC_BATT_CAL_DATA_T data;
    WISE_ASARADC_BATT_CAL_T old;
    uint8_t buf[sizeof(WISE_ASARADC_BATT_CAL_DATA_T)];
    uint32_t used = 0;
    uint32_t i;

    (void)wise_asaradc_clear_battery_cal();
    if (!_otp_sector_usable() || !_otp_used_slots(&used)) {
        return -1;
    }

    for (i = used; i > 0; i--) {
        if (!_otp_read_slot(i - 1, buf)) {
            continue;
        }
        switch (_slot_kind(i - 1, buf)) {
        case DEMO_BATT_SLOT_BLOCK:
            memcpy(&data, buf, sizeof(data));
            if (wise_asaradc_set_battery_cal_data(&data) == WISE_SUCCESS) {
                return (int32_t)(i - 1);
            }
            break;
        case DEMO_BATT_SLOT_OLD_REC:
            old.cal_mv  = (uint16_t)(buf[2] | ((uint16_t)buf[3] << 8));
            old.cal_raw = (uint16_t)(buf[4] | ((uint16_t)buf[5] << 8));
            if (wise_asaradc_set_battery_cal(&old) == WISE_SUCCESS) {
                return (int32_t)(i - 1);
            }
            break;
        default:
            break;
        }
    }

    return -1;
}

/* Result of _otp_save_cal(). */
typedef enum {
    DEMO_BATT_SAVE_OK = 0,      /* written and read back equal */
    DEMO_BATT_SAVE_NOT_WRITTEN, /* nothing was written: sector not usable or no blank slot */
    DEMO_BATT_SAVE_UNKNOWN,     /* the write or the read-back failed: what the slot holds is not known */
} DEMO_BATT_SAVE_T;

/* Append the calibration block to the first blank slot and read it back. */
static DEMO_BATT_SAVE_T _otp_save_cal(const WISE_ASARADC_BATT_CAL_DATA_T *data, uint32_t *slot)
{
    uint8_t buf[sizeof(WISE_ASARADC_BATT_CAL_DATA_T)];
    uint8_t chk[sizeof(WISE_ASARADC_BATT_CAL_DATA_T)];
    uint32_t used = 0;

    if (!_otp_sector_usable() || !_otp_used_slots(&used) || (used >= DEMO_BATT_OTP_SLOT_CNT)) {
        return DEMO_BATT_SAVE_NOT_WRITTEN;
    }

    *slot = used;
    memcpy(buf, data, sizeof(buf));
    if (wise_flash_shadow_write(DEMO_BATT_OTP_SECTOR, DEMO_BATT_OTP_OFFSET + (used * DEMO_BATT_SLOT_LEN), buf, DEMO_BATT_SLOT_LEN) != WISE_SUCCESS) {
        return DEMO_BATT_SAVE_UNKNOWN;
    }
    if (!_otp_read_slot(used, chk) || (memcmp(buf, chk, sizeof(buf)) != 0)) {
        return DEMO_BATT_SAVE_UNKNOWN;
    }

    return DEMO_BATT_SAVE_OK;
}

/* Parse a decimal number; the whole string must be a number. */
static bool _parse_u32(const char *str, uint32_t *value)
{
    char *end = NULL;

    errno  = 0;
    *value = strtoul(str, &end, 10);

    return ((errno == 0) && (end != str) && (*end == '\0') && (str[0] >= '0') && (str[0] <= '9'));
}

/* The basic use: one call, the SDK picks the conversion. */
static void _print_battery(void)
{
    uint16_t mv = 0;

    if (wise_asaradc_read_battery_mv(&mv) == WISE_SUCCESS) {
        debug_print("battery: %u mV (%s, measured max error %u mV)\n", mv, _mode_name(wise_asaradc_get_battery_cal_mode()),
                    wise_asaradc_get_battery_accuracy_mv());
    } else {
        debug_print("battery: read failed\n");
    }
}

static void _print_cal_in_use(void)
{
    WISE_ASARADC_BATT_CAL_T cal1  = {0, 0};
    WISE_ASARADC_BATT_CAL2_T cal2 = {0, 0, 0, 0};

    debug_print("calibration in use: %s, measured max error %u mV\n", _mode_name(wise_asaradc_get_battery_cal_mode()),
                wise_asaradc_get_battery_accuracy_mv());
    if (wise_asaradc_get_battery_cal_2pt(&cal2) == WISE_SUCCESS) {
        debug_print("  two points: %u mV = raw %u, %u mV = raw %u\n", cal2.lo_mv, cal2.lo_raw, cal2.hi_mv, cal2.hi_raw);
    }
    if (wise_asaradc_get_battery_cal(&cal1) == WISE_SUCCESS) {
        debug_print("  single point: %u mV = raw %u\n", cal1.cal_mv, cal1.cal_raw);
    }
}

static int cmd_batt(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    _print_battery();

    return 0;
}
SHELL_CMD_AUTO(batt, cmd_batt, "read the battery voltage once");

/*
 * For comparison only: one raw read converted with all three methods, using the formulas documented in
 * wise_sys_api.h. A product only calls wise_asaradc_read_battery_mv().
 */
static int cmd_batt_cmp(int argc, char **argv)
{
    WISE_ASARADC_BATT_CAL_T cal1  = {0, 0};
    WISE_ASARADC_BATT_CAL2_T cal2 = {0, 0, 0, 0};
    uint16_t raw                  = 0;
    uint16_t mv                   = 0;
    int32_t num;
    int32_t den;
    int32_t val;

    (void)argc;
    (void)argv;

    if (wise_asaradc_read_battery_raw(&raw) != WISE_SUCCESS) {
        debug_print("battery: read failed\n");
        return -1;
    }

    debug_print("raw %u (hardware average of 256 samples)\n", raw);
    debug_print("  none        : %lu mV (nominal: raw * 1600 * 33 / (4096 * 15))\n",
                (unsigned long)((((uint32_t)raw * 1600u * 33u) + ((4096u * 15u) / 2u)) / (4096u * 15u)));

    if (wise_asaradc_get_battery_cal(&cal1) == WISE_SUCCESS) {
        debug_print("  single point: %lu mV\n", (unsigned long)((((uint32_t)raw * cal1.cal_mv) + (cal1.cal_raw / 2u)) / cal1.cal_raw));
    } else {
        debug_print("  single point: not calibrated\n");
    }

    if (wise_asaradc_get_battery_cal_2pt(&cal2) == WISE_SUCCESS) {
        num = ((int32_t)raw - cal2.lo_raw) * ((int32_t)cal2.hi_mv - cal2.lo_mv);
        den = (int32_t)cal2.hi_raw - cal2.lo_raw;
        val = (int32_t)cal2.lo_mv + ((num >= 0) ? ((num + (den / 2)) / den) : -(((-num) + (den / 2)) / den));
        debug_print("  two points  : %ld mV\n", (long)((val < 0) ? 0 : val));
    } else {
        debug_print("  two points  : not calibrated\n");
    }

    /* The SDK conversion, from a new read. */
    if (wise_asaradc_read_battery_mv(&mv) == WISE_SUCCESS) {
        debug_print("read_battery_mv: %u mV (%s)\n", mv, _mode_name(wise_asaradc_get_battery_cal_mode()));
    }

    return 0;
}
SHELL_CMD_AUTO(batt_cmp, cmd_batt_cmp, "convert one battery read with all three methods");

static int cmd_batt_mon(int argc, char **argv)
{
    uint32_t sec = 0;

    if ((argc != 2) || !_parse_u32(argv[1], &sec) || (sec > 3600)) {
        debug_print("Usage: batt_mon <period_sec>   0 = off, max 3600\n");
        return -1;
    }

    s_monPeriodSec  = sec;
    s_monElapsedSec = 0;
    s_monLastTick   = wise_tick_get_counter();
    debug_print("battery monitor %s\n", (sec != 0) ? "on" : "off");

    return 0;
}
SHELL_CMD_AUTO(batt_mon, cmd_batt_mon, "print the battery voltage every N seconds");

static int cmd_batt_cal(int argc, char **argv)
{
    WISE_ASARADC_BATT_CAL_DATA_T prev;
    WISE_ASARADC_BATT_CAL_DATA_T data;
    WISE_ASARADC_BATT_CAL_MODE_T before;
    WISE_ASARADC_BATT_CAL_MODE_T after;
    DEMO_BATT_SAVE_T save;
    bool havePrev  = false;
    uint32_t used  = 0;
    uint32_t slot  = 0;
    uint32_t meter = 0;

    if ((argc != 2) || !_parse_u32(argv[1], &meter) || (meter < ASARADC_BATT_CAL_MV_MIN) || (meter > ASARADC_BATT_MV_MAX)) {
        debug_print("Usage: batt_cal <meter_mV>   %u..%u, the voltage measured at the battery pin\n", ASARADC_BATT_CAL_MV_MIN, ASARADC_BATT_MV_MAX);
        debug_print("  first call: single point; again at a voltage at least %u mV away: two points\n", ASARADC_BATT_CAL_2PT_GAP_MIN_MV);
        return -1;
    }

    /* Check the OTP location before measuring, so a board that cannot be stored is reported at once. */
    if (!_otp_sector_usable() || !_otp_used_slots(&used)) {
        debug_print("FAIL: OTP sector %d is not available\n", DEMO_BATT_OTP_SECTOR);
        return -1;
    }
    if (used >= DEMO_BATT_OTP_SLOT_CNT) {
        debug_print("FAIL: all %u OTP slots are used, run batt_erase first\n", DEMO_BATT_OTP_SLOT_CNT);
        return -1;
    }

    before   = wise_asaradc_get_battery_cal_mode();
    havePrev = (wise_asaradc_get_battery_cal_data(&prev) == WISE_SUCCESS);

    /* The SDK measures, checks the measurement and updates the calibration in RAM. */
    if (wise_asaradc_calibrate_battery((uint16_t)meter) != WISE_SUCCESS) {
        debug_print("FAIL: calibration at %lu mV rejected, nothing changed. Check that the supply is stable and the meter value\n",
                    (unsigned long)meter);
        debug_print("      is right; with two points stored, the new point must keep them %u mV apart\n", ASARADC_BATT_CAL_2PT_GAP_MIN_MV);
        return -1;
    }
    after = wise_asaradc_get_battery_cal_mode();

    save = DEMO_BATT_SAVE_NOT_WRITTEN;
    if (wise_asaradc_get_battery_cal_data(&data) == WISE_SUCCESS) {
        save = _otp_save_cal(&data, &slot);
    }
    if (save != DEMO_BATT_SAVE_OK) {
        /* The SDK goes back to the calibration it had before this command. */
        if (havePrev) {
            (void)wise_asaradc_set_battery_cal_data(&prev);
        } else {
            (void)wise_asaradc_clear_battery_cal();
        }
        if (save == DEMO_BATT_SAVE_UNKNOWN) {
            debug_print("FAIL: OTP write or read-back of slot %lu failed, the OTP state is unknown.\n", (unsigned long)slot);
            debug_print("      The calibration in use is the one before this command. Check with batt_info, and reboot to see what is loaded.\n");
        } else {
            debug_print("FAIL: nothing written to OTP, the calibration in use is the one before this command\n");
        }
        return -1;
    }

    if ((before == ASARADC_BATT_CAL_1PT) && (after == ASARADC_BATT_CAL_1PT)) {
        debug_print("PASS: single point replaced (less than %u mV from the previous one), stored in slot %lu\n", ASARADC_BATT_CAL_2PT_GAP_MIN_MV,
                    (unsigned long)slot);
    } else {
        debug_print("PASS: %s stored in slot %lu\n", _mode_name(after), (unsigned long)slot);
    }
    _print_cal_in_use();
    if (after == ASARADC_BATT_CAL_1PT) {
        debug_print("for two points: apply a voltage at least %u mV away, measure it and run batt_cal again\n", ASARADC_BATT_CAL_2PT_GAP_MIN_MV);
    }
    _print_battery();

    return 0;
}
SHELL_CMD_AUTO(batt_cal, cmd_batt_cal, "calibrate with the meter value in mV and store it in OTP");

static int cmd_batt_info(int argc, char **argv)
{
    FLASH_SHAD_RGN_INFO_T info = {0, 0};
    uint8_t buf[sizeof(WISE_ASARADC_BATT_CAL_DATA_T)];
    uint32_t used = 0;
    uint32_t i;
    uint32_t j;

    (void)argc;
    (void)argv;

    (void)wise_flash_shadow_get_info(&info);
    debug_print("OTP region: %lu sectors of %lu bytes, demo uses sector %d offset %d, %u slots of %lu bytes\n", (unsigned long)info.sectorNum,
                (unsigned long)info.sectorSize, DEMO_BATT_OTP_SECTOR, DEMO_BATT_OTP_OFFSET, DEMO_BATT_OTP_SLOT_CNT,
                (unsigned long)DEMO_BATT_SLOT_LEN);

    if (!_otp_sector_usable() || !_otp_used_slots(&used)) {
        debug_print("OTP: sector not available\n");
    } else if (used == 0) {
        debug_print("OTP: blank\n");
    } else {
        for (i = 0; i < used; i++) {
            if (!_otp_read_slot(i, buf)) {
                continue;
            }
            debug_print("slot %lu:", (unsigned long)i);
            for (j = 0; j < DEMO_BATT_SLOT_LEN; j++) {
                debug_print(" %02X", buf[j]);
            }
            debug_print("%s\n", (_slot_kind(i, buf) == DEMO_BATT_SLOT_OLD_REC) ? " (single-point record of an earlier version)" : "");
        }
        debug_print("%lu of %u slots used\n", (unsigned long)used, DEMO_BATT_OTP_SLOT_CNT);
    }

    _print_cal_in_use();

    return 0;
}
SHELL_CMD_AUTO(batt_info, cmd_batt_info, "show the stored and the active calibration");

static int cmd_batt_erase(int argc, char **argv)
{
    uint32_t i;

    if (argc != (int)(DEMO_BATT_ERASE_KEYWORD_CNT + 1)) {
        goto print_usage;
    }
    for (i = 0; i < DEMO_BATT_ERASE_KEYWORD_CNT; i++) {
        if (strcmp(argv[i + 1], s_erase_keywords[i]) != 0) {
            goto print_usage;
        }
    }

    if (!_otp_sector_usable()) {
        debug_print("FAIL: OTP sector %d is not available\n", DEMO_BATT_OTP_SECTOR);
        return -1;
    }
    if ((wise_flash_shadow_sector_erase(DEMO_BATT_OTP_SECTOR) != WISE_SUCCESS) || !_otp_all_slots_blank()) {
        debug_print("FAIL: OTP sector erase failed\n");
        return -1;
    }

    (void)wise_asaradc_clear_battery_cal();
    debug_print("OTP sector %d erased, calibration cleared (nominal conversion in use)\n", DEMO_BATT_OTP_SECTOR);

    return 0;

print_usage:
    debug_print("Usage: batt_erase erase otp sector\n");
    debug_print("WARNING!! This erases the whole OTP sector %d, not only the calibration.\n", DEMO_BATT_OTP_SECTOR);
    return -1;
}
SHELL_CMD_AUTO(batt_erase, cmd_batt_erase, "erase the OTP sector that holds the calibration");

static void _battery_init(void)
{
    int32_t slot;

    /* The battery functions need no wise_asaradc_config(): the battery read sets up the ADC itself. */
    wise_asaradc_init();

    if (!_otp_sector_usable()) {
        debug_print("battery calibration: OTP sector %d cannot be used, change DEMO_BATT_OTP_SECTOR\n", DEMO_BATT_OTP_SECTOR);
    }
    slot = _otp_load_cal();
    if (slot >= 0) {
        debug_print("battery calibration loaded from slot %ld\n", (long)slot);
    } else {
        debug_print("battery not calibrated, nominal conversion in use; calibrate with: batt_cal <meter_mV>\n");
    }
    _print_cal_in_use();
}

void main(void)
{
    uint32_t now;

    demo_app_common_init(DEMO_APP_NAME);
    app_shell_init(DEMO_APP_PROMPT);

    _battery_init();

    while (1) {
        wise_main_proc();

        /*
         * Count whole seconds: the tick counter wraps too early to time a long period directly. If the loop
         * was held up for two seconds or more, restart from now instead of catching up.
         */
        now = wise_tick_get_counter();
        if ((s_monPeriodSec != 0) && ((uint32_t)(now - s_monLastTick) >= MS_TO_CLK(1000))) {
            s_monLastTick = ((uint32_t)(now - s_monLastTick) >= MS_TO_CLK(2000)) ? now : (s_monLastTick + MS_TO_CLK(1000));
            s_monElapsedSec++;
            if (s_monElapsedSec >= s_monPeriodSec) {
                s_monElapsedSec = 0;
                _print_battery();
            }
        }
    }
}
