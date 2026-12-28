/*
 * The bonded devices, the most recently connected first (System ADR-013). NimBLE
 * keeps the keys but not when each was used. Pure logic, no ESP-IDF headers.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BOND_KEEP 4  /* bonds kept */
#define BOND_SLOTS 5 /* NimBLE's store has one spare (sdkconfig.defaults), so an old bond
                      * is dropped only once the new pairing has succeeded */

typedef struct {
    uint8_t type; /* identity address type */
    uint8_t addr[6];
} bond_id_t;

typedef struct {
    uint8_t n;
    bond_id_t id[BOND_SLOTS]; /* [0] connected last */
} bond_list_t;

bool bond_list_has(const bond_list_t *l, const bond_id_t *id);

/* A bonded device connected: move it to the front. True if the list changed. */
bool bond_list_touch(bond_list_t *l, const bond_id_t *id);

bool bond_list_remove(bond_list_t *l, const bond_id_t *id);

/* Match the list to the bonds really stored: forget the others, and add unknown ones
 * at the end, as the oldest. True if the list changed. */
bool bond_list_sync(bond_list_t *l, const bond_id_t *stored, int n);

/* Which bond to drop: the least recently connected one that is not connected now, or
 * -1 if there are at most `keep` bonds, or all are connected. */
int bond_list_victim(const bond_list_t *l, int keep,
                     bool (*connected)(const bond_id_t *id, void *ctx), void *ctx);
