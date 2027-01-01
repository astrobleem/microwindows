/*
 * 16 color 4 planes EGA/VGA Planar Video Driver for ELKS
 * Portable C version
 *
 * Based on BOGL - Ben's Own Graphics Library.
 *   Written by Ben Pfaff <pfaffben@debian.org>.
 *	 BOGL is licensed under the terms of the GNU General Public License
 *
 * Copyright (c) 1999, 2000 Greg Haerr <greg@censoft.com>
 *
 * In this driver, psd->pitch is line byte length, not line pixel length
 */

/*#define NDEBUG*/
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include "device.h"
#include "vgaplan4.h"
#include "fb.h"
#include "genmem.h"

#if MSDOS | ELKS | RTEMS
/* assumptions for speed: NOTE: psd->addr is ignored in these routines*/
#define SCREENBASE 		EGA_BASE
#define BYTESPERLINE		80
#else
/* run on top of framebuffer*/
#define SCREENBASE 		((char *)psd->addr)
#define BYTESPERLINE		(psd->pitch)
#endif

/* Values for the data rotate register to implement drawing modes. */
static unsigned char mode_table[MWROP_MAX + 1] = {
  0x00, 0x18, 0x10, 0x08,	/* COPY, XOR, AND, OR implemented*/
  0x00, 0x00, 0x00, 0x00,	/* no VGA HW for other modes*/
  0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00,
};

/* precalculated mask bits*/
static unsigned char mask[8] = {
	0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01
};

/* Init VGA controller, calc linelen and mmap size, return 0 on fail*/
int
vga_init(PSD psd)
{
	psd->pitch = BYTESPERLINE;
#if ELKS | MSDOS | RTEMS | _MINIX
	psd->addr = 0;			/* addr, size unused in driver */
	psd->size = 0;
#else
	/* fill in screendevice struct if not framebuffer driver*/
	psd->addr = SCREENBASE;		/* long ptr -> short on 16bit sys*/
	psd->size = 0x10000;
#endif
	/* framebuffer mmap size*/
	/* Set up some default values for the VGA Graphics Registers. */
	set_enable_sr (0x0f);
	set_op (0);
	set_mode (0);
	return 1;
}

/* draw a pixel at x,y of color c*/
static void
vga_drawpixel(PSD psd, MWCOORD x, MWCOORD y, MWPIXELVAL c)
{
	assert (x >= 0 && x < psd->xres);
	assert (y >= 0 && y < psd->yres);
	assert (c < psd->ncolors);
  
	DRAWON;
	set_op(mode_table[gr_mode]);
	set_color ((int)c);
	select_and_set_mask (mask[x&7]);
	RMW_FP ((FARADDR)SCREENBASE + (y<<6) + (y<<4) + (x>>3)); /* y*80 + x / 8 */
	DRAWOFF;
}

/* Return 4-bit pixel value at x,y*/
static MWPIXELVAL
vga_readpixel(PSD psd, MWCOORD x, MWCOORD y)
{
	FARADDR		src;
	int		plane;
	MWPIXELVAL	c = 0;
	
	assert (x >= 0 && x < psd->xres);
	assert (y >= 0 && y < psd->yres);
  
	DRAWON;
	src = (unsigned char FAR *)(SCREENBASE + (y<<6) + (y<<4) + (x>>3));
	for(plane=0; plane<4; ++plane) {
		set_read_plane(plane);
		if(GETBYTE_FP(src) & mask[x&7])
			c |= 1 << plane;
	}
	DRAWOFF;
	return c;
}

/* Draw horizontal line from x1,y to x2,y including final point*/
static void
vga_drawhorzline(PSD psd, MWCOORD x1, MWCOORD x2, MWCOORD y, MWPIXELVAL c)
{
	FARADDR dst;
	MWCOORD i;

	assert (x1 >= 0 && x1 < psd->xres);
	assert (x2 >= 0 && x2 < psd->xres);
	assert (x2 >= x1);
	assert (y >= 0 && y < psd->yres);
	assert (c < psd->ncolors);

	DRAWON;
	set_color ((int)c);
	set_op(mode_table[gr_mode]);
	/*
	* The following fast drawhline code is buggy for XOR drawing,
	* for some reason.  So, we use the equivalent slower drawpixel
	* method when not drawing MWROP_COPY.
	*/
	dst = (unsigned char FAR *)(SCREENBASE + (y<<6) + (y<<4) + (x1>>3));
	if(gr_mode == MWROP_COPY) {
		if ((x1>>3) == (x2>>3)) {
			select_and_set_mask ((0xff >> (x1 & 7)) & (0xff << (7 - (x2 & 7))));
			RMW_FP (dst);
		} else {
			select_and_set_mask (0xff >> (x1 & 7));
			RMW_FP (dst++);

			set_mask (0xff);
			for (i = (x2 - (x1&~7)) >> 3; i > 1; i--)   /* while x1+1 < x2 */
				RMW_FP(dst++);

			set_mask (0xff << (7 - (x2 & 7)));
			RMW_FP (dst);
		}
	} else {
		/* slower method, draw pixel by pixel*/
		select_mask ();
		while(x1 <= x2) {
			set_mask (mask[x1&7]);
			RMW_FP (dst);
			if (!(++x1 & 7))
				dst++;
		}
	}
	DRAWOFF;
}

/* Draw a vertical line from x,y1 to x,y2 including final point*/
static void
vga_drawvertline(PSD psd, MWCOORD x, MWCOORD y1, MWCOORD y2, MWPIXELVAL c)
{
	FARADDR dst;

	assert (x >= 0 && x < psd->xres);
	assert (y1 >= 0 && y1 < psd->yres);
	assert (y2 >= 0 && y2 < psd->yres);
	assert (y2 >= y1);
	assert (c < psd->ncolors);

	DRAWON;
	set_op(mode_table[gr_mode]);
	set_color ((int)c);
	select_and_set_mask (mask[x&7]);
	dst = (unsigned char FAR *)(SCREENBASE + (y1<<6) + (y1<<4) + (x>>3));
	while (y1++ <= y2) {
		RMW_FP (dst);
		dst += BYTESPERLINE;
	}
	DRAWOFF;
}

#if ELKS
/* The conversion engine hands us a clipped rectangle; srcx may start
 * in the middle of a word. Change the VGA bit mask once per touched byte. */
static void vga_wordmask(PSD psd, PMWBLITPARMS g)
{
    const unsigned char *row=(const unsigned char *)g->data+
        (unsigned)g->srcy*g->src_pitch;
    FARADDR adr=(FARADDR)SCREENBASE+(unsigned)g->dsty*BYTESPERLINE+(g->dstx>>3);
    int y;
    if(g->width<=0||g->height<=0)return;
    /* The engine leaves non-COPY and patterned fills on its old path. */
    if(g->usebg)
        psd->FillRect(psd,g->dstx,g->dsty,g->dstx+g->width-1,
            g->dsty+g->height-1,g->bg_pixelval);
    DRAWON;
    set_op(mode_table[gr_mode]);
    set_color(g->fg_pixelval);
    select_mask();
    for(y=0;y<g->height;y++,row+=g->src_pitch,adr+=BYTESPERLINE) {
        const MWIMAGEBITS *words=(const MWIMAGEBITS *)row;
        FARADDR dst=adr;
        unsigned sx=g->srcx, left=g->width, lane=g->dstx&7;
        while(left) {
            unsigned take=8-lane, shift=sx&15, bits, maskres;
            if(take>left)take=left;
            bits=((unsigned)words[sx>>4]<<shift)&0xffffu;
            if(shift+take>16)
                bits|=(unsigned)words[(sx>>4)+1]>>(16-shift);
            maskres=(bits>>(8+lane)) & ((0xffu>>lane) & (0xffu<<(8-lane-take)));
            if(maskres){set_mask(maskres);RMW_FP(dst);}
            sx+=take;left-=take;lane=0;dst++;
        }
    }
    DRAWOFF;
}
#endif

static SUBDRIVER vgaplan4_none = {
	vga_drawpixel,
	vga_readpixel,
	vga_drawhorzline,
	vga_drawvertline,
	gen_fillrect,
	vga_blit,
	NULL,       /* FrameBlit*/
	NULL,       /* FrameStretchBlit*/
	0, //linear4_convblit_copy_mask_mono_byte_msb,
	NULL,       /* BlitCopyMaskMonoByteLSB*/
#if ELKS
    vga_wordmask, /* BlitCopyMaskMonoWordMSB */
#else
	NULL,       /* BlitCopyMaskMonoWordMSB*/
#endif
	NULL,       /* BlitBlendMaskAlphaByte*/
	NULL,       /* BlitCopyRGBA8888*/
	NULL,       /* BlitSrcOverRGBA8888*/
	NULL        /* BlitCopyRGB888*/

};

PSUBDRIVER vgaplan4[4] = {
	&vgaplan4_none,
#if MW_FEATURE_PORTRAIT
	&fbportrait_left, &fbportrait_right, &fbportrait_down
#endif
};

#if USE_VGA_XOR_CURSOR
/*
 * Special code for fast hardware VGA XOR cursor drawing only
 */
#define SCREENWIDTH     640

/* draw 8 bits horizontally using XOR and one or two memory writes w/clipping */
static void drawbits(int x, int y, unsigned char bits)
{
    FARADDR dst;
    set_op(0x18);
    set_color(15);
	dst = (unsigned char FAR *)(SCREENBASE + (y<<6) + (y<<4) + (x>>3)); /* y*80 + x/8 */
    if (x < SCREENWIDTH) {
        select_and_set_mask(bits >> (x & 7));
        RMW_FP(dst);
    }
    if (x < SCREENWIDTH-8) {
        select_and_set_mask(bits << (8 - (x & 7)));
        RMW_FP(dst+1);
    }
    set_op(0);
}

/* fast cursor draw for EGA/VGA hardware */
void vga_drawcursor(int x, int y, int height, unsigned short *mask)
{
    for (int i=0; i<height; i++) {
        unsigned int bits = *mask++;
        if (bits >> 8)
            drawbits(x, y, bits >> 8);
        if (bits & 0xff)
            drawbits(x+8, y, bits);
        y++;
    }
}
#endif
