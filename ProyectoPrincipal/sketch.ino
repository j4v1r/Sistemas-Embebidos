// =====================================================
//  Smart Power Node - Simulación en Wokwi (ESP32)
//  Monitoreo de consumo y corte automático por inactividad
// =====================================================
#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ---------- Red y MQTT ----------
const char* WIFI_SSID    = "Wokwi-GUEST";      // Red simulada de Wokwi
const char* WIFI_PASS    = "";
const char* MQTT_HOST    = "broker.hivemq.com";
const uint16_t MQTT_PORT = 1883;
const char* TOPIC_DATOS  = "energia/nodo1/datos";   // Cambia el prefijo para evitar colisiones
const char* TOPIC_RELE   = "energia/nodo1/rele";

// ---------- Pines ----------
const int PIN_CT     = 34;   // Entrada analógica ADC1 (sensor de corriente / potenciómetro)
const int PIN_PIR    = 27;   // Sensor de presencia
const int PIN_BTN    = 25;   // Botón de anulación manual (override)
const int PIN_RELE   = 26;   // Salida al relé
const int OLED_ADDR  = 0x3C;

// Módulo relé de Wokwi: activo en HIGH, inactivo en LOW
const int RELE_ON  = HIGH;
const int RELE_OFF = LOW;

// ---------- Parámetros ----------
#define SIMULAR_CT 1               // 1 = potenciómetro + senoidal simulada; 0 = SCT-013 real
const float V_LINEA      = 120.0f; // V RMS
const float FP           = 0.95f;  // Factor de potencia estimado
const float CT_RATIO     = 30.0f;  // A por voltio (SCT-013-030: 30 A / 1 V)
const float I_MIN        = 0.30f;  // A, umbral de consumo de trabajo activo
const unsigned long T_TIMEOUT = 30000;  // ms sin actividad antes de estado PREVENTIVO (demo)
const unsigned long T_AVISO   = 10000;  // ms de aviso antes del corte

enum Estado { ACTIVO = 0, PREVENTIVO = 1, CORTE = 2 };
const char* NOMBRES_ESTADO[] = { "ACTIVO", "PREVENTIVO", "CORTE" };

// ---------- Estado compartido entre núcleos ----------
struct Compartido {
  float irms = 0, potencia = 0, kwh = 0;
  bool presencia = false, rele = true, manual = false;
  bool wifiOk = false, mqttOk = false;
  Estado estado = ACTIVO;
  int cmd = 0;                  // Comando remoto: 0 ninguno, 1 ON, 2 OFF, 3 AUTO
  int btnEvt = 0;               // 0 ninguno, 1 corto, 2 largo
};
Compartido S;
SemaphoreHandle_t mtx;

WiFiClient espClient;
PubSubClient mqtt(espClient);
Adafruit_SSD1306 oled(128, 64, &Wire, -1);

// ---------- Medición: Irms sobre ventana de 200 ms a ~1 kHz ----------
float leerIrms() {
  const int N = 200;
  double suma = 0, suma2 = 0;
  unsigned long t0 = micros();

  for (int i = 0; i < N; i++) {
    float muestra;
#if SIMULAR_CT
    // El potenciómetro define la amplitud de la corriente (0 a ~10 A)
    float amp = analogRead(PIN_CT) / 4095.0f * 600.0f;   // Amplitud en cuentas ADC
    float t = (micros() - t0) * 1e-6f;
    muestra = 2048.0f + amp * sinf(2.0f * PI * 60.0f * t);
#else
    muestra = analogRead(PIN_CT);
#endif
    suma  += muestra;
    suma2 += (double)muestra * muestra;
    delay(1);   // ~1 kHz de muestreo
  }

  double media = suma / N;
  double varianza = suma2 / N - media * media;   // Quita el offset de 1.65 V automáticamente
  if (varianza < 0) varianza = 0;
  float vRms = sqrtf((float)varianza) * (3.3f / 4095.0f);
  return vRms * CT_RATIO;   // Irms en A
}

// ---------- Pantalla OLED ----------
void mostrarOLED(const Compartido& s) {
  char buf[32];
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  oled.setCursor(0, 0);
  oled.println("Smart Power Node");
  snprintf(buf, sizeof(buf), "I:%.2fA  P:%.0fW", s.irms, s.potencia);
  oled.println(buf);
  snprintf(buf, sizeof(buf), "kWh: %.5f", s.kwh);
  oled.println(buf);
  snprintf(buf, sizeof(buf), "Presencia: %s", s.presencia ? "SI" : "NO");
  oled.println(buf);
  snprintf(buf, sizeof(buf), "Modo: %s", s.manual ? "MANUAL" : "AUTOMATICO");
  oled.println(buf);
  snprintf(buf, sizeof(buf), "Estado: %s", NOMBRES_ESTADO[s.estado]);
  oled.println(buf);
  snprintf(buf, sizeof(buf), "Rele:%s WiFi:%s MQ:%s",
           s.rele ? "ON" : "OFF", s.wifiOk ? "OK" : "--", s.mqttOk ? "OK" : "--");
  oled.println(buf);
  oled.display();
}

// ---------- NÚCLEO 1: adquisición y lógica de control (FSM) ----------
void tareaControl(void*) {
  unsigned long lastActive = millis();
  unsigned long warnStart = 0, lastDisplay = 0, lastT = millis(), lastBtn = 0;

  for (;;) {
    float I = leerIrms();                     // Tarda ~200 ms
    bool pres = digitalRead(PIN_PIR) == HIGH;
    unsigned long now = millis();
    float dt = (now - lastT) / 1000.0f;
    lastT = now;

    xSemaphoreTake(mtx, portMAX_DELAY);

    S.irms = I;
    S.presencia = pres;
    S.potencia = V_LINEA * I * FP;
    S.kwh += S.potencia * dt / 3.6e6f;        // W·s -> kWh

    // Botón: primera pulsación entra en manual y alterna; segunda vuelve a automático
    if (S.btnEvt) {
        int evt = S.btnEvt;
        S.btnEvt = 0;

        if (evt == 2) {                       // Larga: volver a automático
            S.manual = false;
            S.estado = S.rele ? ACTIVO : CORTE; // Conserva el estado actual del relé
            lastActive = now;
        } else if (evt == 1) {                // Corta
            if (!S.manual) {
            S.manual = true;                  // Entra en manual SIN tocar el relé
            } else {
            S.rele = !S.rele;                 // En manual, alterna ON/OFF
            }
            S.estado = S.rele ? ACTIVO : CORTE;
        }
    }

    // Comando remoto por MQTT
    if (S.cmd) {
        if (S.cmd == 3) {                     // AUTO: conserva el estado del relé
            S.manual = false;
            S.estado = S.rele ? ACTIVO : CORTE;
            lastActive = now;
        } else if (S.cmd == 1) {              // ON
            S.manual = true;
            S.rele = true;
            S.estado = ACTIVO;
        } else if (S.cmd == 2) {              // OFF
            S.manual = true;
            S.rele = false;
            S.estado = CORTE;
        }
        S.cmd = 0;
    }

    // Máquina de estados automática (solo si no hay override)
    if (!S.manual) {
      bool actividad = pres && I >= I_MIN;

      switch (S.estado) {
        case ACTIVO:
          if (actividad) lastActive = now;
          if (now - lastActive >= T_TIMEOUT) { S.estado = PREVENTIVO; warnStart = now; }
          break;

        case PREVENTIVO:
          if (actividad) { S.estado = ACTIVO; lastActive = now; }
          else if (now - warnStart >= T_AVISO) { S.estado = CORTE; }
          break;

        case CORTE:
          if (pres) { S.estado = ACTIVO; lastActive = now; }   // El usuario regresó
          break;
      }
      S.rele = (S.estado != CORTE);
    }

    digitalWrite(PIN_RELE, S.rele ? RELE_ON : RELE_OFF);

    Compartido copia = S;
    xSemaphoreGive(mtx);

    if (now - lastDisplay >= 500) {
      mostrarOLED(copia);
      lastDisplay = now;
      Serial.printf("I=%.2fA P=%.0fW kWh=%.5f pres=%d estado=%s rele=%d\n",
                    copia.irms, copia.potencia, copia.kwh, copia.presencia,
                    NOMBRES_ESTADO[copia.estado], copia.rele);
    }
  }
}

// ---------- Callback MQTT (se ejecuta en el núcleo 0) ----------
void alRecibir(char* topic, byte* payload, unsigned int len) {
  String msg;
  msg.reserve(len);
  for (unsigned int i = 0; i < len; i++) msg += (char)payload[i];
  msg.trim();
  msg.toUpperCase();

  int cmd = 0;
  if (msg == "ON")        cmd = 1;
  else if (msg == "OFF")  cmd = 2;
  else if (msg == "AUTO") cmd = 3;

  xSemaphoreTake(mtx, portMAX_DELAY);
  if (cmd) S.cmd = cmd;
  xSemaphoreGive(mtx);
}

// ---------- Publicación de telemetría JSON ----------
void publicar(const Compartido& s) {
  JsonDocument doc;
  doc["irms"]      = round(s.irms * 100) / 100.0;
  doc["potencia"]  = round(s.potencia);
  doc["kwh"]       = s.kwh;
  doc["presencia"] = s.presencia;
  doc["rele"]      = s.rele;
  doc["estado"]    = NOMBRES_ESTADO[s.estado];
  char buf[256];
  size_t n = serializeJson(doc, buf);
  mqtt.publish(TOPIC_DATOS, buf, n);
}

// ---------- NÚCLEO 0: Wi-Fi y MQTT (no bloquea el control) ----------
void tareaRed(void*) {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS, 6);
  Serial.println("Conectando a Wokwi-GUEST...");
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(alRecibir);

  unsigned long ultimoIntento = 0, ultimaPub = 0;

  for (;;) {
    unsigned long now = millis();
    bool wifi = WiFi.status() == WL_CONNECTED;
    bool mq = false;

    if (!wifi) {
      if (now - ultimoIntento > 5000) { ultimoIntento = now; WiFi.reconnect(); }
    } else if (!mqtt.connected()) {
      if (now - ultimoIntento > 5000) {
        ultimoIntento = now;
        if (mqtt.connect("smart-power-nodo1")) {
            Serial.println("MQTT conectado correctamente");
            mqtt.subscribe(TOPIC_RELE);
        } else {
            Serial.print("Error MQTT. Codigo: ");
            Serial.println(mqtt.state());
        }
      }
    } else {
      mqtt.loop();
      mq = true;
      if (now - ultimaPub >= 2000) {
        ultimaPub = now;
        Compartido copia;
        xSemaphoreTake(mtx, portMAX_DELAY);
        copia = S;
        xSemaphoreGive(mtx);
        publicar(copia);
      }
    }

    xSemaphoreTake(mtx, portMAX_DELAY);
    S.wifiOk = wifi;
    S.mqttOk = mq;
    xSemaphoreGive(mtx);

    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

void tareaBoton(void*) {
  bool prev = digitalRead(PIN_BTN);   // Reposo: HIGH (pull-up)
  bool presionado = false;
  unsigned long tInicio = 0;

  for (;;) {
    bool actual = digitalRead(PIN_BTN);
    unsigned long now = millis();

    // Flanco de bajada: el botón se presionó
    if (prev == HIGH && actual == LOW) {
      presionado = true;
      tInicio = now;
    }

    // Flanco de subida: el botón se soltó
    if (prev == LOW && actual == HIGH && presionado) {
      presionado = false;
      unsigned long duracion = now - tInicio;

      if (duracion >= 50) {                     // Antirrebote mínimo
        int evt = (duracion >= 1500) ? 2 : 1;   // 2 = largo, 1 = corto
        xSemaphoreTake(mtx, portMAX_DELAY);
        S.btnEvt = evt;
        xSemaphoreGive(mtx);
        Serial.println(evt == 2 ? "Boton: pulsacion larga" : "Boton: pulsacion corta");
      }
    }

    prev = actual;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ---------- Setup ----------
void setup() {
  Serial.begin(115200);

  pinMode(PIN_PIR, INPUT);
  pinMode(PIN_BTN, INPUT_PULLUP);
  pinMode(PIN_RELE, OUTPUT);
  digitalWrite(PIN_RELE, RELE_ON);

  Wire.begin(21, 22);
  if (!oled.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println("OLED no encontrada");
  }
  oled.clearDisplay();
  oled.display();

  mtx = xSemaphoreCreateMutex();

  xTaskCreatePinnedToCore(tareaBoton, "boton", 2048, NULL, 3, NULL, 0);
  xTaskCreatePinnedToCore(tareaControl, "control", 8192, NULL, 2, NULL, 1);
  xTaskCreatePinnedToCore(tareaRed,     "red",     8192, NULL, 1, NULL, 0);
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));   // Todo corre en las tareas de FreeRTOS
}