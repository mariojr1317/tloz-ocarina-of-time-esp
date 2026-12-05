# Port web directo de la decompilacion

## Estado

**Todavia no existe una version jugable del juego completo.** El port se construye a partir del codigo decompilado de este repositorio; no usa Shipwright, Ship of Harkinian ni otro port como motor, fuente o dependencia.

La base tecnica implementada hasta ahora:
- Entrada de teclado y Gamepad API conectada a los tipos originales `PadMgr`/`Input`; usa `PadUtils_UpdateRelXY` del proyecto.
- Codigo original de angulos, geometria 3D y matrices compilado y probado como WebAssembly.
- Punto de entrada C para inicializar el modo VI NTSC de 60 Hz del objetivo GC EU Master Quest, iniciar el hilo original `Main`, avanzar fotogramas y obtener el framebuffer. Todavia no esta enlazado a un modulo WASM final ni a una pagina de juego.
- Adaptadores web iniciales para fibras/hilos, colas, eventos VI, DMA y carga de ROM local.
- Tablas web de estados, actores y efectos que permiten que el codigo C original se enlace estaticamente y evita la carga/relocalizacion de overlays MIPS. Estas tablas ya compilan; eso no significa que todos los modulos de estados, actores y efectos esten compilados o enlazados.
- Decodificador F3DEX2 inicial: listas anidadas, segmentos, vertices, triangulos, matrices modelview/projection y pila push/pop.
- Rasterizacion inicial de triangulos sin textura con color por vertice en imagen RGBA5551 de 16 bits; respeta el rectangulo de scissor.
- Carga local de ROM `.z64`, `.v64` y `.n64`, normalizacion de endian, deteccion de `dmadata`, lectura VROM sin comprimir y Yaz0.

El workflow **Web Port Input and RSP Geometry** compila adaptadores y ejecuta pruebas en Node. **Web Game Bootstrap Source Probe** compila unidades originales del arranque, Play/Scene/Room, tablas estaticas y adaptadores como objetos wasm32. El probe no enlaza esos objetos ni produce un juego ejecutable.

## Probar la pagina de diagnostico

1. Abre la ultima ejecucion del workflow **Web Port Input and RSP Geometry** en la pestaña Actions.
2. Descarga el artefacto `web-port-subsystems-test`.
3. Sirve su `input-test.html`, `pad-smoke.js` y `pad-smoke.wasm` desde el mismo origen HTTP.
4. Selecciona tu ROM local en el control de archivo. La pagina mostrara si pudo normalizarla, localizar `dmadata` e inicializar la tabla de DMA.

La ROM se carga en la memoria del navegador; no se sube al repositorio. Abrir el HTML directamente desde `file://` puede impedir que el navegador cargue el archivo WASM, por lo que hay que servir esos archivos desde un sitio web o servidor local. Esta pagina es diagnostica: **no arranca una partida**.

## Bloqueos para llegar a una version jugable

- **Recursos extraidos:** el codigo necesita encabezados y datos generados desde los segmentos de la ROM objetivo. Por ejemplo, `src/code/z_actor.c` incluye `assets/objects/gameplay_dangeon_keep/gameplay_dangeon_keep.h`, que no esta en el repo. El extractor del proyecto necesita los segmentos de la ROM para generarlos; no se deben sustituir por encabezados vacios ni recursos inventados.
- **Version de ROM:** el objetivo actual es `gc-eu-mq` (`OOT_VERSION=14`). Que el cargador reconozca la extension y el orden de bytes de una ROM no significa que cualquier revision de Ocarina of Time sea compatible.
- **Enlace estatico completo:** falta compilar y enlazar los estados, los actores, los efectos y el resto de unidades C/ensamblador requeridas. Las tablas web ya preparan el camino para no usar overlays MIPS dinamicos, pero los perfiles y funciones de esos modulos deben estar presentes en el enlace.
- **Video:** el rasterizador actual solo dibuja triangulos de prueba sin texturas. Faltan la implementacion de comandos RSP/RDP usados por escenas reales, TMEM/TLUT, muestreo de texturas, combinadores, profundidad, clipping, sprites, modos de render y presentacion del framebuffer en un canvas del navegador.
- **Sistema y audio:** los adaptadores de hilos, colas, VI y DMA son parciales; falta completar el comportamiento de libultra que realmente alcanza el juego y las tareas/secuencias de audio.
- **Prueba real:** falta producir un modulo WASM enlazado, conectarlo a un host HTML/JS, cargar una ROM GC EU MQ compatible y verificar una escena con entrada y audio.

El detalle tecnico y los hitos estan en [PORT_WEB_PLAN.md](PORT_WEB_PLAN.md). No se publicara GitHub Pages como si fuera el juego hasta que exista un artefacto ejecutable y probado.

## Reglas

- El codigo del juego y la logica proceden de este repositorio.
- Las adaptaciones para navegador quedan separadas del codigo original de plataforma cuando es posible.
- No se incluyen ROMs ni recursos protegidos en GitHub.
- Una prueba verde de una capa u objetos compilados no se declara como juego jugable.
