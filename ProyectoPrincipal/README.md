# Smart Power Node – Monitoreo de consumo y corte automático por inactividad

Proyecto en **ESP32** (simulado en Wokwi) que mide el consumo de una carga, detecta si hay presencia de una persona, corta la alimentación cuando el espacio lleva un tiempo sin actividad y permite controlar el relé desde un botón o por MQTT. Los datos se muestran en una pantalla OLED y se publican en un broker MQTT.

**Simulación:** [https://wokwi.com/projects/483252458061088769](https://wokwi.com/projects/483252458061088769)

## Objetivo

- Medir la corriente RMS de una carga y estimar su potencia y energía consumida (kWh).
- Apagar automáticamente la carga cuando no hay presencia ni consumo de trabajo durante un tiempo determinado.
- Permitir la anulación manual desde un botón físico y desde MQTT.
- Mostrar el estado del sistema en una pantalla OLED y publicar telemetría en formato JSON.
- Separar las tareas en varios hilos de FreeRTOS repartidos en los dos núcleos del ESP32.

## Requisitos

**Hardware (o equivalente en Wokwi)**
- ESP32 DevKit
- Potenciómetro (simula el sensor de corriente SCT-013)
- Sensor PIR (presencia)
- Pulsador con resistencia pull-up interna
- Módulo relé (activo en HIGH)
- Pantalla OLED SSD1306 de 128×64 con interfaz I2C

**Librerías**
- `WiFi` (incluida en el core de ESP32)
- `PubSubClient` (cliente MQTT)
- `ArduinoJson` (versión 7, por el uso de `JsonDocument`)
- `Adafruit GFX Library` y `Adafruit SSD1306`

## Conexiones

| Componente | Pin del ESP32 | Notas |
|---|---|---|
| Sensor de corriente (potenciómetro) | GPIO 34 | Entrada analógica ADC1 |
| Sensor PIR | GPIO 27 | Entrada digital |
| Pulsador | GPIO 25 | Con `INPUT_PULLUP`; al otro extremo, GND |
| Relé | GPIO 26 | Salida; activo en HIGH en Wokwi |
| OLED SSD1306 | GPIO 21 (SDA) y GPIO 22 (SCL) | Dirección I2C `0x3C` |

## Estructura del código

El sketch se organiza en:

- **Configuración:** red Wi-Fi, broker MQTT, temas, pines y parámetros de funcionamiento.
- **Medición:** función `leerIrms()` que calcula la corriente RMS.
- **Visualización:** función `mostrarOLED()`.
- **Tareas de FreeRTOS:** `tareaControl`, `tareaRed` y `tareaBoton`.
- **Comunicación:** callback `alRecibir()` para comandos MQTT y función `publicar()` para la telemetría.

## Cómo funciona

### 1. Medición de corriente

La función `leerIrms()` toma 200 muestras aproximadamente a 1 kHz (una por milisegundo) durante unos 200 ms. Con cada muestra acumula la suma y la suma de cuadrados, y calcula la varianza. Restar la media elimina automáticamente el desfase de 1.65 V del ADC, así que no hace falta calibrar el offset.

La raíz de la varianza se convierte a voltios y después a amperios con la relación del sensor:

```
Irms = (√varianza × 3.3 / 4095) × CT_RATIO
```

Con `CT_RATIO = 30` se corresponde al SCT-013-030 (30 A por cada voltio).

Con `SIMULAR_CT = 1`, el potenciómetro define la amplitud de una senoidal de 60 Hz generada por software, de modo que girar el potenciómetro cambia la corriente simulada. Con `SIMULAR_CT = 0` se lee directamente el sensor real.

### 2. Cálculos de potencia y energía

- **Potencia aparente activa:** `P = V × I × FP`, con `V = 120 V` y `FP = 0.95`.
- **Energía:** se acumula en cada ciclo de control, `kWh += P × dt / 3.6×10⁶`, pasando de W·s a kWh.

### 3. Máquina de estados automática

La tarea de control mantiene un temporizador de actividad. Se considera que hay actividad cuando la presencia está detectada **y** la corriente es igual o mayor que `I_MIN = 0.30 A`.

| Estado | Qué ocurre |
|---|---|
| **ACTIVO** | Si hay actividad, reinicia el temporizador. Si pasan 30 s (`T_TIMEOUT`) sin actividad, pasa a PREVENTIVO. |
| **PREVENTIVO** | Si vuelve la actividad, regresa a ACTIVO. Si pasan 10 s (`T_AVISO`) sin actividad, pasa a CORTE. |
| **CORTE** | El relé se apaga. Si el PIR detecta presencia, vuelve a ACTIVO. |

El relé se controla según el estado: está encendido en ACTIVO y PREVENTIVO, y apagado en CORTE.

Los tiempos de 30 s y 10 s son valores de demostración; en una instalación real se ajustan.

### 4. Anulación manual

El pulsador tiene dos modos de pulsación, medidos por la tarea `tareaBoton`:

- **Pulsación corta (50 ms a 1.5 s):**
  - La primera vez entra en modo **MANUAL** sin cambiar el relé.
  - Las siguientes veces alternan el relé entre ON y OFF.
- **Pulsación larga (≥ 1.5 s):** vuelve al modo **AUTOMÁTICO**.

Mientras el modo manual esté activo, la máquina de estados automática no actúa sobre el relé.

### 5. Control remoto por MQTT

La tarea `tareaRed` se suscribe al tema `energia/nodo1/rele`. Acepta tres comandos (no distingue mayúsculas de minúsculas):

| Mensaje | Efecto |
|---|---|
| `ON` | Modo manual y relé encendido |
| `OFF` | Modo manual y relé apagado |
| `AUTO` | Vuelve al modo automático |

### 6. Telemetría

Cada 2 segundos se publica en `energia/nodo1/datos` un JSON como este:

```json
{"irms":2.15,"potencia":246,"kwh":0.00012,"presencia":true,"rele":true,"estado":"ACTIVO"}
```

### 7. Pantalla OLED y puerto serie

Cada 500 ms la OLED muestra la corriente, la potencia, la energía, la presencia, el modo, el estado, el estado del relé y de la conexión Wi-Fi y MQTT. El mismo ciclo imprime una línea en el monitor serie.

## Arquitectura de tareas FreeRTOS

El código crea tres tareas con `xTaskCreatePinnedToCore`:

| Tarea | Núcleo | Prioridad | Pila | Función |
|---|---|---|---|---|
| `boton` | 0 | 3 | 2048 | Detecta pulsaciones con antirrebote de 50 ms |
| `control` | 1 | 2 | 8192 | Mide la corriente, calcula potencia y energía, ejecuta la máquina de estados y controla el relé |
| `red` | 0 | 1 | 8192 | Gestiona Wi-Fi y MQTT, recibe comandos y publica telemetría |

El `loop()` solo duerme y no hace nada, porque todo el trabajo lo hacen las tareas.

**Sincronización:** las tareas comparten la estructura `Compartido S`. Todos los accesos se hacen dentro de un **mutex** (`xSemaphoreTake` / `xSemaphoreGive`). Cuando hace falta usar los datos sin bloquear el mutex (por ejemplo, para dibujar la OLED o publicar), la tarea copia la estructura y libera el mutex antes de trabajar con la copia.

**Por qué varios núcleos:** la tarea de control tarda unos 200 ms por la medición y no debe bloquear la gestión de red ni el botón. Con las tareas repartidas, la red puede reconectarse o hacer `mqtt.loop()` mientras se mide la corriente.

## Ejecución en Wokwi

1. Entra a [wokwi.com](https://wokwi.com) y crea un proyecto nuevo con **ESP32**.
2. Pega el contenido del sketch en `sketch.ino`.
3. Añade las librerías en `libraries.txt` (o desde el gestor de librerías de Wokwi): `PubSubClient`, `ArduinoJson`, `Adafruit GFX Library` y `Adafruit SSD1306`.
4. Monta el circuito según la tabla de conexiones. Verifica que el relé esté conectado a GPIO 26 y que el pulsador vaya a GPIO 25 y GND.
5. Presiona **Start the simulation**.
6. En el monitor serie deben aparecer los mensajes de conexión Wi-Fi y MQTT, y después las líneas con `I=`, `P=`, `kWh=`, `pres=`, `estado=` y `rele=` cada medio segundo.

### Probar el control remoto

Con un cliente MQTT (por ejemplo, MQTT Explorer o el cliente web de HiveMQ) conectado a `broker.hivemq.com:1883`:

- Suscríbete a `energia/nodo1/datos` para ver la telemetría.
- Publica `OFF` en `energia/nodo1/rele` para apagar el relé; verás `rele: false` y el modo manual en la OLED.
- Publica `AUTO` para volver al modo automático.

### Probar la lógica automática

- Gira el potenciómetro hasta que la corriente supere 0.3 A y mantén el PIR en HIGH: el sistema permanece en ACTIVO.
- Baja el potenciómetro a cero o deja de detectar presencia durante 30 s: pasará a PREVENTIVO.
- Espera 10 s más sin actividad: pasará a CORTE y el relé se apagará.
- Activa el PIR de nuevo: volverá a ACTIVO.

## Notas

- Si el broker no responde o no hay Wi-Fi, el sistema sigue controlando la carga y la OLED muestra `--` en la conexión correspondiente.
- El nombre del cliente MQTT es `smart-power-nodo1`. Si usas el mismo broker público con varios alumnos o proyectos, cambia el prefijo de los temas para evitar colisiones.
- Los tiempos de `T_TIMEOUT` y `T_AVISO` están pensados para la demostración. Para una prueba real conviene aumentarlos.

## Qué demuestra

- **Medición sin calibración de offset:** la varianza elimina la componente continua del ADC.
- **Máquina de estados:** transiciones claras entre ACTIVO, PREVENTIVO y CORTE.
- **Concurrencia con FreeRTOS:** tres tareas con prioridades distintas repartidas en dos núcleos, protegidas con un mutex.
- **Interfaces de control:** entrada física (botón), remota (MQTT) y visualización (OLED y JSON).

## Autor

Alejandro – [https://wokwi.com/projects/483252458061088769](https://wokwi.com/projects/483252458061088769)