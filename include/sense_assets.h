#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Immutable caller-owned SDRAM/host memory, no implicit flash access.
 * Unmount before releasing or modifying the memory. */
typedef struct {const uint8_t *data;uint16_t width,height;} sense_sprite;
bool sense_assets_mount(const void *,size_t);
void sense_assets_unmount(void);
bool sense_assets_get(unsigned id,sense_sprite *);
/* Ready-only lookup: no scheduling or changes to diagnostics. */
bool sense_assets_peek(unsigned id,sense_sprite *);
unsigned sense_assets_generation(void);
typedef struct {uint32_t bank,entries,bytes,hits,misses,errors,draws,tracks;} sense_asset_diag;
void sense_assets_diagnostics(sense_asset_diag *);
void sense_assets_frame(unsigned tracks);
void sense_assets_tracks(unsigned tracks);
/* Read-only, explicitly bounded storage. No NOR erase/program callback.
 * Each poll reads at most 256 bytes; get() never performs storage I/O.
 * Ready pointers remain valid until select(), bind(), mount(), unmount(),
 * or shared-cache ownership changes. All access is serialized by foreground.
 * A bounded arena retains selected sprites; misses fall back to vectors. */
typedef bool (*sense_read_fn)(void *,uint32_t,void *,size_t);
#define SENSE_READ_SLICE 256u
#define SENSE_CACHE_BYTES 16384u
#define SENSE_HD_CLOCK_BYTES 244440u
#define SENSE_HD_SOFT_BYTES 41472u
#define SENSE_HD_WORK_BYTES (SENSE_HD_CLOCK_BYTES+SENSE_HD_SOFT_BYTES)
#define SENSE_HD_RGB_BYTES (480u*864u*2u)
/* Renderer-owned tail of the leased media arena. Revocation hook runs before
 * media can write it; no LVGL dependency in the cache owner. */
void *sense_assets_hd_workspace(void);
void sense_assets_set_release_hook(void (*hook)(void));
/* Borrow media RGB storage, not compressed JPEG or display scan buffers.
 * Return true only on an ownership transition; revoke before media writes. */
bool sense_assets_cache_claim(void *arena,size_t bytes);
bool sense_assets_cache_release(const void *arena);
bool sense_assets_bind(sense_read_fn,void *,uint32_t base,uint32_t capacity);
void sense_assets_select(unsigned key);
bool sense_assets_poll(void);
/* Queue one missing sprite from a scene range while shared cache is leased.
 * Never read NOR here; true means a load is already pending or newly queued. */
bool sense_assets_prefetch(unsigned first,unsigned last);
enum {
 SENSE_ASSET_CLOUD_1=15,
 SENSE_ASSET_GLASS_1=39,
 SENSE_ASSET_LIGHTNING_1=49,
 SENSE_ASSET_SNOW_1=70,
 SENSE_ASSET_ICICLE_1=31,
 SENSE_ASSET_RAIN=53,
 SENSE_ASSET_WIPER=54,
 SENSE_ASSET_STREAKS=64,
 SENSE_ASSET_FROST_LEFT=29,
 SENSE_ASSET_FROST_RIGHT=30,
 SENSE_ASSET_ICON_1=77,
 SENSE_ASSET_ICON_3=96,
 SENSE_ASSET_ICON_7=119,
 SENSE_ASSET_ICON_12=79,
 SENSE_ASSET_ICON_15=82,
 SENSE_ASSET_ICON_22=90,
 SENSE_ASSET_ICON_11=78,
 SENSE_ASSET_ICON_5=113,
 SENSE_ASSET_ICON_32=99,
 SENSE_ASSET_NIGHT=100,
 SENSE_ASSET_NIGHT_CLOUD=102,
 SENSE_ASSET_CLOUD_2=16,
 SENSE_ASSET_CLOUD_3=17,
 SENSE_ASSET_CLOUD_4=18,
 SENSE_ASSET_CLOUD_5=19,
 SENSE_ASSET_CLOUD_6=20,
 SENSE_ASSET_CLOUD_7=21,
 SENSE_ASSET_CLOUD_8=22,
 SENSE_ASSET_CLOUD_9=23,
 SENSE_ASSET_GLASS_2=40,
 SENSE_ASSET_GLASS_3=41,
 SENSE_ASSET_GLASS_4=42,
 SENSE_ASSET_GLASS_5=43,
 SENSE_ASSET_GLASS_6=44,
 SENSE_ASSET_GLASS_7=45,
 SENSE_ASSET_LIGHTNING_2=50,
 SENSE_ASSET_LIGHTNING_3=51,
 SENSE_ASSET_SNOW_2=71,
 SENSE_ASSET_SNOW_3=72,
 SENSE_ASSET_SNOW_4=73,
 SENSE_ASSET_SNOW_5=74,
 SENSE_ASSET_ICICLE_2=32,
 SENSE_ASSET_ICICLE_3=33
};

/* Explicitly claimed Sense bank. Last sector is a durable ownership journal,
 * never part of payload or normal erase. Header magic is published last. */
#define SCREEN_MSG_SENSE 0x39u
#define SCREEN_MSG_SENSE_STATUS 0x3au
#define SENSE_NOR_BASE 0xf00000u
#define SENSE_NOR_BYTES 0x100000u
#define SENSE_NOR_SECTOR 4096u
#define SENSE_PAYLOAD_BYTES (SENSE_NOR_BYTES-SENSE_NOR_SECTOR)
#define SENSE_OWNER_ADDR (SENSE_NOR_BASE+SENSE_PAYLOAD_BYTES)
/* The transfer lease is an inactivity timer, not a total upload duration.
 * Every successfully written and read-back-verified chunk renews it. */
#define SENSE_TRANSFER_IDLE_TIMEOUT_MS 60000u
enum { SENSE_INSTALL_IDLE, SENSE_INSTALL_READY, SENSE_INSTALL_OCCUPIED,
       SENSE_INSTALL_IO, SENSE_INSTALL_TIMEOUT, SENSE_INSTALL_INVALID,
       SENSE_INSTALL_TRANSFER, SENSE_INSTALL_SCAN };
typedef struct {
 sense_read_fn read;
 bool (*write)(void *,uint32_t,const void *,size_t);
 bool (*erase)(void *,uint32_t,size_t);
 void *context;
 uint32_t total,received,expected,crc,scanned,deadline,erase_until,last_progress_ms;
 uint8_t header[16],state;
 bool replacing,erasing;
} sense_install_state;
extern sense_install_state sense_install;
bool sense_install_busy(void);
void sense_install_cancel(void);
void sense_install_poll(uint32_t);
bool sense_install_receive(const uint8_t *,size_t,uint32_t,bool,uint8_t[20]);
