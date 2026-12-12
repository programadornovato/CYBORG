#ifndef __SERVO_HANDS_H__
#define __SERVO_HANDS_H__

// Control de 2 servos (brazo izquierdo y derecho) para una chica cyborg.
// Expone herramientas MCP para que el asistente mueva los brazos y haga gestos.
//
// Convención de ángulos (antes de invertir): 0 = brazo abajo, 180 = brazo arriba.
// Si un servo se mueve al revés, cambia SERVO_LEFT_INVERT / SERVO_RIGHT_INVERT en config.h.

#include "mcp_server.h"
#include "application.h"
#include "device_state.h"

#include <driver/ledc.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

class ServoHands {
private:
    static constexpr const char* TAG = "ServoHands";
    static constexpr ledc_timer_t kTimer = LEDC_TIMER_1;
    static constexpr ledc_channel_t kChanLeft = LEDC_CHANNEL_1;
    static constexpr ledc_channel_t kChanRight = LEDC_CHANNEL_2;
    static constexpr ledc_timer_bit_t kResolution = LEDC_TIMER_14_BIT;
    static constexpr int kFreqHz = 50;
    static constexpr int kStepMs = 20;

    struct Frame {
        int left;
        int right;
        int ms;  // tiempo para llegar a esta posición
    };

    struct Command {
        Frame frames[24];
        int count;
    };

    gpio_num_t pin_left_;
    gpio_num_t pin_right_;
    bool invert_left_;
    bool invert_right_;
    int min_us_;
    int max_us_;
    float cur_left_ = 0;
    float cur_right_ = 0;
    QueueHandle_t queue_ = nullptr;
    std::atomic<bool> auto_enabled_{true};
    uint32_t next_fidget_ms_ = 0;

    uint32_t AngleToDuty(float angle, bool invert) {
        angle = std::clamp(angle, 0.0f, 180.0f);
        if (invert) angle = 180.0f - angle;
        float us = min_us_ + (max_us_ - min_us_) * angle / 180.0f;
        // periodo de 20 ms = 2^14 cuentas
        return (uint32_t)(us * (1 << 14) / 20000.0f);
    }

    void Write(float left, float right) {
        ledc_set_duty(LEDC_LOW_SPEED_MODE, kChanLeft, AngleToDuty(left, invert_left_));
        ledc_update_duty(LEDC_LOW_SPEED_MODE, kChanLeft);
        ledc_set_duty(LEDC_LOW_SPEED_MODE, kChanRight, AngleToDuty(right, invert_right_));
        ledc_update_duty(LEDC_LOW_SPEED_MODE, kChanRight);
        cur_left_ = left;
        cur_right_ = right;
    }

    static uint32_t NowMs() { return (uint32_t)(esp_timer_get_time() / 1000); }
    static int Rand(int lo, int hi) { return lo + (int)(esp_random() % (uint32_t)(hi - lo + 1)); }
    static DeviceState State() { return Application::GetInstance().GetDeviceState(); }

    // ¿Hay que interrumpir? (orden nueva de la IA, cambio de estado o animación apagada)
    bool ShouldAbort(int watch_state) {
        if (uxQueueMessagesWaiting(queue_) > 0) return true;
        if (watch_state >= 0) {
            if (!auto_enabled_.load()) return true;
            if ((int)State() != watch_state) return true;
        }
        return false;
    }

    // Mueve suavemente a la posición indicada. Devuelve false si se interrumpió.
    bool MoveTo(int left, int right, int ms, int watch_state = -1) {
        int steps = std::max(1, ms / kStepMs);
        float l0 = cur_left_, r0 = cur_right_;
        for (int i = 1; i <= steps; i++) {
            float t = (float)i / steps;
            t = t * t * (3 - 2 * t);  // suavizado (ease in/out)
            Write(l0 + (left - l0) * t, r0 + (right - r0) * t);
            vTaskDelay(pdMS_TO_TICKS(kStepMs));
            if (ShouldAbort(watch_state)) return false;
        }
        return true;
    }

    // Espera sin moverse (se puede interrumpir)
    bool Hold(int ms, int watch_state) {
        for (int t = 0; t < ms; t += kStepMs) {
            vTaskDelay(pdMS_TO_TICKS(kStepMs));
            if (ShouldAbort(watch_state)) return false;
        }
        return true;
    }

    bool NearRest() const { return cur_left_ < 3 && cur_right_ < 3; }

    static void TaskEntry(void* arg) {
        static_cast<ServoHands*>(arg)->TaskLoop();
    }

    // ---------------- Animaciones automáticas ----------------

    // Saludo rápido al empezar una conversación ("Hi Chi" o BOOT)
    void AutoGreet() {
        int L = (int)cur_left_;
        if (!MoveTo(L, 140, 400)) return;
        for (int i = 0; i < 2; i++) {
            if (!MoveTo(L, 110, 220)) return;
            if (!MoveTo(L, 150, 220)) return;
        }
        MoveTo(L, 60, 400);
    }

    // Mientras ella habla: gesticular suave y al azar, como al platicar
    void AutoTalk() {
        const int st = kDeviceStateSpeaking;
        int L, R, r = Rand(0, 99);
        if (r < 55) {            // las dos manos acompañan la frase
            L = Rand(10, 55); R = Rand(10, 55);
        } else if (r < 78) {     // énfasis con la mano derecha
            L = Rand(5, 25);  R = Rand(60, 110);
        } else if (r < 95) {     // énfasis con la mano izquierda
            L = Rand(60, 110); R = Rand(5, 25);
        } else {                 // momento muy expresivo
            L = Rand(80, 120); R = Rand(80, 120);
        }
        if (!MoveTo(L, R, Rand(350, 800), st)) return;
        Hold(Rand(150, 500), st);
    }

    // Mientras te escucha: postura atenta (mano a la barbilla) con un leve balanceo
    void AutoListen() {
        const int st = kDeviceStateListening;
        if (std::abs(cur_right_ - 70) > 10 || std::abs(cur_left_ - 15) > 10) {
            MoveTo(15, 70, 600, st);
            return;
        }
        if (!MoveTo(Rand(12, 20), Rand(64, 76), 1000, st)) return;
        Hold(Rand(400, 900), st);
    }

    // En espera: brazos abajo y, de vez en cuando, un movimiento pequeño
    void AutoIdle() {
        const int st = kDeviceStateIdle;
        if (!NearRest()) {
            MoveTo(0, 0, 800, st);
            return;
        }
        if ((int32_t)(NowMs() - next_fidget_ms_) >= 0) {
            next_fidget_ms_ = NowMs() + Rand(20000, 45000);
            int a = Rand(18, 35);
            if (Rand(0, 1)) {
                if (MoveTo(a, 0, 600, st) && Hold(300, st)) MoveTo(0, 0, 600, st);
            } else {
                if (MoveTo(0, a, 600, st) && Hold(300, st)) MoveTo(0, 0, 600, st);
            }
        }
    }

    void TaskLoop() {
        Command cmd;
        DeviceState prev = kDeviceStateUnknown;
        vTaskDelay(pdMS_TO_TICKS(3000));  // esperar a que la aplicación termine de arrancar
        next_fidget_ms_ = NowMs() + 30000;
        while (true) {
            // 1) Gestos pedidos por la IA: tienen prioridad
            if (xQueueReceive(queue_, &cmd, pdMS_TO_TICKS(40)) == pdTRUE) {
                for (int i = 0; i < cmd.count; i++) {
                    if (!MoveTo(cmd.frames[i].left, cmd.frames[i].right, cmd.frames[i].ms)) break;
                }
                continue;
            }

            // 2) Animación automática según lo que esté haciendo
            DeviceState st = State();
            bool nueva_conversacion = prev == kDeviceStateIdle &&
                (st == kDeviceStateConnecting || st == kDeviceStateListening);
            prev = st;
            if (!auto_enabled_.load()) continue;

            if (nueva_conversacion) {
                AutoGreet();
                continue;
            }
            switch (st) {
                case kDeviceStateSpeaking:  AutoTalk();   break;
                case kDeviceStateListening: AutoListen(); break;
                case kDeviceStateIdle:      AutoIdle();   break;
                default:
                    if (!NearRest()) MoveTo(0, 0, 700, (int)st);
                    break;
            }
        }
    }

    void Send(const std::vector<Frame>& frames) {
        Command cmd;
        cmd.count = std::min<int>(frames.size(), 24);
        for (int i = 0; i < cmd.count; i++) cmd.frames[i] = frames[i];
        xQueueOverwrite(queue_, &cmd);
    }

    // Repite un par de posiciones varias veces
    static void Repeat(std::vector<Frame>& f, Frame a, Frame b, int times) {
        for (int i = 0; i < times; i++) {
            f.push_back(a);
            f.push_back(b);
        }
    }

    bool Gesture(const std::string& name, float speed) {
        auto ms = [speed](int base) { return std::max(kStepMs, (int)(base / speed)); };
        std::vector<Frame> f;
        int L = (int)cur_left_, R = (int)cur_right_;

        if (name == "wave_right") {            // saludar con la mano derecha
            f.push_back({L, 150, ms(500)});
            Repeat(f, {L, 120, ms(250)}, {L, 170, ms(250)}, 3);
            f.push_back({L, 0, ms(600)});
        } else if (name == "wave_left") {      // saludar con la mano izquierda
            f.push_back({150, R, ms(500)});
            Repeat(f, {120, R, ms(250)}, {170, R, ms(250)}, 3);
            f.push_back({0, R, ms(600)});
        } else if (name == "wave_both") {      // saludar con las dos manos
            f.push_back({150, 150, ms(500)});
            Repeat(f, {120, 170, ms(250)}, {170, 120, ms(250)}, 3);
            f.push_back({0, 0, ms(600)});
        } else if (name == "celebrate") {      // ¡hurra! brazos arriba
            f.push_back({170, 170, ms(400)});
            Repeat(f, {140, 140, ms(200)}, {175, 175, ms(200)}, 3);
            f.push_back({0, 0, ms(700)});
        } else if (name == "clap") {           // aplaudir / emoción
            f.push_back({90, 90, ms(400)});
            Repeat(f, {60, 60, ms(150)}, {110, 110, ms(150)}, 4);
            f.push_back({0, 0, ms(600)});
        } else if (name == "dance") {          // bailar
            Repeat(f, {150, 30, ms(350)}, {30, 150, ms(350)}, 4);
            f.push_back({0, 0, ms(600)});
        } else if (name == "think") {          // pensar: mano derecha a la barbilla
            f.push_back({L, 120, ms(800)});
            f.push_back({L, 120, ms(1500)});
            f.push_back({L, 0, ms(800)});
        } else if (name == "point") {          // señalar al frente
            f.push_back({L, 90, ms(500)});
            f.push_back({L, 90, ms(1500)});
            f.push_back({L, 0, ms(600)});
        } else if (name == "shy") {            // tímida: manos a la cara
            f.push_back({110, 110, ms(900)});
            f.push_back({110, 110, ms(1500)});
            f.push_back({0, 0, ms(900)});
        } else if (name == "hug") {            // abrazo: brazos abiertos
            f.push_back({90, 90, ms(700)});
            f.push_back({90, 90, ms(1500)});
            f.push_back({0, 0, ms(700)});
        } else if (name == "shrug") {          // "no sé": encoger hombros
            f.push_back({50, 50, ms(300)});
            f.push_back({50, 50, ms(600)});
            f.push_back({0, 0, ms(400)});
        } else if (name == "rest") {           // descansar: brazos abajo
            f.push_back({0, 0, ms(700)});
        } else {
            return false;
        }
        Send(f);
        return true;
    }

public:
    ServoHands(gpio_num_t pin_left, gpio_num_t pin_right, bool invert_left, bool invert_right,
               int min_us = 500, int max_us = 2500)
        : pin_left_(pin_left), pin_right_(pin_right), invert_left_(invert_left),
          invert_right_(invert_right), min_us_(min_us), max_us_(max_us) {
        ledc_timer_config_t timer = {};
        timer.speed_mode = LEDC_LOW_SPEED_MODE;
        timer.duty_resolution = kResolution;
        timer.timer_num = kTimer;
        timer.freq_hz = kFreqHz;
        timer.clk_cfg = LEDC_AUTO_CLK;
        ESP_ERROR_CHECK(ledc_timer_config(&timer));

        ledc_channel_config_t ch = {};
        ch.speed_mode = LEDC_LOW_SPEED_MODE;
        ch.timer_sel = kTimer;
        ch.duty = AngleToDuty(0, invert_left_);
        ch.hpoint = 0;
        ch.channel = kChanLeft;
        ch.gpio_num = pin_left_;
        ESP_ERROR_CHECK(ledc_channel_config(&ch));
        ch.channel = kChanRight;
        ch.gpio_num = pin_right_;
        ch.duty = AngleToDuty(0, invert_right_);
        ESP_ERROR_CHECK(ledc_channel_config(&ch));
        cur_left_ = cur_right_ = 0;

        queue_ = xQueueCreate(1, sizeof(Command));
        xTaskCreate(TaskEntry, "servo_hands", 4096, this, 3, nullptr);
        ESP_LOGI(TAG, "Servos listos: izquierdo GPIO%d, derecho GPIO%d", pin_left_, pin_right_);

        auto& mcp = McpServer::GetInstance();

        mcp.AddTool("self.hands.get_position",
            "Get the current angle of the robot's left and right arms (0 = arm down, 180 = arm fully raised).",
            PropertyList(), [this](const PropertyList&) -> ReturnValue {
                return "{\"left\": " + std::to_string((int)cur_left_) +
                       ", \"right\": " + std::to_string((int)cur_right_) + "}";
            });

        mcp.AddTool("self.hands.set_position",
            "Move the robot's arms to a specific position. You are a cyborg girl with two arms "
            "driven by servos. Angles: 0 = arm down at the side, 90 = arm straight forward, "
            "180 = arm fully raised. 'speed' 1-10 (5 = normal).",
            PropertyList({
                Property("left", kPropertyTypeInteger, 0, 180),
                Property("right", kPropertyTypeInteger, 0, 180),
                Property("speed", kPropertyTypeInteger, 5, 1, 10),
            }),
            [this](const PropertyList& p) -> ReturnValue {
                int l = p["left"].value<int>();
                int r = p["right"].value<int>();
                int s = p["speed"].value<int>();
                float dist = std::max(std::abs(l - cur_left_), std::abs(r - cur_right_));
                int ms = std::max(200, (int)(dist * 8 * 5 / s));
                Send({{l, r, ms}});
                return true;
            });

        mcp.AddTool("self.hands.set_auto_motion",
            "Turn the automatic arm animation on or off. When on (default), the arms move by "
            "themselves: a small wave when a conversation starts, natural hand movements while "
            "speaking, an attentive pose while listening and small idle movements. Turn it off "
            "if the user asks you to keep your arms still; turn it on again if asked to move freely.",
            PropertyList({
                Property("enabled", kPropertyTypeBoolean),
            }),
            [this](const PropertyList& p) -> ReturnValue {
                bool on = p["enabled"].value<bool>();
                auto_enabled_.store(on);
                if (!on) Send({{0, 0, 700}});
                ESP_LOGI(TAG, "Animacion automatica: %s", on ? "ON" : "OFF");
                return true;
            });

        mcp.AddTool("self.hands.gesture",
            "Make a body gesture with the robot's arms. Use it naturally while talking to "
            "express emotions. Available gestures: "
            "wave_right (greet / say hi or bye with right hand), "
            "wave_left (greet with left hand), "
            "wave_both (excited greeting with both hands), "
            "celebrate (arms up, hooray, happy news), "
            "clap (excitement, applause), "
            "dance (dancing, music, very happy), "
            "think (thinking, considering a question), "
            "point (pointing forward, 'you' or 'look'), "
            "shy (shy, embarrassed, being complimented), "
            "hug (open arms, hug, welcome), "
            "shrug (I don't know), "
            "rest (put both arms down). "
            "'speed' 1-10 (5 = normal).",
            PropertyList({
                Property("name", kPropertyTypeString),
                Property("speed", kPropertyTypeInteger, 5, 1, 10),
            }),
            [this](const PropertyList& p) -> ReturnValue {
                std::string name = p["name"].value<std::string>();
                float speed = p["speed"].value<int>() / 5.0f;
                if (!Gesture(name, speed)) {
                    return "{\"error\": \"unknown gesture\"}";
                }
                return true;
            });
    }
};

#endif  // __SERVO_HANDS_H__
