// Prototipo FPS minimo para PS2 (gsKit + libpad). Sin assets: todo es codigo.
// Control: stick izq = moverse, stick der = mirar, X = saltar.
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <libpad.h>
#include <math.h>
#include <stdio.h>

#define NEAR_Z   0.1f
#define EYE_H    1.7f
#define ARENA    40.0f
#define GRAVITY  22.0f
#define JUMP_V   7.5f
#define MAX_SPD  6.0f
#define DT       (1.0f / 60.0f)

static char padBuf[256] __attribute__((aligned(64)));

typedef struct { float x, y, z; } V3;

static GSGLOBAL *gs;
static float camX = 0, camY = 0, camZ = -10, yaw = 0, pitch = 0;
static float vx = 0, vz = 0, vy = 0, footY = 0;
static float sinY, cosY, sinP, cosP, focal;

static void pad_wait(void)
{
    int s;
    do { s = padGetState(0, 0); } while (s != PAD_STATE_STABLE && s != PAD_STATE_FINDCTP1 && s != PAD_STATE_DISCONN);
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

// Mundo -> camara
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

static void draw_line3d(V3 a, V3 b, u64 color)
{
    V3 ca = to_cam(a), cb = to_cam(b);
    if (ca.z < NEAR_Z && cb.z < NEAR_Z) return;
    if (ca.z < NEAR_Z) {
        float t = (NEAR_Z - ca.z) / (cb.z - ca.z);
        ca.x += (cb.x - ca.x) * t; ca.y += (cb.y - ca.y) * t; ca.z = NEAR_Z;
    } else if (cb.z < NEAR_Z) {
        float t = (NEAR_Z - cb.z) / (ca.z - cb.z);
        cb.x += (ca.x - cb.x) * t; cb.y += (ca.y - cb.y) * t; cb.z = NEAR_Z;
    }
    float hw = gs->Width * 0.5f, hh = gs->Height * 0.5f;
    float x1 = hw + ca.x / ca.z * focal, y1 = hh - ca.y / ca.z * focal;
    float x2 = hw + cb.x / cb.z * focal, y2 = hh - cb.y / cb.z * focal;
    gsKit_prim_line(gs, x1, y1, x2, y2, 0, color);
}

static void draw_box(float x, float z, float s, float h, u64 color)
{
    V3 b[4] = {{x - s, 0, z - s}, {x + s, 0, z - s}, {x + s, 0, z + s}, {x - s, 0, z + s}};
    for (int i = 0; i < 4; i++) {
        V3 b0 = b[i], b1 = b[(i + 1) % 4];
        V3 t0 = b0, t1 = b1;
        t0.y = h; t1.y = h;
        draw_line3d(b0, b1, color);
        draw_line3d(t0, t1, color);
        draw_line3d(b0, t0, color);
    }
}

static float dead(float v)
{
    return (fabsf(v) < 0.2f) ? 0.0f : v;
}

static void update(void)
{
    struct padButtonStatus pad;
    float lx = 0, ly = 0, rx = 0, ry = 0;
    int jump = 0;

    if (padGetState(0, 0) == PAD_STATE_STABLE && padRead(0, 0, &pad) != 0) {
        u32 btn = 0xffff ^ pad.btns;
        lx = dead((pad.ljoy_h - 128) / 128.0f);
        ly = dead((128 - pad.ljoy_v) / 128.0f);
        rx = dead((pad.rjoy_h - 128) / 128.0f);
        ry = dead((128 - pad.rjoy_v) / 128.0f);
        jump = (btn & PAD_CROSS) != 0;
    }

    yaw += rx * 2.6f * DT;
    pitch += ry * 2.0f * DT;
    if (pitch > 1.4f) pitch = 1.4f;
    if (pitch < -1.4f) pitch = -1.4f;

    float sy = sinf(yaw), cy = cosf(yaw);
    float tx = (sy * ly + cy * lx) * MAX_SPD;
    float tz = (cy * ly - sy * lx) * MAX_SPD;
    float k = 10.0f * DT;
    vx += (tx - vx) * k;
    vz += (tz - vz) * k;

    camX += vx * DT;
    camZ += vz * DT;
    if (camX > ARENA) camX = ARENA;
    if (camX < -ARENA) camX = -ARENA;
    if (camZ > ARENA) camZ = ARENA;
    if (camZ < -ARENA) camZ = -ARENA;

    if (jump && footY <= 0.0f) vy = JUMP_V;
    vy -= GRAVITY * DT;
    footY += vy * DT;
    if (footY < 0.0f) { footY = 0.0f; vy = 0.0f; }
    camY = footY + EYE_H;

    sinY = sinf(yaw); cosY = cosf(yaw);
    sinP = sinf(pitch); cosP = cosf(pitch);
}

static void render(void)
{
    u64 green = GS_SETREG_RGBAQ(0x30, 0xC0, 0x30, 0x80, 0x00);
    u64 red = GS_SETREG_RGBAQ(0xE0, 0x40, 0x40, 0x80, 0x00);
    u64 white = GS_SETREG_RGBAQ(0xFF, 0xFF, 0xFF, 0x80, 0x00);

    // Piso: cuadricula
    for (float g = -ARENA; g <= ARENA; g += 4.0f) {
        for (float s = -ARENA; s < ARENA; s += 4.0f) {
            V3 a = {g, 0, s}, b = {g, 0, s + 4.0f};
            V3 c = {s, 0, g}, d = {s + 4.0f, 0, g};
            draw_line3d(a, b, green);
            draw_line3d(c, d, green);
        }
    }
    // Cajas de referencia
    draw_box(10, 10, 1.5f, 3.0f, red);
    draw_box(-12, 6, 1.0f, 2.0f, red);
    draw_box(0, 24, 2.0f, 4.0f, red);
    draw_box(-20, -15, 1.5f, 5.0f, red);
    draw_box(18, -8, 1.0f, 1.0f, red);

    // Mira
    float cx = gs->Width * 0.5f, cy = gs->Height * 0.5f;
    gsKit_prim_line(gs, cx - 6, cy, cx + 6, cy, 0, white);
    gsKit_prim_line(gs, cx, cy - 6, cx, cy + 6, 0, white);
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

    focal = gs->Width * 0.5f; // FOV aprox 90 grados

    u64 sky = GS_SETREG_RGBAQ(0x10, 0x14, 0x28, 0x00, 0x00);

    while (1) {
        update();
        gsKit_clear(gs, sky);
        render();
        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }
    return 0;
}
