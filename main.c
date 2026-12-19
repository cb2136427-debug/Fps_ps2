// CS 1.6 PS2 "HACKS GRID" COMPACTO - 60 FPS + models/AK47.obj + Wallhack ESP
// Controles: Stick Izq/Der = mover/mirar | R1 = disparar | L2 = zoom | R2 = recargar
// X = saltar | L1 = correr | Cuadrado = agachar | Circulo = Wallhack ESP | Abajo = girar OBJ | START = reset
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

#define NEAR_Z 0.22f
#define ARENA  40.0f
#define FOG_F  68.0f
#define DT     (1.0f / 60.0f)
#define PR     0.42f
#define STEP_H 0.38f

typedef struct { float x, y, z; } V3;
typedef struct { float x, y0, z, sx, sz, h; } Box;
typedef struct { float x, z, vx, vz, ph, cd, fl, resp; int hp, on; } Bot;
typedef struct { float x, y, z, vx, vy, vz, life; unsigned char r, g, b; } Part;
typedef struct { V3 a, b; float life; unsigned char r, g, b; } Tr;
typedef struct { V3 v[4]; float sh, d2; unsigned char r, g, b; } Face;
typedef struct { char name[32]; unsigned char r, g, b; } Mat;
typedef struct { unsigned short a, b, c; float nx, ny, nz; unsigned char r, g, b; } Tri;
typedef struct { int i; float z; } SortT;

static char padBuf[256] __attribute__((aligned(64)));
static char baseDir[128] = "";
static char fbuf[196608]; // 192KB estatico (sin malloc, sin leaks)
static GSGLOBAL *gs;

static V3 objV[4096];
static Tri objT[4096];
static SortT objS[4096];
static Mat mats[32];
static int nV = 0, nT = 0, nM = 0, objOk = 0, objFlip = 0;

static Box boxes[] = {
    {  0,0,  0, 3.5f,3.5f,2.0f}, {  0,0,-5.5f, 2.0f,1.0f,1.0f},
    {-12,0,  8, 2.2f,2.2f,3.2f}, { 12,0,  -8,  2.2f,2.2f,3.2f},
    {-16,0,-14, 3.0f,1.5f,2.6f}, { 16,0,  14,  3.0f,1.5f,2.6f},
    { -6,0, 18, 1.6f,1.6f,1.4f}, {  6,0,-18,  1.6f,1.6f,1.4f}
};
#define NBOX ((int)(sizeof(boxes) / sizeof(boxes[0])))

static Bot bots[6];
static Part parts[40];
static Tr trs[10];
static Face faces[600];
static int nf = 0;

static float camX = 0, camY = 1.7f, camZ = -24, yaw = 0, pitch = 0;
static float vx = 0, vz = 0, vy = 0, footY = 0, curEye = 1.7f;
static int crouch = 0, zoom = 0, esp = 1, padReinit = 0, kills = 0, ammo = 30;
static float hp = 100, stam = 100, sinY = 0, cosY = 1, sinP = 0, cosP = 1;
static float baseFoc = 320, focal = 320, fireCd = 0, relT = 0, rec = 0, muzT = 0, hitT = 0, dmgT = 0, bob = 0;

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

// --- CARGADOR COMPACTO DE models/AK47.obj & AK47.mtl ---
static FILE *open_m(const char *rel)
{
    char p[192];
    FILE *f = NULL;
    if (baseDir[0]) { snprintf(p, sizeof(p), "%s%s", baseDir, rel); f = fopen(p, "rb"); if (f) return f; }
    snprintf(p, sizeof(p), "mass:/%s", rel); f = fopen(p, "rb"); if (f) return f;
    snprintf(p, sizeof(p), "mass0:/%s", rel); return fopen(p, "rb");
}

static int read_f(const char *rel)
{
    FILE *f = open_m(rel);
    if (!f) return 0;
    int tot = 0, n = 0;
    while (tot < (int)sizeof(fbuf) - 4097 && (n = (int)fread(fbuf + tot, 1, 4096, f)) > 0) tot += n;
    fbuf[tot] = '\0';
    fclose(f);
    return tot > 0;
}

static char *word(char *p, char *out, int ml)
{
    while (*p == ' ' || *p == '\t') p++;
    int i = 0;
    while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        if (i < ml - 1) out[i++] = *p;
        p++;
    }
    out[i] = '\0';
    return p;
}

static void load_ak47(void)
{
    if (read_f("models/AK47.mtl") || read_f("models/ak47.mtl")) {
        int cur = -1;
        char *p = fbuf;
        while (*p) {
            char *e = p;
            while (*e && *e != '\n' && *e != '\r') e++;
            if (*e) *e++ = '\0';
            while (*p == ' ' || *p == '\t') p++;
            if (!strncmp(p, "newmtl ", 7) && nM < 32) {
                cur = nM++; word(p + 7, mats[cur].name, 32);
                mats[cur].r = 145; mats[cur].g = 150; mats[cur].b = 158;
            } else if (cur >= 0 && !strncmp(p, "Kd ", 3)) {
                char *q = p + 3;
                mats[cur].r = (unsigned char)(strtof(q, &q) * 255.0f);
                mats[cur].g = (unsigned char)(strtof(q, &q) * 255.0f);
                mats[cur].b = (unsigned char)(strtof(q, &q) * 255.0f);
            }
            p = (*e == '\n' || *e == '\r') ? (e + 1) : e;
        }
    }
    if (!read_f("models/AK47.obj") && !read_f("models/ak47.obj")) return;

    unsigned char cr = 150, cg = 155, cb = 162;
    char *p = fbuf;
    while (*p) {
        char *e = p;
        while (*e && *e != '\n' && *e != '\r') e++;
        if (*e) *e++ = '\0';
        while (*p == ' ' || *p == '\t') p++;
        if (p[0] == 'v' && (p[1] == ' ' || p[1] == '\t') && nV < 4096) {
            char *q = p + 2;
            float x = strtof(q, &q), y = strtof(q, &q), z = strtof(q, &q);
            objV[nV++] = v3(x, y, z);
        } else if (!strncmp(p, "usemtl ", 7)) {
            char mn[32]; word(p + 7, mn, 32);
            cr = 145; cg = 150; cb = 158;
            for (int i = 0; i < nM; i++) {
                if (!strcmp(mats[i].name, mn)) { cr = mats[i].r; cg = mats[i].g; cb = mats[i].b; break; }
            }
        } else if (p[0] == 'f' && (p[1] == ' ' || p[1] == '\t')) {
            int fi[16], fn = 0;
            char *q = p + 2;
            while (*q && fn < 16) {
                char tk[40]; q = word(q, tk, 40);
                if (!tk[0]) break;
                long idx = strtol(tk, NULL, 10);
                int vi = (idx > 0) ? (int)(idx - 1) : ((idx < 0) ? (nV + (int)idx) : -1);
                if (vi >= 0 && vi < nV) fi[fn++] = vi;
            }
            for (int i = 1; i < fn - 1 && nT < 4096; i++) {
                objT[nT++] = (Tri){(unsigned short)fi[0], (unsigned short)fi[i], (unsigned short)fi[i + 1], 0, 1, 0, cr, cg, cb};
            }
        }
        p = (*e == '\n' || *e == '\r') ? (e + 1) : e;
    }
    if (nV < 3 || nT < 1) return;

    float mnx = objV[0].x, mxx = mnx, mny = objV[0].y, mxy = mny, mnz = objV[0].z, mxz = mnz;
    for (int i = 1; i < nV; i++) {
        if (objV[i].x < mnx) mnx = objV[i].x;
        if (objV[i].x > mxx) mxx = objV[i].x;
        if (objV[i].y < mny) mny = objV[i].y;
        if (objV[i].y > mxy) mxy = objV[i].y;
        if (objV[i].z < mnz) mnz = objV[i].z;
        if (objV[i].z > mxz) mxz = objV[i].z;
    }
    float cx = (mnx + mxx) * 0.5f, cy = (mny + mxy) * 0.5f, cz = (mnz + mxz) * 0.5f;
    float sx = mxx - mnx, sy = mxy - mny, sz = mxz - mnz, ms = sx;
    if (sy > ms) ms = sy;
    if (sz > ms) ms = sz;
    float sc = 0.62f / ((ms > 1e-5f) ? ms : 1.0f);
    int sw = (sx > sz);
    for (int i = 0; i < nV; i++) {
        float x = (objV[i].x - cx) * sc, y = (objV[i].y - cy) * sc, z = (objV[i].z - cz) * sc;
        objV[i] = sw ? v3(z, y, -x) : v3(x, y, z);
    }
    for (int i = 0; i < nT; i++) {
        V3 a = objV[objT[i].a], b = objV[objT[i].b], c = objV[objT[i].c];
        float ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z, wx = c.x - a.x, wy = c.y - a.y, wz = c.z - a.z;
        float nx = uy * wz - uz * wy, ny = uz * wx - ux * wz, nz = ux * wy - uy * wx;
        float ln = sqrtf(nx * nx + ny * ny + nz * nz);
        if (ln > 1e-6f) { nx /= ln; ny /= ln; nz /= ln; }
        objT[i].nx = nx; objT[i].ny = ny; objT[i].nz = nz;
    }
    objOk = 1;
}

// --- MOTOR 3D CLIPPING ---
static V3 to_cam(V3 p)
{
    float dx = p.x - camX, dy = p.y - camY, dz = p.z - camZ;
    float cx = dx * cosY - dz * sinY, cz = dx * sinY + dz * cosY;
    return v3(cx, dy * cosP - cz * sinP, dy * sinP + cz * cosP);
}

static void line3d(V3 wa, V3 wb, u64 c)
{
    V3 a = to_cam(wa), b = to_cam(wb);
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;
    float lx = (hw / focal) * 1.02f, ly = (hh / focal) * 1.02f, t0 = 0.0f, t1 = 1.0f;
    V3 d = v3(b.x - a.x, b.y - a.y, b.z - a.z);
    for (int p = 0; p < 5; p++) {
        float num = 0.0f, den = 0.0f;
        if (p == 0)      { num = a.z - NEAR_Z;   den = -d.z; }
        else if (p == 1) { num = a.x + a.z * lx; den = -(d.x + d.z * lx); }
        else if (p == 2) { num = a.z * lx - a.x; den = -(d.z * lx - d.x); }
        else if (p == 3) { num = a.y + a.z * ly; den = -(d.y + d.z * ly); }
        else             { num = a.z * ly - a.y; den = -(d.z * ly - d.y); }
        if (fabsf(den) < 1e-6f) { if (num < 0.0f) return; }
        else {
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

static int clip_p(const V3 *in, int n, V3 *out, int pl, float lx, float ly)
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
            float den = da - db, t = (fabsf(den) > 1e-6f) ? (da / den) : 0.0f;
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
    int m = clip_p(A, 4, B, 0, lx, ly);
    m = clip_p(B, m, A, 1, lx, ly); m = clip_p(A, m, B, 2, lx, ly);
    m = clip_p(B, m, A, 3, lx, ly); m = clip_p(A, m, B, 4, lx, ly);
    if (m < 3) return;
    float d = 0.0f;
    for (int i = 0; i < m; i++) d += B[i].z;
    float f = 1.0f - (d / m) / FOG_F;
    if (f < 0.0f) f = 0.0f;
    if (f > 1.0f) f = 1.0f;
    u64 c = col((int)(22 + (r * sh - 22) * f), (int)(26 + (g * sh - 26) * f), (int)(34 + (b * sh - 34) * f));
    float sx[16], sy[16];
    for (int i = 0; i < m; i++) { sx[i] = hw + (B[i].x / B[i].z) * focal; sy[i] = hh - (B[i].y / B[i].z) * focal; }
    for (int i = 1; i < m - 1; i++) gsKit_prim_triangle(gs, sx[0], sy[0], sx[i], sy[i], sx[i + 1], sy[i + 1], 0, c);
}

static int cmp_f(const void *a, const void *b) { float da = ((const Face *)a)->d2, db = ((const Face *)b)->d2; return (da < db) - (da > db); }
static int cmp_o(const void *a, const void *b) { float za = ((const SortT *)a)->z, zb = ((const SortT *)b)->z; return (za < zb) - (za > zb); }

static void push_f(V3 p0, V3 p1, V3 p2, V3 p3, V3 n, float sh, int r, int g, int b)
{
    if (nf >= 600) return;
    V3 ctr = v3((p0.x + p2.x) * 0.5f, (p0.y + p2.y) * 0.5f, (p0.z + p2.z) * 0.5f);
    float dx = camX - ctr.x, dy = camY - ctr.y, dz = camZ - ctr.z;
    if (dx * n.x + dy * n.y + dz * n.z <= 0.0f) return;
    faces[nf++] = (Face){{p0, p1, p2, p3}, sh, dx * dx + dy * dy + dz * dz, (unsigned char)r, (unsigned char)g, (unsigned char)b};
}

static void add_box(float x, float y0, float z, float sx, float sz, float y1, int r, int g, int b)
{
    push_f(v3(x - sx, y1, z - sz), v3(x + sx, y1, z - sz), v3(x + sx, y1, z + sz), v3(x - sx, y1, z + sz), v3(0, 1, 0), 1.0f, r, g, b);
    push_f(v3(x + sx, y0, z - sz), v3(x + sx, y0, z + sz), v3(x + sx, y1, z + sz), v3(x + sx, y1, z - sz), v3(1, 0, 0), 0.7f, r, g, b);
    push_f(v3(x - sx, y0, z + sz), v3(x - sx, y0, z - sz), v3(x - sx, y1, z - sz), v3(x - sx, y1, z + sz), v3(-1, 0, 0), 0.7f, r, g, b);
    push_f(v3(x + sx, y0, z + sz), v3(x - sx, y0, z + sz), v3(x - sx, y1, z + sz), v3(x + sx, y1, z + sz), v3(0, 0, 1), 0.85f, r, g, b);
    push_f(v3(x - sx, y0, z - sz), v3(x + sx, y0, z - sz), v3(x + sx, y1, z - sz), v3(x - sx, y1, z - sz), v3(0, 0, -1), 0.85f, r, g, b);
}

static void wire_box(float x, float y0, float z, float sx, float sz, float y1, u64 c)
{
    float x0 = x - sx, x1 = x + sx, z0 = z - sz, z1 = z + sz;
    line3d(v3(x0, y0, z0), v3(x1, y0, z0), c); line3d(v3(x1, y0, z0), v3(x1, y0, z1), c);
    line3d(v3(x1, y0, z1), v3(x0, y0, z1), c); line3d(v3(x0, y0, z1), v3(x0, y0, z0), c);
    line3d(v3(x0, y1, z0), v3(x1, y1, z0), c); line3d(v3(x1, y1, z0), v3(x1, y1, z1), c);
    line3d(v3(x1, y1, z1), v3(x0, y1, z1), c); line3d(v3(x0, y1, z1), v3(x0, y1, z0), c);
    line3d(v3(x0, y0, z0), v3(x0, y1, z0), c); line3d(v3(x1, y0, z0), v3(x1, y1, z0), c);
    line3d(v3(x1, y0, z1), v3(x1, y1, z1), c); line3d(v3(x0, y0, z1), v3(x0, y1, z1), c);
}

// --- JUEGO, BOTS, DISPAROS Y CONTROLES ---
static float ray_box(V3 o, V3 d, float mnx, float mxx, float mny, float mxy, float mnz, float mxz)
{
    float tmin = 0.0f, tmax = 85.0f, *ov = &o.x, *dv = &d.x;
    float mn[3] = {mnx, mny, mnz}, mx[3] = {mxx, mxy, mxz};
    for (int i = 0; i < 3; i++) {
        if (fabsf(dv[i]) < 1e-6f) { if (ov[i] < mn[i] || ov[i] > mx[i]) return -1.0f; }
        else {
            float inv = 1.0f / dv[i], t1 = (mn[i] - ov[i]) * inv, t2 = (mx[i] - ov[i]) * inv;
            if (t1 > t2) { float t = t1; t1 = t2; t2 = t; }
            if (t1 > tmin) tmin = t1;
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) return -1.0f;
        }
    }
    return (tmin > 0.0f) ? tmin : -1.0f;
}

static void sparks(float x, float y, float z, int n, int r, int g, int b)
{
    for (int i = 0; i < 40 && n > 0; i++) {
        if (parts[i].life <= 0.0f) {
            parts[i] = (Part){x, y, z, ((rand() % 200) - 100) * 0.06f, (rand() % 80) * 0.07f + 1.4f,
                              ((rand() % 200) - 100) * 0.06f, 0.34f, (unsigned char)r, (unsigned char)g, (unsigned char)b};
            n--;
        }
    }
}

static void add_tr(V3 a, V3 b, int r, int g, int bl)
{
    for (int i = 0; i < 10; i++) {
        if (trs[i].life <= 0.0f) { trs[i] = (Tr){a, b, 0.07f, (unsigned char)r, (unsigned char)g, (unsigned char)bl}; return; }
    }
}

static void spawn_bot(Bot *b, int i)
{
    float ang = i * 1.05f + 0.4f, d = 12.0f + (i % 3) * 6.0f;
    b->x = sinf(ang) * d; b->z = cosf(ang) * d;
    if (b->z < -12.0f) b->z = 14.0f;
    b->vx = b->vz = 0.0f; b->ph = i * 1.1f; b->cd = 1.5f;
    b->fl = 0.0f; b->resp = 0.0f; b->hp = 100; b->on = 1;
}

static void reset_all(void)
{
    camX = 0; camZ = -24; footY = 0; vx = vz = vy = 0; yaw = 0; pitch = 0;
    hp = 100; stam = 100; ammo = 30; dmgT = 0;
    for (int i = 0; i < 6; i++) spawn_bot(&bots[i], i);
    for (int i = 0; i < 40; i++) parts[i].life = 0;
    for (int i = 0; i < 10; i++) trs[i].life = 0;
}

static void shoot(void)
{
    if (relT > 0.0f || ammo <= 0) { if (ammo <= 0 && relT <= 0.0f) relT = 1.15f; return; }
    ammo--; fireCd = 0.11f; rec = 0.06f; muzT = 0.05f;
    V3 o = v3(camX, camY, camZ), d = v3(sinY * cosP, sinP, cosY * cosP);
    float best = 85.0f; int hk = 0, hi = -1;
    if (d.y < -1e-4f) { float tf = -o.y / d.y; if (tf > 0.0f && tf < best) best = tf; }
    for (int i = 0; i < NBOX; i++) {
        float t = ray_box(o, d, boxes[i].x - boxes[i].sx, boxes[i].x + boxes[i].sx, 0, boxes[i].h, boxes[i].z - boxes[i].sz, boxes[i].z + boxes[i].sz);
        if (t > 0.0f && t < best) { best = t; hk = 1; hi = i; }
    }
    for (int i = 0; i < 6; i++) {
        if (!bots[i].on) continue;
        float tb = ray_box(o, d, bots[i].x - 0.4f, bots[i].x + 0.4f, 0, 1.4f, bots[i].z - 0.4f, bots[i].z + 0.4f);
        if (tb > 0.0f && tb < best) { best = tb; hk = 2; hi = i; }
        float th = ray_box(o, d, bots[i].x - 0.25f, bots[i].x + 0.25f, 1.4f, 1.9f, bots[i].z - 0.25f, bots[i].z + 0.25f);
        if (th > 0.0f && th < best) { best = th; hk = 3; hi = i; }
    }
    V3 hpP = v3(o.x + d.x * best, o.y + d.y * best, o.z + d.z * best);
    add_tr(v3(camX + d.x * 0.6f + cosY * 0.2f, camY + d.y * 0.6f - 0.14f, camZ + d.z * 0.6f - sinY * 0.2f), hpP, 0, 240, 255);
    if (hk == 1) sparks(hpP.x, hpP.y, hpP.z, 5, 100, 240, 255);
    else if ((hk == 2 || hk == 3) && hi >= 0) {
        bots[hi].hp -= (hk == 3) ? 95 : 36; bots[hi].fl = 0.12f; hitT = 0.14f;
        sparks(hpP.x, hpP.y, hpP.z, 8, 255, (hk == 3) ? 220 : 50, 40);
        if (bots[hi].hp <= 0) { bots[hi].on = 0; bots[hi].resp = 3.2f; kills++; sparks(bots[hi].x, 1, bots[hi].z, 15, 255, 80, 30); }
    }
    if (ammo <= 0) relT = 1.15f;
}

static void pad_start(void)
{
    int s;
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);
    padInit(0); padPortOpen(0, 0, padBuf);
    do { s = padGetState(0, 0); } while (s != PAD_STATE_STABLE && s != PAD_STATE_FINDCTP1 && s != PAD_STATE_DISCONN);
    padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
    do { s = padGetState(0, 0); } while (s != PAD_STATE_STABLE && s != PAD_STATE_FINDCTP1 && s != PAD_STATE_DISCONN);
}

static void update(void)
{
    static u32 prev = 0;
    struct padButtonStatus pad;
    u32 btn = 0, jp = 0;
    float lx = 0, ly = 0, rx = 0, ry = 0;
    int ps = padGetState(0, 0);
    if (ps == PAD_STATE_DISCONN) padReinit = 1;
    else if (ps == PAD_STATE_STABLE || ps == PAD_STATE_FINDCTP1) {
        if (padReinit) { padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK); padReinit = 0; }
        if (padRead(0, 0, &pad) != 0) {
            btn = 0xffff ^ pad.btns; jp = btn & ~prev; prev = btn;
            lx = (fabsf((pad.ljoy_h - 128) / 128.0f) < 0.2f) ? 0 : (pad.ljoy_h - 128) / 128.0f;
            ly = (fabsf((128 - pad.ljoy_v) / 128.0f) < 0.2f) ? 0 : (128 - pad.ljoy_v) / 128.0f;
            rx = (fabsf((pad.rjoy_h - 128) / 128.0f) < 0.2f) ? 0 : (pad.rjoy_h - 128) / 128.0f;
            ry = (fabsf((128 - pad.rjoy_v) / 128.0f) < 0.2f) ? 0 : (128 - pad.rjoy_v) / 128.0f;
        }
    }
    if (jp & PAD_START)  reset_all();
    if (jp & PAD_CIRCLE) esp = !esp;
    if (jp & PAD_DOWN)   objFlip = !objFlip;
    if (jp & PAD_L2)     zoom = !zoom;
    if (jp & PAD_SQUARE) crouch = !crouch;
    if ((jp & PAD_R2) && ammo < 30 && relT <= 0.0f) relT = 1.15f;

    yaw += rx * (zoom ? 1.2f : 2.6f) * DT;
    pitch += ry * (zoom ? 0.9f : 2.1f) * DT;
    if (pitch > 1.4f) pitch = 1.4f;
    if (pitch < -1.4f) pitch = -1.4f;

    int mov = (fabsf(lx) > 0.05f || fabsf(ly) > 0.05f);
    int spr = (btn & PAD_L1) && !crouch && !zoom && mov && stam > 2.0f;
    if (spr) stam -= 22.0f * DT;
    else stam += 18.0f * DT;
    if (stam < 0) stam = 0;
    if (stam > 100) stam = 100;

    float spd = crouch ? 3.5f : (spr ? 10.2f : 6.4f);
    float sy = sinf(yaw), cy = cosf(yaw);
    vx += ((sy * ly + cy * lx) * spd - vx) * 12.0f * DT;
    vz += ((cy * ly - sy * lx) * spd - vz) * 12.0f * DT;
    curEye += ((crouch ? 0.95f : 1.70f) - curEye) * 12.0f * DT;

    camX += vx * DT; camZ += vz * DT;
    if (camX > ARENA - PR) camX = ARENA - PR;
    if (camX < -ARENA + PR) camX = -ARENA + PR;
    if (camZ > ARENA - PR) camZ = ARENA - PR;
    if (camZ < -ARENA + PR) camZ = -ARENA + PR;
    for (int i = 0; i < NBOX; i++) {
        if (footY >= boxes[i].h - STEP_H) continue;
        float mnx = boxes[i].x - boxes[i].sx - PR, mxx = boxes[i].x + boxes[i].sx + PR;
        float mnz = boxes[i].z - boxes[i].sz - PR, mxz = boxes[i].z + boxes[i].sz + PR;
        if (camX > mnx && camX < mxx && camZ > mnz && camZ < mxz) {
            float dl = camX - mnx, dr = mxx - camX, dd = camZ - mnz, du = mxz - camZ, m = dl; int k = 0;
            if (dr < m) { m = dr; k = 1; }
            if (dd < m) { m = dd; k = 2; }
            if (du < m) { k = 3; }
            if (k == 0) { camX = mnx; vx = 0; }
            else if (k == 1) { camX = mxx; vx = 0; }
            else if (k == 2) { camZ = mnz; vz = 0; }
            else { camZ = mxz; vz = 0; }
        }
    }
    float g = 0.0f;
    for (int i = 0; i < NBOX; i++) {
        if (fabsf(camX - boxes[i].x) <= boxes[i].sx + PR && fabsf(camZ - boxes[i].z) <= boxes[i].sz + PR &&
            footY >= boxes[i].h - STEP_H && boxes[i].h > g) g = boxes[i].h;
    }
    if (footY < g && footY >= g - STEP_H && vy <= 0.0f) footY = g;
    if ((btn & PAD_CROSS) && footY <= g + 0.02f && vy <= 0.0f) vy = 7.9f;
    vy -= 22.0f * DT; footY += vy * DT;
    if (footY < g) { footY = g; vy = 0.0f; }
    camY = footY + curEye;

    focal += ((zoom ? baseFoc * 1.8f : baseFoc) - focal) * 14.0f * DT;
    if (footY <= g + 0.03f && sqrtf(vx * vx + vz * vz) > 0.4f) bob += DT * 9.0f;
    if (fireCd > 0) fireCd -= DT;
    if (rec > 0) rec -= 0.45f * DT;
    if (rec < 0) rec = 0;
    if (muzT > 0) muzT -= DT;
    if (hitT > 0) hitT -= DT;
    if (dmgT > 0) dmgT -= DT;
    if (relT > 0) { relT -= DT; if (relT <= 0) ammo = 30; }

    sinY = sinf(yaw); cosY = cosf(yaw); sinP = sinf(pitch); cosP = cosf(pitch);
    if ((btn & PAD_R1) && fireCd <= 0.0f) shoot();

    for (int i = 0; i < 6; i++) {
        if (!bots[i].on) { bots[i].resp -= DT; if (bots[i].resp <= 0) spawn_bot(&bots[i], i); continue; }
        if (bots[i].fl > 0) bots[i].fl -= DT;
        bots[i].ph += 1.3f * DT;
        bots[i].x += sinf(bots[i].ph) * 2.5f * DT;
        bots[i].z += cosf(bots[i].ph * 0.8f) * 2.5f * DT;
        bots[i].cd -= DT;
        float dx = camX - bots[i].x, dz = camZ - bots[i].z;
        if (dx * dx + dz * dz < 1100.0f && bots[i].cd <= 0.0f) {
            bots[i].cd = 1.6f;
            add_tr(v3(bots[i].x, 1.4f, bots[i].z), v3(camX, camY - 0.2f, camZ), 255, 65, 45);
            if ((rand() % 100) < 25) { hp -= 8.0f; dmgT = 0.22f; }
        }
    }
    for (int i = 0; i < 40; i++) if (parts[i].life > 0) { parts[i].life -= DT; parts[i].vy -= 18 * DT; parts[i].x += parts[i].vx * DT; parts[i].y += parts[i].vy * DT; parts[i].z += parts[i].vz * DT; }
    for (int i = 0; i < 10; i++) if (trs[i].life > 0) trs[i].life -= DT;
    if (hp <= 0.0f) reset_all();
}

static void render(void)
{
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;

    // Piso plano gris (10x10 = super rapido) + Grilla 3D tipo hacks
    for (int i = -5; i < 5; i++) {
        for (int j = -5; j < 5; j++) {
            float x0 = i * 8.0f, z0 = j * 8.0f;
            V3 q[4] = {v3(x0, 0, z0), v3(x0 + 8.0f, 0, z0), v3(x0 + 8.0f, 0, z0 + 8.0f), v3(x0, 0, z0 + 8.0f)};
            draw_poly(q, 1.0f, 70, 74, 82);
        }
    }
    for (int k = -40; k <= 40; k += 4) {
        u64 lc = (k % 16 == 0) ? col(65, 200, 225) : col(95, 108, 120);
        line3d(v3((float)k, 0.01f, -40), v3((float)k, 0.01f, 40), lc);
        line3d(v3(-40, 0.01f, (float)k), v3(40, 0.01f, (float)k), lc);
    }

    nf = 0;
    for (int i = 0; i < NBOX; i++) add_box(boxes[i].x, 0, boxes[i].z, boxes[i].sx, boxes[i].sz, boxes[i].h, 96, 102, 112);
    for (int i = 0; i < 6; i++) {
        if (!bots[i].on) continue;
        int f = (bots[i].fl > 0);
        add_box(bots[i].x, 0, bots[i].z, 0.32f, 0.24f, 1.4f, f ? 255 : 175, f ? 255 : 55, f ? 255 : 45);
        add_box(bots[i].x, 1.4f, bots[i].z, 0.2f, 0.2f, 1.88f, f ? 255 : 225, f ? 255 : 185, f ? 255 : 145);
    }
    qsort(faces, nf, sizeof(Face), cmp_f);
    for (int i = 0; i < nf; i++) draw_poly(faces[i].v, faces[i].sh, faces[i].r, faces[i].g, faces[i].b);
    for (int i = 0; i < NBOX; i++) wire_box(boxes[i].x, 0, boxes[i].z, boxes[i].sx, boxes[i].sz, boxes[i].h, col(150, 175, 195));

    if (esp) {
        for (int i = 0; i < 6; i++) {
            if (!bots[i].on) continue;
            wire_box(bots[i].x, 0, bots[i].z, 0.42f, 0.42f, 1.92f, col(50, 255, 95));
            line3d(v3(camX, camY - 0.6f, camZ), v3(bots[i].x, 0.9f, bots[i].z), col(255, 50, 60));
        }
    }
    for (int i = 0; i < 10; i++) if (trs[i].life > 0) line3d(trs[i].a, trs[i].b, col(trs[i].r, trs[i].g, trs[i].b));
    for (int i = 0; i < 40; i++) {
        if (parts[i].life > 0) {
            V3 cp = to_cam(v3(parts[i].x, parts[i].y, parts[i].z));
            if (cp.z > NEAR_Z && fabsf(cp.x) < cp.z && fabsf(cp.y) < cp.z) {
                gsKit_prim_sprite(gs, hw + (cp.x / cp.z) * focal - 3, hh - (cp.y / cp.z) * focal - 3,
                                      hw + (cp.x / cp.z) * focal + 3, hh - (cp.y / cp.z) * focal + 3, 0, col(parts[i].r, parts[i].g, parts[i].b));
            }
        }
    }

    // AK47.obj o rifle 3D de respaldo
    float bx = 0.23f + cosf(bob * 0.5f) * 0.01f, by = -0.21f + sinf(bob) * 0.012f - (relT > 0 ? 0.1f : 0), bz = 0.58f - rec;
    if (objOk) {
        float s = objFlip ? -1.0f : 1.0f;
        for (int i = 0; i < nT; i++) { objS[i].i = i; objS[i].z = bz + (objV[objT[i].a].z + objV[objT[i].b].z + objV[objT[i].c].z) * (s / 3.0f); }
        qsort(objS, nT, sizeof(SortT), cmp_o);
        for (int i = 0; i < nT; i++) {
            const Tri *t = &objT[objS[i].i];
            V3 p[3] = {objV[t->a], objV[t->b], objV[t->c]};
            float sx[3], sy[3]; int ok = 1;
            for (int k = 0; k < 3; k++) {
                float vz1 = bz + p[k].z * s;
                if (vz1 < 0.12f) { ok = 0; break; }
                sx[k] = hw + ((bx + p[k].x * s) / vz1) * focal;
                sy[k] = hh - ((by + p[k].y) / vz1) * focal;
                if (sx[k] < -400 || sx[k] > 1100 || sy[k] < -400 || sy[k] > 1100) { ok = 0; break; }
            }
            if (!ok) continue;
            float sh = 0.48f + 0.52f * fabsf(t->nx * 0.35f + t->ny * 0.8f - t->nz * 0.45f);
            gsKit_prim_triangle(gs, sx[0], sy[0], sx[1], sy[1], sx[2], sy[2], 0, col((int)(t->r * sh), (int)(t->g * sh), (int)(t->b * sh)));
        }
    } else {
        V3 bq[4] = {v3(bx - 0.03f, by + 0.04f, bz - 0.15f), v3(bx + 0.03f, by + 0.04f, bz - 0.15f),
                    v3(bx + 0.03f, by + 0.04f, bz + 0.28f), v3(bx - 0.03f, by + 0.04f, bz + 0.28f)};
        for (int i = 0; i < 4; i++) {
            float sx = hw + (bq[i].x / bq[i].z) * focal, sy = hh - (bq[i].y / bq[i].z) * focal;
            bq[i].x = sx; bq[i].y = sy;
        }
        gsKit_prim_triangle(gs, bq[0].x, bq[0].y, bq[1].x, bq[1].y, bq[2].x, bq[2].y, 0, col(145, 90, 42));
        gsKit_prim_triangle(gs, bq[0].x, bq[0].y, bq[2].x, bq[2].y, bq[3].x, bq[3].y, 0, col(90, 95, 102));
    }
    if (muzT > 0) gsKit_prim_sprite(gs, hw + 50, hh + 16, hw + 76, hh + 42, 0, col(255, 235, 95));
    if (dmgT > 0) { gsKit_prim_sprite(gs, 0, 0, gs->Width, 8, 0, col(220, 30, 20)); gsKit_prim_sprite(gs, 0, gs->Height - 8, gs->Width, gs->Height, 0, col(220, 30, 20)); }

    // Mira, Hitmarker, Barras y Cuadrado de estado OBJ (verde=OK, amarillo=sin archivo)
    u64 ch = col(80, 255, 110);
    gsKit_prim_line(gs, hw - 10, hh, hw - 4, hh, 0, ch); gsKit_prim_line(gs, hw + 4, hh, hw + 10, hh, 0, ch);
    gsKit_prim_line(gs, hw, hh - 10, hw, hh - 4, 0, ch); gsKit_prim_line(gs, hw, hh + 4, hw, hh + 10, 0, ch);
    if (hitT > 0) {
        u64 hm = col(255, 50, 50);
        gsKit_prim_line(gs, hw - 8, hh - 8, hw - 3, hh - 3, 0, hm); gsKit_prim_line(gs, hw + 3, hh - 3, hw + 8, hh - 8, 0, hm);
        gsKit_prim_line(gs, hw - 8, hh + 8, hw - 3, hh + 3, 0, hm); gsKit_prim_line(gs, hw + 3, hh + 3, hw + 8, hh + 8, 0, hm);
    }
    gsKit_prim_sprite(gs, 26, gs->Height - 48, 178, gs->Height - 38, 0, col(20, 22, 26));
    gsKit_prim_sprite(gs, 28, gs->Height - 46, 28 + 1.48f * hp, gs->Height - 40, 0, col(220, 45, 45));
    gsKit_prim_sprite(gs, 26, gs->Height - 34, 178, gs->Height - 26, 0, col(20, 22, 26));
    gsKit_prim_sprite(gs, 28, gs->Height - 32, 28 + 1.48f * stam, gs->Height - 28, 0, col(65, 210, 245));
    gsKit_prim_sprite(gs, gs->Width - 42, 24, gs->Width - 24, 42, 0, objOk ? col(50, 245, 95) : col(255, 190, 40));
}

int main(int argc, char *argv[])
{
    if (argc > 0 && argv && argv[0]) {
        int last = -1;
        for (int i = 0; argv[0][i] && i < 110; i++) if (argv[0][i] == '/' || argv[0][i] == ':') last = i;
        if (last >= 0) { memcpy(baseDir, argv[0], (size_t)(last + 1)); baseDir[last + 1] = '\0'; }
    }
    SifInitRpc(0);
    pad_start();
    load_ak47();
    reset_all();

    gs = gsKit_init_global();
    gs->PSM = GS_PSM_CT24; gs->PSMZ = GS_PSMZ_16S;
    gs->DoubleBuffering = GS_SETTING_ON; gs->ZBuffering = GS_SETTING_OFF;
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);

    baseFoc = gs->Width * 0.5f; focal = baseFoc;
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
// FIN
