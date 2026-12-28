/*
 * RadarTask.h — Tarea FreeRTOS duena UNICA de la UART del LD2450.
 *
 * Por que una tarea propia: la UI puede tardar decenas de ms en un repintado
 * completo y la web puede quedarse bloqueada en un cliente lento. Ninguna de
 * las dos debe retrasar la lectura del radar. Con prioridad 5 en el core 1,
 * esta tarea expulsa a la UI (loopTask, prioridad 1) en cuanto hay bytes, y
 * el resto del tiempo duerme (vTaskDelay de 4 ms, sin espera activa).
 *
 * La TFT y la web no escriben en la UART: piden comandos por una cola y la
 * tarea los ejecuta en orden. Durante un comando el LD2450 entra en modo
 * configuracion y deja de enviar tramas (~0,2 s); es inherente al sensor.
 */
#ifndef RADAR_TASK_H
#define RADAR_TASK_H

#include <stdint.h>

enum class RadarCommand : uint8_t {
    QUERY_INFO,      /* version de firmware + modo de tracking */
    SET_SINGLE,
    SET_MULTI,
    BLUETOOTH_ON,    /* el LD2450 lo aplica tras reiniciar: se reinicia solo */
    BLUETOOTH_OFF,
    RESTART,
    PROBE_PINS,      /* diagnostico de cableado: suelta la UART y mide los pines */
};

namespace radarTask {

bool begin();                     /* abre la UART y crea la tarea */
bool post(RadarCommand c);        /* no bloquea; false si la cola esta llena */

/* Modo prueba: 3 objetivos sinteticos a ~20 Hz inyectados en el mismo modelo
 * (las tramas reales se ignoran mientras dura). Para validar TFT y web sin
 * el LD2450 conectado. La HMI lo indica siempre ("R:SIM"). */
void setSimulation(bool on);
bool simulation();

}  // namespace radarTask

#endif  // RADAR_TASK_H
