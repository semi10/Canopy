/* The bonded devices by last connection (see bond_list.h). Pure logic. */
#include "bond_list.h"

#include <string.h>

static bool same(const bond_id_t *a, const bond_id_t *b)
{
    return a->type == b->type && memcmp(a->addr, b->addr, sizeof a->addr) == 0;
}

static int find(const bond_id_t *ids, int n, const bond_id_t *id)
{
    for (int i = 0; i < n; i++) {
        if (same(&ids[i], id)) {
            return i;
        }
    }
    return -1;
}

bool bond_list_has(const bond_list_t *l, const bond_id_t *id)
{
    return find(l->id, l->n, id) >= 0;
}

bool bond_list_touch(bond_list_t *l, const bond_id_t *id)
{
    int i = find(l->id, l->n, id);
    if (i == 0) {
        return false;
    }
    if (i < 0) { /* new: when full, the last entry falls off */
        i = l->n < BOND_SLOTS ? l->n++ : BOND_SLOTS - 1;
    }
    bond_id_t me = *id; /* id may point into the list */
    memmove(&l->id[1], &l->id[0], (size_t)i * sizeof l->id[0]);
    l->id[0] = me;
    return true;
}

bool bond_list_remove(bond_list_t *l, const bond_id_t *id)
{
    int i = find(l->id, l->n, id);
    if (i < 0) {
        return false;
    }
    memmove(&l->id[i], &l->id[i + 1], (size_t)(l->n - i - 1) * sizeof l->id[0]);
    l->n--;
    return true;
}

bool bond_list_sync(bond_list_t *l, const bond_id_t *stored, int n)
{
    bool changed = false;
    for (int i = l->n - 1; i >= 0; i--) {
        if (find(stored, n, &l->id[i]) < 0) {
            bond_id_t gone = l->id[i];
            changed |= bond_list_remove(l, &gone);
        }
    }
    for (int i = 0; i < n && l->n < BOND_SLOTS; i++) {
        if (find(l->id, l->n, &stored[i]) < 0) {
            l->id[l->n++] = stored[i];
            changed = true;
        }
    }
    return changed;
}

int bond_list_victim(const bond_list_t *l, int keep,
                     bool (*connected)(const bond_id_t *id, void *ctx), void *ctx)
{
    if (l->n <= keep) {
        return -1;
    }
    for (int i = l->n - 1; i >= 0; i--) {
        if (!connected(&l->id[i], ctx)) {
            return i;
        }
    }
    return -1;
}
