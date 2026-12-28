/* The log's ring buffer (see flashlog_ring.h). Pure logic. */
#include "flashlog_ring.h"

#include <string.h>

#define CHUNK_SLOTS 16u /* slots read at once while scanning */

static uint32_t slot_offset(uint32_t sector, uint32_t slot)
{
    return sector * FLASHLOG_SECTOR_SIZE + slot * FLASHLOG_REC_SIZE;
}

/* A sector's header: false if it has none (never written, or an erase cut short).
 * *first_seq is the sequence number its first record has, or will have. */
static bool header_seq(const flashlog_ring_t *r, uint32_t sector, uint32_t *first_seq)
{
    uint8_t b[FLASHLOG_REC_SIZE];
    flashlog_rec_t h;
    if (r->flash.read(r->flash.ctx, slot_offset(sector, 0), b, sizeof b) != 0 ||
        !flashlog_rec_decode(b, &h) || h.type != FLASHLOG_SECTOR_HEADER ||
        h.data != FLASHLOG_HEADER_MAGIC || h.seq == 0) {
        return false;
    }
    *first_seq = h.seq;
    return true;
}

/*
 * The records of a sector form a chain: the first has the header's sequence number
 * and each next one +1. A record cut short spends its slot but not its number; a
 * record damaged later (task 4.5) spends its slot and its number. So after `skipped`
 * slots that were not taken, the next link is any number from *expect to *expect +
 * skipped. A slot is taken only if it decodes and is such a link: a record cut short
 * that happens to pass its CRC, or garbage left by an erase cut short, would also need
 * a number in that window (FW ADR-010). Blank slots are not passed in.
 */
static bool take(const uint8_t *p, uint32_t *expect, uint32_t *skipped, flashlog_rec_t *rec)
{
    if (flashlog_rec_decode(p, rec) && rec->type != FLASHLOG_SECTOR_HEADER &&
        rec->seq >= *expect && rec->seq - *expect <= *skipped) {
        *expect = rec->seq + 1;
        *skipped = 0;
        return true;
    }
    (*skipped)++;
    return false;
}

static void update_oldest(flashlog_ring_t *r)
{
    r->oldest_seq = 0;
    for (uint32_t s = 0; s < r->flash.sectors; s++) {
        if (r->first[s] != 0 && (r->oldest_seq == 0 || r->first[s] < r->oldest_seq)) {
            r->oldest_seq = r->first[s];
        }
    }
}

/* Read the slots from `slot` on, at most CHUNK_SLOTS and never past the sector. */
static int read_chunk(const flashlog_ring_t *r, uint32_t sector, uint32_t slot, uint8_t *b,
                      uint32_t *n)
{
    *n = FLASHLOG_SLOTS - slot < CHUNK_SLOTS ? FLASHLOG_SLOTS - slot : CHUNK_SLOTS;
    return r->flash.read(r->flash.ctx, slot_offset(sector, slot), b, *n * FLASHLOG_REC_SIZE);
}

/* How many slots of a sector are not blank (0 to 256); -1 on a read error. */
static int used_slots(const flashlog_ring_t *r, uint32_t sector)
{
    int used = 0;
    for (uint32_t slot = 0; slot < FLASHLOG_SLOTS; slot += CHUNK_SLOTS) {
        uint8_t b[CHUNK_SLOTS * FLASHLOG_REC_SIZE];
        uint32_t got;
        if (read_chunk(r, sector, slot, b, &got) != 0) {
            return -1;
        }
        for (uint32_t i = 0; i < got; i++) {
            used += !flashlog_slot_blank(b + i * FLASHLOG_REC_SIZE);
        }
    }
    return used;
}

int flashlog_ring_open(flashlog_ring_t *r, const flashlog_flash_t *f)
{
    if (!f || f->sectors < 2 || f->sectors > FLASHLOG_MAX_SECTORS) {
        return FLASHLOG_ERR_ARG;
    }
    memset(r, 0, sizeof *r);
    r->flash = *f;

    uint32_t max_seq = 0, max_sector = 0;
    uint32_t last_used[FLASHLOG_MAX_SECTORS] = {0}; /* the highest slot written, 0 if none */
    uint32_t tail[FLASHLOG_MAX_SECTORS] = {0};      /* slots not taken after the last link */
    for (uint32_t s = 0; s < f->sectors; s++) {
        uint32_t expect, skipped = 0;
        if (!header_seq(r, s, &expect)) {
            continue; /* never written, or an erase cut short: treated as blank */
        }
        for (uint32_t slot = 1; slot < FLASHLOG_SLOTS; slot += CHUNK_SLOTS) {
            uint8_t b[CHUNK_SLOTS * FLASHLOG_REC_SIZE];
            uint32_t got;
            if (read_chunk(r, s, slot, b, &got) != 0) {
                return FLASHLOG_ERR_FLASH;
            }
            for (uint32_t i = 0; i < got; i++) {
                const uint8_t *p = b + i * FLASHLOG_REC_SIZE;
                if (flashlog_slot_blank(p)) {
                    continue;
                }
                last_used[s] = slot + i;
                flashlog_rec_t rec;
                if (!take(p, &expect, &skipped, &rec)) {
                    continue; /* a record cut short, or damaged */
                }
                if (r->first[s] == 0) {
                    r->first[s] = rec.seq;
                }
                if (rec.seq > max_seq) {
                    max_seq = rec.seq;
                    max_sector = s;
                }
            }
        }
        tail[s] = skipped;
    }

    if (max_seq == 0) {
        memset(r->first, 0, sizeof r->first);
        r->head_sector = 0;
        r->head_slot = 0;
        r->head_ready = false; /* the first append erases sector 0 */
        r->next_seq = 1;
        return 0;
    }
    r->head_sector = max_sector;
    r->head_slot = last_used[max_sector] + 1;
    r->head_ready = true;
    /* Each slot not taken after the newest record may have used a number (a record
     * damaged after it was written): skip them, so a number is never used twice
     * (System ADR-012). A record cut short leaves a gap of one instead. */
    r->next_seq = max_seq + 1 + tail[max_sector];
    /* The sector after the newest one, if it holds data but no valid header, may be
     * the newest sector with its header damaged (task 4.5): its records are lost, but
     * their numbers must not be used again. Skip one number per slot it uses. (It may
     * instead be an erase cut short: then the numbers skipped are only a gap.) */
    uint32_t nx = (max_sector + 1) % f->sectors, nx_first;
    bool nx_header = header_seq(r, nx, &nx_first);
    if (!nx_header) {
        int used = used_slots(r, nx);
        if (used < 0) {
            return FLASHLOG_ERR_FLASH;
        }
        r->next_seq += (uint32_t)used;
    } else if (nx_first >= max_seq + 1 && nx_first <= r->next_seq && tail[nx] > 0) {
        /* The newest sector after all, with a header but no record that reads (its
         * first records damaged): their numbers start at its header's. A header with
         * any other number is an old sector's, or not to be trusted. */
        if (nx_first + tail[nx] > r->next_seq) {
            r->next_seq = nx_first + tail[nx];
        }
    }
    r->newest_seq = max_seq;
    update_oldest(r);
    return 0;
}

/* Erase a sector and write its header: writing then goes on in it. */
static int enter_sector(flashlog_ring_t *r, uint32_t s)
{
    r->head_ready = false;
    r->head_sector = s;
    r->first[s] = 0;
    update_oldest(r);
    if (r->flash.erase_sector(r->flash.ctx, s) != 0) {
        return FLASHLOG_ERR_FLASH;
    }
    flashlog_rec_t h = {.seq = r->next_seq, .data = FLASHLOG_HEADER_MAGIC, .type = FLASHLOG_SECTOR_HEADER};
    uint8_t b[FLASHLOG_REC_SIZE];
    flashlog_rec_encode(&h, b);
    if (r->flash.write(r->flash.ctx, slot_offset(s, 0), b, sizeof b) != 0) {
        return FLASHLOG_ERR_FLASH;
    }
    r->head_slot = 1;
    r->head_ready = true;
    return 0;
}

int flashlog_ring_append(flashlog_ring_t *r, flashlog_rec_t *rec)
{
    if (!r->head_ready || r->head_slot >= FLASHLOG_SLOTS) {
        /* A full sector moves on to the next one; a sector not ready is entered again. */
        uint32_t s = (r->head_ready ? r->head_sector + 1 : r->head_sector) % r->flash.sectors;
        int err = enter_sector(r, s);
        if (err) {
            return err;
        }
    }
    rec->seq = r->next_seq;
    uint8_t b[FLASHLOG_REC_SIZE];
    flashlog_rec_encode(rec, b);
    uint32_t slot = r->head_slot++;
    if (r->flash.write(r->flash.ctx, slot_offset(r->head_sector, slot), b, sizeof b) != 0) {
        return FLASHLOG_ERR_FLASH; /* the slot is spent; the seq is not */
    }
    if (r->first[r->head_sector] == 0) {
        r->first[r->head_sector] = rec->seq;
    }
    r->next_seq++;
    r->newest_seq = rec->seq;
    update_oldest(r);
    return 0;
}

int flashlog_ring_read(const flashlog_ring_t *r, uint32_t from, flashlog_rec_t *out, int max)
{
    int n = 0;
    uint32_t sectors = r->flash.sectors;
    /* Oldest first: the sectors after the head, in ring order, then the head. */
    for (uint32_t k = 1; k <= sectors && n < max; k++) {
        uint32_t s = (r->head_sector + k) % sectors;
        if (r->first[s] == 0) {
            continue;
        }
        /* Skip a sector whose records are all older than `from`: the next sector with
         * records starts at or before it. */
        bool skip = false;
        for (uint32_t j = k + 1; j <= sectors; j++) {
            uint32_t t = (r->head_sector + j) % sectors;
            if (r->first[t] != 0) {
                skip = r->first[t] <= from;
                break;
            }
        }
        uint32_t expect, skipped = 0;
        if (skip || !header_seq(r, s, &expect)) {
            continue;
        }
        for (uint32_t slot = 1; slot < FLASHLOG_SLOTS && n < max; slot += CHUNK_SLOTS) {
            uint8_t b[CHUNK_SLOTS * FLASHLOG_REC_SIZE];
            uint32_t got;
            if (read_chunk(r, s, slot, b, &got) != 0) {
                return FLASHLOG_ERR_FLASH;
            }
            for (uint32_t i = 0; i < got && n < max; i++) {
                const uint8_t *p = b + i * FLASHLOG_REC_SIZE;
                flashlog_rec_t rec;
                if (flashlog_slot_blank(p)) {
                    continue;
                }
                if (take(p, &expect, &skipped, &rec) && rec.seq >= from) {
                    out[n++] = rec;
                }
            }
        }
    }
    return n;
}

int flashlog_ring_erase_all(flashlog_ring_t *r)
{
    for (uint32_t s = 0; s < r->flash.sectors; s++) {
        if (r->flash.erase_sector(r->flash.ctx, s) != 0) {
            return FLASHLOG_ERR_FLASH;
        }
        r->first[s] = 0;
    }
    r->head_sector = 0;
    r->head_slot = 0;
    r->head_ready = false;
    r->oldest_seq = r->newest_seq = 0;
    return 0; /* next_seq goes on */
}
