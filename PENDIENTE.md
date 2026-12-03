# PENDIENTE — estado del repo `on-hevc-on-transport`

Última verificación: commit `7dad0b2` en `main` (run CI `47145116470`: jobs Windows y Android verdes). Evidencia del camino seguro: `sender fingerprint... 7f0cbcea…`, `receiver fingerprint. 7d5c35a7…`, `mismatched pin: rejected (sender rc=1 receiver rc=1)`, `secure media: sender_rc=0 decoded=58 incomplete=0`, `PASS`. Evidencia del run: loss 1% → decoded=58 incomplete=0; loss 5% → decoded=58 incomplete=0; congestión → sender_rc=0 decoded=56 incomplete=0; `PASS: DTLS-SRTP handshake, protect/unprotect, replay and tamper rejection`.

## Subido y verificado (SHA-1 de blob remoto == `git hash-object` local)

- `AGENTS.md`
- `docs/*.md` (7: DEVELOPMENT_PLAN, ON_CODEC_SPEC, ON_PROTOCOL_SPEC, ON_SDK_SPEC, ON_SUITE_SPEC, TEST_PLAN)
- `scripts/windows/*.ps1` (5: build, clean, configure, package, test)
- `core/session.cpp` (+ `core/include/session.h`)
- Prototipos viejos de `apps/`: `sender.cpp`, `receiver.cpp`, `sender_integrated.cpp`, `receiver_integrated.cpp`, `monitor/main.cpp`, `studio/main.cpp`, `diagnostics/main.cpp`
- Evidencia: `received.h265`, `received_decoded.mp4`, `received_over_on.mp4`, `sender.log`, `receiver.log`, 6 snapshots + `contact_sheet.jpg`
- Core, codec, integrations, sdk, servers, tests, tools, audio, CMakeLists
- Multi-fuente en `receiver.cpp`, cableado completo de `apps/suite/main.cpp`, ON Webcam en `virtual_camera_sink.cpp`, `third_party/softcam` + `audio/include`, Android broadcast, workflow CI con MSBuild vía `vswhere` (pwsh)
- Fase 1A: buffer acotado 32 frames + NACK por hueco + FEC XOR en sender/receiver, inyección `--loss`. Validado localmente: 1% loss → 0 incompletos; 5% loss → 0 incompletos tras tuning per-frame NACK. Test automatizado `scripts/loss_injection_test.sh` + paso CI. Doc `docs/FEC_WIRE_FORMAT.md`.
- Fase 1B: control de congestión AIMD + reconfiguración de bitrate (renombrada de «QP», ver `docs/adr/ADR-008-bitrate-reconfiguration.md`); tests `scripts/congestion_test.sh` y umbrales endurecidos.
- Fase 1C (módulo compilado y probado en CI, run `47080687619`): módulo `security/` con DTLS 1.2 (OpenSSL) + SRTP (libsrtp2), pinning SHA-256 del certificado del par (rechaza mismatch antes de exportar claves SRTP), test loopback `on_secure_test` con casos sin pin / pin correcto / pin incorrecto, ADR-009.
- Fase 1C cableada al pipeline de media (compilada y probada en CI, run `47145116470`): `on::SecureChannel` en `apps/common` envuelve el socket UDP del sender/receiver; `--secure` + `--peer-fingerprint` (obligatorio), `--cert`/`--key` para identidad fija y `--print-fingerprint` para derivar el pin. Todos los datagramas (media, NACK, FEC, heartbeat) van sellados; el sender es cliente DTLS y exige `--remote` unicast, el receiver es servidor y hace el handshake antes del bucle de media. Test `scripts/secure_media_test.sh` + paso CI: pin correcto decodifica ≥15 frames (58/60, 0 incompletos en el run `47145116470`) y pin incorrecto aborta el handshake en ambos lados (rc=1 y rc=1). Nivel alcanzado: **Compilada + Probada localmente/CI** por loopback; no validada entre dispositivos reales.

## No subido a propósito

- Binarios compilados `apps/*/*_app` (artifacts de build; cubiertos por `.gitignore`).
- `on-hevc-on-transport.zip` (7 MB, snapshot descargable local, redundante con el repo).
- Capturas `.yuv` (cubiertas por `.gitignore`).
- `dist/`, `evidence/ON-Mobile-0.1.0-debug.apk` (artifacts de build local; no commitear).

## Lo que realmente falta (opcional)

- Subir `on-hevc-on-transport.zip` como release asset si se quiere un descargable único.
- Validación entre dispositivos reales (nivel 7): no hay hardware de prueba disponible aquí.
- Cualquier cambio nuevo posterior a `d693d6d`.

## Notas

- El README referencia `evidence/snapshots/frame_*.jpg`, que ya existen en el repo.
- `core/session.cpp` no está en `core/CMakeLists.txt` (sólo `transport.cpp` + `on_udp.cpp`); compila igual porque `transport.cpp` no lo incluye directamente. Revisar si debe agregarse al build.
- Los logs del receptor ya tienen corregidas las dos líneas (`dec ... fps`, `frames 173/173`).
- CI verde: run `46990190128` — Windows (build + paquete con `on_suite.exe` y `on_webcam.dll`) y Android (APK) success. MSBuild localizado con `vswhere` en pwsh.
- Árbol limpio salvo artifacts de build locales (no commitear).
