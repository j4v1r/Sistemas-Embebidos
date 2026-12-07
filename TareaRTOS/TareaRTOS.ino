/*
 * TareaRTOS - Configuraciones_xTaskCreate
 * Arduino UNO + Arduino_FreeRTOS (feilipu) 11.1.0-3
 *
 * Objetivo: Probar distintas configuraciones de xTaskCreate() (pila, prioridad,
 * handle y valor de retorno) y comprobar su efecto en las tareas.
 *
 *  Tarea     Pila  Prioridad  Handle       Periodo   Efecto en la tarea a probar
 *  --------  ----  ---------  -----------  --------  ------------------------------------------------------------------------------------------
 *  ROJO      128   1          red_Handle   200 ms    Configuración base: Se ejecuta cada 200 ms y su handle se guarda en red_Handle.
 *  AZUL      128   1          blue_Handle  300 ms    Handle guardado: Se suspende a sí mismo y es reanudado por otra tarea (AMARILLO) a través 
 *                                                    de su Handler (blue_Handle).
 *  AMARILLO  128   2          NULL         500 ms    Prioridad mayor y 'handle' NULL: Reanuda la tarea AZUL usando vTaskResume(blue_Handle), 
 *                                                    pero nadie puede reanudarla a ella.
 *  MONITOR   192   3          mon_Handle   1 s       Más pila y más prioridad (imprime por Serial): Se ejecuta cada segundo y muestra las 
 *                                                    ejecuciones por segundo de cada tarea, sus prioridades y el estado del azul.
 *  GRANDE    4000  1          NULL         -         Pila imposible: xTaskCreate falla.
 * 
 * Comportamiento esperado:
 * - ROJO: Parpadea cada 200 ms, prioridad 1, handle guardado.
 * - AZUL: Tras VECES_ANTES_SUSPENDER número de ejecuciones, se suspende a sí mismo.
 * - AMARILLO: Mientras AZUL está suspendido, cuenta sus ejecuciones y al
 *   llegar a VECES_ANTES_REANUDAR reanuda AZUL con vTaskResume(blue_Handle).
 *   (Para reanudar necesita el handle de AZUL, no el suyo, por lo que puede ser NULL.)
 * - Monitor: Cada segundo imprime las ejecuciones por segundo, las prioridades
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

#define WORKER_STACK           128   // bytes (port AVR).
#define MONITOR_STACK          192   // El monitor imprime, por lo que necesita más pila
#define GRANDE_STACK           4000  // No cabe en la RAM del UNO, prueba el fallo de xTaskCreate()
#define RED_MS                 200   // Medio periodo de parpadeo de cada LED
#define BLUE_MS                300
#define YELLOW_MS              500
#define T_REPORTE_MS           1000  // Periodo del monitor
#define VECES_ANTES_SUSPENDER  10    // Ejecuciones de AZUL antes de suspenderse (10 x 300ms ~ 3 s)
#define VECES_ANTES_REANUDAR   4     // Ejecuciones de AMARILLO con AZUL suspendido (4 x 500ms ~ 2 s)

#define PROBAR_FALLO           0     // Cambiar a 1 para probar el fallo de xTaskCreate
                                     // (si el Arduino se congela, volver a 0)

// Profilers: Variables que almacenan cuántas veces se ha ejecutado el ciclo de cada tarea.
volatile uint32_t RedLEDProfiler    = 0;
volatile uint32_t YellowLEDProfiler = 0;
volatile uint32_t BlueLEDProfiler   = 0;
volatile uint32_t Reanudaciones     = 0;   // Número de veces que AMARILLO reanudó a AZUL

// Estado de AZUL: Coloca en true AZUL y en false AMARILLO.
volatile bool azulSuspendido = false;

TaskHandle_t red_Handle     = NULL;
TaskHandle_t blue_Handle    = NULL;
TaskHandle_t monitor_Handle = NULL;
// AMARILLO se crea con handle = NULL, por lo que nadie puede administrarlo desde afuera.

// Lectura de un contador de 32 bits.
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
    vTaskDelay(pdMS_TO_TICKS(RED_MS));    // Convierte los 200 ms a ticks para vTaskDelay y bloquea la tarea durante ese tiempo.
  }
}

void blueLedControllerTask(void *pvParameters)
{
  (void) pvParameters;
  uint8_t corridas = 0;   // Número de ejecuciones desde la última reanudación

  for (;;) {
    incrementar(&BlueLEDProfiler);
    digitalWrite(BLUE, !digitalRead(BLUE));

    if (++corridas >= VECES_ANTES_SUSPENDER) {
      corridas = 0;
      azulSuspendido = true;   // Antes de suspenderse - Después de reanudarse, AMARILLO lo pondrá en false
      vTaskSuspend(NULL);      // AZUL se suspende a sí mismo
      // Continúa en este bloque cuando el AMARILLO llama a vTaskResume(blue_Handle).
    }

    vTaskDelay(pdMS_TO_TICKS(BLUE_MS));   // Convierte los 300 ms a ticks para vTaskDelay y bloquea la tarea durante ese tiempo.
  }
}

void yellowLedControllerTask(void *pvParameters)
{
  (void) pvParameters;
  uint8_t espera = 0;     // Número de ejecuciones de AMARILLO con AZUL suspendido

  for (;;) {
    incrementar(&YellowLEDProfiler);
    digitalWrite(YELLOW, !digitalRead(YELLOW));

    if (azulSuspendido) {
      if (++espera >= VECES_ANTES_REANUDAR) {
        espera = 0;
        azulSuspendido = false;
        incrementar(&Reanudaciones);
        vTaskResume(blue_Handle);   // AMARILLO reanuda a AZUL usando su handle (blue_Handle)
                                    // después de VECES_ANTES_REANUDAR ejecuciones con AZUL suspendido.
      }
    }

    vTaskDelay(pdMS_TO_TICKS(YELLOW_MS));   // Convierte los 500 ms a ticks para vTaskDelay y bloquea la tarea durante ese tiempo.
  }
}

// Monitor: Única tarea que usa Serial para que los mensajes no se mezclen. 
// Lee los contadores de las otras tareas y los imprime cada segundo.
void monitorTask(void *pvParameters)
{
  (void) pvParameters;
  uint32_t prevR = 0, prevA = 0, prevZ = 0;

  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(T_REPORTE_MS)); // Convierte los 1 s a ticks para vTaskDelay y bloquea la tarea durante ese tiempo.

    uint32_t r = leerContador(&RedLEDProfiler);
    uint32_t a = leerContador(&YellowLEDProfiler);
    uint32_t z = leerContador(&BlueLEDProfiler);
    uint32_t n = leerContador(&Reanudaciones);

    // uxTaskPriorityGet() devuelve UBaseType_t, no int.
    UBaseType_t prioRojo    = uxTaskPriorityGet(red_Handle);    // Prioridad de otra tarea
    UBaseType_t prioAzul    = uxTaskPriorityGet(blue_Handle);   // Prioridad de otra tarea
    UBaseType_t prioMonitor = uxTaskPriorityGet(NULL);          // Prioridad de la propia tarea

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

  Serial.print(F("ROJO     -> "));   // Prioridad=1 y handle=red_Handle
  Serial.println((int) xTaskCreate(redLedControllerTask, "RED", WORKER_STACK, NULL, 1, &red_Handle));

  Serial.print(F("AZUL     -> "));   // Prioridad=1 y handle=blue_Handle
  Serial.println((int) xTaskCreate(blueLedControllerTask, "BLUE", WORKER_STACK, NULL, 1, &blue_Handle));

  Serial.print(F("AMARILLO -> "));   // Prioridad=2 y handle=NULL
  Serial.println((int) xTaskCreate(yellowLedControllerTask, "YELLOW", WORKER_STACK, NULL, 2, NULL));

  Serial.print(F("MONITOR  -> "));   // Prioridad=3, handle=monitor_Handle y Pila=192 (para imprimir)
  Serial.println((int) xTaskCreate(monitorTask, "MONITOR", MONITOR_STACK, NULL, 3, &monitor_Handle));

#if PROBAR_FALLO
  Serial.print(F("GRANDE   -> "));   // Pila demasiado grande: Devuelve -1
  Serial.println((int) xTaskCreate(redLedControllerTask, "BIG", GRANDE_STACK, NULL, 1, NULL));
#endif

  Serial.println(F("TareaRTOS: configuraciones de xTaskCreate (1 = creada, -1 = sin memoria)."));
  // El planificador arranca solo al terminar setup().
}

void loop()
{

}