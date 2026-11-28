/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "album_mode.h"
#include <string.h>
#define ALBUM_START_GRACE_MS 30000u
void album_policy_default(album_policy *p) {
  *p=(album_policy){.above_schedule=true,.brightness=30,
    .exit_mask=ALBUM_EXIT_DOUBLE|ALBUM_EXIT_MANUAL_PAGE,
    .external_minutes=0,.battery_minutes=5};
}
bool album_policy_valid(const album_policy *p) {
  return p && p->brightness>=1 && p->brightness<=100 &&
    p->external_minutes<=1440 && p->battery_minutes<=1440 &&
    !(p->exit_mask & ~(ALBUM_EXIT_SINGLE|ALBUM_EXIT_DOUBLE|ALBUM_EXIT_MANUAL_PAGE));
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
  if(!m->active)m->previous_page_id=previous_page_id;
  m->session=session;
  m->active=true;
  album_mode_wake(m,now);
  return true;
}
bool album_mode_stop(album_mode *m,uint32_t session) {
  if(!session || session!=m->session)return false;
  m->active=false;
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
  return true;
}
album_view album_mode_step(album_mode *m,uint32_t now,bool battery,bool scheduled_off,bool ota) {
  if(!m->active)return ALBUM_INACTIVE;
  /* No album operation may override the update owner. */
  if(ota)return ALBUM_OTA_BLOCKED;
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
