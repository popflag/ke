/*
 * Charset functions for QEmacs
 * Copyright (c) 2000 Fabrice Bellard.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 */
#include <stdlib.h>
#include "qe.h"

unsigned char utf8_length[256];

void charset_init(void)
{
    unsigned char limit[] = { 0xc0, 0xE0, 0xF0, 0xF8, 0xFC, 0x00 };
    int l, i;

    l = 1;
    for(i=0;i<256;i++) {
        if (i == limit[l - 1])
            l++;
        utf8_length[i] = l;
    }
}

int unicode_to_charset(char *buf, unsigned int c, int charset)
{
    char *q;

    q = buf;
    switch(charset) {
    default:
    case CHARSET_LATIN1:
        *q++ = c;
        break;
    case CHARSET_UTF8:
        if (c < 0x80) {
            *q++ = c;
        } else {
            if (c < 0x800) {
                *q++ = (c >> 6) | 0xc0;
            } else {
                if (c < 0x10000) {
                    *q++ = (c >> 12) | 0xe0;
                } else {
                    /* is it really necessary ? */
                    *q++ = (c >> 18) | 0xf0;
                    *q++ = ((c >> 12) & 0x3f) | 0x80;
                }
                *q++ = ((c >> 6) & 0x3f) | 0x80;
            }
            *q++ = (c & 0x3f) | 0x80;
        }
        break;
    }
    *q = '\0';
    return q - buf;
}

unsigned int charset_to_unicode(const char *buf1, int charset)
{
    int c;
    u8 *buf = (u8 *)buf1;

    switch(charset) {
    default:
    case CHARSET_LATIN1:
        return buf[0];
    case CHARSET_UTF8:
        /* no validity checks are performed */
        c = buf[0];
        /* XXX: use table to have smaller code */
        if (c >= 0xf8) {
            return ((c & 0x3) << 24) | ((buf[1] & 0x3f) << 18) | 
                ((buf[2] & 0x3f) << 12) | ((buf[3] & 0x3f) << 6) | 
                (buf[4] & 0x3f);
        } else if (c >= 0xf0) {
            return ((c & 0x7) << 18) | ((buf[1] & 0x3f) << 12) |
                ((buf[2] & 0x3f) << 6) | (buf[3] & 0x3f);
        } else if (c >= 0xe0) {
            return ((c & 0xf) << 12) | ((buf[1] & 0x3f) << 6) | 
                (buf[2] & 0x3f);
        } else if (c >= 0x80) {
            return ((c & 0x3f) << 6) | (buf[1] & 0x3f);
        } else {
            return c;
        }
    }
}


/*
 * Modified implementation of wcwidth() from Markus Kuhn. We do not
 * handle non spacing and enclosing combining characters and control
 * chars.  
 */

int unicode_width(unsigned int ucs)
{
  /* fast test for majority of non-wide scripts */
  if (ucs < 0x1100)
    return 1;

  return 1 +
    ((ucs >= 0x1100 && ucs <= 0x115f) || /* Hangul Jamo */
     (ucs >= 0x2e80 && ucs <= 0xa4cf && (ucs & ~0x0011) != 0x300a &&
      ucs != 0x303f) ||                  /* CJK ... Yi */
     (ucs >= 0xac00 && ucs <= 0xd7a3) || /* Hangul Syllables */
     (ucs >= 0xf900 && ucs <= 0xfaff) || /* CJK Compatibility Ideographs */
     (ucs >= 0xfe30 && ucs <= 0xfe6f) || /* CJK Compatibility Forms */
     (ucs >= 0xff00 && ucs <= 0xff5f) || /* Fullwidth Forms */
     (ucs >= 0xffe0 && ucs <= 0xffe6));
}

/* detect the charset. Actually only UTF8 is detected */
enum Charset detect_charset (const unsigned char *buf, int size)
{
    int i, l, c, has_utf8;

    has_utf8 = 0;
    for(i = 0; i < size;) {
        c = buf[i++];
        if (c >= 0x80 && c < 0xc0)
            goto no_utf8;
        l = utf8_length[c];
        while (l > 1) {
            has_utf8 = 1;
            if (i == size)
                goto no_utf8;
            c = buf[i++];
            if (!(c >= 0x80 && c < 0xc0)) {
            no_utf8:
                has_utf8 = 0;
                break;
            }
            l--;
        }
    }
    if (has_utf8)
        return CHARSET_UTF8;
    else
        return CHARSET_LATIN1;
}
