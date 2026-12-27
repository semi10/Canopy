/*
 * The log's ring buffer over a small flash interface (FW ADR-010). Pure logic, no
 * ESP-IDF headers (FW ADR-005): the PC tests run it on a simulated NOR flash.
 *
 * The flash is cut into 4 KB sectors of 256 slots of 16 bytes. Slot 0 of a sector is
 * its header, written after the sector is erased; a sector without a valid header is
 * treated as blank (an erase cut short). Records go into slots 1-255 in order, each
 * written once and never rewritten; a record cut short fails its CRC and is skipped.
 * A sector is erased only when writing enters it, so at a wrap the oldest 255 records
 * go at once.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "flashlog_record.h"

#define FLASHLOG_SECTOR_SIZE 4096u
#define FLASHLOG_SLOTS (FLASHLOG_SECTOR_SIZE / FLASHLOG_REC_SIZE) /* 256, slot 0 the header */
#define FLASHLOG_MAX_SECTORS 64u
#define FLASHLOG_HEADER_MAGIC 0x474F4C43u /* "CLOG" */

/* Flash access: each returns 0 on success. Offsets are from the start of the log. */
typedef struct {
    void *ctx;
    int (*read)(void *ctx, uint32_t offset, void *buf, uint32_t len);
    int (*write)(void *ctx, uint32_t offset, const void *buf, uint32_t len);
    int (*erase_sector)(void *ctx, uint32_t sector);
    uint32_t sectors; /* 2 to FLASHLOG_MAX_SECTORS */
} flashlog_flash_t;

typedef struct {
    flashlog_flash_t flash;
    uint32_t head_sector; /* the sector being written */
    uint32_t head_slot;   /* the next slot in it; FLASHLOG_SLOTS when it is full */
    bool head_ready;      /* head_sector is erased and has its header */
    uint32_t next_seq;
    uint32_t oldest_seq, newest_seq;      /* 0 when the log is empty */
    uint32_t first[FLASHLOG_MAX_SECTORS]; /* each sector's first record's seq, 0 if none */
} flashlog_ring_t;

#define FLASHLOG_ERR_ARG (-1)
#define FLASHLOG_ERR_FLASH (-2)

/* Scan the flash and find where writing goes on. */
int flashlog_ring_open(flashlog_ring_t *r, const flashlog_flash_t *f);

/* Append a record: rec->seq is set to the next sequence number. */
int flashlog_ring_append(flashlog_ring_t *r, flashlog_rec_t *rec);

/* Read up to max records with seq >= from, oldest first. Returns how many, or an error. */
int flashlog_ring_read(const flashlog_ring_t *r, uint32_t from, flashlog_rec_t *out, int max);

/* Erase every sector. The sequence numbers go on from where they were. */
int flashlog_ring_erase_all(flashlog_ring_t *r);

/* How many records the log holds when full. */
static inline uint32_t flashlog_ring_capacity(const flashlog_ring_t *r)
{
    return r->flash.sectors * (FLASHLOG_SLOTS - 1);
}
