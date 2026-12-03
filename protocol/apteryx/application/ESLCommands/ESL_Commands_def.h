#ifndef __ESL_COMMANDS_DEF_H 
#define __ESL_COMMANDS_DEF_H

enum{
    ESL_CMD_RESPONSE = 0x0000,

    // Requests from the server. ESL_REQ_ED_* are also issued by the AP itself
    // (CLI / local control), so the ED does not care who originated them.
    // Server -> all, base = 0x1000
    ESL_REQ_DEVICE_REPORT = 0x1000,

    // Server -> AP, base = 0x1100
    ESL_REQ_AP_READ_DEV_TABLE = 0x1100, // data: optional first NID (2, BE); AP answers ESL_APRPT_DEV_TABLE
    ESL_REQ_AP_SETUP_DATA_TRANSFER,
    ESL_REQ_AP_WRITE_DATA,
    ESL_REQ_AP_REGISTER_CTRL,   // PC tool takes control of the AP over the ctrl channel; data[0] 0 = release (default register); AP answers ESL_APRPT_INFO (with its mode)
    ESL_REQ_AP_SET_IDLE_LEVEL,  // network idle level (beacon round skip, spec 4.9): data = level 0..3, 0xFF = read only; AP answers ESL_APRPT_IDLE_LEVEL
    ESL_REQ_AP_FW_START,        // AP firmware update over the ctrl channel, ESL_AP_FW_START_* (spec 6.12): stops the network; AP answers ESL_APRPT_FW_STATUS
    ESL_REQ_AP_FW_DATA,         // offset (4, BE) + up to ESL_AP_FW_MAX_CHUNK_LEN firmware bytes, in order; the ctrl ack carries the result
    ESL_REQ_AP_FW_FINISH,       // no data: validate the stage (length + CRC); AP answers ESL_APRPT_FW_STATUS
    ESL_REQ_AP_REBOOT,          // no data: the AP resets 500 ms after the ack; the AppLoader installs a valid stage
    ESL_REQ_AP_DL_DEMAND,       // RCP AP (spec 6.13): count (1) + ESL_DL_DEMAND_* entries; the ctrl ack is 0 when the demand table is full
    ESL_REQ_AP_DL_DATA,         // RCP AP (spec 6.13): ESL_DL_DATA_* header + one ESL command for the ED; the ctrl ack carries the result

    // Server / AP -> ED, base = 0x1200
    ESL_REQ_ED_REJECT = 0x1200,
    ESL_REQ_ED_TEST_DL,
    // 0x1202 was ESL_REQ_ED_QUERY_ALIVE: removed, ESL_REQ_DEVICE_REPORT covers it; the value stays unused
    ESL_REQ_ED_REBOOT = 0x1203, // ED replies ESL_EDRPT_REBOOTED, then resets 2 s after the reply left
    ESL_REQ_ED_UPDATE_IMAGE,    // one chunk of an image, header ESL_IMG_HDR_* then the bytes (spec 6.9)
    ESL_REQ_ED_DISPLAY_IMAGE,   // show a stored image: data = image slot (1); ED replies ESL_EDRPT_IMAGE_DISPLAYED (spec 6.9)
    ESL_REQ_ED_FW_START,        // open a firmware update session, ESL_FW_START_* (spec 6.11); ED replies ESL_EDRPT_FW_STATUS
    ESL_REQ_ED_FW_DATA,         // one chunk of a firmware segment, header ESL_FW_HDR_* then the bytes (spec 6.11)
    ESL_REQ_ED_CLEAR_IMAGE,     // erase image slots: data = slot mask (1); ED replies ESL_EDRPT_IMAGE_CLEARED (spec 6.9)

    // Reports from the AP to the server, base = 0x2000
    ESL_APRPT_INFO = 0x2000,    // AP address (4), AP mode (1, ESL_AP_MODE_*): answer to ESL_REQ_AP_REGISTER_CTRL and ESL_REQ_DEVICE_REPORT
    ESL_APRPT_ED_CONNECTED,
    ESL_APRPT_ED_LOST_CONN,
    ESL_APRPT_ACCEPT_DATA_TRANSFER,
    ESL_APRPT_REQUEST_DATA,
    ESL_APRPT_FINISH_DATA_TRANSFER,
    ESL_APRPT_DEV_TABLE,        // one page of the device table, answer to ESL_REQ_AP_READ_DEV_TABLE
    ESL_APRPT_JOB_DONE,         // a multi-chunk job to an ED finished: ED addr (4), cmd (2), index (1), result (1), spec 6.9
    ESL_APRPT_IDLE_LEVEL,       // active (1), requested (1), result (1): reply to ESL_REQ_AP_SET_IDLE_LEVEL, and sent on its own when the active level changes
    ESL_APRPT_FW_STATUS,        // request (2), result (1), next offset (4): reply to ESL_REQ_AP_FW_START / ESL_REQ_AP_FW_FINISH (spec 6.12)
    ESL_APRPT_DL_FETCH,         // RCP AP (spec 6.13): asks for the frames of one DL slot, ESL_DL_FETCH_*
    ESL_APRPT_DL_RESULT,        // RCP AP (spec 6.13): outcome of one DL slot, ESL_DL_RESULT_*

    // Reports from an ED, base = 0x3000, target 0 = the server (relayed by the AP).
    // 0x3000 was ESL_EDRPT_ALIVE: removed with ESL_REQ_ED_QUERY_ALIVE; the value stays unused
    ESL_EDRPT_INFO = 0x3001,
    ESL_EDRPT_REBOOTED,
    ESL_EDRPT_IMAGE_UPDATED,     // the image of an ESL_REQ_ED_UPDATE_IMAGE transfer is in flash (spec 6.9), to the server
    ESL_EDRPT_IMAGE_DISPLAYED,  // outcome of ESL_REQ_ED_DISPLAY_IMAGE: slot (1), result (1), to the server
    ESL_EDRPT_FW_STATUS,        // firmware update progress, ESL_FW_STATUS_* (spec 6.11), to the server
    ESL_EDRPT_IMAGE_CLEARED,    // outcome of ESL_REQ_ED_CLEAR_IMAGE, ESL_IMG_CLEARED_* (spec 6.9), to the server
};


#define ESL_CMD_HEADER_LEN                  12
#define ESL_CMD_MAX_DATA_LEN                (NWK_PKT_MAX_PAYLOAD_LEN - ESL_CMD_HEADER_LEN)

// ESL_REQ_ED_UPDATE_IMAGE data: a fixed header, then up to ESL_IMG_MAX_CHUNK_LEN
// image bytes. Every chunk repeats the image description so the ED can act on
// whichever chunk arrives.
#define ESL_IMG_HDR_OFFSET_INDEX            0   // image slot on the ED (1)
#define ESL_IMG_HDR_OFFSET_FORMAT           1   // WISE_EPD_PIXEL_FMT_T: 0 1bpp BW, 1 2bpp BWRY, 2 2bpp BWR (1)
#define ESL_IMG_HDR_OFFSET_WIDTH            2   // pixels, BE (2)
#define ESL_IMG_HDR_OFFSET_HEIGHT           4   // pixels, BE (2)
#define ESL_IMG_HDR_OFFSET_COMPRESS         6   // ESL_IMG_COMPRESS_* (1)
#define ESL_IMG_HDR_OFFSET_FLAGS            7   // ESL_IMG_FLAG_* (1)
#define ESL_IMG_HDR_OFFSET_TOTAL_LEN        8   // image bytes, BE (4)
#define ESL_IMG_HDR_OFFSET_CHUNK_OFFSET     12  // byte offset of this chunk in the image, BE (4)
#define ESL_IMG_HDR_OFFSET_CHUNK_INDEX      16  // 0-based, BE (2)
#define ESL_IMG_HDR_OFFSET_CHUNK_NUM        18  // total chunks, BE (2)
#define ESL_IMG_HDR_LEN                     20
#define ESL_IMG_MAX_CHUNK_LEN               (ESL_CMD_MAX_DATA_LEN - ESL_IMG_HDR_LEN)   // 178

// ESL_REQ_ED_TEST_DL data from the PC tool (spec 6.10): a fixed header, then up to
// ESL_TEST_DL_MAX_CHUNK_LEN test bytes. The AP's own CLI dltest sends raw bytes without it.
#define ESL_TEST_DL_HDR_OFFSET_TOTAL_LEN    0   // bytes in the whole transfer, BE (4)
#define ESL_TEST_DL_HDR_OFFSET_CHUNK_OFFSET 4   // byte offset of this chunk, BE (4)
#define ESL_TEST_DL_HDR_OFFSET_CHUNK_INDEX  8   // 0-based, BE (2)
#define ESL_TEST_DL_HDR_OFFSET_CHUNK_NUM    10  // total chunks, BE (2)
#define ESL_TEST_DL_HDR_LEN                 12
#define ESL_TEST_DL_MAX_CHUNK_LEN           (ESL_CMD_MAX_DATA_LEN - ESL_TEST_DL_HDR_LEN)   // 186

#define ESL_IMG_COMPRESS_NONE               0
#define ESL_IMG_COMPRESS_RLE                1   // PackBits run-length (middleware/wise_img_codec); total length and offsets count the stream

// ESL_APRPT_JOB_DONE data
// ESL_APRPT_INFO data (spec 6.6). An AP that sends only the address is an NCP AP.
#define ESL_AP_INFO_OFFSET_ADDR             0   // AP address, BE (4)
#define ESL_AP_INFO_OFFSET_MODE             4   // ESL_AP_MODE_* (1)
#define ESL_AP_INFO_OFFSET_PRODUCT_ID       5   // APTX_AP_PROD_ID (application/common/apteryx_product.h), BE (4)
#define ESL_AP_INFO_LEN                     9
#define ESL_AP_MODE_NCP                     0   // the AP keeps the device table, the jobs and the queued DL data (APTX_AP_MODE_NCP)
#define ESL_AP_MODE_RCP                     1   // the AP runs MAC / NWK only, the tool supplies DL data slot by slot (APTX_AP_MODE_RCP)

#define ESL_JOB_DONE_OFFSET_ADDR            0   // ED address (4)
#define ESL_JOB_DONE_OFFSET_CMD             4   // the ESL_REQ_ED_* the job consisted of (2)
#define ESL_JOB_DONE_OFFSET_INDEX           6   // image index for ESL_REQ_ED_UPDATE_IMAGE, 0 for ESL_REQ_ED_TEST_DL (1)
#define ESL_JOB_DONE_OFFSET_RESULT          7   // ESL_JOB_RESULT_* (1)
#define ESL_JOB_DONE_LEN                    8
#define ESL_JOB_RESULT_OK                   1   // every chunk acknowledged by the ED

// ESL_EDRPT_IMAGE_UPDATED data (spec 6.9): what the ED did with the image after the last chunk
#define ESL_IMG_STORED_OFFSET_INDEX         0   // image slot (1)
#define ESL_IMG_STORED_OFFSET_RESULT        1   // ESL_IMG_STORED_RESULT_* (1)
#define ESL_IMG_STORED_OFFSET_DATA_LEN      2   // image bytes written, BE (4)
#define ESL_IMG_STORED_OFFSET_CRC           6   // CRC-16 of the image bytes, BE (2)
#define ESL_IMG_STORED_OFFSET_ERASE_MS      8   // flash erase time, BE (2)
#define ESL_IMG_STORED_OFFSET_PROGRAM_MS    10  // flash program time incl. header, BE (2)
#define ESL_IMG_STORED_OFFSET_FLAGS         12  // ESL_IMG_STORED_FLAG_* (1)
#define ESL_IMG_STORED_LEN                  13
#define ESL_IMG_STORED_RESULT_OK            1   // stored, header written
#define ESL_IMG_STORED_RESULT_FAILED        0   // flash error: slot left empty
#define ESL_IMG_STORED_FLAG_DISPLAYED       0x01    // the image was also put on the panel (refresh flag)

// ESL_REQ_ED_DISPLAY_IMAGE data / ESL_EDRPT_IMAGE_DISPLAYED data (spec 6.9)
#define ESL_IMG_DISPLAY_REQ_LEN             1   // image slot (1)
#define ESL_IMG_DISPLAYED_OFFSET_INDEX      0   // image slot (1)
#define ESL_IMG_DISPLAYED_OFFSET_RESULT     1   // ESL_IMG_DISPLAYED_RESULT_* (1)
#define ESL_IMG_DISPLAYED_LEN               2
#define ESL_IMG_DISPLAYED_RESULT_OK         1   // the panel shows the image
#define ESL_IMG_DISPLAYED_RESULT_EMPTY      0   // no valid image in that slot (or no store): nothing shown
#define ESL_IMG_DISPLAYED_RESULT_FAILED     2   // the image does not fit the panel or the EPD refresh failed
#define ESL_IMG_DISPLAYED_RESULT_BUSY       3   // another image write or display is in progress
#define ESL_JOB_RESULT_ABORTED              0   // the AP gave the ED up (device lost) with chunks pending

// ESL_REQ_AP_SET_IDLE_LEVEL data / ESL_APRPT_IDLE_LEVEL data (spec 4.9)
#define ESL_IDLE_LEVEL_READ                 0xFF    // request: change nothing, just report
#define ESL_IDLE_LEVEL_OFFSET_ACTIVE        0   // level in the beacons now, 0..3 (1)
#define ESL_IDLE_LEVEL_OFFSET_REQUESTED     1   // level asked for; becomes active at a later key beacon (1)
#define ESL_IDLE_LEVEL_OFFSET_RESULT        2   // ESL_IDLE_LEVEL_RESULT_* (1)
#define ESL_IDLE_LEVEL_LEN                  3
#define ESL_IDLE_LEVEL_RESULT_OK            1   // accepted (or a read / a change notice)
#define ESL_IDLE_LEVEL_RESULT_INVALID       0   // level out of range: nothing changed

// ESL_REQ_ED_CLEAR_IMAGE data / ESL_EDRPT_IMAGE_CLEARED data (spec 6.9)
#define ESL_IMG_CLEAR_REQ_LEN               1   // slot mask: bit i set = erase slot i (1)
#define ESL_IMG_CLEARED_OFFSET_MASK         0   // the requested slot mask (1)
#define ESL_IMG_CLEARED_OFFSET_RESULT       1   // ESL_IMG_CLEARED_RESULT_* (1)
#define ESL_IMG_CLEARED_OFFSET_VALID        2   // valid image slots afterwards, one bit per slot as in ESL_EDRPT_INFO (1)
#define ESL_IMG_CLEARED_OFFSET_ERASE_MS     3   // flash erase time, BE (2)
#define ESL_IMG_CLEARED_LEN                 5
#define ESL_IMG_CLEARED_RESULT_OK           1   // the selected slots are erased
#define ESL_IMG_CLEARED_RESULT_NONE         0   // the mask selects no slot this ED has: nothing erased
#define ESL_IMG_CLEARED_RESULT_FAILED       2   // a flash erase failed (the slots erased before it stay erased)
#define ESL_IMG_CLEARED_RESULT_BUSY         3   // an image write, display, clear or firmware update is in progress

#define ESL_IMG_FLAG_REFRESH_EPD            0x01    // show the image on the panel once the last chunk is in
#define ESL_IMG_FLAG_SCRAMBLED              0x02    // chunk bytes XORed with PRBS9 (x^9+x^5+1, seed 0x1FF, LSB first,
                                                    // restarted at every chunk) so long 0x00/0xFF runs keep bit transitions on air

// Firmware update (spec 6.11). The binary goes to the ED in segments of
// segSize bytes; each segment is collected in the bulk buffer, then written to
// the firmware update partition with the network stopped. CRCs are CRC-16/KERMIT
// (reflected 0x1021) with seed 0xFFFF, the check wise_file_system and the
// AppLoader apply to the partition.
// ESL_REQ_ED_FW_START data; fwLen 0 closes (aborts) the session
#define ESL_FW_START_OFFSET_FW_LEN          0   // firmware bytes, BE (4)
#define ESL_FW_START_OFFSET_FW_CRC          4   // CRC of the whole firmware, BE (2)
#define ESL_FW_START_OFFSET_PRODUCT_ID      6   // must equal aptx_ed_get_product_id(), BE (4)
#define ESL_FW_START_OFFSET_SEG_SIZE        10  // bytes per segment: erase-size multiple, <= bulk buffer, BE (4)
#define ESL_FW_START_LEN                    14
// ESL_REQ_ED_FW_DATA data: a fixed header, then up to ESL_FW_MAX_CHUNK_LEN bytes
#define ESL_FW_HDR_OFFSET_SEG_INDEX         0   // segment, 0-based, BE (2); its firmware offset = index * segSize
#define ESL_FW_HDR_OFFSET_FLAGS             2   // ESL_IMG_FLAG_SCRAMBLED (1); byte 3 reserved, 0
#define ESL_FW_HDR_OFFSET_SEG_CRC           4   // CRC of the whole segment, BE (2)
#define ESL_FW_HDR_OFFSET_CHUNK_INDEX       6   // 0-based within the segment, BE (2)
#define ESL_FW_HDR_OFFSET_CHUNK_NUM         8   // chunks in the segment, BE (2)
#define ESL_FW_HDR_OFFSET_CHUNK_OFFSET      10  // byte offset of this chunk in the segment, BE (4)
#define ESL_FW_HDR_LEN                      14
#define ESL_FW_MAX_CHUNK_LEN                (ESL_CMD_MAX_DATA_LEN - ESL_FW_HDR_LEN)    // 184
// ESL_EDRPT_FW_STATUS data
#define ESL_FW_STATUS_OFFSET_EVENT          0   // ESL_FW_EVT_* (1)
#define ESL_FW_STATUS_OFFSET_RESULT         1   // ESL_FW_RESULT_* (1)
#define ESL_FW_STATUS_OFFSET_SEG_INDEX      2   // the segment the event is about, BE (2)
#define ESL_FW_STATUS_OFFSET_NEXT_SEG       4   // the segment the ED expects next, BE (2)
#define ESL_FW_STATUS_OFFSET_FLASH_MS       6   // erase + program + verify time of a stored segment, BE (2)
#define ESL_FW_STATUS_OFFSET_IMG_VALID      8   // valid image slots now, one bit per slot as in ESL_EDRPT_INFO (1)
#define ESL_FW_STATUS_LEN                   9
#define ESL_FW_EVT_STARTED                  1   // answer to ESL_REQ_ED_FW_START
#define ESL_FW_EVT_SEGMENT                  2   // a segment was stored (or refused)
#define ESL_FW_EVT_COMPLETE                 3   // the last segment is stored and the partition is valid: reboot to apply
#define ESL_FW_EVT_ABORTED                  4   // the session was closed (fwLen 0 or no data for a long time)
#define ESL_FW_RESULT_OK                    1
#define ESL_FW_RESULT_BAD_PARAM             2   // length, segment size or header out of range
#define ESL_FW_RESULT_PRODUCT               3   // product ID does not match this ED
#define ESL_FW_RESULT_BUSY                  4   // the bulk buffer or the flash is in use (image transfer)
#define ESL_FW_RESULT_NO_STORAGE            5   // no firmware update partition on this platform
#define ESL_FW_RESULT_NO_SESSION            6   // data without an open session
#define ESL_FW_RESULT_SEQUENCE              7   // not the expected segment (see next segment) or chunks missing
#define ESL_FW_RESULT_SEG_CRC               8   // the collected segment does not match its CRC
#define ESL_FW_RESULT_FLASH                 9   // erase / program / read-back failed
#define ESL_FW_RESULT_FW_CRC                10  // all segments stored but the whole-firmware CRC does not match

// AP firmware update over the ctrl channel (spec 6.12): the same stage, CRC and result codes as above.
// ESL_REQ_AP_FW_START data; fwLen 0 closes the session (the network stays stopped until a reboot)
#define ESL_AP_FW_START_OFFSET_FW_LEN       0   // firmware bytes, BE (4)
#define ESL_AP_FW_START_OFFSET_FW_CRC       4   // CRC of the whole firmware, BE (2)
#define ESL_AP_FW_START_OFFSET_PRODUCT_ID   6   // must equal APTX_AP_PROD_ID, BE (4)
#define ESL_AP_FW_START_LEN                 10
// ESL_REQ_AP_FW_DATA data
#define ESL_AP_FW_DATA_OFFSET_OFFSET        0   // byte offset of the chunk in the firmware, BE (4)
#define ESL_AP_FW_DATA_HDR_LEN              4
#define ESL_AP_FW_MAX_CHUNK_LEN             (ESL_CMD_MAX_DATA_LEN - ESL_AP_FW_DATA_HDR_LEN)    // 194
// ESL_APRPT_FW_STATUS data
#define ESL_AP_FW_STATUS_OFFSET_CMD         0   // the request answered, BE (2)
#define ESL_AP_FW_STATUS_OFFSET_RESULT      2   // ESL_FW_RESULT_* (1)
#define ESL_AP_FW_STATUS_OFFSET_NEXT        3   // firmware offset the AP expects next, BE (4)
#define ESL_AP_FW_STATUS_LEN                7

// RCP AP downlink (spec 6.13)
// ESL_REQ_AP_DL_DEMAND data: count (1), then count entries
#define ESL_DL_DEMAND_OFFSET_COUNT          0
#define ESL_DL_DEMAND_HDR_LEN               1
#define ESL_DL_DEMAND_ENTRY_OFFSET_ADDR     0   // ED address, BE (4); 0xFFFFFFFF = broadcast
#define ESL_DL_DEMAND_ENTRY_OFFSET_FRAMES   4   // frames the tool holds that the AP has not reported acknowledged, BE (2); 0 removes the ED
#define ESL_DL_DEMAND_ENTRY_OFFSET_RX_LAT   6   // RX latency from the ED's last uplink (1)
#define ESL_DL_DEMAND_ENTRY_OFFSET_SEEN     7   // AP time (tu) the ED was heard last, from the uplink metadata, BE (4); 0 = unknown
#define ESL_DL_DEMAND_ENTRY_LEN             11
// ESL_APRPT_DL_FETCH data
#define ESL_DL_FETCH_OFFSET_ID              0   // fetch id, 1..255 (1)
#define ESL_DL_FETCH_OFFSET_BCN             1   // beacon counter of the round, BE (3)
#define ESL_DL_FETCH_OFFSET_SLOT            4   // DL slot index, 1..28 (1)
#define ESL_DL_FETCH_OFFSET_ADDR            5   // slot owner, BE (4)
#define ESL_DL_FETCH_OFFSET_MAX             9   // maximum number of frames (1)
#define ESL_DL_FETCH_LEN                    10
// ESL_REQ_AP_DL_DATA data: header, then the ESL command for the ED (none when the count is 0)
#define ESL_DL_DATA_OFFSET_ID               0   // fetch id (1)
#define ESL_DL_DATA_OFFSET_INDEX            1   // frame index within the fetch, from 0 (1)
#define ESL_DL_DATA_OFFSET_COUNT            2   // frames the tool sends for this fetch; 0 = nothing for this ED (1)
#define ESL_DL_DATA_OFFSET_SEQ              3   // MAC sequence number to reuse, BE (4); 0 = the AP assigns one
#define ESL_DL_DATA_HDR_LEN                 7
// ESL_APRPT_DL_RESULT data
#define ESL_DL_RESULT_OFFSET_ID             0   // fetch id of the slot; 0 = the slot had no fetch (1)
#define ESL_DL_RESULT_OFFSET_ADDR           1   // ED address, BE (4)
#define ESL_DL_RESULT_OFFSET_RECEIVED       5   // frames of this fetch the AP received (1)
#define ESL_DL_RESULT_OFFSET_ACKED          6   // frames the ED acknowledged in this slot, in the tool's order (1)
#define ESL_DL_RESULT_OFFSET_REASON         7   // ESL_DL_END_* (1)
#define ESL_DL_RESULT_OFFSET_FINAL          8   // 1 = the ED's last DL slot of the round (1)
#define ESL_DL_RESULT_OFFSET_LEFT           9   // the ED's frames still in the AP; dropped when final (1)
#define ESL_DL_RESULT_OFFSET_SEQ            10  // MAC seq of the first of them if it was sent without an ACK, else 0, BE (4)
#define ESL_DL_RESULT_LEN                   14
#define ESL_DL_END_COUNT                    0   // transaction limit reached
#define ESL_DL_END_TIME                     1   // 200 ms budget used
#define ESL_DL_END_ABORT                    2   // the last frame was still waiting for its ACK
#define ESL_DL_END_NACK                     3   // more than 4 NACKs in the slot
#define ESL_DL_END_LOST                     4   // the ED was declared lost: its frames and demand are dropped
#define ESL_DL_END_EMPTY                    5   // no frame to send
#define ESL_DL_END_ERROR                    6

// header fields
#define ESL_CMD_HDR_OFFSET_TARGET           0
#define ESL_CMD_HDR_OFFSET_CMD              4
#define ESL_CMD_HDR_OFFSET_LEN              6
#define ESL_CMD_HDR_OFFSET_SEQ              9
#define ESL_CMD_HDR_OFFSET_DATA             12

#endif
