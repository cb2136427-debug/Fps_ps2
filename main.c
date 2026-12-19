// GTA CJ 3D PROTOTIPO - PS2 FISICA (gsKit + libpad). Sin assets: todo codigo.
// Stick Izq = mover CJ | Stick Der = camara | X = saltar | L1 = correr
// R1 = disparar | L2 = apuntar hombro | Circulo = pina | Cuadrado = agacharse
// SELECT = cambiar gravedad | START = reiniciar
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <libpad.h>
#include <math.h>
#include <stdlib.h>

#define NEAR_Z    0.2f
#define ARENA     44.0f
#define FOG_FAR   72.0f
#define DT        (1.0f / 60.0f)
#define PR        0.40f
#define STEP_H    0.35f
#define MAX_FACES 1024
#define MAX_PARTS 40

#define SKY_R 45
#define SKY_G 110
#define SKY_B 185

static char padBuf[256] __attribute__((aligned(64)));

typedef struct { float x, y, z; } V3;
typedef struct { float x, y0, z, sx, sz, h; unsigned char r, g, b; int type; } Box;
typedef struct { V3 v[4]; float shade, distSq; unsigned char r, g, b; } Face;
typedef struct { float x, y, z, vx, vy, vz, life; unsigned char r, g, b; } Part;

enum { B_SOLID = 0, B_JUMP, B_HEAL };

// Mapa grande de pruebas estilo Grove Street (casas, techos, cajas, rampa, pads)
static Box boxes[] = {
    // Casas y edificios con techos para subir
    {-16.0f, 0.0f,  14.0f, 4.5f, 4.5f, 4.2f, 180, 145, 110, B_SOLID},
    {-16.0f, 4.2f,  14.0f, 4.8f, 4.8f, 0.6f, 110,  65,  55, B_SOLID}, // techo
    { 18.0f, 0.0f,  16.0f, 5.0f, 4.0f, 5.0f, 165, 175, 165, B_SOLID},
    { 18.0f, 5.0f,  16.0f, 5.3f, 4.3f, 0.6f,  95,  60,  50, B_SOLID},
    {-18.0f, 0.0f, -14.0f, 4.0f, 5.0f, 3.6f, 195, 175, 125, B_SOLID},
    { 18.0f, 0.0f, -16.0f, 4.5f, 4.5f, 4.8f, 145, 155, 170, B_SOLID},

    // Escalera y puente para parkour arriba de las casas
    { -9.0f, 0.0f,  14.0f, 1.5f, 1.5f, 1.0f, 140, 140, 145, B_SOLID},
    { -9.0f, 0.0f,  10.5f, 1.5f, 1.5f, 2.0f, 140, 140, 145, B_SOLID},
    { -9.0f, 0.0f,   7.0f, 1.5f, 1.5f, 3.0f, 140, 140, 145, B_SOLID},
    {-11.5f, 3.4f,  14.0f, 2.2f, 1.6f, 0.5f, 210, 150,  60, B_SOLID},

    // Cajas y obstaculos en la calle
    {  5.0f, 0.0f,   4.0f, 1.2f, 1.2f, 1.4f, 165, 110,  55, B_SOLID},
    {  7.6f, 0.0f,   4.0f, 1.1f, 1.1f, 0.9f, 165, 110,  55, B_SOLID},
    { -5.0f, 0.0f,  -6.0f, 1.4f, 1.4f, 1.8f, 165, 110,  55, B_SOLID},
    {  0.0f, 0.0f,  26.0f, 6.0f, 2.0f, 3.5f, 130, 135, 140, B_SOLID}, // muro fondo
    {  0.0f, 0.0f, -28.0f, 6.0f, 2.0f, 3.5f, 130, 135, 140, B_SOLID},

    // Zonas de prueba (Trampolin celeste y Curacion verde)
    {  8.0f, 0.0f,  -6.0f, 1.6f, 1.6f, 0.2f,  35, 215, 245, B_JUMP},
    { -6.0f, 0.0f,   4.0f, 1.8f, 1.8f, 0.2f,  45, 220,  90, B_HEAL},
};
#define NBOX ((int)(sizeof(boxes) / sizeof(boxes[0])))

static Face faces[MAX_FACES];
static Part parts[MAX_PARTS];
static int nfaces = 0;
static GSGLOBAL *gs;

// Estado de CJ y camara en 3a persona
static float cjX = 0.0f, cjY = 0.0f, cjZ = -14.0f;
static float cjVx = 0.0f, cjVy = 0.0f, cjVz = 0.0f;
static float cjYaw = 0.0f, walkCycle = 0.0f, punchT = 0.0f, aimT = 0.0f;
static int crouch = 0, onGround = 1;

static float camX = 0.0f, camY = 3.0f, camZ = -18.0f;
static float camYaw = 0.0f, camPitch = -0.25f;
static float sinCY = 0.0f, cosCY = 1.0f, sinCP = 0.0f, cosCP = 1.0f, focal = 320.0f;

static float hp = 100.0f, stam = 100.0f;
static const float gravs[3] = { 9.0f, 22.0f, 36.0f };
static const float jumps[3] = { 6.5f,  8.0f, 10.2f };
static int gravIdx = 1, padNeedsInit = 0;

static int tracerOn = 0;
static V3 trA, trB;
static float trT = 0.0f, fireCd = 0.0f;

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

static V3 to_cam(V3 p)
{
    float dx = p.x - camX, dy = p.y - camY, dz = p.z - camZ;
    float cx = dx * cosCY - dz * sinCY;
    float cz = dx * sinCY + dz * cosCY;
    V3 r = { cx, dy * cosCP - cz * sinCP, dy * sinCP + cz * cosCP };
    return r;
}

static int clip_plane(const V3 *in, int n, V3 *out, int pl, float lx, float ly)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        V3 a = in[i], b = in[(i + 1) % n];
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
            out[m++] = v3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
        }
    }
    return m;
}

static void draw_poly(const V3 *w, float shade, int r, int g, int b)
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

    u64 c = col((int)(SKY_R + (r * shade - SKY_R) * f),
                (int)(SKY_G + (g * shade - SKY_G) * f),
                (int)(SKY_B + (b * shade - SKY_B) * f));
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

static void push_face(V3 p0, V3 p1, V3 p2, V3 p3, V3 n, float shade, int r, int g, int b)
{
    if (nfaces >= MAX_FACES) return;
    V3 ctr = v3((p0.x + p2.x) * 0.5f, (p0.y + p2.y) * 0.5f, (p0.z + p2.z) * 0.5f);
    float dx = camX - ctr.x, dy = camY - ctr.y, dz = camZ - ctr.z;
    if (dx * n.x + dy * n.y + dz * n.z <= 0.0f) return;
    Face *f = &faces[nfaces++];
    f->v[0] = p0; f->v[1] = p1; f->v[2] = p2; f->v[3] = p3;
    f->shade = shade;
    f->r = (unsigned char)r; f->g = (unsigned char)g; f->b = (unsigned char)b;
    f->distSq = dx * dx + dy * dy + dz * dz;
}

static void add_aabb(float x, float y0, float z, float sx, float sz, float y1, int r, int g, int b, int bot)
{
    float dx = x - camX, dz = z - camZ;
    if (dx * dx + dz * dz > (FOG_FAR + sx + sz) * (FOG_FAR + sx + sz)) return;
    push_face(v3(x - sx, y1, z - sz), v3(x + sx, y1, z - sz), v3(x + sx, y1, z + sz), v3(x - sx, y1, z + sz), v3(0, 1, 0), 1.0f, r, g, b);
    if (bot) push_face(v3(x - sx, y0, z + sz), v3(x + sx, y0, z + sz), v3(x + sx, y0, z - sz), v3(x - sx, y0, z - sz), v3(0, -1, 0), 0.5f, r, g, b);
    push_face(v3(x + sx, y0, z - sz), v3(x + sx, y0, z + sz), v3(x + sx, y1, z + sz), v3(x + sx, y1, z - sz), v3(1, 0, 0), 0.68f, r, g, b);
    push_face(v3(x - sx, y0, z + sz), v3(x - sx, y0, z - sz), v3(x - sx, y1, z - sz), v3(x - sx, y1, z + sz), v3(-1, 0, 0), 0.68f, r, g, b);
    push_face(v3(x + sx, y0, z + sz), v3(x - sx, y0, z + sz), v3(x - sx, y1, z + sz), v3(x + sx, y1, z + sz), v3(0, 0, 1), 0.85f, r, g, b);
    push_face(v3(x - sx, y0, z - sz), v3(x + sx, y0, z - sz), v3(x + sx, y1, z - sz), v3(x - sx, y1, z - sz), v3(0, 0, -1), 0.85f, r, g, b);
}

// Caja articulada para dibujar a CJ (pivote en articulacion + rotacion limbPitch y yaw)
static void add_limb(V3 piv, V3 off, V3 sz, float pitchX, float yawY, int r, int g, int b)
{
    float sp = sinf(pitchX), cp = cosf(pitchX);
    float sy = sinf(yawY),   cy = cosf(yawY);

    V3 pts[8];
    for (int i = 0; i < 8; i++) {
        float ax = off.x + ((i & 1) ? sz.x : -sz.x);
        float ay = off.y + ((i & 2) ? sz.y : -sz.y);
        float az = off.z + ((i & 4) ? sz.z : -sz.z);

        float by = ay * cp + az * sp;
        float bz = -ay * sp + az * cp;
        pts[i] = v3(piv.x + ax * cy + bz * sy, piv.y + by, piv.z - ax * sy + bz * cy);
    }

    static const int q[6][4] = {
        {2,3,7,6}, {4,5,1,0}, {1,5,7,3}, {4,0,2,6}, {5,4,6,7}, {0,1,3,2}
    };
    static const float ln[6][3] = {
        {0,1,0}, {0,-1,0}, {1,0,0}, {-1,0,0}, {0,0,1}, {0,0,-1}
    };
    static const float sh[6] = {1.0f, 0.55f, 0.72f, 0.72f, 0.88f, 0.80f};

    for (int f = 0; f < 6; f++) {
        float nx = ln[f][0], ny = ln[f][1], nz = ln[f][2];
        float ny2 = ny * cp + nz * sp, nz2 = -ny * sp + nz * cp;
        V3 wn = v3(nx * cy + nz2 * sy, ny2, -nx * sy + nz2 * cy);
        push_face(pts[q[f][0]], pts[q[f][1]], pts[q[f][2]], pts[q[f][3]], wn, sh[f], r, g, b);
    }
}

// =========================================================
// MODELO 3D ARTICULADO DE CJ (MUSCULOSA BLANCA + JEANS)
// =========================================================
static void draw_cj(void)
{
    float spd = sqrtf(cjVx * cjVx + cjVz * cjVz);
    float legAng = onGround ? sinf(walkCycle) * (spd * 0.085f) : 0.45f;
    float armAng = onGround ? -legAng * 0.9f : -0.5f;
    float rightArmPitch = armAng;

    if (punchT > 0.0f) rightArmPitch = 1.55f;
    else if (aimT > 0.0f) rightArmPitch = 1.48f + camPitch;

    float sq = crouch ? 0.65f : 1.0f;
    float hipY = cjY + 0.76f * sq;
    float torsoY = cjY + 1.06f * sq;
    float shY = cjY + 1.28f * sq;
    float headY = cjY + 1.52f * sq;
    float sy = sinf(cjYaw), cy = cosf(cjYaw);

    #define JOINT(lx, jy, lz) v3(cjX + (lx)*cy + (lz)*sy, jy, cjZ - (lx)*sy + (lz)*cy)

    // Piernas (Jeans azules) y Zapatillas blancas
    add_limb(JOINT(-0.12f, hipY, 0), v3(0, -0.28f * sq, 0), v3(0.09f, 0.28f * sq, 0.09f),  legAng, cjYaw, 40, 76, 145);
    add_limb(JOINT( 0.12f, hipY, 0), v3(0, -0.28f * sq, 0), v3(0.09f, 0.28f * sq, 0.09f), -legAng, cjYaw, 40, 76, 145);
    add_limb(JOINT(-0.12f, hipY, 0), v3(0, -0.64f * sq, 0.04f), v3(0.095f, 0.08f, 0.14f),  legAng, cjYaw, 235, 235, 240);
    add_limb(JOINT( 0.12f, hipY, 0), v3(0, -0.64f * sq, 0.04f), v3(0.095f, 0.08f, 0.14f), -legAng, cjYaw, 235, 235, 240);

    // Cinturon y Torso (Musculosa blanca + hombros piel)
    add_limb(JOINT(0, hipY, 0), v3(0, 0.04f, 0), v3(0.22f, 0.06f, 0.12f), 0, cjYaw, 30, 30, 35);
    add_limb(JOINT(0, torsoY, 0), v3(0, 0.02f, 0), v3(0.22f, 0.24f * sq, 0.12f), 0, cjYaw, 242, 242, 246);

    // Cabeza, pelo corto y lentes oscuros de CJ
    add_limb(JOINT(0, headY, 0), v3(0, 0.0f, 0), v3(0.14f, 0.15f, 0.14f), 0, cjYaw, 140, 86, 54);
    add_limb(JOINT(0, headY, 0), v3(0, 0.12f, -0.01f), v3(0.145f, 0.055f, 0.145f), 0, cjYaw, 24, 20, 18);
    add_limb(JOINT(0, headY, 0), v3(0, 0.03f, 0.13f), v3(0.11f, 0.035f, 0.03f), 0, cjYaw, 18, 18, 22);

    // Brazos (piel marron oscuro) + Pistola 9mm cuando apunta/dispara
    add_limb(JOINT(-0.29f, shY, 0), v3(0, -0.24f * sq, 0), v3(0.075f, 0.24f * sq, 0.075f), -armAng, cjYaw, 132, 80, 50);
    add_limb(JOINT( 0.29f, shY, 0), v3(0, -0.24f * sq, 0), v3(0.075f, 0.24f * sq, 0.075f), rightArmPitch, cjYaw, 132, 80, 50);
    if (aimT > 0.0f) {
        add_limb(JOINT(0.29f, shY, 0), v3(0, -0.52f * sq, 0.08f), v3(0.04f, 0.05f, 0.12f), rightArmPitch, cjYaw, 40, 42, 46);
    }
    #undef JOINT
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
            if (t1 > t2) { float t = t1; t1 = t2; t2 = t; }
            if (t1 > tmin) tmin = t1;
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) return -1.0f;
        }
    }
    return (tmin > 0.0f) ? tmin : -1.0f;
}

static void spawn_sparks(float x, float y, float z, int n)
{
    for (int i = 0; i < MAX_PARTS && n > 0; i++) {
        if (parts[i].life <= 0.0f) {
            parts[i] = (Part){x, y, z, ((rand() % 200) - 100) * 0.06f, (rand() % 80) * 0.07f + 1.5f,
                              ((rand() % 200) - 100) * 0.06f, 0.35f, 255, 210, 60};
            n--;
        }
    }
}

static void collide_cj(float h)
{
    for (int i = 0; i < NBOX; i++) {
        const Box *b = &boxes[i];
        float top = b->y0 + b->h;
        if (cjY >= top - STEP_H || (cjY + h) <= b->y0) continue;
        float minx = b->x - b->sx - PR, maxx = b->x + b->sx + PR;
        float minz = b->z - b->sz - PR, maxz = b->z + b->sz + PR;
        if (cjX > minx && cjX < maxx && cjZ > minz && cjZ < maxz) {
            float dl = cjX - minx, dr = maxx - cjX, dd = cjZ - minz, du = maxz - cjZ;
            float m = dl;
            int k = 0;
            if (dr < m) { m = dr; k = 1; }
            if (dd < m) { m = dd; k = 2; }
            if (du < m) { k = 3; }
            if (k == 0) { cjX = minx; cjVx = 0; }
            else if (k == 1) { cjX = maxx; cjVx = 0; }
            else if (k == 2) { cjZ = minz; cjVz = 0; }
            else { cjZ = maxz; cjVz = 0; }
        }
    }
}

static float ground_at(int *padType)
{
    float g = 0.0f;
    *padType = B_SOLID;
    for (int i = 0; i < NBOX; i++) {
        const Box *b = &boxes[i];
        float top = b->y0 + b->h;
        if (fabsf(cjX - b->x) <= b->sx + PR && fabsf(cjZ - b->z) <= b->sz + PR &&
            cjY >= top - STEP_H && top > g) {
            g = top;
            *padType = b->type;
        }
    }
    return g;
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

    if (jp & PAD_START) {
        cjX = 0; cjY = 0; cjZ = -14.0f; cjVx = cjVy = cjVz = 0; hp = 100.0f;
    }
    if (jp & PAD_SELECT) gravIdx = (gravIdx + 1) % 3;
    if (jp & PAD_SQUARE) crouch = !crouch;
    if ((jp & PAD_CIRCLE) && punchT <= 0.0f) punchT = 0.22f;

    int aiming = (btn & PAD_L2) != 0;
    if (aiming || (btn & PAD_R1)) aimT = 0.45f;

    camYaw += rx * 2.5f * DT;
    camPitch += ry * 1.9f * DT;
    if (camPitch > 0.7f) camPitch = 0.7f;
    if (camPitch < -1.1f) camPitch = -1.1f;

    int moving = (fabsf(lx) > 0.05f || fabsf(ly) > 0.05f);
    int sprint = (btn & PAD_L1) && !crouch && !aiming && moving && stam > 2.0f;
    if (sprint) stam -= 24.0f * DT;
    else stam += 18.0f * DT;
    if (stam < 0) stam = 0;
    if (stam > 100) stam = 100;

    float spd = crouch ? 3.5f : (sprint ? 10.5f : 6.4f);
    float sy = sinf(camYaw), cy = cosf(camYaw);
    float tx = (sy * ly + cy * lx) * spd;
    float tz = (cy * ly - sy * lx) * spd;
    cjVx += (tx - cjVx) * 11.0f * DT;
    cjVz += (tz - cjVz) * 11.0f * DT;

    // Orientar a CJ hacia donde camina (o hacia la mira si apunta)
    if (aimT > 0.0f) {
        cjYaw = camYaw;
    } else if (moving) {
        float targetYaw = atan2f(tx, tz);
        float diff = targetYaw - cjYaw;
        while (diff > 3.14159f) diff -= 6.28318f;
        while (diff < -3.14159f) diff += 6.28318f;
        cjYaw += diff * 12.0f * DT;
    }

    cjX += cjVx * DT;
    cjZ += cjVz * DT;
    if (cjX > ARENA - PR) cjX = ARENA - PR;
    if (cjX < -ARENA + PR) cjX = -ARENA + PR;
    if (cjZ > ARENA - PR) cjZ = ARENA - PR;
    if (cjZ < -ARENA + PR) cjZ = -ARENA + PR;
    collide_cj(crouch ? 1.15f : 1.75f);

    int padT = B_SOLID;
    float g = ground_at(&padT);
    if (cjY < g && cjY >= g - STEP_H && cjVy <= 0.0f) cjY = g;
    onGround = (cjY <= g + 0.02f) && (cjVy <= 0.0f);
    if ((btn & PAD_CROSS) && onGround) cjVy = jumps[gravIdx];

    cjVy -= gravs[gravIdx] * DT;
    cjY += cjVy * DT;
    if (cjY < g) {
        if (cjVy < -13.0f) hp -= (-cjVy - 13.0f) * 5.0f;
        cjY = g; cjVy = 0.0f; onGround = 1;
    }
    if (onGround && padT == B_JUMP) cjVy = jumps[gravIdx] * 1.9f;
    if (onGround && padT == B_HEAL && hp < 100.0f) hp += 20.0f * DT;
    if (hp > 100.0f) hp = 100.0f;
    if (hp <= 0.0f) { cjX = 0; cjY = 0; cjZ = -14.0f; hp = 100.0f; }

    float hSpd = sqrtf(cjVx * cjVx + cjVz * cjVz);
    if (onGround && hSpd > 0.4f) walkCycle += hSpd * 2.1f * DT;

    // Camara GTA en 3a persona con colision contra paredes
    sinCY = sinf(camYaw); cosCY = cosf(camYaw);
    sinCP = sinf(camPitch); cosCP = cosf(camPitch);
    V3 dir = v3(sinCY * cosCP, sinCP, cosCY * cosCP);
    V3 right = v3(cosCY, 0.0f, -sinCY);
    float pivY = cjY + (crouch ? 1.05f : 1.48f);
    float dist = aiming ? 2.1f : 4.2f;
    float side = aiming ? 0.52f : 0.25f;
    V3 piv = v3(cjX + right.x * side, pivY, cjZ + right.z * side);
    V3 back = v3(-dir.x, -dir.y, -dir.z);
    for (int i = 0; i < NBOX; i++) {
        const Box *b = &boxes[i];
        float t = ray_box(piv, back, b->x - b->sx, b->x + b->sx, b->y0, b->y0 + b->h, b->z - b->sz, b->z + b->sz);
        if (t > 0.0f && t < dist) dist = t - 0.35f;
    }
    if (dist < 0.8f) dist = 0.8f;
    camX = piv.x + back.x * dist;
    camY = piv.y + back.y * dist;
    camZ = piv.z + back.z * dist;
    if (camY < 0.45f) camY = 0.45f;

    if (fireCd > 0.0f) fireCd -= DT;
    if (punchT > 0.0f) punchT -= DT;
    if (aimT > 0.0f) aimT -= DT;
    if (trT > 0.0f) trT -= DT;
    else tracerOn = 0;

    if ((btn & PAD_R1) && fireCd <= 0.0f) {
        fireCd = 0.20f;
        float best = 75.0f;
        V3 ro = v3(camX, camY, camZ);
        if (dir.y < -1e-4f) {
            float tf = -ro.y / dir.y;
            if (tf > 0.0f && tf < best) best = tf;
        }
        for (int i = 0; i < NBOX; i++) {
            const Box *b = &boxes[i];
            float t = ray_box(ro, dir, b->x - b->sx, b->x + b->sx, b->y0, b->y0 + b->h, b->z - b->sz, b->z + b->sz);
            if (t > 0.0f && t < best) best = t;
        }
        trA = v3(cjX + right.x * 0.28f + sinf(cjYaw) * 0.55f, cjY + 1.25f, cjZ + right.z * 0.28f + cosf(cjYaw) * 0.55f);
        trB = v3(ro.x + dir.x * best, ro.y + dir.y * best, ro.z + dir.z * best);
        tracerOn = 1; trT = 0.08f;
        spawn_sparks(trB.x, trB.y, trB.z, 8);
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

static void render(void)
{
    // Piso estilo calle de Grove Street (asfalto central + pasto a los costados)
    float tile = 8.0f;
    int n = (int)(2 * ARENA / tile);
    for (int i = 0; i < n; i++) {
        float x0 = -ARENA + i * tile;
        for (int j = 0; j < n; j++) {
            float z0 = -ARENA + j * tile;
            V3 q[4] = { v3(x0, 0, z0), v3(x0 + tile, 0, z0), v3(x0 + tile, 0, z0 + tile), v3(x0, 0, z0 + tile) };
            if (fabsf(x0 + tile * 0.5f) < 9.0f) {
                draw_poly(q, 1.0f, 52, 56, 62); // asfalto
                if ((j & 1) && fabsf(x0 + tile * 0.5f) < 4.5f) {
                    V3 ln[4] = { v3(-0.3f, 0.02f, z0 + 1), v3(0.3f, 0.02f, z0 + 1), v3(0.3f, 0.02f, z0 + 5), v3(-0.3f, 0.02f, z0 + 5) };
                    draw_poly(ln, 1.0f, 225, 225, 225); // linea blanca de calle
                }
            } else {
                draw_poly(q, ((i + j) & 1) ? 1.0f : 0.9f, 45, 130, 50); // pasto
            }
        }
    }

    // Bloques del mapa + CJ articulado ordenados 3D
    nfaces = 0;
    for (int i = 0; i < NBOX; i++) {
        const Box *b = &boxes[i];
        add_aabb(b->x, b->y0, b->z, b->sx, b->sz, b->y0 + b->h, b->r, b->g, b->b, b->y0 > 0.05f);
    }
    draw_cj();

    qsort(faces, nfaces, sizeof(Face), cmp_faces);
    for (int i = 0; i < nfaces; i++)
        draw_poly(faces[i].v, faces[i].shade, faces[i].r, faces[i].g, faces[i].b);

    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;
    if (tracerOn) {
        V3 ca = to_cam(trA), cb = to_cam(trB);
        if (ca.z >= NEAR_Z && cb.z >= NEAR_Z) {
            gsKit_prim_line(gs, hw + (ca.x / ca.z) * focal, hh - (ca.y / ca.z) * focal,
                            hw + (cb.x / cb.z) * focal, hh - (cb.y / cb.z) * focal, 0, col(255, 230, 90));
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

    // Mira central
    u64 ch = (aimT > 0.0f) ? col(255, 60, 50) : col(255, 255, 255);
    gsKit_prim_line(gs, hw - 6, hh, hw + 6, hh, 0, ch);
    gsKit_prim_line(gs, hw, hh - 6, hw, hh + 6, 0, ch);

    // HUD estilo GTA San Andreas arriba a la derecha (Vida, Estamina y Gravedad)
    gsKit_prim_sprite(gs, gs->Width - 184, 28, gs->Width - 36, 40, 0, col(20, 20, 20));
    gsKit_prim_sprite(gs, gs->Width - 182, 30, gs->Width - 182 + 1.44f * hp, 38, 0, col(200, 35, 35));
    gsKit_prim_sprite(gs, gs->Width - 184, 46, gs->Width - 36, 56, 0, col(20, 20, 20));
    gsKit_prim_sprite(gs, gs->Width - 182, 48, gs->Width - 182 + 1.44f * stam, 54, 0, col(70, 195, 240));
    for (int i = 0; i < 3; i++)
        gsKit_prim_sprite(gs, gs->Width - 182 + i * 20, 62, gs->Width - 168 + i * 20, 70, 0,
                          (i <= gravIdx) ? col(65, 220, 95) : col(40, 50, 40));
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
    u64 sky = col(SKY_R, SKY_G, SKY_B);

    while (1) {
        update();
        gsKit_clear(gs, sky);
        render();
        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }
    return 0;
}
// FIN DEL ARCHIVO
