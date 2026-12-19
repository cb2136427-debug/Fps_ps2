// CS 1.6 PS2 "HACKS GRID" ENGINE - 60 FPS + models/AK47.obj + ESP Wallhack
// Compila directo con tu Makefile actual (gsKit + dmaKit + libpad + m).
// Controles:
//   Stick Izq/Der = mover/mirar | R1 = disparar | L2 = zoom | R2 = recargar
//   X = saltar | L1 = correr | Cuadrado = agachar | Circulo = Wallhack ESP ON/OFF
//   Flecha Abajo = girar 180 grados el .OBJ | START = reiniciar
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <libpad.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define NEAR_Z      0.20f
#define ARENA       40.0f
#define FOG_FAR     68.0f
#define DT          (1.0f / 60.0f)
#define PR          0.42f
#define STEP_H      0.38f

#define MAX_FACES   1024
#define MAX_BOTS    6
#define MAX_PARTS   48
#define MAX_TRACERS 10

#define MAX_OBJ_V   4096
#define MAX_OBJ_T   4096
#define MAX_MATS    32

static char padBuf[256] __attribute__((aligned(64)));
static GSGLOBAL *gs;
static char baseDir[128] = "";

typedef struct { float x, y, z; } V3;
typedef struct { float x, y0, z, sx, sz, h; } Box;
typedef struct {
    float x, y, z, homeX, homeZ, vx, vz, ph, shootCd, flashT, respT;
    int hp, active;
} Bot;
typedef struct { float x, y, z, vx, vy, vz, life; unsigned char r, g, b; } Part;
typedef struct { V3 a, b; float life; unsigned char r, g, b; } Tracer;
typedef struct { V3 v[4]; float shade, distSq; unsigned char r, g, b; } Face;

typedef struct { char name[32]; unsigned char r, g, b; } ObjMat;
typedef struct { unsigned short a, b, c; float nx, ny, nz; unsigned char r, g, b; } ObjTri;
typedef struct { int idx; float z; } ObjSort;

static V3 objV[MAX_OBJ_V];
static ObjTri objT[MAX_OBJ_T];
static ObjSort objSort[MAX_OBJ_T];
static ObjMat objMats[MAX_MATS];
static int nObjV = 0, nObjT = 0, nMats = 0, objLoaded = 0, objFlip = 0;

// Geometria limpia para testeo y coberturas
static Box boxes[] = {
    {  0.0f, 0.0f,   0.0f, 3.5f, 3.5f, 2.0f },
    {  0.0f, 0.0f,  -5.5f, 2.0f, 1.0f, 1.0f },
    {-12.0f, 0.0f,   8.0f, 2.2f, 2.2f, 3.2f },
    { 12.0f, 0.0f,  -8.0f, 2.2f, 2.2f, 3.2f },
    {-16.0f, 0.0f, -14.0f, 3.0f, 1.5f, 2.6f },
    { 16.0f, 0.0f,  14.0f, 3.0f, 1.5f, 2.6f },
    { -6.0f, 0.0f,  18.0f, 1.6f, 1.6f, 1.4f },
    {  6.0f, 0.0f, -18.0f, 1.6f, 1.6f, 1.4f },
};
#define NBOX ((int)(sizeof(boxes) / sizeof(boxes[0])))

static Bot bots[MAX_BOTS];
static Part parts[MAX_PARTS];
static Tracer tracers[MAX_TRACERS];
static Face faces[MAX_FACES];
static int nfaces = 0;

static float camX = 0.0f, camY = 1.7f, camZ = -24.0f, yaw = 0.0f, pitch = 0.0f;
static float vx = 0.0f, vz = 0.0f, vy = 0.0f, footY = 0.0f, curEye = 1.7f;
static int crouch = 0, zoomed = 0, espOn = 1, padNeedsInit = 0;
static float hp = 100.0f, stam = 100.0f;
static int kills = 0, ammo = 30;
static float sinY = 0.0f, cosY = 1.0f, sinP = 0.0f, cosP = 1.0f;
static float baseFocal = 320.0f, focal = 320.0f;

static float fireCd = 0.0f, reloadT = 0.0f, recoil = 0.0f, muzzleT = 0.0f;
static float hitmarkT = 0.0f, dmgFlashT = 0.0f, walkBob = 0.0f;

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

// =========================================================
// CARGADOR .OBJ + .MTL DESDE CARPETA models/ AL LADO DEL ELF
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

static FILE *open_asset(const char *rel)
{
    char path[192];
    FILE *f = NULL;
    if (baseDir[0] != '\0') {
        snprintf(path, sizeof(path), "%s%s", baseDir, rel);
        f = fopen(path, "rb");
        if (f) return f;
    }
    static const char *pref[4] = { "mass:/", "mass0:/", "mc0:/", "host:" };
    for (int i = 0; i < 4; i++) {
        snprintf(path, sizeof(path), "%s%s", pref[i], rel);
        f = fopen(path, "rb");
        if (f) return f;
    }
    return NULL;
}

static char *read_buf(FILE *f)
{
    int cap = 262144;
    char *buf = (char *)malloc((size_t)cap);
    if (!buf) { fclose(f); return NULL; }
    int total = 0, n = 0;
    while (total < cap - 4097 && (n = (int)fread(buf + total, 1, 4096, f)) > 0) total += n;
    buf[total] = '\0';
    fclose(f);
    return buf;
}

static char *skip_ws(char *p) { while (*p == ' ' || *p == '\t') p++; return p; }

static char *next_word(char *p, char *out, int maxL)
{
    p = skip_ws(p);
    int i = 0;
    while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        if (i < maxL - 1) out[i++] = *p;
        p++;
    }
    out[i] = '\0';
    return p;
}

static void load_mtl(const char *rel)
{
    FILE *f = open_asset(rel);
    if (!f) return;
    char *buf = read_buf(f);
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
            objMats[cur].r = 145; objMats[cur].g = 150; objMats[cur].b = 158;
        } else if (cur >= 0 && strncmp(s, "Kd ", 3) == 0) {
            char *q = s + 3;
            float r = strtof(q, &q), g = strtof(q, &q), b = strtof(q, &q);
            objMats[cur].r = (unsigned char)(r * 255.0f);
            objMats[cur].g = (unsigned char)(g * 255.0f);
            objMats[cur].b = (unsigned char)(b * 255.0f);
        }
        p = (*eol == '\n' || *eol == '\r') ? (eol + 1) : eol;
    }
    free(buf);
}

static void load_ak47(void)
{
    load_mtl("models/AK47.mtl");
    FILE *f = open_asset("models/AK47.obj");
    if (!f) f = open_asset("models/ak47.obj");
    if (!f) return;
    char *buf = read_buf(f);
    if (!buf) return;

    unsigned char cr = 150, cg = 152, cb = 160;
    char *p = buf;
    while (*p) {
        char *eol = p;
        while (*eol && *eol != '\n' && *eol != '\r') eol++;
        if (*eol) *eol++ = '\0';
        char *s = skip_ws(p);
        if (s[0] == 'v' && (s[1] == ' ' || s[1] == '\t') && nObjV < MAX_OBJ_V) {
            char *q = s + 2;
            float x = strtof(q, &q), y = strtof(q, &q), z = strtof(q, &q);
            objV[nObjV++] = v3(x, y, z);
        } else if (strncmp(s, "usemtl ", 7) == 0) {
            char mn[32];
            next_word(s + 7, mn, 32);
            cr = 145; cg = 150; cb = 158;
            for (int i = 0; i < nMats; i++) {
                if (strcmp(objMats[i].name, mn) == 0) {
                    cr = objMats[i].r; cg = objMats[i].g; cb = objMats[i].b; break;
                }
            }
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
                t->r = cr; t->g = cg; t->b = cb;
            }
        }
        p = (*eol == '\n' || *eol == '\r') ? (eol + 1) : eol;
    }
    free(buf);
    if (nObjV < 3 || nObjT < 1) return;

    float minX = objV[0].x, maxX = minX, minY = objV[0].y, maxY = minY, minZ = objV[0].z, maxZ = minZ;
    for (int i = 1; i < nObjV; i++) {
        if (objV[i].x < minX) minX = objV[i].x;
        if (objV[i].x > maxX) maxX = objV[i].x;
        if (objV[i].y < minY) minY = objV[i].y;
        if (objV[i].y > maxY) maxY = objV[i].y;
        if (objV[i].z < minZ) minZ = objV[i].z;
        if (objV[i].z > maxZ) maxZ = objV[i].z;
    }
    float cx = (minX + maxX) * 0.5f, cy = (minY + maxY) * 0.5f, cz = (minZ + maxZ) * 0.5f;
    float sx = maxX - minX, sy = maxY - minY, sz = maxZ - minZ, ms = sx;
    if (sy > ms) ms = sy;
    if (sz > ms) ms = sz;
    if (ms < 1e-5f) ms = 1.0f;
    float sc = 0.68f / ms;
    int swapXZ = (sx > sz);
    for (int i = 0; i < nObjV; i++) {
        float x = (objV[i].x - cx) * sc, y = (objV[i].y - cy) * sc, z = (objV[i].z - cz) * sc;
        objV[i] = swapXZ ? v3(z, y, -x) : v3(x, y, z);
    }
    for (int i = 0; i < nObjT; i++) {
        V3 a = objV[objT[i].a], b = objV[objT[i].b], c = objV[objT[i].c];
        V3 u = v3(b.x - a.x, b.y - a.y, b.z - a.z), w = v3(c.x - a.x, c.y - a.y, c.z - a.z);
        float nx = u.y * w.z - u.z * w.y, ny = u.z * w.x - u.x * w.z, nz = u.x * w.y - u.y * w.x;
        float ln = sqrtf(nx * nx + ny * ny + nz * nz);
        if (ln > 1e-6f) { nx /= ln; ny /= ln; nz /= ln; }
        objT[i].nx = nx; objT[i].ny = ny; objT[i].nz = nz;
    }
    objLoaded = 1;
}

// =========================================================
// MOTOR 3D WIREFRAME HACKS + CLIPPING 5 PLANOS
// =========================================================
static V3 to_cam(V3 p)
{
    float dx = p.x - camX, dy = p.y - camY, dz = p.z - camZ;
    return v3(dx * cosY - dz * sinY, dy * cosP - (dx * sinY + dz * cosY) * sinP, dy * sinP + (dx * sinY + dz * cosY) * cosP);
}

static void draw_line_3d(V3 wa, V3 wb, u64 c)
{
    V3 a = to_cam(wa), b = to_cam(wb);
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;
    float lx = (hw / focal) * 1.02f, ly = (hh / focal) * 1.02f;
    float t0 = 0.0f, t1 = 1.0f;
    V3 d = v3(b.x - a.x, b.y - a.y, b.z - a.z);
    for (int p = 0; p < 5; p++) {
        float num = 0.0f, den = 0.0f;
        if (p == 0)      { num = a.z - NEAR_Z;   den = -d.z; }
        else if (p == 1) { num = a.x + a.z * lx; den = -(d.x + d.z * lx); }
        else if (p == 2) { num = a.z * lx - a.x; den = -(d.z * lx - d.x); }
        else if (p == 3) { num = a.y + a.z * ly; den = -(d.y + d.z * ly); }
        else             { num = a.z * ly - a.y; den = -(d.z * ly - d.y); }
        if (fabsf(den) < 1e-6f) {
            if (num < 0.0f) return;
        } else {
            float r = num / den;
            if (den < 0.0f) { if (r > t0) t0 = r; }
            else            { if (r < t1) t1 = r; }
            if (t0 > t1) return;
        }
    }
    V3 p0 = v3(a.x + d.x * t0, a.y + d.y * t0, a.z + d.z * t0);
    V3 p1 = v3(a.x + d.x * t1, a.y + d.y * t1, a.z + d.z * t1);
    gsKit_prim_line(gs, hw + (p0.x / p0.z) * focal, hh - (p0.y / p0.z) * focal,
                        hw + (p1.x / p1.z) * focal, hh - (p1.y / p1.z) * focal, 0, c);
}

static int clip_plane(const V3 *in, int n, V3 *out, int pl, float lx, float ly)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        V3 a = in[i], b = in[(i + 1) % n];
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
            out[m++] = v3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
        }
    }
    return m;
}

static void draw_poly(const V3 *w, float sh, int r, int g, int b)
{
    V3 A[16], B[16];
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;
    float lx = (hw / focal) * 1.05f, ly = (hh / focal) * 1.05f;
    for (int i = 0; i < 4; i++) A[i] = to_cam(w[i]);
    int m = clip_plane(A, 4, B, 0, lx, ly);
    m = clip_plane(B, m, A, 1, lx, ly);
    m = clip_plane(A, m, B, 2, lx, ly);
    m = clip_plane(B, m, A, 3, lx, ly);
    m = clip_plane(A, m, B, 4, lx, ly);
    if (m < 3) return;
    float d = 0.0f;
    for (int i = 0; i < m; i++) d += B[i].z;
    float f = 1.0f - (d / m) / FOG_FAR;
    if (f < 0.0f) f = 0.0f;
    if (f > 1.0f) f = 1.0f;
    u64 c = col((int)(22 + (r * sh - 22) * f), (int)(26 + (g * sh - 26) * f), (int)(34 + (b * sh - 34) * f));
    float sx[16], sy[16];
    for (int i = 0; i < m; i++) {
        sx[i] = hw + (B[i].x / B[i].z) * focal;
        sy[i] = hh - (B[i].y / B[i].z) * focal;
    }
    for (int i = 1; i < m - 1; i++)
        gsKit_prim_triangle(gs, sx[0], sy[0], sx[i], sy[i], sx[i + 1], sy[i + 1], 0, c);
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

static void push_face(V3 p0, V3 p1, V3 p2, V3 p3, V3 n, float sh, int r, int g, int b)
{
    if (nfaces >= MAX_FACES) return;
    V3 ctr = v3((p0.x + p2.x) * 0.5f, (p0.y + p2.y) * 0.5f, (p0.z + p2.z) * 0.5f);
    float dx = camX - ctr.x, dy = camY - ctr.y, dz = camZ - ctr.z;
    if (dx * n.x + dy * n.y + dz * n.z <= 0.0f) return;
    Face *f = &faces[nfaces++];
    f->v[0] = p0; f->v[1] = p1; f->v[2] = p2; f->v[3] = p3;
    f->shade = sh; f->r = (unsigned char)r; f->g = (unsigned char)g; f->b = (unsigned char)b;
    f->distSq = dx * dx + dy * dy + dz * dz;
}

static void add_aabb(float x, float y0, float z, float sx, float sz, float y1, int r, int g, int b)
{
    push_face(v3(x - sx, y1, z - sz), v3(x + sx, y1, z - sz), v3(x + sx, y1, z + sz), v3(x - sx, y1, z + sz), v3(0, 1, 0), 1.0f, r, g, b);
    push_face(v3(x + sx, y0, z - sz), v3(x + sx, y0, z + sz), v3(x + sx, y1, z + sz), v3(x + sx, y1, z - sz), v3(1, 0, 0), 0.7f, r, g, b);
    push_face(v3(x - sx, y0, z + sz), v3(x - sx, y0, z - sz), v3(x - sx, y1, z - sz), v3(x - sx, y1, z + sz), v3(-1, 0, 0), 0.7f, r, g, b);
    push_face(v3(x + sx, y0, z + sz), v3(x - sx, y0, z + sz), v3(x - sx, y1, z + sz), v3(x + sx, y1, z + sz), v3(0, 0, 1), 0.85f, r, g, b);
    push_face(v3(x - sx, y0, z - sz), v3(x + sx, y0, z - sz), v3(x + sx, y1, z - sz), v3(x - sx, y1, z - sz), v3(0, 0, -1), 0.85f, r, g, b);
}

static void draw_wire_box(float x, float y0, float z, float sx, float sz, float y1, u64 c)
{
    float x0 = x - sx, x1 = x + sx, z0 = z - sz, z1 = z + sz;
    draw_line_3d(v3(x0, y0, z0), v3(x1, y0, z0), c);
    draw_line_3d(v3(x1, y0, z0), v3(x1, y0, z1), c);
    draw_line_3d(v3(x1, y0, z1), v3(x0, y0, z1), c);
    draw_line_3d(v3(x0, y0, z1), v3(x0, y0, z0), c);
    draw_line_3d(v3(x0, y1, z0), v3(x1, y1, z0), c);
    draw_line_3d(v3(x1, y1, z0), v3(x1, y1, z1), c);
    draw_line_3d(v3(x1, y1, z1), v3(x0, y1, z1), c);
    draw_line_3d(v3(x0, y1, z1), v3(x0, y1, z0), c);
    draw_line_3d(v3(x0, y0, z0), v3(x0, y1, z0), c);
    draw_line_3d(v3(x1, y0, z0), v3(x1, y1, z0), c);
    draw_line_3d(v3(x1, y0, z1), v3(x1, y1, z1), c);
    draw_line_3d(v3(x0, y0, z1), v3(x0, y1, z1), c);
}

static void draw_ak47_obj(float bx, float by, float bz)
{
    float s = objFlip ? -1.0f : 1.0f, hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;
    for (int i = 0; i < nObjT; i++) {
        objSort[i].idx = i;
        objSort[i].z = bz + (objV[objT[i].a].z + objV[objT[i].b].z + objV[objT[i].c].z) * (s / 3.0f);
    }
    qsort(objSort, nObjT, sizeof(ObjSort), cmp_obj);
    for (int i = 0; i < nObjT; i++) {
        const ObjTri *t = &objT[objSort[i].idx];
        V3 p[3] = { objV[t->a], objV[t->b], objV[t->c] };
        float sx[3], sy[3];
        int ok = 1;
        for (int k = 0; k < 3; k++) {
            float vx1 = bx + p[k].x * s, vy1 = by + p[k].y, vz1 = bz + p[k].z * s;
            if (vz1 < 0.08f) { ok = 0; break; }
            sx[k] = hw + (vx1 / vz1) * focal;
            sy[k] = hh - (vy1 / vz1) * focal;
        }
        if (!ok) continue;
        float sh = 0.48f + 0.52f * fabsf(t->nx * 0.35f + t->ny * 0.80f - t->nz * 0.45f);
        gsKit_prim_triangle(gs, sx[0], sy[0], sx[1], sy[1], sx[2], sy[2], 0,
                            col((int)(t->r * sh), (int)(t->g * sh), (int)(t->b * sh)));
    }
}

// =========================================================
// BOTS, DISPARO Y CONTROLES
// =========================================================
static void spawn_bot(Bot *b, int i)
{
    float ang = i * 1.05f + 0.4f, d = 12.0f + (i % 3) * 6.0f;
    b->homeX = sinf(ang) * d; b->homeZ = cosf(ang) * d;
    if (b->homeZ < -12.0f) b->homeZ = 14.0f;
    b->x = b->homeX; b->z = b->homeZ; b->y = 0.0f;
    b->vx = b->vz = 0.0f; b->ph = i * 1.1f;
    b->shootCd = 1.5f + (i % 3) * 0.4f;
    b->flashT = 0.0f; b->respT = 0.0f; b->hp = 100; b->active = 1;
}

static void reset_all(void)
{
    camX = 0.0f; camZ = -24.0f; footY = 0.0f;
    vx = vz = vy = 0.0f; yaw = 0.0f; pitch = 0.0f;
    hp = 100.0f; stam = 100.0f; ammo = 30;
    for (int i = 0; i < MAX_BOTS; i++) spawn_bot(&bots[i], i);
    for (int i = 0; i < MAX_PARTS; i++) parts[i].life = 0.0f;
    for (int i = 0; i < MAX_TRACERS; i++) tracers[i].life = 0.0f;
}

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
    if (reloadT > 0.0f || ammo <= 0) { if (ammo <= 0 && reloadT <= 0.0f) reloadT = 1.15f; return; }
    ammo--; fireCd = 0.11f; recoil = 0.06f; muzzleT = 0.05f;

    V3 orig = v3(camX, camY, camZ), dir = v3(sinY * cosP, sinP, cosY * cosP);
    float best = 85.0f;
    int hitK = 0, hitI = -1;
    if (dir.y < -1e-4f) { float tf = -orig.y / dir.y; if (tf > 0.0f && tf < best) best = tf; }
    for (int i = 0; i < NBOX; i++) {
        const Box *b = &boxes[i];
        float t = ray_box(orig, dir, b->x - b->sx, b->x + b->sx, b->y0, b->y0 + b->h, b->z - b->sz, b->z + b->sz);
        if (t > 0.0f && t < best) { best = t; hitK = 1; hitI = i; }
    }
    for (int i = 0; i < MAX_BOTS; i++) {
        Bot *bt = &bots[i];
        if (!bt->active) continue;
        float tb = ray_box(orig, dir, bt->x - 0.4f, bt->x + 0.4f, 0, 1.4f, bt->z - 0.4f, bt->z + 0.4f);
        if (tb > 0.0f && tb < best) { best = tb; hitK = 2; hitI = i; }
        float th = ray_box(orig, dir, bt->x - 0.25f, bt->x + 0.25f, 1.4f, 1.9f, bt->z - 0.25f, bt->z + 0.25f);
        if (th > 0.0f && th < best) { best = th; hitK = 3; hitI = i; }
    }
    V3 hpP = v3(orig.x + dir.x * best, orig.y + dir.y * best, orig.z + dir.z * best);
    V3 rightW = v3(cosY, 0.0f, -sinY);
    add_tr(v3(camX + dir.x * 0.6f + rightW.x * 0.2f, camY + dir.y * 0.6f - 0.14f, camZ + dir.z * 0.6f + rightW.z * 0.2f), hpP, 0, 240, 255);
    if (hitK == 1) sparks(hpP.x, hpP.y, hpP.z, 5, 100, 240, 255);
    else if ((hitK == 2 || hitK == 3) && hitI >= 0) {
        Bot *bt = &bots[hitI];
        bt->hp -= (hitK == 3) ? 95 : 36;
        bt->flashT = 0.12f; hitmarkT = 0.14f;
        sparks(hpP.x, hpP.y, hpP.z, 8, 255, (hitK == 3) ? 220 : 50, 40);
        if (bt->hp <= 0) { bt->active = 0; bt->respT = 3.2f; kills++; sparks(bt->x, 1.0f, bt->z, 16, 255, 80, 30); }
    }
    if (ammo <= 0) reloadT = 1.15f;
}

static void collide(float h)
{
    for (int i = 0; i < NBOX; i++) {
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
    for (int i = 0; i < NBOX; i++) {
        const Box *b = &boxes[i];
        float top = b->y0 + b->h;
        if (fabsf(camX - b->x) <= b->sx + PR && fabsf(camZ - b->z) <= b->sz + PR && footY >= top - STEP_H && top > g) g = top;
    }
    return g;
}

static void pad_wait(void)
{
    int s;
    do { s = padGetState(0, 0); } while (s != PAD_STATE_STABLE && s != PAD_STATE_FINDCTP1 && s != PAD_STATE_DISCONN);
}

static void pad_start(void)
{
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);
    padInit(0); padPortOpen(0, 0, padBuf); pad_wait();
    padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK); pad_wait();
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
        if (padNeedsInit) { padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK); padNeedsInit = 0; }
        if (padRead(0, 0, &pad) != 0) {
            btn = 0xffff ^ pad.btns; jp = btn & ~prev; prev = btn;
            lx = (fabsf((pad.ljoy_h - 128) / 128.0f) < 0.2f) ? 0 : (pad.ljoy_h - 128) / 128.0f;
            ly = (fabsf((128 - pad.ljoy_v) / 128.0f) < 0.2f) ? 0 : (128 - pad.ljoy_v) / 128.0f;
            rx = (fabsf((pad.rjoy_h - 128) / 128.0f) < 0.2f) ? 0 : (pad.rjoy_h - 128) / 128.0f;
            ry = (fabsf((128 - pad.rjoy_v) / 128.0f) < 0.2f) ? 0 : (128 - pad.rjoy_v) / 128.0f;
        }
    }

    if (jp & PAD_START)  reset_all();
    if (jp & PAD_CIRCLE) espOn = !espOn;
    if (jp & PAD_DOWN)   objFlip = !objFlip;
    if (jp & PAD_L2)     zoomed = !zoomed;
    if (jp & PAD_SQUARE) crouch = !crouch;
    if ((jp & PAD_R2) && ammo < 30 && reloadT <= 0.0f) reloadT = 1.15f;

    float aimS = zoomed ? 0.45f : 1.0f;
    yaw += rx * 2.6f * aimS * DT; pitch += ry * 2.1f * aimS * DT;
    if (pitch > 1.4f) pitch = 1.4f;
    if (pitch < -1.4f) pitch = -1.4f;

    int moving = (fabsf(lx) > 0.05f || fabsf(ly) > 0.05f);
    int sprint = (btn & PAD_L1) && !crouch && !zoomed && moving && stam > 2.0f;
    if (sprint) stam -= 22.0f * DT;
    else stam += 18.0f * DT;
    if (stam < 0) stam = 0;
    if (stam > 100) stam = 100;

    float spd = crouch ? 3.5f : (sprint ? 10.2f : 6.4f);
    float sy = sinf(yaw), cy = cosf(yaw);
    vx += ((sy * ly + cy * lx) * spd - vx) * 12.0f * DT;
    vz += ((cy * ly - sy * lx) * spd - vz) * 12.0f * DT;
    curEye += ((crouch ? 0.95f : 1.70f) - curEye) * 12.0f * DT;

    camX += vx * DT; camZ += vz * DT;
    if (camX > ARENA - PR) camX = ARENA - PR;
    if (camX < -ARENA + PR) camX = -ARENA + PR;
    if (camZ > ARENA - PR) camZ = ARENA - PR;
    if (camZ < -ARENA + PR) camZ = -ARENA + PR;
    collide(curEye + 0.15f);

    float g = ground_at();
    if (footY < g && footY >= g - STEP_H && vy <= 0.0f) footY = g;
    if ((btn & PAD_CROSS) && footY <= g + 0.02f && vy <= 0.0f) vy = 7.9f;
    vy -= 22.0f * DT; footY += vy * DT;
    if (footY < g) { footY = g; vy = 0.0f; }
    camY = footY + curEye;

    focal += ((zoomed ? baseFocal * 1.8f : baseFocal) - focal) * 14.0f * DT;
    float hSpd = sqrtf(vx * vx + vz * vz);
    if (footY <= g + 0.03f && hSpd > 0.4f) walkBob += DT * hSpd * 1.7f;

    if (fireCd > 0.0f) fireCd -= DT;
    if (recoil > 0.0f) recoil -= 0.45f * DT;
    if (recoil < 0.0f) recoil = 0.0f;
    if (muzzleT > 0.0f) muzzleT -= DT;
    if (hitmarkT > 0.0f) hitmarkT -= DT;
    if (dmgFlashT > 0.0f) dmgFlashT -= DT;
    if (reloadT > 0.0f) { reloadT -= DT; if (reloadT <= 0.0f) ammo = 30; }

    sinY = sinf(yaw); cosY = cosf(yaw); sinP = sinf(pitch); cosP = cosf(pitch);
    if ((btn & PAD_R1) && fireCd <= 0.0f) shoot();

    for (int i = 0; i < MAX_BOTS; i++) {
        Bot *bt = &bots[i];
        if (!bt->active) { bt->respT -= DT; if (bt->respT <= 0.0f) spawn_bot(bt, i); continue; }
        if (bt->flashT > 0.0f) bt->flashT -= DT;
        bt->ph += 1.3f * DT;
        bt->x += (bt->homeX + sinf(bt->ph) * 4.5f - bt->x) * 1.4f * DT;
        bt->z += (bt->homeZ + cosf(bt->ph * 0.8f) * 4.5f - bt->z) * 1.4f * DT;
        float dx = camX - bt->x, dz = camZ - bt->z;
        bt->shootCd -= DT;
        if (dx * dx + dz * dz < 34.0f * 34.0f && bt->shootCd <= 0.0f) {
            bt->shootCd = 1.6f + (rand() % 8) * 0.1f;
            add_tr(v3(bt->x, 1.4f, bt->z), v3(camX, camY - 0.2f, camZ), 255, 65, 45);
            if ((rand() % 100) < 25) { hp -= 8.0f; dmgFlashT = 0.2f; }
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
    if (hp <= 0.0f) reset_all();
}

static void render(void)
{
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;

    // 1) Piso plano gris uniforme + Grilla 3D de geometria estilo hacks/wireframe
    for (int i = -10; i < 10; i++) {
        for (int j = -10; j < 10; j++) {
            float x0 = i * 4.0f, z0 = j * 4.0f;
            V3 q[4] = {v3(x0, 0, z0), v3(x0 + 4.0f, 0, z0), v3(x0 + 4.0f, 0, z0 + 4.0f), v3(x0, 0, z0 + 4.0f)};
            draw_poly(q, 1.0f, 72, 76, 84);
        }
    }
    u64 gridCol = col(65, 195, 220);
    u64 subCol  = col(95, 108, 120);
    for (int k = -40; k <= 40; k += 4) {
        u64 lc = (k % 16 == 0) ? gridCol : subCol;
        draw_line_3d(v3((float)k, 0.01f, -40.0f), v3((float)k, 0.01f, 40.0f), lc);
        draw_line_3d(v3(-40.0f, 0.01f, (float)k), v3(40.0f, 0.01f, (float)k), lc);
    }

    // 2) Bloques y Bots ordenados + Lineas wireframe en cada bloque
    nfaces = 0;
    for (int i = 0; i < NBOX; i++)
        add_aabb(boxes[i].x, boxes[i].y0, boxes[i].z, boxes[i].sx, boxes[i].sz, boxes[i].y0 + boxes[i].h, 96, 102, 112);

    for (int i = 0; i < MAX_BOTS; i++) {
        const Bot *bt = &bots[i];
        if (!bt->active) continue;
        int fl = (bt->flashT > 0.0f);
        add_aabb(bt->x, 0.0f, bt->z, 0.32f, 0.24f, 1.40f, fl ? 255 : 175, fl ? 255 : 55, fl ? 255 : 45);
        add_aabb(bt->x, 1.40f, bt->z, 0.20f, 0.20f, 1.88f, fl ? 255 : 225, fl ? 255 : 185, fl ? 255 : 145);
    }

    qsort(faces, nfaces, sizeof(Face), cmp_faces);
    for (int i = 0; i < nfaces; i++)
        draw_poly(faces[i].v, faces[i].shade, faces[i].r, faces[i].g, faces[i].b);

    u64 edgeC = col(150, 175, 195);
    for (int i = 0; i < NBOX; i++)
        draw_wire_box(boxes[i].x, boxes[i].y0, boxes[i].z, boxes[i].sx, boxes[i].sz, boxes[i].y0 + boxes[i].h, edgeC);

    // 3) WALLHACK ESP (cajas verdes a traves de las paredes + trazador al enemigo!)
    if (espOn) {
        u64 espBox = col(50, 255, 95);
        u64 espLn  = col(255, 50, 60);
        for (int i = 0; i < MAX_BOTS; i++) {
            if (!bots[i].active) continue;
            draw_wire_box(bots[i].x, 0.0f, bots[i].z, 0.42f, 0.42f, 1.92f, espBox);
            draw_line_3d(v3(camX, camY - 0.6f, camZ), v3(bots[i].x, 0.9f, bots[i].z), espLn);
        }
    }

    for (int i = 0; i < MAX_TRACERS; i++) {
        if (tracers[i].life > 0.0f)
            draw_line_3d(tracers[i].a, tracers[i].b, col(tracers[i].r, tracers[i].g, tracers[i].b));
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

    // 4) AK47.obj en 1a persona
    float dip = (reloadT > 0.0f) ? sinf(reloadT * 3.14159f) * 0.14f : 0.0f;
    float bx = 0.23f + cosf(walkBob * 0.5f) * 0.01f;
    float by = -0.21f + sinf(walkBob) * 0.012f - dip;
    float bz = 0.52f - recoil;
    if (objLoaded) draw_ak47_obj(bx, by, bz);
    else {
        gsKit_prim_sprite(gs, hw + 50, hh + 45, hw + 110, gs->Height, 0, col(60, 65, 72));
    }
    if (muzzleT > 0.0f)
        gsKit_prim_sprite(gs, hw + 48, hh + 12, hw + 76, hh + 40, 0, col(255, 235, 95));

    // 5) Mira + HUD minimo
    u64 ch = col(80, 255, 110);
    gsKit_prim_line(gs, hw - 10, hh, hw - 4, hh, 0, ch);
    gsKit_prim_line(gs, hw + 4, hh, hw + 10, hh, 0, ch);
    gsKit_prim_line(gs, hw, hh - 10, hw, hh - 4, 0, ch);
    gsKit_prim_line(gs, hw, hh + 4, hw, hh + 10, 0, ch);
    if (hitmarkT > 0.0f) {
        u64 hm = col(255, 50, 50);
        gsKit_prim_line(gs, hw - 8, hh - 8, hw - 3, hh - 3, 0, hm);
        gsKit_prim_line(gs, hw + 3, hh - 3, hw + 8, hh - 8, 0, hm);
        gsKit_prim_line(gs, hw - 8, hh + 8, hw - 3, hh + 3, 0, hm);
        gsKit_prim_line(gs, hw + 3, hh + 3, hw + 8, hh + 8, 0, hm);
    }

    // Barras Vida/Estamina + Indicador verde si cargo AK47.obj
    gsKit_prim_sprite(gs, 26, gs->Height - 48, 178, gs->Height - 38, 0, col(20, 22, 26));
    gsKit_prim_sprite(gs, 28, gs->Height - 46, 28 + 1.48f * hp, gs->Height - 40, 0, col(220, 45, 45));
    gsKit_prim_sprite(gs, 26, gs->Height - 34, 178, gs->Height - 26, 0, col(20, 22, 26));
    gsKit_prim_sprite(gs, 28, gs->Height - 32, 28 + 1.48f * stam, gs->Height - 28, 0, col(65, 210, 245));
    gsKit_prim_sprite(gs, gs->Width - 42, 24, gs->Width - 24, 42, 0, objLoaded ? col(50, 245, 95) : col(255, 190, 40));
}

int main(int argc, char *argv[])
{
    set_base_dir(argc, argv);
    SifInitRpc(0);
    pad_start();
    load_ak47();
    reset_all();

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
    u64 bg = col(22, 26, 34);

    while (1) {
        update();
        gsKit_clear(gs, bg);
        render();
        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }
    return 0;
}
// FIN DEL ARCHIVO
