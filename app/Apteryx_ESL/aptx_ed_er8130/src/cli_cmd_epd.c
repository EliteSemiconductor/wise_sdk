/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/*
 * EPD middleware test command for the ER8130 ED.
 *
 * Ported from app/rf_packet_format/src/shell_cmd_epd.c (wise_shell) to the
 * wise_cli command format. Built whenever the board file selected by
 * BOARD_CONFIG_FILE names a panel (EPD_PANEL defined and not
 * WISE_EPD_PANEL_NONE); a real panel's pins come from the same file (EPD_*
 * macros), the driver from middleware/wise_epd. The virtual panel
 * (WISE_EPD_PANEL_VIRTUAL_BW_128X80, e.g. on the EVK) needs no pins and draws
 * the frame as text on the console UART. Without a panel this file compiles
 * to nothing and the "epd" command is not in the CLI table.
 *
 *   epd init              select driver + wiring (done automatically on first use)
 *   epd info              panel properties and pins
 *   epd pattern [0-4]     0: test (default; border, black/red(/yellow) bands, checkerboard)
 *                         1: black, 2: white, 3: yellow, 4: red (solid frame)
 *   epd loop <n>          show pattern / white alternately n times, report failures
 *
 * Stored images (protocol/apteryx/application/ESL_ED/esl_ed_image_store):
 *   img list              slots, their headers and whether the bytes match the CRC
 *   img show <idx>        read slot idx into the frame buffer and display it
 *   img erase <idx>|all   erase slot(s)
 *   img gen <idx> [0-5]   draw a pattern into slot idx (no panel refresh); "img gen all" fills
 *                         slots 0-3 with test / black / white / stripes
 */

#include "wise.h"                /* es_platform_components.h -> BOARD_CONFIG_FILE: EPD_PANEL, EPD_* */
#include "wise_epd_drivers.h"    /* WISE_EPD_PANEL_NONE and the selected panel's driver */

#if defined(EPD_PANEL) && (EPD_PANEL != WISE_EPD_PANEL_NONE)

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cli.h"
#include "wise_epd_api.h"
#include "apteryx.h"
#include "application/ESL_ED/esl_ed_image_store.h"

#if WISE_EPD_PANEL_NEEDS_WIRING
#if !defined(EPD_SPI_INTF) || !defined(EPD_BUSY_PIN)
#error "EPD_PANEL is set but the EPD_* pin macros are missing from BOARD_CONFIG_FILE"
#endif

static const WISE_EPD_CFG_T epdTestCfg = {
    .spi_channel      = EPD_SPI_INTF,
    .spi_clock        = E_SPI_CLOCK_SEL_1M, /* same clock as the original panel driver code */
    .sclk_pin         = EPD_SPI_SCLK_PIN,
    .mosi_pin         = EPD_SPI_SDA_PIN,
    .cs_pin           = EPD_SPI_CS_PIN,
    .dc_pin           = EPD_CMD_PIN,
    .rst_pin          = EPD_RESET_PIN,
    .busy_pin         = EPD_BUSY_PIN,
    .pwr_pin          = EPD_POWER_PIN,
    .pwr_active_level = GPIO_LOW,
};
#define EPD_TEST_CFG (&epdTestCfg)
#else
#define EPD_TEST_CFG NULL /* virtual panel: no wiring */
#endif

static uint8_t epdFrame[WISE_EPD_PANEL_FRAME_BYTES];
static WISE_EPD_INFO_T epdInfo; /* properties of the selected panel */
static bool epdInited = false;

static void _epd_pixel(uint16_t x, uint16_t y, WISE_EPD_COLOR_T color)
{
    uint8_t *row = &epdFrame[(uint32_t)y * epdInfo.row_bytes];

    if (epdInfo.format == WISE_EPD_FMT_1BPP_BW) {
        uint8_t mask = (uint8_t)(0x80 >> (x % 8)); /* 1 bpp: 1 = white, 0 = black */

        if (color == WISE_EPD_COLOR_WHITE) {
            row[x / 8] |= mask;
        } else {
            row[x / 8] &= (uint8_t)~mask;
        }
    } else {
        uint8_t *byte = &row[x / 4];
        uint8_t shift = (uint8_t)(6 - 2 * (x % 4));

        *byte = (uint8_t)((*byte & ~(0x3 << shift)) | ((uint8_t)color << shift));
    }
}

static void _epd_rect(uint16_t x0, uint16_t y0, uint16_t w, uint16_t h, WISE_EPD_COLOR_T color)
{
    uint16_t x, y;

    for (y = y0; y < y0 + h; y++) {
        for (x = x0; x < x0 + w; x++) {
            _epd_pixel(x, y, color);
        }
    }
}

/* Patterns for "epd pattern <0-4>" (value = enum); solid colours go through the frame buffer
 * (wise_epd_display), the same path as a real image. */
typedef enum {
    EPD_PAT_TEST = 0, /* border, black/red(/yellow) bands, checkerboard */
    EPD_PAT_BLACK,
    EPD_PAT_WHITE,
    EPD_PAT_YELLOW,
    EPD_PAT_RED,
    EPD_PAT_STRIPES,  /* 16-row bands cycling through the panel's colours */
    EPD_PAT_NUM,
} EPD_TEST_PATTERN_T;

static const char *const epdPatternNames[EPD_PAT_NUM] = {"test", "black", "white", "yellow", "red", "stripes"};

/* Fill the whole frame with one colour (2 bpp: replicate into all 4 pixels). */
static void _epd_draw_solid(WISE_EPD_COLOR_T color)
{
    uint8_t fill;

    if (epdInfo.format == WISE_EPD_FMT_1BPP_BW) {
        fill = (color == WISE_EPD_COLOR_WHITE) ? 0xFF : 0x00;
    } else {
        fill = (uint8_t)(color * 0x55);
    }
    memset(epdFrame, fill, (uint32_t)epdInfo.row_bytes * epdInfo.height);
}

static void _epd_draw_test_pattern(void)
{
    static const WISE_EPD_COLOR_T bands[] = {WISE_EPD_COLOR_BLACK, WISE_EPD_COLOR_RED, WISE_EPD_COLOR_YELLOW};
    const uint16_t w      = epdInfo.width;
    const uint16_t h      = epdInfo.height;
    /* one band per colour the panel has besides white: black, red, yellow */
    const uint16_t nBands = (epdInfo.format == WISE_EPD_FMT_2BPP_BWRY) ? 3 :
                            (epdInfo.format == WISE_EPD_FMT_2BPP_BWR)  ? 2 : 1;
    /* bands and the checkerboard share the inner area equally, 8 px apart */
    const uint16_t bandH  = (h - 24 - nBands * 8) / (nBands + 1);
    uint16_t i, x, y;

    _epd_draw_solid(WISE_EPD_COLOR_WHITE);

    _epd_rect(0, 0, w, 4, WISE_EPD_COLOR_BLACK);
    _epd_rect(0, h - 4, w, 4, WISE_EPD_COLOR_BLACK);
    _epd_rect(0, 0, 4, h, WISE_EPD_COLOR_BLACK);
    _epd_rect(w - 4, 0, 4, h, WISE_EPD_COLOR_BLACK);

    for (i = 0; i < nBands; i++) {
        _epd_rect(12, 12 + i * (bandH + 8), w - 24, bandH, bands[i]);
    }

    for (y = 12 + nBands * (bandH + 8); y < h - 12; y++) {
        for (x = 12; x < w - 12; x++) {
            if (((x / 8) + (y / 8)) % 2) {
                _epd_pixel(x, y, WISE_EPD_COLOR_BLACK);
            }
        }
    }
}

/* Horizontal 16-row bands: black, white, red, yellow as far as the panel has them. */
static void _epd_draw_stripes(void)
{
    static const WISE_EPD_COLOR_T cycle[] = {WISE_EPD_COLOR_BLACK, WISE_EPD_COLOR_WHITE, WISE_EPD_COLOR_RED,
                                             WISE_EPD_COLOR_YELLOW};
    const uint16_t nColours = (epdInfo.format == WISE_EPD_FMT_2BPP_BWRY) ? 4 :
                              (epdInfo.format == WISE_EPD_FMT_2BPP_BWR)  ? 3 : 2;
    uint16_t y;

    for (y = 0; y < epdInfo.height; y += 16) {
        uint16_t h = (epdInfo.height - y < 16) ? (epdInfo.height - y) : 16;
        _epd_rect(0, y, epdInfo.width, h, cycle[(y / 16) % nColours]);
    }
}

/* Draw a pattern into epdFrame (no panel access). */
static void _epd_draw_pattern(EPD_TEST_PATTERN_T pattern)
{
    switch (pattern) {
    case EPD_PAT_BLACK:
        _epd_draw_solid(WISE_EPD_COLOR_BLACK);
        break;
    case EPD_PAT_WHITE:
        _epd_draw_solid(WISE_EPD_COLOR_WHITE);
        break;
    case EPD_PAT_YELLOW:
        _epd_draw_solid(WISE_EPD_COLOR_YELLOW);
        break;
    case EPD_PAT_RED:
        _epd_draw_solid(WISE_EPD_COLOR_RED);
        break;
    case EPD_PAT_STRIPES:
        _epd_draw_stripes();
        break;
    case EPD_PAT_TEST:
    default:
        _epd_draw_test_pattern();
        break;
    }
}

static WISE_STATUS _epd_ensure_init(void)
{
    WISE_STATUS status;

    if (epdInited) {
        return WISE_SUCCESS;
    }
    status = wise_epd_init(&WISE_EPD_PANEL_DRIVER, EPD_TEST_CFG);
    if (status == WISE_SUCCESS) {
        status = wise_epd_get_info(&epdInfo);
    }
    if (status == WISE_SUCCESS) {
        epdInited = true;
    } else {
        CLI_PRINTF("wise_epd_init failed: %ld\n", (long)status);
    }
    return status;
}

static WISE_STATUS _epd_show_pattern(EPD_TEST_PATTERN_T pattern)
{
    const WISE_EPD_IMAGE_T img = {
        .width  = epdInfo.width,
        .height = epdInfo.height,
        .format = epdInfo.format,
        .stride = epdInfo.row_bytes,
        .data   = epdFrame,
    };

    _epd_draw_pattern(pattern);
    return wise_epd_display(&img);
}

static void _epd_init_cmd(void)
{
    WISE_STATUS status;

    epdInited = false;
    status    = _epd_ensure_init();
    CLI_PRINTF("epd init: %ld\n", (long)status);
}

static void _epd_info_cmd(void)
{
    if (_epd_ensure_init() != WISE_SUCCESS) {
        return;
    }
    CLI_PRINTF("panel %s: %ux%u fmt %d, %u bytes/row\n", epdInfo.name, epdInfo.width, epdInfo.height, epdInfo.format,
               epdInfo.row_bytes);
#if WISE_EPD_PANEL_NEEDS_WIRING
    CLI_PRINTF("SPI%u sclk=%u mosi=%u cs=%u dc=%u rst=%u busy=%u pwr=%u\n", epdTestCfg.spi_channel,
               epdTestCfg.sclk_pin, epdTestCfg.mosi_pin, epdTestCfg.cs_pin, epdTestCfg.dc_pin, epdTestCfg.rst_pin,
               epdTestCfg.busy_pin, epdTestCfg.pwr_pin);
#else
    CLI_PRINTF("virtual panel: no wiring, frames are printed on the console UART\n");
#endif
}

/* arg: optional pattern number as text, NULL = default pattern */
static void _epd_pattern_cmd(const char *arg)
{
    unsigned long pattern = EPD_PAT_TEST;
    char *end;
    WISE_STATUS status;

    if (arg) {
        pattern = strtoul(arg, &end, 10);
        if ((end == arg) || (*end != '\0')) {
            pattern = EPD_PAT_NUM; /* not a number */
        }
    }
    if (pattern >= EPD_PAT_NUM) {
        CLI_PRINTF("usage: epd pattern [0-5]\n");
        CLI_PRINTF("  0: test (default), 1: black, 2: white, 3: yellow, 4: red, 5: stripes\n");
        return;
    }
    if (_epd_ensure_init() != WISE_SUCCESS) {
        return;
    }
    if ((pattern == EPD_PAT_YELLOW) && (epdInfo.format != WISE_EPD_FMT_2BPP_BWRY)) {
        CLI_PRINTF("panel %s has no yellow\n", epdInfo.name);
        return;
    }
    if ((pattern == EPD_PAT_RED) && (epdInfo.format == WISE_EPD_FMT_1BPP_BW)) {
        CLI_PRINTF("panel %s has no red\n", epdInfo.name);
        return;
    }
    CLI_PRINTF("refreshing...\n");
    status = _epd_show_pattern((EPD_TEST_PATTERN_T)pattern);
    CLI_PRINTF("epd pattern %lu (%s): %ld\n", pattern, epdPatternNames[pattern], (long)status);
}

static void _epd_loop_cmd(const char *arg)
{
    uint32_t count, i, fail = 0;
    char *end;

    count = arg ? strtoul(arg, &end, 10) : 0;
    if (!arg || (end == arg) || (*end != '\0') || (count == 0)) {
        CLI_PRINTF("usage: epd loop <count>\n");
        return;
    }
    if (_epd_ensure_init() != WISE_SUCCESS) {
        return;
    }

    for (i = 0; i < count; i++) {
        WISE_STATUS status = _epd_show_pattern((i % 2) ? EPD_PAT_WHITE : EPD_PAT_TEST);

        if (status != WISE_SUCCESS) {
            fail++;
        }
        CLI_PRINTF("[%lu/%lu] %s: %ld\n", (unsigned long)(i + 1), (unsigned long)count, (i % 2) ? "white" : "pattern",
                   (long)status);
    }
    CLI_PRINTF("epd loop done, %lu failed\n", (unsigned long)fail);
}

/* ESL image store -> panel: the store calls this (esl_img_store_set_display_cb)
 * when a transfer asked for a refresh; "img show" uses it too. */
int32_t epd_show_stored_image(uint8_t index)
{
    ESL_IMG_INFO_T info;
    WISE_EPD_IMAGE_T img;

    if (APTX_NO_ERR != esl_img_store_get_info(index, &info) || !info.valid) {
        CLI_PRINTF("img: slot %u holds no image\n", index);
        return APTX_ERR;
    }
    if (_epd_ensure_init() != WISE_SUCCESS) {
        return APTX_ERR;
    }
    if ((info.width != epdInfo.width) || (info.height != epdInfo.height) || (info.format != epdInfo.format) ||
        (info.compress != 0) || (info.dataLen != (uint32_t)epdInfo.row_bytes * epdInfo.height) ||
        (info.dataLen > sizeof(epdFrame))) {
        CLI_PRINTF("img: slot %u is %ux%u fmt %u comp %u %lu bytes, panel wants %ux%u fmt %u %lu bytes\n", index,
                   info.width, info.height, info.format, info.compress, (unsigned long)info.dataLen,
                   epdInfo.width, epdInfo.height, epdInfo.format,
                   (unsigned long)epdInfo.row_bytes * epdInfo.height);
        return APTX_ERR;
    }
    if (APTX_NO_ERR != esl_img_store_read(index, 0, epdFrame, info.dataLen)) {
        CLI_PRINTF("img: read of slot %u failed\n", index);
        return APTX_ERR;
    }

    img.width  = epdInfo.width;
    img.height = epdInfo.height;
    img.format = epdInfo.format;
    img.stride = epdInfo.row_bytes;
    img.data   = epdFrame;
    if (wise_epd_display(&img) != WISE_SUCCESS) {
        CLI_PRINTF("img: wise_epd_display failed\n");
        return APTX_ERR;
    }
    return APTX_NO_ERR;
}

static void _img_list_cmd(void)
{
    uint8_t n = esl_img_store_count();
    uint8_t i;

    if (n == 0) {
        CLI_PRINTF("img: store disabled (no panel or no storage area)\n");
        return;
    }
    CLI_PRINTF("%u slots of %lu bytes, image %lu bytes\n", n, (unsigned long)esl_img_store_slot_size(),
               (unsigned long)esl_img_store_image_bytes());
    CLI_PRINTF("Idx  Offset    Fmt  WxH        Bytes  CRC   Check  Seq\n");
    for (i = 0; i < n; i++) {
        ESL_IMG_INFO_T info;

        esl_img_store_get_info(i, &info);
        if (!info.valid) {
            CLI_PRINTF("%-3u  %08lx  -    (empty)\n", i, (unsigned long)info.offset);
            continue;
        }
        CLI_PRINTF("%-3u  %08lx  %-3u  %3ux%-4u  %6lu  %04x  %-5s  %lu\n", i, (unsigned long)info.offset, info.format,
                   info.width, info.height, (unsigned long)info.dataLen, info.dataCrc,
                   (APTX_NO_ERR == esl_img_store_verify(i)) ? "ok" : "BAD", (unsigned long)info.seq);
    }
}

/* Draw `pattern` and store it in slot `index` through the same begin/write/finish
 * path a radio transfer uses (one write of the whole frame). Nothing is shown. */
static int32_t _img_gen_one(uint8_t index, EPD_TEST_PATTERN_T pattern)
{
    uint32_t bytes = (uint32_t)epdInfo.row_bytes * epdInfo.height;

    if ((pattern == EPD_PAT_YELLOW) && (epdInfo.format != WISE_EPD_FMT_2BPP_BWRY)) {
        CLI_PRINTF("img gen: panel %s has no yellow\n", epdInfo.name);
        return APTX_ERR;
    }
    if ((pattern == EPD_PAT_RED) && (epdInfo.format == WISE_EPD_FMT_1BPP_BW)) {
        CLI_PRINTF("img gen: panel %s has no red\n", epdInfo.name);
        return APTX_ERR;
    }
    uint32_t eraseMs = 0, programMs = 0;

    _epd_draw_pattern(pattern);
    /* same path as a radio transfer: collect in RAM, then commit; here the
     * network is not running, so the commit (which stalls the CPU) is immediate */
    if ((APTX_NO_ERR != esl_img_store_begin(index, (uint8_t)epdInfo.format, epdInfo.width, epdInfo.height, 0, 0, bytes)) ||
        (APTX_NO_ERR != esl_img_store_write(index, 0, epdFrame, bytes)) ||
        (APTX_NO_ERR != esl_img_store_finish(index, 0))) {
        CLI_PRINTF("img gen: staging %s for slot %u failed\n", epdPatternNames[pattern], index);
        return APTX_ERR;
    }
    if (APTX_NO_ERR != esl_img_store_commit_pending(&eraseMs, &programMs)) {
        CLI_PRINTF("img gen: writing slot %u failed\n", index);
        return APTX_ERR;
    }
    CLI_PRINTF("img gen: slot %u <- %s (%lu bytes): erase %lu ms, program %lu ms\n", index, epdPatternNames[pattern],
               (unsigned long)bytes, (unsigned long)eraseMs, (unsigned long)programMs);
    return APTX_NO_ERR;
}

static void _img_gen_cmd(const char *idxArg, const char *patArg)
{
    /* the four patterns "img gen all" writes to slots 0..3; they differ on every panel type */
    static const EPD_TEST_PATTERN_T four[4] = {EPD_PAT_TEST, EPD_PAT_BLACK, EPD_PAT_WHITE, EPD_PAT_STRIPES};
    uint8_t n = esl_img_store_count();

    if (n == 0) {
        CLI_PRINTF("img: store disabled (no panel or no storage area)\n");
        return;
    }
    if (_epd_ensure_init() != WISE_SUCCESS) {
        return;
    }
    if (0 == strcmp(idxArg, "all")) {
        uint8_t i, count = (n < 4) ? n : 4;
        for (i = 0; i < count; i++) {
            _img_gen_one(i, four[i]);
        }
        return;
    } else {
        char *end;
        unsigned long idx = strtoul(idxArg, &end, 10);
        unsigned long pattern = (idx < 4) ? four[idx] : EPD_PAT_TEST;

        if ((end == idxArg) || (*end != '\0') || (idx >= n)) {
            CLI_PRINTF("img gen: slot must be 0..%u\n", n - 1);
            return;
        }
        if (patArg) {
            pattern = strtoul(patArg, &end, 10);
            if ((end == patArg) || (*end != '\0') || (pattern >= EPD_PAT_NUM)) {
                CLI_PRINTF("img gen: pattern 0 test, 1 black, 2 white, 3 yellow, 4 red, 5 stripes\n");
                return;
            }
        }
        _img_gen_one((uint8_t)idx, (EPD_TEST_PATTERN_T)pattern);
    }
}

void command_img(struct command_format *format)
{
    const char *sub = (format->paramNum >= 1) ? (const char *)format->params[0] : "";
    const char *arg = (format->paramNum >= 2) ? (const char *)format->params[1] : NULL;

    if ((0 == strcmp(sub, "list")) && (format->paramNum == 1)) {
        _img_list_cmd();
    } else if ((0 == strcmp(sub, "show")) && (format->paramNum == 2)) {
        uint8_t idx = (uint8_t)atoi(arg);
        if (APTX_NO_ERR == epd_show_stored_image(idx)) {
            CLI_PRINTF("img: slot %u shown\n", idx);
        }
    } else if ((0 == strcmp(sub, "gen")) && ((format->paramNum == 2) || (format->paramNum == 3))) {
        _img_gen_cmd(arg, (format->paramNum == 3) ? (const char *)format->params[2] : NULL);
    } else if ((0 == strcmp(sub, "erase")) && (format->paramNum == 2)) {
        if (0 == strcmp(arg, "all")) {
            uint8_t i, n = esl_img_store_count();
            for (i = 0; i < n; i++) {
                esl_img_store_erase(i);
            }
            CLI_PRINTF("img: %u slot(s) erased\n", n);
        } else {
            uint8_t idx = (uint8_t)atoi(arg);
            CLI_PRINTF("img: slot %u %s\n", idx, (APTX_NO_ERR == esl_img_store_erase(idx)) ? "erased" : "not erased");
        }
    } else {
        CLI_PRINTF("Usage:\n");
        CLI_PRINTF("   img list             stored images\n");
        CLI_PRINTF("   img show <idx>       display slot idx on the panel\n");
        CLI_PRINTF("   img erase <idx>|all  erase slot(s)\n");
        CLI_PRINTF("   img gen <idx> [0-5]  store a pattern in slot idx (default: test/black/white/stripes by idx)\n");
        CLI_PRINTF("   img gen all          slots 0-3 <- test, black, white, stripes\n");
    }
}

void command_epd(struct command_format *format)
{
    const char *sub = (format->paramNum >= 1) ? (const char *)format->params[0] : "";
    const char *arg = (format->paramNum >= 2) ? (const char *)format->params[1] : NULL;

    if ((0 == strcmp(sub, "init")) && (format->paramNum == 1)) {
        _epd_init_cmd();
    } else if ((0 == strcmp(sub, "info")) && (format->paramNum == 1)) {
        _epd_info_cmd();
    } else if ((0 == strcmp(sub, "pattern")) && (format->paramNum <= 2)) {
        _epd_pattern_cmd(arg);
    } else if ((0 == strcmp(sub, "loop")) && (format->paramNum == 2)) {
        _epd_loop_cmd(arg);
    } else {
        CLI_PRINTF("Usage:\n");
        CLI_PRINTF("   epd init             select driver and wiring\n");
        CLI_PRINTF("   epd info             panel properties and pins\n");
        CLI_PRINTF("   epd pattern [0-5]    0 test, 1 black, 2 white, 3 yellow, 4 red, 5 stripes\n");
        CLI_PRINTF("   epd loop <n>         pattern/white alternately n times\n");
    }
}

#endif /* EPD_PANEL != WISE_EPD_PANEL_NONE */
