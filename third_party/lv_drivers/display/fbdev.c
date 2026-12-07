/**
 * @file fbdev.c
 *
 */

/*********************
 *      INCLUDES
 *********************/
#include "fbdev.h"
#if USE_FBDEV || USE_BSD_FBDEV

#include <stdlib.h>
#include <unistd.h>
#include <stddef.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <errno.h>
#include <time.h>

#if USE_BSD_FBDEV
#include <sys/fcntl.h>
#include <sys/time.h>
#include <sys/consio.h>
#include <sys/fbio.h>
#else  /* USE_BSD_FBDEV */
#include <linux/fb.h>
#endif /* USE_BSD_FBDEV */

/*********************
 *      DEFINES
 *********************/
#ifndef FBDEV_PATH
#define FBDEV_PATH  "/dev/fb0"
#endif

/**********************
 *      TYPEDEFS
 **********************/

/**********************
 *      STRUCTURES
 **********************/

struct bsd_fb_var_info{
    uint32_t xoffset;
    uint32_t yoffset;
    uint32_t xres;
    uint32_t yres;
    int bits_per_pixel;
 };

struct bsd_fb_fix_info{
    long int line_length;
    long int smem_len;
};

/**********************
 *  STATIC PROTOTYPES
 **********************/
#ifdef MAKE_FBIO_WAITFORVSYNC
static int fbdev_wait_vsync(void);
#endif

/**********************
 *  STATIC VARIABLES
 **********************/
#if USE_BSD_FBDEV
static struct bsd_fb_var_info vinfo;
static struct bsd_fb_fix_info finfo;
#else
static struct fb_var_screeninfo vinfo;
static struct fb_fix_screeninfo finfo;
#endif /* USE_BSD_FBDEV */
static char *fbp = 0;
static long int screensize = 0;
static int fbfd = -1;

#ifdef MAKE_FBIO_WAITFORVSYNC
/* Double buffering: submit with FBIOPAN_DISPLAY, then wait before reuse. */
static int double_buf_enabled = 0;
static int db_render_idx = 1;
static int db_disp_idx = 0;
static long db_visible_size = 0;
static int db_copy_pending = 1;
static int db_sync_failed = 0; /* Do not reuse a page after an unconfirmed flip. */
#endif

/**********************
 *      MACROS
 **********************/

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void fbdev_init(void)
{
    // Open the file for reading and writing
    fbfd = open(FBDEV_PATH, O_RDWR);
    if(fbfd == -1) {
        perror("Error: cannot open framebuffer device");
        return;
    }
    printf("The framebuffer device was opened successfully.\n");

#if USE_BSD_FBDEV
    struct fbtype fb;
    unsigned line_length;

    //Get fb type
    if (ioctl(fbfd, FBIOGTYPE, &fb) != 0) {
        perror("ioctl(FBIOGTYPE)");
        return;
    }

    //Get screen width
    if (ioctl(fbfd, FBIO_GETLINEWIDTH, &line_length) != 0) {
        perror("ioctl(FBIO_GETLINEWIDTH)");
        return;
    }

    vinfo.xres = (unsigned) fb.fb_width;
    vinfo.yres = (unsigned) fb.fb_height;
    vinfo.bits_per_pixel = fb.fb_depth;
    vinfo.xoffset = 0;
    vinfo.yoffset = 0;
    finfo.line_length = line_length;
    finfo.smem_len = finfo.line_length * vinfo.yres;
#else /* USE_BSD_FBDEV */

    // Get fixed screen information
    if(ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo) == -1) {
        perror("Error reading fixed information");
        return;
    }

    // Get variable screen information
    if(ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo) == -1) {
        perror("Error reading variable information");
        return;
    }
#endif /* USE_BSD_FBDEV */

    printf("%dx%d, %dbpp\n", vinfo.xres, vinfo.yres, vinfo.bits_per_pixel);

#ifdef MAKE_FBIO_WAITFORVSYNC
    screensize = finfo.smem_len;
    db_visible_size = finfo.line_length * vinfo.yres;
    printf("screensize: %ld, visible: %ld\n", screensize, db_visible_size);

    /* Verify page flipping and sync before allowing back-page writes. */
    if (finfo.smem_len >= 2 * db_visible_size) {
        screensize = 2 * db_visible_size;
        fbp = (char *)mmap(0, screensize, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
        if ((intptr_t)fbp != -1) {
            memset(fbp, 0, screensize);
            db_render_idx = 1;
            db_disp_idx = 0;
            db_copy_pending = 1;
            db_sync_failed = 0;
            vinfo.yoffset = 0;
            if(ioctl(fbfd, FBIOPAN_DISPLAY, &vinfo) == 0 && fbdev_wait_vsync() == 0) {
                double_buf_enabled = 1;
                printf("Double buffering enabled (FBIOPAN_DISPLAY).\n");
            }
            else {
                perror("fbdev: initial page flip failed");
                munmap(fbp, screensize);
                fbp = NULL;
            }
        } else {
            screensize = finfo.smem_len; /* restore for fallback */
        }
    }

    if (!double_buf_enabled) {
#if defined(MAKE_SCREEN_RESOLUTION) && MAKE_SCREEN_RESOLUTION == 2
        fprintf(stderr, "fbdev: double buffering unavailable; DISC flushing disabled to avoid front-page writes\n");
#endif
        screensize = finfo.smem_len;
        fbp = (char *)mmap(0, screensize, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
        if((intptr_t)fbp == -1) {
            perror("Error: failed to map framebuffer device to memory");
            return;
        }
        memset(fbp, 0, screensize);
    }
#else
    // Figure out the size of the screen in bytes
    screensize = finfo.smem_len;
    printf("screensize: %ld\n", screensize);
    // Map the device to memory
    fbp = (char *)mmap(0, screensize, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if((intptr_t)fbp == -1) {
        perror("Error: failed to map framebuffer device to memory");
        return;
    }
    memset(fbp, 0, screensize);
#endif

    printf("The framebuffer device was mapped to memory successfully.\n");

}

bool fbdev_is_ready(void)
{
    if (fbfd < 0 || fbp == NULL || fbp == MAP_FAILED)
        return false;
#if defined(MAKE_FBIO_WAITFORVSYNC) && defined(MAKE_SCREEN_RESOLUTION) && MAKE_SCREEN_RESOLUTION == 2
    return double_buf_enabled && !db_sync_failed;
#else
    return true;
#endif
}

void fbdev_exit(void)
{
    if (fbp != NULL && fbp != MAP_FAILED)
        munmap(fbp, screensize);
    if (fbfd >= 0)
        close(fbfd);
    fbp = NULL;
    fbfd = -1;
#ifdef MAKE_FBIO_WAITFORVSYNC
    double_buf_enabled = 0;
#endif
}

static uint8_t display_enable_flag = 1;
void set_fbdev_enable_flag(int enable)
{
    display_enable_flag = enable;
}

#ifdef MAKE_FBIO_WAITFORVSYNC
static int fbdev_wait_vsync(void)
{
    /* Ingenic V12 returns a u64 CLOCK_MONOTONIC timestamp, not an int.
     * Ignore queued events from before this wait: they do not confirm that
     * the newly submitted page has reached a frame boundary. */
#if defined(MAKE_SCREEN_RESOLUTION) && MAKE_SCREEN_RESOLUTION == 2
    struct timespec now;
    if(clock_gettime(CLOCK_MONOTONIC, &now) != 0) return -1;
    uint64_t after = (uint64_t)now.tv_sec * 1000000000ULL + now.tv_nsec;
#endif
    for(int i = 0; i < 64; i++) {
        uint64_t timestamp = 0;
        int ret;
        do {
            ret = ioctl(fbfd, FBIO_WAITFORVSYNC, &timestamp);
        } while(ret < 0 && errno == EINTR);
        if(ret < 0) return -1;
#if defined(MAKE_SCREEN_RESOLUTION) && MAKE_SCREEN_RESOLUTION == 2
        if(timestamp <= after) continue;
#endif
        return 0;
    }
    errno = EIO;
    return -1;
}
#endif

/**
 * Flush a buffer to the marked area
 * @param drv pointer to driver where this function belongs
 * @param area an area where to copy `color_p`
 * @param color_p an array of pixel to copy to the `area` part of the screen
 */
void fbdev_flush(lv_disp_drv_t * drv, const lv_area_t * area, lv_color_t * color_p)
{
    if (display_enable_flag==0){
        lv_disp_flush_ready(drv);
        return;
    }

#ifdef MAKE_FBIO_WAITFORVSYNC
    if(db_sync_failed
#if defined(MAKE_SCREEN_RESOLUTION) && MAKE_SCREEN_RESOLUTION == 2
       || !double_buf_enabled /* DISC must never fall back to front-page writes. */
#endif
    ) {
        lv_disp_flush_ready(drv);
        return;
    }
#endif

    if(fbp == NULL ||
            area->x2 < 0 ||
            area->y2 < 0 ||
            area->x1 > (int32_t)vinfo.xres - 1 ||
            area->y1 > (int32_t)vinfo.yres - 1) {
        lv_disp_flush_ready(drv);
        return;
    }

    /*Truncate the area to the screen*/
    int32_t act_x1 = area->x1 < 0 ? 0 : area->x1;
    int32_t act_y1 = area->y1 < 0 ? 0 : area->y1;
    int32_t act_x2 = area->x2 > (int32_t)vinfo.xres - 1 ? (int32_t)vinfo.xres - 1 : area->x2;
    int32_t act_y2 = area->y2 > (int32_t)vinfo.yres - 1 ? (int32_t)vinfo.yres - 1 : area->y2;


    lv_coord_t w = (act_x2 - act_x1 + 1);
    long int location = 0;
    long int byte_location = 0;
    unsigned char bit_location = 0;

#ifdef MAKE_FBIO_WAITFORVSYNC
    /* Square displays keep the same physical layout for all four rotations.
     * Retain the legacy transpose fallback only for non-square displays. */
    bool transpose_rotation = vinfo.xres != vinfo.yres &&
                              (drv->rotated == LV_DISP_ROT_90 || drv->rotated == LV_DISP_ROT_270);

    if (!transpose_rotation) {
        /* --- Normal path: FBIOPAN_DISPLAY page flipping --- */
        if (double_buf_enabled && db_copy_pending) {
            /* Skip preservation only when this single, final flush overwrites
             * every visible pixel. Partial/multi-flush frames need the old page. */
            bool full_frame = lv_disp_flush_is_last(drv) &&
                              act_x1 == 0 && act_y1 == 0 &&
                              act_x2 == (int32_t)vinfo.xres - 1 &&
                              act_y2 == (int32_t)vinfo.yres - 1 &&
                              vinfo.bits_per_pixel == 32 && LV_COLOR_DEPTH == 32;
            if(!full_frame) {
                memcpy(fbp + db_render_idx * db_visible_size,
                       fbp + db_disp_idx * db_visible_size,
                       db_visible_size);
            }
            db_copy_pending = 0;
        }
    }

    char *saved_fbp = fbp;
    if (double_buf_enabled && !transpose_rotation) {
        fbp = saved_fbp + db_render_idx * db_visible_size;
        vinfo.xoffset = 0;
        vinfo.yoffset = 0;
    }
#endif

    /*32 or 24 bit per pixel*/
    if(vinfo.bits_per_pixel == 32 || vinfo.bits_per_pixel == 24) {
        uint32_t * fbp32 = (uint32_t *)fbp;
        uint32_t * src32 = (uint32_t *)color_p;
        int width = act_x2 - act_x1 + 1;
        int height = act_y2 - act_y1 + 1;
        // 预计算常量
        int dst_stride = finfo.line_length / 4;  // 目标行宽（像素）
        int src_stride = area->x2 - area->x1 + 1;
        // 计算起始位置
        int dst_start = (act_x1 + vinfo.xoffset) + (act_y1 + vinfo.yoffset) * dst_stride;
        uint32_t *dst = fbp32 + dst_start;
        const uint32_t *src = src32 + (act_y1 - area->y1) * src_stride + act_x1 - area->x1;
        size_t row_bytes = (size_t)width * sizeof(uint32_t);
        if(src_stride == width && finfo.line_length == row_bytes) {
            /* Full-width contiguous rows: one memcpy instead of up to 360. */
            memcpy(dst, src, row_bytes * height);
        }
        else {
            for(int y = 0; y < height; y++) {
                memcpy(dst, src, row_bytes);
                dst += dst_stride;
                src += src_stride;
            }
        }
    }

    /*16 bit per pixel*/
    else if(vinfo.bits_per_pixel == 16) {
        uint16_t * fbp16 = (uint16_t *)fbp;
        int32_t y;
        for(y = act_y1; y <= act_y2; y++) {
            location = (act_x1 + vinfo.xoffset) + (y + vinfo.yoffset) * finfo.line_length / 2;
            memcpy(&fbp16[location], (uint32_t *)color_p, (act_x2 - act_x1 + 1) * 2);
            color_p += w;
        }
    }
    /*8 bit per pixel*/
    else if(vinfo.bits_per_pixel == 8) {
        uint8_t * fbp8 = (uint8_t *)fbp;
        int32_t y;
        for(y = act_y1; y <= act_y2; y++) {
            location = (act_x1 + vinfo.xoffset) + (y + vinfo.yoffset) * finfo.line_length;
            memcpy(&fbp8[location], (uint32_t *)color_p, (act_x2 - act_x1 + 1));
            color_p += w;
        }
    }
    /*1 bit per pixel*/
    else if(vinfo.bits_per_pixel == 1) {
        uint8_t * fbp8 = (uint8_t *)fbp;
        int32_t x;
        int32_t y;
        for(y = act_y1; y <= act_y2; y++) {
            for(x = act_x1; x <= act_x2; x++) {
                location = (x + vinfo.xoffset) + (y + vinfo.yoffset) * vinfo.xres;
                byte_location = location / 8; /* find the byte we need to change */
                bit_location = location % 8; /* inside the byte found, find the bit we need to change */
                fbp8[byte_location] &= ~(((uint8_t)(1)) << bit_location);
                fbp8[byte_location] |= ((uint8_t)(color_p->full)) << bit_location;
                color_p++;
            }

            color_p += area->x2 - act_x2;
        }
    } else {
        /*Not supported bit per pixel*/
    }

    //May be some direct update command is required
    //ret = ioctl(state->fd, FBIO_UPDATE, (unsigned long)((uintptr_t)rect));

#ifdef MAKE_FBIO_WAITFORVSYNC
    /* Restore fbp base pointer */
    fbp = saved_fbp;

    if (double_buf_enabled && lv_disp_flush_is_last(drv)) {
        if (transpose_rotation) {
            /* Rotation: vsync wait only (single buffer, no page flip) */
            if(fbdev_wait_vsync() != 0) {
                perror("fbdev: vsync failed; stop flushing until restart");
                db_sync_failed = 1;
            }
        } else {
            /* Normal: FBIOPAN_DISPLAY page flip */
            vinfo.yoffset = db_render_idx * vinfo.yres;
            if(ioctl(fbfd, FBIOPAN_DISPLAY, &vinfo) < 0 || fbdev_wait_vsync() != 0) {
                perror("fbdev: page flip failed; stop flushing until restart");
                db_sync_failed = 1;
            }
            else {
                /* Reuse the old front page only after a fresh frame boundary. */
                db_disp_idx = db_render_idx;
                db_render_idx = 1 - db_render_idx;
                db_copy_pending = 1;
            }
        }
    }
#endif

    lv_disp_flush_ready(drv);
}

void fbdev_get_sizes(uint32_t *width, uint32_t *height) {
    if (width)
        *width = vinfo.xres;

    if (height)
        *height = vinfo.yres;
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

#endif
