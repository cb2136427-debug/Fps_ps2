// DAYZ PS2 PROTOTIPO - 10 Cabanas Entrables + Plantas + 24H Dia/Noche + Linterna 3D
// + Zombies IA + CJ Estatura Humana (1P/3P) + Barreta de Half-Life Detallada.
// Compila directo con tu Makefile (gsKit + dmaKit + libpad + m). Sin assets externos.
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <libpad.h>
#include <math.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>

#define NEAR_Z      0.22f
#define ARENA       72.0f
#define FOG_FAR     48.0f
#define DT          (1.0f / 60.0f)
#define PR          0.38f
#define STEP_H      0.35f

#define MAX_BOXES   240
#define MAX_FACES   2400
#define MAX_ZOMBIES 12
#define MAX_PARTS   56

enum {
    TEX_GRASS = 0,
    TEX_WOOD,
    TEX_ROOF,
    TEX_BARK,
    TEX_LEAF,
    TEX_ZOMBIE,
    NUM_TEX
};

static char padBuf[256] __attribute__((aligned(64)));
static GSGLOBAL *gs;
static GSTEXTURE textures[NUM_TEX];

typedef struct { float x, y, z; } V3;
typedef struct { float x, y, z, u, v; } V3UV;

typedef struct {
    float x, y0, z, sx, sz, h;
    int tex;
    unsigned char r, g, b;
} Box;

typedef struct {
    float x, y, z, vx, vy, vz, yaw;
    float walkPh, atkCd, flashT, dirT;
    int hp, active, alert;
    float homeX, homeZ, respawnT;
} Zombie;

typedef struct {
    float x, y, z, vx, vy, vz, life;
    unsigned char r, g, b;
} Part;

typedef struct {
    V3 v[4];
    int tex;
    float shade, distSq;
    unsigned char r, g, b;
} Face;

static Box boxes[MAX_BOXES];
static int nboxes = 0;
static Zombie zombies[MAX_ZOMBIES];
static Part parts[MAX_PARTS];
static Face faces[MAX_FACES];
static int nfaces = 0;

// Jugador (estatura humana 1.82m) y camara 1P / 3P
static float plX = 0.0f, plY = 0.0f, plZ = -18.0f;
static float plVx = 0.0f, plVy = 0.0f, plVz = 0.0f;
static float plYaw = 0.0f, walkCycle = 0.0f;
static int crouch = 0, onGround = 1, firstPerson = 1;

static float camX = 0.0f, camY = 1.72f, camZ = -18.0f;
static float camYaw = 0.0f, camPitch = 0.0f;
static float sinCY = 0.0f, cosCY = 1.0f, sinCP = 0.0f, cosCP = 1.0f, focal = 320.0f;

static float hp = 100.0f, hunger = 100.0f, stam = 100.0f;
static int kills = 0, curWpn = 0; // 0 = Barreta Half-Life, 1 = Pistola
static int ammo = 12, flashlightOn = 1, padNeedsInit = 0;

static float fireCd = 0.0f, swingT = 0.0f, reloadT = 0.0f, muzzleT = 0.0f;
static float hitmarkT = 0.0f, dmgFlashT = 0.0f;
static int tracerOn = 0;
static V3 trA, trB;
static float trT = 0.0f;

// Ciclo 24 horas (arranca 16:40 para ver el atardecer y probar linterna rapido)
static float dayHour = 16.65f;
static float sunAmt = 1.0f;
static int skyTR = 35, skyTG = 95, skyTB = 175;
static int skyBR = 155, skyBG = 190, skyBB = 220;

// Fuente pixel 4x5 minima para reloj 24H, HP y kills
static const unsigned char font4x5[21][5] = {
    {0x6,0x9,0x9,0x9,0x6}, // 0
    {0x4,0xC,0x4,0x4,0xE}, // 1
    {0xE,0x1,0x6,0x8,0xF}, // 2
    {0xE,0x1,0x6,0x1,0xE}, // 3
    {0x9,0x9,0xF,0x1,0x1}, // 4
    {0xF,0x8,0xE,0x1,0xE}, // 5
    {0x7,0x8,0xE,0x9,0x6}, // 6
    {0xF,0x1,0x2,0x4,0x4}, // 7
    {0x6,0x9,0x6,0x9,0x6}, // 8
    {0x6,0x9,0x7,0x1,0xE}, // 9
    {0x0,0x4,0x0,0x4,0x0}, // 10: :
    {0x9,0x9,0xF,0x9,0x9}, // 11: H
    {0xE,0x9,0xE,0x8,0x8}, // 12: P
    {0x8,0x8,0x8,0x8,0xF}, // 13: L
    {0x9,0xA,0xC,0xA,0x9}, // 14: K
    {0xF,0x8,0xE,0x8,0x8}, // 15: F
    {0x6,0x9,0x9,0x9,0x6}, // 16: O
    {0x9,0xD,0xB,0x9,0x9}, // 17: N
    {0xF,0x8,0xE,0x8,0xF}, // 18: E
    {0x7,0x8,0x8,0x8,0x7}, // 19: C
    {0xF,0x1,0x6,0x8,0xF}  // 20: Z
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

static void draw_text(float x, float y, float s, u64 c, const char *str)
{
    while (*str) {
        char ch = *str++;
        int idx = -1;
        if (ch >= '0' && ch <= '9') idx = ch - '0';
        else if (ch == ':') idx = 10;
        else if (ch == 'H') idx = 11;
        else if (ch == 'P') idx = 12;
        else if (ch == 'L') idx = 13;
        else if (ch == 'K') idx = 14;
        else if (ch == 'F') idx = 15;
        else if (ch == 'O') idx = 16;
        else if (ch == 'N') idx = 17;
        else if (ch == 'E') idx = 18;
        else if (ch == 'C') idx = 19;
        else if (ch == 'Z') idx = 20;
        if (idx >= 0) {
            for (int r = 0; r < 5; r++) {
                for (int cl = 0; cl < 4; cl++) {
                    if (font4x5[idx][r] & (8 >> cl))
                        gsKit_prim_sprite(gs, x + cl * s, y + r * s, x + (cl + 1) * s, y + (r + 1) * s, 0, c);
                }
            }
        }
        x += s * 5.0f;
    }
}

// =========================================================
// TEXTURAS 32 BITS EN VRAM (SIN ASSETS EXTERNOS)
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
                if (t == TEX_GRASS) {
                    int tuft = ((x ^ y) % 11 == 0) ? 14 : 0;
                    set_px(mem, x, y, 52 + n, 108 + n + tuft, 44 + n);
                } else if (t == TEX_WOOD) {
                    int plank = (y % 12 == 0) ? -32 : 0;
                    int grain = (hash2(x / 4, y) & 15) - 8;
                    set_px(mem, x, y, 138 + n + plank + grain, 94 + n + plank, 56 + n + plank);
                } else if (t == TEX_ROOF) {
                    int row = y / 10;
                    int seam = ((y % 10 == 0) || ((x + row * 8) % 16 == 0)) ? -26 : 0;
                    set_px(mem, x, y, 108 + n + seam, 54 + n + seam, 42 + n + seam);
                } else if (t == TEX_BARK) {
                    int streak = ((x + (hash2(0, y / 4) & 3)) % 7 == 0) ? -25 : 0;
                    set_px(mem, x, y, 86 + n + streak, 62 + n + streak, 42 + n + streak);
                } else if (t == TEX_LEAF) {
                    int dark = (hash2(x / 2, y / 2) & 31) - 16;
                    set_px(mem, x, y, 30 + dark, 92 + dark, 36 + dark);
                } else {
                    int blood = (hash2(x / 3, y / 3) > 210) ? 65 : 0;
                    set_px(mem, x, y, 78 + n + blood, 96 + n - blood / 2, 72 + n - blood / 2);
                }
            }
        }
        tx->Vram = gsKit_vram_alloc(gs, gsKit_texture_size(64, 64, GS_PSM_CT32), GSKIT_ALLOC_USERBUFFER);
        FlushCache(0);
        gsKit_texture_upload(gs, tx);
    }
    gsKit_queue_exec(gs);
    gsKit_sync_flip(gs);
}

// =========================================================
// MAPA DAYZ: 10 CABANAS ENTRABLES + ARBOLES + PLANTAS
// =========================================================
static void add_box(float x, float y0, float z, float sx, float sz, float h, int tex, int r, int g, int b)
{
    if (nboxes >= MAX_BOXES) return;
    boxes[nboxes++] = (Box){x, y0, z, sx, sz, h, tex, (unsigned char)r, (unsigned char)g, (unsigned char)b};
}

static void add_cabin(float cx, float cz, int doorDir)
{
    // Cabana de 7x7 metros con piso, puerta real de 2m, paredes, techo y caja adentro
    add_box(cx, 0.0f, cz, 3.5f, 3.5f, 0.16f, TEX_WOOD, 195, 165, 130); // piso madera

    // Pared trasera (opuesta a la puerta) y laterales
    if (doorDir == 0) { // Puerta mirando -Z
        add_box(cx, 0.16f, cz + 3.25f, 3.5f, 0.25f, 2.8f, TEX_WOOD, 235, 225, 210);
        add_box(cx - 3.25f, 0.16f, cz, 0.25f, 3.0f, 2.8f, TEX_WOOD, 230, 220, 205);
        add_box(cx + 3.25f, 0.16f, cz, 0.25f, 3.0f, 2.8f, TEX_WOOD, 230, 220, 205);
        add_box(cx - 2.25f, 0.16f, cz - 3.25f, 1.25f, 0.25f, 2.8f, TEX_WOOD, 235, 225, 210);
        add_box(cx + 2.25f, 0.16f, cz - 3.25f, 1.25f, 0.25f, 2.8f, TEX_WOOD, 235, 225, 210);
        add_box(cx, 2.30f, cz - 3.25f, 1.0f, 0.25f, 0.66f, TEX_WOOD, 220, 210, 195);
    } else { // Puerta mirando +Z
        add_box(cx, 0.16f, cz - 3.25f, 3.5f, 0.25f, 2.8f, TEX_WOOD, 235, 225, 210);
        add_box(cx - 3.25f, 0.16f, cz, 0.25f, 3.0f, 2.8f, TEX_WOOD, 230, 220, 205);
        add_box(cx + 3.25f, 0.16f, cz, 0.25f, 3.0f, 2.8f, TEX_WOOD, 230, 220, 205);
        add_box(cx - 2.25f, 0.16f, cz + 3.25f, 1.25f, 0.25f, 2.8f, TEX_WOOD, 235, 225, 210);
        add_box(cx + 2.25f, 0.16f, cz + 3.25f, 1.25f, 0.25f, 2.8f, TEX_WOOD, 235, 225, 210);
        add_box(cx, 2.30f, cz + 3.25f, 1.0f, 0.25f, 0.66f, TEX_WOOD, 220, 210, 195);
    }

    // Techo en dos niveles + caja loot adentro
    add_box(cx, 2.96f, cz, 3.9f, 3.9f, 0.45f, TEX_ROOF, 235, 225, 220);
    add_box(cx, 3.41f, cz, 2.4f, 3.7f, 0.45f, TEX_ROOF, 220, 210, 205);
    add_box(cx + 1.6f, 0.16f, cz + 0.5f, 0.65f, 0.65f, 0.9f, TEX_WOOD, 245, 210, 150);
}

static void add_tree(float x, float z)
{
    add_box(x, 0.0f, z, 0.34f, 0.34f, 3.6f, TEX_BARK, 235, 220, 205);
    add_box(x, 2.3f, z, 1.85f, 1.85f, 1.6f, TEX_LEAF, 235, 245, 230);
    add_box(x, 3.8f, z, 1.25f, 1.25f, 1.5f, TEX_LEAF, 245, 255, 240);
}

static void build_dayz_world(void)
{
    nboxes = 0;

    // 10 Cabanas reales distribuidas por el mapa DayZ (10 * 10 = 100 bloques)
    static const float cabPos[10][3] = {
        {-16.0f,  10.0f, 0}, { 16.0f,  12.0f, 0},
        {-26.0f, -14.0f, 1}, { 24.0f, -16.0f, 1},
        {  0.0f,  26.0f, 0}, {-38.0f,  22.0f, 0},
        { 38.0f,  24.0f, 0}, {-42.0f, -36.0f, 1},
        { 40.0f, -38.0f, 1}, {  2.0f, -44.0f, 1}
    };
    for (int i = 0; i < 10; i++) {
        add_cabin(cabPos[i][0], cabPos[i][1], (int)cabPos[i][2]);
    }

    // Bosque de pinos (24 arboles = 72 bloques)
    static const float treePos[24][2] = {
        {-7, 2}, {8, -3}, {-14, -22}, {12, -24}, {-28, 4}, {29, 2},
        {-5, 16}, {9, 19}, {-26, 30}, {26, 32}, {-50, -6}, {52, -8},
        {-52, 16}, {50, 18}, {-18, 44}, {18, 46}, {-36, -50}, {34, -52},
        {-56, -28}, {56, -26}, {-48, 42}, {48, 44}, {0, 52}, {-8, -54}
    };
    for (int i = 0; i < 24; i++) add_tree(treePos[i][0], treePos[i][1]);

    // Plantas / arbustos bajos (20 bloques)
    for (int i = 0; i < 20; i++) {
        float bx = ((i * 37) % 110) - 55.0f;
        float bz = ((i * 53) % 110) - 55.0f;
        if (fabsf(bx) < 6.0f && fabsf(bz + 18.0f) < 6.0f) bx += 12.0f;
        add_box(bx, 0.0f, bz, 0.85f, 0.85f, 0.75f, TEX_LEAF, 210, 235, 195);
    }

    // Inicializar 12 Zombies por el bosque y cabanas
    for (int i = 0; i < MAX_ZOMBIES; i++) {
        float ang = i * 0.52f + 0.3f;
        float d = 18.0f + (i % 4) * 11.0f;
        zombies[i].homeX = sinf(ang) * d;
        zombies[i].homeZ = cosf(ang) * d;
        zombies[i].x = zombies[i].homeX;
        zombies[i].z = zombies[i].homeZ;
        zombies[i].y = 0.0f;
        zombies[i].vx = zombies[i].vz = zombies[i].vy = 0.0f;
        zombies[i].yaw = 0.0f;
        zombies[i].walkPh = i * 0.9f;
        zombies[i].atkCd = 0.0f;
        zombies[i].flashT = 0.0f;
        zombies[i].dirT = 0.0f;
        zombies[i].hp = 100;
        zombies[i].active = 1;
        zombies[i].alert = 0;
        zombies[i].respawnT = 0.0f;
    }
    for (int i = 0; i < MAX_PARTS; i++) parts[i].life = 0.0f;
}

// =========================================================
// MOTOR 3D: CLIPPING, LINTERNA 3D DINAMICA Y CICLO 24 HORAS
// =========================================================
static V3 to_cam(V3 p)
{
    float dx = p.x - camX, dy = p.y - camY, dz = p.z - camZ;
    float cx = dx * cosCY - dz * sinCY;
    float cz = dx * sinCY + dz * cosCY;
    return v3(cx, dy * cosCP - cz * sinCP, dy * sinCP + cz * cosCP);
}

static int clip_uv(const V3UV *in, int n, V3UV *out, int pl, float lx, float ly)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        V3UV a = in[i], b = in[(i + 1) % n];
        float da = 0.0f, db = 0.0f;
        if (pl == 0)      { da = a.z - NEAR_Z;     db = b.z - NEAR_Z; }
        else if (pl == 1) { da = a.x + a.z * lx;   db = b.x + b.z * lx; }
        else if (pl == 2) { da = a.z * lx - a.x;   db = b.z * lx - b.x; }
        else if (pl == 3) { da = a.y + a.z * ly;   db = b.y + b.z * ly; }
        else              { da = a.z * ly - a.y;   db = b.z * ly - b.y; }

        int ai = (da >= 0.0f), bi = (db >= 0.0f);
        if (ai && m < 15) out[m++] = a;
        if (ai != bi && m < 15) {
            float den = da - db;
            float t = (fabsf(den) > 1e-6f) ? (da / den) : 0.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            out[m++] = (V3UV){
                a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
                a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t
            };
        }
    }
    return m;
}

static void draw_cam_poly(const V3UV *c, int n, int tex, float shade, int r, int g, int b, int useLight)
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

    float sx[16], sy[16], cx = 0, cy = 0, cz = 0;
    for (int i = 0; i < m; i++) {
        cx += B[i].x; cy += B[i].y; cz += B[i].z;
        sx[i] = hw + (B[i].x / B[i].z) * focal;
        sy[i] = hh - (B[i].y / B[i].z) * focal;
    }
    cx /= m; cy /= m; cz /= m;

    float light = 1.0f;
    float fog = 1.0f;
    if (useLight) {
        float dist = sqrtf(cx * cx + cy * cy + cz * cz);
        fog = 1.0f - cz / FOG_FAR;
        if (fog < 0.0f) fog = 0.0f;
        if (fog > 1.0f) fog = 1.0f;

        float flash = 0.0f;
        if (flashlightOn && dist > 0.1f && dist < 32.0f) {
            float spot = cz / dist;
            if (spot > 0.78f) {
                float cone = (spot - 0.78f) / 0.22f;
                float att = 1.0f - dist / 32.0f;
                flash = cone * cone * att * 1.35f;
            }
        }
        light = shade * (0.14f + 0.86f * sunAmt + flash);
        if (light > 1.25f) light = 1.25f;
    }

    if (tex >= 0 && tex < NUM_TEX) {
        float lum = light * (0.25f + 0.75f * fog);
        u64 tc = col((int)(r * 0.5f * lum), (int)(g * 0.5f * lum), (int)(b * 0.5f * lum));
        GSTEXTURE *tx = &textures[tex];
        for (int i = 1; i < m - 1; i++) {
            gsKit_prim_triangle_texture_3d(
                gs, tx,
                sx[0], sy[0], 0, B[0].u, B[0].v,
                sx[i], sy[i], 0, B[i].u, B[i].v,
                sx[i + 1], sy[i + 1], 0, B[i + 1].u, B[i + 1].v, tc
            );
        }
    } else {
        int fr = (int)(skyBR + (r * light - skyBR) * fog);
        int fg = (int)(skyBG + (g * light - skyBG) * fog);
        int fb = (int)(skyBB + (b * light - skyBB) * fog);
        if (!useLight) { fr = (int)(r * shade); fg = (int)(g * shade); fb = (int)(b * shade); }
        u64 fc = col(fr, fg, fb);
        for (int i = 1; i < m - 1; i++)
            gsKit_prim_triangle(gs, sx[0], sy[0], sx[i], sy[i], sx[i + 1], sy[i + 1], 0, fc);
    }
}

static void draw_world_quad(const V3 *w, int tex, float shade, int r, int g, int b)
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

static int frustum_skip(float x, float z, float rad)
{
    float dx = x - camX, dz = z - camZ;
    if (dx * dx + dz * dz > (FOG_FAR + rad) * (FOG_FAR + rad)) return 1;
    float cz = dx * sinCY + dz * cosCY;
    if (cz < -(rad + 1.5f)) return 1;
    float cx = dx * cosCY - dz * sinCY;
    float lim = (gs->Width * 0.5f / focal) * 1.15f;
    if (fabsf(cx) > cz * lim + rad + 2.0f) return 1;
    return 0;
}

static void add_aabb(float x, float y0, float z, float sx, float sz, float y1, int tex, int r, int g, int b, int bot)
{
    if (frustum_skip(x, z, sx + sz)) return;
    push_face(v3(x - sx, y1, z - sz), v3(x + sx, y1, z - sz), v3(x + sx, y1, z + sz), v3(x - sx, y1, z + sz), v3(0, 1, 0), tex, 1.00f, r, g, b);
    if (bot)
        push_face(v3(x - sx, y0, z + sz), v3(x + sx, y0, z + sz), v3(x + sx, y0, z - sz), v3(x - sx, y0, z - sz), v3(0, -1, 0), tex, 0.50f, r, g, b);
    push_face(v3(x + sx, y0, z - sz), v3(x + sx, y0, z + sz), v3(x + sx, y1, z + sz), v3(x + sx, y1, z - sz), v3(1, 0, 0), tex, 0.70f, r, g, b);
    push_face(v3(x - sx, y0, z + sz), v3(x - sx, y0, z - sz), v3(x - sx, y1, z - sz), v3(x - sx, y1, z + sz), v3(-1, 0, 0), tex, 0.70f, r, g, b);
    push_face(v3(x + sx, y0, z + sz), v3(x - sx, y0, z + sz), v3(x - sx, y1, z + sz), v3(x + sx, y1, z + sz), v3(0, 0, 1), tex, 0.85f, r, g, b);
    push_face(v3(x - sx, y0, z - sz), v3(x + sx, y0, z - sz), v3(x + sx, y1, z - sz), v3(x - sx, y1, z - sz), v3(0, 0, -1), tex, 0.85f, r, g, b);
}

// Extremidad articulada para CJ humano y Zombies detallados
static void add_limb(V3 piv, V3 off, V3 sz, float pX, float yY, int tex, int r, int g, int b)
{
    float sp = sinf(pX), cp = cosf(pX), sy = sinf(yY), cy = cosf(yY);
    V3 pts[8];
    for (int i = 0; i < 8; i++) {
        float ax = off.x + ((i & 1) ? sz.x : -sz.x);
        float ay = off.y + ((i & 2) ? sz.y : -sz.y);
        float az = off.z + ((i & 4) ? sz.z : -sz.z);
        float by = ay * cp + az * sp, bz = -ay * sp + az * cp;
        pts[i] = v3(piv.x + ax * cy + bz * sy, piv.y + by, piv.z - ax * sy + bz * cy);
    }
    static const int q[6][4] = {{2,3,7,6},{4,5,1,0},{1,5,7,3},{4,0,2,6},{5,4,6,7},{0,1,3,2}};
    static const float ln[6][3] = {{0,1,0},{0,-1,0},{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}};
    static const float sh[6] = {1.0f, 0.55f, 0.72f, 0.72f, 0.88f, 0.80f};
    for (int f = 0; f < 6; f++) {
        float nx = ln[f][0], ny = ln[f][1], nz = ln[f][2];
        float ny2 = ny * cp + nz * sp, nz2 = -ny * sp + nz * cp;
        V3 wn = v3(nx * cy + nz2 * sy, ny2, -nx * sy + nz2 * cy);
        push_face(pts[q[f][0]], pts[q[f][1]], pts[q[f][2]], pts[q[f][3]], wn, tex, sh[f], r, g, b);
    }
}

// Dibuja humano estatura real (1.82m): isZombie = 0 (CJ detallado), 1 (Zombie detallado)
static void draw_human(float x, float y, float z, float yaw, float cycle, float spd,
                       int isZombie, int flash, int hasCrowbar, int swing, int crouchPose)
{
    if (frustum_skip(x, z, 1.5f)) return;
    float sq = crouchPose ? 0.68f : 1.0f;
    float legAng = sinf(cycle) * (spd * 0.085f);
    float armAng = isZombie ? (1.35f + sinf(cycle * 0.7f) * 0.18f) : (-legAng * 0.9f);
    float rArmAng = isZombie ? (1.35f - sinf(cycle * 0.7f) * 0.18f) : (swing ? 1.55f : armAng);

    float hipY = y + 0.88f * sq, torY = y + 1.22f * sq, shY = y + 1.44f * sq, headY = y + 1.68f * sq;
    float sy = sinf(yaw), cy = cosf(yaw);
    #define JN(lx, jy, lz) v3(x + (lx)*cy + (lz)*sy, jy, z - (lx)*sy + (lz)*cy)

    int tr = flash ? 255 : (isZombie ? 190 : 242);
    int tg = flash ? 255 : (isZombie ? 200 : 242);
    int tb = flash ? 255 : (isZombie ? 185 : 246);
    int sr = flash ? 255 : (isZombie ? 105 : 138);
    int sg = flash ? 255 : (isZombie ? 142 : 85);
    int sb = flash ? 255 : (isZombie ? 92  : 54);
    int jr = flash ? 255 : (isZombie ? 55  : 42);
    int jg = flash ? 255 : (isZombie ? 62  : 78);
    int jb = flash ? 255 : (isZombie ? 52  : 145);

    // Piernas largas estatura humana + zapatos/zapatillas
    add_limb(JN(-0.13f, hipY, 0), v3(0, -0.34f * sq, 0), v3(0.095f, 0.34f * sq, 0.095f),  legAng, yaw, -1, jr, jg, jb);
    add_limb(JN( 0.13f, hipY, 0), v3(0, -0.34f * sq, 0), v3(0.095f, 0.34f * sq, 0.095f), -legAng, yaw, -1, jr, jg, jb);
    add_limb(JN(-0.13f, hipY, 0), v3(0, -0.76f * sq, 0.04f), v3(0.10f, 0.08f, 0.14f),  legAng, yaw, -1, isZombie ? 40 : 235, isZombie ? 40 : 235, isZombie ? 40 : 240);
    add_limb(JN( 0.13f, hipY, 0), v3(0, -0.76f * sq, 0.04f), v3(0.10f, 0.08f, 0.14f), -legAng, yaw, -1, isZombie ? 40 : 235, isZombie ? 40 : 235, isZombie ? 40 : 240);

    // Torso (camisa zombie texturizada o musculosa blanca CJ)
    add_limb(JN(0, torY, 0), v3(0, 0, 0), v3(0.24f, 0.28f * sq, 0.13f), 0, yaw, isZombie ? TEX_ZOMBIE : -1, tr, tg, tb);

    // Cabeza + pelo / ojos rojos de zombie
    add_limb(JN(0, headY, 0), v3(0, 0, 0), v3(0.14f, 0.15f, 0.14f), 0, yaw, -1, sr, sg, sb);
    add_limb(JN(0, headY, 0), v3(0, 0.13f, 0), v3(0.145f, 0.05f, 0.145f), 0, yaw, -1, 25, 22, 20);
    add_limb(JN(0, headY, 0), v3(0, 0.03f, 0.14f), v3(0.10f, 0.03f, 0.02f), 0, yaw, -1,
             isZombie ? 255 : 18, isZombie ? 30 : 18, isZombie ? 20 : 22);

    // Brazos articulados + Barreta Half-Life o Pistola en 3P
    add_limb(JN(-0.31f, shY, 0), v3(0, -0.28f * sq, 0), v3(0.08f, 0.28f * sq, 0.08f), armAng, yaw, -1, sr, sg, sb);
    add_limb(JN( 0.31f, shY, 0), v3(0, -0.28f * sq, 0), v3(0.08f, 0.28f * sq, 0.08f), rArmAng, yaw, -1, sr, sg, sb);
    if (!isZombie && hasCrowbar) {
        add_limb(JN(0.31f, shY, 0), v3(0, -0.58f * sq, 0.18f), v3(0.025f, 0.025f, 0.28f), rArmAng, yaw, -1, 195, 25, 25);
        add_limb(JN(0.31f, shY, 0), v3(0, -0.58f * sq, 0.46f), v3(0.03f,  0.06f,  0.05f), rArmAng, yaw, -1, 200, 205, 215);
    } else if (!isZombie) {
        add_limb(JN(0.31f, shY, 0), v3(0, -0.58f * sq, 0.10f), v3(0.04f, 0.05f, 0.12f), rArmAng, yaw, -1, 45, 48, 52);
    }
    #undef JN
}

// =========================================================
// COLISIONES, RAYCAST, ARMAS Y IA ZOMBIE
// =========================================================
static float ray_box(V3 o, V3 d, float minx, float maxx, float miny, float maxy, float minz, float maxz)
{
    float tmin = 0.0f, tmax = 75.0f;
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

static void spawn_sparks(float x, float y, float z, int n, int r, int g, int b)
{
    for (int i = 0; i < MAX_PARTS && n > 0; i++) {
        if (parts[i].life <= 0.0f) {
            parts[i] = (Part){x, y, z, ((rand() % 200) - 100) * 0.06f, (rand() % 90) * 0.07f + 1.5f,
                              ((rand() % 200) - 100) * 0.06f, 0.36f, (unsigned char)r, (unsigned char)g, (unsigned char)b};
            n--;
        }
    }
}

static void collide_ent(float *ex, float *ez, float ey, float h, float *evx, float *evz, float r)
{
    for (int i = 0; i < nboxes; i++) {
        const Box *b = &boxes[i];
        if (fabsf(*ex - b->x) > 8.0f || fabsf(*ez - b->z) > 8.0f) continue;
        float top = b->y0 + b->h;
        if (ey >= top - STEP_H || (ey + h) <= b->y0) continue;
        float minx = b->x - b->sx - r, maxx = b->x + b->sx + r;
        float minz = b->z - b->sz - r, maxz = b->z + b->sz + r;
        if (*ex > minx && *ex < maxx && *ez > minz && *ez < maxz) {
            float dl = *ex - minx, dr = maxx - *ex, dd = *ez - minz, du = maxz - *ez;
            float m = dl;
            int k = 0;
            if (dr < m) { m = dr; k = 1; }
            if (dd < m) { m = dd; k = 2; }
            if (du < m) { k = 3; }
            if (k == 0) { *ex = minx; *evx = 0; }
            else if (k == 1) { *ex = maxx; *evx = 0; }
            else if (k == 2) { *ez = minz; *evz = 0; }
            else { *ez = maxz; *evz = 0; }
        }
    }
}

static float ground_at(float x, float y, float z)
{
    float g = 0.0f;
    for (int i = 0; i < nboxes; i++) {
        const Box *b = &boxes[i];
        if (fabsf(x - b->x) > 8.0f || fabsf(z - b->z) > 8.0f) continue;
        float top = b->y0 + b->h;
        if (fabsf(x - b->x) <= b->sx + PR && fabsf(z - b->z) <= b->sz + PR &&
            y >= top - STEP_H && top > g) {
            g = top;
        }
    }
    return g;
}

static void attack(void)
{
    V3 dir = v3(sinCY * cosCP, sinCP, cosCY * cosCP);
    V3 orig = v3(camX, camY, camZ);

    if (curWpn == 0) {
        // BARRETA DE HALF-LIFE (Cuerpo a cuerpo con fuerte empuje fisico)
        fireCd = 0.34f;
        swingT = 0.28f;
        float best = firstPerson ? 2.9f : 5.5f;
        for (int i = 0; i < MAX_ZOMBIES; i++) {
            Zombie *zm = &zombies[i];
            if (!zm->active) continue;
            float t = ray_box(orig, dir, zm->x - 0.55f, zm->x + 0.55f, zm->y, zm->y + 1.9f, zm->z - 0.55f, zm->z + 0.55f);
            if (t > 0.0f && t < best) {
                zm->hp -= 55;
                zm->vx += dir.x * 11.0f;
                zm->vz += dir.z * 11.0f;
                zm->vy = 4.2f;
                zm->flashT = 0.14f;
                zm->alert = 1;
                hitmarkT = 0.15f;
                spawn_sparks(zm->x, zm->y + 1.2f, zm->z, 10, 210, 25, 25);
                if (zm->hp <= 0) {
                    zm->active = 0;
                    zm->respawnT = 6.0f;
                    kills++;
                    spawn_sparks(zm->x, zm->y + 1.0f, zm->z, 18, 180, 20, 20);
                }
            }
        }
    } else {
        // PISTOLA DAYZ (Atrae zombies cercanos por ruido!)
        if (reloadT > 0.0f || ammo <= 0) {
            if (ammo <= 0 && reloadT <= 0.0f) reloadT = 1.2f;
            return;
        }
        ammo--;
        fireCd = 0.22f;
        muzzleT = 0.06f;

        // Ruido alerta zombies a 35 metros
        for (int i = 0; i < MAX_ZOMBIES; i++) {
            float dx = zombies[i].x - plX, dz = zombies[i].z - plZ;
            if (dx * dx + dz * dz < 35.0f * 35.0f) zombies[i].alert = 1;
        }

        float best = 70.0f;
        int hitZ = -1, headshot = 0;
        if (dir.y < -1e-4f) {
            float tf = -orig.y / dir.y;
            if (tf > 0.0f && tf < best) best = tf;
        }
        for (int i = 0; i < nboxes; i++) {
            const Box *b = &boxes[i];
            float t = ray_box(orig, dir, b->x - b->sx, b->x + b->sx, b->y0, b->y0 + b->h, b->z - b->sz, b->z + b->sz);
            if (t > 0.0f && t < best) best = t;
        }
        for (int i = 0; i < MAX_ZOMBIES; i++) {
            Zombie *zm = &zombies[i];
            if (!zm->active) continue;
            float tb = ray_box(orig, dir, zm->x - 0.40f, zm->x + 0.40f, zm->y, zm->y + 1.48f, zm->z - 0.40f, zm->z + 0.40f);
            if (tb > 0.0f && tb < best) { best = tb; hitZ = i; headshot = 0; }
            float th = ray_box(orig, dir, zm->x - 0.26f, zm->x + 0.26f, zm->y + 1.48f, zm->y + 1.92f, zm->z - 0.26f, zm->z + 0.26f);
            if (th > 0.0f && th < best) { best = th; hitZ = i; headshot = 1; }
        }

        trA = v3(plX + cosCY * 0.2f + dir.x * 0.6f, plY + 1.38f + dir.y * 0.4f, plZ - sinCY * 0.2f + dir.z * 0.6f);
        trB = v3(orig.x + dir.x * best, orig.y + dir.y * best, orig.z + dir.z * best);
        tracerOn = 1; trT = 0.07f;

        if (hitZ >= 0) {
            Zombie *zm = &zombies[hitZ];
            zm->hp -= headshot ? 105 : 42;
            zm->vx += dir.x * 7.5f;
            zm->vz += dir.z * 7.5f;
            zm->vy = 2.5f;
            zm->flashT = 0.12f;
            zm->alert = 1;
            hitmarkT = 0.14f;
            spawn_sparks(trB.x, trB.y, trB.z, 10, headshot ? 255 : 200, headshot ? 210 : 25, 25);
            if (zm->hp <= 0) {
                zm->active = 0;
                zm->respawnT = 6.0f;
                kills++;
                spawn_sparks(zm->x, zm->y + 1.0f, zm->z, 18, 180, 20, 20);
            }
        } else {
            spawn_sparks(trB.x, trB.y, trB.z, 5, 240, 210, 120);
        }
        if (ammo <= 0) reloadT = 1.2f;
    }
}

static void update_zombies(void)
{
    // Rango de deteccion realista segun hora del dia, sigilo y linterna
    float detectR = (sunAmt > 0.5f) ? 24.0f : (flashlightOn ? 22.0f : 9.0f);
    if (crouch) detectR *= 0.6f;

    for (int i = 0; i < MAX_ZOMBIES; i++) {
        Zombie *zm = &zombies[i];
        if (!zm->active) {
            zm->respawnT -= DT;
            if (zm->respawnT <= 0.0f) {
                zm->x = zm->homeX; zm->z = zm->homeZ; zm->y = 0.0f;
                zm->hp = 100; zm->active = 1; zm->alert = 0;
            }
            continue;
        }
        if (zm->flashT > 0.0f) zm->flashT -= DT;
        if (zm->atkCd > 0.0f) zm->atkCd -= DT;

        float dx = plX - zm->x, dz = plZ - zm->z;
        float dist = sqrtf(dx * dx + dz * dz);
        if (dist < detectR) zm->alert = 1;
        else if (dist > 38.0f) zm->alert = 0;

        float tx = 0.0f, tz = 0.0f;
        if (zm->alert && dist > 1.05f) {
            tx = (dx / dist) * 3.8f;
            tz = (dz / dist) * 3.8f;
            zm->yaw = atan2f(dx, dz);
        } else if (!zm->alert) {
            zm->dirT -= DT;
            if (zm->dirT <= 0.0f) {
                zm->yaw = (rand() % 628) * 0.01f;
                zm->dirT = 2.0f + (rand() % 3);
            }
            tx = sinf(zm->yaw) * 1.4f;
            tz = cosf(zm->yaw) * 1.4f;
        }

        zm->vx += (tx - zm->vx) * 6.0f * DT;
        zm->vz += (tz - zm->vz) * 6.0f * DT;
        float oldX = zm->x, oldZ = zm->z;
        zm->x += zm->vx * DT;
        zm->z += zm->vz * DT;
        collide_ent(&zm->x, &zm->z, zm->y, 1.8f, &zm->vx, &zm->vz, 0.36f);

        // Si choca con una pared mientras persigue, intenta rodear lateralmente
        if (zm->alert && fabsf(zm->x - oldX) + fabsf(zm->z - oldZ) < 0.01f) {
            zm->x += -zm->vz * 0.4f * DT;
            zm->z +=  zm->vx * 0.4f * DT;
        }

        float gz = ground_at(zm->x, zm->y, zm->z);
        zm->vy -= 22.0f * DT;
        zm->y += zm->vy * DT;
        if (zm->y < gz) { zm->y = gz; zm->vy = 0.0f; }

        float zSpd = sqrtf(zm->vx * zm->vx + zm->vz * zm->vz);
        zm->walkPh += zSpd * 2.4f * DT;

        if (dist < 1.35f && fabsf(plY - zm->y) < 1.6f && zm->atkCd <= 0.0f) {
            hp -= 14.0f;
            dmgFlashT = 0.25f;
            zm->atkCd = 1.15f;
        }
    }

    for (int i = 0; i < MAX_PARTS; i++) {
        if (parts[i].life > 0.0f) {
            parts[i].life -= DT;
            parts[i].vy -= 18.0f * DT;
            parts[i].x += parts[i].vx * DT;
            parts[i].y += parts[i].vy * DT;
            parts[i].z += parts[i].vz * DT;
            if (parts[i].y < 0.05f) { parts[i].y = 0.05f; parts[i].vy *= -0.3f; }
        }
    }
}

// =========================================================
// CONTROLES, RELOJ 24 HORAS Y CAMARA 1P / 3P
// =========================================================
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

static void update_day_cycle(u32 btn)
{
    dayHour += 0.14f * DT;
    if (btn & PAD_RIGHT) dayHour += 4.5f * DT;
    if (btn & PAD_LEFT)  dayHour -= 4.5f * DT;
    while (dayHour >= 24.0f) dayHour -= 24.0f;
    while (dayHour < 0.0f)   dayHour += 24.0f;

    if (dayHour >= 5.5f && dayHour < 8.0f) {
        float t = (dayHour - 5.5f) / 2.5f;
        sunAmt = t;
        skyTR = (int)(12 + 28 * t); skyTG = (int)(18 + 80 * t); skyTB = (int)(45 + 135 * t);
        skyBR = (int)(30 + 180 * t); skyBG = (int)(25 + 135 * t); skyBB = (int)(45 + 140 * t);
    } else if (dayHour >= 8.0f && dayHour < 17.0f) {
        sunAmt = 1.0f;
        skyTR = 35; skyTG = 98; skyTB = 180;
        skyBR = 165; skyBG = 195; skyBB = 220;
    } else if (dayHour >= 17.0f && dayHour < 19.8f) {
        float t = (dayHour - 17.0f) / 2.8f;
        sunAmt = 1.0f - t;
        skyTR = (int)(35 - 24 * t); skyTG = (int)(98 - 84 * t); skyTB = (int)(180 - 145 * t);
        skyBR = (int)(165 + 65 * t - 210 * t * t); skyBG = (int)(195 - 175 * t); skyBB = (int)(220 - 190 * t);
    } else {
        sunAmt = 0.0f;
        skyTR = 8; skyTG = 12; skyTB = 24;
        skyBR = 14; skyBG = 18; skyBB = 32;
    }
}

static void update(void)
{
    static u32 prev = 0;
    struct padButtonStatus pad;
    float lx = 0, ly = 0, rx = 0, ry = 0;
    u32 btn = 0, jp = 0;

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
            lx = (fabsf((pad.ljoy_h - 128) / 128.0f) < 0.2f) ? 0 : (pad.ljoy_h - 128) / 128.0f;
            ly = (fabsf((128 - pad.ljoy_v) / 128.0f) < 0.2f) ? 0 : (128 - pad.ljoy_v) / 128.0f;
            rx = (fabsf((pad.rjoy_h - 128) / 128.0f) < 0.2f) ? 0 : (pad.rjoy_h - 128) / 128.0f;
            ry = (fabsf((128 - pad.rjoy_v) / 128.0f) < 0.2f) ? 0 : (128 - pad.rjoy_v) / 128.0f;
            prev = btn;
        }
    }

    update_day_cycle(btn);

    if (jp & PAD_SELECT)   firstPerson = !firstPerson;
    if (jp & PAD_CIRCLE)   flashlightOn = !flashlightOn;
    if (jp & PAD_TRIANGLE) curWpn = (curWpn + 1) % 2;
    if (jp & PAD_SQUARE)   crouch = !crouch;
    if ((jp & PAD_R2) && ammo < 12 && reloadT <= 0.0f) reloadT = 1.2f;
    if ((jp & PAD_L2) && hp < 100.0f) { hp += 30.0f; hunger += 25.0f; }
    if (jp & PAD_START) { plX = 0; plY = 0; plZ = -18; hp = 100; hunger = 100; }

    camYaw += rx * 2.5f * DT;
    camPitch += ry * 2.0f * DT;
    float pMin = firstPerson ? -1.4f : -1.0f;
    float pMax = firstPerson ?  1.4f :  0.7f;
    if (camPitch < pMin) camPitch = pMin;
    if (camPitch > pMax) camPitch = pMax;

    int moving = (fabsf(lx) > 0.05f || fabsf(ly) > 0.05f);
    int sprint = (btn & PAD_L1) && !crouch && moving && stam > 2.0f;
    if (sprint) stam -= 22.0f * DT;
    else stam += 16.0f * DT;
    if (stam < 0) stam = 0;
    if (stam > 100) stam = 100;

    float spd = crouch ? 3.2f : (sprint ? 9.6f : 5.8f);
    float sy = sinf(camYaw), cy = cosf(camYaw);
    float tx = (sy * ly + cy * lx) * spd;
    float tz = (cy * ly - sy * lx) * spd;
    plVx += (tx - plVx) * 11.0f * DT;
    plVz += (tz - plVz) * 11.0f * DT;

    if (firstPerson || (btn & PAD_R1)) {
        plYaw = camYaw;
    } else if (moving) {
        float ty = atan2f(tx, tz);
        float df = ty - plYaw;
        while (df > 3.14159f) df -= 6.28318f;
        while (df < -3.14159f) df += 6.28318f;
        plYaw += df * 11.0f * DT;
    }

    plX += plVx * DT;
    plZ += plVz * DT;
    if (plX > ARENA - PR) plX = ARENA - PR;
    if (plX < -ARENA + PR) plX = -ARENA + PR;
    if (plZ > ARENA - PR) plZ = ARENA - PR;
    if (plZ < -ARENA + PR) plZ = -ARENA + PR;
    collide_ent(&plX, &plZ, plY, crouch ? 1.15f : 1.82f, &plVx, &plVz, PR);

    float g = ground_at(plX, plY, plZ);
    if (plY < g && plY >= g - STEP_H && plVy <= 0.0f) plY = g;
    onGround = (plY <= g + 0.02f) && (plVy <= 0.0f);
    if ((btn & PAD_CROSS) && onGround) plVy = 7.8f;

    plVy -= 22.0f * DT;
    plY += plVy * DT;
    if (plY < g) {
        if (plVy < -13.0f) { hp -= (-plVy - 13.0f) * 5.0f; dmgFlashT = 0.25f; }
        plY = g; plVy = 0.0f; onGround = 1;
    }

    float hSpd = sqrtf(plVx * plVx + plVz * plVz);
    if (onGround && hSpd > 0.4f) walkCycle += hSpd * 1.9f * DT;

    sinCY = sinf(camYaw); cosCY = cosf(camYaw);
    sinCP = sinf(camPitch); cosCP = cosf(camPitch);

    if (firstPerson) {
        camX = plX;
        camY = plY + (crouch ? 1.12f : 1.72f);
        camZ = plZ;
    } else {
        V3 dir = v3(sinCY * cosCP, sinCP, cosCY * cosCP);
        V3 right = v3(cosCY, 0.0f, -sinCY);
        V3 piv = v3(plX + right.x * 0.25f, plY + (crouch ? 1.1f : 1.55f), plZ + right.z * 0.25f);
        V3 back = v3(-dir.x, -dir.y, -dir.z);
        float dist = 4.1f;
        for (int i = 0; i < nboxes; i++) {
            const Box *b = &boxes[i];
            float t = ray_box(piv, back, b->x - b->sx, b->x + b->sx, b->y0, b->y0 + b->h, b->z - b->sz, b->z + b->sz);
            if (t > 0.0f && t < dist) dist = t - 0.35f;
        }
        if (dist < 0.8f) dist = 0.8f;
        camX = piv.x + back.x * dist;
        camY = piv.y + back.y * dist;
        camZ = piv.z + back.z * dist;
        if (camY < 0.4f) camY = 0.4f;
    }

    if (fireCd > 0.0f) fireCd -= DT;
    if (swingT > 0.0f) swingT -= DT;
    if (muzzleT > 0.0f) muzzleT -= DT;
    if (hitmarkT > 0.0f) hitmarkT -= DT;
    if (dmgFlashT > 0.0f) dmgFlashT -= DT;
    if (trT > 0.0f) trT -= DT;
    else tracerOn = 0;
    if (reloadT > 0.0f) {
        reloadT -= DT;
        if (reloadT <= 0.0f) ammo = 12;
    }

    if ((btn & PAD_R1) && fireCd <= 0.0f) attack();

    update_zombies();

    hunger -= 0.35f * DT;
    if (hunger < 0) hunger = 0;
    if (hunger > 100) hunger = 100;
    if (hp > 100) hp = 100;
    if (hp <= 0.0f) {
        plX = 0; plY = 0; plZ = -18.0f; hp = 100.0f; hunger = 100.0f;
    }
}

// =========================================================
// BARRETA DE HALF-LIFE DETALLADA EN 1A PERSONA + LINTERNA
// =========================================================
static void draw_cam_box_rot(V3 piv, V3 off, V3 sz, float pX, float yawZ, int r, int g, int b)
{
    float sp = sinf(pX), cp = cosf(pX), sy = sinf(yawZ), cy = cosf(yawZ);
    V3 pts[8];
    for (int i = 0; i < 8; i++) {
        float ax = off.x + ((i & 1) ? sz.x : -sz.x);
        float ay = off.y + ((i & 2) ? sz.y : -sz.y);
        float az = off.z + ((i & 4) ? sz.z : -sz.z);
        float by = ay * cp + az * sp, bz = -ay * sp + az * cp;
        pts[i] = v3(piv.x + ax * cy - by * sy, piv.y + ax * sy + by * cy, piv.z + bz);
    }
    static const int q[6][4] = {{2,3,7,6},{4,5,1,0},{1,5,7,3},{4,0,2,6},{5,4,6,7},{0,1,3,2}};
    static const float sh[6] = {1.0f, 0.55f, 0.72f, 0.72f, 0.85f, 0.78f};
    for (int f = 0; f < 6; f++) {
        V3UV quad[4];
        for (int k = 0; k < 4; k++) {
            V3 p = pts[q[f][k]];
            quad[k] = (V3UV){p.x, p.y, p.z, 0, 0};
        }
        draw_cam_poly(quad, 4, -1, sh[f], r, g, b, 0);
    }
}

static void draw_fp_weapons(void)
{
    if (!firstPerson) return;

    float bobX = cosf(walkCycle * 0.5f) * 0.012f;
    float bobY = sinf(walkCycle) * 0.014f;

    // Linterna en mano izquierda
    if (flashlightOn) {
        V3 fp = v3(-0.26f + bobX, -0.22f + bobY, 0.45f);
        draw_cam_box_rot(fp, v3(0, 0, 0), v3(0.024f, 0.024f, 0.11f), 0, 0, 35, 38, 42);
        draw_cam_box_rot(fp, v3(0, 0, 0.12f), v3(0.032f, 0.032f, 0.02f), 0, 0, 255, 240, 175);
    }

    if (curWpn == 0) {
        // BARRETA DE HALF-LIFE (TAMANO REAL DETALLADA!)
        float sw = (swingT > 0.0f) ? sinf((swingT / 0.28f) * 3.14159f) : 0.0f;
        V3 piv = v3(0.28f + bobX - sw * 0.34f, -0.26f + bobY + sw * 0.06f, 0.46f + sw * 0.12f);
        float pAng = -0.32f + sw * 1.15f;
        float zAng =  0.22f + sw * 0.65f;

        // Mango rojo largo, cuello curvo metalico, punta gancho plateada y base cincel
        draw_cam_box_rot(piv, v3(0, 0.16f, 0.10f), v3(0.016f, 0.18f, 0.016f), pAng, zAng, 198, 22, 22);
        draw_cam_box_rot(piv, v3(0, 0.35f, 0.14f), v3(0.017f, 0.045f, 0.038f), pAng, zAng, 195, 202, 212);
        draw_cam_box_rot(piv, v3(0, 0.37f, 0.21f), v3(0.018f, 0.016f, 0.048f), pAng + 0.55f, zAng, 215, 222, 232);
        draw_cam_box_rot(piv, v3(0, -0.04f, 0.07f), v3(0.016f, 0.04f, 0.022f), pAng, zAng, 180, 186, 196);
    } else {
        // PISTOLA DAYZ
        float rec = (fireCd > 0.1f) ? 0.06f : 0.0f;
        V3 piv = v3(0.24f + bobX, -0.21f + bobY, 0.48f - rec);
        draw_cam_box_rot(piv, v3(0, 0.03f, 0.06f), v3(0.022f, 0.024f, 0.13f), 0, 0, 48, 52, 58);
        draw_cam_box_rot(piv, v3(0, -0.03f, 0.0f), v3(0.020f, 0.05f, 0.03f), -0.2f, 0, 34, 36, 40);
        if (muzzleT > 0.0f)
            draw_cam_box_rot(piv, v3(0, 0.04f, 0.21f), v3(0.04f, 0.04f, 0.02f), 0, 0, 255, 230, 90);
    }
}

static void render(void)
{
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;

    // 1) Cielo Gouraud 24 horas + Estrellas de noche
    gsKit_prim_quad_gouraud(
        gs, 0, 0, 0, hh + 35, gs->Width, 0, gs->Width, hh + 35, 0,
        col(skyTR, skyTG, skyTB), col(skyBR, skyBG, skyBB),
        col(skyTR, skyTG, skyTB), col(skyBR, skyBG, skyBB)
    );
    if (sunAmt < 0.35f) {
        u64 stCol = col(230, 235, 255);
        for (int i = 0; i < 24; i++) {
            float sx = (float)((hash2(i, 7) * 5) % (int)gs->Width);
            float sy = (float)((hash2(i, 19) * 3) % (int)(hh - 20));
            gsKit_prim_sprite(gs, sx, sy, sx + 2, sy + 2, 0, stCol);
        }
    }

    // 2) Piso de bosque texturizado (4.5m tiles para que la linterna ilumine suave)
    float tile = 4.5f;
    int n = (int)(2 * ARENA / tile);
    for (int i = 0; i < n; i++) {
        float x0 = -ARENA + i * tile, xc = x0 + tile * 0.5f;
        for (int j = 0; j < n; j++) {
            float z0 = -ARENA + j * tile, zc = z0 + tile * 0.5f;
            if (frustum_skip(xc, zc, 4.5f)) continue;
            V3 q[4] = {v3(x0, 0, z0), v3(x0 + tile, 0, z0), v3(x0 + tile, 0, z0 + tile), v3(x0, 0, z0 + tile)};
            draw_world_quad(q, TEX_GRASS, ((i + j) & 1) ? 1.0f : 0.90f, 230, 235, 225);
        }
    }

    // 3) Cabanas, arboles, plantas, CJ en 3P y Zombies detallados
    nfaces = 0;
    for (int i = 0; i < nboxes; i++) {
        const Box *b = &boxes[i];
        add_aabb(b->x, b->y0, b->z, b->sx, b->sz, b->y0 + b->h, b->tex, b->r, b->g, b->b, b->y0 > 0.05f);
    }

    if (!firstPerson) {
        float spd = sqrtf(plVx * plVx + plVz * plVz);
        draw_human(plX, plY, plZ, plYaw, walkCycle, spd, 0, 0, curWpn == 0, swingT > 0.0f, crouch);
    }
    for (int i = 0; i < MAX_ZOMBIES; i++) {
        const Zombie *zm = &zombies[i];
        if (!zm->active) continue;
        float zspd = sqrtf(zm->vx * zm->vx + zm->vz * zm->vz);
        draw_human(zm->x, zm->y, zm->z, zm->yaw, zm->walkPh, zspd, 1, zm->flashT > 0.0f, 0, 0, 0);
    }

    qsort(faces, nfaces, sizeof(Face), cmp_faces);
    for (int i = 0; i < nfaces; i++)
        draw_world_quad(faces[i].v, faces[i].tex, faces[i].shade, faces[i].r, faces[i].g, faces[i].b);

    // 4) Trazador y particulas
    if (tracerOn) {
        V3 ca = to_cam(trA), cb = to_cam(trB);
        if (ca.z >= NEAR_Z && cb.z >= NEAR_Z)
            gsKit_prim_line(gs, hw + (ca.x / ca.z) * focal, hh - (ca.y / ca.z) * focal,
                            hw + (cb.x / cb.z) * focal, hh - (cb.y / cb.z) * focal, 0, col(255, 235, 110));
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

    // 5) Arma en 1P + HUD DayZ
    draw_fp_weapons();

    if (dmgFlashT > 0.0f) {
        u64 rd = col(220, 30, 20);
        gsKit_prim_sprite(gs, 0, 0, gs->Width, 10, 0, rd);
        gsKit_prim_sprite(gs, 0, gs->Height - 10, gs->Width, gs->Height, 0, rd);
    }

    u64 ch = col(255, 255, 255);
    gsKit_prim_line(gs, hw - 6, hh, hw + 6, hh, 0, ch);
    gsKit_prim_line(gs, hw, hh - 6, hw, hh + 6, 0, ch);
    if (hitmarkT > 0.0f) {
        u64 hm = col(255, 45, 45);
        gsKit_prim_line(gs, hw - 9, hh - 9, hw - 3, hh - 3, 0, hm);
        gsKit_prim_line(gs, hw + 3, hh - 3, hw + 9, hh - 9, 0, hm);
        gsKit_prim_line(gs, hw - 9, hh + 9, hw - 3, hh + 3, 0, hm);
        gsKit_prim_line(gs, hw + 3, hh + 3, hw + 9, hh + 9, 0, hm);
    }

    // Reloj 24H, Linterna y Kills arriba a la derecha
    int hh24 = (int)dayHour, mm24 = (int)((dayHour - hh24) * 60.0f);
    char clk[6] = {(char)('0' + hh24 / 10), (char)('0' + hh24 % 10), ':',
                   (char)('0' + mm24 / 10), (char)('0' + mm24 % 10), '\0'};
    draw_text(gs->Width - 135, 22, 3.0f, col(255, 220, 90), clk);
    draw_text(gs->Width - 135, 44, 2.2f, flashlightOn ? col(255, 240, 120) : col(110, 115, 125),
              flashlightOn ? "FL:ON" : "FL:OFF");
    char kbuf[8] = {'K', ':', (char)('0' + (kills / 10) % 10), (char)('0' + kills % 10), '\0'};
    draw_text(gs->Width - 135, 62, 2.2f, col(230, 80, 60), kbuf);

    // Barras Vida, Hambre y Estamina abajo a la izq
    gsKit_prim_sprite(gs, 28, gs->Height - 76, 178, gs->Height - 66, 0, col(20, 20, 20));
    gsKit_prim_sprite(gs, 30, gs->Height - 74, 30 + 1.46f * hp, gs->Height - 68, 0, col(220, 40, 40));
    gsKit_prim_sprite(gs, 28, gs->Height - 62, 178, gs->Height - 52, 0, col(20, 20, 20));
    gsKit_prim_sprite(gs, 30, gs->Height - 60, 30 + 1.46f * hunger, gs->Height - 54, 0, col(230, 150, 40));
    gsKit_prim_sprite(gs, 28, gs->Height - 48, 178, gs->Height - 40, 0, col(20, 20, 20));
    gsKit_prim_sprite(gs, 30, gs->Height - 46, 30 + 1.46f * stam, gs->Height - 42, 0, col(60, 205, 245));
}

int main(void)
{
    SifInitRpc(0);
    pad_start();

    gs = gsKit_init_global();
    gs->PSM = GS_PSM_CT24;
    gs->PSMZ = GS_PSMZ_16S;
    gs->DoubleBuffering = GS_SETTING_ON;
    gs->ZBuffering = GS_SETTING_OFF;

    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);

    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);

    focal = gs->Width * 0.5f;
    init_textures();
    build_dayz_world();

    u64 clr = col(10, 14, 24);
    while (1) {
        update();
        gsKit_clear(gs, clr);
        render();
        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }
    return 0;
}
// FIN DEL ARCHIVO
