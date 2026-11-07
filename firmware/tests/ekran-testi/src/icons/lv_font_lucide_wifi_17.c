/*******************************************************************************
 * Size: 17 px
 * Bpp: 4
 * Opts: --bpp 4 --size 17 --no-compress --format lvgl --lv-font-name lv_font_lucide_wifi_17 --font C:\Users\MehmetAkif\claude\personel-takip-sistemi\firmware\tests\ekran-testi\assets\node_modules\lucide-static\font\lucide.ttf -r 0xe1ae -o C:\Users\MehmetAkif\claude\personel-takip-sistemi\firmware\tests\ekran-testi\src\icons\lv_font_lucide_wifi_17.c
 ******************************************************************************/

#ifdef LV_LVGL_H_INCLUDE_SIMPLE
#include "lvgl.h"
#else
#include "lvgl/lvgl.h"
#endif

#ifndef LV_FONT_LUCIDE_WIFI_17
#define LV_FONT_LUCIDE_WIFI_17 1
#endif

#if LV_FONT_LUCIDE_WIFI_17

/*-----------------
 *    BITMAPS
 *----------------*/

/*Store the image of the glyphs*/
static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {
    /* U+E1AE "" */
    0x0, 0x0, 0x0, 0x24, 0x54, 0x20, 0x0, 0x0,
    0x0, 0x0, 0x29, 0xef, 0xff, 0xff, 0xe9, 0x20,
    0x0, 0x0, 0x9f, 0xe8, 0x42, 0x11, 0x48, 0xef,
    0xa0, 0x1, 0xdf, 0x70, 0x0, 0x0, 0x0, 0x0,
    0x6f, 0xd1, 0x1a, 0x20, 0x2, 0x8b, 0xcb, 0x83,
    0x0, 0x2a, 0x20, 0x0, 0x1a, 0xfe, 0xb9, 0xbe,
    0xfb, 0x10, 0x0, 0x0, 0xd, 0xf6, 0x0, 0x0,
    0x5, 0xee, 0x10, 0x0, 0x0, 0x82, 0x0, 0x13,
    0x10, 0x1, 0x80, 0x0, 0x0, 0x0, 0x2, 0xbf,
    0xff, 0xb2, 0x0, 0x0, 0x0, 0x0, 0x0, 0x9e,
    0x52, 0x5e, 0x90, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x1a, 0x10, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x90, 0x0, 0x0, 0x0, 0x0
};


/*---------------------
 *  GLYPH DESCRIPTION
 *--------------------*/

static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {
    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0} /* id = 0 reserved */,
    {.bitmap_index = 0, .adv_w = 272, .box_w = 17, .box_h = 13, .ofs_x = 0, .ofs_y = 2}
};

/*---------------------
 *  CHARACTER MAPPING
 *--------------------*/



/*Collect the unicode lists and glyph_id offsets*/
static const lv_font_fmt_txt_cmap_t cmaps[] =
{
    {
        .range_start = 57774, .range_length = 1, .glyph_id_start = 1,
        .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY
    }
};



/*--------------------
 *  ALL CUSTOM DATA
 *--------------------*/

#if LVGL_VERSION_MAJOR == 8
/*Store all the custom data of the font*/
static  lv_font_fmt_txt_glyph_cache_t cache;
#endif

#if LVGL_VERSION_MAJOR >= 8
static const lv_font_fmt_txt_dsc_t font_dsc = {
#else
static lv_font_fmt_txt_dsc_t font_dsc = {
#endif
    .glyph_bitmap = glyph_bitmap,
    .glyph_dsc = glyph_dsc,
    .cmaps = cmaps,
    .kern_dsc = NULL,
    .kern_scale = 0,
    .cmap_num = 1,
    .bpp = 4,
    .kern_classes = 0,
    .bitmap_format = 0,
#if LVGL_VERSION_MAJOR == 8
    .cache = &cache
#endif
};



/*-----------------
 *  PUBLIC FONT
 *----------------*/

/*Initialize a public general font descriptor*/
#if LVGL_VERSION_MAJOR >= 8
const lv_font_t lv_font_lucide_wifi_17 = {
#else
lv_font_t lv_font_lucide_wifi_17 = {
#endif
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,    /*Function pointer to get glyph's data*/
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,    /*Function pointer to get glyph's bitmap*/
    .line_height = 13,          /*The maximum line height required by the font*/
    .base_line = -2,             /*Baseline measured from the bottom of the line*/
#if !(LVGL_VERSION_MAJOR == 6 && LVGL_VERSION_MINOR == 0)
    .subpx = LV_FONT_SUBPX_NONE,
#endif
#if LV_VERSION_CHECK(7, 4, 0) || LVGL_VERSION_MAJOR >= 8
    .underline_position = 0,
    .underline_thickness = 0,
#endif
    .dsc = &font_dsc,          /*The custom font data. Will be accessed by `get_glyph_bitmap/dsc` */
#if LV_VERSION_CHECK(8, 2, 0) || LVGL_VERSION_MAJOR >= 9
    .fallback = NULL,
#endif
    .user_data = NULL,
};



#endif /*#if LV_FONT_LUCIDE_WIFI_17*/

