/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "album_mode.h"
#include <assert.h>
#include <stdint.h>
int main(void) {
  album_mode m; album_mode_init(&m);\n  assert(m.policy.transition==ALBUM_TRANSITION_CROSSFADE && m.policy.transition_ms==300);\n  album_policy invalid=m.policy;invalid.transition=12;assert(!album_policy_valid(&invalid));\n  invalid=m.policy;invalid.transition_ms=99;assert(!album_policy_valid(&invalid));\n  m.policy.transition=ALBUM_TRANSITION_RANDOM;\n  unsigned last=0;for(unsigned i=0;i<40;i++){unsigned next=album_mode_choose_transition(&m,0x12345678u+i);assert(next>=1&&next<=ALBUM_TRANSITION_COUNT&&next!=last);last=next;}\n  m.policy.transition=ALBUM_TRANSITION_CROSSFADE;assert(album_mode_choose_transition(&m,1)==ALBUM_TRANSITION_CROSSFADE);
  assert(album_mode_step(&m,0,false,true,false)==ALBUM_INACTIVE);
  assert(!album_mode_start(&m,0,12,0));
  assert(album_mode_start(&m,11,12,100));
  assert(m.previous_page_id==12);
  assert(album_mode_step(&m,100,false,true,false)==ALBUM_VISIBLE);
  assert(album_mode_step(&m,1000000,false,true,false)==ALBUM_VISIBLE);
  assert(album_mode_brightness(&m,ALBUM_VISIBLE,20)==20);
  assert(album_mode_brightness(&m,ALBUM_OTA_BLOCKED,100)==0);
  assert(!album_mode_exit(&m,ALBUM_EXIT_SINGLE));
  assert(album_mode_step(&m,1000000,false,true,true)==ALBUM_OTA_BLOCKED && m.active);
  assert(album_mode_stop(&m,11));
  assert(!album_mode_start(&m,11,99,0));
  album_policy p=m.policy;p.above_schedule=false;p.external_minutes=2;
  assert(album_mode_configure(&m,&p));
  assert(album_mode_start(&m,22,88,200));
  assert(!album_mode_start(&m,99,55,300));
  assert(!album_mode_button(&m,220,false,true,true,false));
  assert(!m.tap_pending);
  assert(!album_mode_button(&m,300,false,true,false,false));
  assert(album_mode_button(&m,450,false,true,false,false)==ALBUM_EXIT_DOUBLE);
  assert(album_mode_step(&m,200,false,true,false)==ALBUM_VISIBLE);
  assert(album_mode_step(&m,30199,false,true,false)==ALBUM_VISIBLE);
  assert(album_mode_step(&m,30200,false,true,false)==ALBUM_SCHEDULE_OFF && m.active);
  assert(album_mode_step(&m,40000,false,false,false)==ALBUM_VISIBLE);
  assert(album_mode_start(&m,22,99,90000) && m.wake_at==200 && m.previous_page_id==88);
  assert(album_mode_step(&m,120200,false,false,false)==ALBUM_IDLE_OFF && m.active);
  assert(album_mode_step(&m,130000,false,true,false)==ALBUM_IDLE_OFF && m.active);
  assert(album_mode_timeout(&m) && !m.active && !m.tap_pending);
  assert(!album_mode_timeout(&m));
  assert(album_mode_start(&m,23,88,140000));
  album_mode_wake(&m,140000);
  assert(album_mode_step(&m,140000,false,true,false)==ALBUM_VISIBLE);
  assert(!album_mode_stop(&m,11));
  assert(album_mode_exit(&m,ALBUM_EXIT_DOUBLE) && !m.active);
  assert(album_mode_start(&m,33,55,UINT32_MAX-1000u));
  assert(album_mode_step(&m,58999,true,false,false)==ALBUM_VISIBLE);
  assert(m.wake_at==58999u);
  assert(album_mode_step(&m,358999,true,false,false)==ALBUM_IDLE_OFF && m.active);
  assert(album_mode_exit(&m,ALBUM_EXIT_MANUAL_PAGE));
  /* A long docked session with external timeout disabled must receive a full
   * five minutes after unplugging, not inherit time elapsed on the dock. */
  p.external_minutes=0;p.battery_minutes=5;
  assert(album_mode_configure(&m,&p));
  assert(album_mode_start(&m,44,55,400000));
  assert(album_mode_step(&m,400000,false,false,false)==ALBUM_VISIBLE);
  assert(album_mode_step(&m,760000,false,false,false)==ALBUM_VISIBLE);
  assert(album_mode_step(&m,760000,true,false,false)==ALBUM_VISIBLE && m.wake_at==760000u);
  assert(album_mode_step(&m,1059999,true,false,false)==ALBUM_VISIBLE);
  assert(album_mode_step(&m,1060000,true,false,false)==ALBUM_IDLE_OFF && m.active);
  assert(album_mode_timeout(&m) && !m.active);
  p.brightness=0;assert(!album_mode_configure(&m,&p));
  return 0;
}
