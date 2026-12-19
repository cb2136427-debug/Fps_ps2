#include <tamtypes.h>
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <libpad.h>
#include <dma.h>
#include <graph.h>
#include <draw.h>
#include <gs_psm.h>

#define SCR_W 640
#define SCR_H 448
#define PI 3.14159265f

// Timer hardware EE para medir FPS reales
#define T0_COUNT (*(volatile unsigned int *)0x10000000)
#define T0_MODE  (*(volatile unsigned int *)0x10000010)

static char padBuf[256] __attribute__((aligned(64)));

typedef struct { float x, y, z; } Vec3;

typedef struct {
    float x, y, z;      // Centro en X/Z, base en Y
    float w, h, d;      // Ancho, Alto, Profundidad
    unsigned char r, g, b;
    int is_ramp;        // 0 = caja/escalon, 1 = rampa sube hacia +Z
    int hit_timer;
} Box;

#define MAX_BOXES 32
Box world[MAX_BOXES];
int num_boxes = 0;

// Jugador
Vec3 pos = { 0.0f, 0.0f, -12.0f };
Vec3 vel = { 0.0f, 0.0f, 0.0f };
float yaw = 0.0f;
float pitch = 0.0f;
int on_ground = 0;
float player_hp = 100.0f;
float max_fall_y = 0.0f;
float gun_recoil = 0.0f;
float walk_bob = 0.0f;

void add_box(float x, float y, float z, float w, float h, float d, u8 r, u8 g, u8 b, int is_ramp) {
    if (num_boxes >= MAX_BOXES) return;
    world[num_boxes++] = (Box){ x, y, z, w, h, d, r, g, b, is_ramp, 0 };
}

void build_level() {
    num_boxes = 0;
    // Columnas y bloques de cobertura estilo Half-Life
    add_box(-6.0f, 0.0f,  0.0f, 3.0f, 3.5f, 3.0f, 180, 70,  50,  0);
    add_box( 6.0f, 0.0f,  2.0f, 3.0f, 2.0f, 3.0f, 60,  140, 200, 0);
    add_box( 6.0f, 2.0f,  2.0f, 1.8f, 2.0f, 1.8f, 220, 170, 50,  0); // Caja apilada
    add_box( 0.0f, 0.0f, 12.0f, 5.0f, 4.5f, 2.0f, 110, 120, 130, 0); // Muro central

    // Escalera de 6 escalones (sube en +Z)
    for (int i = 0; i < 6; i++) {
        float step_h = (i + 1) * 0.55f;
        add_box(-11.0f, 0.0f, -2.0f + i * 1.1f, 3.2f, step_h, 1.1f, 190 - i*12, 140 + i*10, 70, 0);
    }
    // Plataforma alta al final de la escalera (para saltar y probar dano de caida)
    add_box(-11.0f, 0.0f, 6.5f, 4.5f, 3.3f, 4.5f, 90, 170, 110, 0);

    // Rampa larga inclinada (sube en +Z)
    add_box(11.5f, 0.0f, 2.0f, 3.8f, 3.5f, 9.0f, 200, 100, 180, 1);
    // Plataforma conectada a la rampa
    add_box(11.5f, 0.0f, 8.5f, 3.8f, 3.5f, 4.0f, 140, 90, 190, 0);
}

// Fuente 5x7 minima para dibujar FPS y textos en pantalla
static const u8 font5x7[][5] = {
    {0x3E,0x51,0x49,0x45,0x3E}, // 0
    {0x00,0x42,0x7F,0x40,0x00}, // 1
    {0x42,0x61,0x51,0x49,0x46}, // 2
    {0x21,0x41,0x45,0x4B,0x31}, // 3
    {0x18,0x14,0x12,0x7F,0x10}, // 4
    {0x27,0x45,0x45,0x45,0x39}, // 5
    {0x3C,0x4A,0x49,0x49,0x30}, // 6
    {0x01,0x71,0x09,0x05,0x03}, // 7
    {0x36,0x49,0x49,0x49,0x36}, // 8
    {0x06,0x49,0x49,0x29,0x1E}, // 9
    {0x7F,0x09,0x09,0x09,0x01}, // F (10)
    {0x7F,0x09,0x09,0x09,0x06}, // P (11)
    {0x46,0x49,0x49,0x49,0x31}, // S (12)
    {0x7F,0x08,0x08,0x08,0x7F}, // H (13)
    {0x00,0x36,0x36,0x00,0x00}, // : (14)
    {0x00,0x00,0x00,0x00,0x00}  // espacio (15)
};

qword_t *draw_rect_2d(qword_t *q, float x, float y, float w, float h, u8 r, u8 g, u8 b, u8 a) {
    u64 *dw = (u64 *)q;
    PACK_GIFTAG(q, GIF_SET_TAG(1, 0, 1, GS_SET_PRIM(GS_PRIM_SPRITE, 0, 0, 0, 1, 0, 0, 0, 0), GIF_FLG_PACKED, 3),
                GIF_REG_RGBAQ | (GIF_REG_XYZ2 << 4) | (GIF_REG_XYZ2 << 8));
    dw += 2;
    *dw++ = GS_SET_RGBAQ(r, g, b, a, 0x3F800000); *dw++ = 0;
    *dw++ = GS_SET_XYZ((int)((2048.0f - SCR_W/2 + x) * 16.0f), (int)((2048.0f - SCR_H/2 + y) * 16.0f), 0xFFFFFF); *dw++ = 0;
    *dw++ = GS_SET_XYZ((int)((2048.0f - SCR_W/2 + x + w) * 16.0f), (int)((2048.0f - SCR_H/2 + y + h) * 16.0f), 0xFFFFFF); *dw++ = 0;
    return (qword_t *)dw;
}

qword_t *draw_char(qword_t *q, int idx, float x, float y, float scale, u8 r, u8 g, u8 b) {
    if (idx < 0 || idx > 15) return q;
    for (int col = 0; col < 5; col++) {
        u8 bits = font5x7[idx][col];
        for (int row = 0; row < 7; row++) {
            if (bits & (1 << row)) {
                q = draw_rect_2d(q, x + col * scale, y + row * scale, scale, scale, r, g, b, 0x80);
            }
        }
    }
    return q;
}

qword_t *draw_number(qword_t *q, int num, float x, float y, float scale, u8 r, u8 g, u8 b) {
    if (num < 0) num = 0;
    char buf[12];
    sprintf(buf, "%d", num);
    for (int i = 0; buf[i]; i++) {
        q = draw_char(q, buf[i] - '0', x + i * (6.0f * scale), y, scale, r, g, b);
    }
    return q;
}

// Proyeccion 3D a pantalla con clipping cercano
int project(Vec3 p, Vec3 cam, float sy, float cy, float sp, float cp, float *sx, float *sy_out, float *sz_out) {
    float dx = p.x - cam.x;
    float dy = p.y - cam.y;
    float dz = p.z - cam.z;

    // Rotacion Yaw (Y)
    float rx = dx * cy - dz * sy;
    float rz = dx * sy + dz * cy;
    // Rotacion Pitch (X)
    float ry = dy * cp - rz * sp;
    float fz = dy * sp + rz * cp;

    if (fz < 0.25f) return 0; // Detras de la camara

    float fov = 420.0f;
    *sx = (SCR_W * 0.5f) + (rx * fov) / fz;
    *sy_out = (SCR_H * 0.5f) - (ry * fov) / fz;
    // Z-Buffer 24-bit invertido (mas cerca = valor Z mas grande)
    float znorm = (1.0f / fz) * 1600000.0f;
    if (znorm > 16777210.0f) znorm = 16777210.0f;
    if (znorm < 1.0f) znorm = 1.0f;
    *sz_out = znorm;
    return 1;
}

qword_t *draw_quad_3d(qword_t *q, Vec3 v0, Vec3 v1, Vec3 v2, Vec3 v3, Vec3 cam,
                      float sy, float cy, float sp, float cp, u8 r, u8 g, u8 b) {
    float x[4], y[4], z[4];
    if (!project(v0, cam, sy, cy, sp, cp, &x[0], &y[0], &z[0])) return q;
    if (!project(v1, cam, sy, cy, sp, cp, &x[1], &y[1], &z[1])) return q;
    if (!project(v2, cam, sy, cy, sp, cp, &x[2], &y[2], &z[2])) return q;
    if (!project(v3, cam, sy, cy, sp, cp, &x[3], &y[3], &z[3])) return q;

    // Descartar si esta muy fuera de pantalla para no desbordar coordenadas GS
    for (int i = 0; i < 4; i++) {
        if (x[i] < -800 || x[i] > SCR_W + 800 || y[i] < -800 || y[i] > SCR_H + 800) return q;
    }

    u64 *dw = (u64 *)q;
    PACK_GIFTAG(q, GIF_SET_TAG(4, 0, 1, GS_SET_PRIM(GS_PRIM_TRIANGLE_STRIP, 0, 0, 0, 0, 0, 0, 0, 0), GIF_FLG_PACKED, 2),
                GIF_REG_RGBAQ | (GIF_REG_XYZ2 << 4));
    dw += 2;
    int order[4] = {0, 1, 3, 2};
    for (int i = 0; i < 4; i++) {
        int idx = order[i];
        *dw++ = GS_SET_RGBAQ(r, g, b, 0x80, 0x3F800000); *dw++ = 0;
        *dw++ = GS_SET_XYZ((int)((2048.0f - SCR_W/2 + x[idx]) * 16.0f),
                           (int)((2048.0f - SCR_H/2 + y[idx]) * 16.0f),
                           (unsigned int)z[idx]);
        *dw++ = 0;
    }
    return (qword_t *)dw;
}

qword_t *render_box(qword_t *q, Box *bx, Vec3 cam, float sy, float cy, float sp, float cp) {
    float hw = bx->w * 0.5f;
    float hd = bx->d * 0.5f;
    float x0 = bx->x - hw, x1 = bx->x + hw;
    float z0 = bx->z - hd, z1 = bx->z + hd;
    float y0 = bx->y;
    float y1_front = bx->is_ramp ? bx->y : (bx->y + bx->h);
    float y1_back  = bx->y + bx->h;

    u8 r = bx->hit_timer > 0 ? 255 : bx->r;
    u8 g = bx->hit_timer > 0 ? 255 : bx->g;
    u8 b = bx->hit_timer > 0 ? 255 : bx->b;

    Vec3 p000 = {x0, y0, z0}, p100 = {x1, y0, z0}, p101 = {x1, y0, z1}, p001 = {x0, y0, z1};
    Vec3 p010 = {x0, y1_front, z0}, p110 = {x1, y1_front, z0};
    Vec3 p111 = {x1, y1_back,  z1}, p011 = {x0, y1_back,  z1};

    // Techo / Rampa (luz maxima)
    q = draw_quad_3d(q, p010, p110, p111, p011, cam, sy, cy, sp, cp, r, g, b);
    // Frente (-Z)
    if (!bx->is_ramp)
        q = draw_quad_3d(q, p000, p100, p110, p010, cam, sy, cy, sp, cp, (u8)(r*0.8f), (u8)(g*0.8f), (u8)(b*0.8f));
    // Atras (+Z)
    q = draw_quad_3d(q, p101, p001, p011, p111, cam, sy, cy, sp, cp, (u8)(r*0.65f), (u8)(g*0.65f), (u8)(b*0.65f));
    // Izquierda (-X)
    q = draw_quad_3d(q, p001, p000, p010, p011, cam, sy, cy, sp, cp, (u8)(r*0.72f), (u8)(g*0.72f), (u8)(b*0.72f));
    // Derecha (+X)
    q = draw_quad_3d(q, p100, p101, p111, p110, cam, sy, cy, sp, cp, (u8)(r*0.88f), (u8)(g*0.88f), (u8)(b*0.88f));

    return q;
}

// Calcula altura exacta del suelo bajo el jugador (piso, cajas, escalones o rampas)
float get_floor_height(float px, float pz, float current_y) {
    float floor_y = 0.0f;
    float r = 0.45f; // Radio del jugador
    for (int i = 0; i < num_boxes; i++) {
        Box *b = &world[i];
        float hw = b->w * 0.5f + r;
        float hd = b->d * 0.5f + r;
        if (px >= b->x - hw && px <= b->x + hw && pz >= b->z - hd && pz <= b->z + hd) {
            float top_y = b->y + b->h;
            if (b->is_ramp) {
                float t = (pz - (b->z - b->d * 0.5f)) / b->d;
                if (t < 0.0f) t = 0.0f;
                if (t > 1.0f) t = 1.0f;
                top_y = b->y + t * b->h;
            }
            // Permite subir escalones automaticamente (auto-step hasta 0.65u)
            if (current_y + 0.65f >= top_y && top_y > floor_y) {
                floor_y = top_y;
            }
        }
    }
    return floor_y;
}

// Colision horizontal contra bloques altos
void resolve_horizontal_collisions() {
    float r = 0.45f;
    for (int i = 0; i < num_boxes; i++) {
        Box *b = &world[i];
        float top_y = b->y + b->h;
        if (b->is_ramp) {
            float t = (pos.z - (b->z - b->d * 0.5f)) / b->d;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            top_y = b->y + t * b->h;
        }
        // Si el bloque es mas alto que el limite de escalon del jugador
        if (pos.y + 0.65f < top_y && pos.y + 1.7f > b->y) {
            float hw = b->w * 0.5f + r;
            float hd = b->d * 0.5f + r;
            float dx = pos.x - b->x;
            float dz = pos.z - b->z;
            if (fabsf(dx) < hw && fabsf(dz) < hd) {
                float pen_x = hw - fabsf(dx);
                float pen_z = hd - fabsf(dz);
                if (pen_x < pen_z) pos.x += (dx > 0 ? pen_x : -pen_x);
                else               pos.z += (dz > 0 ? pen_z : -pen_z);
            }
        }
    }
}

void shoot_ray() {
    gun_recoil = 1.0f;
    Vec3 eye = { pos.x, pos.y + 1.55f, pos.z };
    Vec3 dir = {
        sinf(yaw) * cosf(pitch),
        sinf(pitch),
        cosf(yaw) * cosf(pitch)
    };
    for (float dist = 0.5f; dist < 35.0f; dist += 0.25f) {
        Vec3 p = { eye.x + dir.x * dist, eye.y + dir.y * dist, eye.z + dir.z * dist };
        if (p.y <= 0.0f) break;
        for (int i = 0; i < num_boxes; i++) {
            Box *b = &world[i];
            if (p.x >= b->x - b->w*0.5f && p.x <= b->x + b->w*0.5f &&
                p.z >= b->z - b->d*0.5f && p.z <= b->z + b->d*0.5f &&
                p.y >= b->y && p.y <= b->y + b->h) {
                b->hit_timer = 8;
                b->r = (u8)(60 + (rand() % 190));
                b->g = (u8)(60 + (rand() % 190));
                b->b = (u8)(60 + (rand() % 190));
                return;
            }
        }
    }
}

int main() {
    SifInitRpc(0);
    SifLoadFileInit();
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);

    padInit(0);
    padPortOpen(0, 0, padBuf);

    dma_channel_initialize(DMA_CHANNEL_GIF, NULL, 0);
    dma_channel_fast_waits(DMA_CHANNEL_GIF);

    framebuffer_t fb[2];
    zbuffer_t zb;

    fb[0].width = SCR_W; fb[0].height = SCR_H; fb[0].mask = 0; fb[0].psm = GS_PSM_32;
    fb[0].address = graph_vram_allocate(SCR_W, SCR_H, GS_PSM_32, GRAPH_ALIGN_PAGE);
    fb[1].width = SCR_W; fb[1].height = SCR_H; fb[1].mask = 0; fb[1].psm = GS_PSM_32;
    fb[1].address = graph_vram_allocate(SCR_W, SCR_H, GS_PSM_32, GRAPH_ALIGN_PAGE);

    zb.enable = DRAW_ENABLE;
    zb.mask = 0;
    zb.method = ZTEST_METHOD_GREATER_EQUAL;
    zb.zsm = GS_ZBUF_24;
    zb.address = graph_vram_allocate(SCR_W, SCR_H, GS_ZBUF_24, GRAPH_ALIGN_PAGE);

    graph_initialize(fb[0].address, SCR_W, SCR_H, GS_PSM_32, 0, 0);

    qword_t *packet = aligned_alloc(64, 65536 * sizeof(qword_t));
    int context = 0;

    T0_MODE = 0;
    T0_COUNT = 0;
    T0_MODE = (1 << 7) | 2;

    int fps = 60;
    int frame_counter = 0;
    unsigned int last_ticks = T0_COUNT;

    build_level();

    struct padButtonStatus buttons;
    u32 old_pad = 0;

    while (1) {
        frame_counter++;
        unsigned int now_ticks = T0_COUNT;
        unsigned int diff = now_ticks - last_ticks;
        if (diff >= 288000) {
            fps = (int)((frame_counter * 576000ULL) / diff);
            frame_counter = 0;
            last_ticks = now_ticks;
        }

        float move_x = 0.0f, move_z = 0.0f;
        float look_x = 0.0f, look_y = 0.0f;
        u32 new_pad = 0;

        if (padGetState(0, 0) == PAD_STATE_STABLE) {
            padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
            if (padRead(0, 0, &buttons) != 0) {
                u32 paddata = 0xFFFF ^ buttons.btns;
                new_pad = paddata & ~old_pad;
                old_pad = paddata;

                int lx = (int)buttons.ljoy_h - 128;
                int ly = (int)buttons.ljoy_v - 128;
                int rx = (int)buttons.rjoy_h - 128;
                int ry = (int)buttons.rjoy_v - 128;

                if (abs(lx) > 18) move_x = lx / 128.0f;
                if (abs(ly) > 18) move_z = -ly / 128.0f;
                if (abs(rx) > 18) look_x = rx / 128.0f;
                if (abs(ry) > 18) look_y = -ry / 128.0f;

                if (paddata & PAD_UP)    move_z =  1.0f;
                if (paddata & PAD_DOWN)  move_z = -1.0f;
                if (paddata & PAD_LEFT)  look_x = -0.75f;
                if (paddata & PAD_RIGHT) look_x =  0.75f;

                if ((new_pad & PAD_CROSS) && on_ground) {
                    vel.y = 0.24f;
                    on_ground = 0;
                }
                if (new_pad & PAD_R1) {
                    shoot_ray();
                }
                if (new_pad & PAD_TRIANGLE) {
                    player_hp = 100.0f;
                }
            }
        }

        yaw += look_x * 0.048f;
        pitch += look_y * 0.035f;
        if (pitch >  1.15f) pitch =  1.15f;
        if (pitch < -1.15f) pitch = -1.15f;

        float speed = 0.16f;
        float sy = sinf(yaw), cy = cosf(yaw);
        float sp = sinf(pitch), cp = cosf(pitch);

        pos.x += (sy * move_z + cy * move_x) * speed;
        pos.z += (cy * move_z - sy * move_x) * speed;

        if (fabsf(move_x) > 0.1f || fabsf(move_z) > 0.1f) walk_bob += 0.22f;
        if (gun_recoil > 0.0f) gun_recoil -= 0.12f;
        if (gun_recoil < 0.0f) gun_recoil = 0.0f;

        resolve_horizontal_collisions();

        vel.y -= 0.013f;
        pos.y += vel.y;
        if (pos.y > max_fall_y) max_fall_y = pos.y;

        float floor_y = get_floor_height(pos.x, pos.z, pos.y);
        if (pos.y <= floor_y) {
            if (!on_ground) {
                float fall_dist = max_fall_y - floor_y;
                if (fall_dist > 2.6f) {
                    player_hp -= (fall_dist - 2.6f) * 18.0f;
                    if (player_hp < 0.0f) player_hp = 0.0f;
                }
            }
            pos.y = floor_y;
            vel.y = 0.0f;
            on_ground = 1;
            max_fall_y = pos.y;
        } else {
            on_ground = 0;
        }

        qword_t *q = packet;
        q = draw_setup_environment(q, 0, &fb[context], &zb);
        q = draw_primitive_xyoffset(q, 0, 2048.0f - SCR_W/2, 2048.0f - SCR_H/2);

        q = draw_disable_tests(q, 0, &zb);
        q = draw_clear(q, 0, 2048.0f - SCR_W/2, 2048.0f - SCR_H/2, SCR_W, SCR_H, 28, 42, 65);
        q = draw_enable_tests(q, 0, &zb);

        Vec3 cam = { pos.x, pos.y + 1.55f + sinf(walk_bob) * 0.04f, pos.z };

        for (int gx = -18; gx < 18; gx += 3) {
            for (int gz = -18; gz < 18; gz += 3) {
                int checker = ((gx + gz) / 3) & 1;
                u8 c = checker ? 65 : 88;
                Vec3 v0 = {(float)gx, 0.0f, (float)gz};
                Vec3 v1 = {(float)(gx+3), 0.0f, (float)gz};
                Vec3 v2 = {(float)(gx+3), 0.0f, (float)(gz+3)};
                Vec3 v3 = {(float)gx, 0.0f, (float)(gz+3)};
                q = draw_quad_3d(q, v0, v1, v2, v3, cam, sy, cy, sp, cp, c, c + 12, c);
            }
        }

        for (int i = 0; i < num_boxes; i++) {
            if (world[i].hit_timer > 0) world[i].hit_timer--;
            q = render_box(q, &world[i], cam, sy, cy, sp, cp);
        }

        q = draw_disable_tests(q, 0, &zb);

        float gx = 430.0f + cosf(walk_bob * 0.5f) * 8.0f;
        float gy = 310.0f + fabsf(sinf(walk_bob * 0.5f)) * 8.0f + gun_recoil * 18.0f;
        q = draw_rect_2d(q, gx + 15, gy - 25, 22, 40, 50, 55, 65, 0x80);
        q = draw_rect_2d(q, gx,      gy + 10, 58, 130, 85, 90, 100, 0x80);
        if (gun_recoil > 0.6f) {
            q = draw_rect_2d(q, gx + 12, gy - 42, 28, 22, 255, 210, 60, 0x80);
        }

        q = draw_rect_2d(q, SCR_W/2 - 7, SCR_H/2 - 1, 14, 2, 80, 255, 120, 0x80);
        q = draw_rect_2d(q, SCR_W/2 - 1, SCR_H/2 - 7, 2, 14, 80, 255, 120, 0x80);

        q = draw_char(q, 10, 24, 22, 2.5f, 255, 230, 60);
        q = draw_char(q, 11, 39, 22, 2.5f, 255, 230, 60);
        q = draw_char(q, 12, 54, 22, 2.5f, 255, 230, 60);
        q = draw_char(q, 14, 69, 22, 2.5f, 255, 230, 60);
        q = draw_number(q, fps, 86, 22, 2.5f, 100, 255, 120);

        q = draw_char(q, 13, 24, 396, 2.5f, 255, 90, 90);
        q = draw_char(q, 11, 39, 396, 2.5f, 255, 90, 90);
        q = draw_rect_2d(q, 62, 395, 154, 20, 30, 30, 30, 0x80);
        u8 hr = player_hp > 35.0f ? 60 : 240;
        u8 hg = player_hp > 35.0f ? 220 : 50;
        q = draw_rect_2d(q, 64, 397, (player_hp / 100.0f) * 150.0f, 16, hr, hg, 60, 0x80);

        q = draw_finish(q);
        dma_wait_fast();
        dma_channel_send_normal(DMA_CHANNEL_GIF, packet, q - packet, 0, 0);
        draw_wait_finish();

        graph_wait_vsync();
        graph_set_framebuffer_filtered(fb[context].address, SCR_W, GS_PSM_32, 0, 0);
        context ^= 1;
    }
    return 0;
}
