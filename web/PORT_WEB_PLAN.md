# Plan tecnico: port web directo de la decompilacion

## Auditoria del codigo actual

Esta auditoria se hizo sobre main. Los siguientes puntos se comprobaron en los archivos del repositorio:

| Area | Evidencia | Consecuencia para WebAssembly |
|---|---|---|
| Compilacion | Makefile: COMPILER solo admite ido o gcc; define herramientas MIPS AS, LD, OBJCOPY y opciones -march=vr4300, -mabi=32 | No existe un target Emscripten; el build actual produce una ROM MIPS, no un ejecutable web |
| Sistema operativo | include/ultra64.h, src/libultra/, src/libu64/ | Hay que implementar o adaptar las funciones de sistema operativo, memoria, colas, temporizadores, DMA e interrupciones que el juego usa |
| Graficos | src/code/graph.c, src/code/sched.c, include/gfx.h, include/ultra64/rcp.h | El juego produce tareas y listas de comandos para RSP/RDP; el navegador necesita una implementacion compatible |
| Microcodigo | data/gspF3DZEX2.NoN.fifo.s, data/gspF3DZEX2.NoN.PosLight.fifo.s, data/gspS2DEX2d.fifo.s, rsp/ | Hay que resolver como se ejecutaran los comandos de geometria y sprites; no basta con presentar un canvas |
| Mandos | src/code/padmgr.c | La lectura Joybus debe conectarse a teclado, controles tactiles y Gamepad API |
| Audio | src/audio/, src/code/sched.c, include/audiomgr.h | El audio y sus tareas deben integrarse con el reloj y el dispositivo de audio del navegador |
| Recursos | assets/, tools/, spec/ | El proceso web debe cargar recursos generados por el proyecto sin incluir ROMs ni datos protegidos en el repositorio |

## Arquitectura objetivo

La idea es mantener la logica del juego y sustituir solo las partes que dependen del hardware:

1. **Compilacion:** crear un target de navegador separado del Makefile de ROM. Emscripten compilara las unidades C que sean compatibles; el codigo MIPS/ensamblador y las suposiciones de ABI deben clasificarse y adaptarse antes de incluirlos.
2. **Capa de sistema:** implementar las funciones OS que realmente usa el juego mediante servicios de navegador/WASM: reloj, mensajes, sincronizacion, memoria y ciclo principal. No se debe fingir que un hilo de consola equivale automaticamente a un hilo de libultra.
3. **Video:** mantener el formato de comandos que emite el juego y construir un backend que los interprete de forma compatible con el microcodigo usado por el juego. WebGL2 puede ser el destino de dibujo; el trabajo importante es reproducir las operaciones de geometria, texturas, combinadores, profundidad y sprites.
4. **Audio:** adaptar la produccion de audio a Web Audio, preservando el comportamiento de secuencias y efectos del proyecto.
5. **Entrada:** traducir teclado, controles tactiles y Gamepad API a la estructura de mandos que espera el juego.
6. **Guardado y archivos:** conectar los datos de partida y la carga de recursos con almacenamiento local del navegador, sin subir ROMs o archivos privados.

Esta arquitectura no incorpora otro motor de Zelda. El backend web debe servir al codigo decompilado de este repositorio.

## Bloqueos que deben resolverse

### ABI, orden de bytes y ensamblador

El build existente usa instrucciones MIPS R4300, ABI O32, ensamblador MIPS y enlazador MIPS. El target WebAssembly habitual es wasm32 y tambien usa punteros de 32 bits, asi que el tamano del puntero por si solo no es el bloqueo. Sin embargo, WebAssembly tiene otra ISA y convenciones de llamada, y su memoria es little-endian mientras que N64 es big-endian. Hay que localizar ensamblador, intrinsics, acceso a registros, conversiones de endian y estructuras cuya distribucion de memoria sea parte del comportamiento. Tambien deben verificarse alineacion y empaquetado de estructuras. La conversion no es un simple cambio de CC.

### libultra y planificador

main.c, sched.c y padmgr.c dependen de gestores y operaciones del entorno N64. El planificador organiza tareas graficas y de audio y se coordina con eventos de hardware. Hay que identificar las funciones OS efectivamente alcanzadas durante el arranque y proveer una implementacion web coherente.

### RSP/RDP

Las listas GBI no son llamadas WebGL. La capa web debe decodificar el microcodigo que usa el juego y reproducir sus efectos. Es una parte central del port y no debe reemplazarse por una escena 3D de demostracion.

## Hitos de desarrollo

- [x] **Inventario inicial:** auditoria estatica automatizada de 1,721 archivos; se detectaron referencias de plataforma, ensamblador inline y macros GBI. El workflow `Web Port Source Audit` publica el resumen en Actions.
- [x] **Entrada WASM inicial:** adaptador de teclado/Gamepad a `PadMgr` y `Input`; compila junto con `src/libu64/pad.c` original y usa `PadUtils_UpdateRelXY`.
- [x] **Matematicas originales:** `sys_math_atan.c`, `sys_math3d.c`, `z_skin_matrix.c` y `libultra/gu/mtxutil.c` compilan y pasan pruebas en WASM.
- [x] **RSP geometrico inicial:** decodificacion de display lists F3DEX2, segmentos, vertices, triangulos, matrices 16.16 y stack modelview; captura basica de flags geometricos y colores RDP.
- [x] **ROM/DMA inicial:** normalizacion local de `.z64/.v64/.n64`, lectura fisica, exploracion de `dmadata`, lectura VROM sin comprimir y Yaz0 mediante el descompresor del proyecto. El wrapper web implementa `DmaMgr_Init`, `DmaMgr_RequestSync` y una version sin hilos de `DmaMgr_RequestAsync`.
- [x] **Colas de mensajes no bloqueantes:** `osCreateMesgQueue`, `osSendMesg`, `osRecvMesg` y `osJamMesg`; las pruebas verifican FIFO, insercion al inicio y errores en cola vacia/llena. Las operaciones bloqueantes devuelven error hasta conectar el scheduler de fibers.
- [x] **Prototipo de fibers:** prueba con `emscripten_fiber_init`, `emscripten_fiber_init_from_current_context` y `emscripten_fiber_swap`; dos pilas independientes se suspenden y reanudan en el orden esperado. Es una prueba aislada, no una implementacion completa de `OSThread`.
- [ ] **Hito 1 — inventario de compatibilidad completo:** localizar ensamblador MIPS, intrinsics, APIs libultra usadas y dependencias de hardware; separar codigo portable de codigo especifico de plataforma.
- [ ] **Hito 2 — arranque WASM minimo:** compilar un subconjunto real de este codigo con Emscripten y una capa de sistema inicial. El resultado debe ser un artefacto compilado, no solo un HTML vacio.
- [ ] **Hito 3 — salida de video completa:** matrices de luces, transformacion de normales, clipping, texturas/TMEM/TLUT, combinadores, profundidad, scissor y los comandos RDP usados por una escena real. La prueba actual solo rasteriza triangulos de prueba con color por vertice.
- [ ] **Hito 4 — audio y entrada:** reproducir audio y controlar el juego desde navegador.
- [ ] **Hito 5 — guardado y prueba:** guardar localmente, probar el arranque y documentar compatibilidad y fallos.

## Progreso verificado del arranque web

- El punto de entrada `WebGame_Start` prepara el modo VI NTSC de 60 Hz usado por el objetivo GC EU Master Quest, crea el hilo original `Main` y expone funciones para avanzar un fotograma y consultar el framebuffer.
- `web/port/z_game_dlftbls_web.c` define la tabla de estados original para codigo enlazado estaticamente. Los estados ya no dependen de overlays MIPS en tiempo de ejecucion cuando sus fuentes C estan incluidas en WASM.
- `web/port/z_actor_dlftbls_web.c` marca los perfiles de actores como codigo estatico y hace que el camino original de `Actor_Spawn` use el perfil directamente.
- `web/port/z_effect_soft_sprite_dlftbls_web.c` aplica el mismo enfoque a los perfiles de efectos de sprite.
- El workflow `Web Game Bootstrap Source Probe` ha compilado correctamente a objetos wasm32 el arranque original, `z_play.c`, `z_scene.c`, `z_room.c`, las tablas web de estados/actores/efectos, `z_DLF.c`, el sistema original de efectos y los adaptadores web.

**Limite de esta verificacion:** el workflow compila objetos individuales; no realiza el enlace final ni ejecuta el juego. Tampoco compila aun todos los actores/estados/efectos. Por ejemplo, `src/code/z_actor.c` necesita `assets/objects/gameplay_dangeon_keep/gameplay_dangeon_keep.h`, que no esta presente en el repositorio. El extractor original genera este tipo de recursos a partir de los segmentos de la ROM; no debe sustituirse por encabezados vacios.

La configuracion actual de compilacion apunta a `gc-eu-mq` (`OOT_VERSION=14`). El hecho de que el cargador acepte `.z64/.v64/.n64` solo cubre el orden de bytes; no valida que la revision de la ROM sea la que corresponde al codigo.

## Estado de la capa parcial

El workflow `Web Port Input and RSP Geometry` compila adaptadores y ejecuta pruebas en Node. El workflow `Web Game Bootstrap Source Probe` compila unidades originales a objetos wasm32. **Ninguno produce un juego ejecutable.** El archivo `web/input-test/input-test.html` sigue siendo solo una pagina diagnostica. Siguen pendientes el enlace WASM completo, la extraccion de recursos de la ROM objetivo, los modulos de actor/estado/efecto, RSP/RDP compatible con escenas reales, el host de navegador, audio y pruebas de juego real.

## Criterio para habilitar GitHub Pages

No se agregara un workflow de despliegue hasta que el pipeline compile desde este repositorio y produzca los archivos requeridos por el navegador. Un build verde que solo compile un motor externo no cuenta como port de esta decompilacion.
