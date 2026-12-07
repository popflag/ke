/*
 * Basic Charset functions for QEmacs
 * Copyright (c) 2000, 2001, 2002 Fabrice Bellard.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */
#include "qe.h"

QECharset *first_charset = NULL;

static QECharset charset_7bit;

/* specific tables */
static unsigned short table_idem[256];
static unsigned short table_utf8[256];

unsigned char utf8_length[256];

static const unsigned int min_code[7] = {
    0, 0, 0x80, 0x800, 0x10000, 0x00200000, 0x04000000,
};

static const unsigned char first_code_mask[7] = {
    0, 0, 0x1f, 0xf, 0x7, 0x3, 0x1,
};

void charset_init(void)
{
    int l, i, n;

    memset(utf8_length, 1, 256);

    i = 0xc0;
    l = 2;
    while (l <= 6) {
        n = first_code_mask[l] + 1;
        while (n > 0) {
            utf8_length[i++] = l;
            n--;
        }
        l++;
    }

    for(i=0;i<256;i++)
        table_idem[i] = i;

    /* utf8 table */
    for(i=0;i<256;i++)
        table_utf8[i] = RAW_BYTE(i);
    for(i=0;i<0x80;i++)
        table_utf8[i] = i;
    for(i=0xc0;i<0xfe;i++)
        table_utf8[i] = ESCAPE_CHAR;

    qe_register_charset(&charset_8859_1);
    qe_register_charset(&charset_utf8);
    qe_register_charset(&charset_7bit);
}

void qe_register_charset(QECharset *charset)
{
    QECharset **pp;
    pp = &first_charset;
    while (*pp != NULL) 
        pp = &(*pp)->next;
    *pp = charset;
}

/********************************************************/
/* 8859-1 */

static void decode_8859_1_init(CharsetDecodeState *s)
{
    s->table = table_idem;
}

static unsigned char *encode_8859_1(QECharset *charset, 
                                    unsigned char *p, int c)
{
    if (c <= 0xff) {
        *p++ = c;
        return p;
    } else {
        return NULL;
    }
}

static const char *aliases_8859_1[] = { "ISO-8859-1", "iso-ir-100", "latin1", "l1", "819", NULL };

QECharset charset_8859_1 = {
    "8859-1",
    aliases_8859_1,
    decode_8859_1_init,
    NULL,
    encode_8859_1,
};

/********************************************************/
/* 7 bit */

static unsigned char *encode_7bit(QECharset *charset,
                                  unsigned char *p, int c)
{
    if (c <= 0x7f) {
        *p++ = c;
        return p;
    } else {
        return NULL;
    }
}

static const char *aliases_7bit[] = { "us-ascii", "ascii", "7bit", "7-bit", "iso-ir-6", "ANSI_X3.4", "646", NULL };

static QECharset charset_7bit = {
    "7bit",
    aliases_7bit,
    decode_8859_1_init,
    NULL,
    encode_7bit,
};

/********************************************************/
/* UTF8 */

/* return the utf8 char and increment 'p' of at least one char. strict
   decoding is done (refuse non canonical UTF8) */
int utf8_decode(const char **pp)
{
    unsigned int c, c1;
    const unsigned char *p;
    int i, l;

    p = (const unsigned char *)*pp;
    c = *p++;
    if (c < 128) {
        /* fast case for ASCII */
    } else {
        l = utf8_length[c];
        if (l == 1)
            goto fail; /* can only be multi byte code here */
        c = c & first_code_mask[l];
        for(i=1;i<l;i++) {
            c1 = *p;
            if (c1 < 0x80 || c1 >= 0xc0)
                goto fail;
            p++;
            c = (c << 6) | (c1 & 0x3f);
        }
        if (c < min_code[l])
            goto fail;
        /* exclude surrogate pairs and special codes */
        if ((c >= 0xd800 && c <= 0xdfff) ||
                c == 0xfffe || c == 0xffff || c > 0x10ffff)
            goto fail;
    }
    *pp = (const char *)p;
    return c;
 fail:
    *pp = (const char *)p;
    return INVALID_CHAR;
}

/* same as utf8_decode(), but only use one byte in case of error and
   return it as RAW_BYTE() so that it is not lost */
int utf8_decode_raw(const char **pp)
{
    const char *p;
    int c;

    p = *pp;
    c = utf8_decode(pp);
    /* U+FFFD itself is a valid char */
    if (c == INVALID_CHAR &&
        !(*pp - p == 3 && memcmp(p, "\xef\xbf\xbd", 3) == 0)) {
        c = RAW_BYTE((unsigned char)*p);
        *pp = p + 1;
    }
    return c;
}

/* NOTE: the buffer must be at least 6 bytes long. Return the position
   of the next char. */
char *utf8_encode(char *q, int c)
{
    if (c < 0x80) {
        *q++ = c;
    } else {
        if (c < 0x800) {
            *q++ = (c >> 6) | 0xc0;
        } else {
            if (c < 0x10000) {
                *q++ = (c >> 12) | 0xe0;
            } else {
                if (c < 0x00200000) {
                    *q++ = (c >> 18) | 0xf0;
                } else {
                        if (c < 0x04000000) {
                            *q++ = (c >> 24) | 0xf8;
                        } else {
                            *q++ = (c >> 30) | 0xfc;
                            *q++ = ((c >> 24) & 0x3f) | 0x80;
                        }
                        *q++ = ((c >> 18) & 0x3f) | 0x80;
                }
                *q++ = ((c >> 12) & 0x3f) | 0x80;
            }
            *q++ = ((c >> 6) & 0x3f) | 0x80;
        }
        *q++ = (c & 0x3f) | 0x80;
    }
    return q;
}

int utf8_to_unicode(unsigned int *dest, int dest_length, 
                    const char *str)
{
    const char *p;
    unsigned int *uq, *uq_end, c;

    if (dest_length <= 0)
        return 0;

    p = str;
    uq = dest;
    uq_end = dest + dest_length - 1;
    for(;;) {
        if (uq >= uq_end)
            break;
        c = utf8_decode(&p);
        if (c == '\0')
            break;
        *uq++ = c;
    }
    *uq = 0;
    return uq - dest;
}

/* Add one byte to the stream. Return the number of decoded chars
   stored in 'chars'. As in utf8_decode_raw(), each byte of an invalid
   sequence gives a RAW_BYTE(), so that the bytes are not lost and the
   result does not depend on how the stream is split. A byte which
   interrupts a sequence is then decoded as the start of a new char. */
int utf8_stream_decode(UTF8Stream *s, int byte, int chars[MAX_CHAR_BYTES])
{
    const char *p, *p_end;
    int i, n;

    n = 0;
    if (s->len > 0 && (byte < 0x80 || byte >= 0xc0)) {
        for(i = 0; i < s->len; i++)
            chars[n++] = RAW_BYTE(s->buf[i]);
        s->len = 0;
    }
    s->buf[s->len++] = byte;
    if (s->len == utf8_length[s->buf[0]]) {
        /* if the sequence is invalid, the next bytes are continuation
           bytes, so they are also returned as raw bytes */
        p = (const char *)s->buf;
        p_end = p + s->len;
        while (p < p_end)
            chars[n++] = utf8_decode_raw(&p);
        s->len = 0;
    }
    return n;
}

static void decode_utf8_init(CharsetDecodeState *s)
{
    s->table = table_utf8;
}

static int decode_utf8_func(CharsetDecodeState *s, const unsigned char **pp)
{
    return utf8_decode_raw((const char **)pp);
}

unsigned char *encode_utf8(QECharset *charset, unsigned char *q, int c)
{
    return (unsigned char *)utf8_encode((char *)q, c);
}

static const char *aliases_utf_8[] = { "utf8", NULL };

QECharset charset_utf8 = {
    "utf-8",
    aliases_utf_8,
    decode_utf8_init,
    decode_utf8_func,
    encode_utf8,
};

/********************************************************/
/* generic charset functions */

QECharset *find_charset(const char *str)
{
    QECharset *p;
    const char **pp;
    for(p = first_charset; p != NULL; p = p->next) {
        if (!strcasecmp(str, p->name))
            return p;
        pp = p->aliases;
        if (pp) {
            for(; *pp != NULL; pp++) {
                if (!strcasecmp(str, *pp))
                    return p;
            }
        }
    }
    return NULL;
}

void charset_decode_init(CharsetDecodeState *s, QECharset *charset)
{
    unsigned short *table;
    
    s->table = NULL; /* fail safe */
    if (charset->table_alloc) {
        table = malloc(256 * sizeof(unsigned short));
        if (!table) {
            charset = &charset_8859_1;
        } else {
            s->table = table;
        }
    }
    s->charset = charset;
    s->decode_func = charset->decode_func;
    if (charset->decode_init)
        charset->decode_init(s);
}

void charset_decode_close(CharsetDecodeState *s)
{
    if (s->charset->table_alloc &&
        s->charset != &charset_8859_1)
        free(s->table);
    /* safety */
    memset(s, 0, sizeof(CharsetDecodeState));
}

/* detect the charset. Anything which is not valid UTF8 is assumed to
   be 8859-1. If 'truncated' is true, the last char can be incomplete. */
QECharset *detect_charset (const unsigned char *buf, int size, int truncated)
{
    const char *p, *p_end;
    int len;

    p = (const char *)buf;
    p_end = p + size;
    while (p < p_end) {
        len = utf8_length[(unsigned char)*p];
        if (len > p_end - p) {
            /* incomplete char: only its continuation bytes can be checked */
            if (!truncated)
                return &charset_8859_1;
            while (++p < p_end) {
                if ((*p & 0xc0) != 0x80)
                    return &charset_8859_1;
            }
            break;
        }
        if (is_raw_byte(utf8_decode_raw(&p)))
            return &charset_8859_1;
    }
    return &charset_utf8;
}

/* Charset of the user locale. The environment is parsed instead of
   using setlocale() because the locale may not be installed (common
   with ssh), and because the byte oriented ctype calls need the "C"
   locale. */
QECharset *get_locale_charset(void)
{
    static const char * const vars[] = { "LC_ALL", "LC_CTYPE", "LANG" };
    const char *str, *p;
    char codeset[32];
    int i;

    str = NULL;
    for(i = 0; i < sizeof(vars) / sizeof(vars[0]); i++) {
        str = getenv(vars[i]);
        if (str && *str)
            break;
    }
    if (!str)
        return &charset_8859_1;
    /* language[_territory][.codeset][@modifier] */
    p = strchr(str, '.');
    pstrcpy(codeset, sizeof(codeset), p ? p + 1 : str);
    codeset[strcspn(codeset, "@")] = '\0';
    if (find_charset(codeset) == &charset_utf8)
        return &charset_utf8;
    return &charset_8859_1;
}

/* Return the end of the encoded char or NULL if it does not exist in
   the charset. The bytes found by utf8_decode_raw() are restored. */
unsigned char *charset_encode(QECharset *charset, unsigned char *buf, int c)
{
    if (is_raw_byte(c)) {
        *buf++ = c & 0xff;
        return buf;
    }
    return charset->encode_func(charset, buf, c);
}

/* the function uses '?' to indicate that no match could be found in
   current charset */
int unicode_to_charset(unsigned char *buf, unsigned int c, QECharset *charset)
{
    unsigned char *q;

    q = charset_encode(charset, buf, c);
    if (!q) {
        q = buf;
        *q++ ='?';
    }
    *q = '\0';
    return q - buf;
}
