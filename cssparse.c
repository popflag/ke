/*
 * CSS/XML parser for qemacs.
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
#include "qfribidi.h"
#include "css.h"

//#define DEBUG

#ifdef DEBUG
#define dprintf(fmt, args...) printf(fmt, ##args)
#else
#define dprintf(fmt, args...)
#define NDEBUG
#endif
#define ddprintf(fmt, args...)

#include <assert.h>


/***********************************************************/
/* CSS property parser */

static void css_strtolower(char *buf, int buf_size)
{
    /* XXX: handle unicode */
    while (*buf) {
        *buf++ = tolower(*buf);
    }
}

/* return a length and its unit. some normalization is done to limit
   the number of units. Return non zero if error. */
static int css_get_length(int *length_ptr, int *unit_ptr, const char *p)
{
    int num, len, unit;
    const char *p1;
    char buf[32];
    float f;

    p1 = p;
    if (*p == '+' || *p == '-')
        p++;
    while (isdigit(*p))
        p++;
    if (*p == '.') {
        p++;
        while (isdigit(*p))
        p++;
    }
    len = p - p1;
    if (len == 0)
        return -1;
    if (len > sizeof(buf) - 1)
        len = sizeof(buf) - 1;
    memcpy(buf, p1, len);
    buf[len] = '\0';
    f = strtod(buf, NULL);
    unit = css_get_enum(p, "px,%,ex,em,mm,in,cm,pt,pc");
    if (unit < 0) {
        /* only 0 is valid without unit */
        if (f != 0.0 || *p != '\0')
            return -1;
        num = 0;
        unit = CSS_UNIT_NONE;
    } else {
        unit++;
        if (f < 0 && unit != CSS_UNIT_PERCENT)
            return -1;
        switch(unit) {
        case CSS_UNIT_PIXEL:
            num = (int)(f);
            break;
        case CSS_UNIT_PERCENT:
            if (f < 0) {
                if (f >= 100)
                    return -1;
                f = 100 - f;
            }
            num = (int)(f * (0.01 * CSS_LENGTH_FRAC_BASE));
            break;
        case CSS_UNIT_EX:
        case CSS_UNIT_EM:
            num = (int)(f * CSS_LENGTH_FRAC_BASE);
            break;
        case CSS_UNIT_IN:
        phys_unit:
            unit = CSS_UNIT_IN;
            num = (int)(f * CSS_LENGTH_FRAC_BASE);
            break;
        case CSS_UNIT_MM:
            f = f / 25.4;
            goto phys_unit;
        case CSS_UNIT_CM:
            f = f / 2.54;
            goto phys_unit;
        case CSS_UNIT_PT:
            f = f / 72.0;
            goto phys_unit;
        case CSS_UNIT_PC:
            f = f * 12.0 / 72.0;
            goto phys_unit;
        default:
            return -1;
        }
    }
    *length_ptr = num;
    *unit_ptr = unit;
    return 0;
}

/* XXX: expand string dynamically */
/* XXX: end of line ? */
static char *css_parse_string(const char **pp)
{
    char buf[4096], *q;
    const char *p;
    int sep, c;

    p = *pp;
    q = buf;
    sep = *p++;
    for(;;) {
        c = *p++;
        if (c == sep || c == '\0')
            break;
        if (c == '\\') {
            c = *p++;
            if (c == 'A') {
                c = CSS_CONTENT_EOL;
            } 
            /* XXX: hex digits */ 
        }
        if ((q - buf) < sizeof(buf) - 1)
            *q++ = c;
    }
    *q = '\0';
    //    printf("string='%s'\n", buf);
    *pp = p;
    return strdup(buf);
}

static void css_add_prop(CSSProperty ***last_prop, 
                         int property_index, CSSPropertyValue *val_ptr)
{
    CSSProperty *prop;

    prop = malloc(sizeof(CSSProperty));
    if (!prop)
        return;
    prop->property = property_index;
    prop->u = *val_ptr;
    prop->next = NULL;
    
    **last_prop = prop;
    *last_prop = &prop->next;
}

static const char border_style_enum[] = 
"none,hidden,dotted,dashed,solid,double,groove,ridge,inset,outset";

/* parse the properties and return a list of properties */
static CSSProperty *css_parse_properties(const char *props_str)
{
    const char *p;
    char property[64];
    char buf[1024];
    int property_index, type, val, nb_args, i, unit;
    int property_index1;
    CSSPropertyValue args[4];
    CSSProperty **last_prop, *first_prop;
    const CSSPropertyDef *def;

    first_prop = NULL;
    last_prop = &first_prop;
    p = props_str;
    for(;;) {
        skip_spaces(&p);
        if (*p == '\0') 
            break;
        get_str(&p, property, sizeof(property), " :");
        if (*p == '\0') 
            break;
        skip_spaces(&p);
        if (*p == ':')
            p++;
        skip_spaces(&p);
        /* find the property */
        def = css_properties;
        for(;;) {
            if (def >= css_properties + NB_PROPERTIES) {
                /* property not found skip it: find next ';' */
                get_str(&p, buf, sizeof(buf), ";");
                goto next;
            }
            if (!strcmp(def->name, property))
                break;
            def++;
        }
        property_index = def - css_properties;
        type = def->type;

        nb_args = 0;
        for(;;) {
            /* get argument */
            skip_spaces(&p);
            if (*p == ';' || *p == '\0')
                break;
            /* no more than 4 arguments */
            if (nb_args >= 4)
                break;
            /* more than 1 argument only if wanted */
            if (nb_args >= 1 &&
                !(type & (CSS_TYPE_FOUR|CSS_TYPE_TWO)))
                break;
            if (nb_args >= 2 &&
                !(type & (CSS_TYPE_FOUR)))
                break;

            if (*p == '\"' || *p == '\'') {
                /* string parsing */
                /* if no string expected, continue parsing */
                if ((type & CSS_TYPE_MASK) != CSS_TYPE_STRING)
                    goto next;
                args[0].str = css_parse_string(&p);
                css_add_prop(&last_prop, property_index, &args[0]);
                goto next;
            }

            get_str(&p, buf, sizeof(buf), " ;");

            if (type & CSS_TYPE_AUTO) {
                if (!strcmp(buf, "auto")) {
                    val = CSS_AUTO;
                    goto got_val;
                }
            }
            if (!(type & CSS_TYPE_NOINHERIT)) {
                if (!strcmp(buf, "inherit")) {
                    val = CSS_INHERIT;
                    goto got_val;
                }
            }
            unit = CSS_UNIT_NONE;
            switch(type & CSS_TYPE_MASK) {
            case CSS_TYPE_COLOR:
                if (css_get_color(&val, buf) < 0)
                    goto next;
                break;
            case CSS_TYPE_LENGTH:
                if (css_get_length(&val, &unit, buf) < 0)
                    goto next;
                break;
            case CSS_TYPE_BORDER_STYLE:
                val = css_get_enum(buf, border_style_enum);
                if (val < 0)
                    goto next;
                break;
            case CSS_TYPE_ENUM:
                val = css_get_enum(buf, def->name + strlen(def->name) + 1);
                if (val < 0)
                    goto next;
                break;
            case CSS_TYPE_FONT_FAMILY:
                val = css_get_font_family(buf);
                if (val == 0)
                    val = CSS_INHERIT;
                break;
            case CSS_TYPE_BORDER_ALL:
                /* special handling of border property: we accept
                   style/color/length */
                if (!css_get_length(&val, &unit, buf)) {
                    property_index1 = property_index + 
                        CSS_border_width - CSS_border;
                } else if (!css_get_color(&val, buf)) {
                    unit = CSS_UNIT_NONE;
                    property_index1 = property_index + 
                        CSS_border_color - CSS_border;
                } else {
                    unit = CSS_UNIT_NONE;
                    val = css_get_enum(buf, border_style_enum);
                    if (val < 0)
                        goto next;
                    property_index1 = property_index + 
                        CSS_border_style - CSS_border;
                }
                args[0].length.val = val;
                args[0].length.unit = unit;
                if (property_index == CSS_border) {
                    for(i=0;i<4;i++) 
                        css_add_prop(&last_prop, property_index1 + 1 + i, 
                                     &args[0]);
                } else {
                        css_add_prop(&last_prop, property_index1, &args[0]);
                }
                /* parse next args without storing them */
                continue;
            default:
                /* not handled */
                goto next;
            }
        got_val:
            args[nb_args].length.val = val;
            args[nb_args].length.unit = unit;
            nb_args++;
        }
        if ((type & CSS_TYPE_MASK) == CSS_TYPE_BORDER_ALL)
            goto next;

        if (type & CSS_TYPE_FOUR) {
            CSSPropertyValue v1, v2, v3, v4;
            /* handle specifically the four args case */
            v1 = args[0];
            switch(nb_args) {
            case 1:
                args[1] = args[2] = args[3] = v1;
                break;
            case 2:
                v2 = args[1];
                args[1] = args[3] = v1;
                args[0] = args[2] = v2;
                break;
            case 3:
                v2 = args[1];
                v3 = args[2];
                args[1] = v1;
                args[0] = args[2] = v2;
                args[3] = v3;
                break;
            case 4:
            default:
                v2 = args[1];
                v3 = args[2];
                v4 = args[3];

                args[1] = v1;
                args[2] = v2;
                args[3] = v3;
                args[0] = v4;
                break;
            }
            for(i=0;i<4;i++) 
                css_add_prop(&last_prop, property_index + 1 + i, &args[i]);
        } else if (type & CSS_TYPE_TWO) {
            if (nb_args == 1)
                args[1] = args[0];
            for(i=0;i<2;i++) 
                css_add_prop(&last_prop, property_index + 1 + i, &args[i]);
        } else {
            css_add_prop(&last_prop, property_index, &args[0]);
        }
    next:
        skip_spaces(&p);
        if (*p != ';')
            break;
        p++;
    }
    return first_prop;
}

#ifdef DEBUG
void css_dump_properties(CSSProperty *prop)
{
    const CSSPropertyDef *def;
    int val;

    while (prop != NULL) {
        def = css_properties + prop->property;
        val = prop->u.length.val;
        printf("%s: ", def->name);
        if (val == CSS_AUTO) {
            printf("auto");
        } else if (val == CSS_INHERIT) {
            printf("inherit");
        } else {
            switch(def->type & CSS_TYPE_MASK) {
            case CSS_TYPE_COLOR:
                printf("#%06X", val);
                break;
            case CSS_TYPE_LENGTH:
                switch(prop->u.length.unit) {
                default:
                    printf("%d", val);
                    break;
                case CSS_UNIT_EX:
                    printf("%0.1fex", (double)val / CSS_LENGTH_FRAC_BASE);
                    break;
                case CSS_UNIT_EM:
                    printf("%0.1fem", (double)val / CSS_LENGTH_FRAC_BASE);
                    break;
                case CSS_UNIT_PERCENT:
                    printf("%0.0f%%", (double)val / CSS_LENGTH_FRAC_BASE);
                    break;
                }
                break;
            case CSS_TYPE_ENUM:
                {
                    const char *p, *p1;
                    int i, len;
                    char buf[100];

                    p = def->name + strlen(def->name) + 1;
                    i = 0;
                    for(;;) {
                        p1 = strchr(p, ',');
                        if (i == val) {
                            if (!p1)
                                len = strlen(p);
                            else
                                len = p1 - p;
                            memcpy(buf, p, len);
                            buf[len] = '\0';
                            printf("%s", buf);
                            break;
                        }
                        if (!p1) {
                            printf("[%d]", val);
                            break;
                        }
                        i++;
                        p = p1 + 1;
                    }
                }
                break;
            case CSS_TYPE_STRING:
                printf("\"%s\"", prop->u.str);
                break;
            default:
                printf("[%d]", val);
                break;
            }
        }
        printf("; ");
        prop = prop->next;
    }
}
#endif

CSSStyleSheet *css_new_style_sheet(void)
{
    CSSStyleSheet *s;

    s = malloc(sizeof(CSSStyleSheet));
    if (!s)
        return NULL;
    memset(s, 0, sizeof(*s));
    s->plast_entry = &s->first_entry;
    return s;
}

static void free_selector(CSSSimpleSelector *ss)
{
    CSSStyleSheetAttributeEntry *attr, *attr1;

    for(attr = ss->attrs; attr != NULL; attr = attr1) {
        attr1 = attr->next;
        free(attr);
    }
}

/* XXX: free idents too */
void css_free_style_sheet(CSSStyleSheet *s)
{
    CSSStyleSheetEntry *e, *e1;
    CSSProperty *p, *p1;
    CSSSimpleSelector *ss, *ss1;

    for(e = s->first_entry; e != NULL; e = e1) {
        e1 = e->next;
        
        for(ss = e->sel.next; ss != NULL; ss = ss1) {
            ss1 = ss->next;
            free_selector(ss);
            free(ss);
        }
        free_selector(&e->sel);

        for(p = e->props; p != NULL; p = p1) {
            p1 = p->next;
            free(p);
        }
        free(e);
    }
    
    free(s);
}

/* XXX: use strings to have smaller parse code ? */
typedef struct {
    char *ptr;
} CSSBuffer;

static int bgetc1(CSSBuffer *b)
{
    int ch;

    ch = (unsigned char)*b->ptr;
    if (ch) {
        b->ptr++;
        return ch;
    } else {
        return EOF;
    }
}

static int bgetc(CSSBuffer *b)
{
    int ch;
 redo:
    ch = bgetc1(b);
    if (ch == '/') {
        ch = bgetc1(b);
        if (ch != '*') {
            if (ch != EOF)
                b->ptr--;
            return '/';
        }
        for(;;) {
            ch = bgetc1(b);
            if (ch != '*')
                continue;
            ch = bgetc1(b);
            if (ch == '/')
                break;
        }
        goto redo;
    } else {
        return ch;
    }
}

/* XXX: read_string and read_ident not exactly CSS2 conformant */
static void read_string(CSSBuffer *b, int *ch_ptr, char *ident, int ident_size)
{
    int ch, quote;
    char *q;

    quote = *ch_ptr;
    q = ident;
    for(;;) {
        ch = bgetc(b);
        if (ch == quote)
            break;
        if ((q - ident) < ident_size - 1)
            *q++ = ch;
    }
    *q = '\0';
    ch = bgetc(b);
    *ch_ptr = ch;    
}

static void read_ident(CSSBuffer *b, int *ch_ptr, char *ident, int ident_size)
{
    char *q;
    int c;

    c = *ch_ptr;
    q = ident;
    for(;;) {
        if (!((c >= 'A' && c <= 'Z') ||
              (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') ||
              c == '*' || c == '_'))
            break;
        if ((q - ident) < ident_size - 1)
            *q++ = c;
        c = bgetc(b);
    }
    *q = '\0';
    *ch_ptr = c;
}

static void bskip_spaces(CSSBuffer *b, int *ch_ptr)
{
    int c;

    c = *ch_ptr;
    while (css_is_space(c))
        c = bgetc(b);
    *ch_ptr = c;
}

static void add_attribute(CSSStyleSheetAttributeEntry ***last_attr,
                          CSSIdent attr, int op, const char *value)
{
    CSSStyleSheetAttributeEntry *ae;
    
    ae = malloc(sizeof(CSSStyleSheetAttributeEntry) + strlen(value));
    ae->attr = attr;
    ae->op = op;
    strcpy(ae->value, value);
    ae->next = NULL;
    **last_attr = ae;
    *last_attr = &ae->next;
}

/* add the tag in the hash table */
/* XXX: use ident hash table ? */
static CSSStyleSheetEntry *add_style_entry(CSSStyleSheet *s,
                                           CSSSimpleSelector *ss,
                                           int media)
{
    CSSStyleSheetEntry *e, **pp;
    
    /* add the style sheet entry */
    e = malloc(sizeof(CSSStyleSheetEntry));
    if (!e)
        return NULL;
    memset(e, 0, sizeof(*e));
    e->sel = *ss;
    e->media = media;
    
    /* add in entry list */
    *s->plast_entry = e;
    s->plast_entry = &e->next;
    e->next = NULL;
    /* add in tag hash table */
    pp = &s->tag_hash[css_hash_ident(e->sel.tag, CSS_TAG_HASH_SIZE)];
    while (*pp != NULL)
        pp = &(*pp)->hash_next;
    *pp = e;
    e->hash_next = NULL;
    return e;
}


/* copy a selector and its associated attributes */
static void dup_selector(CSSSimpleSelector *dest, CSSSimpleSelector *src)
{
    CSSStyleSheetAttributeEntry *attr, *first_attr, **plast_attr;

    first_attr = NULL;
    plast_attr = &first_attr;
    for(attr = src->attrs; attr != NULL; attr = attr->next)
        add_attribute(&plast_attr, attr->attr,
                      attr->op, attr->value);
    memcpy(dest, src, sizeof(CSSSimpleSelector));
    dest->attrs = first_attr;
}

/* merge style sheet 'a' in 's' */
void css_merge_style_sheet(CSSStyleSheet *s, CSSStyleSheet *a)
{
    CSSStyleSheetEntry *e, *e1;
    CSSProperty *p, *first_p, **plast_p;
    CSSSimpleSelector *ss, *ss1, ss2, **pss;

    for(e = a->first_entry; e != NULL; e = e->next) {
        /* add selector */
        dup_selector(&ss2, &e->sel);
        e1 = add_style_entry(s, &ss2, e->media);
        
        /* add selector operations */
        pss = &e1->sel.next;
        for(ss = e->sel.next; ss != NULL; ss = ss->next) {
            ss1 = malloc(sizeof(CSSSimpleSelector));
            dup_selector(ss1, ss);
            *pss = ss1;
            pss = &ss1->next;
        }

        /* add css properties */
        first_p = NULL;
        plast_p = &first_p;
        for(p = e->props; p != NULL; p = p->next)
            css_add_prop(&plast_p, p->property, &p->u);
        e1->props = first_p;
    }
}

static void beat(CSSBuffer *b, int *ch_ptr, const char *str)
{
    int ch;

    ch = *ch_ptr;
    while (*str) {
        if (ch == EOF || ch != *str)
            break;
        ch = bgetc(b);
        str++;
    }
    *ch_ptr = ch;
}

static void parse_simple_selector(CSSSimpleSelector *ss, CSSBuffer *b,
                                  int *ch_ptr)
{
    char value[1024];
    char tag[64];
    char tag_id[64];
    char attribute[64];
    int ch, pclass, val;
    CSSStyleSheetAttributeEntry *first_attr, **last_attr;

    ch = *ch_ptr;
    
    /* read the tag */
    first_attr = NULL;
    last_attr = &first_attr;
    tag[0] = '\0';
    tag_id[0] = '\0';
    pclass = 0;
    read_ident(b, &ch, tag, sizeof(tag));
    /* XXX: we convert it to lower, should do it only for HTML */
    css_strtolower(tag, sizeof(tag));

    /* read '.class', '[xxx]', ':pseudo-class' */
    for(;;) {
        bskip_spaces(b, &ch);
        if (ch == '.') {
            /* read the class and add it as an attribute */
            ch = bgetc(b);
            read_ident(b, &ch, value, sizeof(value));
            add_attribute(&last_attr, CSS_ID_class, CSS_ATTR_OP_EQUAL, value);
        } else if (ch == '#') {
            /* read the id */
            ch = bgetc(b);
            read_ident(b, &ch, tag_id, sizeof(tag_id));
        } else if (ch == '[') {
            /* read the attribute */
            int op;
            ch = bgetc(b);
            read_ident(b, &ch, attribute, sizeof(attribute));
            /* XXX: we convert it to lower, should do it only for HTML */
            css_strtolower(attribute, sizeof(attribute));

            switch(ch) {
            case '~':
                op = CSS_ATTR_OP_IN_LIST;
                ch = bgetc(b);
                goto get_value;
            case '=':
                op = CSS_ATTR_OP_EQUAL;
                goto get_value;
            case '|':
                op = CSS_ATTR_OP_IN_HLIST;
                ch = bgetc(b);
            get_value:
                ch = bgetc(b);
                if (ch == '\"' || ch == '\'') {
                    read_string(b, &ch, value, sizeof(value));
                } else {
                    read_ident(b, &ch, value, sizeof(value));
                }
                break;
            case ']':
                op = CSS_ATTR_OP_SET;
                value[0] = '\0';
                break;
            default:
                dprintf("op: incorrect char '%c'\n", ch);
                return; /* cannot do more */
            }
            if (ch == ']')
                ch = bgetc(b);
            add_attribute(&last_attr, css_new_ident(attribute), op, value);
        } else if (ch == ':') {
            ch = bgetc(b);
            read_ident(b, &ch, value, sizeof(value));
            val = css_get_enum(value, "first-child,link,visited,active,hover,focus,first-line,first-letter,before,after");
            if (val >= 0)
                pclass |= 1 << val;
        } else {
            break;
        }
    }
    memset(ss, 0, sizeof(CSSSimpleSelector));
    if (tag[0] == '\0') {
        ss->tag = CSS_ID_ALL;
    } else {
        ss->tag = css_new_ident(tag);
    }
    if (tag_id[0] != '\0') {
        /* XXX: not fully correct, but good enough for now */
        add_attribute(&last_attr, CSS_ID_id, CSS_ATTR_OP_EQUAL, value);
        /* we also add the id, just in case we use it in the futur */
        ss->tag_id = css_new_ident(tag_id);
    }
    ss->attrs = first_attr;
    ss->pclasses = pclass;

    *ch_ptr = ch;
}


void css_parse_style_sheet(CSSStyleSheet *s, const char *buffer)
{
    char value[1024];
    char tag[64];
    char tag_id[64];
    char *q;
    int ch, media, val, last_tree_op;
    CSSStyleSheetEntry *e, **first_eprops;
    CSSBuffer b1, *b = &b1;
    CSSSimpleSelector ss2, *ss = &ss2, *last_ss, *ss1;
    
    b->ptr = (char *)buffer;

    ch = bgetc(b);
    media = CSS_MEDIA_ALL;
    for(;;) {
    redo:
        first_eprops = s->plast_entry;
        bskip_spaces(b, &ch);
        if (ch == EOF)
            break;
        /* eat inserted HTML comments for compatible STYLE tag parsing */
        if (ch == '<') {
            beat(b, &ch, "<!--");
            goto redo;
        } else if (ch == '-') {
            beat(b, &ch, "-->");
            goto redo;
        }

        /* handle '@media { ... }' */
        if (ch == '@') {
            ch = bgetc(b);
            read_ident(b, &ch, tag, sizeof(tag));
            switch(css_get_enum(tag, "media,page")) {
            case 0:
                /* @media */
                media = 0;
                for(;;) {
                    bskip_spaces(b, &ch);
                    read_ident(b, &ch, tag, sizeof(tag));
                    val = css_get_enum(tag, "tty,screen,print,tv,speech,all");
                    if (val < 0 || val == 5) 
                        media = CSS_MEDIA_ALL;
                    else
                        media |= (1 << val);
                    bskip_spaces(b, &ch);
                    if (ch == ',') {
                        ch = bgetc(b);
                    } else if (ch == '{' || ch == EOF) {
                        ch = bgetc(b);
                        break;
                    }
                }
                goto redo;
            case 1:
                /* @page */
                bskip_spaces(b, &ch);
                if (ch != '{') {
                    read_ident(b, &ch, tag_id, sizeof(tag_id));
                    bskip_spaces(b, &ch);
                }
                memset(ss, 0, sizeof(CSSSimpleSelector));
                ss->tag = css_new_ident("@page");
                if (tag_id[0] != '\0')
                    ss->tag_id = css_new_ident(tag_id);
                add_style_entry(s, ss, media);
                goto parse_props;
            }
        } else if (ch == '}') {
            /* XXX: end of media, should unstack */
            ch = bgetc(b);
            goto redo;
        }
                
        /* parse a selector list */
        for(;;) {
            /* parse simple selectors with operations */
            last_ss = NULL;
            last_tree_op = CSS_TREE_OP_NONE;
            for(;;) {
                int tree_op;
                bskip_spaces(b, &ch);
                parse_simple_selector(ss, b, &ch);
                bskip_spaces(b, &ch);
                ss->tree_op = last_tree_op;
                ss->next = last_ss;
                if (ch == '+') {
                    tree_op = CSS_TREE_OP_PRECEEDED;
                    ch = bgetc(b);
                    goto add_tree;
                } else if (ch == '>') {
                    tree_op = CSS_TREE_OP_CHILD;
                    ch = bgetc(b);
                    goto add_tree;
                } else if (isalpha(ch)) {
                    tree_op = CSS_TREE_OP_DESCENDANT;
                add_tree:
                    ss1 = malloc(sizeof(CSSSimpleSelector));
                    if (ss1) {
                        memcpy(ss1, ss, sizeof(CSSSimpleSelector));
                        last_ss = ss1;
                    }
                    last_tree_op = tree_op;
                } else {
                    /* other char: exit */
                    break;
                }
            }
            add_style_entry(s, ss, media);

            /* get next selector, if present */
            if (ch != ',')
                break;
            ch = bgetc(b);
        }
    parse_props:
        /* expect start of properties */
        if (ch != '{')
            break;
        ch = bgetc(b);

        q = value;
        while (ch != '}' && ch != EOF) {
            if ((q - value) < sizeof(value) - 1)
                *q++ = ch;
            ch = bgetc(b);
        }
        *q = '\0';
        
        if (ch == '}')
            ch = bgetc(b);

        /* the properties are extracted, now add them to each tag */
        /* XXX: should locate entries first, then add, to avoid adding
           duplicate entries */
        /* XXX: should put font properties first to avoid em/ex units
           problems, but it would still not be sufficient. */
        e = *first_eprops;
        while (e != NULL) {
            CSSProperty *props;
            props = css_parse_properties(value);
            e->props = props;
            e = e->next;
        }
    }
#ifdef DEBUG
    css_dump_style_sheet(s);
#endif
}

#ifdef DEBUG
static void dump_selector(CSSSimpleSelector *ss)
{
    CSSStyleSheetAttributeEntry *ae;

    switch(ss->tree_op) {
    case CSS_TREE_OP_DESCENDANT:
        dump_selector(ss->next);
        printf(" ");
        break;
    case CSS_TREE_OP_CHILD:
        dump_selector(ss->next);
        printf(" > ");
        break;
    case CSS_TREE_OP_PRECEEDED:
        dump_selector(ss->next);
        printf(" + ");
        break;
    default:
        break;
    }

    printf("%s", css_ident_str(ss->tag));
    if (ss->pclasses & CSS_PCLASS_FIRST_CHILD)
        printf(":first-child");

    if (ss->tag_id)
        printf("#%s", css_ident_str(ss->tag_id));
    ae = ss->attrs;
    while (ae != NULL) {
        printf("[%s", css_ident_str(ae->attr));
        switch(ae->op) {
        case CSS_ATTR_OP_EQUAL:
            printf("=%s", ae->value);
            break;
        case CSS_ATTR_OP_IN_LIST:
            printf("~=%s", ae->value);
                break;
        case CSS_ATTR_OP_IN_HLIST:
            printf("|=%s", ae->value);
            break;
        }
        printf("]");
        ae = ae->next;
    }
}

void css_dump_style_sheet(CSSStyleSheet *s)
{
    CSSStyleSheetEntry *e;

    printf("<STYLE type=\"text/css\">\n");
    e = s->first_entry;
    while (e != NULL) {

        dump_selector(&e->sel);
        printf(" { ");
        css_dump_properties(e->props);
        printf("}\n");
        e = e->next;
    }
    printf("</STYLE>\n");
}
#endif

/*************************************************/

/* entities definition */
typedef struct {
    const char *name;
    int val;
} XMLEntity;

#define ENTITY(name, value) { #name, value },

const XMLEntity html_entities[] = {
#include "htmlent.h"
    { NULL, 0 },
};

/* return -1 if not found */
int find_entity(const char *str)
{
    const char *name;
    const XMLEntity *e;
    int code;

    if (str[0] == '#') {
        code = strtol(str + 1, NULL, 10);
        if (code <= 0)
            return -1;
        return code;
    }

    e = html_entities;
    for(;;) {
        name = e->name;
        if (!name)
            break;
        if (!strcmp(str, name))
            return e->val;
        e++;
    }
    return -1;
}

const char *find_entity_str(int code)
{
    const XMLEntity *e;
    e = html_entities;
    for(;;) {
        if (!e->name)
            break;
        if (e->val == code)
            return e->name;
        e++;
    }
    return NULL;
}

/***********************************************************/
/* XML parser */

enum XMLParseState {
    XML_STATE_ERROR,
    XML_STATE_TEXT,
    XML_STATE_TAG,
    XML_STATE_COMMENT,
    XML_STATE_COMMENT1,
    XML_STATE_COMMENT2,
    XML_STATE_STYLE,
    XML_STATE_SCRIPT,
};

struct XMLState {
    CSSBox *root_box;
    CSSBox *box;
    int is_html;
    CSSStyleSheet *style_sheet; /* if non NULL, all style sheets are
                                   add to that */
    enum XMLParseState state;
    int line_num;
    char *buf_ptr;
    char buf[4096];
    CSSAbortFunc *abort_func; 
    void *abort_opaque;
};

/* start xml parsing */

XMLState *xml_begin(CSSStyleSheet *style_sheet, int flags,
                    CSSAbortFunc *abort_func, void *abort_opaque)
{
    XMLState *s;
    
    s = malloc(sizeof(XMLState));
    if (!s)
        return NULL;
    memset(s, 0, sizeof(*s));
    s->is_html = flags & XML_HTML;
    s->state = XML_STATE_TEXT;
    s->box = NULL;
    s->style_sheet = style_sheet;
    s->buf_ptr = s->buf;
    s->line_num = 1;
    s->abort_func = abort_func;
    s->abort_opaque = abort_opaque;
    return s;
}

static const char *css_attr_str(CSSBox *box, CSSIdent attr_id)
{
    CSSAttribute *attr;

    attr = box->attrs;
    while (attr != NULL) {
        if (attr->attr == attr_id)
            return attr->value;
        attr = attr->next;
    }
    return NULL;
}

static const char *css_attr_strlower(CSSBox *box, CSSIdent attr_id)
{
    static char buf[200];
    const char *value;
    value = css_attr_str(box, attr_id);
    if (!value)
        return NULL;
    pstrcpy(buf, sizeof(buf), value);
    css_strtolower(buf, sizeof(buf));
    return buf;
}
    

static int css_attr_int(CSSBox *box, CSSIdent attr_id, int def_val)
{
    const char *str, *p;
    int val;
    str = css_attr_str(box, attr_id);
    if (!str)
        return def_val;
    val = strtol(str, (char **)&p, 10);
    if (p == str)
        return def_val;
    return val;
}

#define DEFAULT_IMG_WIDTH  32
#define DEFAULT_IMG_HEIGHT 32

static void html_eval_tag(CSSBox *box)
{
    const char *value;
    CSSProperty *first_prop, **last_prop;
    int width, height, color, val;
    CSSPropertyValue arg;

    first_prop = NULL;
    last_prop = &first_prop;
    switch(box->tag) {
    case CSS_ID_img:
        /* set special content */
        box->content_type = CSS_CONTENT_TYPE_IMAGE;
        width = css_attr_int(box, CSS_ID_width, 0);
        if (width <= 0)
            width = DEFAULT_IMG_WIDTH;
        height = css_attr_int(box, CSS_ID_height, 0);
        if (height <= 0)
            height = DEFAULT_IMG_HEIGHT;

        arg.length.val = width;
        arg.length.unit = CSS_UNIT_PIXEL;
        css_add_prop(&last_prop, CSS_width, &arg);

        arg.length.val = height;
        arg.length.unit = CSS_UNIT_PIXEL;
        css_add_prop(&last_prop, CSS_height, &arg);

        /* floating images */
        value = css_attr_strlower(box, CSS_ID_align);
        if (value) {
            val = css_get_enum(value, "left,right");
            if (val >= 0) {
                arg.length.val = val + CSS_FLOAT_LEFT;
                arg.length.unit = CSS_UNIT_NONE;
                css_add_prop(&last_prop, CSS_float, &arg);
            }
        }
        break;
    case CSS_ID_body:
        value = css_attr_str(box, CSS_ID_text);
        if (value && !css_get_color(&color, value)) {
            arg.length.val = color;
            arg.length.unit = CSS_UNIT_NONE;
            css_add_prop(&last_prop, CSS_color, &arg);
        }
        break;
    case CSS_ID_font:
        value = css_attr_str(box, CSS_ID_color);
        if (value && !css_get_color(&color, value)) {
            arg.length.val = color;
            arg.length.unit = CSS_UNIT_NONE;
            css_add_prop(&last_prop, CSS_color, &arg);
        }
        break;
    default:
        break;
    }

    /* generic attributes */
    value = css_attr_str(box, CSS_ID_bgcolor);
    if (value && !css_get_color(&color, value)) {
        arg.length.val = color;
        arg.length.unit = CSS_UNIT_NONE;
        css_add_prop(&last_prop, CSS_background_color, &arg);
    }
    value = css_attr_strlower(box, CSS_ID_align);
    if (value) {
        val = css_get_enum(value, "left,right,center");
        if (val >= 0) {
            arg.length.val = val;
            arg.length.unit = CSS_UNIT_NONE;
            css_add_prop(&last_prop, CSS_text_align, &arg);
        }
    }

    /* XXX: add other common tags/attributes */
    value = css_attr_str(box, CSS_ID_style);
    if (value) {
        *last_prop = css_parse_properties(value);
    }
    box->properties = first_prop;
}

static void xml_error(XMLState *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    html_error(s->line_num, fmt, ap);
    va_end(ap);
}

/* XXX: avoid using strings in tag_closed and generalize */
typedef struct {
    CSSIdent tag;    /* tag to handle */
    const char *tag_closed;  /* all the following tags can be closed
                                automatically */
} HTMLClosedTags;

static const HTMLClosedTags html_closed_tags[] = {
    { CSS_ID_li, "li,b,i,em,s,u,strike,strong,a" },
    { CSS_ID_td, "td,th,b,i,em,s,u,strike,strong,a,li" },
    { CSS_ID_th, "td,th,b,i,em,s,u,strike,strong,a,li" },
    { CSS_ID_tr, "tr,td,th,b,i,em,s,u,strike,strong,a,li" },
    { CSS_ID_dt, "dd,b,i,em,s,u,strike,strong,a" },
    { CSS_ID_dd, "dt,b,i,em,s,u,strike,strong,a" },
    { CSS_ID_b, "i,em,s,u,strike,strong" },
    { CSS_ID_table, "font" },
    { CSS_ID_NIL, NULL },
};

static int parse_tag(XMLState *s, const char *buf)
{
    char tag[256], *q, len, eot;
    char attr_name[256];
    char value[2048];
    const char *p;
    CSSIdent css_tag;
    CSSBox *box, *box1;
    CSSAttribute *first_attr, **pattr, *attr;

    p = buf;
    
    /* ignore XML commands */
    if (p[0] == '!' || p[0] == '?')
        return XML_STATE_TEXT;

    /* end of tag check */
    eot = 0;
    if (*p == '/') {
        p++;
        eot = 1;
    }

    /* parse the tag name */
    get_str(&p, tag, sizeof(tag), " \t\n\r/");
    if (s->is_html)
        css_strtolower(tag, sizeof(tag));
    css_tag = css_new_ident(tag);
    
    if (s->is_html) {
        if (css_tag == CSS_ID_style)
            return XML_STATE_STYLE;
        if (css_tag == CSS_ID_script)
            return XML_STATE_SCRIPT;
    }

    if (eot)
        goto end_of_tag;

    /* parse attributes */
    first_attr = NULL;
    pattr = &first_attr;
    for(;;) {
        skip_spaces(&p);
        if (*p == '\0' || *p == '/')
            break;
        get_str(&p, attr_name, sizeof(attr_name), " \t\n\r=/");
        if (s->is_html)
            css_strtolower(attr_name, sizeof(attr_name));
        skip_spaces(&p);
        if (*p == '=') {
            int och;
            p++;
            skip_spaces(&p);
            och = *p;
            /* in html, we can put non string values */
            if (och != '\'' && och != '\"') {
                if (!s->is_html)
                    return -1;
                get_str(&p, value, sizeof(value), " \t\n\r/<>");
            } else {
                p++;
                q = value;
                /* XXX: parse entities */
                while (*p != och && *p != '\0' && *p != '<') {
                    if ((q - value) < sizeof(value) - 1) 
                        *q++ = *p;
                    p++;
                }
                *q = '\0';
                if (*p != och) {
                    xml_error(s, "malformed string in attribute '%s'", attr_name);
                    return -1;
                }
                p++;
            }
        } else {
            value[0] = '\0';
        }
        attr = malloc(sizeof(CSSAttribute) + strlen(value));
        attr->attr = css_new_ident(attr_name);
        attr->next = NULL;
        strcpy(attr->value, value);
        *pattr = attr;
        pattr = &attr->next;
    }

    /* close some tags (correct HTML mistakes) */
    if (s->is_html) {
        CSSBox *box1;
        const HTMLClosedTags *ct;
        ct = html_closed_tags;
        for(;;) {
            if (!ct->tag)
                break;
            if (css_tag == ct->tag) {
                box1 = s->box;
                while (box1 != NULL &&
                       css_get_enum(css_ident_str(box1->tag), ct->tag_closed) >= 0) {
                    box1 = box1->parent;
                }
                if (box1) {
                    s->box = box1;
                }
                break;
            }
            ct++;
        }
    }
    
    /* create the new box and add it */
    box = css_new_box(css_tag, NULL);
    box->attrs = first_attr;
    if (!s->box) {
        s->root_box = box;
    } else {
        css_make_child_box(s->box);
        css_add_box(s->box, box);
    }
    s->box = box;

    len = strlen(buf);
    /* end of tag. If html, check also some common mistakes. FORM is
       considered as self closing to avoid any content problems */
    if ((len > 0 && buf[len - 1] == '/') ||
        (s->is_html && (css_tag == CSS_ID_br ||
                        css_tag == CSS_ID_hr ||
                        css_tag == CSS_ID_meta ||
                        css_tag == CSS_ID_link ||
                        css_tag == CSS_ID_form ||
                        css_tag == CSS_ID_base ||
                        css_tag == CSS_ID_input ||
                        css_tag == CSS_ID_img))) {
    end_of_tag:
        if (s->box) {
            if (s->is_html) {
                html_eval_tag(s->box);
            }
            box1 = s->box;
            if (s->is_html) {
                /* close all non matching tags */
                while (box1 != NULL && box1->tag != css_tag)
                    box1 = box1->parent;
                if (!box1) {
                    if (strcmp(tag, "FORM") != 0)
                        xml_error(s, "unmatched closing tag </%s>", 
                                  css_ident_str(css_tag));
                } else {
                    s->box = box1->parent;
                }
            } else {
                if (box1->tag != css_tag) {
                    xml_error(s, "unmatched closing tag </%s> for <%s>",
                              css_ident_str(css_tag), css_ident_str(box1->tag));
                } else {
                    s->box = box1->parent;
                }
            }
        }
    }
    return XML_STATE_TEXT;
}

static void flush_text(XMLState *s)
{
    CSSBox *box, *box1;
    
    *s->buf_ptr = '\0';
    s->buf_ptr = s->buf;

    box = s->box;
    /* if no current box, discard */
    if (!box)
        return;

    if (s->buf[0] == '\0')
        return;

    css_make_child_box(box);

    if (box->u.child.first != NULL) {
        /* non empty box: we add an anonymous box */
        box1 = css_new_box(CSS_ID_NIL, NULL);
        css_add_box(box, box1);
    } else {
        box1 = box;
    }
    css_set_text_string(box1, s->buf);
}

static void flush_text_buffer(XMLState *s, int offset0, int offset1)
{
    CSSBox *box, *box1;
    
    box = s->box;
    /* if no current box, discard */
    if (!box)
        return;

    if (offset0 >= offset1)
        return;

    css_make_child_box(box);

    if (box->u.child.first != NULL) {
        /* non empty box: we add an anonymous box */
        box1 = css_new_box(CSS_ID_NIL, NULL);
        css_add_box(box, box1);
    } else {
        box1 = box;
    }
    css_set_text_buffer(box1, offset0, offset1, 1);
}

static int xml_tagcmp(const char *s1, const char *s2)
{
    int d;
    while (*s2) {
        d = *s2 - toupper(*s1);
        if (d)
            return d;
        s2++;
        s1++;
    }
    return 0;
}

static int xml_parse_internal(XMLState *s, char *buf, 
                              EditBuffer *b, int offset_start, int offset_end)
{
    int ch, offset, offset0, text_offset_start, ret;

    offset = offset_start;
    offset0 = 0; /* not used */
    text_offset_start = 0; /* not used */
    for(;;) {
        /* XXX: unicode ? */
        if (buf) {
            ch = *buf++;
            if (ch == '\0')
                break;
        } else {
            if (offset >= offset_end)
                break;
            offset0 = offset;
            ch = eb_nextc(b, offset, &offset);
        }
        /* increment line number to signal errors */
        if (ch == '\n') {
            /* well, not opaque, but we test abort here */
            if (s->abort_func(s->abort_opaque))
                return -1;
            s->line_num++;
        }

        switch(s->state) {
        case XML_STATE_ERROR:
        xml_error:
            return -1;

        case XML_STATE_TAG:
            if (ch == '>') {
                *s->buf_ptr = '\0';
                ret = parse_tag(s, s->buf);
                switch(ret) {
                case XML_STATE_TEXT:
                xml_text:
                    s->state = XML_STATE_TEXT;
                    s->buf_ptr = s->buf;
                    text_offset_start = offset;
                    break;
                case XML_STATE_STYLE:
                    s->buf_ptr = s->buf;
                    s->state = XML_STATE_STYLE;
                    break;
                case XML_STATE_SCRIPT:
                    s->buf_ptr = s->buf;
                    s->state = XML_STATE_SCRIPT;
                    break;
                default:
                    s->state = XML_STATE_ERROR;
                    goto xml_error;
                }
            } else {
                if (s->buf_ptr < s->buf + sizeof(s->buf) - 1) {
                    *s->buf_ptr++ = ch;
                    /* test comment */
                    if ((s->buf_ptr - s->buf) == 3 &&
                        s->buf[0] == '!' &&
                        s->buf[1] == '-' &&
                        s->buf[2] == '-') {
                        s->state = XML_STATE_COMMENT;
                    }
                }
            }
            break;
        case XML_STATE_TEXT:
            if (ch == '<') {
                /* XXX: not strictly correct with comments : should
                   not flush if comment */
                if (buf)
                    flush_text(s);
                else
                    flush_text_buffer(s, text_offset_start, offset0);
                s->state = XML_STATE_TAG;
            } else {
                if (buf) {
                    if (s->buf_ptr >= s->buf + sizeof(s->buf) - 2) {
                        flush_text(s);
                    }
                    *s->buf_ptr++ = ch;
                }
            }
            break;
        case XML_STATE_COMMENT:
            if (ch == '-')
                s->state = XML_STATE_COMMENT1;
            break;
        case XML_STATE_COMMENT1:
            if (ch == '-')
                s->state = XML_STATE_COMMENT2;
            else
                s->state = XML_STATE_COMMENT;
            break;
        case XML_STATE_COMMENT2:
            if (ch == '>') {
                goto xml_text;
            } else if (ch != '-') {
                s->state = XML_STATE_COMMENT;
            }
            break;
        case XML_STATE_STYLE:
            {
                int len, taglen = 8;
                
                len = s->buf_ptr - s->buf;
                if (len < sizeof(s->buf) - 1) {
                    *s->buf_ptr++ = ch;
                    len++;
                } else {
                    s->state = XML_STATE_ERROR;
                    goto xml_error;
                }
                if (len >= taglen && 
                    !xml_tagcmp(s->buf_ptr - taglen, "</STYLE>")) {
                    s->buf_ptr[-taglen] = '\0';
                    if (s->style_sheet) {
                        css_parse_style_sheet(s->style_sheet, s->buf);
                    }
                    goto xml_text;
                }
            }
            break;
        case XML_STATE_SCRIPT:
            {
                int len, taglen = 9;
                len = s->buf_ptr - s->buf;
                if (len < sizeof(s->buf) - 1) {
                    *s->buf_ptr++ = ch;
                    len++;
                } else {
                    s->state = XML_STATE_ERROR;
                    goto xml_error;
                }
                if (len >= taglen && 
                    !xml_tagcmp(s->buf_ptr - taglen, "</SCRIPT>")) {
                    s->buf_ptr[-taglen] = '\0';
                    /* XXX: handle script */
                    goto xml_text;
                }
            }
            break;
        }
    }
    return 0;
}

int xml_parse(XMLState *s, char *buf)
{
    return xml_parse_internal(s, buf, NULL, 0, 0);
}


CSSBox *xml_end(XMLState *s)
{
    CSSBox *root_box;

    root_box = s->root_box;
    free(s);
    return root_box;
}

/* XML in edit buffer parsing */
CSSBox *xml_parse_buffer(EditBuffer *b, int offset_start, int offset_end, 
                         CSSStyleSheet *style_sheet, int flags,
                         CSSAbortFunc *abort_func, void *abort_opaque)
{
    XMLState *s;
    CSSBox *box;
    int ret;

    s = xml_begin(style_sheet, flags, abort_func, abort_opaque);
    ret = xml_parse_internal(s, NULL, b, offset_start, offset_end);
    box = xml_end(s);
    if (ret) {
        css_delete_box(box);
        box = NULL;
    }
    return box;
}

