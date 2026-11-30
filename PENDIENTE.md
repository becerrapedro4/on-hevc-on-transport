# PENDIENTE — estado del repo `on-hevc-on-transport`

Última verificación: commit `bc94c988fd9643a96cb01386d7c7a831a0370f53` en `main`.

## Subido y verificado (SHA-1 de blob remoto == `git hash-object` local)

- `AGENTS.md`
- `docs/*.md` (7: DEVELOPMENT_PLAN, ON_CODEC_SPEC, ON_PROTOCOL_SPEC, ON_SDK_SPEC, ON_SUITE_SPEC, TEST_PLAN)
- `scripts/windows/*.ps1` (5: build, clean, configure, package, test)
- `core/session.cpp` (+ `core/include/session.h`)
- Prototipos viejos de `apps/`: `sender.cpp`, `receiver.cpp`, `sender_integrated.cpp`, `receiver_integrated.cpp`, `monitor/main.cpp`, `studio/main.cpp`, `diagnostics/main.cpp`
- Evidencia: `received.h265`, `received_decoded.mp4`, `received_over_on.mp4`, `sender.log`, `receiver.log`, 6 snapshots + `contact_sheet.jpg`
- Core, codec, integrations, sdk, servers, tests, tools, audio, CMakeLists

## No subido a propósito

- Binarios compilados `apps/*/*_app` (artifacts de build; cubiertos por `.gitignore`).
- `on-hevc-on-transport.zip` (7 MB, snapshot descargable local, redundante con el repo).
- Capturas `.yuv` (cubiertas por `.gitignore`).

## Lo que realmente falta (opcional)

- Subir `on-hevc-on-transport.zip` como release asset si se quiere un descargable único.
- Cualquier cambio nuevo posterior a `bc94c98`.

## Notas

- El README referencia `evidence/snapshots/frame_*.jpg`, que ya existen en el repo.
- `core/session.cpp` no está en `core/CMakeLists.txt` (sólo `transport.cpp` + `on_udp.cpp`); compila igual porque `transport.cpp` no lo incluye directamente. Revisar si debe agregarse al build.
- Los logs del receptor ya tienen corregidas las dos líneas (`dec ... fps`, `frames 173/173`).
