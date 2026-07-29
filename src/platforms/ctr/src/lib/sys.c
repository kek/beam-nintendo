/*
 * ctr (Nintendo 3DS) platform implementation of the AtomVM sys.h contract.
 *
 * Single-core (AVM_NO_SMP). Time comes from the ARM11 system tick; AVM packs
 * are read from RomFS into RAM. No sockets/select, no mbedtls.
 *
 * Copyright 2026 Karl Eklund
 * Copyright 2022 Paul Guyot <pguyot@kallisys.net>
 *
 * Derived from AtomVM's rp2040 port (src/platforms/rp2040/src/lib/sys.c).
 *
 * SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <3ds.h>

#include <avmpack.h>
#include <defaultatoms.h>
#include <module.h>
#include <sys.h>
#include <utils.h>

#include "ctr_sys.h"

struct PortDriverDefListItem *port_driver_list;
struct NifCollectionDefListItem *nif_collection_list;

// ARM11 system ticks per millisecond (SYSCLOCK_ARM11 is ~268.11 MHz).
#ifndef SYSCLOCK_ARM11
#define SYSCLOCK_ARM11 268111856ULL
#endif
#define CTR_TICKS_PER_MS (SYSCLOCK_ARM11 / 1000ULL)

// --- Platform init/teardown -------------------------------------------------

void sys_init_platform(GlobalContext *glb)
{
    glb->platform_data = NULL;
}

void sys_free_platform(GlobalContext *glb)
{
    UNUSED(glb);
}

// --- Event loop -------------------------------------------------------------

void sys_poll_events(GlobalContext *glb, int timeout_ms)
{
    UNUSED(glb);
    // No async event sources yet (input is polled by the app), so just yield
    // the ARM11 core for the requested slice. Cap an infinite wait so the app
    // stays responsive to the exit path.
    s64 ns;
    if (timeout_ms < 0) {
        ns = 50 * 1000000LL;
    } else if (timeout_ms == 0) {
        return;
    } else {
        ns = (s64) timeout_ms * 1000000LL;
    }
    svcSleepThread(ns);
}

void sys_signal(GlobalContext *glb)
{
    UNUSED(glb);
}

void sys_register_select_event(GlobalContext *glb, ErlNifEvent event, bool is_write)
{
    UNUSED(glb);
    UNUSED(event);
    UNUSED(is_write);
}

void sys_unregister_select_event(GlobalContext *glb, ErlNifEvent event, bool is_write)
{
    UNUSED(glb);
    UNUSED(event);
    UNUSED(is_write);
}

void sys_register_listener(GlobalContext *global, struct EventListener *listener)
{
    struct ListHead *listeners = synclist_wrlock(&global->listeners);
    list_append(listeners, &listener->listeners_list_head);
    synclist_unlock(&global->listeners);
}

void sys_unregister_listener(GlobalContext *global, struct EventListener *listener)
{
    struct ListHead *listeners = synclist_wrlock(&global->listeners);
    UNUSED(listeners);
    list_remove(&listener->listeners_list_head);
    synclist_unlock(&global->listeners);
}

void sys_listener_destroy(struct ListHead *item)
{
    struct EventListener *listener = GET_LIST_ENTRY(item, struct EventListener, listeners_list_head);
    free(listener);
}

// --- Time -------------------------------------------------------------------

void sys_time(struct timespec *t)
{
    // osGetTime() returns milliseconds since the Unix epoch.
    u64 ms = osGetTime();
    t->tv_sec = (time_t) (ms / 1000ULL);
    t->tv_nsec = (long) ((ms % 1000ULL) * 1000000ULL);
}

void sys_monotonic_time(struct timespec *t)
{
    u64 ms = svcGetSystemTick() / CTR_TICKS_PER_MS;
    t->tv_sec = (time_t) (ms / 1000ULL);
    t->tv_nsec = (long) ((ms % 1000ULL) * 1000000ULL);
}

uint64_t sys_monotonic_time_u64(void)
{
    // Monotonic clock unit for this platform: milliseconds since boot.
    return (uint64_t) (svcGetSystemTick() / CTR_TICKS_PER_MS);
}

uint64_t sys_monotonic_time_ms_to_u64(uint64_t ms)
{
    return ms;
}

uint64_t sys_monotonic_time_u64_to_ms(uint64_t t)
{
    return t;
}

// --- AVM pack / module loading ----------------------------------------------

enum OpenAVMResult sys_open_avm_from_file(
    GlobalContext *global, const char *path, struct AVMPackData **data)
{
    UNUSED(global);

    FILE *f = fopen(path, "rb");
    if (IS_NULL_PTR(f)) {
        return AVM_OPEN_CANNOT_OPEN;
    }

    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return AVM_OPEN_CANNOT_READ;
    }
    long size = ftell(f);
    if (size <= 0) {
        fclose(f);
        return AVM_OPEN_CANNOT_READ;
    }
    rewind(f);

    void *buf = malloc((size_t) size);
    if (IS_NULL_PTR(buf)) {
        fclose(f);
        return AVM_OPEN_CANNOT_READ;
    }
    size_t read = fread(buf, 1, (size_t) size, f);
    fclose(f);
    if (read != (size_t) size) {
        free(buf);
        return AVM_OPEN_CANNOT_READ;
    }

    if (!avmpack_is_valid(buf, (size_t) size)) {
        free(buf);
        return AVM_OPEN_INVALID;
    }

    struct InMemoryAVMPack *pack = malloc(sizeof(struct InMemoryAVMPack));
    if (IS_NULL_PTR(pack)) {
        free(buf);
        return AVM_OPEN_CANNOT_READ;
    }
    avmpack_data_init(&pack->base, &in_memory_avm_pack_info);
    pack->base.data = buf;

    *data = &pack->base;
    return AVM_OPEN_OK;
}

Module *sys_load_module_from_file(GlobalContext *global, const char *path)
{
    UNUSED(global);
    UNUSED(path);
    return NULL;
}

Module *sys_load_module(GlobalContext *global, const char *module_name)
{
    const void *beam_module = NULL;
    uint32_t beam_module_size = 0;

    struct ListHead *item;
    struct ListHead *avmpack_data = synclist_rdlock(&global->avmpack_data);
    LIST_FOR_EACH (item, avmpack_data) {
        struct AVMPackData *pack = GET_LIST_ENTRY(item, struct AVMPackData, avmpack_head);
        if (avmpack_find_section_by_name(pack->data, module_name, &beam_module, &beam_module_size)) {
            break;
        }
    }
    synclist_unlock(&global->avmpack_data);

    if (IS_NULL_PTR(beam_module)) {
        fprintf(stderr, "Failed to open module: %s\n", module_name);
        return NULL;
    }

    Module *new_module = module_new_from_iff_binary(global, beam_module, beam_module_size);
    if (!IS_NULL_PTR(new_module)) {
        new_module->module_platform_data = NULL;
    }
    return new_module;
}

Context *sys_create_port(GlobalContext *glb, const char *port_name, term opts)
{
    for (struct PortDriverDefListItem *item = port_driver_list; item != NULL; item = item->next) {
        if (strcmp(port_name, item->def->port_driver_name) == 0) {
            return item->def->port_driver_create_port_cb(glb, opts);
        }
    }
    return NULL;
}

term sys_get_info(Context *ctx, term key)
{
    UNUSED(ctx);
    UNUSED(key);
    return UNDEFINED_ATOM;
}

// --- Port driver / NIF collection registries --------------------------------

void port_driver_init_all(GlobalContext *global)
{
    for (struct PortDriverDefListItem *item = port_driver_list; item != NULL; item = item->next) {
        if (item->def->port_driver_init_cb) {
            item->def->port_driver_init_cb(global);
        }
    }
}

void port_driver_destroy_all(GlobalContext *global)
{
    for (struct PortDriverDefListItem *item = port_driver_list; item != NULL; item = item->next) {
        if (item->def->port_driver_destroy_cb) {
            item->def->port_driver_destroy_cb(global);
        }
    }
}

void nif_collection_init_all(GlobalContext *global)
{
    for (struct NifCollectionDefListItem *item = nif_collection_list; item != NULL; item = item->next) {
        if (item->def->nif_collection_init_cb) {
            item->def->nif_collection_init_cb(global);
        }
    }
}

void nif_collection_destroy_all(GlobalContext *global)
{
    for (struct NifCollectionDefListItem *item = nif_collection_list; item != NULL; item = item->next) {
        if (item->def->nif_collection_destroy_cb) {
            item->def->nif_collection_destroy_cb(global);
        }
    }
}

const struct Nif *nif_collection_resolve_nif(const char *name)
{
    for (struct NifCollectionDefListItem *item = nif_collection_list; item != NULL; item = item->next) {
        const struct Nif *res = item->def->nif_collection_resolve_nif_cb(name);
        if (res) {
            return res;
        }
    }
    return NULL;
}
