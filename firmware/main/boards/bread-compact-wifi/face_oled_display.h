#ifndef __FACE_OLED_DISPLAY_H__
#define __FACE_OLED_DISPLAY_H__

// CYBORG: cara de anime femenina animada en la OLED 128x64.
// - Ojos estilo anime: cejas, parpado grueso con pestañas hacia afuera,
//   iris grande con brillos, linea inferior y estrellitas que destellan.
// - Parpadeo, mirada que se mueve, expresiones segun la emocion.
// - Boca que se abre al ritmo de la voz (nivel real del audio de la bocina).
// - Se oculta sola para mostrar textos importantes (WiFi, activacion, avisos).
//
// La cara se dibuja pixel por pixel en un buffer propio y se muestra como imagen.

#include "application.h"
#include "codecs/no_audio_codec.h"
#include "device_state.h"
#include "display/oled_display.h"

#include <esp_heap_caps.h>
#include <esp_random.h>
#include <esp_timer.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

// Nivel de la voz que sale a la bocina (0-100). Lo escribe el codec, lo lee la cara.
inline std::atomic<int> g_cyborg_voice_level{0};

// Codec igual al original, pero que mide el volumen de lo que se reproduce
class VoiceLevelCodec : public NoAudioCodecSimplex {
public:
    using NoAudioCodecSimplex::NoAudioCodecSimplex;

protected:
    int Write(const int16_t* data, int samples) override {
        int peak = 0;
        for (int i = 0; i < samples; i += 4) {
            int v = std::abs((int)data[i]);
            if (v > peak) peak = v;
        }
        int level = std::min(100, peak * 100 / 9000);
        if (level > g_cyborg_voice_level.load()) g_cyborg_voice_level.store(level);
        return NoAudioCodec::Write(data, samples);
    }
};

class FaceOledDisplay : public OledDisplay {
private:
    enum class Mood { Neutral, Happy, Sad, Surprised, Angry, Sleepy, Thinking, Love };

    static constexpr int W = 128;
    static constexpr int H = 64;
    static constexpr int kEyeLX = 34;   // centro ojo izquierdo
    static constexpr int kEyeRX = 94;   // centro ojo derecho
    static constexpr int kEyeY = 25;    // centro vertical de los ojos
    static constexpr int kMouthX = 64;
    static constexpr int kMouthY = 54;

    // Buffer de dibujo (1 = pixel encendido) y la imagen que ve LVGL
    uint8_t fb_[W * H];
    uint8_t prev_[W * H];
    uint16_t* rgb_ = nullptr;
    lv_image_dsc_t dsc_ = {};
    lv_obj_t* face_ = nullptr;
    lv_timer_t* timer_ = nullptr;

    std::atomic<int> mood_{(int)Mood::Neutral};
    std::atomic<uint32_t> text_until_ms_{0};

    // Animacion
    uint32_t next_blink_ms_ = 0, blink_start_ms_ = 0;
    bool blinking_ = false;
    uint32_t next_look_ms_ = 0;
    float look_x_ = 0, look_y_ = 0, target_x_ = 0, target_y_ = 0;
    float mouth_level_ = 0;
    uint32_t frame_ = 0;
    bool was_visible_ = false;

    static uint32_t NowMs() { return (uint32_t)(esp_timer_get_time() / 1000); }
    static int Rand(int lo, int hi) { return lo + (int)(esp_random() % (uint32_t)(hi - lo + 1)); }

    // ------------------------------------------------------------------
    // Primitivas de dibujo
    // ------------------------------------------------------------------
    inline void Px(int x, int y, uint8_t v) {
        if (x >= 0 && x < W && y >= 0 && y < H) fb_[y * W + x] = v;
    }
    inline uint8_t Get(int x, int y) const {
        return (x >= 0 && x < W && y >= 0 && y < H) ? fb_[y * W + x] : 0;
    }
    void Dot(float x, float y, float r, uint8_t v) {
        int x0 = (int)floorf(x - r), x1 = (int)ceilf(x + r);
        int y0 = (int)floorf(y - r), y1 = (int)ceilf(y + r);
        for (int yy = y0; yy <= y1; yy++)
            for (int xx = x0; xx <= x1; xx++) {
                float dx = xx - x, dy = yy - y;
                if (dx * dx + dy * dy <= r * r + 0.25f) Px(xx, yy, v);
            }
    }
    static bool InEllipse(float x, float y, float cx, float cy, float rx, float ry) {
        if (rx <= 0 || ry <= 0) return false;
        float dx = (x - cx) / rx, dy = (y - cy) / ry;
        return dx * dx + dy * dy <= 1.0f;
    }
    void FillEllipse(float cx, float cy, float rx, float ry, uint8_t v) {
        for (int y = (int)(cy - ry - 1); y <= (int)(cy + ry + 1); y++)
            for (int x = (int)(cx - rx - 1); x <= (int)(cx + rx + 1); x++)
                if (InEllipse(x, y, cx, cy, rx, ry)) Px(x, y, v);
    }
    // Arco de elipse (angulos en grados, 0 = derecha, 90 = abajo)
    void ArcE(float cx, float cy, float rx, float ry, float a0, float a1, float r, uint8_t v) {
        int n = (int)(fabsf(a1 - a0) / 3) + 2;
        for (int i = 0; i <= n; i++) {
            float a = (a0 + (a1 - a0) * i / n) * (float)M_PI / 180.0f;
            Dot(cx + rx * cosf(a), cy + ry * sinf(a), r, v);
        }
    }
    void Bezier(float x0, float y0, float x1, float y1, float x2, float y2, float r, uint8_t v) {
        for (int i = 0; i <= 40; i++) {
            float t = i / 40.0f, u = 1 - t;
            Dot(u * u * x0 + 2 * u * t * x1 + t * t * x2, u * u * y0 + 2 * u * t * y1 + t * t * y2, r, v);
        }
    }
    void Line(float x0, float y0, float x1, float y1, float r, uint8_t v) {
        int n = (int)std::max(fabsf(x1 - x0), fabsf(y1 - y0)) + 1;
        for (int i = 0; i <= n; i++) {
            float t = (float)i / n;
            Dot(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, r, v);
        }
    }
    void Sparkle(int x, int y, int size) {
        Px(x, y, 1);
        for (int i = 1; i <= size; i++) {
            Px(x + i, y, 1); Px(x - i, y, 1); Px(x, y + i, 1); Px(x, y - i, 1);
        }
    }

    // ------------------------------------------------------------------
    // Ojo de anime. outer = -1 (ojo izquierdo, pestañas a la izquierda) o +1.
    // open: 0 cerrado .. 1 abierto
    // ------------------------------------------------------------------
    void DrawEye(int cx, int cy, int outer, float open, float lx, float ly, Mood mood, bool happy) {
        const float o = (float)outer;

        // ---- Ceja ----
        float brow_up = 0, inner_dy = 0;
        if (mood == Mood::Surprised) brow_up = -3;
        if (mood == Mood::Sad) inner_dy = -4;        // interior arriba = triste
        if (mood == Mood::Angry) inner_dy = 5;       // interior abajo = enojada
        if (mood == Mood::Thinking && outer > 0) brow_up = -3;  // una ceja levantada
        Bezier(cx + o * 18, cy - 14 + brow_up,
               cx + o * 3, cy - 25 + brow_up,
               cx - o * 14, cy - 18 + brow_up + inner_dy, 0.8f, 1);

        // ---- Ojo feliz (^ ^) ----
        if (happy) {
            ArcE(cx, cy + 5, 15, 9, 200, 340, 1.4f, 1);
            Line(cx + o * 14, cy + 2, cx + o * 20, cy - 2, 0.8f, 1);   // pestaña exterior
            Line(cx + o * 12, cy - 1, cx + o * 17, cy - 6, 0.8f, 1);
            return;
        }

        float rx = 16;
        float ry = 11 * open;
        if (mood == Mood::Surprised) ry = 12 * open;

        // ---- Ojo cerrado: solo la linea del parpado con pestañas ----
        if (ry < 2.0f) {
            ArcE(cx, cy - 1, rx, 4, 20, 160, 1.3f, 1);
            Line(cx + o * 15, cy + 1, cx + o * 20, cy + 3, 0.8f, 1);
            Line(cx + o * 12, cy + 3, cx + o * 16, cy + 7, 0.8f, 1);
            return;
        }

        // ---- Blanco del ojo ----
        FillEllipse(cx, cy, rx, ry, 1);

        // ---- Iris (oscuro) recortado por los parpados ----
        float irx = (mood == Mood::Surprised) ? 6.5f : 8.5f;
        float iry = (mood == Mood::Surprised) ? 8.0f : 10.5f;
        float ix = cx + lx, iy = cy + 1 + ly;
        for (int y = (int)(iy - iry - 1); y <= (int)(iy + iry + 1); y++)
            for (int x = (int)(ix - irx - 1); x <= (int)(ix + irx + 1); x++)
                if (InEllipse(x, y, ix, iy, irx, iry) && InEllipse(x, y, cx, cy, rx, ry)) Px(x, y, 0);

        // Sombreado en la parte baja del iris (deja la pupila oscura)
        for (int y = (int)(iy + 1); y <= (int)(iy + iry); y++)
            for (int x = (int)(ix - irx); x <= (int)(ix + irx); x++)
                if (((x + y) & 1) == 0 && InEllipse(x, y, ix, iy, irx - 1.5f, iry - 1.5f) &&
                    !InEllipse(x, y, ix, iy, 3.5f, 4.5f) && InEllipse(x, y, cx, cy, rx - 1, ry - 1))
                    Px(x, y, 1);

        // ---- Brillos (luz desde arriba a la izquierda) ----
        auto shine = [&](float x, float y, float sx, float sy) {
            for (int yy = (int)(y - sy - 1); yy <= (int)(y + sy + 1); yy++)
                for (int xx = (int)(x - sx - 1); xx <= (int)(x + sx + 1); xx++)
                    if (InEllipse(xx, yy, x, y, sx, sy) && InEllipse(xx, yy, cx, cy, rx, ry)) Px(xx, yy, 1);
        };
        shine(ix - 4, iy - 4, 3.2f, 2.3f);    // brillo grande
        shine(ix + 2.5f, iy + 2.5f, 1.2f, 1.2f);  // brillo pequeño

        // ---- Parpado superior grueso (con 1 px de separacion) ----
        ArcE(cx, cy, rx + 2, ry + 2, 200, 340, 1.4f, 1);
        // Esquina exterior: el parpado se alarga hacia afuera (delineado)
        float ex = cx + o * (rx + 1), ey = cy - 2;
        Line(ex, ey, ex + o * 5, ey - 3, 1.0f, 1);

        // ---- Pestañas hacia afuera ----
        const float lash_ang[3] = {205, 222, 240};  // medidos en el lado exterior
        for (int i = 0; i < 3; i++) {
            float a = lash_ang[i] * (float)M_PI / 180.0f;
            float bx = cx + o * fabsf((rx + 2) * cosf(a));  // sobre el parpado
            float by = cy + (ry + 2) * sinf(a);
            float len = 4.5f - i * 0.8f;
            Line(bx, by, bx + o * len, by - len * 0.9f, 0.6f, 1);
        }

        // ---- Linea inferior delgada (parte exterior) ----
        int a0 = outer < 0 ? 100 : 20, a1 = outer < 0 ? 160 : 80;
        ArcE(cx, cy, rx + 1.5f, ry + 2, a0, a1, 0.5f, 1);

        // ---- Sonrojo cuando esta enamorada o apenada ----
        if (mood == Mood::Love) {
            for (int i = 0; i < 3; i++) Line(cx - 6 + i * 5, cy + ry + 6, cx - 3 + i * 5, cy + ry + 3, 0.5f, 1);
        }
    }

    void DrawSparkles(DeviceState st) {
        // Estrellitas alrededor de los ojos que destellan
        struct S { int x, y, phase; };
        static const S stars[] = {
            {9, 16, 0}, {12, 34, 7}, {54, 9, 3}, {74, 9, 11}, {118, 16, 5}, {115, 34, 9},
        };
        int period = (st == kDeviceStateSpeaking || st == kDeviceStateListening) ? 10 : 16;
        for (auto& s : stars) {
            int t = (frame_ / 2 + s.phase) % period;
            if (t < 3) Sparkle(s.x, s.y, t == 1 ? 2 : 1);
            else if (t < 6) Px(s.x, s.y, 1);
        }
    }

    void DrawMouth(DeviceState st, Mood mood) {
        const float x = kMouthX, y = kMouthY;
        if (st == kDeviceStateSpeaking && mouth_level_ > 0.08f) {
            float l = mouth_level_;
            float rx = 3.5f + 3.5f * l, ry = 1.5f + 4.5f * l;
            FillEllipse(x, y, rx, ry, 1);
            if (ry > 3) FillEllipse(x, y + 1, rx - 1.5f, ry - 2, 0);   // interior oscuro
            if (ry > 4) FillEllipse(x, y + ry - 2.5f, rx - 2.5f, 1.3f, 1); // lengüita
            return;
        }
        switch (mood) {
            case Mood::Surprised:
                ArcE(x, y, 3, 3.5f, 0, 360, 0.7f, 1);
                break;
            case Mood::Sad:
            case Mood::Angry:
                Bezier(x - 6, y + 3, x, y - 2, x + 6, y + 3, 0.8f, 1);
                break;
            case Mood::Happy:
            case Mood::Love:
                Bezier(x - 8, y - 2, x, y + 6, x + 8, y - 2, 0.8f, 1);
                Bezier(x - 6, y - 1, x, y + 3, x + 6, y - 1, 0.6f, 1);
                break;
            case Mood::Sleepy:
                Line(x - 3, y, x + 3, y, 0.6f, 1);
                break;
            default:  // sonrisa pequeña con "colmillito" coqueto
                Bezier(x - 6, y - 1, x, y + 3, x + 6, y - 1, 0.7f, 1);
                break;
        }
    }

    void Render(DeviceState st, Mood mood, float open) {
        memset(fb_, 0, sizeof(fb_));
        bool happy = (mood == Mood::Happy || mood == Mood::Love) && st == kDeviceStateSpeaking;
        float o = open;
        if (mood == Mood::Sleepy) o *= 0.35f;
        if (mood == Mood::Angry) o *= 0.65f;
        if (mood == Mood::Sad) o *= 0.8f;
        DrawEye(kEyeLX, kEyeY, -1, o, look_x_, look_y_, mood, happy);
        DrawEye(kEyeRX, kEyeY, +1, o, look_x_, look_y_, mood, happy);
        DrawSparkles(st);
        DrawMouth(st, mood);
    }

    void Present() {
        if (memcmp(fb_, prev_, sizeof(fb_)) == 0) return;
        memcpy(prev_, fb_, sizeof(fb_));
        for (int i = 0; i < W * H; i++) rgb_[i] = fb_[i] ? 0xFFFF : 0x0000;
        lv_obj_invalidate(face_);
    }

    bool FaceAllowed(DeviceState st) {
        if ((int32_t)(NowMs() - text_until_ms_.load()) < 0) return false;
        return st == kDeviceStateIdle || st == kDeviceStateConnecting ||
               st == kDeviceStateListening || st == kDeviceStateSpeaking;
    }

    static void TimerCb(lv_timer_t* t) {
        static_cast<FaceOledDisplay*>(lv_timer_get_user_data(t))->Tick();
    }

    void Tick() {
        DeviceState st = Application::GetInstance().GetDeviceState();
        if (!FaceAllowed(st)) {
            if (was_visible_) lv_obj_add_flag(face_, LV_OBJ_FLAG_HIDDEN);
            was_visible_ = false;
            return;
        }
        if (!was_visible_) {
            lv_obj_remove_flag(face_, LV_OBJ_FLAG_HIDDEN);
            memset(prev_, 2, sizeof(prev_));  // forzar redibujo
            was_visible_ = true;
        }
        lv_obj_move_foreground(face_);
        frame_++;
        uint32_t now = NowMs();
        Mood mood = (Mood)mood_.load();
        if (st == kDeviceStateIdle && mood != Mood::Sleepy) mood = Mood::Neutral;

        // ---- Mirada ----
        if ((int32_t)(now - next_look_ms_) >= 0) {
            if (st == kDeviceStateListening) {
                target_x_ = Rand(-1, 1); target_y_ = 0;
                next_look_ms_ = now + Rand(1500, 3000);
            } else if (st == kDeviceStateSpeaking) {
                target_x_ = Rand(-3, 3); target_y_ = Rand(-1, 1);
                next_look_ms_ = now + Rand(900, 2200);
            } else {
                if (Rand(0, 9) < 4) { target_x_ = 0; target_y_ = 0; }
                else { target_x_ = Rand(-5, 5); target_y_ = Rand(-2, 2); }
                next_look_ms_ = now + Rand(1500, 4500);
            }
            if (mood == Mood::Thinking) { target_x_ = 4; target_y_ = -3; }
            if (mood == Mood::Sad) target_y_ = 2;
        }
        look_x_ += (target_x_ - look_x_) * 0.35f;
        look_y_ += (target_y_ - look_y_) * 0.35f;

        // ---- Parpadeo ----
        if (!blinking_ && (int32_t)(now - next_blink_ms_) >= 0) {
            blinking_ = true;
            blink_start_ms_ = now;
        }
        float open = 1.0f;
        if (blinking_) {
            uint32_t dt = now - blink_start_ms_;
            if (dt < 80) open = 1.0f - dt / 80.0f;
            else if (dt < 160) open = (dt - 80) / 80.0f;
            else {
                blinking_ = false;
                next_blink_ms_ = now + Rand(2000, 5500);
                if (Rand(0, 5) == 0) next_blink_ms_ = now + 220;  // doble parpadeo
            }
        }

        // ---- Boca (volumen real de la voz) ----
        int lvl = g_cyborg_voice_level.load();
        g_cyborg_voice_level.store(std::max(0, lvl - 12));
        float target = (st == kDeviceStateSpeaking) ? lvl / 100.0f : 0.0f;
        mouth_level_ += (target - mouth_level_) * 0.6f;

        Render(st, mood, open);
        Present();
    }

    static Mood MoodFromEmotion(const char* e) {
        if (!e) return Mood::Neutral;
        std::string s(e);
        auto is = [&](std::initializer_list<const char*> l) {
            for (auto x : l) if (s == x) return true;
            return false;
        };
        if (is({"happy", "laughing", "funny", "relaxed", "winking", "cool", "confident", "silly", "delicious"})) return Mood::Happy;
        if (is({"loving", "kissy", "embarrassed"})) return Mood::Love;
        if (is({"sad", "crying"})) return Mood::Sad;
        if (is({"surprised", "shocked", "amazed"})) return Mood::Surprised;
        if (is({"angry"})) return Mood::Angry;
        if (is({"sleepy"})) return Mood::Sleepy;
        if (is({"thinking", "confused"})) return Mood::Thinking;
        return Mood::Neutral;
    }

    void ShowTextFor(int ms) { text_until_ms_.store(NowMs() + ms); }

public:
    using OledDisplay::OledDisplay;

    void SetupUI() override {
        OledDisplay::SetupUI();
        DisplayLockGuard lock(this);

        rgb_ = (uint16_t*)heap_caps_calloc(W * H, sizeof(uint16_t), MALLOC_CAP_SPIRAM);
        if (!rgb_) rgb_ = (uint16_t*)calloc(W * H, sizeof(uint16_t));
        memset(fb_, 0, sizeof(fb_));
        memset(prev_, 2, sizeof(prev_));

        dsc_.header.magic = LV_IMAGE_HEADER_MAGIC;
        dsc_.header.cf = LV_COLOR_FORMAT_RGB565;
        dsc_.header.w = W;
        dsc_.header.h = H;
        dsc_.header.stride = W * 2;
        dsc_.data_size = W * H * 2;
        dsc_.data = (const uint8_t*)rgb_;

        face_ = lv_image_create(lv_screen_active());
        lv_image_set_src(face_, &dsc_);
        lv_obj_set_pos(face_, 0, 0);
        lv_obj_set_size(face_, W, H);
        lv_obj_add_flag(face_, LV_OBJ_FLAG_HIDDEN);

        next_blink_ms_ = NowMs() + 2000;
        timer_ = lv_timer_create(TimerCb, 40, this);
    }

    bool SetEmotion(const char* emotion) override {
        mood_.store((int)MoodFromEmotion(emotion));
        return OledDisplay::SetEmotion(emotion);
    }

    void SetChatMessage(const char* role, const char* content) override {
        if (role && content && strcmp(role, "system") == 0 && content[0] != '\0') {
            ShowTextFor(6000);
        }
        OledDisplay::SetChatMessage(role, content);
    }

    void ShowNotification(const char* notification, int duration_ms = 3000) override {
        ShowTextFor(duration_ms);
        OledDisplay::ShowNotification(notification, duration_ms);
    }

    void ShowNotification(const std::string& notification, int duration_ms = 3000) override {
        ShowTextFor(duration_ms);
        OledDisplay::ShowNotification(notification, duration_ms);
    }
};

#endif  // __FACE_OLED_DISPLAY_H__
