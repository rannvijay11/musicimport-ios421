#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "../src/metadata.h"

static int g_failures = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        g_failures++; \
    } \
} while (0)

typedef struct {
    unsigned char *p;
    size_t len;
    size_t cap;
} buf_t;

static void buf_init(buf_t *b) { b->p = NULL; b->len = 0; b->cap = 0; }
static void buf_free(buf_t *b) { free(b->p); b->p = NULL; b->len = b->cap = 0; }

static void buf_reserve(buf_t *b, size_t extra)
{
    if (b->len + extra > b->cap) {
        size_t ncap = b->cap ? b->cap * 2 : 256;
        while (ncap < b->len + extra)
            ncap *= 2;
        b->p = (unsigned char *)realloc(b->p, ncap);
        b->cap = ncap;
    }
}

static void buf_put(buf_t *b, const void *data, size_t n)
{
    buf_reserve(b, n);
    memcpy(b->p + b->len, data, n);
    b->len += n;
}

static void buf_put_u8(buf_t *b, unsigned v)
{
    unsigned char c = (unsigned char)v;
    buf_put(b, &c, 1);
}

static void buf_put_be32(buf_t *b, uint32_t v)
{
    unsigned char x[4];
    x[0] = (unsigned char)(v >> 24);
    x[1] = (unsigned char)(v >> 16);
    x[2] = (unsigned char)(v >> 8);
    x[3] = (unsigned char)v;
    buf_put(b, x, 4);
}

static void buf_put_bytes(buf_t *b, const unsigned char *p, size_t n)
{
    buf_put(b, p, n);
}

static void buf_set_be32(buf_t *b, size_t off, uint32_t v)
{
    b->p[off + 0] = (unsigned char)(v >> 24);
    b->p[off + 1] = (unsigned char)(v >> 16);
    b->p[off + 2] = (unsigned char)(v >> 8);
    b->p[off + 3] = (unsigned char)v;
}

static void put_synchsafe(buf_t *b, uint32_t v)
{
    buf_put_u8(b, (v >> 21) & 0x7f);
    buf_put_u8(b, (v >> 14) & 0x7f);
    buf_put_u8(b, (v >> 7) & 0x7f);
    buf_put_u8(b, v & 0x7f);
}

static void put_id3_frame(buf_t *b, const char *id, const unsigned char *body,
                          size_t bodylen)
{
    buf_put(b, id, 4);
    buf_put_be32(b, (uint32_t)bodylen);
    buf_put_u8(b, 0);
    buf_put_u8(b, 0);
    buf_put(b, body, bodylen);
}

static void put_id3_text(buf_t *b, const char *id, const char *text)
{
    size_t n = strlen(text);
    unsigned char *body = (unsigned char *)malloc(n + 2);
    body[0] = 0; /* ISO-8859-1 */
    memcpy(body + 1, text, n + 1);
    put_id3_frame(b, id, body, n + 1);
    free(body);
}

static void put_id3_text_utf16le(buf_t *b, const char *id, const char *ascii)
{
    size_t n = strlen(ascii);
    size_t i;
    buf_t body;
    buf_init(&body);
    buf_put_u8(&body, 1); /* UTF-16 with BOM */
    buf_put_u8(&body, 0xff);
    buf_put_u8(&body, 0xfe);
    for (i = 0; i < n; i++) {
        buf_put_u8(&body, (unsigned char)ascii[i]);
        buf_put_u8(&body, 0);
    }
    buf_put_u8(&body, 0);
    buf_put_u8(&body, 0);
    put_id3_frame(b, id, body.p, body.len);
    buf_free(&body);
}

static const unsigned char kJpeg[] = {
    0xff, 0xd8, 0xff, 0xe0, 0x00, 0x10, 'J', 'F', 'I', 'F', 0x00,
    0x01, 0x01, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0xff, 0xd9
};

static void put_mp3_frame(buf_t *b, size_t frame_len)
{
    static const unsigned char hdr[4] = { 0xff, 0xfb, 0x90, 0x00 };
    size_t i;
    buf_put(b, hdr, 4);
    for (i = 4; i < frame_len; i++)
        buf_put_u8(b, 0);
}

static void test_mp3_id3v23(void)
{
    buf_t tag, frame, file;
    mi_metadata m;
    int rc;

    buf_init(&tag);
    buf_init(&frame);
    buf_init(&file);

    put_id3_text_utf16le(&tag, "TIT2", "Hello World");
    put_id3_text(&tag, "TPE1", "Test Artist");
    put_id3_text(&tag, "TALB", "Test Album");
    put_id3_text(&tag, "TCOM", "A Composer");
    put_id3_text(&tag, "TCON", "(17)");
    put_id3_text(&tag, "TRCK", "3/12");
    put_id3_text(&tag, "TPOS", "1/2");
    put_id3_text(&tag, "TYER", "2010");
    put_id3_text(&tag, "TCMP", "1");
    put_id3_text(&tag, "TLEN", "12345");

    buf_put(&frame, "\x00" "image/jpeg", 11);
    buf_put_u8(&frame, 0);
    buf_put_u8(&frame, 3); /* front cover */
    buf_put(&frame, "cover", 6);
    buf_put_bytes(&frame, kJpeg, sizeof(kJpeg));
    put_id3_frame(&tag, "APIC", frame.p, frame.len);

    buf_put(&file, "ID3", 3);
    buf_put_u8(&file, 3);
    buf_put_u8(&file, 0);
    buf_put_u8(&file, 0);
    put_synchsafe(&file, (uint32_t)tag.len);
    buf_put(&file, tag.p, tag.len);
    put_mp3_frame(&file, 417);
    put_mp3_frame(&file, 417);

    memset(&m, 0, sizeof(m));
    rc = mi_parse_metadata(file.p, file.len, "mp3", &m);
    CHECK(rc == 0);
    CHECK(strcmp(m.format, "mp3") == 0);
    CHECK(m.title && strcmp(m.title, "Hello World") == 0);
    CHECK(m.artist && strcmp(m.artist, "Test Artist") == 0);
    CHECK(m.album && strcmp(m.album, "Test Album") == 0);
    CHECK(m.composer && strcmp(m.composer, "A Composer") == 0);
    CHECK(m.genre && strcmp(m.genre, "Rock") == 0);
    CHECK(m.track_number == 3 && m.track_count == 12);
    CHECK(m.disc_number == 1 && m.disc_count == 2);
    CHECK(m.year == 2010);
    CHECK(m.compilation == 1);
    CHECK(m.duration_ms == 12345);
    CHECK(m.artwork_type == 'j');
    CHECK(m.artwork_size == sizeof(kJpeg));
    CHECK(m.artwork && memcmp(m.artwork, kJpeg, sizeof(kJpeg)) == 0);
    mi_metadata_free(&m);

    buf_free(&tag);
    buf_free(&frame);
    buf_free(&file);
}

static void test_mp3_id3v1(void)
{
    buf_t file;
    mi_metadata m;
    int rc;

    buf_init(&file);
    put_mp3_frame(&file, 417);
    put_mp3_frame(&file, 417);

    buf_put(&file, "TAG", 3);
    {
        unsigned char title[30], artist[30], album[30], year[4];
        memset(title, 0, sizeof(title));
        memset(artist, 0, sizeof(artist));
        memset(album, 0, sizeof(album));
        memset(year, 0, sizeof(year));
        memcpy(title, "Old Title", 9);
        memcpy(artist, "Old Artist", 10);
        memcpy(album, "Old Album", 9);
        memcpy(year, "1999", 4);
        buf_put(&file, title, 30);
        buf_put(&file, artist, 30);
        buf_put(&file, album, 30);
        buf_put(&file, year, 4);
        buf_put_u8(&file, 0); /* comment 28 */
        { int i; for (i = 0; i < 27; i++) buf_put_u8(&file, 0); }
        buf_put_u8(&file, 0);
        buf_put_u8(&file, 5); /* track 5 */
        buf_put_u8(&file, 17); /* Rock */
    }

    memset(&m, 0, sizeof(m));
    rc = mi_parse_metadata(file.p, file.len, "mp3", &m);
    CHECK(rc == 0);
    CHECK(m.format[0] == 'm' && m.format[1] == 'p');
    CHECK(m.title && strcmp(m.title, "Old Title") == 0);
    CHECK(m.artist && strcmp(m.artist, "Old Artist") == 0);
    CHECK(m.album && strcmp(m.album, "Old Album") == 0);
    CHECK(m.year == 1999);
    CHECK(m.track_number == 5);
    CHECK(m.genre && strcmp(m.genre, "Rock") == 0);
    CHECK(m.duration_ms >= 45 && m.duration_ms <= 60);
    mi_metadata_free(&m);

    buf_free(&file);
}

static void put_mp4_atom_begin(buf_t *b, const char *type, size_t *size_off)
{
    *size_off = b->len;
    buf_put_be32(b, 0);
    buf_put(b, type, 4);
}

static void put_mp4_atom_end(buf_t *b, size_t size_off)
{
    buf_set_be32(b, size_off, (uint32_t)(b->len - size_off));
}

static void put_mp4_data_atom(buf_t *b, uint32_t data_type, const void *data,
                              size_t n)
{
    buf_put_be32(b, (uint32_t)(16 + n));
    buf_put(b, "data", 4);
    buf_put_be32(b, data_type);
    buf_put_be32(b, 0);
    buf_put(b, data, n);
}

static void put_mp4_ilst_item(buf_t *b, uint32_t item_type, uint32_t data_type,
                              const void *data, size_t n)
{
    unsigned char t[4];
    t[0] = (unsigned char)(item_type >> 24);
    t[1] = (unsigned char)(item_type >> 16);
    t[2] = (unsigned char)(item_type >> 8);
    t[3] = (unsigned char)item_type;
    {
        size_t off = b->len;
        buf_put_be32(b, 0);
        buf_put(b, t, 4);
        put_mp4_data_atom(b, data_type, data, n);
        buf_set_be32(b, off, (uint32_t)(b->len - off));
    }
}

static void test_m4a(void)
{
    buf_t file, moov, mvhd, udta, meta, ilst;
    mi_metadata m;
    int rc;
    size_t off, off2, off3, off4, off5;
    size_t i;

    buf_init(&file); buf_init(&moov); buf_init(&mvhd); buf_init(&udta);
    buf_init(&meta); buf_init(&ilst);

    /* ftyp */
    {
        size_t f;
        put_mp4_atom_begin(&file, "ftyp", &f);
        buf_put(&file, "M4A ", 4);
        buf_put_be32(&file, 0);
        buf_put(&file, "M4A mp42isom", 12);
        put_mp4_atom_end(&file, f);
    }

    /* mvhd version 0: flags(4), ctime(4), mtime(4), timescale(4), duration(4) */
    {
        unsigned char v[20];
        memset(v, 0, sizeof(v));
        v[12] = 0x00; v[13] = 0x00; v[14] = 0xac; v[15] = 0x44; /* 44100 */
        v[16] = 0x00; v[17] = 0x02; v[18] = 0x04; v[19] = 0xe4; /* 132324 ~3s */
        put_mp4_atom_begin(&mvhd, "mvhd", &off);
        buf_put(&mvhd, v, sizeof(v));
        put_mp4_atom_end(&mvhd, off);
    }

    /* ilst items */
    {
        const char *title = "Hello M4A";
        unsigned char utf16be[32];
        size_t tn = strlen(title);
        for (i = 0; i < tn; i++) {
            utf16be[i * 2] = 0;
            utf16be[i * 2 + 1] = (unsigned char)title[i];
        }
        put_mp4_ilst_item(&ilst, 0xa96e616d, 2, utf16be, tn * 2);
    }
    put_mp4_ilst_item(&ilst, 0xa9415254, 1, "M4A Artist", 10);
    put_mp4_ilst_item(&ilst, 0x61415254, 1, "Album Artist", 12);
    put_mp4_ilst_item(&ilst, 0xa9616c62, 1, "M4A Album", 9);
    put_mp4_ilst_item(&ilst, 0xa9777274, 1, "M4A Composer", 12);
    put_mp4_ilst_item(&ilst, 0xa967656e, 1, "Jazz", 4);
    put_mp4_ilst_item(&ilst, 0xa9646179, 1, "2012-05-01", 10);
    {
        unsigned char trkn[8] = { 0, 0, 0, 7, 0, 14, 0, 0 };
        unsigned char disk[8] = { 0, 0, 0, 2, 0, 3, 0, 0 };
        unsigned char cpil = 1;
        unsigned char rtng = 4;
        put_mp4_ilst_item(&ilst, 0x74726b6e, 0, trkn, sizeof(trkn));
        put_mp4_ilst_item(&ilst, 0x6469736b, 0, disk, sizeof(disk));
        put_mp4_ilst_item(&ilst, 0x6370696c, 21, &cpil, 1);
        put_mp4_ilst_item(&ilst, 0x72746e67, 21, &rtng, 1);
    }
    put_mp4_ilst_item(&ilst, 0x636f7672, 13, kJpeg, sizeof(kJpeg));

    put_mp4_atom_begin(&meta, "meta", &off2);
    buf_put_be32(&meta, 0); /* version/flags */
    put_mp4_atom_begin(&meta, "ilst", &off3);
    buf_put(&meta, ilst.p, ilst.len);
    put_mp4_atom_end(&meta, off3);
    put_mp4_atom_end(&meta, off2);

    put_mp4_atom_begin(&udta, "udta", &off4);
    buf_put(&udta, meta.p, meta.len);
    put_mp4_atom_end(&udta, off4);

    put_mp4_atom_begin(&moov, "moov", &off5);
    buf_put(&moov, mvhd.p, mvhd.len);
    buf_put(&moov, udta.p, udta.len);
    put_mp4_atom_end(&moov, off5);

    buf_put(&file, moov.p, moov.len);

    memset(&m, 0, sizeof(m));
    rc = mi_parse_metadata(file.p, file.len, "m4a", &m);
    CHECK(rc == 0);
    CHECK(strcmp(m.format, "m4a") == 0);
    CHECK(m.title && strcmp(m.title, "Hello M4A") == 0);
    CHECK(m.artist && strcmp(m.artist, "M4A Artist") == 0);
    CHECK(m.album_artist && strcmp(m.album_artist, "Album Artist") == 0);
    CHECK(m.album && strcmp(m.album, "M4A Album") == 0);
    CHECK(m.composer && strcmp(m.composer, "M4A Composer") == 0);
    CHECK(m.genre && strcmp(m.genre, "Jazz") == 0);
    CHECK(m.track_number == 7 && m.track_count == 14);
    CHECK(m.disc_number == 2 && m.disc_count == 3);
    CHECK(m.year == 2012);
    CHECK(m.compilation == 1);
    CHECK(m.explicit_rating == 4);
    CHECK(m.duration_ms >= 2999 && m.duration_ms <= 3001);
    CHECK(m.artwork_type == 'j');
    CHECK(m.artwork_size == sizeof(kJpeg));
    CHECK(m.artwork && memcmp(m.artwork, kJpeg, sizeof(kJpeg)) == 0);
    mi_metadata_free(&m);

    buf_free(&file); buf_free(&moov); buf_free(&mvhd); buf_free(&udta);
    buf_free(&meta); buf_free(&ilst);
}

static void test_invalid(void)
{
    const unsigned char junk[] = "not an audio file at all";
    mi_metadata m;
    CHECK(mi_parse_metadata(junk, sizeof(junk), "mp3", &m) != 0);
    CHECK(mi_parse_metadata(junk, sizeof(junk), "m4a", &m) != 0);
    CHECK(mi_parse_metadata(junk, sizeof(junk), "txt", &m) != 0);
}

int main(void)
{
    test_mp3_id3v23();
    test_mp3_id3v1();
    test_m4a();
    test_invalid();
    if (g_failures == 0) {
        printf("All parser tests passed.\n");
        return 0;
    }
    printf("%d parser test(s) failed.\n", g_failures);
    return 1;
}
