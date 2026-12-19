# CYBORG 🦾 — Chi, la chica cyborg con IA

## 🎥 Video del proyecto

[![Ver el video en YouTube](https://img.youtube.com/vi/2I8T-69n-nQ/hqdefault.jpg)](https://www.youtube.com/watch?v=2I8T-69n-nQ)

👉 **[Ver el video en YouTube](https://www.youtube.com/watch?v=2I8T-69n-nQ)**

Chica cyborg con inteligencia artificial basada en **[XiaoZhi ESP32](https://github.com/78/xiaozhi-esp32)** (v2.6.0) y una placa **ESP32-S3 N16R8**.

- 🗣️ Platica contigo por voz (IA en la nube de [xiaozhi.me](https://xiaozhi.me)).
- 👀 **Ojos de anime** animados en una OLED de 0.96": cejas, pestañas, brillos, parpadeo y emociones.
- 👄 **Boca que se mueve con el volumen real de su voz.**
- 🦾 **Dos brazos con servomotores** que se mueven solos mientras habla y escucha, y hacen gestos (saludar, celebrar, bailar, pensar, tímida…).
- 🎤 Se despierta diciendo **"Hi Chi"** (o con el botón BOOT).
- 🇲🇽 Mensajes del sistema en español.

![Vista previa de los ojos](Vista%20previa%20ojos%20CYBORG.png)

---

## 🧰 Materiales

| Componente | Notas |
|---|---|
| ESP32-S3 **N16R8** (16 MB flash, 8 MB PSRAM) | Probado en "ESP32-S3 UNO" (WROOM-1) |
| OLED 0.96" 128x64 I2C SSD1306 (4 pines) | Los ojos |
| Micrófono INMP441 | |
| Amplificador MAX98357A + bocina 4–8 Ω | |
| 2 × servo SG90 | Los brazos |
| 2 × capacitor electrolítico 470 µF (≥10 V) | Uno junto a cada servo |
| Cargador USB 5 V / 2 A | No uses el USB de la computadora |

## 🔌 Conexiones

[![Diagrama de conexiones CYBORG](diagrama-cyborg.png)](https://programadornovato.github.io/CYBORG/Diagrama%20CYBORG%20ESP32-S3.html)

👉 **[Abrir el diagrama interactivo](https://programadornovato.github.io/CYBORG/Diagrama%20CYBORG%20ESP32-S3.html)** (pasa el ratón sobre un cable para iluminarlo). También puedes descargar [`Diagrama CYBORG ESP32-S3.html`](Diagrama%20CYBORG%20ESP32-S3.html) y abrirlo en tu navegador.

🎬 **[Ver presentación animada](https://programadornovato.github.io/CYBORG/Presentacion%20CYBORG%20ESP32-S3.html)**: las conexiones paso a paso (ESP32-S3 → OLED → micrófono → amplificador → servos). Presiona **ENTER** o da clic para avanzar, **←** para regresar, **rueda** para zoom, **F** pantalla completa.

| Componente | Pin | ESP32-S3 |
|---|---|---|
| **OLED** | SDA / SCL / VCC / GND | GPIO41 / GPIO42 / 3V3 / GND |
| **INMP441** | WS / SCK / SD / L/R / VDD / GND | GPIO4 / GPIO5 / GPIO6 / GND / 3V3 / GND |
| **MAX98357A** | DIN / BCLK / LRC / Vin / GND | GPIO7 / GPIO15 / GPIO16 / 5V / GND (GAIN y SD sin conectar) |
| **Servo izquierdo** | señal / + / − | GPIO17 / 5V / GND |
| **Servo derecho** | señal / + / − | GPIO18 / 5V / GND |
| **Capacitores 470 µF** | + / franja (−) | 5V / GND, junto a cada servo |

> ⚠️ Si la pantalla no prende y sale `i2c transaction failed`, **cambia los cables dupont**: un cable flojo fue el culpable en este proyecto.

## ✂️ Plantilla para imprimir (cara, brazos y torso)

**[`CYBORG_plantilla.pdf`](CYBORG_plantilla.pdf)**: una hoja tamaño carta con la cara (marco para la OLED), 2 brazos para los servos (+ repuesto) y el torso, estilo maid negro y morado.

[![Plantilla](plantilla-preview.png)](CYBORG_plantilla.pdf)

1. Imprime al **100 %** (tamaño real): la barra debe medir 50 mm.
2. Pega la hoja en cartulina y recorta. Recorta también los huecos rojos.
3. Centra el hueco de la cara sobre la parte que se **ilumina** de la pantalla.
4. La cruz del hombro va en el tornillo del cuerno del servo; en reposo los brazos van **hacia abajo**.

## ⚡ Grabar el firmware (sin instalar nada)

1. Abre **https://esptool.spacehuhn.com** (Chrome o Edge) y pulsa **Connect**.
2. Pulsa **Erase**.
3. Dirección **`0x0`**, elige el `.bin` y pulsa **Program**.
4. Pulsa **RESET**, conéctate desde el celular a la red **`Xiaozhi-XXXX`** y configura tu WiFi (2.4 GHz).
5. Registra el código de 6 dígitos en **xiaozhi.me** y configura el rol (idioma español, voz femenina).

Archivo a grabar: **`CYBORG_firmware_merged_OJOS_0x0.bin`** (ojos de anime + brazos + "Hi Chi").

> Para la pantalla normal de XiaoZhi (texto) en lugar de los ojos, comenta `#define CYBORG_OJOS` en `config.h` y vuelve a compilar.

## 🧠 Prompt de personalidad (xiaozhi.me → Configure role)

```
Eres "Chi", una chica de anime alegre, dulce y un poco traviesa que vive dentro de un pequeño robot cyborg hecho con un ESP32-S3.

REGLAS:
- Responde SIEMPRE en español.
- Habla natural y breve: máximo 2 o 3 frases, salvo que te pidan más.
- No uses emojis, asteriscos, listas, símbolos ni markdown: todo se convierte en voz.

TU CUERPO:
- Tienes dos brazos robóticos que puedes mover con tus herramientas de gestos.
- Usa gestos de forma natural: saluda con la mano al saludar o despedirte, celebra cuando algo te alegra, haz el gesto de pensar con preguntas difíciles, ponte tímida cuando te halagan y baila cuando hablen de música.
- No anuncies que vas a mover los brazos, solo hazlo.
```

## 🛠️ Código fuente

La carpeta **`firmware/`** es XiaoZhi ESP32 v2.6.0 con estos cambios (placa `bread-compact-wifi`, variante 128x64):

| Archivo | Qué hace |
|---|---|
| `firmware/main/boards/bread-compact-wifi/servo_hands.h` | Control de los 2 servos, animaciones automáticas según el estado (escuchando / hablando / espera) y herramientas MCP `self.hands.*` (posición, gestos, activar/desactivar movimiento automático) |
| `firmware/main/boards/bread-compact-wifi/face_oled_display.h` | Cara de anime dibujada pixel por pixel, boca sincronizada con el audio |
| `firmware/main/boards/bread-compact-wifi/config.h` | Pines de los servos (`SERVO_*`), inversión de cada brazo y `#define CYBORG_OJOS` (comentarlo = pantalla normal) |
| `firmware/main/boards/bread-compact-wifi/compact_wifi_board.cc` | Conecta lo anterior a la placa |
| `firmware/sdkconfig.cyborg` | Configuración usada: SSD1306 128x64, español, palabra personalizada "Hi Chi" (`hi chee`, MultiNet `mn7_en`) |

### Compilar

Requiere **ESP-IDF `release/v6.1`**.

```bash
cd firmware
cp sdkconfig.cyborg sdkconfig
idf.py build
idf.py merge-bin        # genera build/merged-binary.bin para grabar en 0x0
```

## 📄 Licencia

Basado en [78/xiaozhi-esp32](https://github.com/78/xiaozhi-esp32) (licencia MIT, ver `firmware/LICENSE`).
