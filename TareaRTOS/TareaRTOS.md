# Tarea RTOS – Configuraciones de xTaskCreate

Ejercicio propio con **FreeRTOS en Arduino UNO** para probar distintas configuraciones de `xTaskCreate` y administrar las tareas creadas (suspender, reanudar y consultar prioridades).

Enlace al proyecto simulado en Wokwi: [https://wokwi.com/projects/482689761378316289](https://wokwi.com/projects/482689761378316289)

## Objetivo

- Identificar las configuraciones de `xTaskCreate` que se prueban: pila, prioridad, handle, parámetro y valor de retorno.
- Crear un ejercicio que use `xTaskCreate` con configuraciones distintas.
- Explicar cómo el ejercicio demuestra la creación y administración de tareas.

## Requisitos

**Hardware**
- Arduino UNO y cable USB
- 3 LEDs (rojo, amarillo, azul)
- 3 resistencias de 220 Ω
- Protoboard y cables jumper

**Software**
- Arduino IDE
- Librería **FreeRTOS** de Phillip Stevens (feilipu), versión 11.1.0-3 (`#include <Arduino_FreeRTOS.h>`)
- Monitor Serie a **9600 baudios**

**Alternativa sin hardware:** simulador online Wokwi (ver la sección [Ejecución en el simulador Wokwi](#ejecución-en-el-simulador-wokwi)).

## Conexiones

| LED | Pin del Arduino |
|---|---|
| Rojo | 6 |
| Amarillo | 7 |
| Azul | 8 |

Cada LED: pin → resistencia → ánodo (pata larga); cátodo (pata corta) → GND.

## Estructura del repositorio

```
TareaRTOS/
├── README.md
├── TareaRTOS.ino
├── diagram.json (circuito para Wokwi)
└── libraries.txt (librería para Wokwi)
```

La carpeta del sketch debe llamarse igual que el archivo `.ino`, de lo contrario el Arduino IDE no lo abre correctamente.
Los archivos `diagram.json` y `libraries.txt` solo son usados por Wokwi, Arduino IDE los ignora.

## Cómo ejecutarlo en la placa

1. Instala la librería FreeRTOS desde el Gestor de bibliotecas del IDE.
2. Abre el archivo `.ino` y selecciona la placa Arduino Uno y el puerto.
3. Sube el sketch.
4. Abre el Monitor Serie a 9600 baudios.
5. Si no ves los mensajes iniciales, presiona el botón de reset de la placa.

## Ejecución en el simulador Wokwi

El proyecto incluye los archivos de configuración para simularlo sin hardware:

|     Archivo     |                                         Para qué sirve                                  |
|-----------------|-----------------------------------------------------------------------------------------|
| `diagram.json`  | Define el circuito: Arduino UNO, 3 LEDs y 3 resistencias de 220 Ω en los pines 6, 7 y 8 |
| `libraries.txt` | Indica a Wokwi que instale la librería FreeRTOS                                         |

**Pasos**

1. Entra a [wokwi.com](https://wokwi.com) y crea un proyecto nuevo: **New Project → Arduino Uno**.
2. En la pestaña `sketch.ino`, pega el contenido del archivo `.ino`.
3. En la pestaña `diagram.json`, reemplaza todo el contenido por el del archivo `diagram.json` del repositorio.
4. En la pestaña `libraries.txt`, pega el contenido del archivo `libraries.txt` (si no ves la pestaña, créala con el botón de nuevo archivo).
5. Presiona **Start the simulation**.
6. Observa la consola serie: deben aparecer los `1` de `xTaskCreate` y el reporte cada segundo. Los LEDs parpadean y el azul se congela unos segundos y vuelve.

**Contenido de `libraries.txt`**

```
FreeRTOS
```

Si Wokwi no encuentra la librería, prueba con `FreeRTOS@11.1.0-3`.

**Contenido de `diagram.json`**

```json
{
  "version": 1,
  "author": "Alejandro",
  "editor": "wokwi",
  "parts": [
    { "type": "wokwi-arduino-uno", "id": "uno", "top": 0, "left": 0, "attrs": {} },
    { "type": "wokwi-led", "id": "ledRojo", "top": -100, "left": 250, "attrs": { "color": "red" } },
    { "type": "wokwi-led", "id": "ledAmarillo", "top": -100, "left": 310, "attrs": { "color": "yellow" } },
    { "type": "wokwi-led", "id": "ledAzul", "top": -100, "left": 370, "attrs": { "color": "blue" } },
    { "type": "wokwi-resistor", "id": "rRojo", "top": -30, "left": 250, "rotate": 90, "attrs": { "value": "220" } },
    { "type": "wokwi-resistor", "id": "rAmarillo", "top": -30, "left": 310, "rotate": 90, "attrs": { "value": "220" } },
    { "type": "wokwi-resistor", "id": "rAzul", "top": -30, "left": 370, "rotate": 90, "attrs": { "value": "220" } }
  ],
  "connections": [
    [ "uno:6", "rRojo:1", "green", [ "v0" ] ],
    [ "rRojo:2", "ledRojo:A", "green", [ "v0" ] ],
    [ "ledRojo:C", "uno:GND.1", "black", [ "v0" ] ],
    [ "uno:7", "rAmarillo:1", "green", [ "v0" ] ],
    [ "rAmarillo:2", "ledAmarillo:A", "green", [ "v0" ] ],
    [ "ledAmarillo:C", "uno:GND.1", "black", [ "v0" ] ],
    [ "uno:8", "rAzul:1", "green", [ "v0" ] ],
    [ "rAzul:2", "ledAzul:A", "green", [ "v0" ] ],
    [ "ledAzul:C", "uno:GND.1", "black", [ "v0" ] ]
  ],
  "dependencies": {}
}
```

**Notas**

- Los tiempos pueden variar respecto a una placa real debido a que Wokwi a veces simula más lento que el tiempo real.
- Deja `PROBAR_FALLO` en `0` al empezar. Con `1`, la simulación puede quedarse parada al fallar la memoria.
- Enlace al proyecto en Wokwi: [https://wokwi.com/projects/482689761378316289](https://wokwi.com/projects/482689761378316289)

## Configuraciones de xTaskCreate que se prueban

```cpp
xTaskCreate(función, "nombre", pila, parámetro, prioridad, &handle)
```

| Tarea | Pila (bytes) | Prioridad | Handle | Periodo | Efecto en la tarea a probar |
|---|---|---|---|---|---|
| ROJO | 128 | 1 | `red_Handle` | 200 ms | Configuración base: Se ejecuta cada 200 ms y su handle se guarda en `red_Handle`. |
| AZUL | 128 | 1 | `blue_Handle` | 300 ms | Handle guardado: Se suspende a sí mismo y es reanudado por otra tarea (AMARILLO) a través de su Handler `(blue_Handle)`. |
| AMARILLO | 128 | 2 | `NULL` | 500 ms | Prioridad mayor y 'handle' `NULL`: Reanuda la tarea AZUL usando `vTaskResume(blue_Handle)`, pero nadie puede reanudarla a ella. |
| MONITOR | 192 | 3 | `monitor_Handle` | 1 s | Más pila y más prioridad (imprime por Serial): Se ejecuta cada segundo y muestra las ejecuciones por segundo de cada tarea, sus prioridades y el estado del azul. |
| GRANDE (opcional) | 4000 | 1 | `NULL` | – | Pila imposible: `xTaskCreate` falla. |

El parámetro es `NULL` en todas las tareas, igual que en las prácticas anteriores.

## Funcionamiento

- **ROJO:** Cambia su LED, cuenta su ejecución y se bloquea con `vTaskDelay`.
- **AZUL:** Igual que ROJO, pero tras 10 ejecuciones se suspende a sí mismo con `vTaskSuspend(NULL)`.
- **AMARILLO:** Mientras AZUL está suspendido comienza a contar sus ejecuciones, al llegar a 4 lo reanuda con `vTaskResume(blue_Handle)`.
- **MONITOR:** Única tarea que usa `Serial`. Cada segundo imprime las ejecuciones por segundo de cada tarea, las prioridades (`uxTaskPriorityGet`), el estado del azul y el número de reanudaciones.
- **loop():** corre en la tarea Idle (prioridad 0).

Los contadores de 32 bits se leen y escriben dentro de `taskENTER_CRITICAL()` / `taskEXIT_CRITICAL()` porque el AVR es de 8 bits.

## Salida esperada (aproximada)

```
ROJO     -> 1
AZUL     -> 1
AMARILLO -> 1
MONITOR  -> 1
TareaRTOS: configuraciones de xTaskCreate (1 = creada, -1 = sin memoria).
t=1 s | ejec/s  Rojo: 5  Azul: 3  Amarillo: 2 | prio R/Z/Mon: 1/1/3 | azul: activo | reanudaciones: 0
...
t=4 s | ejec/s  Rojo: 5  Azul: 0  Amarillo: 2 | prio R/Z/Mon: 1/1/3 | azul: SUSPENDIDO | reanudaciones: 0
```

El tick de FreeRTOS dura ~15 ms, así que los valores varían un poco.

## Prueba del fallo de creación

Cambia `#define PROBAR_FALLO 0` a `1`. Se intenta crear una tarea con pila de 4000 bytes y la salida muestra `GRANDE -> -1`. Si la placa se congela, vuelve a ponerlo en `0`.

## Qué demuestra

- **Pila:** El monitor necesita más porque imprime, una pila excesiva hace fallar la creación.
- **Prioridad:** El monitor (con Prioridad=3) imprime puntualmente porque casi siempre está bloqueado.
- **Handle:** AZUL lo necesita para ser reanudado, AMARILLO usa `NULL` y no se puede administrar desde fuera.
- **Valor de retorno:** Crear una tarea puede fallar y conviene comprobarlo.
- **Administración:** Suspender y reanudar tareas con sus handles.

## Relación con las prácticas anteriores

Usa los mismos elementos de los sketches 06–10: una función por tarea, profilers `volatile`, `incrementar()` y `leerContador()`, tarea Monitor con `Serial`, `vTaskSuspend(NULL)` / `vTaskResume()` y `uxTaskPriorityGet()`.

## Resultados

_(Agrega aquí una captura del Monitor Serie y una foto o video del circuito.)_

## Autor

Colunga Aguilar Javier Alejandro