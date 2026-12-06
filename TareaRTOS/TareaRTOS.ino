/*
 * Sketch 11 - Configuraciones_xTaskCreate
 * Arduino UNO + Arduino_FreeRTOS (feilipu) 11.1.0-3
 *
 * Objetivo: probar DISTINTAS configuraciones de xTaskCreate() (pila, prioridad,
 * handle y valor de retorno) y comprobar su efecto en las tareas.
 *
 *  Tarea     Pila  Prioridad  Handle    Periodo   Qué se prueba
 *  --------  ----  ---------  --------  --------  ------------------------------------
 *  ROJO      128   1          red_H     200 ms    configuración base
 *  AZUL      128   1          blue_H    300 ms    handle guardado: otra tarea lo reanuda
 *  AMARILLO  128   2          NULL      500 ms    prioridad mayor y handle NULL
 *  MONITOR   192   3          mon_H     1 s       más pila (imprime) y más prioridad
 *  GRANDE    4000  1          NULL      -         pila imposible: xTaskCreate falla
 *
 * - El AZUL, tras VECES_ANTES_SUSPENDER ejecuciones, se suspende a sí mismo.
 * - El AMARILLO, mientras el azul está suspendido, cuenta sus ejecuciones y al
 *   llegar a VECES_ANTES_REANUDAR reanuda al azul con vTaskResume(blue_Handle).
 *   (Para reanudar necesita el handle del AZUL, no el suyo: por eso puede ir NULL.)
 * - Monitor: cada segundo imprime las ejecuciones por segundo, las prioridades
 *   (consultadas con uxTaskPriorityGet) y el estado del azul.
 *
 * Resultado esperado (Monitor Serie a 9600 baudios):
 *   En setup(): ROJO, AZUL, AMARILLO y MONITOR devuelven 1 (pdPASS).
 *               GRANDE devuelve -1 (sin memoria) si PROBAR_FALLO es 1.
 *   Cada segundo: Rojo ~5, Azul ~3, Amarillo ~2 ejecuciones/s.
 *   Ciclo de ~5 s: ~3 s el azul parpadea, ~2 s está SUSPENDIDO (0 ejecuciones/s),
 *   luego el amarillo lo reanuda y "reanudaciones" aumenta.
 */

#include <Arduino_FreeRTOS.h>

#define RED    6
#define YELLOW 7
#define BLUE   8

#define WORKER_STACK           128   // bytes (port AVR). Las tareas de LED no usan Serial
#define MONITOR_STACK          192   // el monitor imprime: necesita más pila
#define GRANDE_STACK           4000  // no cabe en la RAM del UNO: prueba del fallo
#define RED_MS                 200   // medio periodo de parpadeo de cada LED
#define BLUE_MS                300
#define YELLOW_MS              500
#define T_REPORTE_MS           1000  // periodo del monitor
#define VECES_ANTES_SUSPENDER  10    // ejecuciones del azul antes de suspenderse (~3 s)
#define VECES_ANTES_REANUDAR   4     // ejecuciones del amarillo con el azul suspendido (~2 s)

#define PROBAR_FALLO           0     // pon 1 para probar el xTaskCreate que falla
                                     // (si la placa se congela, vuelve a 0)

// Profilers: cuántas veces se ha ejecutado el ciclo de cada tarea.
volatile uint32_t RedLEDProfiler    = 0;
volatile uint32_t YellowLEDProfiler = 0;
volatile uint32_t BlueLEDProfiler   = 0;
volatile uint32_t Reanudaciones     = 0;   // cuántas veces el amarillo reanudó al azul

// Estado del azul: lo pone en true el azul y en false el amarillo.
volatile bool azulSuspendido = false;

TaskHandle_t red_Handle     = NULL;
TaskHandle_t blue_Handle    = NULL;
TaskHandle_t monitor_Handle = NULL;
// El amarillo se crea con handle NULL: nadie lo administra desde fuera.

// Lectura atómica de un contador de 32 bits (el AVR es de 8 bits).
static uint32_t leerContador(volatile uint32_t *c)
{
  taskENTER_CRITICAL();
  uint32_t v = *c;
  taskEXIT_CRITICAL();
  return v;
}

static void incrementar(volatile uint32_t *c)
{
  taskENTER_CRITICAL();
  (*c)++;
  taskEXIT_CRITICAL();
}

void redLedControllerTask(void *pvParameters)
{
  (void) pvParameters;
  for (;;) {
    incrementar(&RedLEDProfiler);
    digitalWrite(RED, !digitalRead(RED));
    vTaskDelay(pdMS_TO_TICKS(RED_MS));   // ms -> ticks (el tick dura ~15 ms)
  }
}

void blueLedControllerTask(void *pvParameters)
{
  (void) pvParameters;
  uint8_t corridas = 0;   // ejecuciones desde la última reanudación

  for (;;) {
    incrementar(&BlueLEDProfiler);
    digitalWrite(BLUE, !digitalRead(BLUE));

    if (++corridas >= VECES_ANTES_SUSPENDER) {
      corridas = 0;
      azulSuspendido = true;   // ANTES de suspenderse: después ya no se ejecuta nada
      vTaskSuspend(NULL);      // el azul se suspende a sí mismo...
      // ...y continúa AQUÍ cuando el amarillo llama a vTaskResume(blue_Handle).
    }

    vTaskDelay(pdMS_TO_TICKS(BLUE_MS));
  }
}

void yellowLedControllerTask(void *pvParameters)
{
  (void) pvParameters;
  uint8_t espera = 0;     // ejecuciones del amarillo con el azul suspendido

  for (;;) {
    incrementar(&YellowLEDProfiler);
    digitalWrite(YELLOW, !digitalRead(YELLOW));

    if (azulSuspendido) {
      if (++espera >= VECES_ANTES_REANUDAR) {
        espera = 0;
        azulSuspendido = false;
        incrementar(&Reanudaciones);
        vTaskResume(blue_Handle);   // el amarillo reanuda al azul
      }
    }

    vTaskDelay(pdMS_TO_TICKS(YELLOW_MS));
  }
}

// Monitor: la única tarea que usa Serial, así los mensajes no se mezclan.
void monitorTask(void *pvParameters)
{
  (void) pvParameters;
  uint32_t prevR = 0, prevA = 0, prevZ = 0;

  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(T_REPORTE_MS));

    uint32_t r = leerContador(&RedLEDProfiler);
    uint32_t a = leerContador(&YellowLEDProfiler);
    uint32_t z = leerContador(&BlueLEDProfiler);
    uint32_t n = leerContador(&Reanudaciones);

    // uxTaskPriorityGet() devuelve UBaseType_t, no int.
    UBaseType_t prioRojo    = uxTaskPriorityGet(red_Handle);    // de otra tarea
    UBaseType_t prioAzul    = uxTaskPriorityGet(blue_Handle);   // de otra tarea
    UBaseType_t prioMonitor = uxTaskPriorityGet(NULL);          // la propia

    Serial.print(F("t="));
    Serial.print(millis() / 1000);
    Serial.print(F(" s | ejec/s  Rojo: "));
    Serial.print(r - prevR);
    Serial.print(F("  Azul: "));
    Serial.print(z - prevZ);
    Serial.print(F("  Amarillo: "));
    Serial.print(a - prevA);
    Serial.print(F(" | prio R/Z/Mon: "));
    Serial.print(prioRojo);
    Serial.print('/');
    Serial.print(prioAzul);
    Serial.print('/');
    Serial.print(prioMonitor);
    Serial.print(azulSuspendido ? F(" | azul: SUSPENDIDO") : F(" | azul: activo"));
    Serial.print(F(" | reanudaciones: "));
    Serial.println(n);

    prevR = r;
    prevA = a;
    prevZ = z;
  }
}

void setup()
{
  Serial.begin(9600);

  pinMode(RED, OUTPUT);
  pinMode(YELLOW, OUTPUT);
  pinMode(BLUE, OUTPUT);

  // xTaskCreate devuelve pdPASS (1) si crea la tarea. Se imprime el valor.
  Serial.print(F("ROJO     -> "));
  Serial.println((int) xTaskCreate(redLedControllerTask, "RED", WORKER_STACK, NULL, 1, &red_Handle));

  Serial.print(F("AZUL     -> "));
  Serial.println((int) xTaskCreate(blueLedControllerTask, "BLUE", WORKER_STACK, NULL, 1, &blue_Handle));

  Serial.print(F("AMARILLO -> "));   // prioridad 2 y handle NULL
  Serial.println((int) xTaskCreate(yellowLedControllerTask, "YELLOW", WORKER_STACK, NULL, 2, NULL));

  Serial.print(F("MONITOR  -> "));   // pila 192 y prioridad 3
  Serial.println((int) xTaskCreate(monitorTask, "MONITOR", MONITOR_STACK, NULL, 3, &monitor_Handle));

#if PROBAR_FALLO
  Serial.print(F("GRANDE   -> "));   // pila imposible: devuelve -1
  Serial.println((int) xTaskCreate(redLedControllerTask, "BIG", GRANDE_STACK, NULL, 1, NULL));
#endif

  Serial.println(F("Sketch 11: configuraciones de xTaskCreate (1 = creada, -1 = sin memoria)."));
  // El planificador arranca solo al terminar setup().
}

void loop()
{
  // Corre en la tarea Idle (prioridad 0). Recibe CPU porque todas las
  // demás tareas pasan casi todo el tiempo bloqueadas.
}