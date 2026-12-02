# ON — HEVC sobre transporte ON (video H.265 real por UDP)

Integración funcional de un encodeador/decodificador **HEVC real (FFmpeg + libx265)** con el
**transporte ON** (UDP, perfil LAN): fragmentación de unidades de acceso, reensamblado,
detección de frames incompletos con expiración, heartbeat/RTT y métricas en vivo.

```
Fuente (patrón de prueba o cámara)  ──I420──▶  Encoder libx265  ──AUs HEVC──▶  ON Sender
                                                                                │  UDP (ON v1 + fragmentos)
                                                                                ▼
Ventana SDL2  ◀──I420──  Decoder FFmpeg  ◀──AUs reensambladas──  ON Receiver ◀──┘
```

Estado de esta entrega: la cadena completa está implementada y **probada en localhost con
video 1920×1080 HEVC decodificado en el receptor** (ver [Evidencia](#evidencia)).
La prueba entre dos PCs físicas está documentada en la sección *Dos PCs en la misma red*
pero **no se ejecutó en este entorno** (una sola máquina virtual).

---

## 1. Estructura

| Ruta | Contenido |
|------|-----------|
| `core/include/on_udp.h`, `core/on_udp.cpp` | Transporte ON por UDP: cabecera ON v1 de 18 B, cabecera de fragmento de 10 B, envío/recepción, heartbeat. |
| `codec/include/on_codec.h`, `codec/src/hevc_codec.cpp` | Interfaz `ICodec` + encoder/decoder HEVC sobre libavcodec/libx265. |
| `apps/hevc_stream/sender.cpp` | Emisor: captura → cola acotada → encode → fragmentación → ON UDP, con métricas. |
| `apps/hevc_stream/receiver.cpp` | Receptor: ON UDP → reensamblado → decode → ventana SDL2 / snapshots / volcado del bitstream. |
| `apps/common/test_pattern.h` | Fuente de prueba 1080p con movimiento real (barras, caja en movimiento, damero, barra de progreso). |
| `apps/common/` | Librería compartida de la suite (`on_app_common`): `capture_source` (pantalla/ventana/cámara vía libavdevice), `sender_pipeline` (captura → encode → fragmentado → ON, heartbeat y métricas), `metrics.h` (medidores de tasa y media exponencial) y las fuentes de frames. |
| `apps/capture/main.cpp` | ON Desktop Capture (`on_capture`): pantalla completa, región, ventana o cámara. |
| `evidence/` | Logs, frames decodificados y bitstream HEVC capturado a la salida del transporte. |

---

## 2. Detalles de protocolo

Cabecera ON (18 B): versión, tipo, `stream_id`, `frame_id` (24 bits), `seq_num`, timestamp (ms),
`payload_len`.

Cada paquete `DATA` lleva al inicio del payload una cabecera de fragmento (10 B):

```
index (u16) | count (u16) | frame_size (u32) | flags (u8, bit0 = keyframe) | reserved (u8)
```

- Tamaño máximo de payload ON: 1190 B → **1180 B de datos HEVC por datagrama** (MTU seguro).
- Los fragmentos de una unidad de acceso se envían consecutivos y con el mismo `frame_id`,
  de modo que nunca se mezclan frames distintos en un mismo reensamblado (la clave del
  reensamblado es `stream_id << 32 | frame_id`).
- El receptor descarta duplicados por índice, cuenta huecos y **expira** un frame incompleto
  pasado `--frame-timeout` (por defecto 100 ms); ese frame cuenta como incompleto/pérdida y
  se fuerza la espera del siguiente IRAP antes de volver a decodificar.
- `Heartbeat`/`HeartbeatReply` (tipo 0x0007, payload de 1 byte) se contestan en un hilo de
  control independiente del encoder, y el RTT se cierra al llegar la respuesta (no se ve
  inflado por el tiempo de codificación).
- VPS/SPS/PPS viajan **in-band** en cada IRAP (`repeat-headers=1`), por lo que el receptor no
  necesita un canal de configuración aparte y puede empezar a decodificar en cualquier keyframe.

---

## 3. Compilación

Requisitos:

- CMake ≥ 3.20, compilador C++20.
- **FFmpeg con `--enable-libx265`** (libavcodec, libavutil, libswscale, libswresample) y **x265**,
  ambos visibles por `pkg-config`.
- Opcional: **SDL2** para la ventana de video (si no está, el receptor funciona headless con
  snapshots y volcado de bitstream). En Linux/MSYS2/vcpkg se detecta por `pkg-config` o por el
  paquete CMake de SDL2.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
      -DFFMPEG_ROOT=/ruta/a/ffmpeg \
      -DX265_ROOT=/ruta/a/x265 \
      -DCMAKE_PREFIX_PATH=/ruta/a/sdl2      # opcional (SDL2)
cmake --build build -j$(nproc)
```

Binarios: `build/apps/hevc_stream/on_hevc_sender` y `build/apps/hevc_stream/on_hevc_receiver`.
Si FFmpeg/x265 están en prefijos no estándar, `FFMPEG_ROOT`/`X265_ROOT` añaden sus
`lib/pkgconfig` al `PKG_CONFIG_PATH`; el rpath de libx265 queda embebido, así que **no hace
falta exportar `LD_LIBRARY_PATH`** para ejecutar.

### Windows

Con MSYS2 + FFmpeg/x265/SDL2 instalados (`pacman -S mingw-w64-x86_64-{ffmpeg,x265,SDL2,cmake}`):

```powershell
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

`-DFFMPEG_ROOT`/`-DX265_ROOT` solo son necesarios si usas binarios precompilados en carpetas
propias (por ejemplo los builds de gyan.dev/BtbN).

---

## 4. Ejecución

### Difusión a la LAN (por defecto)

El emisor **no usa localhost por defecto**: envía a `255.255.255.255` (broadcast de la
LAN) con `SO_BROADCAST` activado, de modo que cualquier receptor de la misma red recibe
el stream sin configurar ninguna IP. Los datagramas se copian además a `127.0.0.1`, así que
un receptor en el **mismo PC** también los recibe. `--remote <ip>` sigue disponible para
envío unicast a un receptor concreto.

La ventana del **ON Suite** (`on_suite`) es el panel de control de la suite: inicia y
supervisa al emisor, al visor y a la cámara virtual **sin abrir ventanas de consola** y
muestra la salida de cada herramienta dentro de su propia ventana (SDL2 + SDL2_ttf, acento
`#2bb569`). En Windows necesita `mingw-w64-ucrt-x86_64-sdl2_ttf`; si falta, `on_suite`
no se compila (el resto de herramientas sí).

### Localhost (una sola máquina)

Terminal 1 — receptor (abre ventana SDL2 si está compilado):

```bash
./build/apps/hevc_stream/on_hevc_receiver --port 5000 \
    --snapshots evidence/snapshots --record evidence/received.yuv --save-hevc evidence/received.h265
```

Terminal 2 — emisor con patrón de prueba:

```bash
./build/apps/hevc_stream/on_hevc_sender --port 5000 \
    --width 1920 --height 1080 --fps 60 --bitrate 8000000 --gop 60
```

Opciones útiles:

- Emisor: `--preset ultrafast|superfast|veryfast|...`, `--camera /dev/video0`
  (Linux) o `--camera "video=Integrated Camera"` (Windows/DirectShow), `--frames N`,
  `--duration S`, `--stream-id N`.
- Receptor: `--no-window`, `--frame-timeout MS`, `--snapshot-every N`, `--snapshot-limit N`,
  `--stream-id N` (0 = cualquiera).

Esc / `SDL_QUIT` cierran la ventana y terminan el receptor; `Ctrl+C` termina ambos.

### Dos PCs en la misma red (no ejecutada aquí)

En **PC receptora** (p. ej. 192.168.1.20):

```bash
./on_hevc_receiver --port 5000
```

En **PC emisora**:

```bash
./on_hevc_sender --remote 192.168.1.20 --port 5000 --bitrate 8000000 --gop 60
```

Abrir el puerto 5000/UDP en el firewall del receptor
(Windows: `New-NetFirewallRule -DisplayName "ON HEVC" -Direction Inbound -Protocol UDP -LocalPort 5000 -Action Allow`).
El emisor usa un puerto local efímero; el receptor responde los heartbeats a la dirección de
origen, así que el RTT se mide en ambos sentidos sin configuración extra.

### Pantalla y ventanas (`on_capture`)

`on_capture` es el equivalente ON a Desktop Capture: envía pantalla, ventana o cámara con
el mismo pipeline verificado del emisor.

```bash
./on_capture --source screen --remote 192.168.1.20 --port 5000
./on_capture --source screen:1920,0,1920,1080 --fps 30 --bitrate 6000000 --remote 192.168.1.20
./on_capture --source "window:Notepad" --remote 192.168.1.20
./on_capture --list          # dispositivos de captura que reporta FFmpeg
```

- Windows: `screen` = escritorio completo (gdigrab), `screen:x,y,w,h` = región,
  `window:<título>` = ventana por título, `camera:<nombre>` = DirectShow.
- Linux: `screen` = `$DISPLAY` vía x11grab, `screen:x,y,w,h` = región; la captura de ventana
  no está soportada (ffmpeg no la expone de forma estable).
- macOS: `screen` vía avfoundation; tampoco hay captura de ventana.
- Si el build no encontró libavdevice, `--help` y `--list` funcionan y el envío falla con un
  mensaje explícito en vez de fingir captura.

### Cámara

- Linux: `--camera /dev/video0` (V4L2 vía libavdevice, se convierte a I420 1920×1080).
- Windows: `--camera "video=Integrated Camera"` (DirectShow vía libavdevice).
- Sin `--camera` se usa el patrón de prueba con movimiento.

---

## 5. Parámetros por defecto (configuración pedida)

| Parámetro | Valor |
|-----------|-------|
| Resolución | 1920×1080 |
| FPS | 60 (captura y `time_base`) |
| Perfil | HEVC Main, yuv420p |
| Bitrate | 8 Mbps objetivo, CBR por VBV (`vbv-maxrate`/`vbv-bufsize` = mitad del bitrate) |
| B-frames | 0 (x265 `bframes=0`) |
| GOP | configurable (`--gop`, por defecto 60; `keyint`/`min-keyint`) |
| Low latency | `rc-lookahead=0`, `bframes=0`, `AV_CODEC_FLAG_LOW_DELAY`, `scenecut=0` |
| Cabeceras | VPS/SPS/PPS in-band en cada IRAP (`repeat-headers=1`) |

---

## 6. Métricas

Emisor (cada `--stats-ms`, por defecto 1 s):

```
[TX] cap 60.1 fps | enc 11.6 fps | 1.09 Mbps | enc 62.5 ms | rtt 7.56 ms | frames 211 | frags 2204 | enc-drop 0 | cap-drop 869
```

`cap` = FPS capturados, `enc` = FPS codificados, Mbps = bitrate de payload HEVC enviado,
`enc` = latencia de codificación, `rtt` = ida y vuelta del heartbeat, `enc-drop` = frames que
el encoder no pudo aceptar, `cap-drop` = frames descartados por la cola acotada (política
"drop, no queue" para no acumular latencia).

Receptor:

```
[RX] rx 11.6 fps | dec 11.6 fps | 0.90 Mbps | dec 4.0 ms | rtt 4.84 ms | loss 0.00% (2204/2204 frags) | incomplete 0 | dup 0 | frames 211/211
```

`rx` = FPS de unidades de acceso reconstruidas, `dec` = FPS decodificados, `dec` = latencia de
decodificación, `loss` = fragmentos perdidos sobre esperados, `incomplete` = frames expirados,
`dup` = fragmentos duplicados, `frames completados/iniciados`.

Ambos binarios imprimen al final un resumen (`=== Sender summary ===` / `=== Receiver summary ===`).

---

## 7. Evidencia

Ejecución real incluida en `evidence/` (VM Linux headless, 2 vCPU, x265 `ultrafast`):

| Medición | Emisor | Receptor |
|---|---|---|
| Tiempo | 18.1 s | 22.0 s |
| Frames capturados | 1082 | — |
| Frames codificados / decodificados | 211 | 211 |
| Keyframes | 4 | 4 IRAP (VPS/SPS/PPS: 4/4/4 encontrados en el stream recibido) |
| Bytes HEVC | 2 476 502 | 2 476 502 (idénticos: 0 pérdidas) |
| Fragmentos ON | 2204 enviados | 2204 / 2204 (loss 0.00 %) |
| Frames incompletos / duplicados / malformados | — | 0 / 0 / 0 |
| Latencia de codificación (media) | 62.5 ms | — |
| Latencia de decodificación (media) | — | 4.0 ms |
| RTT (media) | 7.56 ms (33 sondas) | 4.84 ms (18 sondas) |

Por qué el emisor codifica ~11 fps y no 60: es una VM de 2 vCPU sin aceleración; x265 a
1080p no llega a tiempo real y el diseño descarta frames de captura (869) en lugar de
acumularlos, que es el comportamiento correcto en baja latencia. Las cifras son de este
hardware, no un límite del transporte.

Archivos:

- `evidence/sender.log`, `evidence/receiver.log` — salida completa de ambos procesos.
- `evidence/snapshots/frame_*.jpg` — frames **decodificados por el receptor** (I420 → PPM → JPG).
- `evidence/received.h265` — unidades de acceso HEVC tal como llegaron por ON (Annex-B, con
  VPS/SPS/PPS). Verificado independientemente: `ffmpeg -i evidence/received.h265` reporta
  `Video: hevc (Main), yuv420p, 1920x1080, 60 tbr` y lo decodifica sin errores.
- `evidence/received_over_on.mp4` — ese mismo `.h265` empaquetado, reproducible con cualquier player.
- `evidence/received_decoded.mp4` — los frames I420 que el receptor escribió tras decodificar.

Frames recibidos y decodificados (el movimiento entre frames es el patrón del emisor):

![frame 1](evidence/snapshots/frame_00001.jpg)
![frame 80](evidence/snapshots/frame_00080.jpg)
![frame 200](evidence/snapshots/frame_00200.jpg)

Para reproducir localmente:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DFFMPEG_ROOT=... -DX265_ROOT=...
cmake --build build -j$(nproc)
./build/apps/hevc_stream/on_hevc_receiver --port 5000 --duration 22 \
    --snapshots evidence/snapshots --record evidence/received.yuv --save-hevc evidence/received.h265 &
sleep 1
./build/apps/hevc_stream/on_hevc_sender --remote 127.0.0.1 --port 5000 --duration 18
```

---

## 8. Limitaciones conocidas (honestas)

- **No se probó entre dos PCs físicas**: este entorno es una única VM. El procedimiento está
  arriba; falta ejecutarlo en la LAN real.
- **Ventana**: el código de ventana SDL2 está compilado y se ejecuta (el receptor informa
  `window … shown (SDL2)`), pero esta VM no tiene servidor gráfico, así que SDL sólo dispone
  del driver `dummy`: no hay píxeles en pantalla aquí. En un escritorio con SDL2 real
  (Windows/macOS/Linux con X11/Wayland) abre una ventana 1280×720 redimensionable.
- **Cámara**: implementada vía libavdevice (DirectShow/V4L2) y compilada dentro del emisor, pero
  no hay dispositivo de captura en la VM; la prueba usa el patrón de movimiento.
- **NACK/FEC**: el protocolo define los tipos de paquete y el receptor detecta huecos, pero la
  retransmisión selectiva y la FEC todavía no están implementadas (0 % de pérdidas en LAN).
- **Audio**: fuera del alcance de esta etapa.
- El resumen del receptor muestra `frames started/completed` incluyendo frames que esperaban
  keyframe; `decode failures` cuenta fallos reales del decoder (0 en la prueba).
