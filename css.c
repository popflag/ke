/*
 * CSS core for qemacs.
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

#define CSSDEF(str, ident, inherited, type) \
  { str, (int)&((CSSState *)0)->ident, inherited, type },

const CSSPropertyDef css_properties[NB_PROPERTIES] = {
    CSSDEF("display\0inline,block,table,table-row,table-row-group,table-header-group,table-footer-group,table-column,table-column-group,table-cell,table-caption,none", 
           display, 0, CSS_TYPE_ENUM)
    CSSDEF("color", color, 1, CSS_TYPE_COLOR)
    CSSDEF("background-color", bgcolor, 0, CSS_TYPE_COLOR)
    CSSDEF("white-space\0normal,pre,nowrap,prewrap", 
           white_space, 1, CSS_TYPE_ENUM)
    CSSDEF("direction\0ltr,rtl", direction, 1, CSS_TYPE_ENUM)
    CSSDEF("float\0none,left,right", block_float, 0, CSS_TYPE_ENUM)
    CSSDEF("font-family", font_family, 1, CSS_TYPE_FONT_FAMILY)
    CSSDEF("font-style\0normal,italic,oblique", font_style, 1, CSS_TYPE_ENUM)
    CSSDEF("font-weight\0normal,bold,bolder,lighter", font_weight, 1, CSS_TYPE_ENUM)
    CSSDEF("font-size", font_size, 1, CSS_TYPE_LENGTH)
    CSSDEF("text-decoration\0none,underline", text_decoration, 1, CSS_TYPE_ENUM)
    CSSDEF("text-align\0left,right,center,justify", text_align, 1, CSS_TYPE_ENUM)
    CSSDEF("width", width, 0, CSS_TYPE_LENGTH | CSS_TYPE_AUTO)
    CSSDEF("height", height, 0, CSS_TYPE_LENGTH | CSS_TYPE_AUTO)
    CSSDEF("unicode-bidi\0normal,embed,override", unicode_bidi, 0, CSS_TYPE_ENUM)

    CSSDEF("border-width", border, 0, CSS_TYPE_LENGTH | CSS_TYPE_FOUR)
    CSSDEF("border-left-width", border.x1, 0, CSS_TYPE_LENGTH)
    CSSDEF("border-top-width", border.y1, 0, CSS_TYPE_LENGTH)
    CSSDEF("border-right-width", border.x2, 0, CSS_TYPE_LENGTH)
    CSSDEF("border-bottom-width", border.y2, 0, CSS_TYPE_LENGTH)

    CSSDEF("border-color", border_colors, 0, CSS_TYPE_COLOR | CSS_TYPE_FOUR)
    CSSDEF("border-left-color", border_colors[0], 0, CSS_TYPE_COLOR)
    CSSDEF("border-top-color", border_colors[1], 0, CSS_TYPE_COLOR)
    CSSDEF("border-right-color", border_colors[2], 0, CSS_TYPE_COLOR)
    CSSDEF("border-bottom-color", border_colors[3], 0, CSS_TYPE_COLOR)

    CSSDEF("border-style", border_styles, 0, CSS_TYPE_BORDER_STYLE | CSS_TYPE_FOUR)
    CSSDEF("border-left-style", border_styles[0], 0, CSS_TYPE_BORDER_STYLE)
    CSSDEF("border-top-style", border_styles[1], 0, CSS_TYPE_BORDER_STYLE)
    CSSDEF("border-right-style", border_styles[2], 0, CSS_TYPE_BORDER_STYLE)
    CSSDEF("border-bottom-style", border_styles[3], 0, CSS_TYPE_BORDER_STYLE)

    CSSDEF("border", border, 0, CSS_TYPE_BORDER_ALL | CSS_TYPE_FOUR)
    CSSDEF("border-left", border, 0, CSS_TYPE_BORDER_ALL)
    CSSDEF("border-top", border, 0, CSS_TYPE_BORDER_ALL)
    CSSDEF("border-right", border, 0, CSS_TYPE_BORDER_ALL)
    CSSDEF("border-bottom", border, 0, CSS_TYPE_BORDER_ALL)

    CSSDEF("padding", padding, 0, CSS_TYPE_LENGTH | CSS_TYPE_FOUR)
    CSSDEF("padding-left", padding.x1, 0, CSS_TYPE_LENGTH)
    CSSDEF("padding-top", padding.y1, 0, CSS_TYPE_LENGTH)
    CSSDEF("padding-right", padding.x2, 0, CSS_TYPE_LENGTH)
    CSSDEF("padding-bottom", padding.y2, 0, CSS_TYPE_LENGTH)
    
    CSSDEF("margin", margin, 0, CSS_TYPE_LENGTH | CSS_TYPE_FOUR)
    CSSDEF("margin-left", margin.x1, 0, CSS_TYPE_LENGTH)
    CSSDEF("margin-top", margin.y1, 0, CSS_TYPE_LENGTH)
    CSSDEF("margin-right", margin.x2, 0, CSS_TYPE_LENGTH)
    CSSDEF("margin-bottom", margin.y2, 0, CSS_TYPE_LENGTH)
    CSSDEF("clear\0none,left,right,both", clear, 0, CSS_TYPE_ENUM)
    CSSDEF("overflow\0visible,hidden", overflow, 0, CSS_TYPE_ENUM)
    CSSDEF("visibility\0visible,hidden", visibility, 0, CSS_TYPE_ENUM)
    CSSDEF("table-layout\0auto,fixed", table_layout, 0, CSS_TYPE_ENUM)
    CSSDEF("vertical-align\0baseline,sub,super,top,text-top,middle,bottom,text-bottom", vertical_align, 0, CSS_TYPE_ENUM)
    CSSDEF("border-collapse\0collapse,separate", border_collapse, 1, CSS_TYPE_ENUM)
    CSSDEF("border-spacing", border_spacing_horizontal, 1, CSS_TYPE_LENGTH | CSS_TYPE_TWO)
    CSSDEF("border-spacing-horizontal", border_spacing_horizontal, 1, CSS_TYPE_LENGTH)
    CSSDEF("border-spacing-vertical", border_spacing_vertical, 1, CSS_TYPE_LENGTH)
    /* XXX: missing types */
    CSSDEF("line-height", line_height, 1, CSS_TYPE_LENGTH | CSS_TYPE_AUTO)
    CSSDEF("position\0static,relative,absolute,fixed", position, 0, CSS_TYPE_ENUM)
    CSSDEF("content", content, 0, CSS_TYPE_STRING)
};

/*************************************************/

/* the following will be moved to other files */

/* XXX: use unicode */
typedef int (*NextCharFunc)(EditBuffer *b, unsigned long *offset);

int eb_nextc1(EditBuffer *b, unsigned long *offset_ptr)
{
    unsigned long offset1;
    int ch, ch1;
    char name[16], *q;

    ch = eb_nextc(b, *offset_ptr, (int *)offset_ptr);
    if (ch == '&') {
        /* read entity */
        offset1 = *offset_ptr;
        q = name;
        for(;;) {
            ch1 = eb_nextc(b, *offset_ptr, (int *)offset_ptr);
            if (ch1 == '\n' || ch1 == ';')
                break;
            *q++ = ch1;
            if (q >= name + sizeof(name) - 1)
                break;
        }
        *q = '\0';
        ch1 = find_entity(name);
        if (ch1 >= 0) {
            ch = ch1;
        } else {
            /* entity not found: roll back */
            *offset_ptr = offset1;
        }
    }
    return ch;
}

int str_nextc(EditBuffer *b, unsigned long *offset_ptr)
{
    const unsigned char *ptr, *ptr1;
    int ch, ch1;
    char name[16], *q;

    ptr = *(const unsigned char **)offset_ptr;
    ch = *ptr++;
    if (ch == '&') {
        /* read entity */
        ptr1 = ptr;
        q = name;
        for(;;) {
            ch1 = *ptr++;
            if (ch1 == '\0')
                break;
            ptr++;
            if (ch1 == ';')
                break;
            *q++ = ch1;
            if (q >= name + sizeof(name) - 1)
                break;
        }
        *q = '\0';
        ch1 = find_entity(name);
        if (ch1 >= 0) {
            ch = ch1;
        } else {
            ptr = ptr1;
        }
    }
    *(const unsigned char **)offset_ptr = ptr;
    return ch;
}

static NextCharFunc get_nextc(CSSBox *box)
{
    switch(box->content_type) {
    case CSS_CONTENT_TYPE_STRING:
        return str_nextc;
    case CSS_CONTENT_TYPE_BUFFER:
        return eb_nextc1;
    default:
        assert(1);
        return NULL;
    }
}

/***********************************************************/
/* CSS identifier manager */

#define CSS_IDENT_HASH_SIZE 521
#define CSS_IDENT_INCR     128

static CSSIdentEntry *hash_ident[CSS_IDENT_HASH_SIZE];
static CSSIdentEntry **table_ident;
static int table_ident_nb, table_ident_allocated;

const char css_idents[] = 
"\0"
"*\0"
#define CSSID(id) #id "\0"
#include "cssid.h"
#undef CSSID
"\1";

static unsigned int hash_str(const char *str, unsigned int hash_size)
{
    unsigned int h, ch;
    h = 1;
    while (*str) {
        ch = *(unsigned char *)str++;
        h = ((h << 8) + ch) % hash_size;
    }
    return h;
}

const char *css_ident_str(CSSIdent id)
{
    return table_ident[id]->str;
}

CSSIdent css_new_ident(const char *str)
{
    CSSIdentEntry **pp, *p;
    int n;

    pp = &hash_ident[hash_str(str, CSS_IDENT_HASH_SIZE)];
    p = *pp;
    while (p != NULL) {
        if (!strcmp(str, p->str)) {
            return p->id;
        }
        p = p->hash_next;
    }
    p = malloc(sizeof(CSSIdentEntry) + strlen(str));
    if (!p)
        return CSS_ID_NIL;
    p->id = table_ident_nb;
    strcpy(p->str, str);
    p->hash_next = *pp;
    *pp = p;

    /* put ident in table */
    if (table_ident_nb == table_ident_allocated) {
        n = table_ident_allocated + CSS_IDENT_INCR;
        pp = realloc(table_ident, n * sizeof(CSSIdentEntry *));
        if (!pp) {
            free(p);
            return CSS_ID_NIL;
        }
        table_ident = pp;
        table_ident_allocated = n;
    }
    table_ident[table_ident_nb++] = p;

    return p->id;
}

static void css_init_idents(void)
{
    const char *p, *r;
    char buf[64];

    if (table_ident_nb != 0)
        return;
    
    for(p = css_idents; *p != '\1'; p = r + 1) {
        r = p;
        while (*r)
            r++;
        memcpy(buf, p, r - p);
        buf[r - p] = '\0';
        css_new_ident(buf);
    }
}

/****************************************************/

static QEFont *css_select_font(QEditScreen *screen, CSSState *props);

static void css_eval_property(CSSContext *s,
                              CSSState *state, 
                              CSSProperty *p, 
                              CSSState *state_parent)
{
    int *ptr, val;
    const CSSPropertyDef *def;

    if (p->property >= NB_PROPERTIES) {
        dprintf("css_eval: invalid property: %d\n", p->property);
        return;
    }
    def = &css_properties[p->property];
    ptr = (int *)((char *)state + def->struct_offset);
    if (p->u.length.val == CSS_INHERIT) {
        *ptr = *(int *)((char *)state_parent + def->struct_offset);
    } else if ((def->type & CSS_TYPE_MASK) == CSS_TYPE_STRING) {
        *(char **)ptr = p->u.str;
    } else {
        switch(p->u.length.unit) {
        case CSS_UNIT_NONE:
            *ptr = p->u.length.val;
            break;
        case CSS_UNIT_PIXEL:
            /* convert from px to display pixels */
            *ptr = (p->u.length.val * s->px_size) >> CSS_LENGTH_FRAC_BITS;
            break;
        case CSS_UNIT_IN:
            /* convert from inches to display pixels */
            *ptr = (p->u.length.val * s->dots_per_inch) >> CSS_LENGTH_FRAC_BITS;
            break;
        case CSS_UNIT_PERCENT:
            val = *(int *)((char *)state_parent + def->struct_offset);
            *ptr = (p->u.length.val * val) >> CSS_LENGTH_FRAC_BITS;
            break;
        case CSS_UNIT_EX:
            /* currently, we do not use the font metrics */
            val = (state->font_size * CSS_EX_SCALE) >> 
                CSS_LENGTH_FRAC_BITS;
            *ptr = (p->u.length.val * val) >> CSS_LENGTH_FRAC_BITS;
            break;
        case CSS_UNIT_EM:
            /* special case for font size : inherit from parent */
            if (p->property == CSS_font_size)
                val = state_parent->font_size;
            else
                val = state->font_size;
            *ptr = (p->u.length.val * val) >> CSS_LENGTH_FRAC_BITS;
            break;
        }
    }
}

static inline int attribute_match(CSSStyleSheetAttributeEntry *e,
                                  CSSAttribute *a)
{
    CSSIdent attr;
    int op;

    /* no match possible if no attribute */
    if (!a)
        return 0;
    attr = e->attr;
    op = e->op;
    do {
        if (attr == a->attr) {
            switch(op) {
            case CSS_ATTR_OP_SET:
                return 1;
            case CSS_ATTR_OP_EQUAL:
                if (!strcmp(e->value, a->value))
                    return 1;
                break;
            case CSS_ATTR_OP_IN_LIST:
            case CSS_ATTR_OP_IN_HLIST:
                /* XXX: todo */
                break;
            }
        }
        a = a->next;
    } while (a != NULL);
    return 0;
}

/* return true if (box,pelement) matches simple selector ss (may
   recurse) */
/* XXX: exclude anonymous boxes */
static int selector_match(CSSSimpleSelector *ss, 
                          CSSBox *box)
{
    CSSStyleSheetAttributeEntry *ae;
    CSSBox *box1, *lbox;

    if (ss->tag != box->tag && ss->tag != CSS_ID_ALL)
        return 0;
    
    /* first child test */
    if (ss->pclasses & CSS_PCLASS_FIRST_CHILD) {
        box1 = box->parent;
        if (box1 && box != box1->u.child.first)
            return 0;
    }

    switch(ss->tree_op) {
    case CSS_TREE_OP_DESCENDANT:
        box1 = box->parent;
        while (box1 != NULL) {
            if (selector_match(ss->next, box1))
                goto found;
            box1 = box1->parent;
        }
        return 0;
    case CSS_TREE_OP_CHILD:
        box1 = box->parent;
        if (box1 && selector_match(ss->next, box1))
            goto found;
        return 0;
    case CSS_TREE_OP_PRECEEDED:
        /* search previous box */
        box1 = box->parent;
        if (box1 && box1->content_type == CSS_CONTENT_TYPE_CHILDS) {
            box1 = box1->u.child.first;
            lbox = NULL;
            while (box1 != NULL && box1 != box) {
                lbox = box1;
                box1 = box1->next;
            }
            if (lbox && selector_match(ss->next, lbox)) 
                goto found;
        }
        return 0;
    default:
        break; /* match */
    }
found:
    /* verify that attributes match */
    ae = ss->attrs;
    while (ae != NULL) {
        if (!attribute_match(ae, box->attrs))
            return 0;
        ae = ae->next;
    }
    return 1;
}

#define PELEMENTS_MASK (~CSS_PCLASS_FIRST_CHILD)

static int apply_properties(CSSContext *s, CSSIdent tag, 
                            CSSBox *box, int pelement,
                            CSSState *state, CSSState *state_parent)
{
    CSSStyleSheetEntry *e;
    CSSProperty *p;
    int pelement_found;
    
    /* go thru the style sheet */
    e = s->style_sheet->tag_hash[css_hash_ident(tag, CSS_TAG_HASH_SIZE)];
    pelement_found = 0;
    while (e != NULL) {
        if (e->sel.tag == tag) {
            /* verify media */
            if ((s->media & e->media) == 0)
                goto next;
            if (selector_match(&e->sel, box)) {
                /* add pseudo classes found */
                pelement_found |= e->sel.pclasses;
                /* see if selector pseudo classes matches pseudo
                   element (null means none) */
                if ((pelement == 0 && 
                     (e->sel.pclasses & PELEMENTS_MASK) == 0) ||
                    (pelement != 0 && 
                     (e->sel.pclasses & pelement) != 0)) {
                    /* apply properties */
                    p = e->props;
                    while (p != NULL) {
                        css_eval_property(s, state, p, state_parent);
                        p = p->next;
                    }
                }
            }
        }
    next:
        e = e->hash_next;
    }
    return pelement_found;
}

/* only rules matching (box, pelement) are considered. All the pseudo
   element found for the box are returned, so that new boxes can be
   created for before & after pseudo elements. */
static int css_eval(CSSContext *s,
                    CSSState *state, CSSBox *box, int pelement, 
                    CSSState *state_parent)
{
    const CSSPropertyDef *def;
    int *ptr_parent, *ptr, type, val, i;
    CSSProperty *p;
    int pelement_found;
    
    /* inherit properties or set to default value */
    def = css_properties;
    while (def < css_properties + NB_PROPERTIES) {
        type = def->type;
        /* the TYPE_FOUR are not real css properties */
        if (!(type & CSS_TYPE_FOUR)) {
            ptr = (int *)((char *)state + def->struct_offset);
            if (def->inherited) {
                /* inherit value */
                ptr_parent = (int *)((char *)state_parent + def->struct_offset);
                val = *ptr_parent;
            } else {
                /* default values: color assumed to transparent, and
                   if auto is a possible value, then it is
                   set. Otherwise zero is the value */
                if ((type & CSS_TYPE_MASK) == CSS_TYPE_COLOR) {
                    val = COLOR_TRANSPARENT;
                } else if (type & CSS_TYPE_AUTO) {
                    val = CSS_AUTO;
                } else {
                    val = 0;
                }
            }
            *ptr = val;
        }
        def++;
    }

    /* apply generic attributes */
    pelement_found = apply_properties(s, CSS_ID_ALL, box, pelement,
                                      state, state_parent);
    if (box->tag) {
        pelement_found |= apply_properties(s, box->tag, box, pelement,
                                           state, state_parent);
    }

    /* apply explicit properties */
    p = box->properties;
    while (p != NULL) {
        css_eval_property(s, state, p, state_parent);
        p = p->next;
    }
    
    /* border colors are set to color by default */
    for(i=0;i<4;i++) {
        if (state->border_colors[i] == COLOR_TRANSPARENT)
            state->border_colors[i] = state->color;
    }
    return pelement_found;
}

static void set_default_props(CSSContext *s, CSSState *props)
{
    memset(props, 0, sizeof(CSSState));
    
    /* size of 12 points */
    props->font_size = (12 * s->dots_per_inch) / 72;
    props->font_family = QE_FAMILY_SERIF;
    props->border_colors[0] = COLOR_TRANSPARENT;
    props->border_colors[1] = COLOR_TRANSPARENT;
    props->border_colors[2] = COLOR_TRANSPARENT;
    props->border_colors[3] = COLOR_TRANSPARENT;
    props->bgcolor = COLOR_TRANSPARENT;
}

/* accepts null strings */
static inline int strcmp_null(const char *s1, const char *s2)
{
    if (s1 == NULL || s2 == NULL) {
        return (s1 != s2);
    } else {
        return strcmp(s1, s2);
    }
}

/* hash a byte string */
/* XXX: faster hash ? */
static inline unsigned int hash_bytes(unsigned int h, 
                                      const unsigned char *p, int len)
{
    const unsigned char *p_end;

    p_end = p + len;
    for(; p < p_end; p++) {
        h = ((h << 8) + p[0]) % PROPS_HASH_SIZE;
    }
    return h;
}

static unsigned int hash_props(CSSState *props)
{
    unsigned int h;

    /* since no holes are the the structure, we can compute the hash on
       the bytes */
    h = hash_bytes(0, (unsigned char *)props, PROPS_SIZE);
    if (props->content)
        h = hash_bytes(h, props->content, strlen(props->content));
    return h;
}

static int is_equal_props(CSSState *p1, CSSState *p2)
{
    if (memcmp(p1, p2, PROPS_SIZE) != 0)
        return 0;
    return !strcmp_null(p1->content, p2->content);
}

/* allocate a memory slot for 'props' which is shared with others */
static CSSState *allocate_props(CSSContext *s, CSSState *props)
{
    CSSState **pp, *p;
    pp = &s->hash_props[hash_props(props)];
    for(;;) {
        p = *pp;
        if (!p)
            break;
        /* if properties are already there, then no need to allocate */
        if (is_equal_props(p, props))
            return p;
        pp = &p->hash_next;
    }
    /* add new props */
    p = malloc(sizeof(CSSState));
    if (!p)
        return NULL;
    s->nb_props++;
    memcpy(p, props, sizeof(CSSState));
    if (props->content)
        p->content = strdup(props->content);
    *pp = p;
    p->hash_next = NULL;
    return p;
}

/* free one CSSState */
static void free_props(CSSState *props)
{
    free(props->content);
    free(props);
}

static int css_compute_block(CSSContext *s, CSSBox *box, 
                             CSSState *parent_props);

static CSSBox *add_before_after_box(CSSContext *s, 
                                    CSSBox *box, int pelement)
{
    CSSState pelement_props1, *pelement_props = &pelement_props1;
    CSSBox *box1;

    css_eval(s, pelement_props, box, pelement, box->props);
    if (!pelement_props->content) 
        return NULL;
    box1 = css_new_box(CSS_ID_NIL, NULL);
    if (!box1) 
        return NULL;
    css_compute_block(s, box1, pelement_props);
    css_set_text_string(box1, pelement_props->content);
    return box1;
}

/* compute the CSS properties of a box */
static int css_compute_block(CSSContext *s, CSSBox *box, 
                             CSSState *parent_props)
{
    CSSState *aprops;
    CSSState props1, *props = &props1;
    CSSBox *box1, *box_next, **pbox;
    int pelement_found;
    
    pelement_found = css_eval(s, props, box, 0, parent_props);

    /* allocate the properties for this box */
    aprops = allocate_props(s, props);
    if (!aprops)
        return -1;
    box->props = aprops;

    /* if the box is of type block, then it must contains childs,
       so we add a child as a dummy box */
    if (props->display != CSS_DISPLAY_INLINE &&
        box->content_type != CSS_CONTENT_TYPE_CHILDS) {
        css_make_child_box(box);
    }

    /* if boxes are inside, then evaluate their properties too */
    if (box->content_type == CSS_CONTENT_TYPE_CHILDS) {
        /* other boxes are inside: handle them */
        for(box1 = box->u.child.first; box1 != NULL; box1 = box_next) {
            /* need to take next here because of :after inserted boxes */
            box_next = box1->next;
            if (css_compute_block(s, box1, props) < 0)
                return -1;
        }
        /* for :after and :before we create new boxes at the start or
           the end of the child list */
        /* XXX: mark them as temporary */
        if (pelement_found & CSS_PCLASS_BEFORE) {
            box1 = add_before_after_box(s, box, CSS_PCLASS_BEFORE);
            box1->next = box->u.child.first;
            box->u.child.first = box1;
            box1->parent = box;
        }
        if (pelement_found & CSS_PCLASS_AFTER) {
            box1 = add_before_after_box(s, box, CSS_PCLASS_AFTER);
            pbox = &box->u.child.first;
            while (*pbox != NULL)
                pbox = &(*pbox)->next;
            *pbox = box1;
            box1->next = NULL;
        }
    } else {
        /* inline case for before & after : insert directly in list */
        if (pelement_found & CSS_PCLASS_BEFORE) {
            box1 = add_before_after_box(s, box, CSS_PCLASS_BEFORE);
            /* add before box */
            pbox = &box->parent->u.child.first;
            while (*pbox != box)
                pbox = &(*pbox)->next;
            box1->next = *pbox;
            *pbox = box1;
            box1->parent = box->parent;
        }
        if (pelement_found & CSS_PCLASS_AFTER) {
            box1 = add_before_after_box(s, box, CSS_PCLASS_AFTER);
            /* add after box */
            box1->next = box->next;
            box->next = box1;
            box1->parent = box->parent;
        }
    }
    return 0;
}

/* compute the CSS properties of a complete document */
int css_compute(CSSContext *s, CSSBox *box)
{
    CSSState props1, *default_props = &props1;
    int ret;

    //    css_dump(box);
    set_default_props(s, default_props);
    ret = css_compute_block(s, box, default_props);
    //    printf("nb_props=%d\n", s->nb_props);
    return ret;
}

/* split a css inline box at text offset 'offset' */
/* XXX: handle last_space */
static void css_box_split(CSSBox *box1, int offset)
{
    CSSBox *box2;

#if 0
    {
        dprintf("css_box_split: box=%p %d\n", box1, offset);
        if (!(offset >= box1->u.buffer.start &&
              offset < box1->u.buffer.end)) {
            dprintf("css_box_split: error offset=%d start=%lu end=%lu\n",
                    offset, box1->u.buffer.start, box1->u.buffer.end);
        }
    }
#endif    

    box2 = malloc(sizeof(CSSBox));
    if (!box2) 
        return;
    memset(box2, 0, sizeof(CSSBox));
    box2->props = box1->props; /* same properties */
    box2->content_type = box1->content_type;
    box2->content_eol = box1->content_eol;
    box1->content_eol = 0;
    box2->u.buffer.start = offset;
    box2->u.buffer.end = box1->u.buffer.end;
    box1->u.buffer.end = offset;
    box2->next = box1->next;
    box1->next = box2;
    box2->embedding_level = box1->embedding_level;
    box2->parent = box1->parent;
}

/******************************************************************/
/* text layout */

typedef struct LayoutOutput {
    int margin_top, margin_bottom;
    int baseline;
} LayoutOutput;

typedef struct FloatBlock {
    /* absolute position of the float, including h margins */
    int x, y, width, height;
    int float_type;
    CSSBox *box;
    struct FloatBlock *next;
} FloatBlock;

typedef struct LayoutState {
    CSSContext ctx;
    FloatBlock *first_float;
} LayoutState;

static int css_layout_block(LayoutState *s, LayoutOutput *block_layout,
                            CSSBox *block_box, int x_parent, int y_parent);


typedef struct BidirComputeState {
    CSSContext ctx;
    TypeLink *list_end;
    TypeLink *list_ptr; /* current type pointer */
    FriBidiCharType ltype; /* last type */
    int pos; /* current char position */
} BidirComputeState;

static void bidir_compute_attributes_recurse(BidirComputeState *s, CSSBox *box)
{
    int c, pos;
    unsigned long offset;
    TypeLink *p;
    FriBidiCharType type, ltype;

    if (box->content_type == CSS_CONTENT_TYPE_CHILDS) {
        box = box->u.child.first;
        while (box != NULL) {
            bidir_compute_attributes_recurse(s, box);
            box = box->next;
        }
    } else {
        NextCharFunc nextc = get_nextc(box);

        offset = box->u.buffer.start;
        pos = s->pos;
        p = s->list_ptr;
        ltype = s->ltype;
        while (offset < box->u.buffer.end) {
            c = nextc(s->ctx.b, &offset);
            pos++;
            type = fribidi_get_type(c);
            /* if not enough room, increment last link */
            if (type != ltype && p < s->list_end) {
                p->type = type;
                p->pos = pos - 1;
                p->len = 1;
                p++;
                ltype = type;
            } else {
                p[-1].len++;
            }
        }
        s->pos = pos;
        s->list_ptr = p;
        s->ltype = ltype;
        /* init the embedding_level to a known value to permit
           multiple layouts */
        box->embedding_level = 0;
    }
}

/* max_size should be >= 2 */
/* XXX: add CSS unicode-bidi property handling */
static int bidir_compute_attributes(CSSContext *ctx, TypeLink *list_tab, int max_size, 
                                    CSSBox *first_box, CSSBox *end_box)
{
    CSSBox *box;
    TypeLink *p;
    BidirComputeState bidir_state, *s = &bidir_state;

    p = list_tab;
    /* Add the starting link */
    p->type = FRIBIDI_TYPE_SOT;
    p->len = 0;
    p->pos = 0;
    p++;
    
    s->ctx = *ctx;
    s->list_end = list_tab + max_size - 1;
    s->list_ptr = p;
    s->ltype = FRIBIDI_TYPE_SOT;
    s->pos = 0;

    box = first_box;
    while (box != end_box) {
        bidir_compute_attributes_recurse(s, box);
        box = box->next;
    }

    /* Add the ending link */
    p = s->list_ptr;
    p->type = FRIBIDI_TYPE_EOT;
    p->len = 0;
    p->pos = s->pos;
    p++;

    return p - list_tab;
}

/* split the boxes so that the embedding is constant inside a
   box. Could be done in the next pass. */

typedef struct BidirSplitState {
    CSSContext ctx;
    TypeLink *l;
    int pos;
} BidirSplitState;

static void css_bidir_split_recurse(BidirSplitState *s,  CSSBox *box)
{
    TypeLink *l;
    int c, pos;
    unsigned long offset;
    NextCharFunc nextc;

    if (box->content_type == CSS_CONTENT_TYPE_CHILDS) {
        box = box->u.child.first;
        while (box != NULL) {
            css_bidir_split_recurse(s, box);
            box = box->next;
        }
    } else {
        l = s->l;
        pos = s->pos;
        offset = box->u.buffer.start;
        nextc = get_nextc(box);
        while (offset < box->u.buffer.end) {
            if (pos >= l[1].pos) {
                l++;
                if (offset > box->u.buffer.start &&
                    l[0].level != l[-1].level) {
                    /* different level : split box */
                    box->embedding_level = l[-1].level;
                    css_box_split(box, offset);
                    goto the_end;
                }
            }
            c = nextc(s->ctx.b, &offset);
            pos++;
        }
        box->embedding_level = l[0].level;
    the_end:
        s->l = l;
        s->pos = pos;
    }
}


static void css_bidir_split(CSSContext *s, 
                            CSSBox *first_box, CSSBox *end_box, TypeLink *l)
{
    CSSBox *box;
    BidirSplitState bidir_split;

    bidir_split.ctx = *s;
    bidir_split.l = l + 1;
    bidir_split.pos = 0;
    box = first_box;
    while (box != end_box) {
        css_bidir_split_recurse(&bidir_split, box);
        box = box->next;
    }
}

#define RLE_EMBEDDINGS_SIZE 128

/* compute the bidir embedding levels and split the boxes
   according to the embedding levels */
static void css_layout_bidir(CSSContext *s,
                             CSSBox *first_box, CSSBox *end_box)
{
    TypeLink embeds[RLE_EMBEDDINGS_SIZE];
    int embedding_max_level;
    FriBidiCharType base;

    if (bidir_compute_attributes(s, embeds, RLE_EMBEDDINGS_SIZE,
                                 first_box, end_box) > 2) {
        base = FRIBIDI_TYPE_WL;
        fribidi_analyse_string(embeds, &base, &embedding_max_level);
#if 0
        {
            TypeLink *p;
            p = embeds;
            for(;;) {
                printf("type=%d pos=%d len=%d level=%d\n", p->type, p->pos, p->len, p->level);
                if (p->type == FRIBIDI_TYPE_EOT)
                    break;
                p++;
            }
        }
#endif
        /* assure that base has only two possible values */
        if (base != FRIBIDI_TYPE_RTL)
            base = FRIBIDI_TYPE_LTR;
        /* optimization: no need to split if no embedding */
        if (embedding_max_level > 0)
            css_bidir_split(s, first_box, end_box, embeds);
    }
}

typedef struct {
    CSSBox *box;
    short baseline;
    unsigned char vertical_align;
    short left_pad, right_pad; /* for images */
} InlineBox;

static void reverse_boxes(InlineBox *str, int len)
{
    int i, len2 = len / 2;
    
    for (i = 0; i < len2; i++) {
	InlineBox tmp = str[i];
	str[i] = str[len - 1 - i];
	str[len - 1 - i] = tmp;
    }
}

static void embed_boxes(InlineBox *line, int len, int level_max)
{
    int level, pos, p;

    for (level = level_max; level > 0; level--) {
        pos = 0;
        while (pos < len) {
            if (line[pos].box->embedding_level >= level) {
                /* find all chars >= level */
                for(p = pos + 1; p < len && line[p].box->embedding_level >= level; p++);
                reverse_boxes(line + pos, p - pos);
                pos = p + 1;
            } else {
                pos++;
            }
        }
    }
}

#define NB_LINE_BOXES_MAX 100

typedef struct WordChar {
    unsigned int ch;
    int offset;
} WordChar;

typedef struct InlineLayout {
    LayoutState *layout_state;
    CSSContext *ctx;
    int x0, y0; /* origin of the current inline layout context, used
                   when floats are present */
    int total_width;  /* total width available (not counting floats) */
    int y;      /* current y (top of current line) */

    /* inline layout context */
    int x; /* current x */
    int last_space; /* true if last char was a space */
    /* memorize the position of the beginning of the current word */
    int index_bow, offset_bow, width_bow;
    int lastwordspace;
    int line_pos; /* box number on the current line */
    int char_pos; /* character count on the current line */
    int xstart, avail_width; /* line position including floats */

    InlineBox line_boxes[NB_LINE_BOXES_MAX];

    /* fragment layout = part of line */
    WordChar word_buf[MAX_WORD_SIZE];
    int word_index;
} InlineLayout;

/* analyse the floating blocks and compute the available line size
   (fields y, xstart and avail_width are modified) */
static void css_prepare_line(InlineLayout *s, int clear_type)
{
    LayoutState *l;
    FloatBlock *box, **pbox;
    int x1, x2, y;

    l = s->layout_state;
    /* special case handled separately for speed : no floats */
    if (!l->first_float) {
        s->xstart = 0;
        s->avail_width = s->total_width;
        return;
    } 
    x1 = s->x0;
    x2 = s->x0 + s->total_width;
    y = s->y0 + s->y;
    if (clear_type != CSS_CLEAR_NONE) {
        pbox = &l->first_float;
        /* first we handle clear and suppress the box from the list */
        while ((*pbox) != NULL) {
            box = *pbox;
            if (y >= box->y && y < box->y + box->height) {
                if (((clear_type & CSS_CLEAR_LEFT) &&
                     box->float_type == CSS_FLOAT_LEFT) ||
                    ((clear_type & CSS_CLEAR_RIGHT) &&
                     box->float_type == CSS_FLOAT_RIGHT)) {
                    /* test if the box is in the rendering line */
                    if (!(box->x + box->height <= x1 ||
                          box->x >= x2)) {
                        /* update y to go just after the cleared box */
                        y = max(y, (*pbox)->y + box->height);
                    }
                }
            }
            /* suppress from the float list if no longer active */
            if (y >= box->y + box->height) {
                *pbox = (*pbox)->next;
                if (*pbox == NULL)
                    break;
            }
            pbox = &(*pbox)->next;
        }
    }

    /* then we handle the floats */
    pbox = &l->first_float;
    /* first we handle clear and suppress the box from the list */
    while ((*pbox) != NULL) {
        box = *pbox;
        if (y >= box->y && y < box->y + box->height) {
            if (box->float_type == CSS_FLOAT_LEFT) {
                x1 = max(x1, box->x + box->width);
            } else {
                x2 = min(x2, box->x);
            }
        }
        /* suppress from the float list if no longer active */
        if (y >= box->y + box->height) {
            *pbox = (*pbox)->next;
            if (*pbox == NULL)
                break;
        }
        pbox = &(*pbox)->next;
    }

    /* compute x and y in local coordinates */
    s->y = y - s->y0;
    s->xstart = x1 - s->x0;
    s->avail_width = x2 - x1;
}

/* do the layout of a line of boxes */
static void css_flush_line(InlineLayout *s,
                           InlineBox *line_boxes, int nb_boxes,
                           CSSState *line_props)
{
    CSSBox *box;
    int available_width, line_width, baseline, line_height;
    int level_max, i, x, y, b;
    InlineBox *box_table, *box_table1;

    available_width = s->avail_width;

    /* compute global line parameters */
    line_width = 0;
    baseline = 0;
    /* XXX: correct line_height behaviour (value normal, etc...) */
    line_height = 0;
    if (line_props->line_height != CSS_AUTO)
        line_height = line_props->line_height;
        
    level_max = 0;
    for(i=0;i<nb_boxes;i++) {
        box = line_boxes[i].box;
        line_width += box->width;
        b = s->line_boxes[i].baseline;
        if (b > baseline)
            baseline = b;
        if (b + box->height > line_height)
            line_height = box->height + b;
        if (box->embedding_level > level_max)
            level_max = box->embedding_level;
    }

    if (level_max > 0) {
        /* needed to do bidir reordering */
        box_table = malloc(sizeof(InlineBox) * nb_boxes);
        if (box_table) {
            /* record the logical order of the boxes */
            memcpy(box_table, line_boxes, nb_boxes * sizeof(InlineBox));
            /* rearrange them to match visual order */
            embed_boxes(box_table, nb_boxes, level_max);
        }
    } else {
        box_table = NULL;
    }

    if (box_table)
        box_table1 = box_table;
    else
        box_table1 = line_boxes;

    /* now do the real layout ! */
    switch(line_props->text_align) {
    case CSS_TEXT_ALIGN_LEFT:
    default:
        x = 0;
        break;
    case CSS_TEXT_ALIGN_RIGHT:
        x = available_width - line_width;
        break;
    case CSS_TEXT_ALIGN_CENTER:
        x = (available_width - line_width) / 2;
        break;
    }
    if (x < 0)
        x = 0;
    x += s->xstart;

    y = s->y;
    for(i=0;i<nb_boxes;i++) {
        /* get next box in visual order */
        box = box_table1[i].box;
        x += box_table1[i].left_pad;
        box->x = x;
        switch(box_table1[i].vertical_align) {
        case CSS_VERTICAL_ALIGN_TOP:
            box->y = y;
            break;
        case CSS_VERTICAL_ALIGN_BOTTOM:
            box->y = y + line_height - box->height;
            break;
        default:
            /* align to baseline */
            box->y = y + box_table1[i].baseline;
            break;
        }
        x += box->width;
        x += box_table1[i].right_pad;
    }
    y += line_height;
    s->y = y;

    if (box_table)
        free(box_table);

    /* prepare for next line */
    s->x = 0;
    s->line_pos = 0;
    s->char_pos = 0;
    s->index_bow = 0;
    s->offset_bow = 0;
    s->width_bow = 0;
}

static QEFont *css_select_font(QEditScreen *screen, CSSState *props)
{
    int style;

    /* select the correct font */
    style = 0;
    if (props->font_style == CSS_FONT_STYLE_ITALIC)
        style |= QE_STYLE_ITALIC;
    if (props->font_weight == CSS_FONT_WEIGHT_BOLD ||
        props->font_weight == CSS_FONT_WEIGHT_BOLDER)
        style |= QE_STYLE_BOLD;
    if (props->text_decoration == CSS_TEXT_DECORATION_UNDERLINE)
        style |= QE_STYLE_UNDERLINE;
    style |= props->font_family;
    return select_font(screen, style, props->font_size);
}

static inline int text_width(QEditScreen *s, QEFont *font, WordChar *buf, int len)
{
    int i, w;
    w = 0;
    for(i=0;i<len;i++)
        w += glyph_width(s, font, buf[i].ch);
    return w;
}

/* flush a text fragment. return non null if a new box must be
   analyzed */
static CSSBox *css_flush_fragment(InlineLayout *s, CSSBox *box, CSSState *props,
                                  QEFont *font)
{
    int w, line_size, split;
    CSSBox *box_bow, *next_box;

    if (s->word_index == 0)
        return NULL;

    /* flush the current word */
    /* XXX: convert to glyphs */
    w = text_width(s->ctx->screen, font, s->word_buf, s->word_index);
    ddprintf("flush_word: x=%d w=%d avail=%d white_space=%d word_index=%d\n", 
             s->x, w, s->avail_width, props->white_space, s->word_index);
    if (props->white_space == CSS_WHITE_SPACE_PRE ||
        props->white_space == CSS_WHITE_SPACE_NOWRAP ||
        s->x + w <= s->avail_width ||
        (props->white_space == CSS_WHITE_SPACE_NORMAL && 
         s->index_bow == 0 && s->width_bow == 0)) {
        /* simple case : increment position */
        s->x += w;
        box->width += w;
        next_box = NULL;
    } else {
        /* end of line reached */
        if (props->white_space == CSS_WHITE_SPACE_PREWRAP) {
            /* try to put as much chars as possible on the
               line (maybe none) */
            /* XXX: use dichotomy */
            for(;;) {
                s->word_index--;
                w = text_width(s->ctx->screen, font, s->word_buf, s->word_index);
                if (s->x + w <= s->avail_width)
                    break;
            }
            /* put the end of the word on the next line */
            box->width += w;
            s->index_bow = s->line_pos - 1;
            s->offset_bow = s->word_buf[s->word_index].offset;
        } else {
            /* correct the width of the box where the word starts
               (width_bow was stored at the beginning of the word) */
            s->line_boxes[s->index_bow].box->width = s->width_bow;
        }
        
        /* split the box containing the start of the word,
           if needed */
        box_bow = s->line_boxes[s->index_bow].box;
        if (s->offset_bow > box_bow->u.buffer.start) {
            /* split the box containing the start of the word */
            css_box_split(box_bow, s->offset_bow);
            /* include the start of the splitted box */
            split = 1;
        } else {
            split = 0;
        }

        /* do the line layout */
        /* XXX: we do not use exactly the right
           properties. The CSS2 spec is not precise enough */
        line_size = s->index_bow + split;
        css_flush_line(s, s->line_boxes, line_size, props);
        
        /* if we split the current box, no need to add it
           because it will be handled as the next box : we
           just terminate its layout */
        if (split) {
            next_box = box_bow->next;
        } else {
            next_box = box_bow;
        }
    }
    s->word_index = 0;
    return next_box;
}


/* XXX: find better values ? */
#define SUPER_PERCENT 80
#define SUB_PERCENT   10

/* Layout one inline box. Return the next box to layout (may be before
   'box' in case of line cut) */
static int css_layout_inline_box(InlineLayout *s, 
                                 CSSBox *box,
                                 int baseline, int ascent, int descent,
                                 CSSBox **next_box_ptr)
{
    CSSState *props = box->props;
    unsigned long offset, offset0;
    int ch, space, eob, ret;
    WordChar *c;
    QEFont *font;
    CSSBox *box1;
    NextCharFunc nextc;

    if (s->ctx->abort_func(s->ctx->abort_opaque))
        return -1;

    font = css_select_font(s->ctx->screen, props);

    /* align vertically with respect to the parent */
    switch(props->vertical_align) {
    case CSS_VERTICAL_ALIGN_SUPER:
        baseline -= (ascent * SUPER_PERCENT) / 100;
        break;
    case CSS_VERTICAL_ALIGN_SUB:
        baseline += (ascent * SUB_PERCENT) / 100;
        break;
    case CSS_VERTICAL_ALIGN_TEXT_TOP:
        baseline += font->ascent - ascent;
        break;
    case CSS_VERTICAL_ALIGN_TEXT_BOTTOM:
        baseline += descent - font->descent;
        break;
    case CSS_VERTICAL_ALIGN_MIDDLE:
        /* XXX: correct me */
        baseline += (font->ascent + font->descent - ascent - descent) / 2;
        break;
    default:
        /* top and bottom are handled in the line layout */
        break;
    }

    if (box->content_type == CSS_CONTENT_TYPE_CHILDS) {
        CSSBox *box1;

        box1 = box->u.child.first;
        while (box1 != NULL) {
            ret = css_layout_inline_box(s, box1, baseline, 
                                        font->ascent, font->descent,
                                        &box1);
            if (ret)
                return ret;
        }
    } else {

        /* if first box on the line, then compute available size by
           taking floats into account */
        if (s->line_pos == 0) {
            css_prepare_line(s, props->clear);
        }

        if (box->content_type == CSS_CONTENT_TYPE_IMAGE) {
            int w;

            /* image formatting is simpler ! */
            /* XXX: no pre like formatting handled here */
            box->width = props->width;
            box->height = props->height;
            w = props->margin.x1 + props->border.x1 + box->width + 
                props->border.x2 + props->margin.x2;
            if (s->x + w <= s->avail_width ||
                s->x == 0) {
                s->x += w;
            } else {
                /* flush line if we cannot put the image */
                css_flush_line(s, s->line_boxes, s->line_pos, props);
            }
            /* add the box on the current line */
            {
                InlineBox *b = &s->line_boxes[s->line_pos];
            
                b->box = box;
                b->vertical_align = props->vertical_align;
                b->baseline = 0;
                b->left_pad = props->margin.x1 + props->border.x1;
                b->right_pad = props->margin.x2 + props->border.x2;
            }
            s->line_pos++;
            s->last_space = 0;
            s->lastwordspace = -1;
        } else {
            nextc = get_nextc(box);

            offset = box->u.buffer.start;
            box->width = 0;
            box->last_space = s->last_space;

            /* compute vertical dimensions from the font parameters */
            box->height = font->ascent + font->descent;

            /* loop over each char of the box and separate into words */
            eob = 0;
            ch = 0; /* not used */
            space = 0; /* not used */
            offset0 = 0; /* not used */
            s->word_index = 0;
        
            /* add the box on the current line */
            {
                InlineBox *b = &s->line_boxes[s->line_pos];
            
                b->box = box;
                b->vertical_align = props->vertical_align;
                b->baseline = baseline;
                b->left_pad = 0;
                b->right_pad = 0;
            }
            s->line_pos++;

            for(;;) {
                /* end of block reached ? */
                if (offset >= box->u.buffer.end) {
                    box1 = css_flush_fragment(s, box, props, font);
                    if (box1) {
                        *next_box_ptr = box1;
                        return 0;
                    }
                    break;
                } else {
                    /* get next char */
                    offset0 = offset;
                    ch = nextc(s->ctx->b, &offset);

                    /* special case: '\n' is handled in pre mode, or
                       special '\A' character in css content
                       property. */
                    if ((ch == '\n' && 
                         props->white_space == CSS_WHITE_SPACE_PRE) ||
                        ch == CSS_CONTENT_EOL) {
                        /* cannot split in PRE mode, so no handling
                           necessary */
                        css_flush_fragment(s, box, props, font);
                        /* split box if '\n' is not at the end */
                        if (offset < box->u.buffer.end) {
                            css_box_split(box, offset);
                        }
                        css_flush_line(s, s->line_boxes, s->line_pos, props);
                        *next_box_ptr = box->next;
                        return 0;
                    }
                    /* special case for tabulation in pre mode */
                    if (ch == '\t' && 
                        (props->white_space == CSS_WHITE_SPACE_PRE || 
                         props->white_space == CSS_WHITE_SPACE_PREWRAP)) {
                        int tab_width, split, w;
                        /* XXX: should not wrap there */
                        css_flush_fragment(s, box, props, font);
                        /* split box after tab */
                        split = 0;
                        if (offset < box->u.buffer.end) {
                            css_box_split(box, offset);
                            split = 1;
                        }
                        /* modify current position to take tab into account */
                        /* XXX: should compute that metrics before */
                        tab_width = glyph_width(s->ctx->screen, font, ' ') * 8;
                        w = (tab_width - (s->x % tab_width));
                        box->width += w;
                        if (split) {
                            *next_box_ptr = box->next;
                            return 0;
                        }
                    }

                    space = css_is_space(ch);
                    /* collapse spaces if needed */
                    if (space && s->last_space &&
                        (props->white_space == CSS_WHITE_SPACE_NORMAL ||
                         props->white_space == CSS_WHITE_SPACE_NOWRAP)) {
                        continue;
                    }
                
                    if ((s->word_index >= MAX_WORD_SIZE) ||
                        (s->word_index >= 1 && space != s->last_space)) { 
                        box1 = css_flush_fragment(s, box, props, font);
                        if (box1) {
                            *next_box_ptr = box1;
                            return 0;
                        }
                    }
                }
                /* memorize the beginning of the word (needed because the
                   word may span several boxes) */
                if (s->word_index == 0 && space != s->lastwordspace) {
                    s->index_bow = s->line_pos - 1;
                    s->offset_bow = offset0;
                    s->width_bow = box->width;
                    s->lastwordspace = space;
                }
                c = &s->word_buf[s->word_index];
                c->ch = ch;
                c->offset = offset0;
                s->word_index++;
                s->char_pos++;
                s->last_space = space;
            }
            /* end of the current box */
        }
    }
    *next_box_ptr = box->next;
    return 0;
}

/* split the text in lines and layout each line */
static int css_layout_lines(InlineLayout *s,
                            CSSBox *first_box, CSSBox *end_box)
{
    /* bow = beginning of word, bol = beginning of line */
    CSSBox *box; 
    QEFont *font;
    int ret;

    s->x = 0;
    s->line_pos = 0;
    s->char_pos = 0;
    s->last_space = 1;
    s->lastwordspace = -1;
    s->index_bow = 0;
    s->offset_bow = 0;
    s->width_bow = 0;
    
    box = first_box;
    while (box != NULL && box != end_box) {
        /* select the correct font */
        font = css_select_font(s->ctx->screen, box->props);
        ret = css_layout_inline_box(s, box,
                                    font->ascent, font->ascent, font->descent,
                                    &box);
        if (ret)
            return ret;
    }

    /* do the last line layout if any boxes remain */
    if (s->char_pos > 0) {
        /* XXX: we do not use exactly the right
           properties. The CSS2 spec is not precise enough */
        css_flush_line(s, s->line_boxes, s->line_pos, 
                       s->line_boxes[0].box->props);
    }
    return 0;
}

static int css_layout_inline(InlineLayout *layout, 
                             CSSBox *first_box, CSSBox *end_box)
{
    /* computation of the embedding levels */
    css_layout_bidir(layout->ctx, first_box, end_box);

    if (css_layout_lines(layout, first_box, end_box))
        return -1;
    return 0;
}

/******************************************************************/
/* table layout */

typedef struct ColStruct {
    int width_fixed;
    int width;
    /* the following used only during render_table_row() */
    CSSBox *cell;
    int baseline; 
    int height;
    int vertical_align;
} ColStruct;

enum TableLayoutState {
    TABLE_LAYOUT_RENDER,
    TABLE_LAYOUT_COMPUTE_COL_FIXED,
};

typedef struct TableLayout {
    LayoutState *layout_state;
    enum TableLayoutState state;
    /* table border information */
    int border_collapse, border_h, border_v;
    ColStruct *cols;
    int nb_cols;             /* number of columns */
    /* TABLE_LAYOUT_COMPUTE_COL_FIXED state */
    int nb_cols_allocated;   /* currently allocate cols array size */
    int column_index;        /* index for use with table-column boxes */
    /* TABLE_LAYOUT_RENDER state */
    int y; /* when rendering, current y value */
    int table_width;
    int row;
} TableLayout;

#define COL_INCR 10

/* allocate a new column */
static void allocate_column(TableLayout *s)
{
    s->nb_cols++;
    if (s->nb_cols > s->nb_cols_allocated) {
        s->nb_cols_allocated = s->nb_cols_allocated + COL_INCR;
        s->cols = realloc(s->cols, s->nb_cols_allocated * sizeof(ColStruct));
        memset(s->cols + s->nb_cols_allocated - COL_INCR, 0, 
               COL_INCR * sizeof(ColStruct));
    }
}

static int render_table_row(TableLayout *s, CSSBox *row);
static void layout_table_row_fixed(TableLayout *s, CSSBox *row);

static int layout_table_recurse(TableLayout *s, CSSBox *parent_box)
{
    CSSState props1, *props = &props1;
    CSSBox *box;

    /* get the first row and examine each column element */
    box = parent_box->u.child.first;
    while (box != NULL) {
        props = box->props;
        switch(props->display) {
        case CSS_DISPLAY_TABLE_ROW:
            switch(s->state) {
            case TABLE_LAYOUT_RENDER:
                if (render_table_row(s, box))
                    return -1;
                break;
            case TABLE_LAYOUT_COMPUTE_COL_FIXED:
                layout_table_row_fixed(s, box);
                break;
            }
            s->row++;
            break;
        case CSS_DISPLAY_TABLE_ROW_GROUP:
        case CSS_DISPLAY_TABLE_HEADER_GROUP:
        case CSS_DISPLAY_TABLE_FOOTER_GROUP:
            if (layout_table_recurse(s, box))
                return -1;
            break;
        case CSS_DISPLAY_TABLE_COLUMN_GROUP:
            if (s->state == TABLE_LAYOUT_COMPUTE_COL_FIXED) {
                if (layout_table_recurse(s, box))
                    return -1;
            }
            break;
        case CSS_DISPLAY_TABLE_COLUMN:
            if (s->state == TABLE_LAYOUT_COMPUTE_COL_FIXED) {
                if (++s->column_index > s->nb_cols)
                    allocate_column(s);
                if (props->width != CSS_AUTO) {
                    /* XXX: margins ? */
                    s->cols[s->column_index - 1].width = 
                        max(s->cols[s->column_index - 1].width,
                            props->width);
                    s->cols[s->column_index - 1].width_fixed = 1;
                }
            }
            break;
        case CSS_DISPLAY_TABLE_CAPTION:
            if (s->state == TABLE_LAYOUT_RENDER) {
                LayoutOutput layout;
                /* XXX: handle caption-side property. Handle margins correctly */
                /* caption rendering */
                if (props->width != CSS_AUTO) {
                    box->width = props->width;
                } else {
                    box->width = s->table_width;
                }
                if (css_layout_block(s->layout_state, 
                                     &layout, box, 0, 0))
                    return -1;
                box->y = 0;
                box->x = (s->table_width - box->width) / 2;
                s->y += box->height;
            }
            break;
        default:
            break;
        }
        box = box->next;
    }
    return 0;
}

static void layout_table_row_fixed(TableLayout *s, CSSBox *row)
{
    CSSBox *cell;
    CSSState *cell_props;

    /* we only process the first row */
    if (s->row != 0)
        return;

    for(cell = row->u.child.first; cell != NULL; 
        cell = cell->next) {
        cell_props = cell->props;
        if (cell_props->display == CSS_DISPLAY_TABLE_CELL) {
            allocate_column(s);
            /* if a width is specified, we use it */
            if (cell_props->width != CSS_AUTO) {
                /* XXX: margins ? */
                s->cols[s->nb_cols - 1].width_fixed = 1;
                s->cols[s->nb_cols - 1].width = max(cell_props->width,
                                                    s->cols[s->nb_cols - 1].width);
            }
        }
    }
}

/* rounding rule for border which always gives correct sum :
   div2rnd(x, i) + div2rnd(x, i + 1) = x
*/
static inline int div2rnd(int x, int i)
{
    return (x + (i & 1)) / 2;
}

/* we need this function because the default align is baseline */
static inline int is_valign_baseline(int v)
{
    return (v != CSS_VERTICAL_ALIGN_TOP &&
            v != CSS_VERTICAL_ALIGN_BOTTOM &&
            v != CSS_VERTICAL_ALIGN_MIDDLE);
}

static int render_table_row(TableLayout *s, 
                            CSSBox *row)
{
    LayoutOutput layout;
    int x, row_height, col, nb_cols, w, h, baseline;
    CSSBox *cell;
    CSSState *props;
    CSSRect border;

    /* compute horizontal position of cells */
    x = 0;
    col = 0;
    baseline = 0;
    for(cell = row->u.child.first, col = 0; cell != NULL; 
        cell = cell->next) {
        props = cell->props;
        if (props->display == CSS_DISPLAY_TABLE_CELL && 
            col < s->nb_cols) {
            ColStruct *c = &s->cols[col];

            c->cell = cell;
            if (s->border_collapse == CSS_BORDER_COLLAPSE_SEPARATE) {
                border = props->border;
            } else {
                border.x1 = div2rnd(props->border.x1, col);
                border.x2 = div2rnd(props->border.x2, col + 1);
                border.y1 = div2rnd(props->border.x1, s->row);
                border.y2 = div2rnd(props->border.x2, s->row + 1);
            }

            /* set the cell width */
            w = c->width;
            cell->width = w - props->padding.x1 - props->padding.x2 -
                border.x1 - border.x2;
            if (css_layout_block(s->layout_state, &layout, cell, 0, 0))
                return -1;
            h = cell->height + border.y1 + border.y2 + 
                props->padding.y1 + props->padding.y2;
            cell->x = x + s->border_h + border.x1 + props->padding.x1;
            x += w + s->border_h;
            /* align to top */
            cell->y = border.y1 + props->padding.y1;
            /* compute baseline of the row */
            c->vertical_align = props->vertical_align;
            if (is_valign_baseline(c->vertical_align)) {
                baseline = max(baseline, layout.baseline);
                c->baseline = layout.baseline;
            }
            c->height = h;
            col++;
        }
    }
    nb_cols = col;

    /* now compute vertical position of cells if baseline and 
       compute row_height */
    row_height = 0;
    for(col = 0; col < nb_cols; col++) {
        ColStruct *c = &s->cols[col];
        h = c->height;
        /* align to baseline if needed */
        if (h > 0 && is_valign_baseline(c->vertical_align)) {
            int delta = baseline - c->baseline;
            cell = c->cell;
            h += delta;
            cell->padding_top = delta;
            cell->y += delta;
        }
        row_height = max(h, row_height);
    }
    if (row->props->height != CSS_AUTO) {
        row_height = max(row_height, row->props->height);
    }

    /* we know row_height: definitive vertical positionning */
    for(col = 0; col < nb_cols; col++) {
        ColStruct *c = &s->cols[col];
        int delta;

        h = c->height;
        cell = c->cell;
        switch(c->vertical_align) {
        case CSS_VERTICAL_ALIGN_BOTTOM:
            delta = row_height - c->height;
            cell->padding_top = delta;
            cell->y += delta;
            break;
        case CSS_VERTICAL_ALIGN_MIDDLE:
            delta = (row_height - c->height) / 2;
            cell->padding_top = delta;
            cell->y += delta;
            break;
        default:
            break;
        }
        /* compute bottom padding so that we fill the row height */
        cell->padding_bottom = row_height - (h + cell->padding_top);
    }

    row->width = s->table_width;
    row->height = row_height + s->border_v;
    row->x = 0;
    row->y = s->y + s->border_v;
    s->y += row->height;
    return 0;
}

/* implementation of the CSS fixed layout algorithm */
static int css_fixed_layout(TableLayout *tl,
                            CSSBox *table_box)
{
    int nb_auto_cols, available_width, available_width1, i, j, tot_width;
    int cell_width;

    tl->state = TABLE_LAYOUT_COMPUTE_COL_FIXED;
    tl->nb_cols = 0;
    tl->nb_cols_allocated = 0;
    tl->cols = NULL;
    tl->column_index = 0;
    tl->row = 0;
    if (layout_table_recurse(tl, table_box))
        return -1;
    
    /* compute the column widths */
    available_width = table_box->width;
    available_width -= tl->border_h * (tl->nb_cols + 1);
    available_width1 = available_width;
    nb_auto_cols = 0;
    for(i=0;i<tl->nb_cols;i++) {
        if (tl->cols[i].width_fixed)
            available_width -= tl->cols[i].width;
        else
            nb_auto_cols++;
    }
    
    if (nb_auto_cols > 0) {
        cell_width = available_width / nb_auto_cols;
    } else {
        cell_width = 0;
    }

    tot_width = 0;
    for(i=0;i<tl->nb_cols;i++) {
        if (!tl->cols[i].width_fixed)
            tl->cols[i].width = cell_width;
        tot_width += tl->cols[i].width;
    }

    /* modify the widths so that their sum is exactly the table width */
    j = 0;
    while (tot_width < available_width1) {
        while (j < tl->nb_cols && tl->cols[j].width_fixed)
            j++;
        if (j == tl->nb_cols)
            break;
        tl->cols[j].width++;
        tot_width++;
        j++;
    }
    return 0;
}

/* XXX: we currently apply only the 'fixed' algorithm 
   XXX: handle captions
*/
static int css_layout_table(LayoutState *s, LayoutOutput *table_layout,
                            CSSBox *table_box)
{
    TableLayout tl1, *tl = &tl1;
    CSSState *table_props = table_box->props;

    tl->layout_state = s;
    tl->border_collapse = table_props->border_collapse;
    if (tl->border_collapse == CSS_BORDER_COLLAPSE_SEPARATE) {
        tl->border_h = table_props->border_spacing_horizontal;
        tl->border_v = table_props->border_spacing_vertical;
    } else {
        tl->border_h = 0;
        tl->border_v = 0;
    }
    table_layout->margin_top = table_props->margin.y1;
    table_layout->margin_bottom = table_props->margin.y2;

    if (table_props->table_layout == CSS_TABLE_LAYOUT_FIXED || 1) {
        if (css_fixed_layout(tl, table_box)) {
            free(tl->cols);
            return -1;
        }
    }

    /* now we are ready to layout the table ! */
    tl->row = 0;
    tl->y = 0;
    tl->state = TABLE_LAYOUT_RENDER;
    tl->table_width = table_props->width;
    if (layout_table_recurse(tl, table_box)) {
        free(tl->cols);
        return -1;
    }
    tl->y += tl->border_v;
    table_box->height = max(tl->y, table_box->height);

    free(tl->cols);
    return 0;
}

static int css_layout_float(InlineLayout *s, CSSBox *box, 
                            CSSState *props)
{
    LayoutOutput layout;
    LayoutState *l;
    FloatBlock *b;
    int lmargin, rmargin, tmargin, bmargin;

    b = malloc(sizeof(FloatBlock));
    if (!b)
        return 0;
    
    l = s->layout_state;

    /* set the width */
    box->width = props->width;
    
    /* layout the interior */
    if (css_layout_block(l, &layout, box, 0, 0)) {
        free(b);
        return -1;
    }

    /* add the float in the float list */
    b->float_type = props->block_float;
    /* compute the position of the float */
    /* XXX: invalid if multiple floats */

    lmargin = props->margin.x1 + props->border.x1 + props->padding.x1;
    rmargin = props->margin.x2 + props->border.x2 + props->padding.x2;
    tmargin = props->border.y1 + props->padding.y1;
    bmargin = props->border.y2 + props->padding.y2;
    b->box = box;
    b->width = lmargin + box->width + rmargin;
    b->height = tmargin + box->height + bmargin;

    if (b->float_type == CSS_FLOAT_LEFT) {
        box->x = lmargin;
    } else {
        box->x = s->total_width - b->width;
    }
    box->y = s->y + tmargin;

    /* compute absolute position */
    b->x = s->x0 + box->x - lmargin;
    b->y = s->y0 + box->y - tmargin;

    /* add the float in the list */
    b->next = l->first_float;
    l->first_float = b;
    return 0;
}


/* layout the interior of box 'box' with the already computed
   properties 'block_props'. 'width' and 'height' must have
   reasonnable values before calling this function. If height == 0,
   then the box is extended as needed.

   x_parent and y_parent are the absolute coordinates of
   block_box. They are needed only in case of floats blocks.
 */
static int css_layout_block(LayoutState *s, LayoutOutput *block_layout,
                            CSSBox *block_box, int x_parent, int y_parent)
{
    CSSBox *box, *prev_box;
    CSSState *props, *block_props;
    int ymargin, last_ymargin, is_first_box;
    LayoutOutput layout;
    InlineLayout inline_layout, *il = &inline_layout;

    if (s->ctx.abort_func(s->ctx.abort_opaque))
        return -1;
    
    block_props = block_box->props;
#if 0
    {
        printf("layout %s", 
               block_box->tag ? block_box->tag->str : "<null>");
        if (block_box->content_type == CSS_CONTENT_TYPE_BUFFER) 
            printf(" offset=%ld", block_box->u.buffer.start);
        printf("\n");
    }
#endif
    /* put initial values for margins */
    block_layout->margin_top = block_props->margin.y1;
    block_layout->margin_bottom = block_props->margin.y2;
    
    box = block_box->u.child.first;
    if (!box) {
        /* empty block, nothing more to do */
        return 0;
    }
    /* a subset of the inline layout is also used for the block layout */
    il->ctx = &s->ctx;
    il->layout_state = s;
    il->y = 0;
    il->x0 = x_parent;
    il->y0 = y_parent;
    il->total_width = block_box->width;

    prev_box = NULL;
    last_ymargin = 0; /* not used */
    is_first_box = 1;
    while (box != NULL) {
        props = box->props;
        ddprintf("box=%p w=%d disp=%d width=%d w_up=%d width_up=%d\n", 
                 box, box->width, props->display, props->width, 
                 block_box->width, block_props->width);
        if (props->block_float != CSS_FLOAT_NONE) {
            /* float formatting : must have width. display is
               ignored except if set to none */
            if (props->width == CSS_AUTO ||
                props->display == CSS_DISPLAY_NONE)
                goto next;
            if (css_layout_float(il, box, props))
                return -1;
            goto next;
        }
        /* position the box before so that we can pass x_parent and y_parent */
        if (props->display == CSS_DISPLAY_BLOCK ||
            props->display == CSS_DISPLAY_TABLE) {
            if (props->direction == CSS_DIRECTION_LTR)
                box->x = props->margin.x1 + props->border.x1 + props->padding.x1;
            else
                box->x = block_box->width - (props->margin.x2 + props->border.x2 + 
                                             props->padding.x2 - box->width);
            /* XXX: compute y position there, but difficult to do
               because we do not have the complete margin info */
        }

        /* now do the layout, according to the display type */
        switch(props->display) {
        case CSS_DISPLAY_BLOCK:
            if (props->width == CSS_AUTO) {
                box->width = block_box->width - 
                    (props->margin.x1 + props->margin.x2 +
                     props->padding.x1 + props->padding.x2 +
                     props->border.x1 + props->border.x2);
            } else {
                box->width = props->width;
            }
            if (props->width == CSS_AUTO) {
                box->height = 0; /* will be extended later */
            } else {
                box->height = props->height;
            }
            /* XXX: y_parent does not take into account margins ! */
            if (css_layout_block(s, &layout, box,
                                 x_parent + box->x, 
                                 y_parent + il->y + props->border.y1 + props->padding.y1))
                return -1;
            break;
        case CSS_DISPLAY_TABLE:
            if (props->width == CSS_AUTO) {
                box->width = block_box->width - 
                    (props->padding.x1 + props->padding.x2 + 
                     props->border.x1 + props->border.x2);
            } else {
                box->width = props->width;
            }
            if (props->width == CSS_AUTO) {
                box->height = 0; /* will be extended later */
            } else {
                box->height = props->height;
            }
            if (css_layout_table(s, &layout, box))
                return -1;
            break;
        case CSS_DISPLAY_INLINE:
            /* special case : we do the layout for all inline boxes
               which follow the first one */
            {
                CSSBox *first_box;

                /* find the last inline box */
                first_box = box;
                for(;;) {
                    box = box->next;
                    if (box == NULL)
                        break;
                    props = box->props;
                    if (props->display != CSS_DISPLAY_INLINE)
                        break;
                }
                if (css_layout_inline(il, first_box, box))
                    return -1;
                last_ymargin = 0;
            }
            goto next1;
        default:
            dprintf("Unexpected display type : %d\n", props->display);
            goto next;
        case CSS_DISPLAY_NONE:
            goto next;
        }
        /* compute the margin */
        if (is_first_box) {
            block_layout->margin_top = max(block_layout->margin_top, layout.margin_top);
            ymargin = 0; /* the margin is taken into account by the parent block */
        } else {
            ymargin = max(last_ymargin, layout.margin_top);
        }
        last_ymargin = layout.margin_bottom;
        /* compute the box position */
        box->y = il->y + ymargin + props->border.y1 + props->padding.y1;
        box->padding_top = 0;
        box->padding_bottom = 0;

        /* update position for the next box */
        il->y = box->y + box->height + props->border.y2 + props->padding.y2;
    next:
        box = box->next;
    next1:
        is_first_box = 0;
    }
    /* update the bottom margin of the whole block */
    block_layout->margin_bottom = max(block_layout->margin_bottom, 
                                      last_ymargin);
    /* XXX: temporary */
    block_layout->baseline = 0;
    /* update the block height if necessary (not the same as Mozilla
       here) */
    if (il->y > block_box->height)
        block_box->height = il->y;
    return 0;
}

/* bounding box extraction */
/* get document extends & global background infos */

static void css_compute_bbox_block(CSSContext *s,
                                   CSSBox *box,
                                   int x_parent, int y_parent)
{
    CSSBox *tt;
    CSSState *props = box->props;
    int x0, y0;
    
    if (props->visibility == CSS_VISIBILITY_HIDDEN) {
        css_set_rect(&box->bbox, 0, 0, 0, 0);
        return;
    }
    x0 = box->x;
    y0 = box->y;
    x0 += x_parent;
    y0 += y_parent;

    /* update bounding box */
    css_set_rect(&box->bbox,
                 x0 - (props->padding.x1 + props->border.x1),
                 y0 - (props->padding.y1 + box->padding_top + 
                       props->border.y1),
                 x0 + box->width + props->padding.x2 + props->border.x2,
                 y0 + box->height + 
                 (props->padding.y2 + box->padding_bottom + props->border.y2));

    /* now display the content ! */
    if (box->content_type == CSS_CONTENT_TYPE_CHILDS) {
        /* other boxes are inside: display them */
        tt = box->u.child.first;
        while (tt) {
            css_compute_bbox_block(s, tt, x0, y0);
            css_union_rect(&box->bbox, &tt->bbox);
            tt = tt->next;
        }
    }
}

/* main css layout function. Return non zero if interrupted */
int css_layout(CSSContext *s, CSSBox *box, int width,
               CSSAbortFunc abort_func, void *abort_opaque)
{
    LayoutState layout_state;
    LayoutOutput layout;
    int ret;

    s->abort_func = abort_func;
    s->abort_opaque = abort_opaque;
    
    box->width = width;
    layout_state.ctx = *s;
    layout_state.first_float = NULL;
    ret = css_layout_block(&layout_state, &layout, box, 0, 0);
    if (ret)
        return ret;
    /* now compute the bbox of all non hidden boxes */
    css_compute_bbox_block(s, box, 0, 0);
    return 0;
}

/* display utils */

#define MAX_LINE_SIZE 256

int box_get_text(CSSContext *s,
                 unsigned int *line_buf, int max_size, 
                 int *offsets, CSSBox *box)
{
    /* final box with text inside */
    unsigned long offset, offset0;
    unsigned int *q;
    int c, space_collapse, last_space, space;
    NextCharFunc nextc;
    CSSState *props = box->props;

    nextc = get_nextc(box);
    space_collapse = (props->white_space == CSS_WHITE_SPACE_NORMAL ||
                      props->white_space == CSS_WHITE_SPACE_NOWRAP);
    q = line_buf;
    offset = box->u.buffer.start;
    last_space = box->last_space;
    while (offset < box->u.buffer.end) {
        offset0 = offset;
        c = nextc(s->b, &offset);
        space = css_is_space(c);
        if (space_collapse) {
            if (last_space && space)
                continue;
            last_space = space;
        }
        if (space)
            c = ' ';
        if ((q - line_buf) < max_size) {
            if (offsets)
                offsets[q - line_buf] = offset0;
            *q++ = c;
        }
    }
    return q - line_buf;
}

#define BFRAC 16

/* draw nice borders */
static void draw_borders(QEditScreen *scr,
                         int x1, int y1, int x2, int y2, CSSState *props)
{
    int dir, i, t1, t2, u1, v1, u2, v2, u1incr, u2incr, style, w, v;
    unsigned int color, color1, color2;

    for(dir=0;dir<4;dir++) {
        style = props->border_styles[dir];
        if (style == CSS_BORDER_STYLE_NONE ||
            style == CSS_BORDER_STYLE_HIDDEN)
            continue;
        color1 = props->border_colors[dir];
        if (style == CSS_BORDER_STYLE_GROOVE ||
            style == CSS_BORDER_STYLE_RIDGE ||
            style == CSS_BORDER_STYLE_INSET ||
            style == CSS_BORDER_STYLE_OUTSET) {
            /* XXX: better formula ? use luminance ? */
            unsigned int r, g, b, a;
            a = (color1 >> 24) & 0xff;
            r = (color1 >> 16) & 0xff;
            g = (color1 >> 8) & 0xff;
            b = (color1) & 0xff;
            
            r = min(r + 128, 255);
            g = min(g + 128, 255);
            b = min(b + 128, 255);

            color2 = (a << 24) | (r << 16) | (g << 8) | b;
            if ((style == CSS_BORDER_STYLE_INSET && dir >= 2) ||
                (style == CSS_BORDER_STYLE_OUTSET && dir < 2))
                color1 = color2;
        } else {
            color2 = color1;
        }

        w = ((int *)&props->border)[dir];
        if (w <= 0)
            continue;
        switch(dir) {
        case 2:
        case 0:
            u1 = y1;
            u2 = y2;
            v1 = y1 - props->border.y1;
            v2 = y2 + props->border.y2;
            break;
        default:
            u1 = x1;
            u2 = x2;
            v1 = x1 - props->border.x1;
            v2 = x2 + props->border.x2;
            break;
        }
        u1incr = ((v1 - u1) << BFRAC) / w;
        u2incr = ((v2 - u2) << BFRAC) / w;
        u1 = u1 << BFRAC;
        u2 = u2 << BFRAC;

        for(i=0;i<w;i++) {
            u1 += u1incr;
            u2 += u2incr;
            switch(style) {
            case CSS_BORDER_STYLE_DASHED: /* not handled */
            case CSS_BORDER_STYLE_DOTTED: /* not handled */
            case CSS_BORDER_STYLE_SOLID:
            case CSS_BORDER_STYLE_OUTSET:
            case CSS_BORDER_STYLE_INSET:
                color = color1;
                break;
            case CSS_BORDER_STYLE_DOUBLE:
                if (w <= 1 || ((i * 3) / w) != 1) {
                    color = color1;
                } else {
                    continue;
                }
                break;
            case CSS_BORDER_STYLE_RIDGE:
                v = 0;
                goto do_groove;
            case CSS_BORDER_STYLE_GROOVE:
                v = 1;
            do_groove:
                if (dir >= 2)
                    v = 1 - v;
                if (w > 1 && ((i * 2) / w) == v) {
                    color = color1;
                } else {
                    color = color2;
                }
                break;
            default:
                continue;
            }
            t1 = u1 >> BFRAC;
            t2 = u2 >> BFRAC;
            switch(dir) {
            case 0:
                fill_rectangle(scr, x1 - i - 1, t1, 1, t2 - t1, color);
                break;
            case 1:
                fill_rectangle(scr, t1, y1 - i - 1, t2 - t1, 1, color);
                break;
            case 2:
                fill_rectangle(scr, x2 + i, t1, 1, t2 - t1, color);
                break;
            default:
                fill_rectangle(scr, t1, y2 + i, t2 - t1, 1, color);
                break;
            }
        }
    }
}


static void box_display_text(CSSContext *s, CSSBox *box, int x0, int y0)
{
    CSSState *props = box->props;
    QEditScreen *scr = s->screen;
    unsigned int line_buf[MAX_LINE_SIZE];
    unsigned int glyphs[MAX_LINE_SIZE];
    int offsets[MAX_LINE_SIZE + 1], *offsets_ptr;
    unsigned int char_to_glyph_pos[MAX_LINE_SIZE], *ctg_ptr;
    int len, x, i, p, offset0, len1, w;
    QEFont *font;
    CSSColor color;

    if 
#if 0
        (s->selection_end > s->selection_start &&
        box->content_type == CSS_CONTENT_TYPE_BUFFER &&
        !(box->u.buffer.end <= s->selection_start ||
          box->u.buffer.start >= s->selection_end)) 
#else
            (box->content_type == CSS_CONTENT_TYPE_BUFFER)
#endif
    {
        /* more complicated selection highlighting */
        offsets_ptr = offsets;
        ctg_ptr = char_to_glyph_pos;
    } else {
        offsets_ptr = NULL;
        ctg_ptr = NULL;
    }
        
    len1 = box_get_text(s, line_buf, MAX_LINE_SIZE, offsets_ptr, box);
    
    len = unicode_to_glyphs(glyphs, ctg_ptr, MAX_LINE_SIZE, line_buf, len1, 
                            box->embedding_level & 1);
    if (len > 0) {
        font = css_select_font(scr, props);
        if (!offsets_ptr) {
            /* fast code */
            draw_text(scr, font,
                      x0, y0 + font->ascent, glyphs, len, props->color);
        } else {
            /* slower and more complicated code for selection handling */
            offsets[len1] = box->u.buffer.end;
            x = x0;
            for(i=0;i<len;i++) {
                p = char_to_glyph_pos[i];
                offset0 = offsets[p];
                w = glyph_width(scr, font, glyphs[i]);
                if (offset0 >= s->selection_start &&
                    offset0 < s->selection_end) {
                    color = qe_styles[QE_STYLE_SELECTION].bg_color;
                    fill_rectangle(scr, x, y0, 
                                   w, font->ascent + font->descent, color);
                }
                x += w;
            }

            x = x0;
            for(i=0;i<len;i++) {
                p = char_to_glyph_pos[i];
                offset0 = offsets[p];
                if (offset0 >= s->selection_start &&
                    offset0 < s->selection_end)
                    color = qe_styles[QE_STYLE_SELECTION].fg_color;
                else
                    color = props->color;
                draw_text(scr, font,
                          x, y0 + font->ascent, glyphs + i, 1, color);
                w = glyph_width(scr, font, glyphs[i]);
                x += w;
            }
        }
    }
}

static void css_display_block(CSSContext *s, 
                              CSSBox *box, CSSState *props_parent,
                              CSSRect *clip_box, int x_parent, int y_parent)
{
    CSSState *props;
    int x0, y0, x1, y1, x2, y2;
    CSSBox *tt;
    QEditScreen *scr = s->screen;
    CSSRect old_clip;

    /* eval the properties for this box */
    props = box->props;

    if (props->visibility == CSS_VISIBILITY_HIDDEN)
        return;

    /* fast clip test */
    if (!css_is_inter_rect(&box->bbox, clip_box))
        return;

    x0 = box->x;
    y0 = box->y;
    x0 += x_parent;
    y0 += y_parent;

    x1 = x0 - props->padding.x1;
    y1 = y0 - (props->padding.y1 + box->padding_top);
    x2 = x0 + box->width + props->padding.x2;
    y2 = y0 + box->height + (props->padding.y2 + box->padding_bottom);

    /* background + padding */
    if (props->bgcolor != COLOR_TRANSPARENT) {
        if (!s->bg_drawn) {
            /* special case: the first rectangle takes all the
               displayed area (.e.g. <BODY> case) */
            fill_rectangle(scr, s->bg_rect.x1, s->bg_rect.y1, 
                           s->bg_rect.x2 - s->bg_rect.x1, 
                           s->bg_rect.y2 - s->bg_rect.y1, props->bgcolor);
            s->bg_drawn = 1;
        } else {
            fill_rectangle(scr, x1, y1, x2 - x1, y2 - y1, props->bgcolor);
        }
    }

    /* borders */
    if (s->media != CSS_MEDIA_TTY)
        draw_borders(scr, x1, y1, x2, y2, props);

    if (props->overflow == CSS_OVERFLOW_HIDDEN) {
        CSSRect r;
        r.x1 = x0;
        r.y1 = x0;
        r.x2 = x0 + box->width;
        r.y2 = x0 + box->height;
        push_clip_rectangle(scr, &old_clip, &r);
    }

    /* now display the content ! */
    switch(box->content_type) {
    case CSS_CONTENT_TYPE_CHILDS:
        /* other boxes are inside: display them */
        tt = box->u.child.first;
        while (tt) {
            css_display_block(s, tt, props, clip_box, x0, y0);
            tt = tt->next;
        }
        break;
    case CSS_CONTENT_TYPE_IMAGE:
        {
            CSSState img_props;
            int i;
            if (s->media != CSS_MEDIA_TTY) {
                /* draw something inside the image content box */
                img_props.border.x1 = 1;
                img_props.border.y1 = 1;
                img_props.border.x2 = 1;
                img_props.border.y2 = 1;
                for(i=0;i<4;i++) {
                    img_props.border_colors[i] = QERGB(0, 0, 0);
                    img_props.border_styles[i] = CSS_BORDER_STYLE_INSET;
                }
                draw_borders(scr, x0, y0, 
                             x0 + box->width - 1, 
                             y0 + box->height - 1, &img_props);
            }
        }
        break;
    default:
        /* final box with text inside */
        box_display_text(s, box, x0, y0);
        break;
    }

    if (props->overflow == CSS_OVERFLOW_HIDDEN) {
        set_clip_rectangle(scr, &old_clip);
    }
#if 0
    {
        CSSColor color = 0xffffff;
        fill_rectangle(scr, x1, y1, x2 - x1, 1, color);
        fill_rectangle(scr, x1, y2, x2 - x1, 1, color);
        fill_rectangle(scr, x1, y1, 1, y2 - y1, color);
        fill_rectangle(scr, x2, y1, 1, y2 - y1, color);
    }
#endif    
}

/* dx & dy are added to each coordinates to do scrolling. 'clip_box'
   is a hint to optimize drawing */
void css_display(CSSContext *s, CSSBox *box, 
                 CSSRect *clip_box, int dx, int dy)
{
    CSSState props1, *default_props = &props1;
    CSSRect clip1;

    /* express the clip box in document coordinates because it is
       tested against the bounding boxes */
    css_set_rect(&clip1, 
                 clip_box->x1 - dx, clip_box->y1 - dy,
                 clip_box->x2 - dx, clip_box->y2 - dy);
    set_default_props(s, default_props);
    s->bg_rect = *clip_box;
    s->bg_drawn = 0;
    css_display_block(s, box, default_props, &clip1, dx, dy);
}

/* get the cursor position inside a box */
typedef struct CSSCursorState {
    CSSContext ctx;
    CSSRect cursor_pos;
    CSSBox *box;
    int x0, y0;
    int dirc;
    int offset;
} CSSCursorState;

static int css_get_cursor_func(void *opaque, 
                               CSSBox *box, int x0, int y0)
{
    CSSCursorState *s = opaque;
    unsigned int line_buf[MAX_LINE_SIZE];
    unsigned int glyphs[MAX_LINE_SIZE];
    int offsets[MAX_LINE_SIZE+1];
    unsigned int char_to_glyph_pos[MAX_LINE_SIZE];
    int posc, x, i, len, w, eol;
    QEditScreen *scr = s->ctx.screen;
    QEFont *font;
    CSSState *props;

    props = box->props;
    /* XXX: cannot put cursor in empty box */
    if (box->height == 0 || box->content_type != CSS_CONTENT_TYPE_BUFFER)
        return 0;

    eol = (box->content_eol != 0);
    if (!(s->offset >= box->u.buffer.start &&
          s->offset < (box->u.buffer.end + eol)))
            return 0;

    /* special case for eol */
    if (s->offset == box->u.buffer.end) {
        /* get eol width */
        font = css_select_font(s->ctx.screen, props);
        w = glyph_width(s->ctx.screen, font, '$');
        if (box->embedding_level & 1) {
            /* right to left : cursor on the left */
            x = -w;
        } else {
            x = box->width;
        }
        goto found;
    }
    
    /* get the text and get the cursor position */
    len = box_get_text(&s->ctx, line_buf, MAX_LINE_SIZE, offsets, box);
    offsets[len] = box->u.buffer.end;
    
    for(i=0;i<len;i++) {
        if (s->offset >= offsets[i] && s->offset < offsets[i + 1]) {
            posc = i;
            goto found1;
        }
    }
    /* should never happen */
    return 0;
 found1:
    len = unicode_to_glyphs(glyphs, char_to_glyph_pos, MAX_LINE_SIZE, 
                            line_buf, len, box->embedding_level & 1);
    posc = char_to_glyph_pos[posc];
    
    font = css_select_font(scr, props);
    
    x = 0;
    for(i=0;i<posc;i++) {
        w = glyph_width(scr, font, glyphs[i]);
        x += w;
    }
    w = glyph_width(scr, font, glyphs[i]);
    
    /* cursor found : give its position */
 found:
    s->box = box;
    s->x0 = x0;
    s->y0 = y0;
    s->cursor_pos.x1 = x0 + x;
    s->cursor_pos.y1 = y0;
    s->cursor_pos.x2 = x0 + x + w;
    s->cursor_pos.y2 = y0 + box->height;
    s->dirc = box->embedding_level & 1;
    return 1;
}

int css_get_cursor_pos(CSSContext *s, CSSBox *box, 
                       CSSBox **box_ptr, int *x0_ptr, int *y0_ptr,
                       CSSRect *cursor_ptr, int *dir_ptr, 
                       int offset, int x0, int y0)
{
    CSSCursorState cursor_state;

    cursor_state.ctx = *s;
    cursor_state.offset = offset;
    if (css_box_iterate(s, box, x0, y0, &cursor_state, css_get_cursor_func)) {
        *cursor_ptr = cursor_state.cursor_pos;
        *dir_ptr = cursor_state.dirc;
        if (box_ptr)
            *box_ptr = cursor_state.box;
        if (x0_ptr)
            *x0_ptr = cursor_state.x0;
        if (y0_ptr)
            *y0_ptr = cursor_state.y0;
        return 1;
    } else {
        return 0;
    }
}

static int css_box_iterate_recurse(CSSContext *s, 
                                   CSSBox *box,
                                   int x_parent, int y_parent, void *opaque,
                                   CSSIterateFunc iterate_func)
{
    int x0, y0;
    CSSBox *tt;

    x0 = x_parent + box->x;
    y0 = y_parent + box->y;

    if (box->content_type == CSS_CONTENT_TYPE_CHILDS) {
        tt = box->u.child.first;
        while (tt) {
            if (css_box_iterate_recurse(s, tt, x0, y0, opaque, iterate_func))
                return 1;
            tt = tt->next;
        }
    } else if (box->content_type == CSS_CONTENT_TYPE_BUFFER) {
        return iterate_func(opaque, box, x0, y0);
    }
    return 0;
}

int css_box_iterate(CSSContext *s, CSSBox *box, 
                    int x_parent, int y_parent, void *opaque, 
                    CSSIterateFunc iterate_func)
{
    return css_box_iterate_recurse(s, box, x_parent, y_parent, 
                                   opaque, iterate_func);
}

/* return the offset of the closest char of x position.  */
int css_get_offset_pos(CSSContext *s, CSSBox *box, int xc, int dir)
{
    unsigned int line_buf[MAX_LINE_SIZE];
    unsigned int glyphs[MAX_LINE_SIZE];
    int offsets[MAX_LINE_SIZE];
    unsigned int char_to_glyph_pos[MAX_LINE_SIZE];
    int x, d, dmin, posc, len, i, w;
    QEFont *font;
    CSSState *props;

    assert (box->content_type == CSS_CONTENT_TYPE_BUFFER);
    props = box->props;
    
    /* get the text and get the cursor position */
    len = box_get_text(s, line_buf, MAX_LINE_SIZE, offsets, box);
    len = unicode_to_glyphs(glyphs, char_to_glyph_pos, MAX_LINE_SIZE, 
                            line_buf, len, box->embedding_level & 1);
        
    /* XXX: store font properties in box */
    font = css_select_font(s->screen, props);
        
    dmin = MAXINT;
    x = 0;
    posc = -1;
    for(i=0;i<len;i++) {
        if (dir == 0 ||
            (dir > 0 && x > xc) ||
            (dir < 0 && x < xc)) {
            d = abs(x - xc);
            if (d < dmin) {
                dmin = d;
                posc = i;
            }
        }
        w = glyph_width(s->screen, font, glyphs[i]);
        x += w;
    }
    /* eol handling */
    if (box->content_eol) {
        /* if right to left, take it into account */
        if (box->embedding_level & 1) {
            w = glyph_width(s->screen, font, '$');
            x = -w;
        }
        if (dir == 0 ||
            (dir > 0 && x > xc) ||
            (dir < 0 && x < xc)) {
            d = abs(x - xc);
            if (d < dmin) {
                return box->u.buffer.end;
            }
        }
    }
    /* no matching position found */
    if (posc < 0)
        return -1;

    /* compute offset */
    if (box->embedding_level & 1)
        posc = len - 1 - posc;
    for(i=0;i<len;i++) {
        if (posc == char_to_glyph_pos[i]) {
            return offsets[i];
        }
    }
    return -1;
}

/* for debugging */
#if defined(DEBUG)

void css_dump_box(CSSBox *box, int level)
{
    int i;
    CSSBox *b;
    const char *tag;

    for(i=0;i<level;i++) 
        printf(" ");
    if (box->tag == CSS_ID_NIL) {
        tag = "anon";
    } else {
        tag = css_ident_str(box->tag);
    }
    printf("<%s x=%d y=%d w=%d h=%d el=%d>\n", 
           tag, box->x, box->y, box->width, box->height, box->embedding_level);

    switch(box->content_type) {
    case CSS_CONTENT_TYPE_CHILDS:
        b = box->u.child.first;
        while (b != NULL) {
            css_dump_box(b, level + 1);
            b = b->next;
        }
        break;
    case CSS_CONTENT_TYPE_BUFFER:
        for(i=0;i<level + 1;i++) 
            printf(" ");
        printf("[offs=%lu %lu]\n",
               box->u.buffer.start, box->u.buffer.end);
        break;
    case CSS_CONTENT_TYPE_STRING:
        {
            unsigned long ptr;
            for(i=0;i<level + 1;i++) 
                printf(" ");
            printf("'");
            for(ptr=box->u.buffer.start; ptr < box->u.buffer.end; ptr++)
                printf("%c", *(unsigned char *)ptr);
            printf("'\n");
        }
        break;
    case CSS_CONTENT_TYPE_IMAGE:
        printf("[IMAGE]\n");
        break;
    }
    for(i=0;i<level;i++) 
        printf(" ");
    printf("</%s>\n", tag);
}

void css_dump(CSSBox *box)
{
    css_dump_box(box, 0);
}
#endif

/* box handling API */

/* create a new box.
   WARNING: the tag and the attributes are freed when the box is deleted 
 */
CSSBox *css_new_box(CSSIdent tag, CSSAttribute *attrs)
{
    CSSBox *box;

    box = malloc(sizeof(CSSBox));
    if (!box)
        return NULL;
    memset(box, 0, sizeof(CSSBox));
    box->tag = tag;
    box->attrs = attrs;
    return box;
}

CSSBox *css_add_box(CSSBox *parent_box, CSSBox *box)
{
    if (parent_box->content_type != CSS_CONTENT_TYPE_CHILDS) {
        dprintf("error: adding to a terminal box\n");
        return NULL;
    }
    if (!parent_box->u.child.first)
        parent_box->u.child.first = box;
    else
        parent_box->u.child.last->next = box;
    parent_box->u.child.last = box;
    box->parent = parent_box;
    return box;
}

/* delete a box and all boxes after and inside */
/* XXX: free generated content ! */
void css_delete_box(CSSBox *box)
{
    CSSBox *box1;
    CSSAttribute *a1, *a;
    CSSProperty *p1, *p;

    while (box != NULL) {
        if (box->content_type == CSS_CONTENT_TYPE_CHILDS) {
            css_delete_box(box->u.child.first);
        }
        box1 = box->next;
        a = box->attrs;
        while (a != NULL) {
            a1 = a->next;
            free(a);
            a = a1;
        }
        p = box->properties;
        while (p != NULL) {
            p1 = p->next;
            free(p);
            p = p1;
        }
        free(box);
        box = box1;
    }
}

void css_set_text_buffer(CSSBox *box,
                         int offset1, int offset2, int eol)
{
    box->content_type = CSS_CONTENT_TYPE_BUFFER;
    box->content_eol = eol;
    box->u.buffer.start = offset1;
    box->u.buffer.end = offset2;
}

/* note: the string is reallocated */
void css_set_text_string(CSSBox *box, const char *string)
{
    int len;
    char *str;

    box->content_type = CSS_CONTENT_TYPE_STRING;
    str = strdup(string);
    len = strlen(string);
    box->u.buffer.start = (unsigned long)str;
    box->u.buffer.end = (unsigned long)str + len;
}

void css_set_child_box(CSSBox *parent_box, CSSBox *box)
{
    parent_box->content_type = CSS_CONTENT_TYPE_CHILDS;
    parent_box->u.child.first = box;
    parent_box->u.child.last = box;
    box->parent = parent_box;
}

/* if 'box' is not a box suitable to have child, transform it into a
   such a box */
void css_make_child_box(CSSBox *box)
{
    CSSBox *box1;

    if (box->content_type != CSS_CONTENT_TYPE_CHILDS) {
        /* the box already contains text : we create a subbox cloning the parent box */
        box1 = css_new_box(CSS_ID_NIL, NULL);
        box1->u.buffer.start = box->u.buffer.start;
        box1->u.buffer.end = box->u.buffer.end;
        box1->content_type = box->content_type;
        box->content_type = CSS_CONTENT_TYPE_CHILDS;
        box->u.child.first = box1;
        box->u.child.last = box1;
        box1->parent = box;
    }
}

CSSContext *css_new_document(QEditScreen *screen,
                             EditBuffer *b)
{
    CSSContext *s;

    s = malloc(sizeof(CSSContext));
    if (!s)
        return NULL;
    memset(s, 0, sizeof(CSSContext));
    s->style_sheet = NULL;
    s->screen = screen;
    s->b = b;
    s->media = screen->media; /* we copy it so that it can be changed
                                 if needed */
    if (s->media == CSS_MEDIA_TTY) {
        s->px_size = (int)(CSS_TTY_PX_SIZE * CSS_LENGTH_FRAC_BASE);
        s->dots_per_inch = CSS_TTY_DPI;
    } else {
        s->px_size = (int)(CSS_SCREEN_PX_SIZE * CSS_LENGTH_FRAC_BASE);
        s->dots_per_inch = CSS_SCREEN_DPI;
    }
    return s;
}

void css_delete_document(CSSContext *s)
{
    int i;
    CSSState *props, *props_next;

    for(i=0;i<PROPS_HASH_SIZE;i++) {
        for(props = s->hash_props[i]; props != NULL; props = props_next) {
            props_next = props->hash_next;
            free_props(props);
        }
    }
    if (s->style_sheet) {
        css_free_style_sheet(s->style_sheet);
    }
    free(s);
}

/* must be called before using any css functions */
void css_init(void)
{
    css_init_idents();
}
