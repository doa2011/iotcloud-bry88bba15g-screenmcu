#include "lvgl.h"
#include "screen.h"
#include "ui_layout.h"
#include "responsive_font.h"
#include "wallpaper.h"
#include "resources.h"
#include "ui_language.h"
#include "media.h"
#include "stream.h"
#include "sense_animation.h"
#include "sense_assets.h"
#include "fast_image.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
LV_FONT_DECLARE(clock_font);
LV_FONT_DECLARE(clock72);
LV_FONT_DECLARE(metric_font);
LV_FONT_DECLARE(zh32);
LV_FONT_DECLARE(zh64);
static uint32_t (*screen_ui_clock_us)(void);
void screen_ui_set_time_source(uint32_t (*clock_us)(void)){screen_ui_clock_us=clock_us;}
static uint32_t screen_ui_now_us(void){return screen_ui_clock_us?screen_ui_clock_us():lv_tick_get()*1000u;}
/* Native 480x854 tokens, shared with the WebUI preview. */
static unsigned BG,CARD,INK,MUTED,GRID,colors[3];
static const screen_appearance *appearance;
static const appearance_item *custom;
static bool have_wallpaper;
static lv_obj_t *box(lv_obj_t *,int,int,int,int,unsigned,int);
static lv_img_dsc_t media_image_descriptor,stream_image_descriptor,album_image_descriptor;
static lv_img_dsc_t album_old_descriptor,album_new_descriptor;
static lv_obj_t *album_layer,*album_image;
static uint32_t album_crc;
typedef struct {
  lv_timer_t *timer;
  lv_obj_t *old_clip,*old_image,*new_clip,*new_image;
  lv_obj_t *parts[32];
  int16_t part_size[32];
  uint16_t part_delay[32];
  uint8_t part_count,effect;
  uint16_t duration_ms;
  uint32_t started;
} album_transition_ui;
static album_transition_ui album_fx;
static void picture_cover(lv_event_t *event) {
  lv_cover_check_info_t *info=lv_event_get_param(event);
  if(info->res==LV_COVER_RES_MASKED)return;
  lv_obj_t *image=lv_obj_get_child(lv_event_get_target(event),0);
  if(!image||!lv_obj_check_type(image,&lv_img_class)||
     lv_img_get_angle(image)||lv_img_get_antialias(image)||
     lv_obj_get_style_img_opa(image,0)!=LV_OPA_COVER||
     lv_obj_get_style_opa(image,0)!=LV_OPA_COVER)return;
  const lv_img_dsc_t *descriptor=lv_img_get_src(image);
  unsigned zoom=lv_img_get_zoom(image);
  if(!zoom||!descriptor||descriptor->header.cf!=LV_IMG_CF_TRUE_COLOR)return;
  lv_area_t coords;lv_obj_get_coords(image,&coords);
  lv_point_t pivot;lv_img_get_pivot(image,&pivot);
  int32_t inverse=65536/zoom;
  /* Check the exact nearest-neighbor samples, excluding transformed padding.
   * This clip may cover opaque image pixels while its letterbox stays clear.
   * LVGL 8's scaled image object retains unscaled bounds during top-object
   * search, so the clip supplies this conservative coverage information. */
  const lv_area_t *area=info->area;
  int32_t x1=((area->x1-coords.x1-pivot.x)*inverse+pivot.x*256+128)>>8;
  int32_t x2=((area->x2-coords.x1-pivot.x)*inverse+pivot.x*256+128)>>8;
  int32_t y1=((area->y1-coords.y1-pivot.y)*inverse+pivot.y*256+128)>>8;
  int32_t y2=((area->y2-coords.y1-pivot.y)*inverse+pivot.y*256+128)>>8;
  if(x1>=0&&y1>=0&&x2<(int32_t)descriptor->header.w&&y2<(int32_t)descriptor->header.h)
    info->res=LV_COVER_RES_COVER;
}
static lv_obj_t *picture(lv_obj_t *parent,lv_img_dsc_t *descriptor,const uint16_t *pixels,unsigned width,unsigned height,int x,int y,int w,int h,bool cover){
  if(!width||!height||w<=0||h<=0)return NULL;
  lv_obj_t *clip=box(parent,x,y,w,h,0,0);
  lv_obj_set_style_bg_opa(clip,LV_OPA_TRANSP,0);
  lv_obj_add_event_cb(clip,picture_cover,LV_EVENT_COVER_CHECK,NULL);
  *descriptor=(lv_img_dsc_t){.header={.cf=LV_IMG_CF_TRUE_COLOR,.w=width,.h=height},.data_size=width*height*2u,.data=(const uint8_t *)pixels};
  lv_obj_t *image=lv_img_create(clip);lv_img_set_src(image,descriptor);
  unsigned a=(unsigned)w*256/width,b=(unsigned)h*256/height,zoom=cover?(a>b?a:b):(a<b?a:b);
  if(!zoom)zoom=1;
  lv_img_set_zoom(image,zoom);lv_img_set_antialias(image,false);lv_obj_center(image);
  return image;
}
/* Only fixed-shape clock/value cards reuse label children. Their text and
 * fitted font change without deleting objects or touching other cards. */
static lv_obj_t *reuse_labels;
static unsigned reuse_index;
static unsigned wc(unsigned role) {return appearance_widget_color(appearance,custom,role);}
static unsigned legend_color(unsigned k) {return custom&&(custom->mask&16)?wc(4):colors[k];}
static bool english;
static lv_obj_t *label(lv_obj_t *parent,int x,int y,int w,int h,const char *s,
                       const lv_font_t *font,unsigned color) {
  s=screen_translate(english,s);
  lv_obj_t *o=NULL;
  if(parent==reuse_labels&&reuse_index<lv_obj_get_child_cnt(parent))
    o=lv_obj_get_child(parent,reuse_index);
  if(parent==reuse_labels)reuse_index++;
  if(!o)o=lv_label_create(parent);
  if(strcmp(lv_label_get_text(o),s))lv_label_set_text(o,s);
  lv_obj_set_pos(o,x,y); lv_obj_set_size(o,w,h);
  lv_label_set_long_mode(o,LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_font(o,font,0);
  lv_obj_set_style_text_color(o,lv_color_hex(color),0);
  return o;
}
static lv_obj_t *box(lv_obj_t *parent,int x,int y,int w,int h,unsigned color,int radius) {
  lv_obj_t *o=lv_obj_create(parent); lv_obj_remove_style_all(o);
  lv_obj_set_pos(o,x,y); lv_obj_set_size(o,w,h);
  lv_obj_set_style_bg_color(o,lv_color_hex(color),0);
  lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0); lv_obj_set_style_radius(o,radius,0);
  lv_obj_clear_flag(o,LV_OBJ_FLAG_SCROLLABLE); return o;
}
static void number(char *b,size_t n,float v,unsigned binding) {
  if (fabsf(v)>=1e6f) snprintf(b,n,"%.1fM",(double)v/1e6);
  else if (fabsf(v)>=10000) snprintf(b,n,"%.0fk",(double)v/1000);
  else if (binding==MET_TEMP || (fabsf(v)<100 && v!=floorf(v))) snprintf(b,n,"%.1f",(double)v);
  else snprintf(b,n,"%.0f",(double)v);
}
static const scene_data *data_for(const screen_model *m,unsigned id) {
  for(unsigned i=0;i<SCENE_ITEMS;i++) if(m->data[i].id==id && m->data[i].valid) return &m->data[i];
  return NULL;
}
static const char *metric_name(unsigned n) {
  static const char *names[]={"温度","湿度","CO2","PM2.5","TVOC","甲醛","外部"};
  return names[n<=6?n:6];
}
static const char *metric_unit(unsigned n) {
  static const char *units[]={"°C","%","ppm","µg/m³","ppb","",""};
  return units[n<=6?n:6];
}
/* HTC Sense-inspired vector weather artwork. Categories follow the
 * original G3 gallery order: sun, sun/cloud, cloud, rain, snow, fog, haze,
 * wind/dust. No bitmap bank or per-frame allocation is required. */
static unsigned weather_kind(const char *s) {
  s=screen_weather_text(false,s);
  char normalized[64];unsigned n=0;
  for(;s[n]&&n+1<sizeof(normalized);n++)
    normalized[n]=s[n]>='A'&&s[n]<='Z'?s[n]+'a'-'A':s[n];
  normalized[n]=0;s=normalized;
  if(strstr(s,"thunder")||strstr(s,"雷"))return 4;
  if(strstr(s,"snow")||strstr(s,"雪"))return 5;
  if(strstr(s,"rain")||strstr(s,"drizzle")||strstr(s,"雨"))return 4;
  if(strstr(s,"fog")||strstr(s,"雾"))return 6;
  if(strstr(s,"haze")||strstr(s,"霾")||strstr(s,"smoke"))return 7;
  if(strstr(s,"wind")||strstr(s,"dust")||strstr(s,"sand")||strstr(s,"风沙"))return 8;
  if(strstr(s,"partly")||strstr(s,"mainly clear")||strstr(s,"few clouds")||
     strstr(s,"晴间")||strstr(s,"少云"))return 2;
  if(strstr(s,"cloud")||strstr(s,"overcast")||strstr(s,"阴")||strstr(s,"多云"))return 3;
  if(strstr(s,"clear")||strstr(s,"sunny")||strstr(s,"晴"))return 1;
  return 0;
}
static void weather_line(lv_draw_ctx_t *ctx,const lv_area_t *a,int x,int y,int xx,int yy,unsigned color) {
  int size=lv_area_get_width(a);lv_draw_line_dsc_t line;lv_draw_line_dsc_init(&line);
  line.color=lv_color_hex(color);line.width=size>=80?4:2;line.round_start=line.round_end=1;
  lv_point_t p={a->x1+x*size/100,a->y1+y*size/100},q={a->x1+xx*size/100,a->y1+yy*size/100};
  lv_draw_line(ctx,&line,&p,&q);
}
static void weather_circle(lv_draw_ctx_t *ctx,const lv_area_t *a,int x,int y,int size,unsigned color) {
  int s=lv_area_get_width(a);lv_draw_rect_dsc_t d;lv_draw_rect_dsc_init(&d);
  d.bg_opa=LV_OPA_TRANSP;d.border_color=lv_color_hex(color);d.border_width=s>=80?4:2;d.radius=LV_RADIUS_CIRCLE;
  lv_area_t r={a->x1+x*s/100,a->y1+y*s/100,a->x1+(x+size)*s/100,a->y1+(y+size)*s/100};
  lv_draw_rect(ctx,&d,&r);
}
static void weather_arc(lv_draw_ctx_t *ctx,const lv_area_t *a,int x,int y,int radius,
                        unsigned start,unsigned end,unsigned color) {
  int size=lv_area_get_width(a);lv_draw_arc_dsc_t d;lv_draw_arc_dsc_init(&d);
  d.color=lv_color_hex(color);d.width=size>=80?4:2;d.rounded=1;
  lv_point_t center={a->x1+x*size/100,a->y1+y*size/100};
  lv_draw_arc(ctx,&d,&center,radius*size/100,start,end);
}
static void weather_sun(lv_draw_ctx_t *ctx,const lv_area_t *a,int cx,int cy,int diameter,unsigned color) {
  weather_circle(ctx,a,cx-diameter/2,cy-diameter/2,diameter,color);
  int r=diameter/2+8;
  const int rays[8][4]={{0,-r,0,-r+9},{0,r-9,0,r},{-r,0,-r+9,0},{r-9,0,r,0},
    {-r*7/10,-r*7/10,-r*5/10,-r*5/10},{r*5/10,r*5/10,r*7/10,r*7/10},
    {-r*7/10,r*7/10,-r*5/10,r*5/10},{r*5/10,-r*5/10,r*7/10,-r*7/10}};
  for(unsigned i=0;i<8;i++)weather_line(ctx,a,cx+rays[i][0],cy+rays[i][1],cx+rays[i][2],cy+rays[i][3],color);
}
static void weather_cloud(lv_draw_ctx_t *ctx,const lv_area_t *a,unsigned color) {
  weather_arc(ctx,a,28,61,17,190,315,color);
  weather_arc(ctx,a,49,51,24,195,345,color);
  weather_arc(ctx,a,71,63,16,220,355,color);
  weather_line(ctx,a,16,74,84,74,color);
}
static void weather_flake(lv_draw_ctx_t *ctx,const lv_area_t *a,int x,int y,unsigned color) {
  weather_line(ctx,a,x-5,y,x+5,y,color);weather_line(ctx,a,x,y-5,x,y+5,color);
  weather_line(ctx,a,x-4,y-4,x+4,y+4,color);weather_line(ctx,a,x+4,y-4,x-4,y+4,color);
}
/* Direct decoded image draw avoids LVGL image cache entries retaining a
 * transient descriptor. Pack payload stays immutable until unmounted. */
/* Decoded-image entry bypasses LVGL's normal image bounds clipping. Restore
 * that contract before calling the software renderer, including rotations. */
static void sense_decoded_draw(lv_draw_ctx_t *ctx,const lv_draw_img_dsc_t *d,
                               const lv_area_t *r,const uint8_t *data) {
  lv_area_t bounds=*r,clip;
  if(d->angle||d->zoom!=LV_IMG_ZOOM_NONE){
    _lv_img_buf_get_transformed_area(&bounds,lv_area_get_width(r),lv_area_get_height(r),
                                     d->angle,d->zoom,&d->pivot);
    lv_area_move(&bounds,r->x1,r->y1);
  }
  const lv_area_t *saved=ctx->clip_area;
  if(!_lv_area_intersect(&clip,saved,&bounds))return;
  ctx->clip_area=&clip;
  lv_draw_img_decoded(ctx,d,r,data,LV_IMG_CF_TRUE_COLOR_ALPHA);
  ctx->clip_area=saved;
}
static bool sense_sprite_draw(lv_draw_ctx_t *ctx,unsigned id,int x,int y,
                              unsigned opacity,unsigned zoom,int angle) {
  sense_sprite a;
  if(!sense_assets_get(id,&a))return false;
  lv_draw_img_dsc_t d;lv_draw_img_dsc_init(&d);
  d.opa=(lv_opa_t)opacity;d.zoom=(uint16_t)zoom;d.angle=(int16_t)angle;
  d.pivot=(lv_point_t){0,0};
  /* Large, softly shaded textures benefit from interpolation. Keep the
   * native/small precipitation sprites on the inexpensive path. */
  d.antialias=zoom!=LV_IMG_ZOOM_NONE &&
      ((id>=SENSE_ASSET_CLOUD_1&&id<=SENSE_ASSET_CLOUD_9)||id>=SENSE_ASSET_ICON_1||
       id==SENSE_ASSET_STREAKS||(id>=SENSE_ASSET_GLASS_1&&id<=SENSE_ASSET_GLASS_7));
  lv_area_t r={x,y,x+a.width-1,y+a.height-1};
  sense_decoded_draw(ctx,&d,&r,a.data);
  return true;
}
static bool sense_weather_icon(lv_draw_ctx_t *ctx,const lv_area_t *a,unsigned kind,bool night) {
  static const uint8_t ids[]={0,SENSE_ASSET_ICON_1,SENSE_ASSET_ICON_3,SENSE_ASSET_ICON_7,
    SENSE_ASSET_ICON_12,SENSE_ASSET_ICON_22,SENSE_ASSET_ICON_11,SENSE_ASSET_ICON_5,SENSE_ASSET_ICON_32};
  sense_sprite sprite;
  if(kind>=sizeof(ids))return false;
  unsigned id=night&&kind==1?SENSE_ASSET_NIGHT:night&&kind==2?SENSE_ASSET_NIGHT_CLOUD:ids[kind];
  if(!sense_assets_get(id,&sprite))return false;
  unsigned max=sprite.width>sprite.height?sprite.width:sprite.height;
  unsigned zoom=(unsigned)lv_area_get_width(a)*256/max;
  if(zoom>2048)zoom=2048;
  int x=a->x1+(lv_area_get_width(a)-(int)(sprite.width*zoom/256))/2;
  int y=a->y1+(lv_area_get_height(a)-(int)(sprite.height*zoom/256))/2;
  return sense_sprite_draw(ctx,id,x,y,255,zoom,0);
}
static void draw_weather(lv_event_t *e) {
  unsigned flags=(uintptr_t)lv_event_get_user_data(e),kind=flags&15;
  unsigned cloud=flags&16?MUTED:INK;
  unsigned sun=flags&16?MUTED:colors[2];
  unsigned wet=flags&16?MUTED:colors[1];
  lv_area_t a;lv_obj_get_coords(lv_event_get_target(e),&a);
  lv_draw_ctx_t *ctx=lv_event_get_draw_ctx(e);
  if(!(flags&16)&&sense_weather_icon(ctx,&a,kind,(flags&32)!=0))return;
  if((flags&32)&&(kind==1||kind==2)){
    /* Filled crescent from scanline spans; transparent cutout, no new cache. */
    int size=lv_area_get_width(&a),r=size*27/100,cx=a.x1+size*49/100,cy=a.y1+size*43/100;
    lv_draw_line_dsc_t d;lv_draw_line_dsc_init(&d);d.color=lv_color_hex(flags&16?MUTED:0xffe6ad);d.width=1;
    for(int yy=-r;yy<=r;yy++){
      int x=r;while(x*x+yy*yy>r*r)x--;
      int cut=r-3,dy=yy+r/3;
      if(dy*dy<=cut*cut){while(cut>0&&cut*cut+dy*dy>(r-3)*(r-3))cut--;cut=r/2-cut-1;if(cut<x)x=cut;}
      int left=r;while(left*left+yy*yy>r*r)left--;
      if(x< -left)continue;
      lv_point_t p={cx-left,cy+yy},q={cx+x,cy+yy};lv_draw_line(ctx,&d,&p,&q);
    }
    if(kind==2)weather_cloud(ctx,&a,cloud);
    return;
  }
  if(kind==1){weather_sun(ctx,&a,50,49,38,sun);return;}
  if(kind==2){weather_sun(ctx,&a,34,34,30,sun);weather_cloud(ctx,&a,cloud);return;}
  if(kind==3){weather_cloud(ctx,&a,cloud);return;}
  if(kind==4){
    weather_cloud(ctx,&a,cloud);
    for(unsigned i=0;i<3;i++)weather_line(ctx,&a,31+i*20,83,25+i*20,96,wet);
    return;
  }
  if(kind==5){
    weather_cloud(ctx,&a,cloud);weather_flake(ctx,&a,34,88,wet);
    weather_flake(ctx,&a,66,88,wet);return;
  }
  if(kind==6){
    weather_cloud(ctx,&a,cloud);
    for(unsigned i=0;i<3;i++)weather_line(ctx,&a,15,84+i*8,85,84+i*8,wet);
    return;
  }
  if(kind==7){
    weather_sun(ctx,&a,50,40,34,sun);
    weather_line(ctx,&a,12,60,88,60,cloud);
    weather_line(ctx,&a,18,73,82,73,cloud);return;
  }
  if(kind==8){
    weather_arc(ctx,&a,28,42,13,205,335,cloud);
    weather_line(ctx,&a,14,42,78,42,cloud);
    weather_arc(ctx,&a,72,58,12,25,155,cloud);
    weather_line(ctx,&a,28,59,88,59,cloud);
    weather_line(ctx,&a,10,78,65,78,wet);return;
  }
  weather_line(ctx,&a,30,50,70,50,cloud);
}
static void weather_icon_ex(lv_obj_t *parent,int x,int y,int size,uint8_t icon,
                         const char *text,bool valid,bool night) {
  unsigned kind=icon>=1&&icon<=8?icon:weather_kind(text);
  lv_obj_t *o=box(parent,x,y,size,size,CARD,0);
  lv_obj_set_style_bg_opa(o,LV_OPA_TRANSP,0);
  lv_obj_add_event_cb(o,draw_weather,LV_EVENT_DRAW_MAIN,(void*)(uintptr_t)(kind|(valid?0:16)|(night?32:0)));
}
static void weather_icon(lv_obj_t *parent,int x,int y,int size,uint8_t icon,const char *text,bool valid){
  weather_icon_ex(parent,x,y,size,icon,text,valid,false);
}
static const lv_font_t *fit_font(const char *,unsigned,bool,int,int);
static const lv_font_t *fit_font(const char *,unsigned,bool,int,int);
static void weather_card(lv_obj_t *c,const screen_weather *v,const scene_item *it,int w,int h) {
  bool full=it->w==4&&it->h==6,good=v->valid&&!v->expired;char b[96];
  int reclaim=it->hide_title?52:0;
  if(v->valid&&(v->fields&1))snprintf(b,sizeof(b),"%.0f°",(double)v->temperature);else strcpy(b,"--");
  if(it->w==4&&it->h==1) {
    const char *title=it->hide_title?"":v->location[0]?v->location:it->title;
    label(c,0,4,130,36,title,screen_ui_font(28,false),wc(1));
    label(c,0,it->hide_title?32:56,130,36,v->expired?"已过期":v->valid?screen_weather_text(english,v->text):"--",screen_ui_font(24,false),wc(4));
    weather_icon(c,142,(h-64)/2,64,v->icon,v->text,good);
    const lv_font_t *font=fit_font(b,72,true,w-220,h);
    lv_obj_t *o=label(c,220,(h-font->line_height)/2,w-220,font->line_height,b,font,good?wc(2):MUTED);
    lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_RIGHT,0);
  } else if(it->w==4&&it->h==2) {
    int top=it->hide_title?0:48;
    weather_icon(c,0,top+8,88,v->icon,v->text,good);
    label(c,108,top,150,96,b,fit_font(b,80,true,150,96),good?wc(2):MUTED);
    label(c,270,top+12,w-270,72,v->expired?"已过期":v->valid?screen_weather_text(english,v->text):"--",screen_ui_font(28,false),wc(4));
    const char *names[]={"体感","湿度","风速 m/s"};
    for(unsigned i=0;i<3;i++) {
      int x=i*w/3,ww=w/3;
      lv_obj_t *o=label(c,x,top+100,ww,32,names[i],screen_ui_font(24,false),wc(3));
      lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
      if(v->valid&&(v->fields&(i==0?2:i==1?4:8)))snprintf(b,sizeof(b),i==0?"%.0f°":i==1?"%.0f%%":"%.1f",(double)(i==0?v->feels:i==1?v->humidity:v->wind));else strcpy(b,"--");
      o=label(c,x,top+132,ww,40,b,&zh32,good?wc(2):MUTED);
      lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
    }
  } else if(full) {
    weather_icon(c,(w-100)/2,52-reclaim,100,v->icon,v->text,good);
    lv_obj_t *o=label(c,0,166-reclaim,w,120,b,screen_ui_font(104,true),good?wc(2):MUTED);
    lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
    o=label(c,0,292-reclaim,w,44,v->expired?"已过期":v->valid?screen_weather_text(english,v->text):"--",&zh32,wc(4));
    lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
    box(c,0,352-reclaim,w,1,GRID,0);box(c,0,460-reclaim,w,1,GRID,0);
    const char *names[]={"体感","湿度","风速 m/s"};
    for(unsigned i=0;i<3;i++) {
      int x=i*w/3,ww=w/3;
      o=label(c,x,368-reclaim,ww,32,names[i],screen_ui_font(24,false),wc(3));lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
      if(v->valid&&(v->fields&(i==0?2:i==1?4:8)))snprintf(b,sizeof(b),i==0?"%.0f°":i==1?"%.0f%%":"%.1f",(double)(i==0?v->feels:i==1?v->humidity:v->wind));else strcpy(b,"--");
      o=label(c,x,408-reclaim,ww,42,b,screen_ui_font(32,false),good?wc(2):MUTED);lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
    }
    for(unsigned i=1;i<3;i++) {
      const weather_day *day=&v->days[i];int y=482-reclaim+(i-1)*92;
      label(c,0,y,120,42,day->valid?day->date+5:"--",&zh32,wc(3));
      weather_icon(c,136,y-4,48,0,day->valid?day->text:"",day->valid&&good);
      if(day->valid)snprintf(b,sizeof(b),"%.0f / %.0f°",(double)day->low,(double)day->high);else strcpy(b,"--");
      o=label(c,200,y,w-200,44,b,&zh32,good?wc(2):MUTED);lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_RIGHT,0);
    }
  } else {
    weather_icon(c,w-40,0,40,v->icon,v->text,good);
    label(c,0,56-reclaim,w,88,b,screen_ui_font(80,true),good?wc(2):MUTED);
    label(c,0,154-reclaim,w,40,v->expired?"已过期":v->valid?screen_weather_text(english,v->text):"--",screen_ui_font(28,false),wc(4));
    if(it->h>=4) {
      box(c,0,222-reclaim,w,1,GRID,0);const weather_day *day=&v->days[1];
      label(c,0,246-reclaim,w,40,day->valid?day->date+5:"--",&zh32,wc(3));
      weather_icon(c,0,304-reclaim,56,0,day->valid?day->text:"",day->valid&&good);
      if(day->valid)snprintf(b,sizeof(b),"%.0f / %.0f°",(double)day->low,(double)day->high);else strcpy(b,"--");
      label(c,0,380-reclaim,w,44,b,&zh32,good?wc(2):MUTED);
    }
  }
  (void)h;
}
static const lv_font_t *fit_font(const char *s,unsigned target,bool numeric,int w,int h) {
  s=screen_translate(english,s);
  for(;;) {
    const lv_font_t *font=screen_ui_font(target,numeric);lv_point_t size;
    lv_txt_get_size(&size,s,font,0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
    if((size.x<=w&&size.y<=h)||target<=24)return font;
    target-=4;
  }
}
/* Native tiles live in the reserved tail of the shared media arena.
 * A compact fallback remains usable when the JPEG owner needs that arena. */
#define FLIP_W 195
#define FLIP_H 150
#define FLIP_SECOND_W 58
#define FLIP_SECOND_H 45
#define FLIP_PIXELS (FLIP_W*FLIP_H)
#define FLIP_SECOND_PIXELS (FLIP_SECOND_W*FLIP_SECOND_H)
#define FLIP_SMALL_PIXELS (104u*80u)
#define FLIP_MASK_SMALL(n) (((n)+3u)/4u)
static uint8_t flip_masks[2][2][FLIP_MASK_SMALL(FLIP_SMALL_PIXELS)],flip_second_masks[2][FLIP_MASK_SMALL(FLIP_SECOND_PIXELS)];
static lv_color_t flip_pixels[2][FLIP_SMALL_PIXELS],flip_second_pixels[FLIP_SECOND_PIXELS];
_Static_assert(4u*(2u*FLIP_PIXELS+FLIP_SECOND_PIXELS)==SENSE_HD_CLOCK_BYTES,"HD clock workspace");
typedef struct {
  lv_obj_t *surface,*image;
  const lv_font_t *font;
  lv_img_dsc_t descriptor;
  int w,h;
  char current[3],next[3];
  bool active,native;
  uint8_t *old_mask,*new_mask;
  lv_color_t *pixels;
} clock_flip_panel;
typedef struct {
  lv_obj_t *card,*date;
  clock_flip_panel panel[3];
} clock_home_state;
static clock_home_state clock_home;
static size_t clock_mask_bytes(const clock_flip_panel *p){size_t n=(size_t)p->w*p->h;return p->native?n:FLIP_MASK_SMALL(n);}
static void clock_mask(clock_flip_panel *p,const char *v,uint8_t *mask) {
  memset(mask,0,clock_mask_bytes(p));
  /* Render the existing 144px glyphs into final panel pixels with sampled
   * coverage. The reference canvas is twice the old 104x80 raster. */
  const int rw=208,rh=160;
  lv_font_glyph_dsc_t glyph[2]={0};
  int width=0;
  for(unsigned k=0;k<2;k++){
    if(lv_font_get_glyph_dsc(p->font,&glyph[k],(uint8_t)v[k],0))width+=glyph[k].adv_w;
  }
  int x=(rw-width+4)/2;
  unsigned samples=p->w<=FLIP_SECOND_W?4u:2u;
  unsigned divisor=samples*samples;
  for(unsigned k=0;k<2;k++){
    const lv_font_glyph_dsc_t *g=&glyph[k];
    const uint8_t *bits=lv_font_get_glyph_bitmap(p->font,(uint8_t)v[k]);
    unsigned bpp=g->bpp;
    if(bits&&(bpp==1||bpp==2||bpp==4||bpp==8)){
      int left=x+g->ofs_x;
      int top=(rh-p->font->line_height)/2+p->font->line_height-p->font->base_line-g->box_h-g->ofs_y;
      int x0=left*p->w/rw-1,x1=(left+g->box_w)*p->w/rw+1;
      int y0=top*p->h/rh-1,y1=(top+g->box_h)*p->h/rh+1;
      if(x0<0)x0=0;
      if(y0<0)y0=0;
      if(x1>=p->w)x1=p->w-1;
      if(y1>=p->h)y1=p->h-1;
      unsigned max=(1u<<bpp)-1;
      for(int dy=y0;dy<=y1;dy++)for(int dx=x0;dx<=x1;dx++){
        unsigned sum=0;
        for(unsigned sy=0;sy<samples;sy++)for(unsigned sx=0;sx<samples;sx++){
          int gx=(int)(((2u*samples*(unsigned)dx+2u*sx+1u)*(unsigned)rw)/(2u*samples*(unsigned)p->w))-left;
          int gy=(int)(((2u*samples*(unsigned)dy+2u*sy+1u)*(unsigned)rh)/(2u*samples*(unsigned)p->h))-top;
          if(gx<0||gy<0||gx>=g->box_w||gy>=g->box_h)continue;
          unsigned bit=((unsigned)gy*g->box_w+(unsigned)gx)*bpp;
          sum+=(bits[bit/8]>>(8-bpp-bit%8))&max;
        }
        unsigned coverage=(sum*255u+divisor*max/2u)/(divisor*max);
        unsigned pos=(unsigned)(dy*p->w+dx);
        if(p->native){if(coverage>mask[pos])mask[pos]=(uint8_t)coverage;}
        else {unsigned shift=(3u-pos%4u)*2u,level=(coverage*3u+127u)/255u;
          if(level>((mask[pos/4u]>>shift)&3u))mask[pos/4u]=(uint8_t)((mask[pos/4u]&~(3u<<shift))|(level<<shift));}
      }
    }
    x+=g->adv_w-4;
  }
}
static void clock_paint(clock_flip_panel *p,uint32_t elapsed) {
  sense_flip_pose pose=sense_flip(elapsed);
  int half=p->h/2,fold=half*pose.height/1000;
  for(int y=0;y<p->h;y++){
    bool upper=y<half;
    const uint8_t *mask=upper?p->new_mask:p->old_mask;
    int src_y=y;
    bool flap=false;
    if(elapsed>=500)mask=p->new_mask;
    else if(fold>0&&!pose.back&&y>=half-fold&&y<half){
      mask=p->old_mask;src_y=(y-(half-fold))*half/fold;flap=true;
    }else if(fold>0&&pose.back&&y>=half&&y<half+fold){
      mask=p->new_mask;src_y=half+(y-half)*half/fold;flap=true;
    }
    /* Two independent card halves and a shaded moving face, not a whole-card
     * squash. The moving face samples every source row in perspective height. */
    unsigned shade=src_y<half?49u-(unsigned)src_y*29u/(unsigned)half:
                    22u+(unsigned)(src_y-half)*21u/(unsigned)half;
    unsigned fg=src_y<half?247:222;
    if(flap){shade=shade*(255-pose.shade)/255;fg=fg*(255-pose.shade/2)/255;}
    for(int x=0;x<p->w;x++){
      unsigned pos=(unsigned)(src_y*p->w+x);
      unsigned a=p->native?mask[pos]:((mask[pos/4u]>>((3u-pos%4u)*2u))&3u)*85u;
      unsigned v=(shade*(255-a)+fg*a+127)/255;
      if(y==half-1||y==half)v=8;
      if(y==half+1)v=43;
      if(x==0||x==p->w-1||y==p->h-1)v=14;
      if(y==0&&x>3&&x<p->w-4)v=85;
      if((x<4||x>=p->w-4)&&y>=half-5&&y<=half+5)v=105;
      p->pixels[y*p->w+x].full=(uint16_t)(((v>>3)<<11)|((v>>2)<<5)|(v>>3));
    }
  }
  lv_img_cache_invalidate_src(&p->descriptor);
  lv_obj_invalidate(p->image);
}
static void clock_flip_exec(void *var,int32_t phase) {
  clock_flip_panel *p=(clock_flip_panel *)var;
  if(!p||!p->image)return;
  clock_paint(p,(uint32_t)phase);
  if(phase>=500){
    strcpy(p->current,p->next);
    memcpy(p->old_mask,p->new_mask,clock_mask_bytes(p));
    p->active=false;
  }
}
static void clock_home_finish(void) {
  for(unsigned i=0;i<3;i++){
    clock_flip_panel *p=&clock_home.panel[i];
    if(p->active){lv_anim_del(p,clock_flip_exec);clock_flip_exec(p,500);}
  }
}
static void clock_home_reset(void) {
  for(unsigned i=0;i<3;i++)lv_anim_del(&clock_home.panel[i],clock_flip_exec);
  memset(&clock_home,0,sizeof(clock_home));
}
/* Hide and detach all HD raster readers synchronously before a decoder
 * writes the arena. Next generation change rebuilds the normal clock. */
static void clock_lease_lost(void){
  for(unsigned i=0;i<3;i++){
    clock_flip_panel *p=&clock_home.panel[i];
    if(!p->native||!p->image)continue;
    lv_anim_del(p,clock_flip_exec);p->active=false;
    lv_img_cache_invalidate_src(&p->descriptor);
    lv_obj_add_flag(p->image,LV_OBJ_FLAG_HIDDEN);
    p->image=NULL;
  }
}
static void clock_panel_create(clock_flip_panel *p,lv_obj_t *parent,int x,int y,
                               int w,int h,const char *value,const lv_font_t *font,
                               unsigned zoom) {
  p->w=w;p->h=h;p->font=font;
  unsigned slot=(unsigned)(p-clock_home.panel);
  uint8_t *work=sense_assets_hd_workspace();
  p->native=work!=NULL;
  if(work){
    size_t n=slot==2?FLIP_SECOND_PIXELS:FLIP_PIXELS;
    work+=slot*4u*FLIP_PIXELS;
    p->old_mask=work;p->new_mask=work+n;p->pixels=(lv_color_t *)(work+2u*n);
    sense_assets_set_release_hook(clock_lease_lost);
  }else if(slot==2){p->old_mask=flip_second_masks[0];p->new_mask=flip_second_masks[1];p->pixels=flip_second_pixels;}
  else {p->old_mask=flip_masks[slot][0];p->new_mask=flip_masks[slot][1];p->pixels=flip_pixels[slot];}
  p->surface=box(parent,x,y,w*zoom/256,h*zoom/256,0x17191d,8);
  p->descriptor=(lv_img_dsc_t){.header={.cf=LV_IMG_CF_TRUE_COLOR,.w=(unsigned)w,.h=(unsigned)h},
    .data_size=(unsigned)w*h*2u,.data=(const uint8_t *)p->pixels};
  p->image=lv_img_create(p->surface);lv_img_set_src(p->image,&p->descriptor);
  lv_obj_set_pos(p->image,0,0);lv_img_set_pivot(p->image,0,0);
  lv_img_set_zoom(p->image,zoom);lv_img_set_antialias(p->image,true);
  strcpy(p->current,value);strcpy(p->next,value);
  clock_mask(p,value,p->new_mask);
  memcpy(p->old_mask,p->new_mask,clock_mask_bytes(p));
  clock_paint(p,500);
}
static void clock_panel_set(clock_flip_panel *p,const char *value,bool animate) {
  if(!p->image||!strcmp(p->next,value))return;
  if(p->active){lv_anim_del(p,clock_flip_exec);clock_flip_exec(p,500);}
  strcpy(p->next,value);clock_mask(p,value,p->new_mask);
  if(!animate){clock_flip_exec(p,500);return;}
  p->active=true;
  lv_anim_t a;lv_anim_init(&a);lv_anim_set_var(&a,p);
  lv_anim_set_values(&a,0,500);lv_anim_set_time(&a,500);
  lv_anim_set_path_cb(&a,lv_anim_path_linear);
  lv_anim_set_exec_cb(&a,clock_flip_exec);lv_anim_start(&a);
}
static void clock_date_text(const screen_model *m,char *b,size_t n) {
  if(!m->clock_valid){snprintf(b,n,"-- / --");return;}
  unsigned z=m->local_day+719468,era=z/146097,doe=z-era*146097;
  unsigned yoe=(doe-doe/1460+doe/36524-doe/146096)/365;
  unsigned doy=doe-(365*yoe+yoe/4-yoe/100),mp=(5*doy+2)/153;
  unsigned day=doy-(153*mp+2)/5+1,month=mp<10?mp+3:mp-9;
  static const char *days[]={"日","一","二","三","四","五","六"};
  if(english) {
    static const char *week[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
    snprintf(b,n,"%s %02u-%02u",week[(m->local_day+4)%7],month,day);
  } else snprintf(b,n,"周%s %02u-%02u",days[(m->local_day+4)%7],month,day);
}
static void clock_home_update(lv_obj_t *c,const screen_model *m,int w,int h,bool top_date) {
  char hh[3],mm[3],ss[3],date[64];
  if(m->clock_valid) {
    snprintf(hh,sizeof(hh),"%02u",m->hour);
    snprintf(mm,sizeof(mm),"%02u",m->minute);
    snprintf(ss,sizeof(ss),"%02u",m->second);
  } else {strcpy(hh,"--");strcpy(mm,"--");strcpy(ss,"--");}
  if(clock_home.card!=c) {
    clock_home_reset();clock_home.card=c;
    /* Keep the proven on-screen geometry; render each tile at 1:1. */
    const int tile=top_date?FLIP_W:162,tile_h=top_date?FLIP_H:125;
    const int small=top_date?FLIP_SECOND_W:48,small_h=top_date?FLIP_SECOND_H:37;
    const int gap=12,left=(w-(2*tile+gap))/2,top=top_date?(h-tile_h)/2:42;
    const int minute_x=left+tile+gap;
    bool hd=sense_assets_hd_workspace()!=NULL;
    int rw=hd?tile:104,rh=hd?tile_h:80;
    unsigned zoom=hd?256u:top_date?480u:400u;
    clock_panel_create(&clock_home.panel[0],c,left,top,rw,rh,hh,&clock_font,zoom);
    clock_panel_create(&clock_home.panel[1],c,minute_x,top,rw,rh,mm,&clock_font,zoom);
    clock_panel_create(&clock_home.panel[2],c,minute_x+tile-small,
                       top+tile_h-small_h,small,small_h,ss,&clock_font,256);
    if(!top_date)clock_home.date=label(c,12,0,220,40,"",&zh32,wc(3));
  }
  bool animate=!m->ota&&!media.album.active;
  clock_panel_set(&clock_home.panel[0],hh,animate);
  clock_panel_set(&clock_home.panel[1],mm,animate);
  clock_panel_set(&clock_home.panel[2],ss,animate);
  clock_date_text(m,date,sizeof(date));
  if(clock_home.date&&strcmp(lv_label_get_text(clock_home.date),screen_translate(english,date)))
    lv_label_set_text(clock_home.date,screen_translate(english,date));
  (void)h;
}
static void value_card(lv_obj_t *c,const scene_item *it,const char *title,
                       const char *unit,const char *value,bool grade,unsigned color,int w,int h) {
  bool row=it->w>it->h;
  unsigned scale=it->w<it->h?it->w:it->h; /* 2x2 -> 4x4 doubles every size. */
  unsigned title_size=row?32:16*scale,unit_size=row?24:12*scale,target=row?(it->h==1?80:144):48*scale;
  if(title_size>64)title_size=64;
  if(unit_size>48)unit_size=48;
  if(target>192)target=192;
  if(row) {
    int left=it->hide_title?(unit[0]?w/4:0):w*2/5;
    label(c,0,0,left?left:1,40,title,screen_ui_font(title_size,false),wc(1));
    label(c,0,it->hide_title?(h-32)/2:48,left?left:1,32,unit,screen_ui_font(unit_size,false),wc(3));
    const lv_font_t *font=fit_font(value,target,!grade,w-left-(left?12:0),h);
    lv_obj_t *o=label(c,left+(left?12:0),(h-font->line_height)/2,w-left-(left?12:0),font->line_height,value,font,color);
    lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_RIGHT,0);
  } else {
    const lv_font_t *uf=screen_ui_font(unit_size,false);lv_point_t us;
    lv_txt_get_size(&us,unit,uf,0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
    int uw=unit[0]?us.x:0;if(uw>w/2)uw=w/2;
    int gap=uw?8*(int)scale/2:0,header=it->hide_title?(unit[0]?(int)uf->line_height:0):(int)title_size*5/4;
    label(c,0,0,w-uw-gap,header,title,screen_ui_font(title_size,false),wc(1));
    /* Keep the same three labels when an expired API value gains/loses its
     * unit. Empty labels occupy no visible pixels and retain their identity. */
    label(c,w-uw,header-uf->line_height,uw?uw:1,uf->line_height,unit,uf,wc(3));
    const lv_font_t *font=fit_font(value,target,!grade,w,h-header-12);
    int top=header+(h-header-font->line_height)/2;
    lv_obj_t *o=label(c,0,top,w,font->line_height,value,font,color);
    lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
  }
}
/* Chart data is owned until the next root rebuild. Drawing callbacks never
 * point at a stack buffer. */
typedef struct {
  unsigned kind,n,count,minutes; float values[3][256]; uint32_t mask[3][8];
  float lo[3],hi[3]; uint8_t axis[3];
  unsigned palette[3], grid;
  char names[3][32],units[3][16];
} plot_data;
/* Only the visible page needs plots. SCN3 fits three; retain eight slots for
 * up to eight widgets per page. */
static plot_data plots[8];
static unsigned plot_used;
static bool valid_at(const plot_data *p,unsigned k,unsigned i) {return (p->mask[k][i/32]>>(i%32))&1u;}
static int py(const plot_data *p,unsigned k,float v,int top,int height) {
  unsigned axis=p->axis[k]; return top+height-(int)((v-p->lo[axis])/(p->hi[axis]-p->lo[axis])*height);
}
static bool stack_at(const plot_data *p,unsigned i) {
  for(unsigned k=0;k<p->count;k++) if(!valid_at(p,k,i)) return false;
  return true;
}
static void draw_plot(lv_event_t *e) {
  plot_data *p=lv_event_get_user_data(e); lv_obj_t *o=lv_event_get_target(e);
  lv_draw_ctx_t *ctx=lv_event_get_draw_ctx(e); lv_area_t a; lv_obj_get_coords(o,&a);
  int w=lv_area_get_width(&a),h=lv_area_get_height(&a),left=a.x1,top=a.y1;
  lv_draw_line_dsc_t line; lv_draw_line_dsc_init(&line);
  line.color=lv_color_hex(p->grid); line.width=1;
  for(unsigned j=0;j<3;j++) {lv_point_t x={left,top+(int)j*h/2},y={left+w, x.y};lv_draw_line(ctx,&line,&x,&y);}
  bool stack=p->kind==SC_CH_STACK_BAR||p->kind==SC_CH_STACK_AREA;
  bool bar=p->kind==SC_CH_BAR||p->kind==SC_CH_STACK_BAR;
  for(unsigned k=0;k<p->count;k++) {
    line.color=lv_color_hex(p->palette[k]);line.width=3;
    line.dash_width=p->axis[k]?8:0;line.dash_gap=p->axis[k]?6:0;
    for(unsigned i=0;i<p->n;i++) {
      if(!valid_at(p,k,i)||(stack&&!stack_at(p,i))) continue;
      float base=0; if(stack) for(unsigned j=0;j<k;j++) base+=p->values[j][i];
      int x=left+(bar?(int)((2*i+1)*w/(2*p->n)):(p->n>1?(int)(i*w/(p->n-1)):w/2));
      int y=py(p,k,base+p->values[k][i],top,h);
      if(bar) {
        lv_draw_rect_dsc_t fill;lv_draw_rect_dsc_init(&fill);fill.bg_color=lv_color_hex(p->palette[k]);fill.border_width=0;fill.radius=2;
        int bw=w/(int)p->n*3/5;if(bw<2) bw=2;
        int by=py(p,k,base,top,h); if(!stack && p->count>1) {bw/=p->count;x+=(int)k*bw-(int)(p->count-1)*bw/2;}
        lv_area_t rect={x-bw/2,y,x+bw/2,by};if(rect.y1<=rect.y2) lv_draw_rect(ctx,&fill,&rect);
      } else if(!stack && (!i || !valid_at(p,k,i-1)) &&
                (i+1==p->n || !valid_at(p,k,i+1))) {
        /* A new history, or samples separated by gaps, still has a visible
         * measurement without inventing a connecting segment. */
        lv_draw_rect_dsc_t dot;lv_draw_rect_dsc_init(&dot);
        dot.bg_color=line.color;dot.border_width=0;dot.radius=LV_RADIUS_CIRCLE;
        lv_area_t rect={x-3,y-3,x+3,y+3};lv_draw_rect(ctx,&dot,&rect);
      } else if(i && valid_at(p,k,i-1)&&(!stack||stack_at(p,i-1))) {
        float previous=0;if(stack)for(unsigned j=0;j<k;j++)previous+=p->values[j][i-1];
        int px=left+(int)((i-1)*w/(p->n-1));
        lv_point_t from={px,py(p,k,previous+p->values[k][i-1],top,h)},to={x,y};
        if(stack) {
          lv_point_t poly[4]={from,to,{x,py(p,k,base,top,h)},{px,py(p,k,previous,top,h)}};
          lv_draw_rect_dsc_t fill;lv_draw_rect_dsc_init(&fill);fill.bg_color=lv_color_hex(p->palette[k]);fill.border_width=0;
          lv_draw_polygon(ctx,&fill,poly,4);
        } else lv_draw_line(ctx,&line,&from,&to);
      }
    }
  }
}
static bool prepare_plot(plot_data *p,const screen_model *m,const scene_item *it,
                          const scene_data *d,uint32_t now) {
  memset(p,0,sizeof(*p));p->kind=it->chart;p->grid=GRID;memcpy(p->palette,colors,sizeof(colors));
  if(m->scene.schema!=3) p->kind=it->type==SC_BAR?SC_CH_BAR:it->type==SC_PIE?SC_CH_RING:SC_CH_LINE;
  p->count=(p->kind==SC_CH_LINE||p->kind==SC_CH_BAR)?1:it->series_count?it->series_count:2;
  if(p->count>3)p->count=3;
  unsigned binding[3]={it->binding,it->binding2,it->binding3};
  if(it->binding==SC_BIND_EXTERNAL) {
    if(!d||!scene_data_fresh(d,now))return false;
    if(d->series_count) {
      p->count=d->series_count;p->n=d->count;
      for(unsigned k=0;k<p->count;k++) {
        memcpy(p->values[k],d->series[k],p->n*sizeof(float));p->mask[k][0]=d->masks[k];
        strcpy(p->names[k],d->names[k]);strcpy(p->units[k],d->units[k]);
      }
    } else {
      p->count=1;p->n=d->count>32?32:d->count;
      for(unsigned i=0;i<p->n;i++){p->values[0][i]=d->values[(uint64_t)i*d->count/p->n];p->mask[0][i/32]|=1u<<(i%32);}
      snprintf(p->names[0],32,"%.31s",it->title);snprintf(p->units[0],16,"%.15s",it->unit);
    }
  } else {
    unsigned hours=it->hours?it->hours:24,minutes=hours*60;
    /* Stretch recorded history across the plot until the configured maximum
     * window is available. One-minute recording cadence remains unchanged. */
    unsigned span=1;
    if(m->count) {
      unsigned age=now/60000-m->history[(m->head+SCREEN_HISTORY-m->count)%SCREEN_HISTORY].minute;
      if(age>=minutes)span=minutes;else if(age>=span)span=age+1;
    }
    if(span<minutes)minutes=span;
    p->minutes=minutes;
    unsigned limit=it->points?it->points:32;
    p->n=minutes<limit?minutes:limit;
    for(unsigned k=0;k<p->count;k++) {
      unsigned b=binding[k];if(b>=SCREEN_METRICS||b==MET_HCHO)return false;
      snprintf(p->names[k],32,"%.31s",screen_translate(english,metric_name(b)));strcpy(p->units[k],metric_unit(b));
      double sums[256]={0};
      uint16_t counts[256]={0};
      bool gaps[256]={false};
      uint32_t window=minutes*60000u;
      for(unsigned j=0;j<m->count;j++) {
        const screen_point *point=&m->history[(m->head+SCREEN_HISTORY-m->count+j)%SCREEN_HISTORY];
        uint32_t age=(now/60000-point->minute)*60000u;
        if(age>=window)continue;
        /* Original buckets contain begin < window-age <= end. */
        unsigned i=((uint64_t)(window-age)*p->n-1)/window;
        if(point->valid&(1u<<b)){sums[i]+=point->values[b];counts[i]++;}
        else gaps[i]=true;
      }
      for(unsigned i=0;i<p->n;i++) {
        if(counts[i]&&!gaps[i]){p->values[k][i]=sums[i]/counts[i];p->mask[k][i/32]|=1u<<(i%32);}
        else if(i+1==p->n&&!counts[i]&&screen_sample_valid(m,b,now)) {
          p->values[k][i]=m->samples[b].value;p->mask[k][i/32]|=1u<<(i%32);
        }
      }
    }
  }
  if(!p->n)return false;
  bool additive=p->kind==SC_CH_STACK_BAR||p->kind==SC_CH_STACK_AREA||p->kind==SC_CH_RING;
  bool have[3]={false,false,false};
  unsigned axes=1;
  for(unsigned k=0;k<p->count;k++) {
    if(k&&strcmp(p->units[0],p->units[k])) {
      if(additive||(p->kind!=SC_CH_DUAL&&p->kind!=SC_CH_MULTI))return false;
      unsigned j=0;for(;j<k;j++)if(!strcmp(p->units[j],p->units[k]))break;
      if(j<k)p->axis[k]=p->axis[j];
      else {if(axes>=(p->kind==SC_CH_DUAL?2u:3u))return false;p->axis[k]=axes++;}
    }
    for(unsigned i=0;i<p->n;i++) if(valid_at(p,k,i)) {
      float value=p->values[k][i];
      if(additive&&value<0)return false;
      if(additive) {if(!stack_at(p,i))continue;value=0;for(unsigned j=0;j<p->count;j++) value+=p->values[j][i];}
      unsigned a=p->axis[k];
      if(!have[a]){p->lo[a]=p->hi[a]=value;have[a]=true;}
      if(value<p->lo[a])p->lo[a]=value;
      if(value>p->hi[a])p->hi[a]=value;
    }
  }
  for(unsigned a=0;a<3;a++) {
    if(additive||p->kind==SC_CH_BAR)p->lo[a]=0;
    if(p->hi[a]<=p->lo[a])p->hi[a]=p->lo[a]+1;
    p->hi[a]+=(p->hi[a]-p->lo[a])*.08f;
  }
  return have[0]||have[1]||have[2];
}
static void plot_range(char *b,size_t n,const plot_data *p,const scene_item *it) {
  unsigned minutes=p->minutes?p->minutes:(it->hours?it->hours:24)*60;
  if(minutes<60)snprintf(b,n,"%um",minutes);
  else if(minutes%60)snprintf(b,n,"%.1fh",minutes/60.0);
  else snprintf(b,n,"%uh",minutes/60);
}
static void chart(lv_obj_t *c,const screen_model *m,const scene_item *it,
                   const scene_data *d,uint32_t now,int w,int h) {
  if(plot_used>=sizeof(plots)/sizeof(plots[0]))return;
  plot_data *p=&plots[plot_used++];
  bool compact=it->h<4;
  const int plot_left=UI_COLUMN_PITCH-12,summary_width=plot_left-UI_GRID_GAP;
  int reclaim=it->hide_title?52:0;
  /* Keep chart geometry bounded at the minimum supported size. */
  if(w<160||h<160){label(c,0,0,w,h,it->title,&zh32,wc(1));return;}
  if(compact&&!it->hide_title)label(c,0,0,summary_width,40,it->title,screen_ui_font(28,false),wc(1));
  if(!prepare_plot(p,m,it,d,now)) {
    label(c,compact?plot_left:0,64,compact?w-plot_left:w,80,d&&d->expired?"已过期":"--",&zh32,wc(3));return;
  }
  char b[96];int legend=h-(int)p->count*38;
  if(compact) {
    int plot_x=plot_left,plot_w=w-plot_x,plot_h=h-44;
    if(p->kind==SC_CH_RING) {
      unsigned last=p->n-1;double total=0;
      if(stack_at(p,last))for(unsigned k=0;k<p->count;k++)total+=p->values[k][last];
      if(total>0) {
        int side=plot_h<plot_w?plot_h:plot_w;double sum=0;unsigned start=0;
        for(unsigned k=0;k<p->count;k++) {
          sum+=p->values[k][last];unsigned end=(unsigned)(360*sum/total);
          lv_obj_t *arc=lv_arc_create(c);lv_obj_set_pos(arc,plot_x+(plot_w-side)/2,8);lv_obj_set_size(arc,side,side);
          lv_arc_set_rotation(arc,270);lv_arc_set_bg_angles(arc,0,360);lv_arc_set_angles(arc,start,end);
          lv_obj_set_style_arc_opa(arc,LV_OPA_TRANSP,LV_PART_MAIN);
          lv_obj_set_style_arc_color(arc,lv_color_hex(colors[k]),LV_PART_INDICATOR);
          lv_obj_set_style_arc_width(arc,24,LV_PART_INDICATOR);lv_obj_set_style_arc_rounded(arc,false,LV_PART_INDICATOR);
          lv_obj_remove_style(arc,NULL,LV_PART_KNOB);lv_obj_clear_flag(arc,LV_OBJ_FLAG_CLICKABLE);start=end;
        }
      } else label(c,plot_x,64,plot_w,40,"--",&zh32,wc(3));
    } else {
      lv_obj_t *plot=box(c,plot_x,8,plot_w,plot_h,CARD,0);
      lv_obj_set_style_bg_opa(plot,LV_OPA_TRANSP,0);
      lv_obj_add_event_cb(plot,draw_plot,LV_EVENT_DRAW_MAIN,p);
    }
    for(unsigned k=0;k<p->count;k++) {
      char value[32]="--";if(valid_at(p,k,p->n-1))number(value,sizeof(value),p->values[k][p->n-1],MET_CO2);
      if(p->count==1) {
        label(c,0,it->hide_title?10:58,summary_width,64,value,fit_font(value,48,true,summary_width,64),custom&&(custom->mask&4)?wc(2):colors[k]);
        label(c,0,it->hide_title?78:126,summary_width,36,p->units[k],screen_ui_font(24,false),wc(3));
      } else {
        int y=(it->hide_title?0:38)+(int)k*(h-(it->hide_title?0:38))/(int)p->count;
        label(c,0,y,summary_width,26,p->names[k],screen_ui_font(20,false),legend_color(k));
        snprintf(b,sizeof(b),"%s %s",value,p->units[k]);
        label(c,0,y+26,summary_width,30,b,screen_ui_font(20,false),wc(2));
      }
    }
    plot_range(b,sizeof(b),p,it);
    lv_obj_t *range=label(c,plot_x,h-28,plot_w,28,b,screen_ui_font(24,false),wc(3));
    lv_obj_set_style_text_align(range,LV_TEXT_ALIGN_RIGHT,0);return;
  }
  if(p->kind==SC_CH_RING) {
    double total=0;unsigned last=p->n-1;for(unsigned k=0;k<p->count;k++)if(valid_at(p,k,last))total+=p->values[k][last];
    if(total<=0){label(c,0,64,w,80,"暂无有效数据",&zh32,wc(3));return;}
    int side=legend-54+reclaim;if(side>w)side=w;double sum=0;unsigned start=0;
    for(unsigned k=0;k<p->count;k++) {
      if(!valid_at(p,k,last))continue;
      sum+=p->values[k][last];unsigned end=(unsigned)(360*sum/total);
      lv_obj_t *arc=lv_arc_create(c);lv_obj_set_pos(arc,(w-side)/2,48-(reclaim?40:0));lv_obj_set_size(arc,side,side);
      lv_arc_set_rotation(arc,270);lv_arc_set_bg_angles(arc,0,360);lv_arc_set_angles(arc,start,end);
      lv_obj_set_style_arc_opa(arc,LV_OPA_TRANSP,LV_PART_MAIN);
      lv_obj_set_style_arc_color(arc,lv_color_hex(colors[k]),LV_PART_INDICATOR);
      lv_obj_set_style_arc_width(arc,30,LV_PART_INDICATOR);lv_obj_set_style_arc_rounded(arc,false,LV_PART_INDICATOR);
      lv_obj_remove_style(arc,NULL,LV_PART_KNOB);lv_obj_clear_flag(arc,LV_OBJ_FLAG_CLICKABLE);start=end;
    }
  } else {
    int right=p->axis[1]||p->axis[2]?80:8;
    int plot_height=legend-140+reclaim;
    lv_obj_t *plot=box(c,82,60-reclaim,w-82-right,plot_height,CARD,0);
    lv_obj_set_style_bg_opa(plot,LV_OPA_TRANSP,0);
      lv_obj_add_event_cb(plot,draw_plot,LV_EVENT_DRAW_MAIN,p);
    for(unsigned a=0;a<2;a++) {
      if(a&&!p->axis[1]&&!p->axis[2])continue;
      for(unsigned i=0;i<3;i++) {
        float v=p->hi[a]-(p->hi[a]-p->lo[a])*i/2;
        if(fabsf(v)>=10000)snprintf(b,sizeof(b),"%.0fk",(double)v/1000);
        else if(fabsf(v)>=1000)snprintf(b,sizeof(b),"%.1fk",(double)v/1000);
        else if(fabsf(v)>=10)snprintf(b,sizeof(b),"%.0f",(double)v);
        else snprintf(b,sizeof(b),"%.1f",(double)v);
        label(c,a?w-right:0,(reclaim?0:44)+i*plot_height/2,78,40,b,&zh32,wc(3));
      }
    }
    plot_range(b,sizeof(b),p,it);
    label(c,82,legend-44,w-90,40,b,&zh32,wc(3));
  }
  for(unsigned k=0;k<p->count;k++) {
    char value[32]="--";if(valid_at(p,k,p->n-1))number(value,sizeof(value),p->values[k][p->n-1],MET_CO2);
    if(p->axis[2]==2)snprintf(b,sizeof(b),"%s %s %s [%.0f-%.0f]",p->names[k],value,p->units[k],(double)p->lo[p->axis[k]],(double)p->hi[p->axis[k]]);
    else snprintf(b,sizeof(b),"%s %s %s",p->names[k],value,p->units[k]);
    label(c,0,legend+k*38,w,38,b,p->axis[2]==2?screen_ui_font(24,false):&zh32,legend_color(k));
  }
}
static bool fullscreen_image(const scene_item *it) {
  return it->type==SC_IMAGE && it->image_fit==2 && !it->x && !it->y && it->w==4 && it->h==6;
}
/* Match the existing five-item default layout; custom layouts keep their grid. */
static bool sense_default_home(const screen_model *m){
  if(m->page!=0)return false;
  unsigned mask=0,count=0;
  for(unsigned i=0;i<m->scene.count;i++){
    const scene_item *it=&m->scene.item[i];if(it->page!=0)continue;count++;
    if(it->x||it->w!=4||it->source||it->hide_title)continue;
    if(it->id==1&&it->type==SC_CLOCK&&it->y==0&&it->h==2)mask|=1;
    if(it->id==5&&it->type==SC_WEATHER&&it->y==2&&it->h==1)mask|=2;
    /* Keep the five-slot geometry fixed, but permit supported local sensor bindings. */
    if(it->type==SC_VALUE&&it->h==1&&it->value_mode==0&&it->binding<=MET_TVOC){
      if(it->id==2&&it->y==3)mask|=4;
      if(it->id==4&&it->y==4)mask|=8;
      if(it->id==3&&it->y==5)mask|=16;
    }
  }
  return count==5&&mask==31;
}
static bool sense_night(const screen_model *m){
  if(!strcmp(m->weather.provider,"sense-test-day"))return false;
  if(!strcmp(m->weather.provider,"sense-test-night"))return true;
  /* Temporary local-clock heuristic; provider/location day-night data will
   * replace this once the negotiated weather schema supports it. */
  return m->clock_valid&&(m->hour<6||m->hour>=19);
}
static void sense_home_weather(lv_obj_t *c,const screen_model *m,const scene_item *it,int w,int h){
  const screen_weather *v=&m->weather;bool good=v->valid&&!v->expired;
  char b[32]="--";if(good&&(v->fields&1))snprintf(b,sizeof(b),"%.0f°",(double)v->temperature);
  weather_icon_ex(c,(w-UI_SENSE_ICON_SIZE)/2,8,UI_SENSE_ICON_SIZE,v->icon,v->text,good,sense_night(m));
  lv_obj_t *o=label(c,0,h-110,w/2,42,v->location[0]?v->location:it->title,&zh32,wc(1));
  lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
  const lv_font_t *font=fit_font(b,88,true,w/2,104);
  o=label(c,w/2,h-110,w-w/2,font->line_height,b,font,good?wc(2):MUTED);
  lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
  o=label(c,0,h-62,w/2,42,v->expired?"已过期":good?screen_weather_text(english,v->text):"--",&zh32,wc(4));
  lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
}
static lv_obj_t *component(lv_obj_t *root,const screen_model *m,const scene_item *it,uint32_t now,lv_obj_t *existing) {
  if(existing&&it->type==SC_IMAGE&&stream.width&&stream.height) {
    lv_obj_t *clip=lv_obj_get_child(existing,-1);
    lv_obj_t *image=clip?lv_obj_get_child(clip,0):NULL;
    if(image&&lv_obj_check_type(image,&lv_img_class)&&
       lv_obj_get_width(image)==(int)stream.width&&lv_obj_get_height(image)==(int)stream.height) {
      /* The decoded arena changes in place. Keep the card and its letterbox
       * intact; invalidate only the transformed image's visible bounds. */
      lv_img_cache_invalidate_src(&stream_image_descriptor);
      lv_obj_invalidate(image);
      return existing;
    }
  }
  int x=UI_MARGIN+it->x*UI_COLUMN_PITCH,y=UI_GRID_TOP+it->y*UI_ROW_PITCH;
  int w=it->w*UI_COLUMN_PITCH-UI_GRID_GAP,h=it->h*UI_ROW_PITCH-UI_GRID_GAP;
  bool home=sense_default_home(m)&&it->page==0;
  if(home){
    if(it->type==SC_CLOCK){y=UI_GRID_TOP;h=UI_SENSE_CLOCK_H;}
    else if(it->type==SC_WEATHER){y=UI_GRID_TOP+UI_SENSE_CLOCK_H+UI_SENSE_GAP;h=UI_SENSE_WEATHER_H;}
    else {
      unsigned col=it->y-3;x=UI_MARGIN+col*UI_SENSE_SENSOR_PITCH;
      y=UI_SENSE_SENSOR_TOP;w=col==2?UI_GRID_WIDTH-2*UI_SENSE_SENSOR_PITCH:UI_SENSE_SENSOR_PITCH;
      h=UI_SENSE_SENSOR_H;
    }
  }
  bool clock=it->type==SC_CLOCK;
  bool camera_row=it->type==SC_IMAGE&&it->x==0&&it->w==4;
  bool monitor=camera_row&&it->h==6;
  bool fullscreen=fullscreen_image(it);
  if(camera_row){x=0;w=SCREEN_WIDTH;}
  if(fullscreen){y=0;h=SCREEN_HEIGHT;}
  custom=appearance_find(appearance,it->id);
  lv_obj_t *c=existing?existing:box(root,x,y,w,h,fullscreen?0:wc(0),fullscreen?0:12);
  reuse_labels=(clock||it->type==SC_VALUE)?c:NULL;reuse_index=0;
  if(existing&&!reuse_labels)lv_obj_clean(c);
  unsigned alpha=fullscreen?100:it->type==SC_IMAGE?0:appearance_opacity(appearance,custom,it->type,it->h,have_wallpaper);
  lv_obj_set_style_bg_opa(c,alpha*255/100,0);
  if(have_wallpaper) {lv_obj_set_style_border_width(c,it->type==SC_IMAGE?0:1,0);lv_obj_set_style_border_color(c,lv_color_hex(appearance_color(appearance,AP_LINE)),0);lv_obj_set_style_border_opa(c,alpha*100/100,0);}
  if(home){
    lv_obj_set_style_bg_opa(c,LV_OPA_TRANSP,0);
    lv_obj_set_style_border_width(c,it->type==SC_VALUE&&it->y<5?1:0,0);
    lv_obj_set_style_border_side(c,LV_BORDER_SIDE_RIGHT,0);
    lv_obj_set_style_border_color(c,lv_color_hex(wc(3)),0);
    lv_obj_set_style_border_opa(c,LV_OPA_50,0);
    lv_obj_set_style_radius(c,0,0);
  }
  int pad=clock||camera_row?0:home&&it->type==SC_VALUE?5:12;w-=pad*2;h-=monitor?0:24;
  lv_obj_set_style_pad_left(c,pad,0);lv_obj_set_style_pad_top(c,monitor?0:12,0);
  const scene_data *d=data_for(m,it->id);bool fresh=scene_data_fresh(d,now);
  char b[256];
  if(clock && it->page==0 && it->w==4 && it->h>=2) {
    reuse_labels=NULL;
    clock_home_update(c,m,w,h,home);
    return c;
  }
  if(clock) {
    bool compact=it->h==1;int time_width=compact?w*3/5:w;
    const lv_font_t *time_font=compact||it->w<4?&clock72:&clock_font;
    snprintf(b,sizeof(b),m->clock_valid?"%02u:%02u":"--:--",m->hour,m->minute);
    lv_obj_t *o=label(c,0,compact?(h-time_font->line_height)/2:10,time_width,compact?time_font->line_height:it->w==4?144:100,b,time_font,wc(2));
    lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);lv_obj_set_style_text_letter_space(o,-2,0);
    if(m->clock_valid) {
      /* Gregorian civil date from days since 1970; independent of libc TZ. */
      unsigned z=m->local_day+719468,era=z/146097,doe=z-era*146097;
      unsigned yoe=(doe-doe/1460+doe/36524-doe/146096)/365;
      unsigned doy=doe-(365*yoe+yoe/4-yoe/100),mp=(5*doy+2)/153;
      unsigned day=doy-(153*mp+2)/5+1,month=mp<10?mp+3:mp-9;
      static const char *days[]={"日","一","二","三","四","五","六"};
      if(english) {
        static const char *months[]={"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
        static const char *week[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
        snprintf(b,sizeof(b),"%s %u · %s",months[month-1],day,week[(m->local_day+4)%7]);
      } else snprintf(b,sizeof(b),"%u月%u日 · 周%s",month,day,days[(m->local_day+4)%7]);
    } else strcpy(b,"-- / --");
    int date_x=compact?time_width+12:0,date_width=w-date_x;
    o=label(c,date_x,compact?(h-40)/2:it->w==4?164:114,date_width,40,b,compact?fit_font(b,28,false,date_width,40):&zh32,wc(3));lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
    return c;
  }
  bool full=it->w==4&&it->h==6;
  const char *title=(fullscreen||it->hide_title)?"":it->type==SC_WEATHER&&m->weather.location[0]?m->weather.location:it->title;
  bool wide_weather=it->type==SC_WEATHER&&it->w==4&&it->h<=2;
  if(title[0]&&it->type!=SC_VALUE&&!(wide_weather&&it->h==1)&&(!(it->type==SC_LINE||it->type==SC_BAR||it->type==SC_PIE)||it->h>=4)&&
     (!full||strcmp(title,m->scene.page[it->page].title)))label(c,0,0,it->type==SC_WEATHER&&!full&&!wide_weather?w-46:w,40,title,&zh32,wc(1));
  if(it->type==SC_VALUE) {
    bool local=it->binding<SCREEN_METRICS;
    bool ok=local?screen_sample_valid(m,it->binding,now):fresh&&d->count;
    if(it->binding==MET_HCHO)ok=false;
    float v=local?m->samples[it->binding].value:ok?d->values[0]:0;
    bool grade=it->value_mode==SC_VALUE_GRADE||
               (local&&it->binding==MET_TVOC&&it->value_mode==SC_VALUE_AUTO);
    if(local&&it->binding==MET_TVOC&&grade) strcpy(b,screen_tvoc_text(ok?m->tvoc_level:0));
    else if(grade)snprintf(b,sizeof(b),"%s",fresh&&d->text[0]?d->text:"--");
    else if(ok) number(b,sizeof(b),v,it->binding);else strcpy(b,"--");
    bool warming=local&&it->binding==MET_TVOC&&!ok&&m->tvoc_warmup_seconds_remaining;
    if(warming)snprintf(b,sizeof(b),"%02lu:%02lu",(unsigned long)(m->tvoc_warmup_seconds_remaining/60),(unsigned long)(m->tvoc_warmup_seconds_remaining%60));
    unsigned color=ok?wc(2):MUTED;
    if(it->binding==MET_TVOC&&m->tvoc_level==3)color=appearance_color(appearance,AP_DANGER);
    const char *unit=it->unit;if(local)unit=metric_unit(it->binding);
    if(grade||it->binding==MET_HCHO)unit="";
    if(warming)unit=english?"Wait":"等待";
    if(home){
      lv_obj_t *o=label(c,0,0,w,30,title,screen_ui_font(28,false),wc(1));
      lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
      const lv_font_t *font=fit_font(b,54,true,w,h-62);
      o=label(c,0,32+(h-62-font->line_height)/2,w,font->line_height,b,font,color);
      lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
      o=label(c,0,h-29,w,28,unit,screen_ui_font(20,false),wc(3));
      lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
    }else value_card(c,it,title,!local&&d&&!fresh?"已过期":unit,b,grade,color,w,h);
  } else if(it->type==SC_TEXT) {
    const char *body=fresh?d->text:it->text[0]?it->text:d?"已过期":"--";
    int top=it->hide_title?0:52;
    label(c,0,top,w,h-top,body,&zh32,fresh||it->text[0]?wc(4):MUTED);
  } else if(it->type==SC_LINE||it->type==SC_BAR||it->type==SC_PIE) {
    chart(c,m,it,d,now,w,h);
  } else if(it->type==SC_WEATHER) {
    if(home)sense_home_weather(c,m,it,w,h);else weather_card(c,&m->weather,it,w,h);
  } else if(it->type==SC_REMINDERS) {
    unsigned row=0;int top=it->hide_title?0:52;
    for(unsigned i=0;i<REMINDER_MAX;i++)if(m->reminders[i].unread&&top+(int)row*174<h-40) {
      const reminder_notice *r=&m->reminders[i];int y=top+row*174;
      label(c,0,y,w,42,r->title,&zh32,wc(1));label(c,0,y+48,w,h-y-48<108?h-y-48:108,r->text,&zh32,wc(4));row++;
    }
    if(!row)label(c,0,64,w,80,"暂无提醒",&zh32,MUTED);
  } else if(it->type==SC_IMAGE) {
    int top=(fullscreen||it->hide_title)?0:48;
    if(stream.width&&stream.height){
      lv_obj_t *image=picture(c,&stream_image_descriptor,stream.pixels,stream.width,stream.height,0,top,w,h-top,it->image_fit!=0);
      if(image&&fullscreen){
        unsigned a=((unsigned)w*256+stream.width-1)/stream.width;
        unsigned b=((unsigned)h*256+stream.height-1)/stream.height;
        unsigned zoom=a>b?a:b;
        if(zoom<=65535u)lv_img_set_zoom(image,zoom);
      }
      if(image&&!it->image_fit){
        lv_point_t pivot;lv_img_get_pivot(image,&pivot);
        /* LVGL aligns the unscaled box; compensate its zoom around the pivot
         * so the visible contained frame starts at the camera region top. */
        int scaled=(int32_t)pivot.y*((int)lv_img_get_zoom(image)-256);
        int offset=(scaled<0?scaled-255:scaled)/256;
        lv_obj_align(image,LV_ALIGN_TOP_MID,0,offset);
      }
    }
    else label(c,0,top,w,h-top,fullscreen?(english?"Waiting for photo":"等待相册画面"):(english?"Waiting for camera":"等待摄像头画面"),&zh32,MUTED);
  }
  return c;
}
static uint64_t hash_bytes(uint64_t h,const void *v,size_t n) {
  const uint8_t *p=v;while(n--){h^=*p++;h*=1099511628211ULL;}return h;
}
/* Exclude sample timestamps and unrelated pages. Freshness, minute history,
 * TTL expiry and every visible payload still invalidate the cached tree. */
static uint64_t structure_hash(const screen_model *m) {
  uint64_t hash=14695981039346656037ULL;
#define HASH(value) hash=hash_bytes(hash,&(value),sizeof(value))
  HASH(screen_font_resources.state);HASH(screen_font_resources.crc);
  HASH(m->appearance);HASH(wallpaper.kind);HASH(wallpaper.ready);HASH(wallpaper.crc);
  HASH(m->page);HASH(m->scene);HASH(m->ota);
  unsigned asset_generation=sense_assets_generation();HASH(asset_generation);
#undef HASH
  return hash;
}
static uint64_t content_hash(const screen_model *m,const scene_item *it,uint32_t now) {
  uint64_t hash=14695981039346656037ULL;
#define HASH(value) hash=hash_bytes(hash,&(value),sizeof(value))
    if(it->type==SC_CLOCK){HASH(m->clock_valid);HASH(m->hour);HASH(m->minute);if(it->page==0&&it->w==4&&it->h>=2)HASH(m->second);HASH(m->local_day);}
    else if(it->type==SC_VALUE&&it->binding<SCREEN_METRICS) {
      bool valid=screen_sample_valid(m,it->binding,now);HASH(valid);
      char text[32]="--";
      bool grade=it->binding==MET_TVOC&&it->value_mode!=SC_VALUE_NUMBER;
      if(valid&&!grade)number(text,sizeof(text),m->samples[it->binding].value,it->binding);
      hash=hash_bytes(hash,text,strlen(text));if(it->binding==MET_TVOC){HASH(m->tvoc_level);if(!valid)HASH(m->tvoc_warmup_seconds_remaining);}
    } else if(it->type==SC_WEATHER) {
      HASH(m->weather.valid);HASH(m->weather.expired);
      if(sense_default_home(m)){bool night=sense_night(m);HASH(night);}
      /* Provider refresh timestamps do not change the displayed forecast. */
      hash=hash_bytes(hash,&m->weather.fields,sizeof(m->weather)-offsetof(screen_weather,fields));
    }
    else if(it->type==SC_REMINDERS)hash=hash_bytes(hash,m->reminders,sizeof(m->reminders));
    else if(it->type==SC_IMAGE){const media_notice *notice=media_current(&media);if(!notice||!notice->source[0]){HASH(stream.pixel_crc);HASH(media.source_ready);HASH(stream.width);HASH(stream.height);}}
    if((it->type==SC_LINE||it->type==SC_BAR||it->type==SC_PIE)&&it->binding!=SC_BIND_EXTERNAL) {
      uint32_t minute=now/60000;HASH(minute);HASH(m->head);HASH(m->count);
      unsigned bindings[]={it->binding,it->binding2,it->binding3};
      for(unsigned k=0;k<(it->series_count?it->series_count:1)&&k<3;k++) {
        unsigned b=bindings[k];bool valid=screen_sample_valid(m,b,now);HASH(valid);
        /* Once history exists, plots represent minute samples. A live sensor
         * packet must not repeatedly rescan 24 hours or redraw every chart. */
        if(valid&&!m->count){char text[32];number(text,sizeof(text),m->samples[b].value,b);hash=hash_bytes(hash,text,strlen(text));}
      }
    }
    const scene_data *d=data_for(m,it->id);bool fresh=scene_data_fresh(d,now);HASH(fresh);
    if(d){HASH(d->count);hash=hash_bytes(hash,d->text,sizeof(*d)-offsetof(scene_data,text));}
#undef HASH
  return hash;
}
static void draw_network(lv_event_t *e) {
  bool online=*(const bool *)lv_event_get_user_data(e);
  lv_area_t a;lv_obj_get_coords(lv_event_get_target(e),&a);
  lv_draw_ctx_t *ctx=lv_event_get_draw_ctx(e);
  lv_draw_arc_dsc_t arc;lv_draw_arc_dsc_init(&arc);
  arc.color=lv_color_hex(online?colors[0]:MUTED);arc.width=3;arc.rounded=1;
  lv_point_t center={a.x1+16,a.y1+27};
  for(unsigned radius=8;radius<=20;radius+=6)lv_draw_arc(ctx,&arc,&center,radius,225,315);
  lv_draw_rect_dsc_t dot;lv_draw_rect_dsc_init(&dot);
  dot.bg_color=arc.color;dot.radius=LV_RADIUS_CIRCLE;
  lv_area_t point={center.x-1,center.y-1,center.x+1,center.y+1};lv_draw_rect(ctx,&dot,&point);
  if(!online) {
    lv_draw_line_dsc_t line;lv_draw_line_dsc_init(&line);
    line.color=arc.color;line.width=2;line.round_start=line.round_end=1;
    lv_point_t from={a.x1+3,a.y1+4},to={a.x1+29,a.y1+29};lv_draw_line(ctx,&line,&from,&to);
  }
}
static void draw_charging(lv_event_t *e) {
  lv_area_t a;lv_obj_get_coords(lv_event_get_target(e),&a);
  lv_draw_line_dsc_t line;lv_draw_line_dsc_init(&line);
  line.color=lv_color_hex(INK);line.width=3;line.round_start=line.round_end=1;
  lv_point_t points[]={{a.x1+11,a.y1+2},{a.x1+5,a.y1+11},{a.x1+12,a.y1+9},{a.x1+6,a.y1+18}};
  for(unsigned i=1;i<4;i++)lv_draw_line(lv_event_get_draw_ctx(e),&line,&points[i-1],&points[i]);
}
/* This layer is independent of the business page. Stable LVGL objects let
 * text, queue metadata and live pixels invalidate only their own rectangles. */
static bool notification_ui(lv_obj_t *root,const screen_model *m,bool reset) {
  static struct {
    lv_obj_t *overlay,*heading,*back[2],*card,*title,*text,*loading,*image,*dots[5];
    unsigned count,view,width,height,image_height;
    uint32_t crc;
    bool remote;
  } n;
  if(reset)memset(&n,0,sizeof(n));
  const media_notice *notice=media_current(&media);
  if(!notice||media.suspended||m->ota) {
    if(!n.overlay)return false;
    lv_obj_del(n.overlay);memset(&n,0,sizeof(n));return true;
  }
  bool created=!n.overlay,changed=created;
  if(created) {
    n.overlay=box(root,0,0,480,854,BG,0);
    n.heading=label(n.overlay,24,24,432,44,"",&zh32,INK);
    n.back[0]=box(n.overlay,40,80,400,660,lv_color_to32(lv_color_mix(lv_color_hex(CARD),lv_color_hex(BG),110))&0xffffff,28);
    n.back[1]=box(n.overlay,28,96,424,660,lv_color_to32(lv_color_mix(lv_color_hex(CARD),lv_color_hex(BG),180))&0xffffff,28);
    n.card=box(n.overlay,16,112,448,662,CARD,28);
    n.title=label(n.card,20,20,408,80,"",&zh32,INK);
    n.text=label(n.card,20,112,408,526,"",screen_ui_font(28,false),INK);
    n.loading=label(n.card,20,108,408,44,english?"Loading image…":"正在加载画面…",&zh32,MUTED);
    label(n.overlay,24,786,432,25,english?"Tap to dismiss · Double-tap to switch":"单击确认 · 双击切换",screen_ui_font(20,false),MUTED);
    for(unsigned i=0;i<5;i++)n.dots[i]=box(n.overlay,0,830,12,12,GRID,6);
  }
  unsigned count=media_count(&media),view=media_view(&media),limit=count<MEDIA_STACK?count:MEDIA_STACK;
  if(created||n.count!=count||n.view!=view) {
    char heading[64];snprintf(heading,sizeof(heading),english?"Notifications  %u/%u":"通知  %u/%u",view,count);
    lv_label_set_text(n.heading,heading);
    for(unsigned i=0;i<2;i++) {
      bool show=count>(i?1u:2u);
      if(show)lv_obj_clear_flag(n.back[i],LV_OBJ_FLAG_HIDDEN);
      else lv_obj_add_flag(n.back[i],LV_OBJ_FLAG_HIDDEN);
    }
    int left=(480-(int)(limit+1)*28)/2;
    for(unsigned i=0;i<5;i++) {
      if(i<=limit)lv_obj_clear_flag(n.dots[i],LV_OBJ_FLAG_HIDDEN);
      else lv_obj_add_flag(n.dots[i],LV_OBJ_FLAG_HIDDEN);
      lv_obj_set_x(n.dots[i],left+(int)i*28+8);
      lv_obj_set_style_bg_color(n.dots[i],lv_color_hex(i==view?INK:GRID),0);
    }
    n.count=count;n.view=view;changed=true;
  }
  const char *title=screen_translate(english,notice->title),*text=screen_translate(english,notice->text);
  if(strcmp(lv_label_get_text(n.title),title)) {lv_label_set_text(n.title,title);changed=true;}
  bool remote=notice->source[0]!=0;
  unsigned width=remote?(media.source_ready?stream.width:0):media.width;
  unsigned height=remote?(media.source_ready?stream.height:0):media.height;
  unsigned image_height=text[0]?280:520;
  bool layout=created||width!=n.width||height!=n.height||remote!=n.remote||image_height!=n.image_height;
  if(layout) {
    if(n.image) {lv_obj_del(lv_obj_get_parent(n.image));n.image=NULL;}
    if(width&&height)n.image=picture(n.card,&media_image_descriptor,remote?stream.pixels:media.pixels,width,height,12,108,424,image_height,false);
    if(remote&&(!width||!height))lv_obj_clear_flag(n.loading,LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(n.loading,LV_OBJ_FLAG_HIDDEN);
    n.width=width;n.height=height;n.remote=remote;n.image_height=image_height;changed=true;
  }
  int text_top=(width&&height)?108+(int)image_height+12:remote?168:112;
  if(layout||strcmp(lv_label_get_text(n.text),text)) {
    int available=638-text_top;unsigned size=28;lv_point_t bounds;
    while(size>16) {lv_txt_get_size(&bounds,text,screen_ui_font(size,false),0,0,408,LV_TEXT_FLAG_NONE);if(bounds.y<=available)break;size-=2;}
    lv_label_set_text(n.text,text);lv_obj_set_y(n.text,text_top);lv_obj_set_height(n.text,available);
    lv_obj_set_style_text_font(n.text,screen_ui_font(size,false),0);changed=true;
  }
  uint32_t crc=remote?stream.pixel_crc:media.pixel_crc;
  if(n.image&&(layout||n.crc!=crc)) {
    lv_img_cache_invalidate_src(&media_image_descriptor);lv_obj_invalidate(n.image);changed=true;
  }
  n.crc=crc;
  return changed;
}
/* Album is not a notification or a persistent layout mutation. */
/* One transparent overlay and one timer; all particles are sampled from
 * the bounded timeline. No frame buffer, decoded image bank or per-particle
 * LVGL object. Procedural artwork is a fallback until licensed assets load. */
static struct {
  sense_timeline timeline; lv_obj_t *layer; lv_timer_t *timer;
  uint32_t end,frame,last_draw_total_us,last_draw_pixels,frame_id,last_draw_frame_id;
  unsigned key,auto_stable,auto_overload; uint16_t interval_ms;
  uint8_t mode,complexity,cached_count,active_particles; bool played;
  sense_pose poses[SENSE_MAX_TRACKS],next_poses[SENSE_MAX_TRACKS];
  lv_area_t bounds[SENSE_MAX_TRACKS],next_bounds[SENSE_MAX_TRACKS];
  uint8_t visible[SENSE_MAX_TRACKS],next_visible[SENSE_MAX_TRACKS],cached_kind[SENSE_MAX_TRACKS];
} sense_weather_ui;
static void sense_rect(lv_draw_ctx_t *ctx,int x,int y,int w,int h,
                       unsigned color,unsigned opacity,int radius) {
  if(w<=0||h<=0||!opacity)return;
  lv_draw_rect_dsc_t d;lv_draw_rect_dsc_init(&d);
  d.bg_color=lv_color_hex(color);d.bg_opa=(lv_opa_t)opacity;d.radius=radius;
  lv_area_t a={x,y,x+w-1,y+h-1};lv_draw_rect(ctx,&d,&a);
}
static void sense_line(lv_draw_ctx_t *ctx,int x,int y,int xx,int yy,
                       unsigned color,unsigned opacity,int width) {
  if(!opacity)return;
  lv_draw_line_dsc_t d;lv_draw_line_dsc_init(&d);
  d.color=lv_color_hex(color);d.opa=(lv_opa_t)opacity;
  d.width=width;d.round_start=d.round_end=1;
  lv_point_t a={x,y},b={xx,yy};lv_draw_line(ctx,&d,&a,&b);
}
/* HD soft textures share the reserved renderer tail; low-memory fallback
 * stays resident. No retained pointers or NOR reads in the draw path. */
static uint8_t haze_small[32*16*3],halo_small[24*24*3];
static unsigned soft_generation;
static bool soft_ready,soft_hd;
static void soft_generate(uint8_t *data,int w,int h,bool halo){
  for(int y=0;y<h;y++)for(int x=0;x<w;x++){
    int dx=2*x+1-w,dy=2*y+1-h;
    int edge=256-dx*dx*256/(w*w)-dy*dy*256/(h*h);
    if(edge<0)edge=0;
    unsigned a=(unsigned)(edge*edge/256);
    if(halo){
      int r2=(dx*dx+dy*dy)*576/(w*w);
      int v=180-r2*180/576;
      if(v<0)v=0;
      if(r2<180)v=v*r2/180;
      a=(unsigned)v;
    }else a=a*(unsigned)(190+((x*13+y*7+(x*y)%17)%41))/256;
    unsigned i=(unsigned)(y*w+x)*3;
    data[i]=255;data[i+1]=255;data[i+2]=(uint8_t)a;
  }
}
static void sense_soft_draw(lv_draw_ctx_t *ctx,int x,int y,bool halo,
                            unsigned target,unsigned color,unsigned alpha){
  uint8_t *work=sense_assets_hd_workspace();
  bool hd=work!=NULL;
  unsigned gen=sense_assets_generation();
  uint8_t *haze=hd?work+SENSE_HD_CLOCK_BYTES:haze_small;
  uint8_t *glow=hd?haze+96*48*3:halo_small;
  int hw=hd?96:32,hh=hd?48:16,gw=hd?96:24;
  if(!soft_ready||soft_hd!=hd||soft_generation!=gen){
    soft_generate(haze,hw,hh,false);soft_generate(glow,gw,gw,true);
    soft_ready=true;soft_hd=hd;soft_generation=gen;
  }
  int w=halo?gw:hw,h=halo?gw:hh;
  lv_draw_img_dsc_t d;lv_draw_img_dsc_init(&d);
  d.opa=(lv_opa_t)alpha;d.zoom=(uint16_t)(target*256u/(unsigned)w);d.pivot=(lv_point_t){0,0};
  d.antialias=1;d.recolor=lv_color_hex(color);d.recolor_opa=LV_OPA_COVER;
  lv_area_t r={x,y,x+w-1,y+h-1};
  sense_decoded_draw(ctx,&d,&r,halo?glow:haze);
}
/* A loaded alternative is preferable to mixing vector clouds with textures.
 * Request the desired sprite asynchronously; reuse any already cached cloud. */
static unsigned sense_cloud_asset(unsigned id,sense_sprite *sprite){
  if(sense_assets_get(id,sprite))return id;
  for(unsigned i=SENSE_ASSET_CLOUD_1;i<=SENSE_ASSET_CLOUD_9;i++)
    if(sense_assets_peek(i,sprite))return i;
  return 0;
}
static int sense_sun_y(const lv_area_t *a){
  return a->y1+UI_SENSE_WEATHER_TOP+12+8+UI_SENSE_ICON_SIZE/2;
}
#define SENSE_HALO_SIZE 288
#define SENSE_MIST_W 192
#define SENSE_MIST_H 96
static void sense_cloud_draw(lv_draw_ctx_t *ctx,int x,int y,unsigned alpha,bool dark){
  sense_soft_draw(ctx,x,y,false,160,
                 dark?0x708290:0xcadce5,alpha*3/5);
}
/* Approximate the original two moving gradient stops with twelve strips.
 * Draw source texture through clipped strips; no extra alpha surface. */
static void sense_streaks(lv_draw_ctx_t *ctx,const lv_area_t *a,uint32_t elapsed) {
  if(elapsed<8000||elapsed>=9500)return;
  unsigned fade=elapsed<9200?128u:128u*(9500-elapsed)/300u;
  unsigned wipe=elapsed<=8100?0:elapsed>=8450?1000:(elapsed-8100)*1000/350;
  int w=lv_area_get_width(a),h=lv_area_get_height(a);
  int x=a->x1+w*100/500,y=a->y1+h*40/280,ww=w*295/500,hh=h*210/280;
  sense_sprite sprite;
  bool have=sense_assets_get(SENSE_ASSET_STREAKS,&sprite);
  unsigned zoom=have?(unsigned)ww*256/sprite.width:0;
  const lv_area_t *saved=ctx->clip_area;
  for(unsigned k=0;k<12;k++){
    unsigned center=(k*1000+500)/12;
    if(center<wipe)continue;
    unsigned alpha=fade;
    if(center-wipe<100)alpha=alpha*(center-wipe)/100;
    lv_area_t clip={x+(int)(k*ww/12),y,x+(int)((k+1)*ww/12)-1,y+hh-1};
    if(clip.x1<saved->x1)clip.x1=saved->x1;
    if(clip.y1<saved->y1)clip.y1=saved->y1;
    if(clip.x2>saved->x2)clip.x2=saved->x2;
    if(clip.y2>saved->y2)clip.y2=saved->y2;
    if(clip.x1>clip.x2||clip.y1>clip.y2)continue;
    ctx->clip_area=&clip;
    if(have&&zoom)sense_sprite_draw(ctx,SENSE_ASSET_STREAKS,x,y,alpha,zoom,0);
    else sense_line(ctx,x+(int)(k*ww/12)+3,y,x+(int)(k*ww/12)+3,y+hh,0xc8e8ff,alpha/3,2);
    ctx->clip_area=saved;
  }
}
static bool sense_wiper_sprite(lv_draw_ctx_t *ctx,int x,int y,int length,int angle){
  sense_sprite sprite;
  if(!sense_assets_get(SENSE_ASSET_WIPER,&sprite))return false;
  lv_draw_img_dsc_t d;lv_draw_img_dsc_init(&d);
  d.opa=255;d.zoom=(uint16_t)(length*256/sprite.height);
  d.angle=(int16_t)(angle*10);d.pivot=(lv_point_t){sprite.width/2,0};d.antialias=0;
  lv_area_t r={x-sprite.width/2,y,x-sprite.width/2+sprite.width-1,y+sprite.height-1};
  sense_decoded_draw(ctx,&d,&r,sprite.data);return true;
}
static bool sense_area_intersects(const lv_area_t *a,const lv_area_t *b) {
  return a->x1<=b->x2&&a->x2>=b->x1&&a->y1<=b->y2&&a->y2>=b->y1;
}
/* Limit particle footprints independently of pack resolution. Old small
 * packs retain their original native size; HD resources can downsample. */
static unsigned sense_particle_zoom(unsigned kind,const sense_sprite *s,unsigned zoom){
  unsigned side=s->width>s->height?s->width:s->height,limit=0;
  switch(kind){case SENSE_RAIN:limit=32;break;case SENSE_GLASS:limit=40;break;
    case SENSE_SNOW:limit=40;break;case SENSE_ICICLE:limit=48;break;default:break;}
  if(limit&&side>limit)zoom=zoom*limit/side;
  return zoom?zoom:1;
}
static void sense_weather_track_bounds(const lv_area_t *a,unsigned kind,
                                       const sense_pose *p,lv_area_t *r) {
  int w=lv_area_get_width(a),h=lv_area_get_height(a);
  int x=a->x1+p->x*w/500,y=a->y1+p->y*h/280,bw=32,bh=32;
  int sprite_x=x,sprite_y=y;
  unsigned asset=0,zoom=256;
  switch(kind){
  case SENSE_CLOUD:case SENSE_RAIN_CLOUD:asset=SENSE_ASSET_CLOUD_1+p->sprite-1;break;
  case SENSE_RAIN:asset=SENSE_ASSET_RAIN;break;
  case SENSE_GLASS:asset=SENSE_ASSET_GLASS_1+p->sprite-1;break;
  case SENSE_SNOW:asset=SENSE_ASSET_SNOW_1+p->sprite-1;zoom=p->scale;break;
  case SENSE_ICICLE:asset=SENSE_ASSET_ICICLE_1+p->sprite-1;zoom=p->scale;break;
  default:break;
  }
  switch(kind) {
  case SENSE_CLOUD: case SENSE_RAIN_CLOUD: bw=160;bh=80;break;
  case SENSE_RAIN: x-=8;y-=8;bw=40;bh=44;break;
  case SENSE_GLASS: x-=12;y-=16;bw=48;bh=48;break;
  case SENSE_SNOW: x-=28;y-=28;bw=56;bh=56;break;
  case SENSE_ICICLE: x-=12;y-=8;bw=40;bh=72;break;
  case SENSE_SUN_GLOW: {
    int cx=a->x1+w/2,cy=sense_sun_y(a);
    x=cx-SENSE_HALO_SIZE/2;y=cy-SENSE_HALO_SIZE/2;bw=bh=SENSE_HALO_SIZE;break;
  }
  case SENSE_STAR: x-=8;y-=8;bw=16;bh=16;break;
  case SENSE_MIST: bw=SENSE_MIST_W;bh=SENSE_MIST_H;break;
  case SENSE_WIND: x-=4;y-=8;bw=w/5+20;bh=24;break;
  case SENSE_FROST:case SENSE_LIGHTNING:case SENSE_WIPER:
    *r=*a;return;
  default: *r=*a;return;
  }
  r->x1=x-4;r->y1=y-4;r->x2=x+bw+3;r->y2=y+bh+3;
  sense_sprite sprite;
  bool cloud=kind==SENSE_CLOUD||kind==SENSE_RAIN_CLOUD;
  if(asset&&zoom&&(cloud?sense_cloud_asset(asset,&sprite)!=0:sense_assets_get(asset,&sprite))){
    if(cloud)
      zoom=sense_cloud_zoom(sprite.width,sprite.height,w,kind==SENSE_RAIN_CLOUD);
    else zoom=sense_particle_zoom(kind,&sprite,zoom);
    lv_area_t actual;
    _lv_img_buf_get_transformed_area(&actual,sprite.width,sprite.height,0,zoom,&(lv_point_t){0,0});
    lv_area_move(&actual,sprite_x,sprite_y);
    if(actual.x1-4<r->x1)r->x1=actual.x1-4;
    if(actual.y1-4<r->y1)r->y1=actual.y1-4;
    if(actual.x2+4>r->x2)r->x2=actual.x2+4;
    if(actual.y2+4>r->y2)r->y2=actual.y2+4;
  }
  if(r->x1<a->x1)r->x1=a->x1;
  if(r->y1<a->y1)r->y1=a->y1;
  if(r->x2>a->x2)r->x2=a->x2;
  if(r->y2>a->y2)r->y2=a->y2;
}
static bool sense_pose_changed(const sense_pose *a,const sense_pose *b) {
  return a->x!=b->x||a->y!=b->y||a->opacity!=b->opacity||
         a->scale!=b->scale||a->sprite!=b->sprite||a->angle!=b->angle;
}
/* Invalidate only the old/new particle footprints. Flash, frost and wiper
 * intentionally retain a full-layer refresh because they alter the backdrop. */
static void sense_weather_union(lv_area_t *dst,bool *valid,const lv_area_t *src){
 if(!*valid){*dst=*src;*valid=true;return;}
 if(src->x1<dst->x1)dst->x1=src->x1;
 if(src->y1<dst->y1)dst->y1=src->y1;
 if(src->x2>dst->x2)dst->x2=src->x2;
 if(src->y2>dst->y2)dst->y2=src->y2;
}
static unsigned sense_weather_group(unsigned kind){
 switch(kind){case SENSE_RAIN:case SENSE_SNOW:case SENSE_GLASS:return 1;
 case SENSE_LIGHTNING:case SENSE_WIPER:return 2;default:return 0;}
}
static bool sense_weather_full_kind(unsigned kind){
 return kind==SENSE_MIST||kind==SENSE_FROST||kind==SENSE_LIGHTNING||kind==SENSE_WIPER;
}
static uint32_t sense_weather_area_pixels(const lv_area_t *a){
 uint32_t w=(uint32_t)lv_area_get_width(a),h=(uint32_t)lv_area_get_height(a);return w*h;
}
static bool sense_weather_bounds_changed(const lv_area_t *a,const lv_area_t *b){
 return a->x1!=b->x1||a->y1!=b->y1||a->x2!=b->x2||a->y2!=b->y2;
}
/* Cache one pose and transformed bound per particle per animation tick.
 * LVGL can draw the same overlay in several strips; those callbacks no longer
 * resample timelines or redo asset lookup/geometry for every strip. */
static void sense_weather_invalidate(void){
 if(!sense_weather_ui.layer||lv_obj_has_flag(sense_weather_ui.layer,LV_OBJ_FLAG_HIDDEN))return;
 lv_area_t layer;lv_obj_get_coords(sense_weather_ui.layer,&layer);
 lv_area_t groups[3]={{0}},combined={0};bool group_valid[3]={false,false,false},combined_valid=false,full=false;
 unsigned count=sense_weather_ui.cached_count>sense_weather_ui.timeline.count?sense_weather_ui.cached_count:sense_weather_ui.timeline.count;
 for(unsigned i=0;i<count;i++){
  bool was=i<sense_weather_ui.cached_count&&sense_weather_ui.visible[i];
  bool is=i<sense_weather_ui.timeline.count&&sense_weather_ui.next_visible[i];
  if(!was&&!is)continue;
  unsigned old_kind=was?sense_weather_ui.cached_kind[i]:0;
  unsigned new_kind=is?sense_weather_ui.timeline.tracks[i].kind:0;
  if(was&&is&&old_kind==new_kind&&!sense_pose_changed(&sense_weather_ui.poses[i],&sense_weather_ui.next_poses[i])&&!sense_weather_bounds_changed(&sense_weather_ui.bounds[i],&sense_weather_ui.next_bounds[i]))continue;
  if((was&&sense_weather_full_kind(old_kind))||(is&&sense_weather_full_kind(new_kind))){full=true;continue;}
  lv_area_t dirty={0};
  if(was)dirty=sense_weather_ui.bounds[i];
  if(is){const lv_area_t *next=&sense_weather_ui.next_bounds[i];
   if(!was)dirty=*next;else{if(next->x1<dirty.x1)dirty.x1=next->x1;if(next->y1<dirty.y1)dirty.y1=next->y1;if(next->x2>dirty.x2)dirty.x2=next->x2;if(next->y2>dirty.y2)dirty.y2=next->y2;}}
  if(dirty.x1>dirty.x2||dirty.y1>dirty.y2)continue;
  sense_weather_union(&combined,&combined_valid,&dirty);
  unsigned kind=is?new_kind:old_kind;
  if(sense_weather_ui.complexity==SCREEN_WEATHER_COMPLEXITY_HIGH)screen_invalidate_area(&dirty);
  else if(sense_weather_ui.complexity==SCREEN_WEATHER_COMPLEXITY_BALANCED){unsigned g=sense_weather_group(kind);sense_weather_union(&groups[g],&group_valid[g],&dirty);}
 }
 uint32_t screen_pixels=sense_weather_area_pixels(&layer);
 if(full){screen_invalidate_area(&layer);return;}
 if(sense_weather_ui.complexity==SCREEN_WEATHER_COMPLEXITY_BALANCED){
  uint32_t total=0;for(unsigned i=0;i<3;i++)if(group_valid[i])total+=sense_weather_area_pixels(&groups[i]);
  if(total>screen_pixels*7u/10u)screen_invalidate_area(&layer);
  else for(unsigned i=0;i<3;i++)if(group_valid[i])screen_invalidate_area(&groups[i]);
 }else if(sense_weather_ui.complexity==SCREEN_WEATHER_COMPLEXITY_LIGHT&&combined_valid){
  if(sense_weather_area_pixels(&combined)>screen_pixels*7u/10u)screen_invalidate_area(&layer);
  else screen_invalidate_area(&combined);
 }
}
static void sense_weather_prepare_frame(uint32_t now){
 if(!sense_weather_ui.layer)return;
 lv_area_t layer;lv_obj_get_coords(sense_weather_ui.layer,&layer);
 memset(sense_weather_ui.next_visible,0,sizeof(sense_weather_ui.next_visible));
 memset(sense_weather_ui.next_bounds,0,sizeof(sense_weather_ui.next_bounds));
 unsigned active=0;
 for(unsigned i=0;i<sense_weather_ui.timeline.count;i++){
  sense_pose p={0};
  if(sense_sample(&sense_weather_ui.timeline,i,now,&p)&&p.opacity){
   sense_weather_ui.next_poses[i]=p;sense_weather_ui.next_visible[i]=1;++active;
   sense_weather_track_bounds(&layer,sense_weather_ui.timeline.tracks[i].kind,&p,&sense_weather_ui.next_bounds[i]);
  }else sense_weather_ui.next_poses[i]=p;
 }
 sense_weather_invalidate();
 memcpy(sense_weather_ui.poses,sense_weather_ui.next_poses,sizeof(sense_weather_ui.poses));
 memcpy(sense_weather_ui.bounds,sense_weather_ui.next_bounds,sizeof(sense_weather_ui.bounds));
 memcpy(sense_weather_ui.visible,sense_weather_ui.next_visible,sizeof(sense_weather_ui.visible));
 for(unsigned i=0;i<sense_weather_ui.timeline.count;i++)sense_weather_ui.cached_kind[i]=sense_weather_ui.timeline.tracks[i].kind;
 sense_weather_ui.cached_count=sense_weather_ui.timeline.count;
 sense_weather_ui.active_particles=(uint8_t)(active>255u?255u:active);
 sense_weather_ui.frame=now;++sense_weather_ui.frame_id;
}
static void sense_weather_set_end(void){
 sense_weather_ui.end=0;
 for(unsigned i=0;i<sense_weather_ui.timeline.count;i++){
  const sense_track *p=&sense_weather_ui.timeline.tracks[i];
  uint32_t end=p->begin+p->duration*p->repeats;
  if(p->kind==SENSE_LIGHTNING)end+=17000;
  if(end>sense_weather_ui.end)sense_weather_ui.end=end;
 }
}
static void sense_weather_draw(lv_event_t *e) {
  uint32_t draw_start=screen_ui_now_us();
  lv_draw_ctx_t *ctx=lv_event_get_draw_ctx(e);
  lv_area_t a;lv_obj_get_coords(lv_event_get_target(e),&a);
  int w=lv_area_get_width(&a),h=lv_area_get_height(&a);
  sense_assets_frame(sense_weather_ui.timeline.count);
  if(sense_weather_ui.last_draw_frame_id!=sense_weather_ui.frame_id){sense_weather_ui.last_draw_frame_id=sense_weather_ui.frame_id;sense_weather_perf_frame(lv_tick_get(),sense_weather_ui.active_particles);}
  /* All weather is in front of the widgets. Preserve internal depth order:
   * clouds and frost, then precipitation, glass, lightning and wiper. */
  static const uint8_t order[]={SENSE_CLOUD,SENSE_RAIN_CLOUD,SENSE_FROST,SENSE_ICICLE,
     SENSE_SUN_GLOW,SENSE_STAR,SENSE_MIST,SENSE_WIND,
     SENSE_RAIN,SENSE_SNOW,SENSE_GLASS,SENSE_LIGHTNING,SENSE_WIPER};
  for(unsigned k=0;k<sizeof(order);k++)for(unsigned i=0;i<sense_weather_ui.timeline.count;i++){
    if(sense_weather_ui.timeline.tracks[i].kind!=order[k])continue;
    if(!sense_weather_ui.visible[i])continue;
    sense_pose p=sense_weather_ui.poses[i];
    int x=a.x1+p.x*w/500,y=a.y1+p.y*h/280;
    if(!sense_area_intersects(&sense_weather_ui.bounds[i],ctx->clip_area))continue;
    unsigned alpha=p.opacity;
    unsigned asset=0,zoom=256;
    switch(order[k]){
    case SENSE_CLOUD:case SENSE_RAIN_CLOUD:asset=SENSE_ASSET_CLOUD_1+p.sprite-1;break;
    case SENSE_RAIN:asset=SENSE_ASSET_RAIN;break;
    case SENSE_GLASS:asset=SENSE_ASSET_GLASS_1+p.sprite-1;break;
    case SENSE_LIGHTNING:asset=SENSE_ASSET_LIGHTNING_1+p.sprite-1;break;
    case SENSE_SNOW:asset=SENSE_ASSET_SNOW_1+p.sprite-1;zoom=p.scale;break;
    case SENSE_ICICLE:asset=SENSE_ASSET_ICICLE_1+p.sprite-1;zoom=p.scale;break;
    default:break;
    }
    if(order[k]==SENSE_CLOUD||order[k]==SENSE_RAIN_CLOUD){
      sense_sprite cloud;
      asset=sense_cloud_asset(asset,&cloud);
      if(asset)zoom=sense_cloud_zoom(cloud.width,cloud.height,w,order[k]==SENSE_RAIN_CLOUD);
    }else if(asset&&zoom){
      sense_sprite sprite;
      if(sense_assets_get(asset,&sprite))zoom=sense_particle_zoom(order[k],&sprite,zoom);
    }
    /* Lightning flash is a translucent full-screen foreground even when a
     * licensed bolt sprite is available. */
    if(order[k]==SENSE_LIGHTNING)sense_rect(ctx,a.x1,a.y1,w,h,0xe6f1ff,alpha/8,0);
    if(asset&&zoom&&sense_sprite_draw(ctx,asset,x,y,alpha,zoom,0))continue;
    switch(order[k]){
    case SENSE_CLOUD:case SENSE_RAIN_CLOUD:
      sense_cloud_draw(ctx,x,y,alpha,order[k]==SENSE_RAIN_CLOUD);break;
    case SENSE_RAIN:
      sense_line(ctx,x,y,x-5,y+20,0xa8d5ed,alpha,2);break;
    case SENSE_GLASS:
      sense_rect(ctx,x-4,y,9,17,0x89bcd8,alpha*2/3,5);
      sense_line(ctx,x-2,y+2,x-2,y+9,0xffffff,alpha*3/4,2);
      sense_line(ctx,x+1,y-12,x+1,y,0xc8e8ff,alpha/3,1);break;
    case SENSE_WIPER:{
      sense_streaks(ctx,&a,sense_weather_ui.frame-sense_weather_ui.timeline.start);
      int pivot_x=a.x1+w/2,pivot_y=a.y1-h*20/280;
      int length=h*270/280;
      if(sense_wiper_sprite(ctx,pivot_x,pivot_y,length,p.angle))break;
      int dx=-lv_trigo_sin(p.angle)*length/32767;
      int dy=lv_trigo_sin(p.angle+90)*length/32767;
      sense_line(ctx,pivot_x,pivot_y,pivot_x+dx,pivot_y+dy,0x10161e,255,8);
      sense_line(ctx,pivot_x+dx/3,pivot_y+dy/3,pivot_x+dx,pivot_y+dy,0x627281,220,3);
      break;}
    case SENSE_LIGHTNING:
      sense_line(ctx,x,y,x-13,y+31,0xeaf4ff,alpha,3);
      sense_line(ctx,x-13,y+31,x+8,y+25,0xeaf4ff,alpha,3);
      sense_line(ctx,x+8,y+25,x-5,y+59,0xeaf4ff,alpha,3);break;
    case SENSE_SNOW:{
      int r=2+p.scale/96;
      sense_line(ctx,x-r,y,x+r,y,0xe8f5ff,alpha,1);
      sense_line(ctx,x,y-r,x,y+r,0xe8f5ff,alpha,1);
      sense_line(ctx,x-r,y-r,x+r,y+r,0xe8f5ff,alpha,1);
      sense_line(ctx,x+r,y-r,x-r,y+r,0xe8f5ff,alpha,1);break;}
    case SENSE_ICICLE:
      sense_line(ctx,x,y,x-3,y+38*p.scale/256,0xb9e4ff,alpha,4);break;
    case SENSE_SUN_GLOW:{
      int cx=a.x1+w/2,cy=sense_sun_y(&a);
      sense_soft_draw(ctx,cx-SENSE_HALO_SIZE/2,cy-SENSE_HALO_SIZE/2,
                      true,SENSE_HALO_SIZE,0xffd575,alpha);
      break;}
    case SENSE_STAR:
      sense_line(ctx,x-3,y,x+3,y,0xffedb3,alpha,2);
      sense_line(ctx,x,y-3,x,y+3,0xffedb3,alpha,2);break;
    case SENSE_MIST:
      sense_soft_draw(ctx,x,y,false,SENSE_MIST_W,
                      0xc8d7dd,alpha);break;
    case SENSE_WIND:
      sense_line(ctx,x,y,x+w/5,y-3,0xc9d8e4,alpha,2);break;
    case SENSE_FROST:
      sense_rect(ctx,a.x1,a.y1,w,h,0xd9f3ff,alpha,0);break;
    }
  }
  uint32_t pixels=(uint32_t)lv_area_get_width(ctx->clip_area)*(uint32_t)lv_area_get_height(ctx->clip_area);
  sense_weather_perf_record(screen_ui_now_us()-draw_start,pixels);
}
#include "weather_cycle.h"
static weather_cycle home_cycle;
static bool sense_weather_stop(void) {
  bool changed=sense_weather_ui.layer!=NULL;
  if(sense_weather_ui.timer)lv_timer_del(sense_weather_ui.timer);
  if(sense_weather_ui.layer)lv_obj_del(sense_weather_ui.layer);
  sense_assets_tracks(0);sense_weather_perf_reset();
  memset(&sense_weather_ui,0,sizeof(sense_weather_ui));return changed;
}
/* Warm the active scene progressively, including delayed lightning/wiper
 * tracks. Reads remain in the foreground bank poll, never in this timer. */
static void sense_weather_prefetch(void){
  unsigned kinds=0;
  for(unsigned i=0;i<sense_weather_ui.timeline.count;i++){
    unsigned kind=sense_weather_ui.timeline.tracks[i].kind;
    if(kind<32)kinds|=1u<<kind;
  }
  if((kinds&((1u<<SENSE_CLOUD)|(1u<<SENSE_RAIN_CLOUD)))&&
      sense_assets_prefetch(SENSE_ASSET_CLOUD_1,SENSE_ASSET_CLOUD_9))return;
  if((kinds&(1u<<SENSE_RAIN))&&sense_assets_prefetch(SENSE_ASSET_RAIN,SENSE_ASSET_RAIN))return;
  if((kinds&(1u<<SENSE_SNOW))&&sense_assets_prefetch(SENSE_ASSET_SNOW_1,SENSE_ASSET_SNOW_5))return;
  if((kinds&(1u<<SENSE_GLASS))&&sense_assets_prefetch(SENSE_ASSET_GLASS_1,SENSE_ASSET_GLASS_7))return;
  if((kinds&(1u<<SENSE_LIGHTNING))&&sense_assets_prefetch(SENSE_ASSET_LIGHTNING_1,SENSE_ASSET_LIGHTNING_3))return;
  if((kinds&(1u<<SENSE_WIPER))&&sense_assets_prefetch(SENSE_ASSET_WIPER,SENSE_ASSET_WIPER))return;
  if((kinds&(1u<<SENSE_WIPER))&&sense_assets_prefetch(SENSE_ASSET_STREAKS,SENSE_ASSET_STREAKS))return;
  if(kinds&(1u<<SENSE_ICICLE))(void)sense_assets_prefetch(SENSE_ASSET_ICICLE_1,SENSE_ASSET_ICICLE_3);
}
static void sense_weather_tick(lv_timer_t *timer){
 uint32_t now=lv_tick_get();
 if(sense_weather_ui.mode==SCREEN_WEATHER_PERFORMANCE_AUTO&&!lv_obj_has_flag(sense_weather_ui.layer,LV_OBJ_FLAG_HIDDEN)){
  sense_weather_perf_stats stats;sense_weather_perf_get(&stats);
  uint32_t draw_us=stats.draw_total_us-sense_weather_ui.last_draw_total_us,pixels=stats.draw_pixels-sense_weather_ui.last_draw_pixels;
  sense_weather_ui.last_draw_total_us=stats.draw_total_us;sense_weather_ui.last_draw_pixels=stats.draw_pixels;
  uint16_t next=sense_weather_auto_interval(sense_weather_ui.interval_ms,draw_us,pixels,&sense_weather_ui.auto_stable,&sense_weather_ui.auto_overload);
  if(next!=sense_weather_ui.interval_ms){sense_weather_ui.interval_ms=next;lv_timer_set_period(timer,next);sense_weather_perf_effective(next,sense_weather_ui.complexity);}
 }
 uint32_t elapsed=now-sense_weather_ui.timeline.start;
 if(elapsed>=sense_weather_ui.end){
  sense_start_quality(&sense_weather_ui.timeline,(uint8_t)(sense_weather_ui.key&255u),(sense_weather_ui.key&256u)!=0,now,(uint16_t)now,true,sense_weather_ui.complexity);
  sense_weather_set_end();
  sense_assets_tracks(sense_weather_ui.timeline.count);
  lv_obj_clear_flag(sense_weather_ui.layer,LV_OBJ_FLAG_HIDDEN);
 }
 (void)timer;sense_weather_prefetch();sense_weather_prepare_frame(now);
}
static bool sense_weather_update(lv_obj_t *root,const screen_model *m) {
  if(m->page!=0||m->ota||media.album.active||media_current(&media)||
      !m->weather.valid||m->weather.expired){home_cycle.play=0;return sense_weather_stop();}
  /* Full-screen foreground is exclusive to the default Sense home.
   * Custom layouts, notifications, album and OTA keep their own surface. */
  bool clock=false,weather=false;
  for(unsigned i=0;i<m->scene.count;i++){
    const scene_item *it=&m->scene.item[i];
    if(it->page!=0)continue;
    if(it->type==SC_CLOCK&&it->x==0&&it->y==0&&it->w==4&&it->h==2)clock=true;
    if(it->type==SC_WEATHER&&it->x==0&&it->y==2&&it->w==4&&it->h==1)weather=true;
  }
  if(!clock||!weather||!sense_default_home(m)){home_cycle.play=0;return sense_weather_stop();}
  unsigned kind=m->weather.icon;
  if(kind<1||kind>8)kind=weather_kind(m->weather.text);
  static const uint8_t codes[]={0,1,2,7,12,22,11,5,32};
  unsigned code=kind<=8?codes[kind]:0;
  if(sense_night(m)){if(code==1)code=33;else if(code==2)code=35;}
  char lower[49];unsigned n=0;
  for(;n+1<sizeof(lower)&&m->weather.text[n];n++){
    char c=m->weather.text[n];lower[n]=c>='A'&&c<='Z'?c+'a'-'A':c;
  }
  lower[n]=0;
  if(strstr(lower,"thunder")||strstr(lower,"雷"))code=15;
  bool frost=(m->weather.fields&1)&&m->weather.temperature<=-2;
  if(m->weather_preview)home_cycle.play=0;
  else if(!weather_running(&home_cycle,lv_tick_get(),m->play_seconds,m->quiet_minutes))
    return sense_weather_ui.played?sense_weather_stop():false;
  unsigned key=code|(frost?256u:0);
  if(sense_weather_ui.played&&sense_weather_ui.key==key){
    bool changed=false;
    if(sense_weather_ui.layer&&(sense_weather_ui.mode!=m->weather_performance.mode||
       sense_weather_ui.complexity!=m->weather_performance.complexity||
       (m->weather_performance.mode==SCREEN_WEATHER_PERFORMANCE_MANUAL&&sense_weather_ui.interval_ms!=m->weather_performance.interval_ms))){
      bool density_changed=sense_weather_ui.complexity!=m->weather_performance.complexity;
      sense_weather_ui.mode=m->weather_performance.mode;sense_weather_ui.complexity=m->weather_performance.complexity;
      sense_weather_ui.interval_ms=sense_weather_ui.mode==SCREEN_WEATHER_PERFORMANCE_MANUAL?m->weather_performance.interval_ms:50;
      sense_weather_ui.auto_stable=sense_weather_ui.auto_overload=0;
      sense_weather_perf_reset();sense_weather_ui.last_draw_total_us=0;sense_weather_ui.last_draw_pixels=0;
      if(density_changed){
        uint32_t start=sense_weather_ui.timeline.start;
        sense_start_quality(&sense_weather_ui.timeline,(uint8_t)(sense_weather_ui.key&255u),(sense_weather_ui.key&256u)!=0,start,(uint16_t)start,true,sense_weather_ui.complexity);
        sense_weather_set_end();
        sense_assets_tracks(sense_weather_ui.timeline.count);
      }
      lv_timer_set_period(sense_weather_ui.timer,sense_weather_ui.interval_ms);
      sense_weather_perf_effective(sense_weather_ui.interval_ms,sense_weather_ui.complexity);
      if(density_changed)sense_weather_prepare_frame(lv_tick_get());else lv_obj_invalidate(sense_weather_ui.layer);
      changed=true;
    }
    if(sense_weather_ui.layer&&lv_obj_get_child(root,-1)!=sense_weather_ui.layer){lv_obj_move_foreground(sense_weather_ui.layer);return true;}
    return changed;
  }
  bool changed=sense_weather_stop();
  sense_weather_ui.key=key;sense_weather_ui.played=true;
  uint32_t start=lv_tick_get();
  sense_start_quality(&sense_weather_ui.timeline,(uint8_t)code,frost,start,(uint16_t)start,true,m->weather_performance.complexity);
  if(!sense_weather_ui.timeline.count)return changed;
  sense_weather_set_end();
  sense_assets_tracks(sense_weather_ui.timeline.count);
  sense_weather_perf_reset();sense_weather_ui.mode=m->weather_performance.mode;
  sense_weather_ui.complexity=m->weather_performance.complexity;
  sense_weather_ui.interval_ms=sense_weather_ui.mode==SCREEN_WEATHER_PERFORMANCE_MANUAL?m->weather_performance.interval_ms:50;
  sense_weather_perf_effective(sense_weather_ui.interval_ms,sense_weather_ui.complexity);
  sense_weather_ui.frame=start;
  sense_weather_ui.layer=box(root,0,0,SCREEN_WIDTH,SCREEN_HEIGHT,0,0);
  lv_obj_set_style_bg_opa(sense_weather_ui.layer,LV_OPA_TRANSP,0);
  lv_obj_clear_flag(sense_weather_ui.layer,LV_OBJ_FLAG_CLICKABLE);
  lv_obj_clear_flag(sense_weather_ui.layer,LV_OBJ_FLAG_CLICK_FOCUSABLE);
  lv_obj_move_foreground(sense_weather_ui.layer);
  lv_obj_add_event_cb(sense_weather_ui.layer,sense_weather_draw,LV_EVENT_DRAW_MAIN,NULL);
  sense_weather_ui.timer=lv_timer_create(sense_weather_tick,sense_weather_ui.interval_ms,NULL);
  if(!sense_weather_ui.timer){sense_weather_stop();return changed;}
  sense_weather_prepare_frame(start);
  return true;
}
static bool native_album_visible(const screen_model *m) {
  return (media.album.active || m->page==5) && media.album_id && media.decoded_id==media.album_id &&
         !media_current(&media) && !media.suspended && !m->ota;
}
static lv_obj_t *album_image_clip(lv_obj_t *parent,const lv_img_dsc_t *descriptor,
                                  int x,int y,int w,int h,int image_x,int image_y) {
  lv_obj_t *clip=box(parent,x,y,w,h,0,0);
  lv_obj_set_style_bg_opa(clip,LV_OPA_TRANSP,0);
  lv_obj_clear_flag(clip,LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t *image=lv_img_create(clip);
  lv_img_set_src(image,descriptor);
  lv_img_set_antialias(image,false);
  lv_obj_set_pos(image,image_x,image_y);
  lv_obj_clear_flag(image,LV_OBJ_FLAG_CLICKABLE);
  return clip;
}
static void album_transition_abort(void) {
  if(album_fx.timer){lv_timer_del(album_fx.timer);album_fx.timer=NULL;}
  if(album_layer){lv_obj_del(album_layer);album_layer=NULL;}
  album_image=NULL;
  memset(&album_fx,0,sizeof(album_fx));
}
static void album_transition_finish(void) {
  if(album_fx.timer){lv_timer_del(album_fx.timer);album_fx.timer=NULL;}
  if(album_layer) {
    lv_obj_clean(album_layer);
    album_image=picture(album_layer,&album_image_descriptor,media.pixels,480,854,0,0,480,854,false);
  }
  album_crc=media.pixel_crc;
  media.transition_pending=false;
  memset(&album_fx,0,sizeof(album_fx));
}
static unsigned album_transition_local(uint32_t elapsed,unsigned delay,unsigned duration) {
  if(elapsed<=delay)return 0;
  unsigned t=elapsed-delay;
  if(t>=duration)return 1000;
  return t*1000u/duration;
}
static void album_transition_tick(lv_timer_t *timer) {
  (void)timer;
  if(!album_layer||!album_fx.duration_ms){album_transition_abort();return;}
  uint32_t elapsed=lv_tick_get()-album_fx.started;
  unsigned p=elapsed>=album_fx.duration_ms?1000u:elapsed*1000u/album_fx.duration_ms;
  switch(album_fx.effect) {
    case ALBUM_TRANSITION_CROSSFADE:
      lv_obj_set_style_opa(album_fx.new_clip,(lv_opa_t)(p*255u/1000u),0);
      break;
    case ALBUM_TRANSITION_SLIDE_LEFT:
      lv_obj_set_pos(album_fx.new_image,(int)(480u*(1000u-p)/1000u),0);
      break;
    case ALBUM_TRANSITION_SLIDE_UP:
      lv_obj_set_pos(album_fx.new_image,0,(int)(854u*(1000u-p)/1000u));
      break;
    case ALBUM_TRANSITION_WIPE_LEFT:
      lv_obj_set_width(album_fx.new_clip,(int)(480u*p/1000u));
      break;
    case ALBUM_TRANSITION_WIPE_DOWN:
      lv_obj_set_height(album_fx.new_clip,(int)(854u*p/1000u));
      break;
    case ALBUM_TRANSITION_BLINDS:
    case ALBUM_TRANSITION_CHECKERBOARD:
      for(unsigned i=0;i<album_fx.part_count;i++) {
        unsigned q=album_transition_local(elapsed,album_fx.part_delay[i],album_fx.duration_ms);
        if(album_fx.effect==ALBUM_TRANSITION_BLINDS)
          lv_obj_set_height(album_fx.parts[i],(int)(album_fx.part_size[i]*q/1000u));
        else
          lv_obj_set_style_opa(album_fx.parts[i],(lv_opa_t)(q*255u/1000u),0);
      }
      break;
    case ALBUM_TRANSITION_CENTER_OUT: {
      int w=(int)(480u*p/1000u),h=(int)(854u*p/1000u);
      int x=(480-w)/2,y=(854-h)/2;
      lv_obj_set_pos(album_fx.new_clip,x,y);lv_obj_set_size(album_fx.new_clip,w,h);
      lv_obj_set_pos(album_fx.new_image,-x,-y);
      break;
    }
    case ALBUM_TRANSITION_EDGE_IN: {
      int w=(int)(480u*(1000u-p)/1000u),h=(int)(854u*(1000u-p)/1000u);
      int x=(480-w)/2,y=(854-h)/2;
      lv_obj_set_pos(album_fx.old_clip,x,y);lv_obj_set_size(album_fx.old_clip,w,h);
      lv_obj_set_pos(album_fx.old_image,-x,-y);
      break;
    }
    case ALBUM_TRANSITION_ZOOM_FADE:
      lv_img_set_zoom(album_fx.new_image,(uint16_t)(230u+26u*p/1000u));
      lv_obj_set_style_opa(album_fx.new_clip,(lv_opa_t)(p*255u/1000u),0);
      break;
    default:
      album_transition_finish();return;
  }
  if(elapsed>=album_fx.duration_ms) {
    unsigned tail=0;
    for(unsigned i=0;i<album_fx.part_count;i++)
      if(album_fx.part_delay[i]>tail)tail=album_fx.part_delay[i];
    if(elapsed>=album_fx.duration_ms+tail)album_transition_finish();
  }
}
static bool album_transition_start(lv_obj_t *root) {
  unsigned effect=media.transition_effect;
  if(effect<ALBUM_TRANSITION_CROSSFADE||effect>ALBUM_TRANSITION_ZOOM_FADE)return false;
  album_transition_abort();
  album_layer=box(root,0,0,480,854,0,0);
  album_old_descriptor=(lv_img_dsc_t){.header={.cf=LV_IMG_CF_TRUE_COLOR,.w=480,.h=854},
      .data_size=480u*854u*2u,.data=(const uint8_t *)stream.pixels};
  album_new_descriptor=(lv_img_dsc_t){.header={.cf=LV_IMG_CF_TRUE_COLOR,.w=480,.h=854},
      .data_size=480u*854u*2u,.data=(const uint8_t *)media.pixels};
  album_fx.effect=(uint8_t)effect;
  album_fx.duration_ms=media.transition_duration_ms?media.transition_duration_ms:300;
  album_fx.started=lv_tick_get();
  if(effect==ALBUM_TRANSITION_EDGE_IN) {
    album_fx.new_clip=album_image_clip(album_layer,&album_new_descriptor,0,0,480,854,0,0);
    album_fx.new_image=lv_obj_get_child(album_fx.new_clip,0);
    album_fx.old_clip=album_image_clip(album_layer,&album_old_descriptor,0,0,480,854,0,0);
    album_fx.old_image=lv_obj_get_child(album_fx.old_clip,0);
  } else {
    album_fx.old_clip=album_image_clip(album_layer,&album_old_descriptor,0,0,480,854,0,0);
    album_fx.old_image=lv_obj_get_child(album_fx.old_clip,0);
    if(effect==ALBUM_TRANSITION_BLINDS) {
      const unsigned strips=8;
      for(unsigned i=0;i<strips;i++) {
        int y=(int)(854u*i/strips),h=(int)(854u*(i+1)/strips)-y;
        lv_obj_t *clip=album_image_clip(album_layer,&album_new_descriptor,0,y,480,0,0,-y);
        album_fx.parts[i]=clip;album_fx.part_size[i]=(int16_t)h;
        album_fx.part_delay[i]=(uint16_t)(i*24u);
      }
      album_fx.part_count=strips;
      album_fx.new_image=lv_obj_get_child(album_fx.parts[0],0);
      album_fx.new_clip=album_fx.parts[0];
    } else if(effect==ALBUM_TRANSITION_CHECKERBOARD) {
      const unsigned cols=4,rows=6,total=cols*rows;
      for(unsigned i=0;i<total;i++) {
        unsigned col=i%cols,row=i/cols;
        int x=(int)(480u*col/cols),y=(int)(854u*row/rows);
        int w=(int)(480u*(col+1)/cols)-x,h=(int)(854u*(row+1)/rows)-y;
        lv_obj_t *clip=album_image_clip(album_layer,&album_new_descriptor,x,y,w,h,-x,-y);
        lv_obj_set_style_opa(clip,LV_OPA_TRANSP,0);
        album_fx.parts[i]=clip;album_fx.part_delay[i]=(uint16_t)(((i*7u)%total)*12u);
      }
      album_fx.part_count=total;
      album_fx.new_clip=album_fx.parts[0];album_fx.new_image=lv_obj_get_child(album_fx.new_clip,0);
    } else {
      int w=480,h=854,x=0,y=0,ix=0,iy=0;
      if(effect==ALBUM_TRANSITION_CENTER_OUT){w=0;h=0;x=240;y=427;ix=-240;iy=-427;}
      if(effect==ALBUM_TRANSITION_WIPE_LEFT)w=0;
      if(effect==ALBUM_TRANSITION_WIPE_DOWN)h=0;
      if(effect==ALBUM_TRANSITION_SLIDE_LEFT)ix=480;
      if(effect==ALBUM_TRANSITION_SLIDE_UP)iy=854;
      album_fx.new_clip=album_image_clip(album_layer,&album_new_descriptor,x,y,w,h,ix,iy);
      album_fx.new_image=lv_obj_get_child(album_fx.new_clip,0);
      if(effect==ALBUM_TRANSITION_CROSSFADE||effect==ALBUM_TRANSITION_ZOOM_FADE)
        lv_obj_set_style_opa(album_fx.new_clip,LV_OPA_TRANSP,0);
      if(effect==ALBUM_TRANSITION_ZOOM_FADE)lv_img_set_zoom(album_fx.new_image,230);
    }
  }
  album_image=album_fx.new_image;
  album_crc=media.pixel_crc;
  media.transition_pending=false;
  album_fx.timer=lv_timer_create(album_transition_tick,20,NULL);
  if(!album_fx.timer){album_transition_finish();return false;}
  album_transition_tick(album_fx.timer);
  return true;
}

bool screen_ui_lit(const screen_model *m,uint32_t now,bool demo,bool backlight_lit) {
  /* Sleep is a policy/input state, not a rendering state. Only the actual
   * backlight going dark may suspend the visible UI; OTA remains independent. */
  if(!backlight_lit&&!m->ota){home_cycle.play=0;clock_home_finish();sense_weather_stop();return false;}
  english=m->appearance.language==1;
  unsigned sprite_scene=m->weather.icon?m->weather.icon:weather_kind(m->weather.text);
  sense_assets_select(sprite_scene|(m->page<<8)|(sense_night(m)?65536u:0));
  (void)demo;static uint64_t previous;static bool have;
  static struct {lv_obj_t *card;uint64_t content;} visible[8];
  static lv_obj_t *network,*battery_fill,*charging,*header_date;
  static bool network_on,battery_valid,battery_charging;
  static unsigned battery_percent;
  lv_obj_t *root=lv_scr_act();
  if(m->ota||media.album.active||m->page!=0){home_cycle.play=0;clock_home_finish();sense_weather_stop();}
  uint64_t hash=structure_hash(m);
  bool rebuild=!have||hash!=previous||!lv_obj_get_child_cnt(root),changed=rebuild;
  if(rebuild){previous=hash;have=true;clock_home_reset();sense_weather_stop();album_transition_abort();lv_obj_clean(root);memset(visible,0,sizeof(visible));album_layer=album_image=NULL;}
  appearance=&m->appearance;custom=NULL;
  BG=appearance_color(appearance,AP_CANVAS);CARD=appearance_color(appearance,AP_BACKGROUND);
  INK=appearance_color(appearance,AP_VALUE);MUTED=appearance_color(appearance,AP_UNIT);GRID=appearance_color(appearance,AP_LINE);
  for(unsigned k=0;k<3;k++)colors[k]=appearance_color(appearance,AP_CHART_A+k);
  have_wallpaper=appearance->wallpaper&&wallpaper.ready&&wallpaper.kind==appearance->wallpaper&&
                 (wallpaper.kind!=4||wallpaper.crc==appearance->custom_crc);
  if(rebuild) {
  static lv_img_dsc_t image={.header={.cf=LV_IMG_CF_TRUE_COLOR,.w=480,.h=854},.data_size=480*854*2};
  image.data=(const uint8_t*)wallpaper.pixels;
  lv_obj_set_style_bg_img_src(root,have_wallpaper?&image:NULL,0);
  if(have_wallpaper&&appearance->dim) {lv_obj_t *dim=box(root,0,0,480,854,0,0);lv_obj_set_style_bg_opa(dim,appearance->dim*255/100,0);}
  lv_obj_set_style_bg_color(root,lv_color_hex(BG),0);lv_obj_set_style_bg_opa(root,LV_OPA_COVER,0);
  lv_obj_clear_flag(root,LV_OBJ_FLAG_SCROLLABLE);
  unsigned page=m->page<m->scene.pages?m->page:0;
  bool has_clock=false;
  for(unsigned i=0;i<m->scene.count;i++)if(m->scene.item[i].page==page&&m->scene.item[i].type==SC_CLOCK&&m->scene.item[i].y==0)has_clock=true;
  int title_y=appearance_rail_height(appearance)+2;
  if(title_y<UI_MARGIN)title_y=UI_MARGIN;
  header_date=NULL;
  if(sense_default_home(m))header_date=label(root,UI_MARGIN,UI_MARGIN+2,300,40,"",&zh32,MUTED);
  else if(!has_clock)label(root,UI_MARGIN,title_y,314,UI_HEADER_HEIGHT,m->scene.page[page].title,&zh32,MUTED);
  network=box(root,SCREEN_WIDTH-UI_MARGIN-128,UI_MARGIN+2,32,32,BG,0);
  lv_obj_set_style_bg_opa(network,LV_OPA_TRANSP,0);
  lv_obj_add_event_cb(network,draw_network,LV_EVENT_DRAW_MAIN,&network_on);
  lv_obj_t *battery=box(root,SCREEN_WIDTH-UI_MARGIN-78,UI_MARGIN+6,72,27,GRID,5);
  battery_fill=box(battery,3,3,1,21,colors[0],2);
  charging=box(battery,27,3,18,21,GRID,2);
  lv_obj_set_style_bg_opa(charging,LV_OPA_TRANSP,0);
  lv_obj_add_event_cb(charging,draw_charging,LV_EVENT_DRAW_MAIN,NULL);
  box(root,SCREEN_WIDTH-UI_MARGIN-5,UI_MARGIN+13,5,13,GRID,1);
  }
  const media_notice *notice=media_current(&media);
  bool covered=(notice||media.album.active)&&!media.suspended&&!m->ota;
  /* The opaque notification owns the visible surface. Keep business objects
   * intact and catch their data up once when the overlay is removed. */
  if(!covered||rebuild) {
  if(header_date){
    char date[64];clock_date_text(m,date,sizeof(date));
    const char *s=screen_translate(english,date);
    if(strcmp(lv_label_get_text(header_date),s)){lv_label_set_text(header_date,s);changed=true;}
  }
  if(rebuild||network_on!=m->network) {
    network_on=m->network;lv_obj_invalidate(network);changed=true;
  }
  if(rebuild||battery_charging!=m->charging) {
    battery_charging=m->charging;
    if(battery_charging)lv_obj_clear_flag(charging,LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(charging,LV_OBJ_FLAG_HIDDEN);
    changed=true;
  }
  if(rebuild||battery_valid!=m->battery_valid||battery_percent!=m->battery_percent) {
    battery_valid=m->battery_valid;battery_percent=m->battery_percent;
    unsigned width=(battery_percent>100?100:battery_percent)*66/100;
    lv_obj_set_width(battery_fill,width?width:1);
    lv_obj_set_style_bg_opa(battery_fill,battery_valid&&width?LV_OPA_COVER:LV_OPA_TRANSP,0);changed=true;
  }
  unsigned page=m->page<m->scene.pages?m->page:0,slot=0;
  for(unsigned i=0;i<m->scene.count&&slot<8;i++)if(m->scene.item[i].page==page) {
    const scene_item *it=&m->scene.item[i];uint64_t content=content_hash(m,it,now);
    if(rebuild||visible[slot].content!=content) {
      plot_used=slot; /* Stable plot storage for draw callbacks on other cards. */
      visible[slot].card=component(root,m,it,now,visible[slot].card);
      visible[slot].content=content;changed=true;
    }
    slot++;
  }
  }
  reuse_labels=NULL;
  if(rebuild) {
  unsigned total=0;for(unsigned i=0;i<m->scene.pages;i++)total+=m->scene.page[i].enabled;
  unsigned page=m->page<m->scene.pages?m->page:0;
  bool fullscreen=false;
  for(unsigned i=0;i<m->scene.count;i++)if(m->scene.item[i].page==page&&fullscreen_image(&m->scene.item[i]))fullscreen=true;
  unsigned j=0;for(unsigned i=0;i<m->scene.pages;i++)if(!fullscreen&&m->scene.page[i].enabled) {
    /* Integer boundaries cover every edge pixel, even with seven pages. The
     * rail overlays the top edge and reserves no row beneath the widgets. */
    int left=SCREEN_WIDTH*j/total,right=SCREEN_WIDTH*(j+1)/total;
    bool active=i==page;j++;
    lv_obj_t *segment=box(root,left,0,right-left,appearance_rail_height(appearance),
                         active?appearance_color(appearance,AP_ACCENT):MUTED,0);
    lv_obj_set_style_bg_opa(segment,(active?UI_PAGE_RAIL_ACTIVE_OPACITY:UI_PAGE_RAIL_IDLE_OPACITY)*255/100,0);
  }
  if(m->ota){lv_obj_t *o=box(root,32,300,416,160,CARD,20);label(o,16,24,384,110,"正在更新\n请保持供电",&zh32,colors[0]);}
  }
  bool album_frame=native_album_visible(m);
  bool album_wait=media.album.active && !media.album_id && !notice && !media.suspended && !m->ota;
  if (album_frame || album_wait) {
    if (album_layer && (!!album_image != album_frame)) {
      album_transition_abort();changed=true;
    }
    if(album_frame && media.transition_pending) {
      if(album_transition_start(root))changed=true;
      else {
        album_transition_abort();
        album_layer=box(root,0,0,480,854,0,0);
        album_image=picture(album_layer,&album_image_descriptor,media.pixels,480,854,0,0,480,854,false);
        album_crc=media.pixel_crc;media.transition_pending=false;changed=true;
      }
    } else if (!album_layer) {
      album_layer=box(root,0,0,480,854,0,0);
      if(album_frame)album_image=picture(album_layer,&album_image_descriptor,media.pixels,480,854,0,0,480,854,false);
      else label(album_layer,20,384,440,80,english?"Photo album":"电子相册",&zh32,0xffffff);
      album_crc=media.pixel_crc;changed=true;
    } else if (album_image && album_crc!=media.pixel_crc) {
      album_crc=media.pixel_crc;lv_img_cache_invalidate_src(&album_image_descriptor);
      lv_obj_invalidate(album_image);changed=true;
    }
  } else if (album_layer) {
    album_transition_abort();changed=true;
  }
  changed=sense_weather_update(root,m)||changed;
  changed=notification_ui(root,m,rebuild)||changed;
  return changed;
}

bool screen_ui(const screen_model *m,uint32_t now,bool demo) {
  return screen_ui_lit(m,now,demo,!m->asleep||m->ota);
}
