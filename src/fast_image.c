/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fast_image.h"
#include "src/core/lv_refr.h"
#include <string.h>

/* RGB565+A8 sprites are the native LVGL 16-bit TRUE_COLOR_ALPHA layout.
 * Blend them directly into the active strip: avoid LVGL's temporary color
 * and opacity conversion rows for every weather particle. */
static bool image_alpha(lv_draw_ctx_t *ctx,const lv_draw_img_dsc_t *dsc,
                        const lv_area_t *coords,const uint8_t *bytes,lv_img_cf_t cf) {
  if(cf!=LV_IMG_CF_TRUE_COLOR_ALPHA||dsc->zoom!=LV_IMG_ZOOM_NONE||dsc->angle||
     dsc->antialias||dsc->recolor_opa!=LV_OPA_TRANSP||
     dsc->blend_mode!=LV_BLEND_MODE_NORMAL||dsc->opa<=LV_OPA_MIN||
     lv_draw_mask_is_any(ctx->clip_area))return false;
  lv_area_t area=*ctx->clip_area;
  if(area.x1<coords->x1)area.x1=coords->x1;
  if(area.y1<coords->y1)area.y1=coords->y1;
  if(area.x2>coords->x2)area.x2=coords->x2;
  if(area.y2>coords->y2)area.y2=coords->y2;
  if(area.x1<ctx->buf_area->x1)area.x1=ctx->buf_area->x1;
  if(area.y1<ctx->buf_area->y1)area.y1=ctx->buf_area->y1;
  if(area.x2>ctx->buf_area->x2)area.x2=ctx->buf_area->x2;
  if(area.y2>ctx->buf_area->y2)area.y2=ctx->buf_area->y2;
  if(area.x1>area.x2||area.y1>area.y2||lv_area_get_width(&area)>480)return true;
  unsigned width=lv_area_get_width(coords),stride=lv_area_get_width(ctx->buf_area);
  lv_color_t *dst=(lv_color_t *)ctx->buf+
      (area.y1-ctx->buf_area->y1)*stride+area.x1-ctx->buf_area->x1;
  const uint8_t *src=bytes+
      ((area.y1-coords->y1)*width+area.x1-coords->x1)*3u;
  int rows=lv_area_get_height(&area),columns=lv_area_get_width(&area);
  for(int y=0;y<rows;y++,dst+=stride) {
    const uint8_t *pixel=src+(size_t)y*width*3u;
    for(int x=0;x<columns;x++,pixel+=3) {
      lv_opa_t alpha=pixel[2];
      if(!alpha)continue;
      lv_color_t foreground;
      foreground.full=(uint16_t)(pixel[0]|((uint16_t)pixel[1]<<8));
      /* LVGL treats object opacity > LV_OPA_MAX as a full-cover blend:
       * the per-pixel alpha is then used directly, without a second scale. */
      lv_opa_t opa=dsc->opa>LV_OPA_MAX?alpha:
          alpha>=LV_OPA_MAX?dsc->opa:
          (lv_opa_t)(((uint32_t)dsc->opa*alpha)>>8);
      if(opa>=LV_OPA_COVER)dst[x]=foreground;
      else if(opa)dst[x]=lv_color_mix(foreground,dst[x],opa);
    }
  }
  return true;
}

static void image(lv_draw_ctx_t *ctx,const lv_draw_img_dsc_t *dsc,
                  const lv_area_t *coords,const uint8_t *bytes,lv_img_cf_t cf) {
  if(image_alpha(ctx,dsc,coords,bytes,cf))return;
  lv_area_t area=*ctx->clip_area;
  if(cf!=LV_IMG_CF_TRUE_COLOR||dsc->angle||!dsc->zoom||
     dsc->antialias||dsc->opa!=LV_OPA_COVER||
     dsc->recolor_opa!=LV_OPA_TRANSP||
     dsc->blend_mode!=LV_BLEND_MODE_NORMAL||
     lv_draw_mask_is_any(&area)||lv_area_get_width(&area)>480) {
    lv_draw_sw_img_decoded(ctx,dsc,coords,bytes,cf);
    return;
  }
  unsigned width=lv_area_get_width(coords),height=lv_area_get_height(coords);
  unsigned count=lv_area_get_width(&area),stride=lv_area_get_width(ctx->buf_area);
  int32_t inverse=65536/dsc->zoom;
  int16_t source_x[480];
  unsigned begin=count,end=0;
  for(unsigned x=0;x<count;x++) {
    int32_t local=area.x1+(int)x-coords->x1-dsc->pivot.x;
    int32_t sx=(local*inverse+dsc->pivot.x*256+128)>>8;
    source_x[x]=(int16_t)sx;
    if(sx>=0&&(unsigned)sx<width) {
      if(begin==count)begin=x;
      end=x+1;
    }
  }
  if(begin==count)return;
  const lv_color_t *pixels=(const lv_color_t *)bytes;
  lv_color_t *destination=(lv_color_t *)ctx->buf+
      (area.y1-ctx->buf_area->y1)*stride+area.x1-ctx->buf_area->x1;
  int32_t previous=-1;
  for(int y=area.y1;y<=area.y2;y++,destination+=stride) {
    int32_t sy=((y-coords->y1-dsc->pivot.y)*inverse+
                dsc->pivot.y*256+128)>>8;
    if(sy<0||(unsigned)sy>=height)continue;
    if(sy==previous) {
      lv_memcpy(destination+begin,destination-stride+begin,
                (end-begin)*sizeof(*destination));
    } else {
      const lv_color_t *row=pixels+sy*width;
      for(unsigned x=begin;x<end;x++)destination[x]=row[source_x[x]];
    }
    previous=sy;
  }
}

void screen_draw_ctx_init(lv_disp_drv_t *driver,lv_draw_ctx_t *ctx) {
  lv_draw_sw_init_ctx(driver,ctx);
  ctx->draw_img_decoded=image;
}

/* LVGL 8.3 has no public per-area object invalidation API. Keep the internal
 * invalidation call isolated here and pinned to the tested LVGL 8.3 interface. */
void screen_invalidate_area(const lv_area_t *area) {
  if(area)_lv_inv_area(lv_disp_get_default(),area);
}
