# Rack Machine

Rack multi-efecto en JUCE 8 (C++20 / CMake): VST3, AU (solo macOS) y Standalone.

## Subir a GitHub
Descomprime, haz `git init`, commit y push. El workflow `.github/workflows/build.yml` compila en
Linux, macOS (Universal) y Windows, ejecuta la prueba de humo y publica un zip por plataforma
(pestaña *Actions* → ejecución → *Artifacts*). Comprueba que la carpeta oculta `.github` se haya subido.

## Compilar en local
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release --parallel
    ctest --test-dir build -C Release --output-on-failure
Con una copia local de JUCE: añade `-DJUCE_PATH=/ruta/JUCE`.

## Dependencias de Linux
    sudo apt-get install libasound2-dev libjack-jackd2-dev libfreetype-dev libfontconfig1-dev \
      libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev libxrender-dev libgl1-mesa-dev
WebKit y curl no hacen falta (`JUCE_WEB_BROWSER=0`, `JUCE_USE_CURL=0`).

## Uso
- Perillas: arrastrar (Shift = fino), doble clic = valor inicial, Ctrl/Cmd + rueda = ajuste.
- Modulación: *Vincular LFO* (o *Vincular* en un macro) y clic en una perilla; o arrastra la pestaña del LFO
  o el botón del macro hasta la perilla. Clic derecho en una perilla vinculada: profundidad / quitar.
- Curva LFO: doble clic crea o quita un nodo, clic derecho lo quita, arrastrar un tramo lo dobla (Shift = sin rejilla).
- Rack: reordenar con `^ v` o arrastrando la fila en *Cadena activa*.

## Decisiones y límites
- **Automatización del DAW:** expone Master, Bypass y Macros 1–4. Los parámetros de cada módulo son estado
  interno (el rack es dinámico); para automatizarlos, vincúlalos a un macro.
- TRIG y ENV se disparan con los transitorios del audio de entrada (no hay MIDI).
- Retardo máximo de 2.1 s: las divisiones más largas se recortan.
- Memoria reservada para los 50 slots: unos 60 MB a 48 kHz y 240 MB a 192 kHz.
- Reordenar o eliminar módulos mientras suena audio puede producir un pequeño salto.
- Los binarios no van firmados. En macOS: `xattr -dr com.apple.quarantine "Rack Machine.vst3"`.
- JUCE tiene licencia propia (AGPLv3 o comercial): revísala antes de distribuir.
