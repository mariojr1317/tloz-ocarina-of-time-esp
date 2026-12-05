# Port web directo de la decompilacion

## Estado actual

Esta carpeta contiene la auditoria y la planificacion tecnica del port web directo. **Todavia no existe una version jugable en navegador ni un build WebAssembly funcional.**

El objetivo es compilar y adaptar el codigo de este repositorio (`src/`, `include/`, `data/`, `assets/`) para navegador, conservando la logica del juego. No se usara Ship of Harkinian, Shipwright ni otro port de Zelda como sustituto del codigo fuente.

## Por que no hay un `index.html` jugable todavia

El `Makefile` original produce una ROM para Nintendo 64/GameCube/iQue. Sus compiladores, ensamblador y enlazador trabajan con MIPS, ABI de 32 bits y el procesador R4300. Emscripten no puede convertir ese resultado en una aplicacion web con solo cambiar las opciones de compilacion.

Ademas, el juego llama a servicios de libultra y programa tareas de RSP/RDP. En navegador hay que proporcionar equivalentes para el sistema operativo, la entrada, el audio, el video y la ejecucion de esos comandos graficos. La auditoria y los bloqueos estan descritos en [PORT_WEB_PLAN.md](PORT_WEB_PLAN.md).

## Reglas del port

- El codigo de juego debe proceder de este repositorio.
- Las adaptaciones para navegador deben estar separadas del codigo de las plataformas originales siempre que sea posible.
- No se incluira una ROM ni archivos extraidos protegidos en el repositorio o en GitHub Pages.
- No se declarara un build como funcional hasta que compile desde este codigo y se pruebe en navegador.
- El flujo de GitHub Pages se agregara cuando exista un artefacto web real que publicar.

## Siguiente objetivo verificable

Construir una capa de plataforma web pequena y comprobable, y clasificar las dependencias MIPS/libultra que impiden compilar directamente. Despues se podran adaptar por etapas el planificador, los mandos, el renderizado y el audio. No se debe confundir una pagina de prueba o un shell HTML con el juego funcionando.
