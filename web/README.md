# Port web directo de la decompilacion

## Estado

**Todavia no existe una version jugable del juego completo.** Este trabajo no usa Shipwright, Ship of Harkinian ni un port externo como motor sustituto: las piezas probadas se compilan desde el codigo de este repositorio.

La implementacion actual es una base tecnica parcial:
- Entrada de teclado y Gamepad API conectada a los tipos originales `PadMgr`/`Input`; usa `PadUtils_UpdateRelXY` del proyecto.
- Codigo original de angulos, geometria 3D y matrices convertido y ejecutado en WebAssembly.
- Decodificador F3DEX2 inicial: listas anidadas, segmentos, vertices, triangulos, matrices modelview/projection y pila push/pop.
- Rasterizacion inicial de triangulos sin textura con color por vertice en imagen RGBA5551 de 16 bits; respeta el rectangulo de scissor.
- Captura inicial de flags geometricos, color primario y color ambiental.
- Carga local de ROM `.z64`, `.v64` y `.n64`, normalizacion de endian, deteccion de `dmadata`, lectura VROM sin comprimir y Yaz0.
- Capa web inicial para `DmaMgr_Init`, `DmaMgr_RequestSync` y notificacion sin hilos de `DmaMgr_RequestAsync`.

El workflow **Web Port Input and RSP Geometry** compila esas partes con Emscripten y ejecuta pruebas en Node. El workflow **Web Port Source Audit** inventaria dependencias del fuente original.

## Probar la pagina de diagnostico

1. Abre la ultima ejecucion del workflow **Web Port Input and RSP Geometry** en la pestaña Actions.
2. Descarga el artefacto `web-port-subsystems-test`.
3. Sirve su `input-test.html`, `pad-smoke.js` y `pad-smoke.wasm` desde el mismo origen HTTP.
4. Selecciona tu ROM local en el control de archivo. La pagina mostrara si pudo normalizarla, localizar `dmadata` e inicializar la tabla de DMA.

La ROM se carga en la memoria del navegador; no se sube al repositorio. Abrir el HTML directamente desde `file://` puede impedir que el navegador cargue el archivo WASM, por lo que hay que servir esos archivos desde un sitio web o servidor local.

## Lo que falta para que sea jugable

La prueba de diagnostico no arranca `Main()` ni ninguna partida. Aun faltan:
- Capa de sistema operativo y planificador compatibles con los hilos, colas, temporizadores, interrupciones y eventos libultra.
- Integracion real del ciclo de video y framebuffers.
- RSP completo: iluminacion, normales, clipping, luces, textura, transformaciones de textura, sprites y otros comandos de microcodigo.
- RDP completo: TMEM/TLUT, carga y muestreo de texturas, combinadores, profundidad, scissor, dithering y modos de render.
- Audio y tareas AI/RSP de audio.
- Compilar el conjunto de fuentes y overlays que necesita el juego, reemplazando los modulos exclusivos de N64 sin cambiar su logica.
- Probar arranque, escenas, controles, guardado y estabilidad con una ROM local real.

El detalle tecnico y los hitos estan en [PORT_WEB_PLAN.md](PORT_WEB_PLAN.md). No se agrega una publicacion de GitHub Pages del juego hasta que exista un artefacto de juego real y probado.

## Reglas

- El codigo del juego debe proceder de este repositorio.
- Las adaptaciones para navegador deben quedar separadas del codigo de las plataformas originales cuando sea posible.
- No se incluyen ROMs ni recursos protegidos en GitHub.
- Una prueba verde de una capa no se declara como juego jugable.
