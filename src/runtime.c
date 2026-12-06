#include "runtime.h"
#include "wallpaper.h"
#include "font_bank.h"
#include "sense_assets.h"
#include "power.h"
#include "media.h"
#include "sense_animation.h"
#include <string.h>
static bool module_reply(screen_runtime *s, const uint8_t *payload) {
  if (!s->caps.ready || !(s->caps.capabilities & SCREEN_CAP_MODULE_CONTROL) ||
      !s->send || s->tx_sequence == UINT32_MAX) return false;
  char wire[128];
  size_t n = screen_link_encode(wire, sizeof(wire), s->caps.session,
          s->tx_sequence + 1, payload, SCREEN_MODULE_STATUS_BYTES);
  if (!n || !s->send(s->context, wire, n)) return false;
  s->tx_sequence++; return true;
}
bool screen_runtime_module_report(screen_runtime *s) {
  uint8_t reply[SCREEN_MODULE_STATUS_BYTES];
  screen_module_status(&s->module, s->now, 0, 0, reply);
  return module_reply(s, reply);
}
bool screen_runtime_page_report(screen_runtime *s,uint32_t request,unsigned status){
  if(!s->caps.ready||!(s->caps.capabilities&SCREEN_CAP_PAGE_CONTROL)||
      !s->send||s->tx_sequence==UINT32_MAX)return false;
  uint8_t p[SCREEN_PAGE_STATUS_BYTES]={SCREEN_MSG_PAGE_STATUS,1,status,s->model.asleep?1:0};
  scene_put32(p+4,request);p[8]=s->model.page+1;p[10]=s->model.scene.pages;
  for(unsigned i=0;i<s->model.scene.pages;i++)if(s->model.scene.page[i].enabled)p[9]|=1u<<i;
  scene_put32(p+12,s->model.scene.revision);
  char wire[128];size_t n=screen_link_encode(wire,sizeof(wire),s->caps.session,
                                          s->tx_sequence+1,p,sizeof(p));
  if(!n||!s->send(s->context,wire,n))return false;
  ++s->tx_sequence;return true;
}
static bool page_request(screen_runtime *s,const uint8_t *p,size_t n){
  if(!screen_page_request_valid(p,n))return false;
  unsigned status=0,target=s->model.page;
  if(p[2]&&s->model.ota)status=2;
  else if(p[2]==1){
    target=p[8]-1;
    if(target>=s->model.scene.pages||!s->model.scene.page[target].enabled)status=1;
  }else if(p[2]>=2){
    for(unsigned i=0;i<s->model.scene.pages;i++){
      target=(target+s->model.scene.pages+(p[2]==2?1:-1))%s->model.scene.pages;
      if(s->model.scene.page[target].enabled)break;
    }
  }
  if(p[2]&&!status && media.album.active &&
     !media_album_mode_exit(&media,ALBUM_EXIT_MANUAL_PAGE))status=2;
  if(p[2]&&!status){s->model.page=target;s->model.asleep=false;s->reminder_wake=true;}
  screen_runtime_page_report(s,scene_u32(p+4),status);return true;
}
/* Version 2 of the Sense transport is read-only diagnostics plus temporary
 * preview. It does not share the install receipt or write NOR. */
static void sense_preview_stop(screen_runtime *s){
 if(s->sense_preview){s->model.weather=s->sense_real_weather;s->model.weather_preview=s->sense_preview=0;}
}
static bool sense_preview_request(screen_runtime *s,const uint8_t *p,size_t n){
 if(n!=12||p[1]!=2||p[2]>2||p[3]||!scene_u32(p+4))return false;
 unsigned mode=scene_u32(p+8),status=0;
 if((p[2]==1&&(mode<1||mode>8))||(p[2]!=1&&mode))return false;
 if(p[2]==2)sense_preview_stop(s);
 if(p[2]==1){
  if(s->model.ota||font_bank.active||wallpaper.active||sense_install_busy()||
     media.active||media.album.active||media_current(&media)||
      (s->display.configured ? s->display.target==0 : s->model.asleep)||s->model.page!=0)status=1;
  else {
   if(!s->sense_preview)s->sense_real_weather=s->model.weather;
   static const uint8_t icons[]={0,1,2,3,4,4,5,1,6};
   static const char *texts[]={"","Clear sky","Partly cloudy","Overcast","Heavy rain","Thunderstorm","Snow","Clear sky","Fog"};
   screen_weather v={0};v.valid=true;v.at=s->now;v.ttl=60000;v.fields=1;
   v.icon=icons[mode];v.temperature=mode==6?-1:14;
   strcpy(v.provider,mode==7?"sense-test-night":"sense-test-day");
   strcpy(v.location,"动画预览");strcpy(v.text,texts[mode]);
   s->model.weather_preview=s->sense_preview=(uint8_t)mode;s->model.weather=v;
  }
 }
 sense_asset_diag d;sense_assets_diagnostics(&d);
 uint8_t out[44]={SCREEN_MSG_SENSE_STATUS,2,(uint8_t)status,s->sense_preview};
 scene_put32(out+4,scene_u32(p+4));
 uint32_t elapsed=s->now-s->model.weather.at;
 scene_put32(out+8,s->sense_preview&&elapsed<60000?60000-elapsed:0);
 scene_put32(out+12,d.bank);scene_put32(out+16,d.entries);scene_put32(out+20,d.bytes);
 scene_put32(out+24,d.hits);scene_put32(out+28,d.misses);scene_put32(out+32,d.errors);
 scene_put32(out+36,d.draws);scene_put32(out+40,d.tracks);
 char reply[160];size_t len=screen_link_encode(reply,sizeof(reply),s->caps.session,++s->tx_sequence,out,sizeof(out));
 if(len&&s->send)s->send(s->context,reply,len);
 return true;
}
static bool weather_performance_reply(screen_runtime *s,const uint8_t *request,uint8_t status){
 if(!s||!request||!s->caps.ready||!s->send||s->tx_sequence==UINT32_MAX)return false;
 sense_weather_perf_stats stats;sense_weather_perf_get(&stats);const screen_weather_performance *v=&s->model.weather_performance;
 uint8_t out[SCREEN_WEATHER_PERFORMANCE_STATUS_BYTES]={SCREEN_MSG_WEATHER_PERFORMANCE_STATUS,1,status,v->mode,v->complexity,(uint8_t)v->interval_ms,(uint8_t)(v->interval_ms>>8),(uint8_t)stats.effective_interval_ms,(uint8_t)(stats.effective_interval_ms>>8)};
 /* Reserved bytes advertise optional two-byte SET suffix to updated peers. */
 out[9]=0xc1;out[10]=s->model.play_seconds;out[11]=s->model.quiet_minutes;
 scene_put32(out+12,scene_u32(request+8));scene_put32(out+16,stats.draw_calls);scene_put32(out+20,stats.draw_total_us);scene_put32(out+24,stats.draw_max_us);scene_put32(out+28,stats.draw_pixels);
  out[32]=(uint8_t)stats.actual_fps_x10;out[33]=(uint8_t)(stats.actual_fps_x10>>8);out[34]=stats.active_particles;scene_put32(out+36,stats.frames);
 char wire[160];size_t n=screen_link_encode(wire,sizeof(wire),s->caps.session,s->tx_sequence+1,out,sizeof(out));
 if(!n||!s->send(s->context,wire,n))return false;
 ++s->tx_sequence;
 return true;
}
static void receive(void *context, const char *line, size_t length) {
  screen_runtime *s = context;
  if (length == sizeof("+screen_link_reset:1") - 1 &&
      !memcmp(line, "+screen_link_reset:1",
              sizeof("+screen_link_reset:1") - 1)) {
    sense_preview_stop(s);
    screen_module_restore(&s->module);
    screen_caps_reset(&s->caps);
    s->last_sequence = s->tx_sequence = 0;
    s->offered = false;
    s->diag_pending = false;
    s->display.configured = false;
    s->model.home_page_id = 0;
    return;
  }
  if (length >= 13 && !memcmp(line, "+screen_caps:", 13)) {
    if (!s->caps.ready && screen_caps_accept(&s->caps, line, length)) {
      s->last_sequence = s->tx_sequence = 0;
    }
    return;
  }
  if (length >= 11 && !memcmp(line, "screen_ext ", 11)) {
    uint8_t payload[SCREEN_LINK_CHUNK];
    size_t used = sizeof(payload);
    uint32_t session, seq;
    if (!s->caps.ready ||
        !screen_link_decode(line, length, &session, &seq, payload, &used) ||
        session != s->caps.session || seq <= s->last_sequence)
      return;
    bool ok = false;
    if(used&&payload[0]==SCREEN_MSG_PAGE_REQUEST&&(s->caps.capabilities&SCREEN_CAP_PAGE_CONTROL)){
      ok=page_request(s,payload,used);
    }else if(used&&payload[0]==SCREEN_MSG_WEATHER_PERFORMANCE&&(s->caps.capabilities&SCREEN_CAP_WEATHER_PERFORMANCE)){
      bool cycle=used==14 && payload[2]==SCREEN_WEATHER_PERFORMANCE_SET && payload[12]!=0;
      ok=screen_weather_performance_request_valid(payload,cycle?12:used);
      if(ok&&cycle){s->model.play_seconds=payload[12];s->model.quiet_minutes=payload[13];}
      if(ok&&payload[2]==SCREEN_WEATHER_PERFORMANCE_SET){
        screen_weather_performance candidate={payload[3],payload[4],(uint16_t)(payload[5]|(uint16_t)payload[6]<<8)};
        s->model.weather_performance=candidate;
      }
      if(ok)weather_performance_reply(s,payload,0);
    }else if (used && payload[0] == SCREEN_MSG_DIAG_REQUEST &&
        (s->caps.capabilities & SCREEN_CAP_DISPLAY_DIAG)) {
      ok = !s->diag_pending && screen_diag_request_valid(payload,used);
      if(ok){memcpy(s->diag_request,payload,used);s->diag_pending=true;}
    } else if (used && payload[0] == SCREEN_MSG_APPEARANCE &&
        (s->caps.capabilities & SCREEN_CAP_APPEARANCE)) {
      ok = used==1+APPEARANCE_BYTES && (!payload[57]||(s->caps.capabilities&SCREEN_CAP_LANGUAGE)) &&
           (!payload[58]||(s->caps.capabilities&SCREEN_CAP_PAGE_RAIL)) && appearance_decode(&s->model.appearance,payload+1,used-1);
      if(ok)wallpaper.wanted=s->model.appearance.wallpaper;
      uint8_t ack[7]={SC_MSG_ACK,SCREEN_MSG_APPEARANCE,ok?0:1};
      scene_put32(ack+3,s->model.appearance.revision);
      char reply[128];size_t n=screen_link_encode(reply,sizeof(reply),s->caps.session,
                               ++s->tx_sequence,ack,sizeof(ack));
      if(n&&s->send)s->send(s->context,reply,n);
    } else if (used && payload[0] == SCREEN_MSG_SENSE &&
               (s->caps.capabilities & SCREEN_CAP_SENSE_INSTALL)) {
      if(used>=2&&payload[1]==2){
        ok=sense_preview_request(s,payload,used);
      }else{
      uint8_t status[20];
      ok=sense_install_receive(payload,used,s->now,s->model.ota||font_bank.active||
          wallpaper.active||media.active||media.album.active||media_current(&media),status);
      char reply[128];size_t n=ok?screen_link_encode(reply,sizeof(reply),s->caps.session,
                               ++s->tx_sequence,status,sizeof(status)):0;
      if(n&&s->send)s->send(s->context,reply,n);
      }
    } else if (used && payload[0] == SCREEN_MSG_FONT &&
               (s->caps.capabilities & SCREEN_CAP_FONT_BANK)) {
      uint8_t status[20];
      /* NOR writers cannot overlap, even for direct extension clients. */
      if(used>2&&payload[2]==1&&(wallpaper.active||sense_install_busy()))return;
      ok=font_bank_receive(&font_bank,payload,used,status);
      char reply[128];size_t n=ok?screen_link_encode(reply,sizeof(reply),s->caps.session,
                              ++s->tx_sequence,status,sizeof(status)):0;
      if(n&&s->send)s->send(s->context,reply,n);
    } else if (used && payload[0] == SCREEN_MSG_WALLPAPER &&
               (s->caps.capabilities & SCREEN_CAP_WALLPAPER)) {
      if(used>2&&payload[2]==1&&(font_bank.active||sense_install_busy()))return;
      uint8_t status[20];ok=wallpaper_receive(&wallpaper,payload,used,status);
      char reply[128];size_t n=ok?screen_link_encode(reply,sizeof(reply),s->caps.session,
                              ++s->tx_sequence,status,sizeof(status)):0;
      if(n&&s->send)s->send(s->context,reply,n);
    } else if (used && payload[0] == SCREEN_MSG_MODULE_REQUEST &&
        (s->caps.capabilities & SCREEN_CAP_MODULE_CONTROL)) {
      uint8_t reply[SCREEN_MODULE_STATUS_BYTES];
      ok = screen_module_request(&s->module, payload, used, s->now, reply);
      if (ok) module_reply(s, reply);
    } else if (used && payload[0] == SCREEN_MSG_POLICY &&
        (s->caps.capabilities & SCREEN_CAP_DISPLAY)) {
      display_policy candidate;
      ok = (used > 1 && (payload[1] == 1 ||
            (s->caps.capabilities & SCREEN_CAP_PAGE_POLICY))) &&
           display_policy_decode(&candidate, payload, used);
      if (ok) {
        display_configure(&s->display, &candidate, s->now);
        s->model.home_page_id = candidate.home_page_id;
      }
      uint8_t ack[7] = {SC_MSG_ACK, SCREEN_MSG_POLICY, ok ? 0 : 1};
      scene_put32(ack + 3, s->display.policy.revision);
      char reply[128];
      size_t n = screen_link_encode(reply, sizeof(reply), s->caps.session,
                                    ++s->tx_sequence, ack, sizeof(ack));
      if (n && s->send) s->send(s->context, reply, n);
    } else
    if (used && payload[0] >= SC_MSG_BEGIN && payload[0] <= SC_MSG_COMMIT &&
        (s->caps.capabilities & SCREEN_CAP_SCENE)) {
      bool title_ok=true;
      if(payload[0]==SC_MSG_COMMIT && !(s->caps.capabilities&SCREEN_CAP_HIDE_TITLE) &&
         s->scene_transfer.total==SCENE_BYTES)
        for(unsigned i=0;i<s->scene_transfer.bytes[9] && i<SCENE_ITEMS;i++)
          if(s->scene_transfer.bytes[304+288*i+83])title_ok=false;
      bool points_ok=true;
      if(payload[0]==SC_MSG_COMMIT && !(s->caps.capabilities&SCREEN_CAP_CHART_POINTS) && s->scene_transfer.total==SCENE_BYTES)
        for(unsigned i=0;i<s->scene_transfer.bytes[9]&&i<SCENE_ITEMS;i++)
          if(s->scene_transfer.bytes[304+288*i+84]||s->scene_transfer.bytes[304+288*i+85])points_ok=false;
      bool compact_ok=true;
      if(payload[0]==SC_MSG_COMMIT && !(s->caps.capabilities&SCREEN_CAP_IMAGE) && s->scene_transfer.total==SCENE_BYTES)
        for(unsigned i=0;i<s->scene_transfer.bytes[9]&&i<SCENE_ITEMS;i++)if(s->scene_transfer.bytes[304+288*i+3]==SC_IMAGE)compact_ok=false;
      if(payload[0]==SC_MSG_COMMIT && !(s->caps.capabilities&SCREEN_CAP_COMPACT_WIDGETS) && s->scene_transfer.total==SCENE_BYTES)
        for(unsigned i=0;i<s->scene_transfer.bytes[9]&&i<SCENE_ITEMS;i++) {
          const uint8_t *p=s->scene_transfer.bytes+304+288*i;
          scene_item item={.type=p[3],.w=p[7],.h=p[8]};
          if(scene_requires_compact(&item))compact_ok=false;
        }
      ok = compact_ok && points_ok && title_ok && !(payload[0] == SC_MSG_BEGIN && used == 13 &&
             scene_u32(payload + 5) == SCENE_BYTES &&
             !(s->caps.capabilities & SCREEN_CAP_SCENE_V3)) &&
           scene_receive(&s->scene_transfer, &s->model.scene, payload, used);
      uint8_t ack[7] = {SC_MSG_ACK, payload[0], ok ? 0 : 1};
      scene_put32(ack + 3, s->model.scene.revision);
      char reply[128];
      size_t n = screen_link_encode(reply, sizeof(reply), s->caps.session,
                                    ++s->tx_sequence, ack, sizeof(ack));
      if (n && s->send)
        s->send(s->context, reply, n);
      if (ok && payload[0] == SC_MSG_COMMIT) {
        s->model.page = 0;
        memset(s->model.data, 0, sizeof(s->model.data));
      }
    } else if (used && payload[0] == SC_MSG_SERIES &&
               (s->caps.capabilities & SCREEN_CAP_SCENE_V3)) {
      uint16_t id = used > 3 ? (uint16_t)(payload[2] | payload[3] << 8) : 0;
      for (unsigned i = 0; i < s->model.scene.count; i++)
        if (s->model.scene.item[i].id == id) {
          ok = scene_series_receive(&s->model.data[i], payload, used, s->now);
          break;
        }
    } else if (used && payload[0] == SC_MSG_DATA &&
               (s->caps.capabilities & SCREEN_CAP_SCENE)) {
      uint16_t id = used > 2 ? (uint16_t)(payload[1] | payload[2] << 8) : 0;
      for (unsigned i = 0; i < s->model.scene.count; i++)
        if (s->model.scene.item[i].id == id) {
          ok = scene_data_receive(&s->model.data[i], payload, used, s->now);
          break;
        }
    } else if (used && payload[0] == SC_MSG_WEATHER &&
               (s->caps.capabilities & SCREEN_CAP_SERVICES))
      ok = weather_receive(s->sense_preview?&s->sense_real_weather:&s->model.weather, payload, used, s->now);
    else if (used && payload[0] == SC_MSG_REMINDER &&
             (s->caps.capabilities & SCREEN_CAP_SERVICES)) {
      ok = reminder_receive(s->model.reminders, payload, used);
      if (ok && reminder_should_wake(payload[9], s->model.dnd, s->model.ota)) {
        s->model.asleep = false;
        s->reminder_wake = true;
        for (unsigned i = 0; i < s->model.scene.count; i++)
          if (s->model.scene.item[i].type == SC_REMINDERS) {
            s->model.page = s->model.scene.item[i].page;
            break;
          }
      }
    } else if (used == 7 && payload[0] == SC_MSG_CLOCK &&
               (s->caps.capabilities & SCREEN_CAP_SERVICES)) {
      uint32_t epoch = scene_u32(payload + 1);
      int16_t offset = (int16_t)(payload[5] | payload[6] << 8);
      ok = screen_runtime_clock(s, epoch, offset, s->now, true);
    } else if (s->caps.capabilities & SCREEN_CAP_WIDGETS)
      ok = screen_widget_apply(&s->model.external, payload, used, s->now);
    if (ok)
      s->last_sequence = seq;
    return;
  }
  if (s->factory)
    s->factory(s->context, line, length);
}
void screen_runtime_init(screen_runtime *s) {
  screen_init(&s->model);
  memset(&s->sense_real_weather,0,sizeof(s->sense_real_weather));s->model.weather_preview=s->sense_preview=0;
  memset(&s->display, 0, sizeof(s->display));
  s->reminder_wake = false;
  screen_caps_reset(&s->caps);
  s->last_sequence = 0;
  s->tx_sequence = 0;
  s->now = 0;
  s->clock_epoch = 0;
  s->clock_at = 0;
  s->clock_revision = s->network_clock_at = 0;
  s->network_clock = false;
  s->timezone = 480;
  s->offered = false;
    s->diag_pending = false;
  memset(&s->scene_transfer, 0, sizeof(s->scene_transfer));
  memset(&s->sht, 0, sizeof(s->sht));
  s->sensor_config_valid = false;
  screen_module_init(&s->module, NULL, NULL, NULL);
  calibration_init(&s->calibration);
  sensor_air_init(&s->air,0);s->tvoc_warmup_minutes=-1;
  s->tvoc_wait_measurement=false;
  screen_link_init(&s->parser, receive, s);
}
bool screen_runtime_offer(screen_runtime *s, uint32_t nonce) {
  if (s->offered || !nonce || !s->send)
    return false;
  char line[80];
  screen_caps previous = s->caps;
  size_t used = screen_caps_offer(&s->caps, line, sizeof(line), nonce,
                                  SCREEN_CAP_WIDGETS | SCREEN_CAP_SCENE |
                                      SCREEN_CAP_SERVICES | SCREEN_CAP_BACKLIGHT |
                                      SCREEN_CAP_DISPLAY | SCREEN_CAP_SCENE_V3 |
                                      SCREEN_CAP_VALUE_MODE | SCREEN_CAP_RESPONSIVE |
                                      SCREEN_CAP_MODULE_CONTROL | SCREEN_CAP_APPEARANCE |
                                      SCREEN_CAP_WALLPAPER | SCREEN_CAP_MULTI_UNITS |
                                      SCREEN_CAP_HIDE_TITLE | SCREEN_CAP_FONT_BANK |
                                      SCREEN_CAP_LANGUAGE | SCREEN_CAP_CHART_POINTS | SCREEN_CAP_PAGE_RAIL | SCREEN_CAP_RESOURCE_IO | SCREEN_CAP_DISPLAY_DIAG | SCREEN_CAP_PAGE_CONTROL | SCREEN_CAP_COMPACT_WIDGETS | SCREEN_CAP_MEDIA | SCREEN_CAP_IMAGE | SCREEN_CAP_BINARY_LINK | SCREEN_CAP_URL_PUSH | SCREEN_CAP_PUSH_UPDATE | SCREEN_CAP_PUSH_POLICY | SCREEN_CAP_PAGE_POLICY | SCREEN_CAP_WEATHER_ICON | SCREEN_CAP_SENSE_INSTALL | SCREEN_CAP_WEATHER_PERFORMANCE);
  if (!used || !s->send(s->context, line, used)) {
    screen_caps_reset(&s->caps);
    return false;
  }
  if (previous.ready && previous.session == nonce)
    s->caps = previous;
  s->offered = true;
  return true;
}
bool screen_runtime_backlight(screen_runtime *s, unsigned requested,
                              unsigned ceiling, unsigned applied, bool asleep) {
  uint8_t payload[SCREEN_BACKLIGHT_BYTES];
  if (!s || !s->caps.ready ||
      !(s->caps.capabilities & SCREEN_CAP_BACKLIGHT) || !s->send ||
      s->tx_sequence == UINT32_MAX ||
      !screen_backlight_encode(payload, requested, ceiling, applied, asleep))
    return false;
  char wire[128];
  size_t n = screen_link_encode(wire, sizeof(wire), s->caps.session,
                                s->tx_sequence + 1, payload, sizeof(payload));
  if (!n || !s->send(s->context, wire, n))
    return false;
  s->tx_sequence++;
  return true;
}
bool screen_runtime_display_report(screen_runtime *s, unsigned normal,
                                   unsigned ceiling, unsigned applied,
                                   unsigned temporary_target) {
  unsigned target = s && s->model.ota ? SCREEN_OTA_BRIGHTNESS :
                    s ? s->display.target : 0;
  bool album = s && media.album.active && !s->model.ota;
  if(album)target=album_mode_brightness(&media.album,media.album_view_state,100);
  bool override = s && !s->model.ota && temporary_target;
  if (override && target < temporary_target) target = temporary_target;
  if (!s || !s->display.configured || !s->caps.ready || !s->send ||
      !(s->caps.capabilities & SCREEN_CAP_DISPLAY) ||
      s->tx_sequence == UINT32_MAX || normal > 100 || ceiling > 100 ||
      applied > ceiling || applied > target || temporary_target > 100 || s->model.page >= 8)
    return false;
  uint8_t payload[13] = {SCREEN_MSG_BACKLIGHT, 2, normal, ceiling, applied,
                         (s->model.ota || override) ? false : album ? media.album_view_state!=ALBUM_VISIBLE : s->display.sleeping, target,
                         (s->model.ota || override) ? 0 : album ? (media.album_view_state==ALBUM_SCHEDULE_OFF?2:media.album_view_state==ALBUM_IDLE_OFF?1:0) : s->display.reason, s->model.page};
  scene_put32(payload + 9, s->display.policy.revision);
  char wire[128];
  size_t n = screen_link_encode(wire, sizeof(wire), s->caps.session,
                                s->tx_sequence + 1, payload, sizeof(payload));
  if (!n || !s->send(s->context, wire, n)) return false;
  s->tx_sequence++; return true;
}
void screen_runtime_feed(screen_runtime *s, const void *data, size_t n,
                         uint32_t now) {
  s->now = now;
  screen_link_feed(&s->parser, data, n);
}
bool screen_runtime_tvoc_warmup(screen_runtime *s,int minutes) {
  if(minutes < -1 || minutes == 0 || minutes > 60)return false;
  if(minutes!=s->tvoc_warmup_minutes){
    s->tvoc_wait_measurement=true;
    s->model.samples[MET_TVOC].valid=false;
  }
  s->tvoc_warmup_minutes=s->air.warmup_minutes=(int16_t)minutes;
  uint32_t duration,elapsed,remaining;
  bool known=s->air_owned && sensor_air_warmup(&s->air,s->now,&duration,&elapsed,&remaining);
  s->model.tvoc_warmup_seconds_remaining=known?(remaining+999)/1000:0;
  if(known){
    s->air.tvoc_status=remaining?0x56:0x51;
    /* Configuration may withhold an existing sample, never validate one. */
    if(remaining)s->model.samples[MET_TVOC].valid=false;
  }
  return true;
}
void screen_runtime_tick(screen_runtime *s, uint32_t now) {
  s->now = now;
  uint32_t warmup_duration, warmup_elapsed, warmup_remaining;
  s->model.tvoc_warmup_seconds_remaining = s->air_owned &&
      sensor_air_warmup(&s->air, now, &warmup_duration, &warmup_elapsed,
                       &warmup_remaining) ? (warmup_remaining + 999) / 1000 : 0;
  if (screen_module_tick(&s->module, now)) screen_runtime_module_report(s);
  if (s->clock_epoch) {
    uint32_t seconds = (now - s->clock_at) / 1000;
    if (seconds > UINT32_MAX - s->clock_epoch) {
      s->clock_epoch = 0;
      s->model.clock_valid = false;
    } else {
      s->clock_epoch += seconds;
      s->clock_at += seconds * 1000;
      uint64_t local_seconds = (int64_t)s->clock_epoch + s->timezone * 60;
      s->model.clock_valid = true;
      s->model.local_day = (uint32_t)(local_seconds / 86400);
      s->model.hour = local_seconds / 3600 % 24;
      s->model.minute = local_seconds / 60 % 60;
      s->model.second = local_seconds % 60;
    }
  }
  /* Latch expiry so data cannot become fresh again after a full uptime wrap. */
  for (unsigned i = 0; i < SCREEN_METRICS; i++)
    if (!screen_sample_valid(&s->model, i, now))
      s->model.samples[i].valid = false;
  for (unsigned i = 0; i < SCREEN_WIDGETS; i++)
    if (!screen_widget_valid(&s->model.external.items[i], now))
      s->model.external.items[i].expired = true;
  for (unsigned i = 0; i < SCENE_ITEMS; i++)
    if (!scene_data_fresh(&s->model.data[i], now))
      s->model.data[i].expired = true;
  if(s->sense_preview && ((uint32_t)(now-s->model.weather.at)>=60000u||s->model.ota))sense_preview_stop(s);
  if (s->model.weather.valid &&
      (uint32_t)(now - s->model.weather.at) >= s->model.weather.ttl)
    s->model.weather.expired = true;
  screen_record(&s->model, now);
}

bool screen_runtime_clock(screen_runtime *s, uint32_t utc, int16_t offset,
                          uint32_t now, bool network) {
  if (utc < 1700000000u || offset < -720 || offset > 840)
    return false;
  s->clock_epoch = utc;
  s->clock_at = now;
  s->timezone = offset;
  if (network) {
    s->clock_revision++;
    s->network_clock_at = now;
    s->network_clock = true;
  }
  uint64_t local_seconds = (int64_t)utc + offset * 60;
  s->model.clock_valid = true;
  s->model.local_day = (uint32_t)(local_seconds / 86400);
  s->model.hour = local_seconds / 3600 % 24;
  s->model.minute = local_seconds / 60 % 60;
  s->model.second = local_seconds % 60;
  return true;
}

void screen_runtime_sensor_config(screen_runtime *s,
                                  const sensor_sht_config *config) {
  if (!s)
    return;
  s->sensor_config_valid = config != NULL;
  if (config)
    s->sensor_config = *config;
}
bool screen_runtime_sht(screen_runtime *s, const uint8_t frame[6],
                        uint8_t status, bool ramp, bool force, uint32_t now) {
  sensor_sht_result result;
  if (!s || !s->sensor_config_valid ||
      !sensor_sht_compensate(&s->sht, &s->sensor_config, frame, status, ramp,
                             force, &result))
    return false;
  s->sht_result = result;
  screen_sample_set(&s->model, MET_TEMP, result.temperature10 / 10.0f, true,
                    now);
  screen_sample_set(&s->model, MET_HUM, result.humidity10 / 10.0f, true, now);
  return true;
}
static bool calibration_fresh(const screen_runtime *s, unsigned i) {
  return !s->model.ota && (i || !s->co2_not_ready) && screen_sample_valid(&s->model,
      i ? MET_TVOC : MET_CO2, s->now) &&
      (!i || (!s->module.inhibited && !s->module.duration));
}
uint32_t screen_runtime_calibration_warmup(const screen_runtime *s, unsigned i) {
  uint32_t required = (i ? 3196u : 1598u) * 1122u;
  if (!calibration_fresh(s, i) || !s->calibration_valid_since[i]) return required;
  uint32_t elapsed = s->now - s->calibration_valid_since[i];
  return elapsed >= required ? 0 : required - elapsed;
}
bool screen_runtime_calibrate(screen_runtime *s, unsigned channels) {
  if (!s || !s->calibration_event || !channels || (channels & ~3u) ||
      s->calibration.pending) return false;
  for (unsigned i=0;i<2;i++) if (channels & (1u<<i)) {
    if (screen_runtime_calibration_warmup(s, i)) return false;
  }
  if (!calibration_request(&s->calibration, channels)) return false;
  for (unsigned i=0;i<2;i++) if (channels & (1u<<i)) {
    s->calibration.jobs[i].status = 0x51;
    s->calibration_result[i] = SCREEN_CAL_IDLE;
  }
  return true;
}
static bool calibration_event(void *context, unsigned channel, unsigned event,
                               const uint8_t *data, size_t size) {
  screen_runtime *s = context;
  unsigned i = channel == CAL_CO2 ? 0 : 1;
  bool ok = s->calibration_event(s->context, channel, event, data, size);
  if (event == CAL_COMMAND && ok) s->calibration_result[i] = SCREEN_CAL_SENT;
  if (event == CAL_REPORT && size == 1 &&
      s->calibration_result[i] != SCREEN_CAL_ACKNOWLEDGED &&
      s->calibration_result[i] != SCREEN_CAL_SENSOR_LOST)
    s->calibration_result[i] = data[0];
  return ok;
}
void screen_runtime_calibration_poll(screen_runtime *s, uint32_t age,
                                     uint16_t co2, uint16_t tvoc) {
  if (!s) return;
  for (int i=0;i<2;i++) {
    bool fresh = calibration_fresh(s, i);
    bool running = fresh || (i && s->air_owned && s->air.received &&
        s->air.pm_status == 0x51 && !s->module.inhibited && !s->module.duration);
    if (!running) s->calibration_valid_since[i] = 0;
    else if (!s->calibration_valid_since[i])
      s->calibration_valid_since[i] = s->now ? s->now : 1;
    calibration_job *j = &s->calibration.jobs[i];
    if (!fresh && (s->calibration.pending & (1u<<i)) && j->stage < 8) {
      j->status = 0x55; j->issued = 0; j->stage = 8;
      s->calibration_result[i] = SCREEN_CAL_SENSOR_LOST;
    }
  }
  for(unsigned i=0;i<2;i++) if(s->calibration.pending & (1u<<i)) {
    uint32_t run=s->calibration_valid_since[i] ?
        (uint32_t)(s->now-s->calibration_valid_since[i])/1122u : 0;
    if(run<age)age=run;
  }
  calibration_poll(&s->calibration, age, co2, tvoc,
                    s->calibration_event ? calibration_event : NULL, s);
}
bool screen_runtime_calibration_service(screen_runtime *s, bool hc, int co2,
                                        bool ht, int tvoc) {
  return hc && ht && (co2==0 || co2==1) && (tvoc==0 || tvoc==1) &&
         screen_runtime_calibrate(s, (co2 ? CAL_CO2 : 0) | (tvoc ? CAL_TVOC : 0));
}
bool screen_runtime_calibration_cancel(screen_runtime *s) {
  if (!s || !s->calibration.pending) return false;
  for (unsigned i=0;i<2;i++) if ((s->calibration.pending & (1u<<i)) &&
      s->calibration.jobs[i].issued) return false;
  for (unsigned i=0;i<2;i++) if (s->calibration.pending & (1u<<i)) {
    s->calibration_result[i] = SCREEN_CAL_CANCELLED;
    s->calibration.jobs[i].stage = 1;
    s->calibration.jobs[i].saved_status = 0;
  }
  s->calibration.pending = 0;
  return true;
}
void screen_runtime_calibration_ack(screen_runtime *s) {
  if (s->calibration.co2_command_pending &&
      s->calibration_result[0] == SCREEN_CAL_SENT) {
    s->calibration_result[0] = SCREEN_CAL_ACKNOWLEDGED;
    s->calibration.co2_command_pending = false;
  }
}
