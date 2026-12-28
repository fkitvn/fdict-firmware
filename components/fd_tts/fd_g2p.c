#include "fd_g2p.h"
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "espeak-ng/espeak_ng.h"
#include "espeak-ng/speak_lib.h"

/* Ma ket thuc menh de cua espeak-ng (libespeak-ng/translate.h, khong public). */
#define FD_CLAUSE_TYPE_SENTENCE 0x00080000
#define FD_CLAUSE_PERIOD        (40 | 0x00000000 | FD_CLAUSE_TYPE_SENTENCE)
#define FD_CLAUSE_QUESTION      (40 | 0x00002000 | FD_CLAUSE_TYPE_SENTENCE)
#define FD_CLAUSE_EXCLAMATION   (45 | 0x00003000 | FD_CLAUSE_TYPE_SENTENCE)
#define FD_CLAUSE_COMMA         (20 | 0x00001000 | 0x00040000)
#define FD_CLAUSE_COLON         (30 | 0x00000000 | 0x00040000)
#define FD_CLAUSE_SEMICOLON     (30 | 0x00001000 | 0x00040000)

#define ID_PAD 0
#define ID_BOS 1
#define ID_EOS 2
#define MAX_CLAUSES 64

/* phoneme_id_map cua mcu/models/en-hfc-26k/piper-phoneme-config.json (161 ky tu don, sap theo ma Unicode). */
typedef struct {
    uint16_t cp;
    uint8_t id;
} cp_id_t;
static const cp_id_t CP_ID[] = {
    {0x0020, 3}, {0x0021, 4}, {0x0022, 150}, {0x0023, 149}, {0x0024, 2}, {0x0027, 5}, {0x0028, 6}, {0x0029, 7},
    {0x002C, 8}, {0x002D, 9}, {0x002E, 10}, {0x0030, 130}, {0x0031, 131}, {0x0032, 132}, {0x0033, 133},
    {0x0034, 134}, {0x0035, 135}, {0x0036, 136}, {0x0037, 137}, {0x0038, 138}, {0x0039, 139}, {0x003A, 11},
    {0x003B, 12}, {0x003F, 13}, {0x0058, 156}, {0x005E, 1}, {0x005F, 0}, {0x0061, 14}, {0x0062, 15}, {0x0063, 16},
    {0x0064, 17}, {0x0065, 18}, {0x0066, 19}, {0x0067, 154}, {0x0068, 20}, {0x0069, 21}, {0x006A, 22},
    {0x006B, 23}, {0x006C, 24}, {0x006D, 25}, {0x006E, 26}, {0x006F, 27}, {0x0070, 28}, {0x0071, 29}, {0x0072, 30},
    {0x0073, 31}, {0x0074, 32}, {0x0075, 33}, {0x0076, 34}, {0x0077, 35}, {0x0078, 36}, {0x0079, 37}, {0x007A, 38},
    {0x00E6, 39}, {0x00E7, 40}, {0x00F0, 41}, {0x00F8, 42}, {0x0127, 43}, {0x014B, 44}, {0x0153, 45}, {0x01C0, 46},
    {0x01C1, 47}, {0x01C2, 48}, {0x01C3, 49}, {0x0250, 50}, {0x0251, 51}, {0x0252, 52}, {0x0253, 53}, {0x0254, 54},
    {0x0255, 55}, {0x0256, 56}, {0x0257, 57}, {0x0258, 58}, {0x0259, 59}, {0x025A, 60}, {0x025B, 61}, {0x025C, 62},
    {0x025D, 159}, {0x025E, 63}, {0x025F, 64}, {0x0260, 65}, {0x0261, 66}, {0x0262, 67}, {0x0263, 68},
    {0x0264, 69}, {0x0265, 70}, {0x0266, 71}, {0x0267, 72}, {0x0268, 73}, {0x026A, 74}, {0x026B, 75}, {0x026C, 76},
    {0x026D, 77}, {0x026E, 78}, {0x026F, 79}, {0x0270, 80}, {0x0271, 81}, {0x0272, 82}, {0x0273, 83}, {0x0274, 84},
    {0x0275, 85}, {0x0276, 86}, {0x0278, 87}, {0x0279, 88}, {0x027A, 89}, {0x027B, 90}, {0x027D, 91}, {0x027E, 92},
    {0x0280, 93}, {0x0281, 94}, {0x0282, 95}, {0x0283, 96}, {0x0284, 97}, {0x0288, 98}, {0x0289, 99},
    {0x028A, 100}, {0x028B, 101}, {0x028C, 102}, {0x028D, 103}, {0x028E, 104}, {0x028F, 105}, {0x0290, 106},
    {0x0291, 107}, {0x0292, 108}, {0x0294, 109}, {0x0295, 110}, {0x0298, 111}, {0x0299, 112}, {0x029B, 113},
    {0x029C, 114}, {0x029D, 115}, {0x029F, 116}, {0x02A1, 117}, {0x02A2, 118}, {0x02A6, 155}, {0x02B0, 145},
    {0x02B2, 119}, {0x02B7, 160}, {0x02C8, 120}, {0x02CC, 121}, {0x02D0, 122}, {0x02D1, 123}, {0x02DE, 124},
    {0x02E4, 146}, {0x0303, 141}, {0x030A, 158}, {0x031D, 157}, {0x0327, 140}, {0x0329, 144}, {0x032A, 142},
    {0x032F, 143}, {0x033A, 152}, {0x033B, 153}, {0x03B2, 125}, {0x03B5, 147}, {0x03B8, 126}, {0x03C7, 127},
    {0x1D7B, 128}, {0x2191, 151}, {0x2193, 148}, {0x2C71, 129},
};
#define N_CP_ID ((int)(sizeof(CP_ID) / sizeof(CP_ID[0])))

/* vowel_clusters cua config (Piper >= 1.5): cap 2 ma -> 1 id. */
static const struct { uint8_t a, b, id; } CLUSTER[] = {
    {14, 74, 161},    /* a ɪ */
    {14, 100, 162},   /* a ʊ */
    {54, 74, 163},    /* ɔ ɪ */
    {18, 74, 164},    /* e ɪ */
    {27, 100, 165},   /* o ʊ */
};

/* NFD: chu Latin co dau (1 cap) -> chu goc + dau ket hop. espeak en-us IPA hau nhu chi co ç. */
static const struct { uint16_t cp, base, mark; } NFD[] = {
    {0x00C0, 'A', 0x0300}, {0x00C1, 'A', 0x0301}, {0x00C2, 'A', 0x0302}, {0x00C3, 'A', 0x0303}, {0x00C4, 'A', 0x0308},
    {0x00C7, 'C', 0x0327}, {0x00C8, 'E', 0x0300}, {0x00C9, 'E', 0x0301}, {0x00CA, 'E', 0x0302}, {0x00CB, 'E', 0x0308},
    {0x00CC, 'I', 0x0300}, {0x00CD, 'I', 0x0301}, {0x00CE, 'I', 0x0302}, {0x00CF, 'I', 0x0308}, {0x00D1, 'N', 0x0303},
    {0x00D2, 'O', 0x0300}, {0x00D3, 'O', 0x0301}, {0x00D4, 'O', 0x0302}, {0x00D5, 'O', 0x0303}, {0x00D6, 'O', 0x0308},
    {0x00D9, 'U', 0x0300}, {0x00DA, 'U', 0x0301}, {0x00DB, 'U', 0x0302}, {0x00DC, 'U', 0x0308}, {0x00DD, 'Y', 0x0301},
    {0x00E0, 'a', 0x0300}, {0x00E1, 'a', 0x0301}, {0x00E2, 'a', 0x0302}, {0x00E3, 'a', 0x0303}, {0x00E4, 'a', 0x0308},
    {0x00E7, 'c', 0x0327}, {0x00E8, 'e', 0x0300}, {0x00E9, 'e', 0x0301}, {0x00EA, 'e', 0x0302}, {0x00EB, 'e', 0x0308},
    {0x00EC, 'i', 0x0300}, {0x00ED, 'i', 0x0301}, {0x00EE, 'i', 0x0302}, {0x00EF, 'i', 0x0308}, {0x00F1, 'n', 0x0303},
    {0x00F2, 'o', 0x0300}, {0x00F3, 'o', 0x0301}, {0x00F4, 'o', 0x0302}, {0x00F5, 'o', 0x0303}, {0x00F6, 'o', 0x0308},
    {0x00F9, 'u', 0x0300}, {0x00FA, 'u', 0x0301}, {0x00FB, 'u', 0x0302}, {0x00FC, 'u', 0x0308}, {0x00FD, 'y', 0x0301},
    {0x00FF, 'y', 0x0308}, {0x0129, 'i', 0x0303}, {0x0169, 'u', 0x0303}, {0x1EBD, 'e', 0x0303},
};

/* Viet tat thuong gap: dau "." sau chung KHONG ket thuc cau (doc lien "Mr. Smith"). */
static const char *const ABBR[] = {"mr", "mrs", "ms", "dr", "prof", "st", "jr", "sr", "mt", "vs"};

static bool s_ready;

typedef struct {
    int32_t *ids;
    int n, cap;
    bool joinable;   /* id cuoi den tu codepoint lien truoc (cho phep gop nguyen am doi) */
} sent_t;

static int cp_lookup(uint32_t cp)
{
    int lo = 0, hi = N_CP_ID;
    while (lo < hi) {
        int m = (lo + hi) / 2;
        if (CP_ID[m].cp < cp) lo = m + 1;
        else hi = m;
    }
    return (lo < N_CP_ID && CP_ID[lo].cp == cp) ? CP_ID[lo].id : -1;
}

static void put_cp1(sent_t *s, uint32_t cp)
{
    int id = cp_lookup(cp);
    if (id < 0 || id == ID_PAD) {   /* khong co trong bang / pad: bo qua, cat chuoi gop */
        s->joinable = false;
        return;
    }
    if (s->joinable && s->n > 1) {
        for (size_t k = 0; k < sizeof(CLUSTER) / sizeof(CLUSTER[0]); k++) {
            if (s->ids[s->n - 1] == CLUSTER[k].a && id == CLUSTER[k].b) {
                s->ids[s->n - 1] = CLUSTER[k].id;
                s->joinable = false;   /* id da gop khong gop tiep */
                return;
            }
        }
    }
    if (s->n < s->cap - 1) {   /* chua cho EOS */
        s->ids[s->n++] = id;
        s->joinable = true;
    } else {
        s->joinable = false;
    }
}

static void put_cp(sent_t *s, uint32_t cp)
{
    for (size_t k = 0; k < sizeof(NFD) / sizeof(NFD[0]); k++) {
        if (NFD[k].cp == cp) {
            put_cp1(s, NFD[k].base);
            put_cp1(s, NFD[k].mark);
            return;
        }
    }
    put_cp1(s, cp);
}

static const char *next_cp(const char *p, uint32_t *cp)
{
    const unsigned char *s = (const unsigned char *)p;
    unsigned char c = s[0];
    if (c < 0x80) { *cp = c; return p + 1; }
    if ((c >> 5) == 6 && (s[1] & 0xC0) == 0x80) { *cp = ((uint32_t)(c & 0x1F) << 6) | (s[1] & 0x3F); return p + 2; }
    if ((c >> 4) == 14 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(c & 0x0F) << 12) | ((uint32_t)(s[1] & 0x3F) << 6) | (s[2] & 0x3F);
        return p + 3;
    }
    if ((c >> 3) == 30 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(c & 0x07) << 18) | ((uint32_t)(s[1] & 0x3F) << 12) | ((uint32_t)(s[2] & 0x3F) << 6) | (s[3] & 0x3F);
        return p + 4;
    }
    *cp = 0xFFFD;
    return p + 1;
}

/* Phoneme IPA cua 1 menh de: bo "(xx)" (regex Piper \([^)]+\)), con lai tung codepoint. */
static void put_phonemes(sent_t *s, const char *ph)
{
    const char *p = ph;
    while (*p) {
        if (*p == '(') {
            const char *q = strchr(p + 1, ')');
            if (q && q > p + 1) { p = q + 1; continue; }
        }
        uint32_t cp;
        p = next_cp(p, &cp);
        put_cp(s, cp);
    }
}

static int lower_ascii(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
static bool is_alpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

/* Menh de vua doc [p0, p1) ket thuc bang "<viet tat>." ? Con tro espeak tra ve di truoc 1-2 ky tu (doc truoc),
 * nen tim dau '.' cuoi trong [p0, p1) roi lui ve dau tu (co the truoc p0, khong qua dau van ban 'begin'). */
static bool ends_with_abbr(const char *begin, const char *p0, const char *p1)
{
    const char *q = NULL;
    for (const char *r = p0; r < p1; r++) {
        if (*r == '.') q = r;
    }
    if (!q) return false;
    const char *w = q;
    while (w > begin && is_alpha((unsigned char)w[-1])) w--;
    size_t len = (size_t)(q - w);
    if (!len || len > 4) return false;
    for (size_t k = 0; k < sizeof(ABBR) / sizeof(ABBR[0]); k++) {
        if (strlen(ABBR[k]) != len) continue;
        size_t i = 0;
        while (i < len && lower_ascii((unsigned char)w[i]) == ABBR[k][i]) i++;
        if (i == len) return true;
    }
    return false;
}

int fd_g2p_init(const char *data_dir)
{
    if (s_ready) return 0;
    if (!data_dir) return -1;
    espeak_ng_InitializePath(data_dir);
    espeak_ng_ERROR_CONTEXT ctx = NULL;
    espeak_ng_STATUS st = espeak_ng_Initialize(&ctx);   /* KHONG dung espeak_Initialize(): loi -> exit(1) */
    if (st != ENS_OK) {
        if (ctx) espeak_ng_ClearErrorContext(&ctx);
        return -2;
    }
    st = espeak_ng_SetVoiceByName("en-us");   /* "en" la giong Anh-Anh; model hoc tu en-us */
    if (st != ENS_OK) return -3;
    s_ready = true;
    return 0;
}

static bool has_phoneme(const int32_t *ids, int n)
{
    for (int i = 1; i < n - 1; i++) {
        int id = ids[i];
        if (id != 3 && !(id >= 4 && id <= 13)) return true;   /* khong phai ' ' hay dau cau */
    }
    return false;
}

int fd_g2p_text(const char *text, int32_t *ids, int cap, int sent_max, int *n_sent)
{
    if (n_sent) *n_sent = 0;
    if (!text || !ids || cap < 3 || sent_max < 3) return -1;
    if (!s_ready) return -2;
    const char *tp = text;
    int total = 0, ns = 0;
    /* Luon doc espeak toi het van ban (trang thai doc truoc cua espeak khong ro sang lan goi sau). */
    while (tp && *tp) {
        int room = cap - total;
        if (room > sent_max) room = sent_max;
        bool keep = room >= 3;
        int32_t dummy[3];
        sent_t s = {.ids = keep ? ids + total : dummy, .n = 0, .cap = keep ? room : 3, .joinable = false};
        s.ids[s.n++] = ID_BOS;
        bool end = false;
        for (int guard = 0; !end && tp && *tp; guard++) {
            const char *p0 = tp;
            int term = 0;
            const void *vp = tp;
            const char *ph = espeak_TextToPhonemesWithTerminator(&vp, espeakCHARS_UTF8, espeakPHONEMES_IPA, &term);
            tp = (const char *)vp;
            const char *p1 = tp ? tp : p0 + strlen(p0);
            if (ph && keep) put_phonemes(&s, ph);
            int t = term & 0x000FFFFF;
            char punct = 0;
            if (t == FD_CLAUSE_PERIOD) punct = '.';
            else if (t == FD_CLAUSE_QUESTION) punct = '?';
            else if (t == FD_CLAUSE_EXCLAMATION) punct = '!';
            else if (t == FD_CLAUSE_COMMA) punct = ',';
            else if (t == FD_CLAUSE_COLON) punct = ':';
            else if (t == FD_CLAUSE_SEMICOLON) punct = ';';
            end = (term & FD_CLAUSE_TYPE_SENTENCE) == FD_CLAUSE_TYPE_SENTENCE;
            if (end && punct == '.' && tp && *tp && ends_with_abbr(text, p0, p1)) end = false;   /* "Mr." giua cau */
            if (keep) {
                if (punct) put_cp(&s, (uint32_t)(unsigned char)punct);
                if (!end) put_cp(&s, ' ');
            }
            if (!ph && p1 == p0) { tp = NULL; break; }   /* khong tien duoc: dung */
            if (guard >= MAX_CLAUSES) end = true;          /* cau qua dai: cat thanh cau moi */
        }
        if (!keep) continue;
        s.ids[s.n++] = ID_EOS;
        if (has_phoneme(s.ids, s.n)) {
            total += s.n;
            ns++;
        }
    }
    if (n_sent) *n_sent = ns;
    return total;
}
