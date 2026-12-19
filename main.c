// FPS PS2 - Version 3 MEJORADA (gsKit + libpad). Sin assets: todo es codigo.
// Compatible 100% con PS2 fisica (uLaunchELF + ps2sdk).
// Controles:
//   Stick Izq = moverse | Stick Der = mirar | X = saltar | R1 / Cuadrado = disparar
//   L1 = correr (sprint) | Circulo = agacharse | Triangulo = comer
//   L2 / R2 = bajar / subir gravedad (Luna / Normal / Pesada) | SELECT = reiniciar
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <libpad.h>
#include <math.h>
#include <stdlib.h>

#define NEAR_Z      0.2f
#define EYE_STAND   1.7f
#define EYE_CROUCH  0.95f
#define ARENA       40.0f
#define JUMP_BASE   7.6f
#define MAX_SPD     6.2f
#define SPRINT_SPD  10.2f
#define CROUCH_SPD  3.6f
#define DT          (1.0f / 60.0f)
#define FOG_FAR     72.0f
#define PR          0.4f
#define STEP_H      0.35f
#define TILE        8.0f

#define MAX_FACES   1024
#define MAX_CRATES  4
#define MAX_DRONES  4
#define MAX_PARTS   64

#define SKY_R 36
#define SKY_G 66
#define SKY_B 124

static char padBuf[256] __attribute__((aligned(64)));

typedef struct { float x, y, z; } V3;

enum {
    BOX_SOLID = 0,
    BOX_JUMPPAD,
    BOX_HEAL,
    BOX_LAVA
};

typedef struct {
    float x, y0, z, s, h;
    unsigned char r, g, b;
    int type;
} Box;

typedef struct {
    float x, y, z, s, h;
    float vx, vy, vz;
    unsigned char r, g, b;
} Crate;

typedef struct {
    float x, y, z, s;
    float baseX, baseY, baseZ;
    float phase, speed, range;
    int hp, active;
    float respawnT, flashT;
} Drone;

typedef struct {
    float x, y, z;
    float vx, vy, vz;
    float life;
    unsigned char r, g, b;
} Particle;

typedef struct {
    V3 v[4];
    float shade;
    float distSq;
    unsigned char r, g, b;
} Face;

static Box boxes[] = {
    // Cajas originales + torre parkour + puente flotante + zonas especiales
    {10.0f,  0.0f,  10.0f, 1.5f, 3.0f, 200,  70,  60, BOX_SOLID},
    {-12.0f, 0.0f,   6.0f, 1.0f, 2.0f, 200,  70,  60, BOX_SOLID},
    {0.0f,   0.0f,  24.0f, 2.0f, 4.0f, 180, 180,  70, BOX_SOLID},
    {-20.0f, 0.0f, -15.0f, 1.5f, 5.0f,  70, 120, 200, BOX_SOLID},
    {18.0f,  0.0f,  -8.0f, 1.0f, 1.0f, 200,  70,  60, BOX_SOLID},
    {25.0f,  0.0f,  20.0f, 3.0f, 6.0f, 150, 100, 200, BOX_SOLID},
    {-28.0f, 0.0f,  18.0f, 2.0f, 2.5f,  90, 200, 150, BOX_SOLID},
    {5.0f,   0.0f, -25.0f, 2.5f, 3.5f, 220, 140,  60, BOX_SOLID},

    // Escalera para subir a plataforma flotante
    {-6.0f,  0.0f,  -2.0f, 1.2f, 0.8f, 160, 160, 170, BOX_SOLID},
    {-3.4f,  0.0f,  -2.0f, 1.2f, 1.6f, 160, 160, 170, BOX_SOLID},
    {-0.8f,  0.0f,  -2.0f, 1.2f, 2.4f, 175, 175, 185, BOX_SOLID},
    {2.5f,   2.4f,  -2.0f, 2.2f, 0.5f, 220, 160,  50, BOX_SOLID}, // Puente flotante

    // Zonas interactivas (Trampolin, Curacion, Lava)
    {14.0f,  0.0f,   2.0f, 1.6f, 0.25f,  30, 210, 240, BOX_JUMPPAD},
    {-16.0f, 0.0f,  -6.0f, 2.0f, 0.18f,  40, 220,  90, BOX_HEAL},
    {-16.0f, 0.0f, -13.0f, 2.5f, 0.15f, 235,  55,  25, BOX_LAVA},
};
#define NBOX ((int)(sizeof(boxes) / sizeof(boxes[0])))

static Crate crates[MAX_CRATES];
static Drone drones[MAX_DRONES];
static Particle parts[MAX_PARTS];
static Face faces[MAX_FACES];
static int nfaces = 0;

static GSGLOBAL *gs;
static float camX = 0.0f, camY = 1.7f, camZ = -12.0f, yaw = 0.0f, pitch = 0.0f;
static float vx = 0.0f, vz = 0.0f, vy = 0.0f, footY = 0.0f;
static float curEyeH = EYE_STAND;
static int crouching = 0;

static float sinY = 0.0f, cosY = 1.0f, sinP = 0.0f, cosP = 1.0f, focal = 320.0f;
static float hp = 100.0f, hunger = 100.0f, stamina = 100.0f;

static const float gravModes[3] = { 8.5f, 22.0f, 36.0f }; // 0=Luna, 1=Normal, 2=Pesada
static const float jumpModes[3] = { 6.0f,  7.8f, 10.2f };
static int gravIdx = 1;

static int kills = 0;
static int padNeedsInit = 0;

// Efectos de disparo y HUD
static float fireCd = 0.0f;
static float recoil = 0.0f;
static float muzzleT = 0.0f;
static float hitmarkT = 0.0f;
static float dmgFlashT = 0.0f;
static float lavaTickT = 0.0f;
static float walkBob = 0.0f;

static int tracerOn = 0;
static V3 tracerA, tracerB;
static float tracerT = 0.0f;

static u64 col(int r, int g, int b)
{
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    return GS_SETREG_RGBAQ(r, g, b, 0x80, 0x00);
}

static V3 v3(float x, float y, float z)
{
    V3 r = {x, y, z};
    return r;
}

static void pad_wait(void)
{
    int s;
    do {
        s = padGetState(0, 0);
    } while (s != PAD_STATE_STABLE && s != PAD_STATE_FINDCTP1 && s != PAD_STATE_DISCONN);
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

static void init_world(void)
{
    // Cajas fisicas empujables y saltables
    crates[0] = (Crate){ 3.5f, 0.0f, -8.0f, 0.65f, 1.3f, 0, 0, 0, 185, 130, 65};
    crates[1] = (Crate){ 6.0f, 0.0f, -5.0f, 0.65f, 1.3f, 0, 0, 0, 185, 130, 65};
    crates[2] = (Crate){-2.5f, 0.0f, -9.0f, 0.65f, 1.3f, 0, 0, 0, 175, 115, 55};
    crates[3] = (Crate){ 8.0f, 0.0f,  4.0f, 0.75f, 1.5f, 0, 0, 0, 195, 140, 70};

    // Drones enemigos moviles
    drones[0] = (Drone){ 0.0f, 2.2f,   6.0f, 0.65f,  0.0f, 2.2f,  6.0f, 0.0f, 1.6f, 6.0f, 3, 1, 0, 0};
    drones[1] = (Drone){-8.0f, 3.0f,  14.0f, 0.70f, -8.0f, 3.0f, 14.0f, 1.5f, 1.9f, 5.5f, 3, 1, 0, 0};
    drones[2] = (Drone){12.0f, 2.5f, -14.0f, 0.65f, 12.0f, 2.5f,-14.0f, 3.1f, 2.1f, 5.0f, 3, 1, 0, 0};
    drones[3] = (Drone){18.0f, 4.2f,   8.0f, 0.75f, 18.0f, 4.2f,  8.0f, 4.4f, 1.4f, 7.0f, 3, 1, 0, 0};

    for (int i = 0; i < MAX_PARTS; i++) parts[i].life = 0.0f;
}

static void respawn(void)
{
    camX = 0.0f; camZ = -12.0f; footY = 0.0f;
    vx = 0.0f; vz = 0.0f; vy = 0.0f;
    yaw = 0.0f; pitch = 0.0f;
    crouching = 0; curEyeH = EYE_STAND;
    hp = 100.0f; hunger = 100.0f; stamina = 100.0f;
    dmgFlashT = 0.0f;
}

static V3 to_cam(V3 p)
{
    float dx = p.x - camX, dy = p.y - camY, dz = p.z - camZ;
    float cx = dx * cosY - dz * sinY;
    float cz = dx * sinY + dz * cosY;
    V3 r;
    r.x = cx;
    r.y = dy * cosP - cz * sinP;
    r.z = dy * sinP + cz * cosP;
    return r;
}

// Recorte Sutherland-Hodgman en los 5 planos del frustum (evita bugs del GS en PS2 real)
static int clip_plane(const V3 *in, int n, V3 *out, int plane, float limX, float limY)
{
    if (n <= 0) return 0;
    int m = 0;
    for (int i = 0; i < n; i++) {
        V3 a = in[i];
        V3 b = in[(i + 1) % n];
        float da = 0.0f, db = 0.0f;

        if (plane == 0)      { da = a.z - NEAR_Z;       db = b.z - NEAR_Z; }
        else if (plane == 1) { da = a.x + a.z * limX;   db = b.x + b.z * limX; }
        else if (plane == 2) { da = a.z * limX - a.x;   db = b.z * limX - b.x; }
        else if (plane == 3) { da = a.y + a.z * limY;   db = b.y + b.z * limY; }
        else                 { da = a.z * limY - a.y;   db = b.z * limY - b.y; }

        int ain = (da >= 0.0f);
        int bin = (db >= 0.0f);
        if (ain && m < 15) out[m++] = a;
        if (ain != bin && m < 15) {
            float denom = da - db;
            float t = (fabsf(denom) > 1e-6f) ? (da / denom) : 0.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            out[m++] = v3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
        }
    }
    return m;
}

static void draw_cam_poly(const V3 *c, int n, float shade, int r, int g, int b, int useFog)
{
    V3 bufA[16], bufB[16];
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;
    float limX = (hw / focal) * 1.05f;
    float limY = (hh / focal) * 1.05f;

    for (int i = 0; i < n; i++) bufA[i] = c[i];
    int m = clip_plane(bufA, n, bufB, 0, limX, limY);
    m = clip_plane(bufB, m, bufA, 1, limX, limY);
    m = clip_plane(bufA, m, bufB, 2, limX, limY);
    m = clip_plane(bufB, m, bufA, 3, limX, limY);
    m = clip_plane(bufA, m, bufB, 4, limX, limY);
    if (m < 3) return;

    float rr = r * shade, gg = g * shade, bl = b * shade;
    int fr, fg, fb;
    if (useFog) {
        float d = 0.0f;
        for (int i = 0; i < m; i++) d += bufB[i].z;
        d /= m;
        float f = 1.0f - d / FOG_FAR;
        if (f < 0.0f) f = 0.0f;
        if (f > 1.0f) f = 1.0f;
        fr = (int)(SKY_R + (rr - SKY_R) * f);
        fg = (int)(SKY_G + (gg - SKY_G) * f);
        fb = (int)(SKY_B + (bl - SKY_B) * f);
    } else {
        fr = (int)rr; fg = (int)gg; fb = (int)bl;
    }

    u64 color = col(fr, fg, fb);
    float sx[16], sy[16];
    for (int i = 0; i < m; i++) {
        sx[i] = hw + (bufB[i].x / bufB[i].z) * focal;
        sy[i] = hh - (bufB[i].y / bufB[i].z) * focal;
    }
    for (int i = 1; i < m - 1; i++)
        gsKit_prim_triangle(gs, sx[0], sy[0], sx[i], sy[i], sx[i + 1], sy[i + 1], 0, color);
}

static void draw_poly(const V3 *w, int n, float shade, int r, int g, int b)
{
    V3 c[4];
    for (int i = 0; i < n; i++) c[i] = to_cam(w[i]);
    draw_cam_poly(c, n, shade, r, g, b, 1);
}

static int cmp_faces(const void *a, const void *b)
{
    float da = ((const Face *)a)->distSq, db = ((const Face *)b)->distSq;
    return (da < db) - (da > db);
}

static void add_face(V3 p0, V3 p1, V3 p2, V3 p3, V3 n, float shade, int r, int g, int b)
{
    if (nfaces >= MAX_FACES) return;
    V3 ctr = {(p0.x + p2.x) * 0.5f, (p0.y + p2.y) * 0.5f, (p0.z + p2.z) * 0.5f};
    float dx = camX - ctr.x, dy = camY - ctr.y, dz = camZ - ctr.z;
    if (dx * n.x + dy * n.y + dz * n.z <= 0.0f) return;

    Face *f = &faces[nfaces++];
    f->v[0] = p0; f->v[1] = p1; f->v[2] = p2; f->v[3] = p3;
    f->shade = shade;
    f->r = (unsigned char)r; f->g = (unsigned char)g; f->b = (unsigned char)b;
    f->distSq = dx * dx + dy * dy + dz * dz;
}

static void add_aabb_faces(float x, float y0, float z, float s, float y1, int r, int g, int b, int drawBottom)
{
    add_face(v3(x - s, y1, z - s), v3(x + s, y1, z - s), v3(x + s, y1, z + s), v3(x - s, y1, z + s), v3(0, 1, 0), 1.0f, r, g, b);
    if (drawBottom)
        add_face(v3(x - s, y0, z + s), v3(x + s, y0, z + s), v3(x + s, y0, z - s), v3(x - s, y0, z - s), v3(0, -1, 0), 0.5f, r, g, b);
    add_face(v3(x + s, y0, z - s), v3(x + s, y0, z + s), v3(x + s, y1, z + s), v3(x + s, y1, z - s), v3(1, 0, 0), 0.65f, r, g, b);
    add_face(v3(x - s, y0, z + s), v3(x - s, y0, z - s), v3(x - s, y1, z - s), v3(x - s, y1, z + s), v3(-1, 0, 0), 0.65f, r, g, b);
    add_face(v3(x + s, y0, z + s), v3(x - s, y0, z + s), v3(x - s, y1, z + s), v3(x + s, y1, z + s), v3(0, 0, 1), 0.8f, r, g, b);
    add_face(v3(x - s, y0, z - s), v3(x + s, y0, z - s), v3(x + s, y1, z - s), v3(x - s, y1, z - s), v3(0, 0, -1), 0.8f, r, g, b);
}

static float dead(float v)
{
    return (fabsf(v) < 0.2f) ? 0.0f : v;
}

static void spawn_sparks(float x, float y, float z, int count, int r, int g, int b)
{
    for (int i = 0; i < MAX_PARTS && count > 0; i++) {
        if (parts[i].life <= 0.0f) {
            parts[i].x = x; parts[i].y = y; parts[i].z = z;
            parts[i].vx = ((rand() % 200) - 100) * 0.07f;
            parts[i].vy = (rand() % 100) * 0.08f + 1.5f;
            parts[i].vz = ((rand() % 200) - 100) * 0.07f;
            parts[i].life = 0.35f + (rand() % 25) * 0.01f;
            parts[i].r = (unsigned char)r;
            parts[i].g = (unsigned char)g;
            parts[i].b = (unsigned char)b;
            count--;
        }
    }
}

static float ray_box(V3 orig, V3 dir, float minx, float maxx, float miny, float maxy, float minz, float maxz)
{
    float tmin = 0.0f, tmax = 90.0f;

    if (fabsf(dir.x) < 1e-6f) { if (orig.x < minx || orig.x > maxx) return -1.0f; }
    else {
        float inv = 1.0f / dir.x;
        float t1 = (minx - orig.x) * inv, t2 = (maxx - orig.x) * inv;
        if (t1 > t2) { float t = t1; t1 = t2; t2 = t; }
        if (t1 > tmin) tmin = t1;
        if (t2 < tmax) tmax = t2;
        if (tmin > tmax) return -1.0f;
    }

    if (fabsf(dir.y) < 1e-6f) { if (orig.y < miny || orig.y > maxy) return -1.0f; }
    else {
        float inv = 1.0f / dir.y;
        float t1 = (miny - orig.y) * inv, t2 = (maxy - orig.y) * inv;
        if (t1 > t2) { float t = t1; t1 = t2; t2 = t; }
        if (t1 > tmin) tmin = t1;
        if (t2 < tmax) tmax = t2;
        if (tmin > tmax) return -1.0f;
    }

    if (fabsf(dir.z) < 1e-6f) { if (orig.z < minz || orig.z > maxz) return -1.0f; }
    else {
        float inv = 1.0f / dir.z;
        float t1 = (minz - orig.z) * inv, t2 = (maxz - orig.z) * inv;
        if (t1 > t2) { float t = t1; t1 = t2; t2 = t; }
        if (t1 > tmin) tmin = t1;
        if (t2 < tmax) tmax = t2;
        if (tmin > tmax) return -1.0f;
    }

    return (tmin > 0.0f) ? tmin : -1.0f;
}

static void shoot(void)
{
    fireCd = 0.18f;
    recoil = 0.09f;
    muzzleT = 0.05f;

    V3 orig = v3(camX, camY, camZ);
    V3 dir  = v3(sinY * cosP, sinP, cosY * cosP);

    float bestT = 80.0f;
    int hitKind = 0; // 0=nada/piso, 1=caja, 2=crate, 3=drone
    int hitIdx = -1;

    if (dir.y < -1e-4f) {
        float tf = -orig.y / dir.y;
        if (tf > 0.0f && tf < bestT) bestT = tf;
    }

    for (int i = 0; i < NBOX; i++) {
        const Box *b = &boxes[i];
        float t = ray_box(orig, dir, b->x - b->s, b->x + b->s, b->y0, b->y0 + b->h, b->z - b->s, b->z + b->s);
        if (t > 0.0f && t < bestT) { bestT = t; hitKind = 1; hitIdx = i; }
    }

    for (int i = 0; i < MAX_CRATES; i++) {
        Crate *c = &crates[i];
        float t = ray_box(orig, dir, c->x - c->s, c->x + c->s, c->y, c->y + c->h, c->z - c->s, c->z + c->s);
        if (t > 0.0f && t < bestT) { bestT = t; hitKind = 2; hitIdx = i; }
    }

    for (int i = 0; i < MAX_DRONES; i++) {
        Drone *d = &drones[i];
        if (!d->active) continue;
        float t = ray_box(orig, dir, d->x - d->s, d->x + d->s, d->y - d->s, d->y + d->s, d->z - d->s, d->z + d->s);
        if (t > 0.0f && t < bestT) { bestT = t; hitKind = 3; hitIdx = i; }
    }

    V3 hitP = v3(orig.x + dir.x * bestT, orig.y + dir.y * bestT, orig.z + dir.z * bestT);

    // Origen visual del trazador en el canon del arma en mundo
    V3 rightW = v3(cosY, 0.0f, -sinY);
    tracerA = v3(camX + dir.x * 0.65f + rightW.x * 0.22f,
                 camY + dir.y * 0.65f - 0.16f,
                 camZ + dir.z * 0.65f + rightW.z * 0.22f);
    tracerB = hitP;
    tracerOn = 1;
    tracerT = 0.07f;

    if (hitKind == 1) {
        spawn_sparks(hitP.x, hitP.y, hitP.z, 6, 255, 210, 80);
    } else if (hitKind == 2 && hitIdx >= 0) {
        Crate *c = &crates[hitIdx];
        c->vx += dir.x * 9.0f;
        c->vz += dir.z * 9.0f;
        c->vy += 2.8f;
        hitmarkT = 0.12f;
        spawn_sparks(hitP.x, hitP.y, hitP.z, 8, 255, 190, 80);
    } else if (hitKind == 3 && hitIdx >= 0) {
        Drone *d = &drones[hitIdx];
        d->hp--;
        d->flashT = 0.12f;
        hitmarkT = 0.14f;
        if (d->hp <= 0) {
            d->active = 0;
            d->respawnT = 3.0f;
            kills++;
            spawn_sparks(d->x, d->y, d->z, 18, 255, 80, 30);
        } else {
            spawn_sparks(hitP.x, hitP.y, hitP.z, 8, 255, 240, 120);
        }
    }
}

static int can_stand(void)
{
    float topH = footY + EYE_STAND + 0.15f;
    float lowH = footY + EYE_CROUCH + 0.15f;
    for (int i = 0; i < NBOX; i++) {
        const Box *b = &boxes[i];
        if (fabsf(camX - b->x) < b->s + PR && fabsf(camZ - b->z) < b->s + PR) {
            if (b->y0 < topH && (b->y0 + b->h) > lowH) return 0;
        }
    }
    return 1;
}

static void collide_player(float pHeight)
{
    for (int i = 0; i < NBOX; i++) {
        const Box *b = &boxes[i];
        float top = b->y0 + b->h;
        if (footY >= top - STEP_H || (footY + pHeight) <= b->y0) continue;
        float minx = b->x - b->s - PR, maxx = b->x + b->s + PR;
        float minz = b->z - b->s - PR, maxz = b->z + b->s + PR;
        if (camX > minx && camX < maxx && camZ > minz && camZ < maxz) {
            float dl = camX - minx, dr = maxx - camX, dd = camZ - minz, du = maxz - camZ;
            float m = dl; int k = 0;
            if (dr < m) { m = dr; k = 1; }
            if (dd < m) { m = dd; k = 2; }
            if (du < m) { k = 3; }
            if (k == 0) { camX = minx; vx = 0; }
            else if (k == 1) { camX = maxx; vx = 0; }
            else if (k == 2) { camZ = minz; vz = 0; }
            else { camZ = maxz; vz = 0; }
        }
    }

    for (int i = 0; i < MAX_CRATES; i++) {
        Crate *c = &crates[i];
        float top = c->y + c->h;
        if (footY >= top - STEP_H || (footY + pHeight) <= c->y) continue;
        float minx = c->x - c->s - PR, maxx = c->x + c->s + PR;
        float minz = c->z - c->s - PR, maxz = c->z + c->s + PR;
        if (camX > minx && camX < maxx && camZ > minz && camZ < maxz) {
            c->vx += vx * 0.55f;
            c->vz += vz * 0.55f;
            float dl = camX - minx, dr = maxx - camX, dd = camZ - minz, du = maxz - camZ;
            float m = dl; int k = 0;
            if (dr < m) { m = dr; k = 1; }
            if (dd < m) { m = dd; k = 2; }
            if (du < m) { k = 3; }
            if (k == 0) { camX = minx; vx *= 0.3f; }
            else if (k == 1) { camX = maxx; vx *= 0.3f; }
            else if (k == 2) { camZ = minz; vz *= 0.3f; }
            else { camZ = maxz; vz *= 0.3f; }
        }
    }
}

static float ground_at(int *onPadType)
{
    float g = 0.0f;
    *onPadType = BOX_SOLID;

    for (int i = 0; i < NBOX; i++) {
        const Box *b = &boxes[i];
        float top = b->y0 + b->h;
        if (fabsf(camX - b->x) <= b->s + PR && fabsf(camZ - b->z) <= b->s + PR &&
            footY >= top - STEP_H && top > g) {
            g = top;
            *onPadType = b->type;
        }
    }

    for (int i = 0; i < MAX_CRATES; i++) {
        const Crate *c = &crates[i];
        float top = c->y + c->h;
        if (fabsf(camX - c->x) <= c->s + PR && fabsf(camZ - c->z) <= c->s + PR &&
            footY >= top - STEP_H && top > g) {
            g = top;
            *onPadType = BOX_SOLID;
        }
    }
    return g;
}

static void update_crates_and_drones(float gAccel)
{
    for (int i = 0; i < MAX_CRATES; i++) {
        Crate *c = &crates[i];
        c->vx *= 0.88f;
        c->vz *= 0.88f;
        c->vy -= gAccel * DT;
        c->x += c->vx * DT;
        c->z += c->vz * DT;
        c->y += c->vy * DT;

        if (c->x > ARENA - c->s)  { c->x = ARENA - c->s;  c->vx = -c->vx * 0.4f; }
        if (c->x < -ARENA + c->s) { c->x = -ARENA + c->s; c->vx = -c->vx * 0.4f; }
        if (c->z > ARENA - c->s)  { c->z = ARENA - c->s;  c->vz = -c->vz * 0.4f; }
        if (c->z < -ARENA + c->s) { c->z = -ARENA + c->s; c->vz = -c->vz * 0.4f; }

        // Colision simple de crate con cajas estaticas
        for (int j = 0; j < NBOX; j++) {
            const Box *b = &boxes[j];
            float bTop = b->y0 + b->h;
            if (c->y < bTop && (c->y + c->h) > b->y0) {
                float sx = b->s + c->s, sz = b->s + c->s;
                float dx = c->x - b->x, dz = c->z - b->z;
                if (fabsf(dx) < sx && fabsf(dz) < sz) {
                    if (c->y >= bTop - 0.35f && c->vy <= 0.0f) {
                        c->y = bTop;
                        c->vy = 0.0f;
                    } else if ((sx - fabsf(dx)) < (sz - fabsf(dz))) {
                        c->x = (dx >= 0) ? (b->x + sx) : (b->x - sx);
                        c->vx = -c->vx * 0.3f;
                    } else {
                        c->z = (dz >= 0) ? (b->z + sz) : (b->z - sz);
                        c->vz = -c->vz * 0.3f;
                    }
                }
            }
        }
        if (c->y < 0.0f) { c->y = 0.0f; c->vy = 0.0f; }
    }

    for (int i = 0; i < MAX_DRONES; i++) {
        Drone *d = &drones[i];
        if (!d->active) {
            d->respawnT -= DT;
            if (d->respawnT <= 0.0f) { d->active = 1; d->hp = 3; }
            continue;
        }
        d->phase += d->speed * DT;
        d->x = d->baseX + sinf(d->phase) * d->range;
        d->y = d->baseY + sinf(d->phase * 1.7f) * 0.45f;
        if (d->flashT > 0.0f) d->flashT -= DT;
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

static void update(void)
{
    static u32 prevBtn = 0;
    struct padButtonStatus pad;
    float lx = 0.0f, ly = 0.0f, rx = 0.0f, ry = 0.0f;
    int jump = 0, eat = 0, fire = 0, sprint = 0;

    int padState = padGetState(0, 0);
    if (padState == PAD_STATE_DISCONN) {
        padNeedsInit = 1;
    } else if (padState == PAD_STATE_STABLE || padState == PAD_STATE_FINDCTP1) {
        if (padNeedsInit) {
            padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
            padNeedsInit = 0;
        }
        if (padRead(0, 0, &pad) != 0) {
            u32 btn = 0xffff ^ pad.btns;
            lx = dead((pad.ljoy_h - 128) / 128.0f);
            ly = dead((128 - pad.ljoy_v) / 128.0f);
            rx = dead((pad.rjoy_h - 128) / 128.0f);
            ry = dead((128 - pad.rjoy_v) / 128.0f);

            jump   = (btn & PAD_CROSS) != 0;
            sprint = (btn & PAD_L1) != 0;
            fire   = (btn & (PAD_R1 | PAD_SQUARE)) != 0;
            eat    = (btn & PAD_TRIANGLE) && !(prevBtn & PAD_TRIANGLE);

            if ((btn & PAD_CIRCLE) && !(prevBtn & PAD_CIRCLE)) {
                if (!crouching) crouching = 1;
                else if (can_stand()) crouching = 0;
            }
            if ((btn & PAD_L2) && !(prevBtn & PAD_L2) && gravIdx > 0) gravIdx--;
            if ((btn & PAD_R2) && !(prevBtn & PAD_R2) && gravIdx < 2) gravIdx++;
            if ((btn & PAD_SELECT) && !(prevBtn & PAD_SELECT)) respawn();

            prevBtn = btn;
        }
    }

    yaw += rx * 2.6f * DT;
    pitch += ry * 2.1f * DT;
    if (pitch > 1.4f) pitch = 1.4f;
    if (pitch < -1.4f) pitch = -1.4f;

    // Estamina y velocidad
    int moving = (fabsf(lx) > 0.05f || fabsf(ly) > 0.05f);
    int canSprint = sprint && !crouching && moving && stamina > 2.0f;
    if (canSprint) stamina -= 26.0f * DT;
    else stamina += 18.0f * DT;
    if (stamina < 0.0f) stamina = 0.0f;
    if (stamina > 100.0f) stamina = 100.0f;

    float spd = crouching ? CROUCH_SPD : (canSprint ? SPRINT_SPD : MAX_SPD);
    float sy = sinf(yaw), cy = cosf(yaw);
    float tx = (sy * ly + cy * lx) * spd;
    float tz = (cy * ly - sy * lx) * spd;
    float k = 11.0f * DT;
    vx += (tx - vx) * k;
    vz += (tz - vz) * k;

    float targetEye = crouching ? EYE_CROUCH : EYE_STAND;
    curEyeH += (targetEye - curEyeH) * 12.0f * DT;

    camX += vx * DT;
    camZ += vz * DT;
    if (camX > ARENA - PR) camX = ARENA - PR;
    if (camX < -ARENA + PR) camX = -ARENA + PR;
    if (camZ > ARENA - PR) camZ = ARENA - PR;
    if (camZ < -ARENA + PR) camZ = -ARENA + PR;
    collide_player(curEyeH + 0.15f);

    int padType = BOX_SOLID;
    float g = ground_at(&padType);
    if (footY < g && footY >= g - STEP_H && vy <= 0.0f) footY = g;

    int onGround = (footY <= g + 0.02f) && (vy <= 0.0f);
    if (jump && onGround) vy = jumpModes[gravIdx];

    float gAccel = gravModes[gravIdx];
    vy -= gAccel * DT;
    footY += vy * DT;

    if (footY < g) {
        if (vy < -12.5f) {
            hp -= (-vy - 12.5f) * 5.5f;
            dmgFlashT = 0.25f;
        }
        footY = g;
        vy = 0.0f;
        onGround = 1;
    }

    // Zonas especiales
    if (onGround && footY <= g + 0.05f) {
        if (padType == BOX_JUMPPAD) {
            vy = jumpModes[gravIdx] * 1.95f;
        } else if (padType == BOX_HEAL && hp < 100.0f) {
            hp += 22.0f * DT;
        } else if (padType == BOX_LAVA) {
            lavaTickT -= DT;
            if (lavaTickT <= 0.0f) {
                hp -= 12.0f;
                dmgFlashT = 0.2f;
                lavaTickT = 0.35f;
            }
        }
    }

    camY = footY + curEyeH;

    // Balanceo de arma y temporizadores
    float horizSpd = sqrtf(vx * vx + vz * vz);
    if (onGround && horizSpd > 0.4f) walkBob += DT * horizSpd * 1.7f;

    if (fireCd > 0.0f) fireCd -= DT;
    if (recoil > 0.0f) recoil -= 0.45f * DT;
    if (recoil < 0.0f) recoil = 0.0f;
    if (muzzleT > 0.0f) muzzleT -= DT;
    if (hitmarkT > 0.0f) hitmarkT -= DT;
    if (dmgFlashT > 0.0f) dmgFlashT -= DT;
    if (tracerT > 0.0f) tracerT -= DT; else tracerOn = 0;

    sinY = sinf(yaw); cosY = cosf(yaw);
    sinP = sinf(pitch); cosP = cosf(pitch);

    if (fire && fireCd <= 0.0f) shoot();

    update_crates_and_drones(gAccel);

    // Supervivencia (hambre + curacion)
    hunger -= (100.0f / 180.0f) * DT;
    if (eat) hunger += 30.0f;
    if (hunger > 100.0f) hunger = 100.0f;
    if (hunger <= 0.0f) { hunger = 0.0f; hp -= 2.0f * DT; }
    else if (hunger > 50.0f && hp < 100.0f) hp += 1.0f * DT;
    if (hp > 100.0f) hp = 100.0f;
    if (hp <= 0.0f) respawn();
}

static void draw_cam_box(float cx, float cy, float cz, float sx, float sy, float sz, int r, int g, int b)
{
    V3 q[4];
    float x0 = cx - sx, x1 = cx + sx;
    float y0 = cy - sy, y1 = cy + sy;
    float z0 = cz - sz, z1 = cz + sz;

    // Arriba, izquierda, frente (suficiente para viewmodel en mano derecha)
    q[0] = v3(x0, y1, z0); q[1] = v3(x1, y1, z0); q[2] = v3(x1, y1, z1); q[3] = v3(x0, y1, z1);
    draw_cam_poly(q, 4, 1.0f, r, g, b, 0);
    q[0] = v3(x0, y0, z1); q[1] = v3(x0, y0, z0); q[2] = v3(x0, y1, z0); q[3] = v3(x0, y1, z1);
    draw_cam_poly(q, 4, 0.72f, r, g, b, 0);
    q[0] = v3(x0, y0, z0); q[1] = v3(x1, y0, z0); q[2] = v3(x1, y1, z0); q[3] = v3(x0, y1, z0);
    draw_cam_poly(q, 4, 0.85f, r, g, b, 0);
}

static void draw_weapon(void)
{
    float bx = 0.25f + cosf(walkBob * 0.5f) * 0.012f;
    float by = -0.22f + sinf(walkBob) * 0.014f;
    float bz = 0.54f - recoil;

    // Canon, cuerpo y nucleo energetico
    draw_cam_box(bx, by + 0.02f, bz + 0.22f, 0.025f, 0.025f, 0.14f, 95, 105, 120);
    draw_cam_box(bx, by,         bz,         0.045f, 0.055f, 0.18f, 55,  62,  74);
    draw_cam_box(bx, by + 0.045f,bz + 0.02f, 0.022f, 0.018f, 0.12f, 255, 160, 40);

    if (muzzleT > 0.0f) {
        V3 f[3];
        f[0] = v3(bx - 0.05f, by + 0.02f, bz + 0.37f);
        f[1] = v3(bx + 0.05f, by + 0.02f, bz + 0.37f);
        f[2] = v3(bx,         by + 0.11f, bz + 0.37f);
        draw_cam_poly(f, 3, 1.0f, 255, 235, 90, 0);
    }
}

static void bar(float x, float y, float w, float h, float frac, int r, int g, int b)
{
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    gsKit_prim_sprite(gs, x - 2, y - 2, x + w + 2, y + h + 2, 0, col(18, 20, 24));
    if (frac > 0.0f)
        gsKit_prim_sprite(gs, x, y, x + w * frac, y + h, 0, col(r, g, b));
}

static void render(void)
{
    // 1) Piso en cuadros con frustum clipping seguro
    int n = (int)(2 * ARENA / TILE);
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < n; j++) {
            float x0 = -ARENA + i * TILE, z0 = -ARENA + j * TILE;
            V3 q[4];
            q[0] = v3(x0, 0, z0);
            q[1] = v3(x0 + TILE, 0, z0);
            q[2] = v3(x0 + TILE, 0, z0 + TILE);
            q[3] = v3(x0, 0, z0 + TILE);
            if ((i + j) & 1) draw_poly(q, 4, 1.0f, 40, 140, 50);
            else draw_poly(q, 4, 1.0f, 30, 110, 40);
        }
    }

    // 2) Geometria 3D ordenada (cajas, crates, drones)
    nfaces = 0;
    for (int i = 0; i < NBOX; i++) {
        const Box *b = &boxes[i];
        add_aabb_faces(b->x, b->y0, b->z, b->s, b->y0 + b->h, b->r, b->g, b->b, b->y0 > 0.05f);
    }
    for (int i = 0; i < MAX_CRATES; i++) {
        const Crate *c = &crates[i];
        add_aabb_faces(c->x, c->y, c->z, c->s, c->y + c->h, c->r, c->g, c->b, c->y > 0.05f);
    }
    for (int i = 0; i < MAX_DRONES; i++) {
        const Drone *d = &drones[i];
        if (!d->active) continue;
        int r = (d->flashT > 0.0f) ? 255 : 230;
        int g = (d->flashT > 0.0f) ? 255 : 45;
        int b = (d->flashT > 0.0f) ? 255 : 45;
        add_aabb_faces(d->x, d->y - d->s, d->z, d->s, d->y + d->s, r, g, b, 1);
    }

    qsort(faces, nfaces, sizeof(Face), cmp_faces);
    for (int i = 0; i < nfaces; i++)
        draw_poly(faces[i].v, 4, faces[i].shade, faces[i].r, faces[i].g, faces[i].b);

    // 3) Trazador laser y particulas 3D proyectadas
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;
    if (tracerOn) {
        V3 ca = to_cam(tracerA), cb = to_cam(tracerB);
        if (ca.z >= NEAR_Z && cb.z >= NEAR_Z) {
            float ax = hw + (ca.x / ca.z) * focal, ay = hh - (ca.y / ca.z) * focal;
            float bx = hw + (cb.x / cb.z) * focal, by = hh - (cb.y / cb.z) * focal;
            gsKit_prim_line(gs, ax, ay, bx, by, 0, col(255, 235, 110));
        }
    }

    for (int i = 0; i < MAX_PARTS; i++) {
        if (parts[i].life > 0.0f) {
            V3 cp = to_cam(v3(parts[i].x, parts[i].y, parts[i].z));
            if (cp.z > NEAR_Z && fabsf(cp.x) < cp.z * 1.1f && fabsf(cp.y) < cp.z * 1.1f) {
                float px = hw + (cp.x / cp.z) * focal;
                float py = hh - (cp.y / cp.z) * focal;
                float sz = 16.0f / cp.z;
                if (sz < 2.0f) sz = 2.0f;
                if (sz > 10.0f) sz = 10.0f;
                gsKit_prim_sprite(gs, px - sz, py - sz, px + sz, py + sz, 0, col(parts[i].r, parts[i].g, parts[i].b));
            }
        }
    }

    // 4) Arma en primera persona
    draw_weapon();

    // 5) Flash rojo de dano en los bordes de la tele
    if (dmgFlashT > 0.0f) {
        u64 red = col(230, 30, 20);
        gsKit_prim_sprite(gs, 0, 0, gs->Width, 10, 0, red);
        gsKit_prim_sprite(gs, 0, gs->Height - 10, gs->Width, gs->Height, 0, red);
        gsKit_prim_sprite(gs, 0, 0, 10, gs->Height, 0, red);
        gsKit_prim_sprite(gs, gs->Width - 10, 0, gs->Width, gs->Height, 0, red);
    }

    // 6) Mira dinamica + hitmarker
    float spread = 4.0f + sqrtf(vx * vx + vz * vz) * 0.7f + recoil * 50.0f;
    u64 white = col(255, 255, 255);
    gsKit_prim_line(gs, hw - spread - 6, hh, hw - spread, hh, 0, white);
    gsKit_prim_line(gs, hw + spread, hh, hw + spread + 6, hh, 0, white);
    gsKit_prim_line(gs, hw, hh - spread - 6, hw, hh - spread, 0, white);
    gsKit_prim_line(gs, hw, hh + spread, hw, hh + spread + 6, 0, white);
    gsKit_prim_sprite(gs, hw - 1, hh - 1, hw + 1, hh + 1, 0, white);

    if (hitmarkT > 0.0f) {
        u64 hm = col(255, 50, 50);
        gsKit_prim_line(gs, hw - 9, hh - 9, hw - 3, hh - 3, 0, hm);
        gsKit_prim_line(gs, hw + 3, hh - 3, hw + 9, hh - 9, 0, hm);
        gsKit_prim_line(gs, hw - 9, hh + 9, hw - 3, hh + 3, 0, hm);
        gsKit_prim_line(gs, hw + 3, hh + 3, hw + 9, hh + 9, 0, hm);
    }

    // 7) HUD: Vida (rojo), Hambre (naranja), Estamina (celeste)
    bar(36, gs->Height - 82, 160, 8, hp / 100.0f, (hp < 30.0f) ? 255 : 220, 40, 40);
    bar(36, gs->Height - 66, 160, 8, hunger / 100.0f, 230, 150, 40);
    bar(36, gs->Height - 50, 160, 6, stamina / 100.0f, 50, 200, 240);

    // Arriba izq: Nivel de gravedad (1=Luna, 2=Normal, 3=Alta) y bajas (pips amarillos)
    for (int i = 0; i < 3; i++) {
        u64 c = (i <= gravIdx) ? col(40, 220, 255) : col(45, 55, 65);
        gsKit_prim_sprite(gs, 36 + i * 18, 28, 50 + i * 18, 38, 0, c);
    }
    int pips = (kills > 15) ? 15 : kills;
    for (int i = 0; i < pips; i++) {
        gsKit_prim_sprite(gs, 36 + i * 10, 46, 42 + i * 10, 56, 0, col(255, 210, 40));
    }
}

int main(void)
{
    SifInitRpc(0);
    pad_start();
    init_world();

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
