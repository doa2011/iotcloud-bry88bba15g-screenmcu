#include "media.h"
#include "media_wire.h"
#include "stream.h"
#include "media_source.h"
#include "maintenance.h"
#include "runtime.h"
#include <assert.h>
#include <string.h>
#define IRAM
static bool normal_ready;
static uint32_t board_ms, guard_announce_at;
static struct { uint32_t session; } guard;
static screen_maintenance maintenance;
static unsigned baud_changes;
static screen_runtime runtime;
static unsigned board_backlight_percent(void){return 30;}
static bool board_send(void *ctx, const char *p, size_t n) {
  (void)ctx; (void)p; return n != 0;
}
static bool board_uart_baud(uint32_t rate) {
  assert(media_rate_valid(rate)); ++baud_changes; return true;
}
static void board_jpeg_status(uint8_t *p) { memset(p, 0, 4); }
static void board_jpeg_registers(uint8_t *p) { memset(p, 0, 64); }
#include "../platform/swm34s/media_board.inc"

int main(void) {
  guard.session = 123;
  media_uart.packet = media_board_packet;
  media_link_state.rate = 921600;
  media_link_state.ready = true;
  media_link_state.last_ping = 100;
  normal_ready = true;
  // A healthy runtime link must accept the same two-sided baud handshake
  // after normal_ready. Previously the !normal_ready guard rejected this.
  media_link_state.rate = 115200;
  media_link_state.ready = true;
  media_link_state.phase = 0;
  media_link_state.last_ping = board_ms;
  uint8_t baud[5] = {MEDIA_BAUD};
  media_put32(baud + 1, 921600);
  media_board_packet(NULL, MEDIA_LINK, guard.session, 100, baud, sizeof(baud));
  assert(media_link_state.phase == 1 && !media_link_state.ready);
  assert(media_link_state.pending == 921600);
  board_ms += 100;
  media_board_link_poll();
  assert(media_link_state.rate == 921600 && media_link_state.phase == 2);
  assert(baud_changes == 1);
  uint8_t probe[65] = {MEDIA_BAUD_PROBE};
  for (unsigned i = 1; i < sizeof(probe); i++)
    probe[i] = (uint8_t)(i * 73u + 19u);
  media_board_packet(NULL, MEDIA_LINK, guard.session, 101, probe, sizeof(probe));
  assert(media_link_state.phase == 3);
  uint8_t confirm[5] = {MEDIA_BAUD_CONFIRM};
  media_put32(confirm + 1, 921600);
  media_board_packet(NULL, MEDIA_LINK, guard.session, 102, confirm, sizeof(confirm));
  assert(media_link_state.phase == 0 && media_link_state.ready);
  // Runtime changes are rejected if the current link is not healthy.
  media_link_state.ready = false;
  media_put32(baud + 1, 460800);
  media_board_packet(NULL, MEDIA_LINK, guard.session, 103, baud, sizeof(baud));
  assert(media_link_state.phase == 0 && media_link_state.rate == 921600);
  media_link_state.ready = true;
  baud_changes = 0; // Keep the existing heartbeat-timeout assertions isolated.
  // Every raw OTA phase can exceed the media heartbeat timeout. Neither a
  // baud reset nor a socket write may interrupt the maintenance receiver.
  for (unsigned state = 1; state <= 5; state++) {
    maintenance.state = state; board_ms += 40000;
    media_board_link_poll();
    assert(media_link_state.rate == 921600 && !baud_changes);
    assert(media_link_state.last_ping == board_ms);
    uint8_t open[5] = {MEDIA_NET_OPEN};
    assert(!media_board_socket(NULL, open, sizeof(open)));
    media_socket_tx.size = 5; media_board_socket_poll();
    assert(!media_socket_tx.size);
  }
  maintenance.state = 0;
  board_ms += 40000;
  media_resync(&media_uart,board_ms);
  media_board_maintenance_released();
  assert(!media_uart.resync&&!media_uart.active);
  board_ms += 9999; media_board_link_poll();
  assert(!baud_changes && media_link_state.ready);
  media_resync(&media_uart,board_ms);
  board_ms += 2; media_board_link_poll();
  assert(!media_uart.resync&&!media_uart.active);
  assert(baud_changes == 1 && media_link_state.rate == 115200);
  assert(!media_link_state.ready && guard_announce_at == board_ms);
  uint8_t ping[5] = {MEDIA_PING, 1};
  media_board_packet(NULL, MEDIA_LINK, guard.session, 1, ping, sizeof(ping));
  assert(media_link_state.ready);
  media_resync(&media_uart,board_ms);
  board_ms += 10001; media_board_link_poll();
  assert(!media_link_state.ready&&!media_uart.resync&&!media_uart.active);
  assert(!media_feed(&media_uart,'v',board_ms));
  media_board_packet(NULL, MEDIA_LINK, guard.session, 2, ping, sizeof(ping));
  normal_ready = true;
  media_init(&media);stream_init(&stream);media_source_init(&media_source);
  uint8_t push[535]={MEDIA_PUSH_URL};media_put32(push+1,90);media_put32(push+9,1000);push[13]=1;push[14]=30;
  memcpy(push+16,media_source.page,519);push[22]=3;strcpy((char *)push+23,"http://camera.test/event");
  // Verified staging blocks media without consuming a command sequence.
  maintenance.staged=true;
  media_board_packet(NULL,MEDIA_COMMAND,guard.session,10,push,sizeof(push));
  assert(media_count(&media)==0 && media_link_state.command==0);
  assert(!media_board_socket(NULL,push,5));
  maintenance.staged=false;
  media_board_packet(NULL,MEDIA_COMMAND,guard.session,10,push,sizeof(push));
  assert(media_count(&media)==1&&media.last_push_id==90);media.queue[0].remaining=200;
  media_board_packet(NULL,MEDIA_COMMAND,guard.session,10,push,sizeof(push));assert(media.queue[0].remaining==200);
  media_board_packet(NULL,MEDIA_COMMAND,guard.session,11,push,sizeof(push));assert(media.queue[0].remaining==1000);
  uint8_t update[18]={MEDIA_PUSH_UPDATE};media_put32(update+1,90);
  update[16]=MEDIA_UPDATE_DURATION;media_put32(update+9,4000);
  media_board_packet(NULL,MEDIA_COMMAND,guard.session,12,update,sizeof(update));
  assert(media.queue[0].remaining==4000);media.queue[0].remaining=3000;
  media_board_packet(NULL,MEDIA_COMMAND,guard.session,12,update,sizeof(update));
  assert(media.queue[0].remaining==3000); /* Lost reply retries do not renew twice. */
  media_board_packet(NULL,MEDIA_COMMAND,guard.session,13,update,sizeof(update));
  assert(media.queue[0].remaining==4000);
  // Old clients must retain the original status length; new clients opt in.
  uint8_t status[MEDIA_PACKET_MAX];
  const size_t legacy=MEDIA_STATUS_BYTES+MEDIA_STREAM_STATUS_BYTES+MEDIA_DECODER_DETAIL_BYTES;
  assert(media_board_status(status,sizeof(status))==legacy && status[31]==7);
  uint8_t ping6[6]={MEDIA_PING,1,0,0,0,1};
  media_board_packet(NULL,MEDIA_LINK,guard.session,14,ping6,sizeof(ping6));
  assert(media_board_status(status,sizeof(status))==legacy+MEDIA_ALBUM_MODE_STATUS_BYTES);
  uint8_t start[5]={MEDIA_ALBUM_MODE_START,123};
  maintenance.staged=true;
  media_board_packet(NULL,MEDIA_COMMAND,guard.session,15,start,sizeof(start));
  assert(!media.album.active);
  maintenance.staged=false;
  media_board_packet(NULL,MEDIA_COMMAND,guard.session,15,start,sizeof(start));
  assert(media.album.active && media.album.session==123);
  assert(media_board_status(status,sizeof(status))==legacy+MEDIA_ALBUM_MODE_STATUS_BYTES);
  assert(status[legacy+16]==1 && status[legacy+17]==7 && status[legacy+18]==30);
  assert(status[legacy+19]==ALBUM_TRANSITION_CROSSFADE);
  assert((status[legacy+20]|(unsigned)status[legacy+21]<<8)==300);
  media_board_packet(NULL,MEDIA_LINK,guard.session,16,ping,sizeof(ping));
  assert(media_board_status(status,sizeof(status))==legacy);
}
