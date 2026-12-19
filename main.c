// COUNTER-STRIKE 1.6 PS2 + CARGADOR REAL models/AK47.obj & models/AK47.mtl
// Compatible 100% con PS2 fisica (uLaunchELF + gsKit + libpad).
// Coloca la carpeta "models" al lado de tu .ELF con AK47.obj y AK47.mtl adentro.
// Controles:
//   Stick Izq/Der = mover/mirar | R1 = disparar | L2 = zoom AWP | R2 = recargar
//   X = saltar | L1 = correr | Cuadrado = agachar | Triangulo = cambiar AK47/AWP
//   Flecha Abajo = girar 180 grados el .OBJ si quedo al reves | START = menu/pausa
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <libpad.h>
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <math.h>

#define NEAR_Z      0.20f
#define EYE_STAND   1.70f
#define EYE_CROUCH  0.95f
#define DT          (1.0f / 60.0f)
#define FOG_FAR     64.0f
#define PR          0.42f
#define STEP_H      0.38f

#define MAX_BOXES   140
#define MAX_FACES   1800
#define MAX_BOTS    6
#define MAX_PARTS   48
#define MAX_TRACERS 10

// Limites del cargador .OBJ / .MTL
#define MAX_OBJ_V   4096
#define MAX_OBJ_T   4096
#define MAX_MATS    32

enum { TEX_SAND = 0, TEX_BRICK, TEX_CRATE, TEX_METAL, NUM_TEX };
enum { STATE_MENU = 0, STATE_PLAY, STATE_PAUSE };
enum { W_AK47 = 0, W_AWP, NUM_WPNS };

typedef struct { float x, y, z; } V3;
typedef struct { float x, y, z, u, v; } V3UV;
typedef struct { float x, y0, z, sx, sz, h; int tex; unsigned char r, g, b; } Box;
typedef struct {
    float x, y, z, homeX, homeZ, vx, vz, yaw, ph, shootCd, flashT, respT;
    int hp, active;
} Bot;
typedef struct { float x, y, z, vx, vy, vz, life; unsigned char r, g, b; } Part;
typedef struct { V3 a, b; float life; unsigned char r, g, b; } Tracer;
typedef struct { V3 v[4]; int tex; float shade, distSq; unsigned char r, g, b; } Face;

// Estructuras del modelo .OBJ / .MTL
typedef struct { char name[32]; unsigned char r, g, b; } ObjMat;
typedef struct { unsigned short a, b, c; float nx, ny, nz; unsigned char r, g, b; } ObjTri;
typedef struct { int idx; float z; } ObjSort;

static char padBuf[256] __attribute__((aligned(64)));
static GSGLOBAL *gs;
static GSTEXTURE textures[NUM_TEX];
static char baseDir[128] = "";

static V3 objV[MAX_OBJ_V];
static ObjTri objT[MAX_OBJ_T];
static ObjSort objSort[MAX_OBJ_T];
static ObjMat objMats[MAX_MATS];
static int nObjV = 0, nObjT = 0, nMats = 0;
static int objLoaded = 0, objFlip180 = 0;

static Box boxes[MAX_BOXES];
static int nboxes = 0;
static Bot bots[MAX_BOTS];
static Part parts[MAX_PARTS];
static Tracer tracers[MAX_TRACERS];
static Face faces[MAX_FACES];
static int nfaces = 0;

static int gameState = STATE_MENU, menuCur = 0, pauseCur = 0, mapIdx = 0;
static const char *mapNames[2] = { "DE_DUST2", "CS_ASSAULT" };

static float arenaHalf = 36.0f;
static int floorTex = TEX_SAND;
static unsigned char skyTR = 32, skyTG = 92, skyTB = 175;
static unsigned char skyBR = 195, skyBG = 190, skyBB = 165;

static float camX = 0.0f, camY = 1.7f, camZ = -24.0f, yaw = 0.0f, pitch = 0.0f;
static float vx = 0.0f, vz = 0.0f, vy = 0.0f, footY = 0.0f, curEye = EYE_STAND;
static int crouch = 0, zoomed = 0, padNeedsInit = 0;
static float hp = 100.0f, stam = 100.0f;
static int kills = 0;

static float sinY = 0.0f, cosY = 1.0f, sinP = 0.0f, cosP = 1.0f;
static float baseFocal = 320.0f, focal = 320.0f;

static int curWpn = W_AK47;
static int ammo[NUM_WPNS] = { 30, 10 };
static const int maxAmmo[NUM_WPNS] = { 30, 10 };
static const float wRate[NUM_WPNS] = { 0.11f, 0.85f };
static const int wDmg[NUM_WPNS] = { 36, 110 };
static const char *wNames[NUM_WPNS] = { "AK-47", "AWP" };

static float fireCd = 0.0f, reloadT = 0.0f, recoil = 0.0f, muzzleT = 0.0f;
static float hitmarkT = 0.0f, dmgFlashT = 0.0f, walkBob = 0.0f, menuAng = 0.0f;

static const unsigned char font4x5[43][5] = {
    {0x6,0x9,0xF,0x9,0x9},{0xE,0x9,0xE,0x9,0xE},{0x7,0x8,0x8,0x8,0x7},{0xE,0x9,0x9,0x9,0xE},
    {0xF,0x8,0xE,0x8,0xF},{0xF,0x8,0xE,0x8,0x8},{0x7,0x8,0xB,0x9,0x7},{0x9,0x9,0xF,0x9,0x9},
    {0xE,0x4,0x4,0x4,0xE},{0x7,0x2,0x2,0xA,0x4},{0x9,0xA,0xC,0xA,0x9},{0x8,0x8,0x8,0x8,0xF},
    {0x9,0xF,0xF,0x9,0x9},{0x9,0xD,0xB,0x9,0x9},{0x6,0x9,0x9,0x9,0x6},{0xE,0x9,0xE,0x8,0x8},
    {0x6,0x9,0x9,0xA,0x5},{0xE,0x9,0xE,0xA,0x9},{0x7,0x8,0x6,0x1,0xE},{0xE,0x4,0x4,0x4,0x4},
    {0x9,0x9,0x9,0x9,0x6},{0x9,0x9,0x9,0x6,0x6},{0x9,0x9,0xF,0xF,0x9},{0x9,0x9,0x6,0x9,0x9},
    {0x9,0x9,0x6,0x4,0x4},{0xF,0x1,0x6,0x8,0xF},{0x6,0x9,0x9,0x9,0x6},{0x4,0xC,0x4,0x4,0xE},
    {0xE,0x1,0x6,0x8,0xF},{0xE,0x1,0x6,0x1,0xE},{0x9,0x9,0xF,0x1,0x1},{0xF,0x8,0xE,0x1,0xE},
    {0x7,0x8,0xE,0x9,0x6},{0xF,0x1,0x2,0x4,0x4},{0x6,0x9,0x6,0x9,0x6},{0x6,0x9,0x7,0x1,0xE},
    {0x0,0x0,0xE,0x0,0x0},{0x0,0x4,0x0,0x4,0x0},{0x0,0x4,0xE,0x4,0x0},{0x8,0x4,0x2,0x4,0x8},
    {0x4,0x4,0x4,0x0,0x4},{0x0,0x0,0x0,0x0,0xF},{0x1,0x2,0x4,0x8,0x0}
};

static u64 col(int r, int g, int b)
{
    if (r < 0) r = 0;
    if (r > 255) r = 255;
    if (g < 0) g = 0;
    if (g > 255) g = 255;
    if (b < 0) b = 0;
    if (b > 255) b = 255;
    return GS_SETREG_RGBAQ(r, g, b, 0x80, 0x00);
}

static V3 v3(float x, float y, float z) { V3 r = {x, y, z}; return r; }

static void draw_char(float x, float y, float s, u64 c, char ch)
{
    int idx = -1;
    if (ch >= 'A' && ch <= 'Z') idx = ch - 'A';
    else if (ch >= 'a' && ch <= 'z') idx = ch - 'a';
    else if (ch >= '0' && ch <= '9') idx = 26 + (ch - '0');
    else if (ch == '-') idx = 36;
    else if (ch == ':') idx = 37;
    else if (ch == '+') idx = 38;
    else if (ch == '>') idx = 39;
    else if (ch == '!') idx = 40;
    else if (ch == '_') idx = 41;
    else if (ch == '/') idx = 42;
    if (idx < 0) return;

    for (int r = 0; r < 5; r++) {
        for (int cl = 0; cl < 4; cl++) {
            if (font4x5[idx][r] & (8 >> cl))
                gsKit_prim_sprite(gs, x + cl * s, y + r * s, x + (cl + 1) * s, y + (r + 1) * s, 0, c);
        }
    }
}

static void draw_text(float x, float y, float s, u64 c, const char *str)
{
    while (*str) {
        if (*str != ' ') {
            draw_char(x + s * 0.4f, y + s * 0.4f, s, col(10, 10, 12), *str);
            draw_char(x, y, s, c, *str);
        }
        x += s * 5.0f;
        str++;
    }
}

static void draw_int(float x, float y, float s, u64 c, int val)
{
    char buf[16], rev[16];
    int i = 0, j = 0;
    if (val == 0) {
        buf[i++] = '0';
    } else {
        if (val < 0) { buf[i++] = '-'; val = -val; }
        while (val > 0 && j < 15) { rev[j++] = (char)('0' + (val % 10)); val /= 10; }
        while (j > 0) buf[i++] = rev[--j];
    }
    buf[i] = '\0';
    draw_text(x, y, s, c, buf);
}

// =========================================================
// CARGADOR DE ARCHIVOS USB/uLaunchELF: models/AK47.obj & AK47.mtl
// =========================================================
static void set_base_dir(int argc, char *argv[])
{
    if (argc > 0 && argv[0] != NULL) {
        const char *s = argv[0];
        int last = -1;
        for (int i = 0; s[i] && i < 110; i++) {
            if (s[i] == '/' || s[i] == ':') last = i;
        }
        if (last >= 0) {
            memcpy(baseDir, s, (size_t)(last + 1));
            baseDir[last + 1] = '\0';
        }
    }
}

static FILE *open_asset(const char *relPath)
{
    char path[192];
    FILE *f = NULL;
    if (baseDir[0] != '\0') {
        snprintf(path, sizeof(path), "%s%s", baseDir, relPath);
        f = fopen(path, "rb");
        if (f) return f;
    }
    static const char *prefixes[4] = { "mass:/", "mass0:/", "mc0:/", "host:" };
    for (int i = 0; i < 4; i++) {
        snprintf(path, sizeof(path), "%s%s", prefixes[i], relPath);
        f = fopen(path, "rb");
        if (f) return f;
    }
    return NULL;
}

static char *read_file_buf(FILE *f, int *outLen)
{
    int cap = 262144; // 256 KB sobrado para AK47.obj de 74.2 KB
    char *buf = (char *)malloc((size_t)cap);
    if (!buf) { fclose(f); return NULL; }
    int total = 0, n = 0;
    while (total < cap - 4097 && (n = (int)fread(buf + total, 1, 4096, f)) > 0) {
        total += n;
    }
    buf[total] = '\0';
    fclose(f);
    *outLen = total;
    return buf;
}

static char *skip_ws(char *p)
{
    while (*p == ' ' || *p == '\t') p++;
    return p;
}

static char *next_word(char *p, char *out, int maxLen)
{
    p = skip_ws(p);
    int i = 0;
    while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        if (i < maxLen - 1) out[i++] = *p;
        p++;
    }
    out[i] = '\0';
    return p;
}

static void load_mtl(const char *relPath)
{
    FILE *f = open_asset(relPath);
    if (!f) return;
    int len = 0;
    char *buf = read_file_buf(f, &len);
    if (!buf) return;

    int cur = -1;
    char *p = buf;
    while (*p) {
        char *eol = p;
        while (*eol && *eol != '\n' && *eol != '\r') eol++;
        if (*eol) *eol++ = '\0';

        char *s = skip_ws(p);
        if (strncmp(s, "newmtl ", 7) == 0 && nMats < MAX_MATS) {
            cur = nMats++;
            next_word(s + 7, objMats[cur].name, 32);
            objMats[cur].r = 140; objMats[cur].g = 145; objMats[cur].b = 152;
        } else if (cur >= 0 && strncmp(s, "Kd ", 3) == 0) {
            char *q = s + 3;
            float r = strtof(q, &q);
            float g = strtof(q, &q);
            float b = strtof(q, &q);
            objMats[cur].r = (unsigned char)(r * 255.0f);
            objMats[cur].g = (unsigned char)(g * 255.0f);
            objMats[cur].b = (unsigned char)(b * 255.0f);
        }
        p = (*eol == '\n' || *eol == '\r') ? (eol + 1) : eol;
    }
    free(buf);
}

static void find_mat_rgb(const char *name, unsigned char *r, unsigned char *g, unsigned char *b)
{
    for (int i = 0; i < nMats; i++) {
        if (strcmp(objMats[i].name, name) == 0) {
            *r = objMats[i].r; *g = objMats[i].g; *b = objMats[i].b;
            return;
        }
    }
    *r = 140; *g = 145; *b = 155;
}

static void load_ak47_obj(void)
{
    load_mtl("models/AK47.mtl");
    FILE *f = open_asset("models/AK47.obj");
    if (!f) f = open_asset("models/ak47.obj");
    if (!f) return;

    int len = 0;
    char *buf = read_file_buf(f, &len);
    if (!buf) return;

    unsigned char curR = 145, curG = 148, curB = 156;
    char *p = buf;
    while (*p) {
        char *eol = p;
        while (*eol && *eol != '\n' && *eol != '\r') eol++;
        if (*eol) *eol++ = '\0';

        char *s = skip_ws(p);
        if (s[0] == 'v' && (s[1] == ' ' || s[1] == '\t') && nObjV < MAX_OBJ_V) {
            char *q = s + 2;
            float x = strtof(q, &q);
            float y = strtof(q, &q);
            float z = strtof(q, &q);
            objV[nObjV++] = v3(x, y, z);
        } else if (strncmp(s, "usemtl ", 7) == 0) {
            char mname[32];
            next_word(s + 7, mname, 32);
            find_mat_rgb(mname, &curR, &curG, &curB);
        } else if (s[0] == 'f' && (s[1] == ' ' || s[1] == '\t')) {
            int fidx[16], fn = 0;
            char *q = s + 2;
            while (*q && fn < 16) {
                char tok[48];
                q = next_word(q, tok, 48);
                if (tok[0] == '\0') break;
                long idx = strtol(tok, NULL, 10);
                int vi = (idx > 0) ? (int)(idx - 1) : ((idx < 0) ? (nObjV + (int)idx) : -1);
                if (vi >= 0 && vi < nObjV) fidx[fn++] = vi;
            }
            for (int i = 1; i < fn - 1 && nObjT < MAX_OBJ_T; i++) {
                ObjTri *t = &objT[nObjT++];
                t->a = (unsigned short)fidx[0];
                t->b = (unsigned short)fidx[i];
                t->c = (unsigned short)fidx[i + 1];
                t->r = curR; t->g = curG; t->b = curB;
            }
        }
        p = (*eol == '\n' || *eol == '\r') ? (eol + 1) : eol;
    }
    free(buf);

    if (nObjV < 3 || nObjT < 1) return;

    // Auto-centrado, auto-escala a 0.68m y orientacion hacia adelante (+Z)
    float minX = objV[0].x, maxX = minX;
    float minY = objV[0].y, maxY = minY;
    float minZ = objV[0].z, maxZ = minZ;
    for (int i = 1; i < nObjV; i++) {
        if (objV[i].x < minX) minX = objV[i].x;
        if (objV[i].x > maxX) maxX = objV[i].x;
        if (objV[i].y < minY) minY = objV[i].y;
        if (objV[i].y > maxY) maxY = objV[i].y;
        if (objV[i].z < minZ) minZ = objV[i].z;
        if (objV[i].z > maxZ) maxZ = objV[i].z;
    }
    float cx = (minX + maxX) * 0.5f, cy = (minY + maxY) * 0.5f, cz = (minZ + maxZ) * 0.5f;
    float sx = maxX - minX, sy = maxY - minY, sz = maxZ - minZ;
    float maxSpan = sx;
    if (sy > maxSpan) maxSpan = sy;
    if (sz > maxSpan) maxSpan = sz;
    if (maxSpan < 1e-5f) maxSpan = 1.0f;
    float scale = 0.68f / maxSpan;
    int swapXZ = (sx > sz);

    for (int i = 0; i < nObjV; i++) {
        float x = (objV[i].x - cx) * scale;
        float y = (objV[i].y - cy) * scale;
        float z = (objV[i].z - cz) * scale;
        if (swapXZ) {
            objV[i] = v3(z, y, -x);
        } else {
            objV[i] = v3(x, y, z);
        }
    }

    // Calcular normales por triangulo para sombreado 3D
    for (int i = 0; i < nObjT; i++) {
        V3 a = objV[objT[i].a], b = objV[objT[i].b], c = objV[objT[i].c];
        V3 u = v3(b.x - a.x, b.y - a.y, b.z - a.z);
        V3 w = v3(c.x - a.x, c.y - a.y, c.z - a.z);
        float nx = u.y * w.z - u.z * w.y;
        float ny = u.z * w.x - u.x * w.z;
        float nz = u.x * w.y - u.y * w.x;
        float ln = sqrtf(nx * nx + ny * ny + nz * nz);
        if (ln > 1e-6f) { nx /= ln; ny /= ln; nz /= ln; }
        objT[i].nx = nx; objT[i].ny = ny; objT[i].nz = nz;
    }

    objLoaded = 1;
}

// =========================================================
// TEXTURAS EN VRAM (CORREGIDO: SIN queue_exec VACIO)
// =========================================================
static void set_px(u32 *mem, int x, int y, int r, int g, int b)
{
    if (r < 0) r = 0;
    if (r > 255) r = 255;
    if (g < 0) g = 0;
    if (g > 255) g = 255;
    if (b < 0) b = 0;
    if (b > 255) b = 255;
    mem[y * 64 + x] = (u32)(r | (g << 8) | (b << 16) | (0x80 << 24));
}

static int hash2(int x, int y)
{
    int n = x * 374761393 + y * 668265263;
    n = (n ^ (n >> 13)) * 1274126177;
    return (n ^ (n >> 16)) & 0xFF;
}

static void init_textures(void)
{
    for (int t = 0; t < NUM_TEX; t++) {
        GSTEXTURE *tx = &textures[t];
        memset(tx, 0, sizeof(GSTEXTURE));
        tx->Width = 64; tx->Height = 64;
        tx->PSM = GS_PSM_CT32;
        tx->Filter = GS_FILTER_LINEAR;
        tx->Mem = memalign(128, 64 * 64 * 4);
        u32 *mem = (u32 *)tx->Mem;

        for (int y = 0; y < 64; y++) {
            for (int x = 0; x < 64; x++) {
                int n = (hash2(x, y) & 31) - 16;
                if (t == TEX_SAND) {
                    int s = (x == 0 || y == 0 || x == 32 || y == 32) ? -14 : 0;
                    set_px(mem, x, y, 208 + n + s, 178 + n + s, 126 + n + s);
                } else if (t == TEX_BRICK) {
                    int row = y / 16, ox = (x + (row & 1) * 16) & 31;
                    int m = (y % 16 < 2 || ox < 2) ? -36 : 0;
                    set_px(mem, x, y, 188 + n + m, 150 + n + m, 104 + n + m);
                } else if (t == TEX_CRATE) {
                    int b = (x < 5 || x > 58 || y < 5 || y > 58);
                    int d = (abs(x - y) < 4 || abs((63 - x) - y) < 4);
                    set_px(mem, x, y, (b || d) ? 122 + n : 172 + n, (b || d) ? 78 + n : 120 + n, (b || d) ? 40 + n : 64 + n);
                } else {
                    int rib = ((x & 7) < 2) ? -22 : 10;
                    set_px(mem, x, y, 110 + n + rib, 125 + n + rib, 145 + n + rib);
                }
            }
        }
        tx->Vram = gsKit_vram_alloc(gs, gsKit_texture_size(64, 64, GS_PSM_CT32), GSKIT_ALLOC_USERBUFFER);
        FlushCache(0);
        gsKit_texture_upload(gs, tx);
    }
}

// =========================================================
// MAPAS IDENTICOS: DE_DUST2 Y CS_ASSAULT
// =========================================================
static void add_box(float x, float y0, float z, float sx, float sz, float h, int tex, int r, int g, int b)
{
    if (nboxes >= MAX_BOXES) return;
    boxes[nboxes++] = (Box){x, y0, z, sx, sz, h, tex, (unsigned char)r, (unsigned char)g, (unsigned char)b};
}

static void add_wall(float x0, float z0, float x1, float z1, float thick, float h, int tex, int r, int g, int b)
{
    float dx = x1 - x0, dz = z1 - z0, len = sqrtf(dx * dx + dz * dz);
    int segs = (int)(len / 5.5f) + 1;
    for (int i = 0; i < segs; i++) {
        float t = (i + 0.5f) / segs;
        float sx = (fabsf(dx) > fabsf(dz)) ? (len / segs * 0.5f) : thick;
        float sz = (fabsf(dz) >= fabsf(dx)) ? (len / segs * 0.5f) : thick;
        add_box(x0 + dx * t, 0.0f, z0 + dz * t, sx, sz, h, tex, r, g, b);
    }
}

static void load_map(int idx)
{
    nboxes = 0;
    if (idx == 0) {
        // DE_DUST2
        arenaHalf = 36.0f; floorTex = TEX_SAND;
        skyTR = 32; skyTG = 92; skyTB = 175; skyBR = 205; skyBG = 195; skyBB = 170;
        add_wall(-35, -35,  35, -35, 1.0f, 6.5f, TEX_BRICK, 240, 225, 200);
        add_wall(-35,  35,  35,  35, 1.0f, 6.5f, TEX_BRICK, 240, 225, 200);
        add_wall(-35, -35, -35,  35, 1.0f, 6.5f, TEX_BRICK, 240, 225, 200);
        add_wall( 35, -35,  35,  35, 1.0f, 6.5f, TEX_BRICK, 240, 225, 200);

        add_wall(-24, 0, -4.5f, 0, 1.2f, 5.5f, TEX_BRICK, 235, 215, 185);
        add_wall( 4.5f, 0,  24, 0, 1.2f, 5.5f, TEX_BRICK, 235, 215, 185);
        add_box(0.0f, 4.2f, 0.0f, 5.0f, 1.3f, 1.6f, TEX_BRICK, 225, 205, 175);

        add_box(0.0f, 0.0f, -12.0f, 1.4f, 1.4f, 1.8f, TEX_CRATE, 255, 245, 230);
        add_box(-10.0f, 0.0f, -10.0f, 1.5f, 1.5f, 2.2f, TEX_CRATE, 255, 245, 230);
        add_box( 10.0f, 0.0f, -10.0f, 1.5f, 1.5f, 2.2f, TEX_CRATE, 255, 245, 230);

        for (int i = 0; i < 4; i++)
            add_box(16.0f, 0.0f, 6.0f + i * 2.2f, 2.0f, 1.1f, (i + 1) * 0.6f, TEX_BRICK, 235, 220, 190);
        add_box(22.0f, 0.0f, 18.0f, 5.0f, 5.0f, 2.4f, TEX_BRICK, 240, 225, 195);
        add_box(22.0f, 2.4f, 18.0f, 1.3f, 1.3f, 1.5f, TEX_CRATE, 255, 245, 230);
        add_box(-20.0f, 0.0f, 16.0f, 4.5f, 4.5f, 1.8f, TEX_BRICK, 235, 220, 190);
        add_box(-20.0f, 1.8f, 16.0f, 1.4f, 1.4f, 1.6f, TEX_CRATE, 255, 245, 230);
    } else {
        // CS_ASSAULT
        arenaHalf = 34.0f; floorTex = TEX_METAL;
        skyTR = 18; skyTG = 24; skyTB = 42; skyBR = 70; skyBG = 85; skyBB = 110;
        add_wall(-33, -33,  33, -33, 1.0f, 7.5f, TEX_METAL, 170, 180, 195);
        add_wall(-33,  33,  33,  33, 1.0f, 7.5f, TEX_METAL, 170, 180, 195);
        add_wall(-33, -33, -33,  33, 1.0f, 7.5f, TEX_METAL, 170, 180, 195);
        add_wall( 33, -33,  33,  33, 1.0f, 7.5f, TEX_METAL, 170, 180, 195);

        add_box(-10.0f, 0.0f, -6.0f, 2.4f, 5.2f, 3.2f, TEX_METAL, 85, 130, 210);
        add_box( 10.0f, 0.0f, -6.0f, 2.4f, 5.2f, 3.2f, TEX_METAL, 200, 75, 70);
        add_box(  0.0f, 0.0f,  8.0f, 5.2f, 2.4f, 3.2f, TEX_METAL, 90, 175, 120);
        add_box(-12.0f, 0.0f, 14.0f, 2.4f, 4.5f, 3.2f, TEX_METAL, 200, 150, 65);
        add_box( 12.0f, 0.0f, 14.0f, 2.4f, 4.5f, 3.2f, TEX_METAL, 85, 130, 210);
        for (int i = 0; i < 4; i++)
            add_box(14.5f, 0.0f, -12.0f + i * 1.8f, 1.5f, 0.9f, (i + 1) * 0.8f, TEX_CRATE, 250, 240, 220);
        add_box(0.0f, 3.2f, -6.0f, 7.6f, 1.6f, 0.4f, TEX_METAL, 180, 190, 200);
    }
}

static void spawn_bot(Bot *b, int idx)
{
    float ang = idx * 1.05f + 0.4f, dist = 12.0f + (idx % 3) * 6.0f;
    b->homeX = sinf(ang) * dist; b->homeZ = cosf(ang) * dist;
    if (b->homeZ < -12.0f) b->homeZ = 14.0f;
    b->x = b->homeX; b->z = b->homeZ; b->y = 0.0f;
    b->vx = b->vz = 0.0f; b->yaw = 0.0f; b->ph = idx * 1.1f;
    b->shootCd = 1.4f + (idx % 3) * 0.4f;
    b->flashT = 0.0f; b->respT = 0.0f; b->hp = 100; b->active = 1;
}

static void reset_match(void)
{
    load_map(mapIdx);
    camX = 0.0f; camZ = -24.0f; footY = 0.0f;
    vx = vz = vy = 0.0f; yaw = 0.0f; pitch = 0.0f;
    crouch = 0; curEye = EYE_STAND; hp = 100.0f; stam = 100.0f;
    zoomed = 0; reloadT = 0.0f; fireCd = 0.0f; dmgFlashT = 0.0f;
    for (int i = 0; i < NUM_WPNS; i++) ammo[i] = maxAmmo[i];
    for (int i = 0; i < MAX_BOTS; i++) spawn_bot(&bots[i], i);
    for (int i = 0; i < MAX_PARTS; i++) parts[i].life = 0.0f;
    for (int i = 0; i < MAX_TRACERS; i++) tracers[i].life = 0.0f;
}

// =========================================================
// MOTOR 3D Y RENDERIZADO DEL MODELO AK47.OBJ
// =========================================================
static V3 to_cam(V3 p)
{
    float dx = p.x - camX, dy = p.y - camY, dz = p.z - camZ;
    float cx = dx * cosY - dz * sinY, cz = dx * sinY + dz * cosY;
    return v3(cx, dy * cosP - cz * sinP, dy * sinP + cz * cosP);
}

static int clip_uv(const V3UV *in, int n, V3UV *out, int pl, float lx, float ly)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        V3UV a = in[i], b = in[(i + 1) % n];
        float da = 0.0f, db = 0.0f;
        if (pl == 0)      { da = a.z - NEAR_Z;   db = b.z - NEAR_Z; }
        else if (pl == 1) { da = a.x + a.z * lx; db = b.x + b.z * lx; }
        else if (pl == 2) { da = a.z * lx - a.x; db = b.z * lx - b.x; }
        else if (pl == 3) { da = a.y + a.z * ly; db = b.y + b.z * ly; }
        else              { da = a.z * ly - a.y; db = b.z * ly - b.y; }
        int ai = (da >= 0.0f), bi = (db >= 0.0f);
        if (ai && m < 15) out[m++] = a;
        if (ai != bi && m < 15) {
            float den = da - db;
            float t = (fabsf(den) > 1e-6f) ? (da / den) : 0.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            out[m++] = (V3UV){a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
                              a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t};
        }
    }
    return m;
}

static void draw_cam_poly(const V3UV *c, int n, int tex, float shade, int r, int g, int b, int useFog)
{
    V3UV A[16], B[16];
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;
    float lx = (hw / focal) * 1.05f, ly = (hh / focal) * 1.05f;
    for (int i = 0; i < n; i++) A[i] = c[i];
    int m = clip_uv(A, n, B, 0, lx, ly);
    m = clip_uv(B, m, A, 1, lx, ly);
    m = clip_uv(A, m, B, 2, lx, ly);
    m = clip_uv(B, m, A, 3, lx, ly);
    m = clip_uv(A, m, B, 4, lx, ly);
    if (m < 3) return;

    float fog = 1.0f, sx[16], sy[16];
    if (useFog) {
        float d = 0.0f;
        for (int i = 0; i < m; i++) d += B[i].z;
        fog = 1.0f - (d / m) / FOG_FAR;
        if (fog < 0.0f) fog = 0.0f;
        if (fog > 1.0f) fog = 1.0f;
    }
    for (int i = 0; i < m; i++) {
        sx[i] = hw + (B[i].x / B[i].z) * focal;
        sy[i] = hh - (B[i].y / B[i].z) * focal;
    }
    if (tex >= 0 && tex < NUM_TEX) {
        float lum = shade * (0.35f + 0.65f * fog);
        u64 tc = col((int)(r * 0.5f * lum), (int)(g * 0.5f * lum), (int)(b * 0.5f * lum));
        GSTEXTURE *tx = &textures[tex];
        for (int i = 1; i < m - 1; i++)
            gsKit_prim_triangle_texture_3d(gs, tx, sx[0], sy[0], 0, B[0].u, B[0].v,
                sx[i], sy[i], 0, B[i].u, B[i].v, sx[i + 1], sy[i + 1], 0, B[i + 1].u, B[i + 1].v, tc);
    } else {
        int fr = (int)(skyBR + (r * shade - skyBR) * fog);
        int fg = (int)(skyBG + (g * shade - skyBG) * fog);
        int fb = (int)(skyBB + (b * shade - skyBB) * fog);
        if (!useFog) { fr = (int)(r * shade); fg = (int)(g * shade); fb = (int)(b * shade); }
        u64 fc = col(fr, fg, fb);
        for (int i = 1; i < m - 1; i++)
            gsKit_prim_triangle(gs, sx[0], sy[0], sx[i], sy[i], sx[i + 1], sy[i + 1], 0, fc);
    }
}

static void draw_quad(const V3 *w, int tex, float shade, int r, int g, int b)
{
    static const float uv[4][2] = {{0.5f, 0.5f}, {63.5f, 0.5f}, {63.5f, 63.5f}, {0.5f, 63.5f}};
    V3UV c[4];
    for (int i = 0; i < 4; i++) {
        V3 p = to_cam(w[i]);
        c[i] = (V3UV){p.x, p.y, p.z, uv[i][0], uv[i][1]};
    }
    draw_cam_poly(c, 4, tex, shade, r, g, b, 1);
}

static int cmp_faces(const void *a, const void *b)
{
    float da = ((const Face *)a)->distSq, db = ((const Face *)b)->distSq;
    return (da < db) - (da > db);
}

static int cmp_obj(const void *a, const void *b)
{
    float za = ((const ObjSort *)a)->z, zb = ((const ObjSort *)b)->z;
    return (za < zb) - (za > zb);
}

static void push_face(V3 p0, V3 p1, V3 p2, V3 p3, V3 n, int tex, float shade, int r, int g, int b)
{
    if (nfaces >= MAX_FACES) return;
    V3 ctr = v3((p0.x + p2.x) * 0.5f, (p0.y + p2.y) * 0.5f, (p0.z + p2.z) * 0.5f);
    float dx = camX - ctr.x, dy = camY - ctr.y, dz = camZ - ctr.z;
    if (dx * n.x + dy * n.y + dz * n.z <= 0.0f) return;
    Face *f = &faces[nfaces++];
    f->v[0] = p0; f->v[1] = p1; f->v[2] = p2; f->v[3] = p3;
    f->tex = tex; f->shade = shade;
    f->r = (unsigned char)r; f->g = (unsigned char)g; f->b = (unsigned char)b;
    f->distSq = dx * dx + dy * dy + dz * dz;
}

static int f_skip(float x, float z, float rad)
{
    float dx = x - camX, dz = z - camZ;
    if (dx * dx + dz * dz > (FOG_FAR + rad) * (FOG_FAR + rad)) return 1;
    float cz = dx * sinY + dz * cosY;
    if (cz < -(rad + 1.5f)) return 1;
    float cx = dx * cosY - dz * sinY;
    if (fabsf(cx) > cz * ((gs->Width * 0.5f / focal) * 1.15f) + rad + 2.0f) return 1;
    return 0;
}

static void add_aabb(float x, float y0, float z, float sx, float sz, float y1, int tex, int r, int g, int b, int bot)
{
    if (f_skip(x, z, sx + sz)) return;
    push_face(v3(x - sx, y1, z - sz), v3(x + sx, y1, z - sz), v3(x + sx, y1, z + sz), v3(x - sx, y1, z + sz), v3(0, 1, 0), tex, 1.0f, r, g, b);
    if (bot)
        push_face(v3(x - sx, y0, z + sz), v3(x + sx, y0, z + sz), v3(x + sx, y0, z - sz), v3(x - sx, y0, z - sz), v3(0, -1, 0), tex, 0.5f, r, g, b);
    push_face(v3(x + sx, y0, z - sz), v3(x + sx, y0, z + sz), v3(x + sx, y1, z + sz), v3(x + sx, y1, z - sz), v3(1, 0, 0), tex, 0.68f, r, g, b);
    push_face(v3(x - sx, y0, z + sz), v3(x - sx, y0, z - sz), v3(x - sx, y1, z - sz), v3(x - sx, y1, z + sz), v3(-1, 0, 0), tex, 0.68f, r, g, b);
    push_face(v3(x + sx, y0, z + sz), v3(x - sx, y0, z + sz), v3(x - sx, y1, z + sz), v3(x + sx, y1, z + sz), v3(0, 0, 1), tex, 0.85f, r, g, b);
    push_face(v3(x - sx, y0, z - sz), v3(x + sx, y0, z - sz), v3(x + sx, y1, z - sz), v3(x - sx, y1, z - sz), v3(0, 0, -1), tex, 0.85f, r, g, b);
}

static void draw_ak47_obj_viewmodel(float bx, float by, float bz)
{
    float s = objFlip180 ? -1.0f : 1.0f;
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;

    for (int i = 0; i < nObjT; i++) {
        V3 va = objV[objT[i].a], vb = objV[objT[i].b], vc = objV[objT[i].c];
        objSort[i].idx = i;
        objSort[i].z = bz + (va.z + vb.z + vc.z) * (s / 3.0f);
    }
    qsort(objSort, nObjT, sizeof(ObjSort), cmp_obj);

    for (int i = 0; i < nObjT; i++) {
        const ObjTri *t = &objT[objSort[i].idx];
        V3 p[3] = { objV[t->a], objV[t->b], objV[t->c] };
        float sx[3], sy[3];
        int ok = 1;
        for (int k = 0; k < 3; k++) {
            float vx1 = bx + p[k].x * s;
            float vy1 = by + p[k].y;
            float vz1 = bz + p[k].z * s;
            if (vz1 < 0.08f) { ok = 0; break; }
            sx[k] = hw + (vx1 / vz1) * focal;
            sy[k] = hh - (vy1 / vz1) * focal;
        }
        if (!ok) continue;
        float ndl = fabsf(t->nx * 0.35f + t->ny * 0.80f - t->nz * 0.45f);
        float sh = 0.48f + 0.52f * ndl;
        gsKit_prim_triangle(gs, sx[0], sy[0], sx[1], sy[1], sx[2], sy[2], 0,
                            col((int)(t->r * sh), (int)(t->g * sh), (int)(t->b * sh)));
    }
}

static void draw_weapon(void)
{
    if (zoomed && curWpn == W_AWP) return;
    float dip = (reloadT > 0.0f) ? sinf(reloadT * 3.14159f) * 0.14f : 0.0f;
    float bx = 0.23f + cosf(walkBob * 0.5f) * 0.01f;
    float by = -0.21f + sinf(walkBob) * 0.012f - dip;
    float bz = 0.52f - recoil;

    if (curWpn == W_AK47 && objLoaded) {
        draw_ak47_obj_viewmodel(bx, by, bz);
    } else {
        // Respaldo / AWP
        int r = (curWpn == W_AWP) ? 65 : 145, g = (curWpn == W_AWP) ? 115 : 88, b = (curWpn == W_AWP) ? 55 : 42;
        V3UV q[4];
        V3 c = v3(bx, by, bz);
        q[0] = (V3UV){c.x - 0.03f, c.y + 0.04f, c.z - 0.15f, 0, 0};
        q[1] = (V3UV){c.x + 0.03f, c.y + 0.04f, c.z - 0.15f, 0, 0};
        q[2] = (V3UV){c.x + 0.03f, c.y + 0.04f, c.z + 0.25f, 0, 0};
        q[3] = (V3UV){c.x - 0.03f, c.y + 0.04f, c.z + 0.25f, 0, 0};
        draw_cam_poly(q, 4, -1, 1.0f, r, g, b, 0);
    }

    if (muzzleT > 0.0f) {
        V3UV f[3];
        f[0] = (V3UV){bx - 0.05f, by + 0.02f, bz + 0.42f, 0, 0};
        f[1] = (V3UV){bx + 0.05f, by + 0.02f, bz + 0.42f, 0, 0};
        f[2] = (V3UV){bx,         by + 0.11f, bz + 0.42f, 0, 0};
        draw_cam_poly(f, 3, -1, 1.0f, 255, 235, 95, 0);
    }
}

// =========================================================
// FISICAS, DISPARO Y BOTS
// =========================================================
static float ray_box(V3 o, V3 d, float minx, float maxx, float miny, float maxy, float minz, float maxz)
{
    float tmin = 0.0f, tmax = 90.0f;
    float *ov = &o.x, *dv = &d.x;
    float mn[3] = {minx, miny, minz}, mx[3] = {maxx, maxy, maxz};
    for (int i = 0; i < 3; i++) {
        if (fabsf(dv[i]) < 1e-6f) {
            if (ov[i] < mn[i] || ov[i] > mx[i]) return -1.0f;
        } else {
            float inv = 1.0f / dv[i];
            float t1 = (mn[i] - ov[i]) * inv, t2 = (mx[i] - ov[i]) * inv;
            if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; }
            if (t1 > tmin) tmin = t1;
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) return -1.0f;
        }
    }
    return (tmin > 0.0f) ? tmin : -1.0f;
}

static void sparks(float x, float y, float z, int n, int r, int g, int b)
{
    for (int i = 0; i < MAX_PARTS && n > 0; i++) {
        if (parts[i].life <= 0.0f) {
            parts[i] = (Part){x, y, z, ((rand() % 200) - 100) * 0.06f, (rand() % 80) * 0.07f + 1.4f,
                              ((rand() % 200) - 100) * 0.06f, 0.34f, (unsigned char)r, (unsigned char)g, (unsigned char)b};
            n--;
        }
    }
}

static void add_tr(V3 a, V3 b, int r, int g, int bl)
{
    for (int i = 0; i < MAX_TRACERS; i++) {
        if (tracers[i].life <= 0.0f) {
            tracers[i] = (Tracer){a, b, 0.07f, (unsigned char)r, (unsigned char)g, (unsigned char)bl};
            return;
        }
    }
}

static void shoot(void)
{
    if (reloadT > 0.0f) return;
    if (ammo[curWpn] <= 0) { reloadT = 1.15f; return; }
    ammo[curWpn]--;
    fireCd = wRate[curWpn];
    recoil = (curWpn == W_AWP) ? 0.14f : 0.06f;
    muzzleT = 0.05f;

    V3 orig = v3(camX, camY, camZ), dir = v3(sinY * cosP, sinP, cosY * cosP);
    float best = 85.0f;
    int hitK = 0, hitI = -1;
    if (dir.y < -1e-4f) {
        float tf = -orig.y / dir.y;
        if (tf > 0.0f && tf < best) best = tf;
    }
    for (int i = 0; i < nboxes; i++) {
        const Box *b = &boxes[i];
        float t = ray_box(orig, dir, b->x - b->sx, b->x + b->sx, b->y0, b->y0 + b->h, b->z - b->sz, b->z + b->sz);
        if (t > 0.0f && t < best) { best = t; hitK = 1; hitI = i; }
    }
    for (int i = 0; i < MAX_BOTS; i++) {
        Bot *bt = &bots[i];
        if (!bt->active) continue;
        float tb = ray_box(orig, dir, bt->x - 0.42f, bt->x + 0.42f, bt->y, bt->y + 1.4f, bt->z - 0.42f, bt->z + 0.42f);
        if (tb > 0.0f && tb < best) { best = tb; hitK = 2; hitI = i; }
        float th = ray_box(orig, dir, bt->x - 0.26f, bt->x + 0.26f, bt->y + 1.4f, bt->y + 1.9f, bt->z - 0.26f, bt->z + 0.26f);
        if (th > 0.0f && th < best) { best = th; hitK = 3; hitI = i; }
    }

    V3 hpP = v3(orig.x + dir.x * best, orig.y + dir.y * best, orig.z + dir.z * best);
    V3 rightW = v3(cosY, 0.0f, -sinY);
    V3 muz = v3(camX + dir.x * 0.6f + rightW.x * 0.22f, camY + dir.y * 0.6f - 0.14f, camZ + dir.z * 0.6f + rightW.z * 0.22f);
    add_tr(muz, hpP, 255, 235, 110);

    if (hitK == 1) sparks(hpP.x, hpP.y, hpP.z, 5, 240, 210, 120);
    else if ((hitK == 2 || hitK == 3) && hitI >= 0) {
        Bot *bt = &bots[hitI];
        bt->hp -= wDmg[curWpn] * ((hitK == 3) ? 2 : 1);
        bt->flashT = 0.12f; hitmarkT = 0.14f;
        sparks(hpP.x, hpP.y, hpP.z, 8, (hitK == 3) ? 255 : 220, (hitK == 3) ? 220 : 50, 40);
        if (bt->hp <= 0) {
            bt->active = 0; bt->respT = 3.5f; kills++;
            sparks(bt->x, bt->y + 1.0f, bt->z, 16, 255, 80, 30);
        }
    }
    if (ammo[curWpn] <= 0) reloadT = 1.15f;
}

static float dead(float v) { return (fabsf(v) < 0.2f) ? 0.0f : v; }

static void collide(float h)
{
    for (int i = 0; i < nboxes; i++) {
        const Box *b = &boxes[i];
        float top = b->y0 + b->h;
        if (footY >= top - STEP_H || (footY + h) <= b->y0) continue;
        float minx = b->x - b->sx - PR, maxx = b->x + b->sx + PR;
        float minz = b->z - b->sz - PR, maxz = b->z + b->sz + PR;
        if (camX > minx && camX < maxx && camZ > minz && camZ < maxz) {
            float dl = camX - minx, dr = maxx - camX, dd = camZ - minz, du = maxz - camZ;
            float m = dl;
            int k = 0;
            if (dr < m) { m = dr; k = 1; }
            if (dd < m) { m = dd; k = 2; }
            if (du < m) { k = 3; }
            if (k == 0) { camX = minx; vx = 0; }
            else if (k == 1) { camX = maxx; vx = 0; }
            else if (k == 2) { camZ = minz; vz = 0; }
            else { camZ = maxz; vz = 0; }
        }
    }
}

static float ground_at(void)
{
    float g = 0.0f;
    for (int i = 0; i < nboxes; i++) {
        const Box *b = &boxes[i];
        float top = b->y0 + b->h;
        if (fabsf(camX - b->x) <= b->sx + PR && fabsf(camZ - b->z) <= b->sz + PR &&
            footY >= top - STEP_H && top > g) {
            g = top;
        }
    }
    return g;
}

static void pad_wait(void)
{
    int s;
    do { s = padGetState(0, 0); }
    while (s != PAD_STATE_STABLE && s != PAD_STATE_FINDCTP1 && s != PAD_STATE_DISCONN);
}

static void pad_start(void)
{
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);
    padInit(0);
    padPortOpen(0, 0, padBuf);
    pad_wait();
    padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
    pad_wait();
}

static void update(void)
{
    static u32 prev = 0;
    struct padButtonStatus pad;
    u32 btn = 0, jp = 0;
    float lx = 0, ly = 0, rx = 0, ry = 0;

    int ps = padGetState(0, 0);
    if (ps == PAD_STATE_DISCONN) padNeedsInit = 1;
    else if (ps == PAD_STATE_STABLE || ps == PAD_STATE_FINDCTP1) {
        if (padNeedsInit) {
            padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
            padNeedsInit = 0;
        }
        if (padRead(0, 0, &pad) != 0) {
            btn = 0xffff ^ pad.btns;
            jp = btn & ~prev;
            lx = dead((pad.ljoy_h - 128) / 128.0f);
            ly = dead((128 - pad.ljoy_v) / 128.0f);
            rx = dead((pad.rjoy_h - 128) / 128.0f);
            ry = dead((128 - pad.rjoy_v) / 128.0f);
            prev = btn;
        }
    }

    if (gameState == STATE_MENU) {
        menuAng += 0.25f * DT;
        camX = sinf(menuAng) * 20.0f; camZ = cosf(menuAng) * 20.0f; camY = 8.5f;
        yaw = menuAng + 3.14159f; pitch = -0.26f;
        sinY = sinf(yaw); cosY = cosf(yaw); sinP = sinf(pitch); cosP = cosf(pitch);
        focal = baseFocal;
        if (jp & PAD_UP)   menuCur = (menuCur + 1) % 2;
        if (jp & PAD_DOWN) menuCur = (menuCur + 1) % 2;
        if ((jp & (PAD_LEFT | PAD_RIGHT)) && menuCur == 1) {
            mapIdx = 1 - mapIdx;
            load_map(mapIdx);
        }
        if ((jp & PAD_CROSS && menuCur == 0) || (jp & PAD_START)) {
            kills = 0; reset_match(); gameState = STATE_PLAY;
        }
        return;
    }

    if (gameState == STATE_PAUSE) {
        if (jp & PAD_UP)   pauseCur = (pauseCur + 2) % 3;
        if (jp & PAD_DOWN) pauseCur = (pauseCur + 1) % 3;
        if (jp & PAD_START) gameState = STATE_PLAY;
        if (jp & PAD_CROSS) {
            if (pauseCur == 0) gameState = STATE_PLAY;
            else if (pauseCur == 1) { reset_match(); gameState = STATE_PLAY; }
            else { load_map(mapIdx); gameState = STATE_MENU; }
        }
        return;
    }

    if (jp & PAD_START) { pauseCur = 0; gameState = STATE_PAUSE; return; }
    if (jp & PAD_DOWN) objFlip180 = !objFlip180;
    if (jp & PAD_TRIANGLE) { curWpn = (curWpn + 1) % NUM_WPNS; reloadT = 0; zoomed = 0; }
    if (jp & PAD_L2) zoomed = !zoomed;
    if ((jp & PAD_R2) && ammo[curWpn] < maxAmmo[curWpn] && reloadT <= 0.0f) reloadT = 1.15f;
    if (jp & PAD_SQUARE) crouch = !crouch;

    float aimS = zoomed ? (curWpn == W_AWP ? 0.35f : 0.65f) : 1.0f;
    yaw += rx * 2.5f * aimS * DT; pitch += ry * 2.0f * aimS * DT;
    if (pitch > 1.4f) pitch = 1.4f;
    if (pitch < -1.4f) pitch = -1.4f;

    int moving = (fabsf(lx) > 0.05f || fabsf(ly) > 0.05f);
    int sprint = (btn & PAD_L1) && !crouch && !zoomed && moving && stam > 2.0f;
    if (sprint) stam -= 24.0f * DT;
    else stam += 18.0f * DT;
    if (stam < 0) stam = 0;
    if (stam > 100) stam = 100;

    float spd = crouch ? 3.5f : (sprint ? 9.8f : 6.2f);
    float sy = sinf(yaw), cy = cosf(yaw);
    vx += ((sy * ly + cy * lx) * spd - vx) * 11.5f * DT;
    vz += ((cy * ly - sy * lx) * spd - vz) * 11.5f * DT;

    float targetEye = crouch ? EYE_CROUCH : EYE_STAND;
    curEye += (targetEye - curEye) * 12.0f * DT;
    camX += vx * DT; camZ += vz * DT;
    if (camX > arenaHalf - PR) camX = arenaHalf - PR;
    if (camX < -arenaHalf + PR) camX = -arenaHalf + PR;
    if (camZ > arenaHalf - PR) camZ = arenaHalf - PR;
    if (camZ < -arenaHalf + PR) camZ = -arenaHalf + PR;
    collide(curEye + 0.15f);

    float g = ground_at();
    if (footY < g && footY >= g - STEP_H && vy <= 0.0f) footY = g;
    if ((btn & PAD_CROSS) && footY <= g + 0.02f && vy <= 0.0f) vy = 7.8f;
    vy -= 22.0f * DT; footY += vy * DT;
    if (footY < g) { footY = g; vy = 0.0f; }
    camY = footY + curEye;

    float targetFoc = zoomed ? (curWpn == W_AWP ? baseFocal * 2.6f : baseFocal * 1.45f) : baseFocal;
    focal += (targetFoc - focal) * 14.0f * DT;

    float hSpd = sqrtf(vx * vx + vz * vz);
    if (footY <= g + 0.03f && hSpd > 0.4f) walkBob += DT * hSpd * 1.7f;

    if (fireCd > 0.0f) fireCd -= DT;
    if (recoil > 0.0f) recoil -= 0.45f * DT;
    if (recoil < 0.0f) recoil = 0.0f;
    if (muzzleT > 0.0f) muzzleT -= DT;
    if (hitmarkT > 0.0f) hitmarkT -= DT;
    if (dmgFlashT > 0.0f) dmgFlashT -= DT;
    if (reloadT > 0.0f) { reloadT -= DT; if (reloadT <= 0.0f) ammo[curWpn] = maxAmmo[curWpn]; }

    sinY = sinf(yaw); cosY = cosf(yaw); sinP = sinf(pitch); cosP = cosf(pitch);
    if ((btn & PAD_R1) && fireCd <= 0.0f) shoot();

    for (int i = 0; i < MAX_BOTS; i++) {
        Bot *bt = &bots[i];
        if (!bt->active) { bt->respT -= DT; if (bt->respT <= 0.0f) spawn_bot(bt, i); continue; }
        if (bt->flashT > 0.0f) bt->flashT -= DT;
        bt->ph += 1.2f * DT;
        bt->x += (bt->homeX + sinf(bt->ph) * 4.5f - bt->x) * 1.4f * DT;
        bt->z += (bt->homeZ + cosf(bt->ph * 0.8f) * 4.5f - bt->z) * 1.4f * DT;
        float dx = camX - bt->x, dz = camZ - bt->z;
        bt->shootCd -= DT;
        if (dx * dx + dz * dz < 34.0f * 34.0f && bt->shootCd <= 0.0f) {
            bt->shootCd = 1.6f + (rand() % 8) * 0.1f;
            add_tr(v3(bt->x, bt->y + 1.4f, bt->z), v3(camX, camY - 0.2f, camZ), 255, 65, 45);
            if ((rand() % 100) < 28) { hp -= 8.0f; dmgFlashT = 0.22f; }
        }
    }
    for (int i = 0; i < MAX_PARTS; i++) {
        if (parts[i].life > 0.0f) {
            parts[i].life -= DT; parts[i].vy -= 18.0f * DT;
            parts[i].x += parts[i].vx * DT; parts[i].y += parts[i].vy * DT; parts[i].z += parts[i].vz * DT;
            if (parts[i].y < 0.05f) { parts[i].y = 0.05f; parts[i].vy *= -0.3f; }
        }
    }
    for (int i = 0; i < MAX_TRACERS; i++) if (tracers[i].life > 0.0f) tracers[i].life -= DT;
    if (hp <= 0.0f) reset_match();
}

static void render_world(void)
{
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;
    gsKit_prim_quad_gouraud(gs, 0, 0, 0, hh + 35, gs->Width, 0, gs->Width, hh + 35, 0,
        col(skyTR, skyTG, skyTB), col(skyBR, skyBG, skyBB), col(skyTR, skyTG, skyTB), col(skyBR, skyBG, skyBB));

    float tile = 5.5f;
    int n = (int)(2 * arenaHalf / tile);
    for (int i = 0; i < n; i++) {
        float x0 = -arenaHalf + i * tile, xc = x0 + tile * 0.5f;
        for (int j = 0; j < n; j++) {
            float z0 = -arenaHalf + j * tile, zc = z0 + tile * 0.5f;
            if (f_skip(xc, zc, 5.5f)) continue;
            V3 q[4] = {v3(x0, 0, z0), v3(x0 + tile, 0, z0), v3(x0 + tile, 0, z0 + tile), v3(x0, 0, z0 + tile)};
            draw_quad(q, floorTex, ((i + j) & 1) ? 1.0f : 0.90f, 235, 235, 235);
        }
    }

    nfaces = 0;
    for (int i = 0; i < nboxes; i++)
        add_aabb(boxes[i].x, boxes[i].y0, boxes[i].z, boxes[i].sx, boxes[i].sz, boxes[i].y0 + boxes[i].h,
                 boxes[i].tex, boxes[i].r, boxes[i].g, boxes[i].b, boxes[i].y0 > 0.05f);

    for (int i = 0; i < MAX_BOTS; i++) {
        const Bot *bt = &bots[i];
        if (!bt->active) continue;
        int fl = (bt->flashT > 0.0f);
        add_aabb(bt->x, 0.0f, bt->z, 0.34f, 0.25f, 1.40f, -1, fl ? 255 : 175, fl ? 255 : 55, fl ? 255 : 45, 0);
        add_aabb(bt->x, 1.40f, bt->z, 0.22f, 0.22f, 1.88f, -1, fl ? 255 : 225, fl ? 255 : 185, fl ? 255 : 145, 0);
    }

    qsort(faces, nfaces, sizeof(Face), cmp_faces);
    for (int i = 0; i < nfaces; i++)
        draw_quad(faces[i].v, faces[i].tex, faces[i].shade, faces[i].r, faces[i].g, faces[i].b);

    for (int i = 0; i < MAX_TRACERS; i++) {
        if (tracers[i].life > 0.0f) {
            V3 ca = to_cam(tracers[i].a), cb = to_cam(tracers[i].b);
            if (ca.z >= NEAR_Z && cb.z >= NEAR_Z)
                gsKit_prim_line(gs, hw + (ca.x / ca.z) * focal, hh - (ca.y / ca.z) * focal,
                                hw + (cb.x / cb.z) * focal, hh - (cb.y / cb.z) * focal, 0, col(tracers[i].r, tracers[i].g, tracers[i].b));
        }
    }
    for (int i = 0; i < MAX_PARTS; i++) {
        if (parts[i].life > 0.0f) {
            V3 cp = to_cam(v3(parts[i].x, parts[i].y, parts[i].z));
            if (cp.z > NEAR_Z && fabsf(cp.x) < cp.z * 1.1f && fabsf(cp.y) < cp.z * 1.1f) {
                float px = hw + (cp.x / cp.z) * focal, py = hh - (cp.y / cp.z) * focal;
                gsKit_prim_sprite(gs, px - 3, py - 3, px + 3, py + 3, 0, col(parts[i].r, parts[i].g, parts[i].b));
            }
        }
    }
}

static void render_hud(void)
{
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;
    draw_weapon();

    if (zoomed && curWpn == W_AWP) {
        u64 blk = col(0, 0, 0);
        gsKit_prim_sprite(gs, 0, 0, hw - 135, gs->Height, 0, blk);
        gsKit_prim_sprite(gs, hw + 135, 0, gs->Width, gs->Height, 0, blk);
        gsKit_prim_line(gs, hw - 135, hh, hw + 135, hh, 0, blk);
        gsKit_prim_line(gs, hw, 0, hw, gs->Height, 0, blk);
    } else {
        float sp = 5.0f + recoil * 50.0f;
        u64 ch = col(80, 255, 90);
        gsKit_prim_line(gs, hw - sp - 6, hh, hw - sp, hh, 0, ch);
        gsKit_prim_line(gs, hw + sp, hh, hw + sp + 6, hh, 0, ch);
        gsKit_prim_line(gs, hw, hh - sp - 6, hw, hh - sp, 0, ch);
        gsKit_prim_line(gs, hw, hh + sp, hw, hh + sp + 6, 0, ch);
    }
    if (hitmarkT > 0.0f) {
        u64 hm = col(255, 50, 50);
        gsKit_prim_line(gs, hw - 8, hh - 8, hw - 3, hh - 3, 0, hm);
        gsKit_prim_line(gs, hw + 3, hh - 3, hw + 8, hh - 8, 0, hm);
        gsKit_prim_line(gs, hw - 8, hh + 8, hw - 3, hh + 3, 0, hm);
        gsKit_prim_line(gs, hw + 3, hh + 3, hw + 8, hh + 8, 0, hm);
    }

    gsKit_prim_sprite(gs, 24, 24, 100, 100, 0, col(14, 28, 18));
    gsKit_prim_sprite(gs, 60, 60, 64, 64, 0, col(100, 255, 130));
    for (int i = 0; i < MAX_BOTS; i++) {
        if (!bots[i].active) continue;
        float dx = bots[i].x - camX, dz = bots[i].z - camZ;
        float lx = (dx * cosY - dz * sinY) * 0.9f, ly = (dx * sinY + dz * cosY) * 0.9f;
        if (lx > 34) lx = 34;
        if (lx < -34) lx = -34;
        if (ly > 34) ly = 34;
        if (ly < -34) ly = -34;
        gsKit_prim_sprite(gs, 62 + lx - 2, 62 - ly - 2, 62 + lx + 2, 62 - ly + 2, 0, col(255, 55, 45));
    }

    draw_text(gs->Width - 185, 24, 2.4f, col(255, 200, 45), "KILLS:");
    draw_int(gs->Width - 100, 24, 2.4f, col(255, 255, 255), kills);
    draw_text(gs->Width - 185, 44, 2.0f, objLoaded ? col(80, 245, 120) : col(255, 210, 60),
              objLoaded ? "OBJ:OK" : "OBJ:NO");

    gsKit_prim_sprite(gs, 24, gs->Height - 64, 175, gs->Height - 24, 0, col(18, 22, 18));
    draw_text(34, gs->Height - 52, 3.8f, col(255, 190, 40), "+");
    draw_int(62, gs->Height - 52, 3.8f, col(255, 190, 40), (int)hp);
    gsKit_prim_sprite(gs, 34, gs->Height - 30, 34 + 1.3f * stam, gs->Height - 26, 0, col(60, 210, 240));

    gsKit_prim_sprite(gs, gs->Width - 195, gs->Height - 64, gs->Width - 24, gs->Height - 24, 0, col(18, 22, 18));
    draw_text(gs->Width - 182, gs->Height - 54, 2.4f, col(200, 215, 200), wNames[curWpn]);
    draw_int(gs->Width - 82, gs->Height - 52, 3.8f, col(255, 190, 40), ammo[curWpn]);
}

static void render_menu(void)
{
    gsKit_prim_sprite(gs, 42, 42, 360, gs->Height - 42, 0, col(20, 26, 20));
    draw_text(58, 58, 3.4f, col(255, 195, 45), "COUNTER-STRIKE");
    draw_text(58, 86, 2.3f, objLoaded ? col(90, 235, 120) : col(255, 180, 60),
              objLoaded ? "AK47.OBJ CARGADO!" : "SIN AK47.OBJ (RESPALDO)");

    u64 cs = col(255, 220, 50), cn = col(210, 220, 210);
    draw_text(62, 140, 3.0f, (menuCur == 0) ? cs : cn, (menuCur == 0) ? "> PLAY" : "  PLAY");
    draw_text(62, 186, 2.5f, (menuCur == 1) ? cs : cn, (menuCur == 1) ? "> MAPA:" : "  MAPA:");
    draw_text(165, 186, 2.5f, col(100, 235, 130), mapNames[mapIdx]);

    draw_text(58, gs->Height - 86, 2.0f, col(175, 185, 175), "RUTA: MODELS/AK47.OBJ");
    draw_text(58, gs->Height - 64, 2.0f, col(175, 185, 175), "X: JUGAR   IZQ/DER: MAPA");
}

static void render_pause(void)
{
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;
    gsKit_prim_sprite(gs, hw - 120, hh - 78, hw + 120, hh + 78, 0, col(20, 24, 20));
    u64 cs = col(255, 220, 50), cn = col(210, 220, 210);
    draw_text(hw - 95, hh - 46, 2.5f, (pauseCur == 0) ? cs : cn, (pauseCur == 0) ? "> SEGUIR" : "  SEGUIR");
    draw_text(hw - 95, hh - 10, 2.5f, (pauseCur == 1) ? cs : cn, (pauseCur == 1) ? "> REINICIAR" : "  REINICIAR");
    draw_text(hw - 95, hh + 26, 2.5f, (pauseCur == 2) ? cs : cn, (pauseCur == 2) ? "> MENU" : "  MENU");
}

int main(int argc, char *argv[])
{
    set_base_dir(argc, argv);
    SifInitRpc(0);
    pad_start();
    load_ak47_obj();

    gs = gsKit_init_global();
    gs->PSM = GS_PSM_CT24;
    gs->PSMZ = GS_PSMZ_16S;
    gs->DoubleBuffering = GS_SETTING_ON;
    gs->ZBuffering = GS_SETTING_OFF;

    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);

    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);

    baseFocal = gs->Width * 0.5f;
    focal = baseFocal;
    init_textures();
    load_map(mapIdx);

    u64 clr = col(20, 30, 50);
    while (1) {
        update();
        gsKit_clear(gs, clr);
        render_world();
        if (gameState == STATE_MENU) render_menu();
        else {
            render_hud();
            if (gameState == STATE_PAUSE) render_pause();
        }
        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }
    return 0;
}
// FIN DEL ARCHIVO
