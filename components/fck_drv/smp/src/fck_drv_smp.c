/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file fck_drv_smp.c
 * @brief SMP's packets, frames and CBOR. See fck_drv_smp.h.
 */
#include "fck_drv_smp.h"

#include <string.h>

#define OP_READ   0U
#define OP_WRITE  2U
#define GRP_OS    0U
#define GRP_IMG   1U
#define ID_ECHO   0U
#define ID_RESET  5U
#define ID_STATE  0U
#define ID_UPLOAD 1U
#define HDR       8U
#define ECHO_MAX  64U
#define DEPTH_MAX 8

/* ---- CRC and base64 ------------------------------------------------------------- */

static uint16_t crc16_xmodem(const uint8_t *p, size_t n)
{
    uint16_t c = 0U;
    for ( size_t k = 0U; k < n; k++ )
    {
        c ^= (uint16_t)((uint16_t)p[k] << 8);
        for ( int i = 0; 8 > i; i++ )
        {
            c = (c & 0x8000U) ? (uint16_t)((c << 1) ^ 0x1021U) : (uint16_t)(c << 1);
        }
    }
    return c;
}

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static size_t b64_encode(const uint8_t *in, size_t n, uint8_t *out)
{
    size_t o = 0U;
    for ( size_t i = 0U; i < n; i += 3U )
    {
        uint32_t v = (uint32_t)in[i] << 16;
        if ( (i + 1U) < n )
        {
            v |= (uint32_t)in[i + 1U] << 8;
        }
        if ( (i + 2U) < n )
        {
            v |= in[i + 2U];
        }
        out[o++] = (uint8_t)B64[(v >> 18) & 63U];
        out[o++] = (uint8_t)B64[(v >> 12) & 63U];
        out[o++] = ((i + 1U) < n) ? (uint8_t)B64[(v >> 6) & 63U] : (uint8_t)'=';
        out[o++] = ((i + 2U) < n) ? (uint8_t)B64[v & 63U] : (uint8_t)'=';
    }
    return o;
}

static int b64_value(uint8_t c)
{
    if ( ('A' <= c) && ('Z' >= c) )
    {
        return c - 'A';
    }
    if ( ('a' <= c) && ('z' >= c) )
    {
        return c - 'a' + 26;
    }
    if ( ('0' <= c) && ('9' >= c) )
    {
        return c - '0' + 52;
    }
    if ( '+' == c )
    {
        return 62;
    }
    if ( '/' == c )
    {
        return 63;
    }
    return -1;
}

/* Whole quads only, '=' only at the end. Returns false for anything else. */
static bool b64_decode(const uint8_t *in, size_t n, uint8_t *out, size_t cap, size_t *got)
{
    if ( 0U != (n % 4U) )
    {
        return false;
    }
    size_t o = 0U;
    for ( size_t i = 0U; i < n; i += 4U )
    {
        int    v[4];
        size_t pad = 0U;
        for ( size_t k = 0U; 4U > k; k++ )
        {
            if ( ('=' == in[i + k]) && ((i + 4U) == n) && (2U <= k) )
            {
                v[k] = 0;
                pad++;
            }
            else if ( (0U < pad) || (0 > (v[k] = b64_value(in[i + k]))) )
            {
                return false;
            }
            else
            {
                /* a base64 digit, in v[k] */
            }
        }
        uint32_t const w     = ((uint32_t)v[0] << 18) | ((uint32_t)v[1] << 12) | ((uint32_t)v[2] << 6) | (uint32_t)v[3];
        size_t const   bytes = 3U - pad;
        if ( (o + bytes) > cap )
        {
            return false;
        }
        out[o++] = (uint8_t)(w >> 16);
        if ( 1U < bytes )
        {
            out[o++] = (uint8_t)(w >> 8);
        }
        if ( 2U < bytes )
        {
            out[o++] = (uint8_t)w;
        }
    }
    *got = o;
    return true;
}

/* ---- A little CBOR out ------------------------------------------------------------ */

typedef struct
{
    uint8_t *p;
    size_t   n;
    size_t   cap;
    bool     over;
} wr_t;

static void put(wr_t *w, uint8_t b)
{
    if ( w->n < w->cap )
    {
        w->p[w->n++] = b;
    }
    else
    {
        w->over = true;
    }
}

static void head(wr_t *w, uint8_t major, uint32_t v)
{
    uint8_t const m = (uint8_t)(major << 5);
    if ( 24U > v )
    {
        put(w, (uint8_t)(m | v));
    }
    else if ( 0xFFU >= v )
    {
        put(w, (uint8_t)(m | 24U));
        put(w, (uint8_t)v);
    }
    else if ( 0xFFFFU >= v )
    {
        put(w, (uint8_t)(m | 25U));
        put(w, (uint8_t)(v >> 8));
        put(w, (uint8_t)v);
    }
    else
    {
        put(w, (uint8_t)(m | 26U));
        for ( int s = 24; 0 <= s; s -= 8 )
        {
            put(w, (uint8_t)(v >> s));
        }
    }
}

static void bytes(wr_t *w, uint8_t major, const uint8_t *b, size_t n)
{
    head(w, major, (uint32_t)n);
    for ( size_t k = 0U; k < n; k++ )
    {
        put(w, b[k]);
    }
}

static void text(wr_t *w, const char *s)
{
    bytes(w, 3U, (const uint8_t *)s, strlen(s));
}

static void boolean(wr_t *w, bool v)
{
    put(w, v ? 0xF5U : 0xF4U);
}

/* The header in front of what the writer @p w wrote at pkt + HDR. */
static kode_status_t seal(fck_drv_smp_request_t *r, const wr_t *w, uint8_t op, uint16_t grp,
                          uint8_t seq, uint8_t id)
{
    if ( w->over )
    {
        r->len = 0U;
        return KODE_DENIED;
    }
    r->pkt[0] = op;
    r->pkt[1] = 0U;
    r->pkt[2] = (uint8_t)(w->n >> 8);
    r->pkt[3] = (uint8_t)w->n;
    r->pkt[4] = (uint8_t)(grp >> 8);
    r->pkt[5] = (uint8_t)grp;
    r->pkt[6] = seq;
    r->pkt[7] = id;
    r->len    = HDR + w->n;
    return KODE_OK;
}

static wr_t body(fck_drv_smp_request_t *r)
{
    wr_t w = { .p = r->pkt + HDR, .cap = sizeof(r->pkt) - HDR };
    return w;
}

kode_status_t fck_drv_smp_request_echo(fck_drv_smp_request_t *r, uint8_t seq, const char *s)
{
    if ( (NULL == r) || (NULL == s) || (ECHO_MAX < strlen(s)) )
    {
        return KODE_DENIED;
    }
    wr_t w = body(r);
    head(&w, 5U, 1U);
    text(&w, "d");
    text(&w, s);
    return seal(r, &w, OP_WRITE, GRP_OS, seq, ID_ECHO);
}

kode_status_t fck_drv_smp_request_state(fck_drv_smp_request_t *r, uint8_t seq)
{
    if ( NULL == r )
    {
        return KODE_DENIED;
    }
    wr_t w = body(r);
    head(&w, 5U, 0U);
    return seal(r, &w, OP_READ, GRP_IMG, seq, ID_STATE);
}

kode_status_t fck_drv_smp_request_upload(fck_drv_smp_request_t *r, uint8_t seq, const uint8_t *img, size_t len,
                                         size_t off, size_t *took)
{
    if ( (NULL == r) || (NULL == img) || (NULL == took) || (0U == len) || (off >= len) )
    {
        return KODE_DENIED;
    }
    size_t const k = (FCK_DRV_SMP_CHUNK > (len - off)) ? len - off : FCK_DRV_SMP_CHUNK;
    wr_t         w = body(r);
    head(&w, 5U, (0U == off) ? 4U : 2U);
    if ( 0U == off )
    {
        text(&w, "image");
        head(&w, 0U, 0U);
        text(&w, "len");
        head(&w, 0U, (uint32_t)len);
    }
    text(&w, "off");
    head(&w, 0U, (uint32_t)off);
    text(&w, "data");
    bytes(&w, 2U, img + off, k);
    kode_status_t const st = seal(r, &w, OP_WRITE, GRP_IMG, seq, ID_UPLOAD);
    if ( KODE_OK == st )
    {
        *took = k;
    }
    return st;
}

kode_status_t fck_drv_smp_request_test(fck_drv_smp_request_t *r, uint8_t seq, const uint8_t *hash,
                                       size_t hash_len)
{
    if ( (NULL == r) || (NULL == hash) || (0U == hash_len) || (FCK_DRV_SMP_HASH_MAX < hash_len) )
    {
        return KODE_DENIED;
    }
    wr_t w = body(r);
    head(&w, 5U, 2U);
    text(&w, "hash");
    bytes(&w, 2U, hash, hash_len);
    text(&w, "confirm");
    boolean(&w, false);
    return seal(r, &w, OP_WRITE, GRP_IMG, seq, ID_STATE);
}

kode_status_t fck_drv_smp_request_confirm(fck_drv_smp_request_t *r, uint8_t seq)
{
    if ( NULL == r )
    {
        return KODE_DENIED;
    }
    wr_t w = body(r);
    head(&w, 5U, 1U);
    text(&w, "confirm");
    boolean(&w, true);
    return seal(r, &w, OP_WRITE, GRP_IMG, seq, ID_STATE);
}

kode_status_t fck_drv_smp_request_reset(fck_drv_smp_request_t *r, uint8_t seq)
{
    if ( NULL == r )
    {
        return KODE_DENIED;
    }
    wr_t w = body(r);
    head(&w, 5U, 0U);
    return seal(r, &w, OP_WRITE, GRP_OS, seq, ID_RESET);
}

size_t fck_drv_smp_frame(const fck_drv_smp_request_t *r, uint8_t *out, size_t cap)
{
    if ( (NULL == r) || (NULL == out) || (HDR > r->len) || (FCK_DRV_SMP_PACKET_MAX < r->len) )
    {
        return 0U;
    }
    uint8_t raw[FCK_DRV_SMP_PACKET_MAX + 4U];
    uint8_t b64[((FCK_DRV_SMP_PACKET_MAX + 4U + 2U) / 3U) * 4U];
    raw[0] = (uint8_t)((r->len + 2U) >> 8);
    raw[1] = (uint8_t)(r->len + 2U);
    (void)memcpy(raw + 2, r->pkt, r->len);
    uint16_t const c = crc16_xmodem(r->pkt, r->len);
    raw[2U + r->len] = (uint8_t)(c >> 8);
    raw[3U + r->len] = (uint8_t)c;
    size_t const n   = b64_encode(raw, r->len + 4U, b64);
    size_t       o   = 0U;
    for ( size_t off = 0U; off < n; off += FCK_DRV_SMP_BASE64_PER )
    {
        size_t const k = (FCK_DRV_SMP_BASE64_PER > (n - off)) ? n - off : FCK_DRV_SMP_BASE64_PER;
        if ( (o + k + 3U) > cap )
        {
            return 0U;
        }
        out[o++] = (0U == off) ? 0x06U : 0x04U;
        out[o++] = (0U == off) ? 0x09U : 0x14U;
        (void)memcpy(out + o, b64 + off, k);
        o += k;
        out[o++] = '\n';
    }
    return o;
}

/* ---- Reading the wire ------------------------------------------------------------- */

void fck_drv_smp_receive_init(fck_drv_smp_receive_t *rx)
{
    if ( NULL != rx )
    {
        (void)memset(rx, 0, sizeof(*rx));
    }
}

static bool starts(uint8_t a, uint8_t b)
{
    return ((0x06U == a) && (0x09U == b)) || ((0x04U == a) && (0x14U == b));
}

/* One whole line that starts as a frame's piece does. */
static size_t rx_line(fck_drv_smp_receive_t *rx, uint8_t *out, size_t cap)
{
    if ( 0x06U == rx->line[0] )
    {
        rx->in_pkt = true;
        rx->an     = 0U;
    }
    else if ( !rx->in_pkt )
    {
        rx->dropped++;
        return 0U;
    }
    else
    {
        /* the rest of the packet being read */
    }
    size_t k = rx->ln - 2U;
    while ( (0U < k) && ('\r' == rx->line[2U + k - 1U]) )
    {
        k--;
    }
    size_t got = 0U;
    if ( !b64_decode(rx->line + 2, k, rx->acc + rx->an, sizeof(rx->acc) - rx->an, &got) )
    {
        rx->dropped++;
        rx->in_pkt = false;
        return 0U;
    }
    rx->an += got;
    if ( 2U > rx->an )
    {
        return 0U;
    }
    size_t const want = (((size_t)rx->acc[0] << 8) | rx->acc[1]) + 2U;
    if ( ((HDR + 4U) > want) || (want > sizeof(rx->acc)) )
    {
        rx->dropped++;
        rx->in_pkt = false;
        return 0U;
    }
    if ( rx->an < want )
    {
        return 0U;
    }
    rx->in_pkt         = false;
    size_t const   pn  = want - 4U;
    uint16_t const crc = (uint16_t)(((uint16_t)rx->acc[want - 2U] << 8) | rx->acc[want - 1U]);
    if ( (rx->an != want) || (crc16_xmodem(rx->acc + 2, pn) != crc) || (pn > cap) )
    {
        rx->dropped++;
        return 0U;
    }
    (void)memcpy(out, rx->acc + 2, pn);
    return pn;
}

size_t fck_drv_smp_receive_byte(fck_drv_smp_receive_t *rx, uint8_t b, uint8_t *out, size_t cap)
{
    if ( (NULL == rx) || (NULL == out) )
    {
        return 0U;
    }
    uint8_t const prev = rx->prev;
    rx->prev           = b;
    if ( starts(prev, b) )
    {
        /* A piece starts here, whatever came before it on the line: the
         * firmware's shell may have left its prompt. Neither byte is base64's,
         * nor text the firmware writes. */
        rx->line[0] = prev;
        rx->line[1] = b;
        rx->ln      = 2U;
        rx->over    = false;
        return 0U;
    }
    if ( '\n' != b )
    {
        if ( rx->ln < sizeof(rx->line) )
        {
            rx->line[rx->ln++] = b;
        }
        else
        {
            rx->over = true;
        }
        return 0U;
    }
    size_t n = 0U;
    if ( !rx->over && (2U <= rx->ln) && starts(rx->line[0], rx->line[1]) )
    {
        n = rx_line(rx, out, cap);
    }
    rx->ln   = 0U;
    rx->over = false;
    return n;
}

/* ---- The text between the packets ------------------------------------------------ */

#define TEXT_PROMPT "uart:~$ "

void fck_drv_smp_text_init(fck_drv_smp_text_t *t)
{
    if ( NULL != t )
    {
        (void)memset(t, 0, sizeof(*t));
    }
}

static bool text_starts(const char *p, const char *word)
{
    return 0 == strncmp(p, word, strlen(word));
}

/* MCUboot's name anywhere in @p p, in either case. */
static bool text_names_mcuboot(const char *p)
{
    static const char lower[] = "mcuboot";
    static const char upper[] = "MCUBOOT";
    for ( size_t i = 0U; '\0' != p[i]; i++ )
    {
        size_t k = 0U;
        while ( ('\0' != lower[k]) && ((p[i + k] == lower[k]) || (p[i + k] == upper[k])) )
        {
            k++;
        }
        if ( '\0' == lower[k] )
        {
            return true;
        }
    }
    return false;
}

static fck_drv_smp_line_t text_line(fck_drv_smp_text_t *t, char *out, size_t cap)
{
    bool const frame = t->frame;
    size_t     end   = t->n;
    size_t     at    = 0U;
    t->line[end]     = '\0';
    t->n             = 0U;
    t->esc           = 0U;
    t->frame         = false;
    while ( ' ' == t->line[at] )
    {
        at++;
    }
    while ( text_starts(&t->line[at], TEXT_PROMPT) )
    {
        at += sizeof(TEXT_PROMPT) - 1U;
    }
    while ( (end > at) && (' ' == t->line[end - 1U]) )
    {
        end--;
    }
    t->line[end]        = '\0';
    const char *const p = &t->line[at];
    if ( frame || (end == at) || text_starts(p, "*** Using") )
    {
        return FCK_DRV_SMP_LINE_NONE;
    }
    if ( text_names_mcuboot(p) )
    {
        return FCK_DRV_SMP_LINE_BOOTLOADER;
    }
    if ( text_starts(p, "*** Booting") )
    {
        return FCK_DRV_SMP_LINE_BANNER;
    }
    if ( (NULL != out) && (0U < cap) )
    {
        (void)strncpy(out, p, cap - 1U);
        out[cap - 1U] = '\0';
    }
    return FCK_DRV_SMP_LINE_TEXT;
}

fck_drv_smp_line_t fck_drv_smp_text_byte(fck_drv_smp_text_t *t, uint8_t b, char *out, size_t cap)
{
    if ( NULL == t )
    {
        return FCK_DRV_SMP_LINE_NONE;
    }
    uint8_t const prev = t->prev;
    t->prev            = b;
    if ( starts(prev, b) )
    {
        t->frame = true;
    }
    if ( (uint8_t)'\n' == b )
    {
        return text_line(t, out, cap);
    }
    if ( 1U == t->esc )
    {
        t->esc = ((uint8_t)'[' == b) ? 2U : 0U;
    }
    else if ( 2U == t->esc )
    {
        t->esc = ((0x40U <= b) && (0x7EU >= b)) ? 0U : 2U;
    }
    else if ( 0x1BU == b )
    {
        t->esc = 1U;
    }
    else if ( (0x20U <= b) && (0x7EU >= b) && (FCK_DRV_SMP_TEXT_MAX > t->n) )
    {
        t->line[t->n] = (char)b;
        t->n++;
    }
    else
    {
        /* '\r', a stray byte, or past what is kept: dropped. */
    }
    return FCK_DRV_SMP_LINE_NONE;
}

/* ---- A little CBOR in ------------------------------------------------------------- */

typedef enum
{
    MAP_TOP,     /* the answer's own map                     */
    MAP_ERR,     /* "err": SMP version 2's error             */
    MAP_IMAGE,   /* one entry of "images"                    */
    MAP_OTHER,   /* anything else: read past                 */
} map_t;

typedef struct
{
    const uint8_t *p;
    size_t         n;
    size_t         i;
    bool           bad;
} rd_t;

/* The initial byte and its argument. An indefinite length is *indef. */
static bool rd_head(rd_t *r, uint8_t *major, uint64_t *arg, bool *indef)
{
    if ( r->bad || (r->i >= r->n) )
    {
        r->bad = true;
        return false;
    }
    uint8_t const ib = r->p[r->i++];
    uint8_t const ai = ib & 31U;
    *major           = ib >> 5;
    *indef           = false;
    *arg             = ai;
    if ( 24U > ai )
    {
        return true;
    }
    if ( 31U == ai )
    {
        *indef = true;
        return true;
    }
    size_t const k = (24U == ai) ? 1U : (25U == ai) ? 2U
                                    : (26U == ai)   ? 4U
                                    : (27U == ai)   ? 8U
                                                    : 0U;
    if ( (0U == k) || ((r->i + k) > r->n) )
    {
        r->bad = true;
        return false;
    }
    uint64_t v = 0U;
    for ( size_t j = 0U; j < k; j++ )
    {
        v = (v << 8) | r->p[r->i++];
    }
    *arg = v;
    return true;
}

static bool at_break(const rd_t *r)
{
    return (r->i < r->n) && (0xFFU == r->p[r->i]);
}

static bool is_key(const char *key, const char *name)
{
    return (NULL != key) && (0 == strcmp(key, name));
}

static void keep_text(char *dst, size_t cap, const uint8_t *s, size_t n)
{
    size_t const k = (n < (cap - 1U)) ? n : cap - 1U;
    (void)memcpy(dst, s, k);
    dst[k] = '\0';
}

static void rd_entries(rd_t *r, fck_drv_smp_response_t *o, map_t kind, int img, int depth, uint64_t v,
                       bool indef);

/* One value, under @p key of a map of @p kind. */
static void rd_value(rd_t *r, fck_drv_smp_response_t *o, map_t kind, int img, const char *key, int depth)
{
    uint8_t  major;
    uint64_t v;
    bool     indef;
    if ( (DEPTH_MAX < depth) || !rd_head(r, &major, &v, &indef) )
    {
        r->bad = true;
        return;
    }
    switch ( major )
    {
        case 0U:
        case 1U: {
            if ( indef )
            {
                r->bad = true;
                return;
            }
            if ( INT32_MAX < v )
            {
                return;   /* no key this file keeps is that large */
            }
            int32_t const s = (0U == major) ? (int32_t)v : -1 - (int32_t)v;
            if ( ((MAP_TOP == kind) || (MAP_ERR == kind)) && is_key(key, "rc") )
            {
                o->has_rc = true;
                o->rc     = s;
            }
            else if ( (MAP_TOP == kind) && is_key(key, "off") && (0U == major) )
            {
                o->has_off = true;
                o->off     = (uint32_t)v;
            }
            else if ( (MAP_IMAGE == kind) && is_key(key, "slot") && (0 <= s) && (INT8_MAX >= s) )
            {
                o->image[img].slot = (int8_t)s;
            }
            else
            {
                /* a key this file does not keep */
            }
            return;
        }
        case 2U:
        case 3U: {
            if ( indef || (v > r->n - r->i) )
            {
                r->bad = true;   /* chunked strings: no server here writes them */
                return;
            }
            const uint8_t *const s = r->p + r->i;
            r->i += (size_t)v;
            if ( (2U == major) && (MAP_IMAGE == kind) && is_key(key, "hash") && (FCK_DRV_SMP_HASH_MAX >= v) )
            {
                (void)memcpy(o->image[img].hash, s, (size_t)v);
                o->image[img].hash_len = (uint8_t)v;
            }
            else if ( (3U == major) && (MAP_IMAGE == kind) && is_key(key, "version") )
            {
                keep_text(o->image[img].version, sizeof(o->image[img].version), s, (size_t)v);
            }
            else if ( (3U == major) && (MAP_TOP == kind) && is_key(key, "r") )
            {
                keep_text(o->echo, sizeof(o->echo), s, (size_t)v);
            }
            else
            {
                /* a key this file does not keep */
            }
            return;
        }
        case 4U: {
            bool const images = ((MAP_TOP == kind) && is_key(key, "images"));
            for ( uint64_t j = 0U; !r->bad && (indef ? !at_break(r) : j < v); j++ )
            {
                if ( r->i >= r->n )
                {
                    r->bad = true;
                    return;
                }
                if ( images && (5U == (r->p[r->i] >> 5)) && (FCK_DRV_SMP_IMAGES_MAX > o->images) )
                {
                    uint8_t  m;
                    uint64_t mv;
                    bool     mi;
                    (void)rd_head(r, &m, &mv, &mi);
                    int const e      = o->images++;
                    o->image[e].slot = -1;
                    rd_entries(r, o, MAP_IMAGE, e, depth + 1, mv, mi);
                }
                else
                {
                    rd_value(r, o, MAP_OTHER, -1, NULL, depth + 1);
                }
            }
            if ( indef && !r->bad )
            {
                r->i++;   /* the break */
            }
            return;
        }
        case 5U:
            rd_entries(r, o, ((MAP_TOP == kind) && is_key(key, "err")) ? MAP_ERR : MAP_OTHER, img,
                       depth + 1, v, indef);
            return;
        case 6U:
            rd_value(r, o, kind, img, key, depth + 1);   /* a tag: what it tags */
            return;
        default:   /* 7: false, true, null, and floats */
            if ( indef )
            {
                r->bad = true;   /* a break where a value should be */
                return;
            }
            if ( (MAP_IMAGE == kind) && ((20U == v) || (21U == v)) )
            {
                bool const b = (21U == v);
                if ( is_key(key, "active") )
                {
                    o->image[img].active = b;
                }
                else if ( is_key(key, "confirmed") )
                {
                    o->image[img].confirmed = b;
                }
                else if ( is_key(key, "pending") )
                {
                    o->image[img].pending = b;
                }
                else if ( is_key(key, "bootable") )
                {
                    o->image[img].bootable = b;
                }
                else
                {
                    /* a key this file does not keep */
                }
            }
            return;
    }
}

/* A map's entries, its head read. The answer's own (depth 0) may end with
 * the data and no break: MCUboot's serial recovery writes it so. */
static void rd_entries(rd_t *r, fck_drv_smp_response_t *o, map_t kind, int img, int depth, uint64_t v,
                       bool indef)
{
    if ( DEPTH_MAX < depth )
    {
        r->bad = true;
        return;
    }
    for ( uint64_t j = 0U; !r->bad && (indef ? !at_break(r) : j < v); j++ )
    {
        if ( r->i >= r->n )
        {
            if ( !(indef && (0 == depth)) )
            {
                r->bad = true;
            }
            return;
        }
        char          key[16] = "";
        uint8_t const ib      = r->p[r->i];
        if ( (3U == (ib >> 5)) && (31U != (ib & 31U)) )
        {
            uint8_t  km;
            uint64_t kl;
            bool     ki;
            if ( !rd_head(r, &km, &kl, &ki) || (kl > r->n - r->i) )
            {
                r->bad = true;
                return;
            }
            if ( kl < sizeof(key) )
            {   /* longer than any key kept: not one of them */
                keep_text(key, sizeof(key), r->p + r->i, (size_t)kl);
            }
            r->i += (size_t)kl;
        }
        else
        {
            rd_value(r, o, MAP_OTHER, -1, NULL, depth + 1);
        }
        rd_value(r, o, kind, img, ('\0' != key[0]) ? key : NULL, depth + 1);
    }
    if ( indef && !r->bad && (r->i < r->n) )
    {
        r->i++;   /* the break */
    }
}

bool fck_drv_smp_parse(const uint8_t *pkt, size_t n, fck_drv_smp_response_t *out)
{
    if ( (NULL == pkt) || (NULL == out) || (HDR > n) || ((((size_t)pkt[2] << 8) | pkt[3]) != (n - HDR)) )
    {
        return false;
    }
    fck_drv_smp_response_t o;
    (void)memset(&o, 0, sizeof(o));
    o.op    = pkt[0];
    o.group = (uint16_t)(((uint16_t)pkt[4] << 8) | pkt[5]);
    o.seq   = pkt[6];
    o.id    = pkt[7];
    if ( HDR < n )
    {
        rd_t     r = { .p = pkt + HDR, .n = n - HDR };
        uint8_t  major;
        uint64_t v;
        bool     indef;
        if ( !rd_head(&r, &major, &v, &indef) || (5U != major) )
        {
            return false;
        }
        rd_entries(&r, &o, MAP_TOP, -1, 0, v, indef);
        if ( r.bad )
        {
            return false;
        }
    }
    *out = o;
    return true;
}

bool fck_drv_smp_answers(const fck_drv_smp_response_t *rsp, const fck_drv_smp_request_t *req)
{
    return (NULL != rsp) && (NULL != req) && (HDR <= req->len) && (rsp->op == (req->pkt[0] + 1U)) && (rsp->group == (uint16_t)(((uint16_t)req->pkt[4] << 8) | req->pkt[5])) && (rsp->seq == req->pkt[6]) && (rsp->id == req->pkt[7]);
}

const fck_drv_smp_image_t *fck_drv_smp_slot(const fck_drv_smp_response_t *rsp, int slot)
{
    if ( NULL == rsp )
    {
        return NULL;
    }
    for ( uint8_t k = 0U; (k < rsp->images) && (FCK_DRV_SMP_IMAGES_MAX > k); k++ )
    {
        if ( rsp->image[k].slot == slot )
        {
            return &rsp->image[k];
        }
    }
    return NULL;
}

/* ---- The image ---------------------------------------------------------------- */

static uint32_t le(const uint8_t *p, size_t n)
{
    uint32_t v = 0U;
    for ( size_t k = n; 0U < k; k-- )
    {
        v = (v << 8) | p[k - 1U];
    }
    return v;
}

/* The first TLV of the unprotected area whose type @p want takes, with a
 * value of 1 to @p max bytes. MCUboot's header: IMAGE_MAGIC 0x96f3b83d, then
 * hdr_size at 8 and img_size at 12; the TLV areas follow the image, the
 * protected one (0x6908) first, each counting its own 4-byte head. */
static bool tlv_find(const uint8_t *img, size_t len, bool (*want)(uint32_t type), size_t max,
                     const uint8_t **val, size_t *val_len)
{
    if ( (NULL == img) || (32U > len) || (0x96F3B83DU != le(img, 4U)) )
    {
        return false;
    }
    size_t o = (size_t)le(img + 8, 2U) + (size_t)le(img + 12, 4U);
    while ( (o + 4U) <= len )
    {
        uint32_t const magic = le(img + o, 2U);
        size_t const   end   = o + le(img + o + 2U, 2U);
        if ( ((0x6907U != magic) && (0x6908U != magic)) || (end > len) || (end < (o + 4U)) )
        {
            return false;
        }
        for ( size_t t = o + 4U; (t + 4U) <= end; )
        {
            uint32_t const type = le(img + t, 2U);
            size_t const   l    = le(img + t + 2U, 2U);
            if ( (t + 4U + l) > end )
            {
                return false;
            }
            if ( (0x6907U == magic) && want(type) && (0U < l) && (l <= max) )
            {
                *val     = img + t + 4U;
                *val_len = l;
                return true;
            }
            t += 4U + l;
        }
        o = end;
    }
    return false;
}

/* IMAGE_TLV_SHA256, _SHA384 and _SHA512. */
static bool is_hash(uint32_t type)
{
    return (0x10U == type) || (0x11U == type) || (0x12U == type);
}

/* IMAGE_TLV_RSA2048_PSS, _ECDSA224, _ECDSA_SIG, _RSA3072_PSS and _ED25519. */
static bool is_signature(uint32_t type)
{
    return (0x20U <= type) && (0x24U >= type);
}

static bool is_ed25519(uint32_t type)
{
    return 0x24U == type;
}

bool fck_drv_smp_image_hash(const uint8_t *img, size_t len, const uint8_t **hash, size_t *hash_len)
{
    if ( (NULL == hash) || (NULL == hash_len) )
    {
        return false;
    }
    return tlv_find(img, len, is_hash, FCK_DRV_SMP_HASH_MAX, hash, hash_len);
}

bool fck_drv_smp_image_suits(const uint8_t *img, size_t len, fck_drv_smp_loader_t loader)
{
    const uint8_t *v;
    size_t         n;
    if ( !tlv_find(img, len, is_hash, FCK_DRV_SMP_HASH_MAX, &v, &n) )
    {
        return false;
    }
    if ( FCK_DRV_SMP_LOADER_HASH == loader )
    {
        /* It checks the SHA-256 and nothing else: a signature beside it
         * would be for another loader's hash. */
        return (32U == n) && !tlv_find(img, len, is_signature, 1024U, &v, &n);
    }
    /* A loader that answers no echo boots only an ED25519 signature. */
    return (FCK_DRV_SMP_LOADER_SIGNED == loader) && (64U == n) && tlv_find(img, len, is_ed25519, 1024U, &v, &n);
}

/* The header's two sizes, checked against the bytes given: false for what is
 * not an MCUboot image, or one cut short before its code ends. */
static bool image_code(const uint8_t *img, size_t len, size_t *code, size_t *code_len)
{
    if ( (NULL == img) || (32U > len) || (0x96F3B83DU != le(img, 4U)) )
    {
        return false;
    }
    size_t const header = le(&img[8], 2U);
    size_t const length = le(&img[12], 4U);
    if ( (32U > header) || (header > len) || (length > (len - header)) )
    {
        return false;
    }
    *code     = header;
    *code_len = length;
    return true;
}

fck_drv_smp_image_check_t fck_drv_smp_image_check(const uint8_t *img, size_t len, uint32_t slot,
                                                  uint32_t image_max, uint32_t ram,
                                                  uint32_t ram_size)
{
    if ( (NULL == img) || (32U > len) || (0x96F3B83DU != le(img, 4U)) )
    {
        return FCK_DRV_SMP_IMAGE_NOT_MCUBOOT;
    }
    size_t code;
    size_t code_len;
    if ( (!image_code(img, len, &code, &code_len)) || (16U > code_len) )
    {
        return FCK_DRV_SMP_IMAGE_SIZES;
    }
    if ( len > image_max )
    {
        return FCK_DRV_SMP_IMAGE_LARGER;
    }
    /* The stack grows down from its first value: anywhere above the RAM's
     * start, up to its very end, on a word boundary. */
    uint32_t const sp = le(&img[code], 4U);
    if ( (sp <= ram) || ((sp - ram) > ram_size) || (0U != (sp & 3U)) )
    {
        return FCK_DRV_SMP_IMAGE_STACK;
    }
    /* The reset handler, the NMI and the hard fault, Thumb addresses inside
     * the code as it lies in the slot. Only the reset handler must be there;
     * the other two may be left at 0. */
    uint32_t const start = slot + (uint32_t)code;
    for ( size_t k = 1U; 3U >= k; k++ )
    {
        uint32_t const v        = le(&img[code + (4U * k)], 4U);
        uint32_t const at       = v & ~1U;
        bool const     left_out = (0U == v) && (1U != k);
        bool const     outside  = (0U == (v & 1U)) || (at < start) || ((at - start) >= (uint32_t)code_len);
        if ( !left_out && outside )
        {
            return FCK_DRV_SMP_IMAGE_ADDRESS;
        }
    }
    return FCK_DRV_SMP_IMAGE_FITS;
}

bool fck_drv_smp_image_map(const uint8_t *img, size_t len, uint32_t *address)
{
    /* 'F' 'C' 'K' 'M' 'A' 'P' 0x00 0x01, then the address, little endian:
     * firmware/fck-nrf, fck_nrf.h. Looked for at every byte: where the
     * linker puts it is its own business. */
    static const uint8_t MAGIC[8] = { 0x46U, 0x43U, 0x4BU, 0x4DU, 0x41U, 0x50U, 0x00U, 0x01U };
    size_t               code;
    size_t               code_len;
    if ( (NULL == address) || !image_code(img, len, &code, &code_len) )
    {
        return false;
    }
    for ( size_t k = 0U; (k + sizeof(MAGIC) + 4U) <= code_len; k++ )
    {
        if ( 0 == memcmp(&img[code + k], MAGIC, sizeof(MAGIC)) )
        {
            *address = le(&img[code + k + sizeof(MAGIC)], 4U);
            return true;
        }
    }
    return false;
}

bool fck_drv_smp_image_holds(const uint8_t *img, size_t len, uint32_t word)
{
    size_t code;
    size_t code_len;
    if ( !image_code(img, len, &code, &code_len) )
    {
        return false;
    }
    for ( size_t k = 0U; (k + 4U) <= code_len; k += 4U )
    {
        if ( le(&img[code + k], 4U) == word )
        {
            return true;
        }
    }
    return false;
}
