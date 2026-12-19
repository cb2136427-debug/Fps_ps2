/* FPS PS2 v3 - ps2dev puro (gsKit + dmaKit + libpad) - PS2 fisica 32 MB RAM.
 * Sin assets, sin malloc (~48 KB estaticos).
 * Stick Izq=mover | Stick Der=mirar | X=saltar | L2=walk | R2=sprint
 * R1/Cuadrado=corte | Circulo=estocada | L1=inspeccionar | Triangulo=comer
 * SELECT=X-Ray CS 1.6 / Wireframe / Solido | START=reaparecer
 */
#include <tamtypes.h>
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <libpad.h>
#include <math.h>
#include <stddef.h>

#define NEAR_Z        0.1f
#define EYE_H         1.7f
#define ARENA         80.0f
#define GRAVITY       22.0f
#define JUMP_V        8.2f
#define MAX_SPD       7.2f
#define WALK_SPD      3.1f
#define SPRINT_SPD    10.2f
#define DT            (1.0f / 60.0f)
#define FOG_START     24.0f
#define FOG_FAR       105.0f
#define FOG_FAR_SQ    (FOG_FAR * FOG_FAR)
#define PLAYER_R      0.42f
#define PLAYER_H      1.85f
#define STEP_H        0.35f
#define TILE          8.0f
#define SPAWN_X       0.0f
#define SPAWN_Z       -20.0f
#define SKY_R         34
#define SKY_G         62
#define SKY_B         108
#define MAX_FACES     384
#define KNIFE_NEAR_Z  0.08f
#define KNIFE_MAX_TRI 384

typedef struct { float x, y, z; } V3;
typedef enum { TAG_CRATE = 0, TAG_WALL, TAG_PILLAR, TAG_TOWER, TAG_BRIDGE, TAG_STEP, TAG_PERIMETER } BoxTag;
typedef struct { float x, z, sx, sz, y0, y1; unsigned char r, g, b; BoxTag tag; } Box3D;
typedef struct { V3 v[4]; float shade, depth; unsigned char r, g, b; } Face;
typedef struct { float x, y, z; int active; float respawn_timer; } FoodPickup;
typedef enum { RENDER_XRAY = 0, RENDER_WIREFRAME = 1, RENDER_SOLID = 2 } RenderMode;
typedef enum { KNIFE_IDLE = 0, KNIFE_SLASH_A, KNIFE_SLASH_B, KNIFE_STAB, KNIFE_INSPECT } KnifeAnim;
typedef struct { V3 a, b, c; unsigned char cr, cg, cb, metallic, edges; } KnifeTri;
typedef struct { V3 a, b, c; float depth; u64 color; unsigned char edges; } SortedKnifeTri;

static char padBuf[256] __attribute__((aligned(64)));
static u32 prev_btns = 0;
static GSGLOBAL *gs = NULL;
static float focal = 320.0f;
static Face g_faces[MAX_FACES];
static int g_nfaces = 0;
static KnifeTri g_knife_mesh[KNIFE_MAX_TRI];
static int g_nknife = 0;
static SortedKnifeTri g_knife_sorted[KNIFE_MAX_TRI];

static float cam_x = SPAWN_X, cam_y = EYE_H, cam_z = SPAWN_Z;
static float foot_y = 0.0f, vx = 0.0f, vy = 0.0f, vz = 0.0f;
static float yaw = 0.0f, pitch = 0.04f;
static float sin_y = 0.0f, cos_y = 1.0f, sin_p = 0.0f, cos_p = 1.0f;
static float hp = 100.0f, hunger = 100.0f, move_spd = 0.0f, move_time = 0.0f;
static int on_ground = 1, is_walking = 0, is_sprinting = 0;
static float hit_flash = 0.0f, pickup_flash = 0.0f;
static KnifeAnim k_anim = KNIFE_IDLE;
static float k_time = 0.0f, k_dur = 0.0f, k_equip = 0.0f, k_flash = 0.0f;
static int k_combo = 0;
static RenderMode g_mode = RENDER_XRAY;
static float g_time_s = 0.0f;

static const Box3D g_boxes[] = {
    {-6.5f,-11.0f,1.4f,1.4f,0.0f,1.6f,178,132,84,TAG_CRATE},
    {6.5f,-11.0f,1.4f,1.4f,0.0f,1.6f,178,132,84,TAG_CRATE},
    {-4.4f,-11.0f,0.9f,0.9f,0.0f,0.9f,158,116,74,TAG_CRATE},
    {10.0f,-14.0f,1.2f,4.5f,0.0f,2.6f,136,134,128,TAG_WALL},
    {-10.0f,-14.0f,1.2f,4.5f,0.0f,2.6f,136,134,128,TAG_WALL},
    {-5.5f,4.0f,1.3f,1.3f,0.0f,3.4f,150,148,140,TAG_PILLAR},
    {5.5f,4.0f,1.3f,1.3f,0.0f,3.4f,150,148,140,TAG_PILLAR},
    {0.0f,4.0f,6.8f,1.8f,3.4f,4.2f,116,122,132,TAG_BRIDGE},
    {-9.8f,4.0f,1.2f,1.2f,0.0f,1.0f,196,82,68,TAG_STEP},
    {-8.0f,4.0f,1.2f,1.2f,0.0f,2.0f,196,108,68,TAG_STEP},
    {-6.8f,1.5f,1.2f,1.2f,0.0f,2.9f,196,142,68,TAG_STEP},
    {11.0f,11.0f,1.8f,1.8f,0.0f,3.0f,194,76,66,TAG_CRATE},
    {14.0f,11.0f,1.2f,1.2f,0.0f,1.4f,176,130,78,TAG_CRATE},
    {-12.5f,9.0f,1.5f,1.5f,0.0f,2.2f,194,76,66,TAG_CRATE},
    {-6.0f,-2.0f,1.2f,1.2f,0.0f,0.9f,162,162,162,TAG_STEP},
    {-3.2f,-2.0f,1.2f,1.2f,0.0f,1.8f,162,162,162,TAG_STEP},
    {0.0f,32.0f,5.5f,5.5f,0.0f,4.4f,184,172,92,TAG_TOWER},
    {0.0f,25.0f,2.0f,1.4f,0.0f,1.1f,168,156,86,TAG_STEP},
    {3.6f,25.0f,1.8f,1.4f,0.0f,2.2f,168,156,86,TAG_STEP},
    {6.8f,28.0f,1.8f,1.8f,0.0f,3.3f,168,156,86,TAG_STEP},
    {0.0f,36.2f,1.2f,1.2f,4.4f,5.8f,132,138,148,TAG_CRATE},
    {-24.0f,0.0f,1.4f,12.0f,0.0f,4.8f,122,132,142,TAG_WALL},
    {-34.0f,0.0f,1.4f,12.0f,0.0f,4.8f,122,132,142,TAG_WALL},
    {-29.0f,-8.0f,4.2f,1.4f,3.0f,4.8f,102,112,126,TAG_BRIDGE},
    {-29.0f,8.0f,4.2f,1.4f,3.0f,4.8f,102,112,126,TAG_BRIDGE},
    {-29.0f,0.0f,1.6f,1.6f,0.0f,1.8f,186,140,84,TAG_CRATE},
    {-28.0f,22.0f,2.6f,2.6f,0.0f,3.2f,88,182,142,TAG_CRATE},
    {-22.0f,-18.0f,2.2f,2.2f,0.0f,5.2f,78,122,196,TAG_TOWER},
    {26.0f,20.0f,3.4f,3.4f,0.0f,6.0f,144,102,192,TAG_TOWER},
    {24.0f,-12.0f,6.0f,1.4f,0.0f,3.4f,128,136,146,TAG_WALL},
    {30.0f,-2.0f,1.4f,9.0f,0.0f,3.8f,128,136,146,TAG_WALL},
    {21.0f,-6.0f,1.5f,1.5f,0.0f,1.2f,198,122,68,TAG_CRATE},
    {24.0f,-2.0f,1.8f,1.8f,0.0f,2.3f,214,142,68,TAG_STEP},
    {25.0f,6.0f,3.6f,3.6f,0.0f,3.2f,142,152,162,TAG_TOWER},
    {8.0f,-34.0f,2.8f,2.8f,0.0f,3.8f,208,132,64,TAG_TOWER},
    {-16.0f,-38.0f,4.5f,1.5f,0.0f,3.2f,118,128,142,TAG_WALL},
    {42.0f,36.0f,4.2f,4.2f,0.0f,7.5f,96,118,148,TAG_TOWER},
    {-46.0f,34.0f,4.0f,4.0f,0.0f,6.5f,96,142,134,TAG_TOWER},
    {44.0f,-38.0f,3.8f,3.8f,0.0f,5.5f,152,116,102,TAG_TOWER},
    {-48.0f,-40.0f,4.5f,4.5f,0.0f,6.0f,136,120,146,TAG_TOWER},
    {0.0f,79.0f,80.0f,1.0f,0.0f,3.2f,92,98,108,TAG_PERIMETER},
    {0.0f,-79.0f,80.0f,1.0f,0.0f,3.2f,92,98,108,TAG_PERIMETER},
    {79.0f,0.0f,1.0f,78.0f,0.0f,3.2f,92,98,108,TAG_PERIMETER},
    {-79.0f,0.0f,1.0f,78.0f,0.0f,3.2f,92,98,108,TAG_PERIMETER}
};
#define NBOX ((int)(sizeof(g_boxes) / sizeof(g_boxes[0])))

static FoodPickup g_pickups[] = {
    {0.0f,4.7f,4.0f,1,0.0f},
    {-29.0f,2.3f,0.0f,1,0.0f},
    {0.0f,4.9f,32.0f,1,0.0f},
    {25.0f,3.7f,6.0f,1,0.0f},
    {14.0f,1.9f,11.0f,1,0.0f},
    {-12.5f,2.7f,9.0f,1,0.0f}
};
#define NPICKUPS ((int)(sizeof(g_pickups) / sizeof(g_pickups[0])))

static inline V3 v3(float x, float y, float z) { V3 r = {x, y, z}; return r; }
static inline float clampf(float v, float lo, float hi) { return (v < lo) ? lo : ((v > hi) ? hi : v); }
static inline int clampi(int v, int lo, int hi) { return (v < lo) ? lo : ((v > hi) ? hi : v); }
static inline float dot3(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V3 sub3(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline V3 cross3(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline u64 rgba_col(int r, int g, int b) {
    return GS_SETREG_RGBAQ(clampi(r, 0, 255), clampi(g, 0, 255), clampi(b, 0, 255), 0x80, 0x00);
}
static inline V3 world_to_cam(V3 p) {
    float dx = p.x - cam_x, dy = p.y - cam_y, dz = p.z - cam_z;
    float cx = dx * cos_y - dz * sin_y, cz = dx * sin_y + dz * cos_y;
    return v3(cx, dy * cos_p - cz * sin_p, dy * sin_p + cz * cos_p);
}
static inline V3 rot_euler(V3 p, float rx, float ry, float rz) {
    float sx = sinf(rx), cx = cosf(rx), sy = sinf(ry), cy = cosf(ry), sz = sinf(rz), cz = cosf(rz);
    float y1 = p.y * cx - p.z * sx, z1 = p.y * sx + p.z * cx;
    float x2 = p.x * cy + z1 * sy, z2 = -p.x * sy + z1 * cy;
    return v3(x2 * cz - y1 * sz, x2 * sz + y1 * cz, z2);
}
static inline void update_trig(void) {
    sin_y = sinf(yaw); cos_y = cosf(yaw); sin_p = sinf(pitch); cos_p = cosf(pitch);
}

/* ---------------- Cuchillo procedural CS 1.6 ---------------- */
static void ktri(V3 a, V3 b, V3 c, int r, int g, int bl, int met, int ed) {
    if (g_nknife >= KNIFE_MAX_TRI) return;
    KnifeTri *t = &g_knife_mesh[g_nknife++];
    t->a = a; t->b = b; t->c = c;
    t->cr = (unsigned char)clampi(r, 0, 255);
    t->cg = (unsigned char)clampi(g, 0, 255);
    t->cb = (unsigned char)clampi(bl, 0, 255);
    t->metallic = (unsigned char)met;
    t->edges = (unsigned char)ed;
}
static void kquad(V3 p0, V3 p1, V3 p2, V3 p3, int r, int g, int bl, int met, int ed) {
    ktri(p0, p1, p2, r, g, bl, met, ed & 3);
    ktri(p0, p2, p3, r, g, bl, met, ed & 6);
}
static void kbox(float x0, float x1, float y0, float y1, float z0, float z1, int r, int g, int bl, int met) {
    kquad(v3(x0,y0,z1), v3(x1,y0,z1), v3(x1,y1,z1), v3(x0,y1,z1), (int)(r*0.96f),(int)(g*0.96f),(int)(bl*0.96f), met, 7);
    kquad(v3(x1,y0,z0), v3(x0,y0,z0), v3(x0,y1,z0), v3(x1,y1,z0), (int)(r*0.68f),(int)(g*0.68f),(int)(bl*0.68f), met, 0);
    kquad(v3(x0,y1,z0), v3(x0,y1,z1), v3(x1,y1,z1), v3(x1,y1,z0), (int)(r*1.18f),(int)(g*1.18f),(int)(bl*1.18f), met, 5);
    kquad(v3(x0,y0,z1), v3(x0,y0,z0), v3(x1,y0,z0), v3(x1,y0,z1), (int)(r*0.58f),(int)(g*0.58f),(int)(bl*0.58f), met, 0);
    kquad(v3(x0,y0,z0), v3(x0,y0,z1), v3(x0,y1,z1), v3(x0,y1,z0), (int)(r*0.84f),(int)(g*0.84f),(int)(bl*0.84f), met, 7);
    kquad(v3(x1,y0,z1), v3(x1,y0,z0), v3(x1,y1,z0), v3(x1,y1,z1), (int)(r*0.96f),(int)(g*0.96f),(int)(bl*0.96f), met, 0);
}
static void knife_build(void) {
    g_nknife = 0;
    /* Guante tactico y puno */
    kbox(-0.044f,0.044f,-0.088f,0.018f,-0.250f,-0.160f, 48,56,44, 0);
    kbox(-0.036f,0.036f,-0.056f,0.036f,-0.160f,-0.040f, 34,36,40, 0);
    kbox(-0.039f,0.039f, 0.022f,0.040f,-0.110f,-0.055f, 58,60,64, 0);
    kbox(-0.042f,-0.018f,0.012f,0.038f,-0.055f, 0.005f, 42,44,48, 0);
    /* Pomo de acero */
    kbox(-0.019f,0.019f,-0.028f,0.028f,-0.185f,-0.155f, 138,146,156, 1);
    kbox(-0.012f,0.012f,-0.018f,0.018f,-0.200f,-0.185f, 108,114,124, 1);
    /* Mango con 4 anillos y remaches */
    kbox(-0.015f,0.015f,-0.024f,0.025f,-0.155f,-0.012f, 42,44,48, 0);
    for (int i = 0; i < 4; i++) {
        float rz = -0.135f + i * 0.030f;
        kbox(-0.0175f,0.0175f,-0.026f,0.027f, rz, rz + 0.014f, 28,30,34, 0);
    }
    kquad(v3(-0.0185f,-0.006f,-0.120f),v3(-0.0185f,-0.006f,-0.110f),v3(-0.0185f,0.006f,-0.110f),v3(-0.0185f,0.006f,-0.120f),195,202,212,1,0);
    kquad(v3(-0.0185f,-0.006f,-0.060f),v3(-0.0185f,-0.006f,-0.050f),v3(-0.0185f,0.006f,-0.050f),v3(-0.0185f,0.006f,-0.060f),195,202,212,1,0);
    /* Guarda doble */
    kbox(-0.022f,0.022f,-0.056f,0.044f,-0.012f,0.014f, 156,164,174, 1);
    kbox(-0.018f,0.018f,-0.064f,-0.050f,0.002f,0.022f, 124,132,142, 1);
    /* Hoja clip-point + fuller + bisel afilado (ambas caras) */
    const float z0=0.014f, zM=0.250f, zC=0.340f, zT=0.445f;
    const float yS=0.036f, yC=0.026f, yT=0.004f, yFT=0.021f, yFB=0.007f, yB=-0.010f;
    const float yE0=-0.038f, yEM=-0.035f, yEC=-0.018f;
    const float tk=0.0085f, tM=0.0058f, tE=0.0012f;
    /* Cara izq (-X) */
    kquad(v3(-tk,yFT,z0),v3(-tk,yFT,zM),v3(-tk,yS,zM),v3(-tk,yS,z0), 112,120,132,1,5);
    kquad(v3(-tk,yFT,zM),v3(-tM,yFT*0.65f,zC),v3(-tM,yC,zC),v3(-tk,yS,zM), 124,132,144,1,5);
    kquad(v3(-tk*0.62f,yFB,z0+0.02f),v3(-tk*0.62f,yFB,zM-0.02f),v3(-tk*0.62f,yFT,zM-0.02f),v3(-tk*0.62f,yFT,z0+0.02f), 54,60,70,1,7);
    kquad(v3(-tk,yB,z0),v3(-tk,yB,zM),v3(-tk,yFB,zM),v3(-tk,yFB,z0), 128,138,152,1,3);
    kquad(v3(-tk,yB,zM),v3(-tM,-0.005f,zC),v3(-tM,yFT*0.65f,zC),v3(-tk,yFB,zM), 144,154,166,1,3);
    kquad(v3(-tE,yE0,z0),v3(-tE,yEM,zM),v3(-tk,yB,zM),v3(-tk,yB,z0), 218,226,236,1,7);
    kquad(v3(-tE,yEM,zM),v3(-tE,yEC,zC),v3(-tM,-0.005f,zC),v3(-tk,yB,zM), 232,238,246,1,7);
    ktri(v3(-tM,yC,zC),v3(-tM,yFT*0.65f,zC),v3(0,yT,zT), 178,188,200,1,7);
    ktri(v3(-tM,yFT*0.65f,zC),v3(-tM,-0.005f,zC),v3(0,yT,zT), 150,160,174,1,7);
    ktri(v3(-tM,-0.005f,zC),v3(-tE,yEC,zC),v3(0,yT,zT), 242,248,255,1,7);
    /* Cara der (+X) */
    kquad(v3(tk,yS,z0),v3(tk,yS,zM),v3(tk,yFT,zM),v3(tk,yFT,z0), 104,112,124,1,5);
    kquad(v3(tk,yS,zM),v3(tM,yC,zC),v3(tM,yFT*0.65f,zC),v3(tk,yFT,zM), 116,124,136,1,5);
    kquad(v3(tk*0.62f,yFT,z0+0.02f),v3(tk*0.62f,yFT,zM-0.02f),v3(tk*0.62f,yFB,zM-0.02f),v3(tk*0.62f,yFB,z0+0.02f), 48,54,62,1,7);
    kquad(v3(tk,yFB,z0),v3(tk,yFB,zM),v3(tk,yB,zM),v3(tk,yB,z0), 118,128,142,1,3);
    kquad(v3(tk,yFB,zM),v3(tM,yFT*0.65f,zC),v3(tM,-0.005f,zC),v3(tk,yB,zM), 134,144,158,1,3);
    kquad(v3(tk,yB,z0),v3(tk,yB,zM),v3(tE,yEM,zM),v3(tE,yE0,z0), 208,218,228,1,7);
    kquad(v3(tk,yB,zM),v3(tM,-0.005f,zC),v3(tE,yEC,zC),v3(tE,yEM,zM), 224,232,242,1,7);
    ktri(v3(0,yT,zT),v3(tM,yFT*0.65f,zC),v3(tM,yC,zC), 168,178,192,1,7);
    ktri(v3(0,yT,zT),v3(tM,-0.005f,zC),v3(tM,yFT*0.65f,zC), 140,150,166,1,7);
    ktri(v3(0,yT,zT),v3(tE,yEC,zC),v3(tM,-0.005f,zC), 234,242,250,1,7);
    /* Lomo y 5 dientes de sierra */
    kquad(v3(-tk,yS,z0),v3(-tk,yS,zM),v3(tk,yS,zM),v3(tk,yS,z0), 168,178,188,1,5);
    kquad(v3(-tk,yS,zM),v3(-tM,yC,zC),v3(tM,yC,zC),v3(tk,yS,zM), 188,196,208,1,5);
    ktri(v3(-tM,yC,zC),v3(0,yT,zT),v3(tM,yC,zC), 212,220,232,1,7);
    for (int i = 0; i < 5; i++) {
        float tz0 = 0.045f + i * 0.036f;
        ktri(v3(-tk*0.85f,yS,tz0),v3(-tk*0.85f,yS,tz0+0.028f),v3(-tk*0.45f,yS+0.018f,tz0+0.015f), 192,202,214,1,7);
        ktri(v3(tk*0.85f,yS,tz0+0.028f),v3(tk*0.85f,yS,tz0),v3(tk*0.45f,yS+0.018f,tz0+0.015f), 172,182,194,1,7);
    }
}

/* ---------------- Mando DualShock 2 ---------------- */
static float deadzone(float v) {
    float av = fabsf(v);
    if (av < 0.18f) return 0.0f;
    return (v > 0.0f ? (av - 0.18f) : -(av - 0.18f)) / 0.82f;
}
static void pad_wait(void) {
    int s, tries = 0;
    do { s = padGetState(0, 0); tries++; }
    while (s != PAD_STATE_STABLE && s != PAD_STATE_FINDCTP1 && s != PAD_STATE_DISCONN && tries < 200000);
}
static void pad_start(void) {
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);
    padInit(0);
    padPortOpen(0, 0, padBuf);
    pad_wait();
    padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
    pad_wait();
}

/* ---------------- Fisica y supervivencia ---------------- */
static void respawn(void) {
    cam_x = SPAWN_X; cam_z = SPAWN_Z; foot_y = 0.0f; cam_y = EYE_H;
    vx = vy = vz = 0.0f; yaw = 0.0f; pitch = 0.04f;
    hp = 100.0f; hunger = 100.0f; move_spd = 0.0f; on_ground = 1;
    hit_flash = pickup_flash = k_equip = 0.0f;
    for (int i = 0; i < NPICKUPS; i++) { g_pickups[i].active = 1; g_pickups[i].respawn_timer = 0.0f; }
    update_trig();
}
static void resolve_collision(void) {
    for (int i = 0; i < NBOX; i++) {
        const Box3D *b = &g_boxes[i];
        if (foot_y >= b->y1 - STEP_H || foot_y + PLAYER_H <= b->y0 + 0.05f) continue;
        float minx = b->x - b->sx - PLAYER_R, maxx = b->x + b->sx + PLAYER_R;
        float minz = b->z - b->sz - PLAYER_R, maxz = b->z + b->sz + PLAYER_R;
        if (cam_x > minx && cam_x < maxx && cam_z > minz && cam_z < maxz) {
            float dl = cam_x - minx, dr = maxx - cam_x, dd = cam_z - minz, du = maxz - cam_z;
            float m = dl; int side = 0;
            if (dr < m) { m = dr; side = 1; }
            if (dd < m) { m = dd; side = 2; }
            if (du < m) { side = 3; }
            if (side == 0) { cam_x = minx; vx = 0.0f; }
            else if (side == 1) { cam_x = maxx; vx = 0.0f; }
            else if (side == 2) { cam_z = minz; vz = 0.0f; }
            else { cam_z = maxz; vz = 0.0f; }
        }
    }
}
static void update_game(void) {
    struct padButtonStatus pad;
    float lx = 0.0f, ly = 0.0f, rx = 0.0f, ry = 0.0f;
    int jump = 0, eat = 0, slash = 0, stab = 0, inspect = 0, mode_chg = 0, do_respawn = 0;
    if (padGetState(0, 0) == PAD_STATE_STABLE && padRead(0, 0, &pad) != 0) {
        u32 btn = (u32)(0xFFFFu ^ pad.btns), pressed = btn & ~prev_btns;
        prev_btns = btn;
        lx = deadzone(((int)pad.ljoy_h - 128) / 128.0f);
        ly = deadzone((128 - (int)pad.ljoy_v) / 128.0f);
        rx = deadzone(((int)pad.rjoy_h - 128) / 128.0f);
        ry = deadzone((128 - (int)pad.rjoy_v) / 128.0f);
        jump = (btn & PAD_CROSS) != 0;
        is_walking = (btn & PAD_L2) != 0;
        is_sprinting = (btn & PAD_R2) != 0 && !is_walking && ly > 0.1f;
        eat = (pressed & PAD_TRIANGLE) != 0;
        slash = (pressed & (PAD_R1 | PAD_SQUARE)) != 0;
        stab = (pressed & PAD_CIRCLE) != 0;
        inspect = (pressed & PAD_L1) != 0;
        mode_chg = (pressed & PAD_SELECT) != 0;
        do_respawn = (pressed & PAD_START) != 0;
    }
    if (do_respawn) { respawn(); return; }
    if (mode_chg) g_mode = (RenderMode)(((int)g_mode + 1) % 3);

    yaw += rx * 2.7f * DT;
    pitch = clampf(pitch + ry * 2.1f * DT, -1.42f, 1.42f);
    float sy = sinf(yaw), cy = cosf(yaw);
    float tgt = is_walking ? WALK_SPD : (is_sprinting ? SPRINT_SPD : MAX_SPD);
    float accel = on_ground ? (12.0f * DT) : (4.5f * DT);
    vx += ((sy * ly + cy * lx) * tgt - vx) * accel;
    vz += ((cy * ly - sy * lx) * tgt - vz) * accel;
    cam_x = clampf(cam_x + vx * DT, -ARENA + 1.4f, ARENA - 1.4f);
    cam_z = clampf(cam_z + vz * DT, -ARENA + 1.4f, ARENA - 1.4f);
    resolve_collision();

    float g = 0.0f, ceil_y = 999.0f;
    for (int i = 0; i < NBOX; i++) {
        const Box3D *b = &g_boxes[i];
        if (fabsf(cam_x - b->x) <= b->sx + PLAYER_R * 0.65f &&
            fabsf(cam_z - b->z) <= b->sz + PLAYER_R * 0.65f) {
            if (foot_y >= b->y1 - STEP_H && b->y1 > g) g = b->y1;
            if (foot_y + PLAYER_H <= b->y0 + 0.35f && b->y0 < ceil_y) ceil_y = b->y0;
        }
    }
    on_ground = (foot_y <= g + 0.02f) && (vy <= 0.0f);
    if (jump && on_ground) { vy = JUMP_V; on_ground = 0; }
    vy -= GRAVITY * DT;
    foot_y += vy * DT;
    if (foot_y + PLAYER_H > ceil_y && vy > 0.0f) { foot_y = ceil_y - PLAYER_H; vy = 0.0f; }
    if (foot_y < g) {
        if (vy < -12.5f) { hp -= (-vy - 12.5f) * 6.5f; hit_flash = 0.4f; }
        foot_y = g; vy = 0.0f; on_ground = 1;
    }
    cam_y = foot_y + EYE_H;
    move_spd = sqrtf(vx * vx + vz * vz);
    if (on_ground && move_spd > 0.3f) move_time += DT * (is_walking ? 6.5f : (is_sprinting ? 13.0f : 10.0f));

    hunger -= (is_sprinting ? (100.0f / 110.0f) : (100.0f / 180.0f)) * DT;
    if (eat) { hunger += 28.0f; pickup_flash = 0.25f; }
    hunger = clampf(hunger, 0.0f, 100.0f);
    if (hunger <= 0.0f) hp -= 2.5f * DT;
    else if (hunger > 50.0f && hp < 100.0f) hp = clampf(hp + 1.2f * DT, 0.0f, 100.0f);
    if (hit_flash > 0.0f) hit_flash = clampf(hit_flash - DT, 0.0f, 1.0f);
    if (pickup_flash > 0.0f) pickup_flash = clampf(pickup_flash - DT, 0.0f, 1.0f);

    for (int i = 0; i < NPICKUPS; i++) {
        if (!g_pickups[i].active) {
            if ((g_pickups[i].respawn_timer -= DT) <= 0.0f) g_pickups[i].active = 1;
            continue;
        }
        float dx = cam_x - g_pickups[i].x, dz = cam_z - g_pickups[i].z;
        if (dx * dx + dz * dz < 2.25f && fabsf((foot_y + 0.9f) - g_pickups[i].y) < 1.6f) {
            g_pickups[i].active = 0; g_pickups[i].respawn_timer = 20.0f;
            hunger = clampf(hunger + 35.0f, 0.0f, 100.0f);
            hp = clampf(hp + 15.0f, 0.0f, 100.0f);
            pickup_flash = 0.45f;
        }
    }
    if (hp <= 0.0f) respawn();

    if (k_equip < 1.0f) k_equip = clampf(k_equip + DT * 2.8f, 0.0f, 1.0f);
    if (k_flash > 0.0f) k_flash = clampf(k_flash - DT * 5.0f, 0.0f, 1.0f);
    if (slash && (k_anim == KNIFE_IDLE || k_anim == KNIFE_INSPECT)) {
        k_anim = (k_combo++ & 1) ? KNIFE_SLASH_B : KNIFE_SLASH_A;
        k_time = 0.0f; k_dur = 0.34f; k_flash = 1.0f;
    } else if (stab && (k_anim == KNIFE_IDLE || k_anim == KNIFE_INSPECT)) {
        k_anim = KNIFE_STAB; k_time = 0.0f; k_dur = 0.46f; k_flash = 1.0f;
    } else if (inspect && k_anim == KNIFE_IDLE) {
        k_anim = KNIFE_INSPECT; k_time = 0.0f; k_dur = 1.85f;
    }
    if (k_anim != KNIFE_IDLE && (k_time += DT) >= k_dur) { k_anim = KNIFE_IDLE; k_time = 0.0f; }

    g_time_s += DT;
    update_trig();
}

/* ---------------- Render gsKit optimizado + X-Ray CS 1.6 ---------------- */
static u64 apply_fog(int r, int g, int b, float shade, float dist) {
    float f = clampf(1.0f - (dist - FOG_START) / (FOG_FAR - FOG_START), 0.0f, 1.0f);
    int sr = (g_mode == RENDER_WIREFRAME) ? 11 : SKY_R;
    int sg = (g_mode == RENDER_WIREFRAME) ? 16 : SKY_G;
    int sb = (g_mode == RENDER_WIREFRAME) ? 22 : SKY_B;
    return rgba_col((int)(sr + (r * shade - sr) * f), (int)(sg + (g * shade - sg) * f), (int)(sb + (b * shade - sb) * f));
}
static void draw_poly_cam(const V3 *cam_pts, int n, u64 color, float near_z) {
    V3 out[8]; int m = 0;
    for (int i = 0; i < n; i++) {
        V3 a = cam_pts[i], b = cam_pts[(i + 1) % n];
        int ain = (a.z >= near_z), bin = (b.z >= near_z);
        if (ain && m < 8) out[m++] = a;
        if (ain != bin && m < 8) {
            float t = (near_z - a.z) / (b.z - a.z);
            out[m++] = v3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, near_z);
        }
    }
    if (m < 3) return;
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f, sx[8], sy[8];
    for (int i = 0; i < m; i++) {
        float invz = focal / out[i].z;
        sx[i] = hw + out[i].x * invz; sy[i] = hh - out[i].y * invz;
    }
    for (int i = 1; i < m - 1; i++)
        gsKit_prim_triangle(gs, sx[0], sy[0], sx[i], sy[i], sx[i + 1], sy[i + 1], 0, color);
}
static void draw_line_3d(V3 a_w, V3 b_w, u64 color) {
    V3 a = world_to_cam(a_w), b = world_to_cam(b_w);
    int ain = (a.z >= NEAR_Z), bin = (b.z >= NEAR_Z);
    if (!ain && !bin) return;
    if (ain != bin) {
        float t = (NEAR_Z - a.z) / (b.z - a.z);
        V3 c = v3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, NEAR_Z);
        if (!ain) a = c; else b = c;
    }
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;
    gsKit_prim_line(gs, hw + (a.x / a.z) * focal, hh - (a.y / a.z) * focal,
                    hw + (b.x / b.z) * focal, hh - (b.y / b.z) * focal, 0, color);
}
static void draw_world_poly(const V3 *w, int n, float shade, int r, int g, int b) {
    V3 c[4]; float avg = 0.0f;
    for (int i = 0; i < n; i++) { c[i] = world_to_cam(w[i]); avg += c[i].z; }
    draw_poly_cam(c, n, apply_fog(r, g, b, shade, avg / (float)n), NEAR_Z);
}
static void sort_faces(void) {
    for (int gap = g_nfaces / 2; gap > 0; gap /= 2)
        for (int i = gap; i < g_nfaces; i++) {
            Face tmp = g_faces[i]; int j = i;
            while (j >= gap && g_faces[j - gap].depth < tmp.depth) { g_faces[j] = g_faces[j - gap]; j -= gap; }
            g_faces[j] = tmp;
        }
}
static void push_face(const Box3D *bx, V3 p0, V3 p1, V3 p2, V3 p3, V3 n, float shade) {
    if (g_nfaces >= MAX_FACES) return;
    V3 ctr = v3((p0.x + p2.x) * 0.5f, (p0.y + p2.y) * 0.5f, (p0.z + p2.z) * 0.5f);
    if ((cam_x - ctr.x) * n.x + (cam_y - ctr.y) * n.y + (cam_z - ctr.z) * n.z <= 0.0f) return;
    Face *f = &g_faces[g_nfaces++];
    f->v[0] = p0; f->v[1] = p1; f->v[2] = p2; f->v[3] = p3;
    f->shade = shade; f->r = bx->r; f->g = bx->g; f->b = bx->b;
    f->depth = world_to_cam(ctr).z;
}
static void add_box(const Box3D *b) {
    float dx = b->x - cam_x, dz = b->z - cam_z, mr = (b->sx > b->sz) ? b->sx : b->sz, cd = FOG_FAR + mr;
    if (dx * dx + dz * dz > cd * cd) return;
    if (world_to_cam(v3(b->x, (b->y0 + b->y1) * 0.5f, b->z)).z + mr * 1.6f < NEAR_Z) return;
    float x0 = b->x - b->sx, x1 = b->x + b->sx, z0 = b->z - b->sz, z1 = b->z + b->sz, y0 = b->y0, y1 = b->y1;
    push_face(b, v3(x0,y1,z0), v3(x1,y1,z0), v3(x1,y1,z1), v3(x0,y1,z1), v3(0,1,0), 1.00f);
    push_face(b, v3(x0,y0,z1), v3(x1,y0,z1), v3(x1,y0,z0), v3(x0,y0,z0), v3(0,-1,0), 0.50f);
    push_face(b, v3(x1,y0,z0), v3(x1,y0,z1), v3(x1,y1,z1), v3(x1,y1,z0), v3(1,0,0), 0.68f);
    push_face(b, v3(x0,y0,z1), v3(x0,y0,z0), v3(x0,y1,z0), v3(x0,y1,z1), v3(-1,0,0), 0.62f);
    push_face(b, v3(x1,y0,z1), v3(x0,y0,z1), v3(x0,y1,z1), v3(x1,y1,z1), v3(0,0,1), 0.84f);
    push_face(b, v3(x0,y0,z0), v3(x1,y0,z0), v3(x1,y1,z0), v3(x0,y1,z0), v3(0,0,-1), 0.78f);
}
static void draw_box_xray(const Box3D *b, int pure_wire) {
    float dx = b->x - cam_x, dz = b->z - cam_z;
    if (dx * dx + dz * dz > FOG_FAR_SQ * 0.85f && b->tag != TAG_PERIMETER) return;
    V3 cc = world_to_cam(v3(b->x, (b->y0 + b->y1) * 0.5f, b->z));
    if (cc.z + ((b->sx > b->sz) ? b->sx : b->sz) * 1.6f < NEAR_Z) return;
    float fade = clampf(1.0f - (cc.z / (FOG_FAR * 0.85f)), 0.18f, 1.0f);
    int r = 40, g = 230, bl = 185;
    if (b->tag == TAG_BRIDGE || b->tag == TAG_TOWER) { r = 65; g = 195; bl = 255; }
    else if (b->tag == TAG_CRATE || b->tag == TAG_STEP) { r = 115; g = 255; bl = 135; }
    else if (b->tag == TAG_PERIMETER) { r = 135; g = 160; bl = 195; }
    if (!pure_wire) fade *= 0.80f;
    u64 wire = rgba_col((int)(r * fade), (int)(g * fade), (int)(bl * fade));
    u64 subw = rgba_col((int)(r * fade * 0.52f), (int)(g * fade * 0.52f), (int)(bl * fade * 0.52f));
    float x0 = b->x - b->sx, x1 = b->x + b->sx, z0 = b->z - b->sz, z1 = b->z + b->sz, y0 = b->y0, y1 = b->y1;
    V3 c000 = v3(x0,y0,z0), c100 = v3(x1,y0,z0), c101 = v3(x1,y0,z1), c001 = v3(x0,y0,z1);
    V3 c010 = v3(x0,y1,z0), c110 = v3(x1,y1,z0), c111 = v3(x1,y1,z1), c011 = v3(x0,y1,z1);
    draw_line_3d(c000,c100,wire); draw_line_3d(c100,c101,wire); draw_line_3d(c101,c001,wire); draw_line_3d(c001,c000,wire);
    draw_line_3d(c010,c110,wire); draw_line_3d(c110,c111,wire); draw_line_3d(c111,c011,wire); draw_line_3d(c011,c010,wire);
    draw_line_3d(c000,c010,wire); draw_line_3d(c100,c110,wire); draw_line_3d(c101,c111,wire); draw_line_3d(c001,c011,wire);
    if (b->tag != TAG_PERIMETER) {
        draw_line_3d(c000,c101,subw); draw_line_3d(c100,c001,subw); draw_line_3d(c010,c111,subw);
        if (b->y0 > 0.1f) {
            V3 g00 = v3(x0,0.02f,z0), g10 = v3(x1,0.02f,z0), g11 = v3(x1,0.02f,z1), g01 = v3(x0,0.02f,z1);
            draw_line_3d(g00,g10,subw); draw_line_3d(g10,g11,subw); draw_line_3d(g11,g01,subw); draw_line_3d(g01,g00,subw);
            draw_line_3d(g00,c000,subw); draw_line_3d(g10,c100,subw); draw_line_3d(g11,c101,subw); draw_line_3d(g01,c001,subw);
        }
    }
}
static void draw_knife(void) {
    float ox = 0.32f, oy = -0.26f - (1.0f - k_equip) * 0.25f, oz = 0.46f;
    float rx = 0.14f, ry = -0.78f, rz = 0.26f;
    float bob = on_ground ? clampf(move_spd / MAX_SPD, 0.0f, 1.0f) : 0.08f;
    if (is_walking) bob *= 0.45f;
    ox += sinf(move_time) * 0.018f * bob + sinf(g_time_s * 1.4f) * 0.004f;
    oy += fabsf(cosf(move_time)) * 0.016f * bob + cosf(g_time_s * 1.9f) * 0.004f - clampf(vy * 0.0045f, -0.04f, 0.04f);
    if (k_anim != KNIFE_IDLE && k_dur > 0.001f) {
        float t = k_time / k_dur, s = sinf(t * 3.1415926f);
        if (k_anim == KNIFE_SLASH_A) { ox -= s*0.38f; oy += s*0.08f; oz += s*0.10f; ry += s*1.05f; rz += s*0.72f; rx -= s*0.22f; }
        else if (k_anim == KNIFE_SLASH_B) { ox -= s*0.26f; oy -= s*0.08f; oz += s*0.12f; ry -= s*0.75f; rz -= s*1.25f; rx += s*0.25f; }
        else if (k_anim == KNIFE_STAB) { ox -= s*0.16f; oy += s*0.04f; oz += s*0.24f; ry += s*0.48f; rx += s*0.12f; }
        else if (k_anim == KNIFE_INSPECT) { ox -= s*0.18f; oy += s*0.09f; oz += s*0.08f; ry += s*1.75f; rx += sinf(t*6.2831853f)*0.35f; rz += s*0.45f; }
    }
    V3 light = v3(-0.45f, 0.72f, -0.52f);
    int out_n = 0;
    for (int i = 0; i < g_nknife && out_n < KNIFE_MAX_TRI; i++) {
        const KnifeTri *t = &g_knife_mesh[i];
        V3 a = rot_euler(t->a, rx, ry, rz), b = rot_euler(t->b, rx, ry, rz), c = rot_euler(t->c, rx, ry, rz);
        a.x += ox; a.y += oy; a.z += oz; b.x += ox; b.y += oy; b.z += oz; c.x += ox; c.y += oy; c.z += oz;
        V3 n = cross3(sub3(b, a), sub3(c, a));
        float len = sqrtf(dot3(n, n));
        if (len < 1e-6f) continue;
        n.x /= len; n.y /= len; n.z /= len;
        if (dot3(n, a) >= 0.0f) continue;
        float ndl = clampf(dot3(n, light), 0.0f, 1.0f);
        float spec = t->metallic ? clampf(ndl * 1.15f - 0.15f, 0.0f, 1.0f) : 0.0f;
        spec = spec * spec * 68.0f;
        float shade = 0.56f + ndl * 0.62f;
        SortedKnifeTri *st = &g_knife_sorted[out_n++];
        st->a = a; st->b = b; st->c = c;
        st->depth = (a.z + b.z + c.z) * 0.333333f;
        st->color = rgba_col((int)(t->cr * shade + spec), (int)(t->cg * shade + spec), (int)(t->cb * shade + spec));
        st->edges = t->edges;
    }
    for (int gap = out_n / 2; gap > 0; gap /= 2)
        for (int i = gap; i < out_n; i++) {
            SortedKnifeTri tmp = g_knife_sorted[i]; int j = i;
            while (j >= gap && g_knife_sorted[j - gap].depth < tmp.depth) { g_knife_sorted[j] = g_knife_sorted[j - gap]; j -= gap; }
            g_knife_sorted[j] = tmp;
        }
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;
    u64 ecol = (g_mode == RENDER_SOLID) ? rgba_col(24, 30, 38) : rgba_col(90, 240, 210);
    for (int i = 0; i < out_n; i++) {
        const SortedKnifeTri *st = &g_knife_sorted[i];
        V3 tri[3] = {st->a, st->b, st->c};
        if (g_mode != RENDER_WIREFRAME) draw_poly_cam(tri, 3, st->color, KNIFE_NEAR_Z);
        if ((st->edges || g_mode == RENDER_WIREFRAME) && st->a.z > KNIFE_NEAR_Z && st->b.z > KNIFE_NEAR_Z && st->c.z > KNIFE_NEAR_Z) {
            float ax = hw + (st->a.x / st->a.z) * focal, ay = hh - (st->a.y / st->a.z) * focal;
            float bx = hw + (st->b.x / st->b.z) * focal, by = hh - (st->b.y / st->b.z) * focal;
            float cx = hw + (st->c.x / st->c.z) * focal, cy = hh - (st->c.y / st->c.z) * focal;
            if (g_mode == RENDER_WIREFRAME || (st->edges & 1)) gsKit_prim_line(gs, ax, ay, bx, by, 0, ecol);
            if (g_mode == RENDER_WIREFRAME || (st->edges & 2)) gsKit_prim_line(gs, bx, by, cx, cy, 0, ecol);
            if (g_mode == RENDER_WIREFRAME || (st->edges & 4)) gsKit_prim_line(gs, cx, cy, ax, ay, 0, ecol);
        }
    }
    if (k_flash > 0.15f) {
        float sp = (1.0f - k_flash) * 90.0f;
        gsKit_prim_line(gs, hw + 95.0f - sp, hh - 35.0f, hw - 85.0f - sp * 0.4f, hh + 65.0f, 0, rgba_col(245, 248, 255));
    }
}
static void draw_bar(float x, float y, float w, float h, float frac, int r, int g, int b) {
    frac = clampf(frac, 0.0f, 1.0f);
    gsKit_prim_sprite(gs, x - 2, y - 2, x + w + 2, y + h + 2, 0, rgba_col(16, 18, 22));
    if (frac > 0.0f) gsKit_prim_sprite(gs, x, y, x + w * frac, y + h, 0, rgba_col(r, g, b));
}
static void render_frame(void) {
    int n = (int)(2.0f * ARENA / TILE);
    if (g_mode != RENDER_WIREFRAME) {
        for (int i = 0; i < n; i++) {
            float x0 = -ARENA + i * TILE;
            for (int j = 0; j < n; j++) {
                float z0 = -ARENA + j * TILE;
                V3 cc = world_to_cam(v3(x0 + TILE * 0.5f, 0.0f, z0 + TILE * 0.5f));
                if (cc.z + TILE < NEAR_Z || cc.z - TILE > FOG_FAR) continue;
                V3 q[4] = {v3(x0,0,z0), v3(x0+TILE,0,z0), v3(x0+TILE,0,z0+TILE), v3(x0,0,z0+TILE)};
                if ((i + j) & 1) draw_world_poly(q, 4, 1.0f, 44, 96, 56);
                else draw_world_poly(q, 4, 1.0f, 34, 78, 46);
            }
        }
    }
    if (g_mode == RENDER_XRAY || g_mode == RENDER_WIREFRAME) {
        u64 gc = (g_mode == RENDER_WIREFRAME) ? rgba_col(42, 168, 128) : rgba_col(36, 130, 108);
        for (int k = 0; k <= n; k++) {
            float pos = -ARENA + k * TILE;
            if (fabsf(pos - cam_x) < 56.0f) draw_line_3d(v3(pos, 0.01f, -ARENA), v3(pos, 0.01f, ARENA), gc);
            if (fabsf(pos - cam_z) < 56.0f) draw_line_3d(v3(-ARENA, 0.01f, pos), v3(ARENA, 0.01f, pos), gc);
        }
    }
    if (g_mode != RENDER_WIREFRAME) {
        g_nfaces = 0;
        for (int i = 0; i < NBOX; i++) add_box(&g_boxes[i]);
        sort_faces();
        for (int i = 0; i < g_nfaces; i++)
            draw_world_poly(g_faces[i].v, 4, g_faces[i].shade, g_faces[i].r, g_faces[i].g, g_faces[i].b);
    }
    if (g_mode == RENDER_XRAY || g_mode == RENDER_WIREFRAME) {
        int pure = (g_mode == RENDER_WIREFRAME);
        for (int i = 0; i < NBOX; i++) draw_box_xray(&g_boxes[i], pure);
    }
    for (int i = 0; i < NPICKUPS; i++) {
        if (!g_pickups[i].active) continue;
        float y = g_pickups[i].y + sinf(g_time_s * 3.0f + (float)i) * 0.14f;
        Box3D tmp = {g_pickups[i].x, g_pickups[i].z, 0.28f, 0.28f, y - 0.24f, y + 0.24f, 245, 168, 52, TAG_CRATE};
        if (g_mode != RENDER_WIREFRAME) {
            g_nfaces = 0; add_box(&tmp); sort_faces();
            for (int j = 0; j < g_nfaces; j++)
                draw_world_poly(g_faces[j].v, 4, g_faces[j].shade, g_faces[j].r, g_faces[j].g, g_faces[j].b);
        }
        if (g_mode == RENDER_XRAY || g_mode == RENDER_WIREFRAME) draw_box_xray(&tmp, g_mode == RENDER_WIREFRAME);
    }
    draw_knife();
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;
    float gap = 4.0f + clampf(move_spd * 0.7f, 0.0f, 6.0f) + k_flash * 5.0f;
    u64 ch = (g_mode == RENDER_SOLID) ? rgba_col(255, 255, 255) : rgba_col(70, 255, 115);
    gsKit_prim_line(gs, hw - gap - 7.0f, hh, hw - gap, hh, 0, ch);
    gsKit_prim_line(gs, hw + gap, hh, hw + gap + 7.0f, hh, 0, ch);
    gsKit_prim_line(gs, hw, hh - gap - 7.0f, hw, hh - gap, 0, ch);
    gsKit_prim_line(gs, hw, hh + gap, hw, hh + gap + 7.0f, 0, ch);
    draw_bar(36.0f, gs->Height - 66.0f, 168.0f, 10.0f, hp / 100.0f, 228, 56, 56);
    draw_bar(36.0f, gs->Height - 48.0f, 168.0f, 10.0f, hunger / 100.0f, 240, 158, 46);
    float rx = 74.0f, ry = 74.0f, rad = 44.0f, sc = 0.65f;
    gsKit_prim_sprite(gs, rx - rad, ry - rad, rx + rad, ry + rad, 0, rgba_col(14, 20, 26));
    for (int i = 0; i < NBOX; i++) {
        if (g_boxes[i].tag == TAG_PERIMETER) continue;
        float dx = (g_boxes[i].x - cam_x) * sc, dz = (g_boxes[i].z - cam_z) * sc;
        float px = dx * cos_y - dz * sin_y, py = -(dx * sin_y + dz * cos_y);
        if (fabsf(px) < rad - 3 && fabsf(py) < rad - 3)
            gsKit_prim_sprite(gs, rx + px - 2, ry + py - 2, rx + px + 2, ry + py + 2, 0, rgba_col(75, 220, 175));
    }
    gsKit_prim_sprite(gs, rx - 2, ry - 2, rx + 2, ry + 2, 0, rgba_col(255, 210, 80));
}

int main(void) {
    SifInitRpc(0);
    pad_start();
    gs = gsKit_init_global();
    gs->PSM = GS_PSM_CT24;
    gs->PSMZ = GS_PSMZ_16S;
    gs->DoubleBuffering = GS_SETTING_ON;
    gs->ZBuffering = GS_SETTING_OFF;
    gs->PrimAlphaEnable = GS_SETTING_OFF;
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC,
                D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);
    focal = gs->Width * 0.56f;
    knife_build();
    respawn();
    u64 sky_normal = rgba_col(SKY_R, SKY_G, SKY_B);
    u64 sky_wire = rgba_col(11, 16, 22);
    while (1) {
        update_game();
        gsKit_clear(gs, (g_mode == RENDER_WIREFRAME) ? sky_wire : sky_normal);
        render_frame();
        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }
    return 0;
}
