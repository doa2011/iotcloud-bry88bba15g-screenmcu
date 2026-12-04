/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "album_mode.h"
#include <string.h>
#define ALBUM_START_GRACE_MS 30000u
void album_policy_default(album_policy *p) {
  *p=(album_policy){.above_schedule=true,.brightness=30,
    .exit_mask=ALBUM_EXIT_DOUBLE|ALBUM_EXIT_MANUAL_PAGE,
    .external_minutes=0,.battery_minutes=5,.transition=ALBUM_TRANSITION_CROSSFADE,.transition_ms=300};
}
bool album_policy_valid(const album_policy *p) {
  return p && p->brightness>=1 && p->brightness<=100 &&
    p->external_minutes<=1440 && p->battery_minutes<=1440 &&
    !(p->exit_mask & ~(ALBUM_EXIT_SINGLE|ALBUM_EXIT_DOUBLE|ALBUM_EXIT_MANUAL_PAGE)) &&\n    p->transition<=ALBUM_TRANSITION_RANDOM && p->transition_ms>=100 && p->transition_ms<=1500;
}
void album_mode_init(album_mode *m) {
  memset(m,0,sizeof(*m));
  album_policy_default(&m->policy);
}
bool album_mode_configure(album_mode *m,const album_policy *p) {
  if(!album_policy_valid(p))return false;
  m->policy=*p;
  if(!p->external_minutes && !p->battery_minutes)m->idle_expired=false;
  return true;
}
bool album_mode_start(album_mode *m,uint32_t session,uint32_t previous_page_id,uint32_t now) {
  if(!session)return false;
  /* Retries never reset the independent display timer or revive a stopped session. */
  if(session==m->session)return m->active;
  if(m->active)return false;
  m->previous_page_id=previous_page_id;
  m->tap_pending=false;
  m->session=session;
  m->active=true;
  album_mode_wake(m,now);
  return true;
}
bool album_mode_stop(album_mode *m,uint32_t session) {
  if(!session || session!=m->session)return false;
  m->active=false;
  m->tap_pending=false;
  return true;
}
void album_mode_wake(album_mode *m,uint32_t now) {
  if(!m->active)return;
  m->wake_at=now;
  m->idle_expired=false;
  m->wake_grace=true;
}
bool album_mode_exit(album_mode *m,unsigned event) {
  if(!m->active || !(m->policy.exit_mask & event))return false;
  m->active=false;
  m->tap_pending=false;
  return true;
}
bool album_mode_timeout(album_mode *m) {
  if(!m || !m->active || !m->idle_expired)return false;
  m->active=false;
  m->tap_pending=false;
  return true;
}
unsigned album_mode_button(album_mode *m,uint32_t now,bool down,bool released,bool wake_only,bool blocked) {
  if(!m->active || blocked || wake_only){m->tap_pending=false;return 0;}
  if(m->tap_pending && (uint32_t)(now-m->tap_at)>350u){
    m->tap_pending=false;
    if(!down && !released && (m->policy.exit_mask&ALBUM_EXIT_SINGLE))return ALBUM_EXIT_SINGLE;
  }
  if(!released)return 0;
  if(m->tap_pending){m->tap_pending=false;return (m->policy.exit_mask&ALBUM_EXIT_DOUBLE)?ALBUM_EXIT_DOUBLE:0;}
  m->tap_pending=true;m->tap_at=now;return 0;
}
album_view album_mode_step(album_mode *m,uint32_t now,bool battery,bool scheduled_off,bool ota) {
  if(!m->active)return ALBUM_INACTIVE;
  /* No album operation may override the update owner. */
  if(ota)return ALBUM_OTA_BLOCKED;
  /* Start the independent idle clock when the power source changes.
   * In particular, unplugging after a long docked session must grant the
   * full battery_minutes interval rather than expiring immediately. */
  if(!m->battery_mode_known || m->battery_mode!=battery){
    m->battery_mode=battery;
    m->battery_mode_known=true;
    m->wake_at=now;
    m->idle_expired=false;
    m->wake_grace=true;
  }
  unsigned minutes=battery?m->policy.battery_minutes:m->policy.external_minutes;
  uint32_t elapsed=now-m->wake_at;
  if(elapsed>=ALBUM_START_GRACE_MS)m->wake_grace=false;
  if(!minutes)m->idle_expired=false;
  else if(elapsed>=minutes*60000u)m->idle_expired=true;
  if(m->idle_expired)return ALBUM_IDLE_OFF;
  if(!m->policy.above_schedule && scheduled_off && !m->wake_grace)
    return ALBUM_SCHEDULE_OFF;
  return ALBUM_VISIBLE;
}
unsigned album_mode_brightness(const album_mode *m,album_view view,unsigned ceiling) {
  if(view!=ALBUM_VISIBLE)return 0;
  return m->policy.brightness<ceiling?m->policy.brightness:ceiling;
}

uint8_t album_mode_choose_transition(album_mode *m,uint32_t seed) {
  if(!m)return ALBUM_TRANSITION_NONE;
  unsigned effect=m->policy.transition;
  if(effect==ALBUM_TRANSITION_RANDOM) {
    uint32_t x=seed ^ m->random_state ^ 0x9e3779b9u;
    x^=x<<13;x^=x>>17;x^=x<<5;
    if(!x)x=0x6d2b79f5u;
    m->random_state=x;
    effect=1u+(x%ALBUM_TRANSITION_COUNT);
    if(effect==m->last_transition)effect=1u+(effect%ALBUM_TRANSITION_COUNT);
  }
  m->last_transition=(uint8_t)effect;
  return (uint8_t)effect;
}
