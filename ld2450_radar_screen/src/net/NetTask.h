/*
 * NetTask.h — WiFi en modo AP + servidor web, en su propia tarea (core 0,
 * junto a la pila WiFi).
 *
 * Por que una tarea aparte: WebServer::handleClient() puede bloquear hasta
 * HTTP_MAX_SEND_WAIT (5 s) con un cliente lento. En el loop de la UI eso
 * congelaria la pantalla; aqui solo retrasa a la propia web.
 *
 * Endpoints (los dos primeros, identicos a ld2450_radar_web.ino):
 *   GET  /             pagina con el radar en canvas
 *   GET  /data         {"max_range","fov","targets":[{id,x,y,v,dist,ang}]}
 *                      (+ campo nuevo "radar": estado del enlace)
 *   GET  /api/status   estado del sistema y del radar
 *   GET  /api/config   ajustes actuales
 *   POST /api/config   range_mm, smoothing, hold_ms, trails, labels,
 *                      mirror_x [, save=1]  -> ajustes resultantes
 *   POST /api/radar    cmd=query|single|multi|restart|bt_on|bt_off
 */
#ifndef NET_TASK_H
#define NET_TASK_H

namespace netTask {

bool begin();

}  // namespace netTask

#endif  // NET_TASK_H
