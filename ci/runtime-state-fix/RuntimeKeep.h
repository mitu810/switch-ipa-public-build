// Process-lifetime Swift/ObjC state must not be rolled back with game globals.
#ifndef DM_RUNTIME_KEEP_H
#define DM_RUNTIME_KEEP_H
#include <mach-o/nlist.h>
#include "SegSnap.h"

typedef struct { uintptr_t addr; uint8_t sect; int keep; } DmRuntimeSymbol;
static int dm_runtime_symbol_cmp(const void *a, const void *b) {
    uintptr_t x = ((const DmRuntimeSymbol *)a)->addr, y = ((const DmRuntimeSymbol *)b)->addr;
    return x < y ? -1 : x > y;
}
static int dm_runtime_symbol_name(const char *name) {
    return !strncmp(name, "_$s", 3) || !strncmp(name, "_$S", 3) ||
           !strncmp(name, "__swift", 7) || !strncmp(name, "_OBJC_", 6) ||
           !strncmp(name, "__OBJC_", 7);
}
static int dm_runtime_keep_init(const struct mach_header_64 *mh, DmSegSnap snaps[2]) {
    const struct symtab_command *st = NULL;
    const struct segment_command_64 *le = NULL;
    uintptr_t slide = 0;
    int have_slide = 0;
    uintptr_t starts[256] = {0}, ends[256] = {0};
    unsigned sec = 0;
    const uint8_t *cur = (const uint8_t *)(mh + 1), *limit = cur + mh->sizeofcmds;
    for (uint32_t i = 0; i < mh->ncmds; i++) {
        if ((size_t)(limit - cur) < sizeof(struct load_command)) return 0;
        const struct load_command *lc = (const void *)cur;
        if (lc->cmdsize < sizeof *lc || lc->cmdsize > (size_t)(limit - cur)) return 0;
        if (lc->cmd == LC_SYMTAB && lc->cmdsize >= sizeof *st) st = (const void *)lc;
        if (lc->cmd == LC_SEGMENT_64 && lc->cmdsize >= sizeof(struct segment_command_64)) {
            const struct segment_command_64 *sg = (const void *)lc;
            if (sg->nsects > (lc->cmdsize - sizeof *sg) / sizeof(struct section_64)) return 0;
            if (!strncmp(sg->segname, "__TEXT", 16)) { slide = (uintptr_t)mh - sg->vmaddr; have_slide = 1; }
            if (!strncmp(sg->segname, "__LINKEDIT", 16)) le = sg;
            const struct section_64 *sc = (const void *)(sg + 1);
            for (uint32_t j = 0; j < sg->nsects; j++) {
                sec++;
                if (sec >= 256) return 0;
                if ((!strncmp(sg->segname, "__DATA", 16) || !strncmp(sg->segname, "__DATA_DIRTY", 16)) &&
                    (!strncmp(sc[j].sectname, "__data", 16) || !strncmp(sc[j].sectname, "__bss", 16) ||
                     !strncmp(sc[j].sectname, "__common", 16))) {
                    starts[sec] = sc[j].addr; ends[sec] = sc[j].addr + sc[j].size;
                }
            }
        }
        cur += lc->cmdsize;
    }
    if (!st || !le || !have_slide || !st->nsyms) return 0;
    uint64_t sym_end = (uint64_t)st->symoff + (uint64_t)st->nsyms * sizeof(struct nlist_64);
    uint64_t str_end = (uint64_t)st->stroff + st->strsize;
    if (st->symoff < le->fileoff || st->stroff < le->fileoff ||
        sym_end > le->fileoff + le->filesize || str_end > le->fileoff + le->filesize) return 0;
    uintptr_t link = slide + le->vmaddr - le->fileoff;
    const struct nlist_64 *syms = (const void *)(link + st->symoff);
    const char *strings = (const void *)(link + st->stroff);
    DmRuntimeSymbol *items = calloc(st->nsyms, sizeof *items);
    if (!items) return 0;
    size_t n = 0;
    for (uint32_t i = 0; i < st->nsyms; i++) {
        const struct nlist_64 *s = &syms[i];
        if ((s->n_type & N_STAB) || (s->n_type & N_TYPE) != N_SECT || !ends[s->n_sect]) continue;
        if (s->n_value < starts[s->n_sect] || s->n_value >= ends[s->n_sect] || s->n_un.n_strx >= st->strsize) continue;
        const char *name = strings + s->n_un.n_strx;
        if (!memchr(name, 0, st->strsize - s->n_un.n_strx)) { free(items); return 0; }
        items[n++] = (DmRuntimeSymbol){(uintptr_t)s->n_value, s->n_sect, dm_runtime_symbol_name(name)};
    }
    qsort(items, n, sizeof *items, dm_runtime_symbol_cmp);
    for (size_t i = 0; i < n; i++) {
        if (!items[i].keep) continue;
        uintptr_t end = ends[items[i].sect];
        for (size_t j = i + 1; j < n; j++) {
            if (items[j].addr > items[i].addr) { if (items[j].sect == items[i].sect) end = items[j].addr; break; }
        }
        uintptr_t addr = slide + items[i].addr;
        for (size_t k = 0; k < 2; k++) {
            if (!dm_seg_snap_add_keep(&snaps[k], addr, end - items[i].addr)) { free(items); return 0; }
        }
    }
    free(items);
    return 1;
}
#endif
