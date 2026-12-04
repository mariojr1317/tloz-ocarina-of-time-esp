# Localización al español

Este directorio inicia el catálogo de localización en español para el port web.

## Estado actual

- El cargador web tiene una traducción inicial aplicada por `web/patch_shell_es.py`.
- `es-ES.json` contiene las primeras etiquetas comunes y un glosario terminológico.
- El catálogo todavía **no se conecta a la tabla de mensajes del juego**. Por tanto, no debe anunciarse como una traducción jugable.
- La integración completa requiere que el motor pueda seleccionar y cargar una tabla española, y que se validen los recursos de texto, los menús dibujados como texturas y los caracteres especiales.

## Orden de trabajo

1. Estabilizar el catálogo y el glosario.
2. Preparar la carga de recursos de texto españoles en el motor sin modificar las tablas originales.
3. Incorporar traducciones autorizadas de diálogos, señales y descripciones, conservando IDs y códigos de control.
4. Traducir textos que estén dibujados dentro de imágenes o texturas.
5. Ampliar y probar la fuente para tildes, ñ, ü, ¿ y ¡.
6. Revisar saltos de línea, límites de caracteres y todos los cuadros en el juego.

## Formato del catálogo

- Las claves JSON son identificadores estables, no textos que se deban traducir.
- Los códigos como `[A]`, `[B]`, `[C-Up]` y `[Control-Pad]` representan controles del juego y deben conservarse literalmente cuando aparezcan en un mensaje.
- No se deben reemplazar IDs de mensajes ni eliminar comandos de color, pausas, cambios de cuadro o inserción de nombres.

## Validación

Desde la raíz del repositorio:

```bash
python3 web/validate_localization.py
```

El validador comprueba la estructura, las cadenas vacías y los códigos de control. No sustituye las pruebas visuales dentro del juego.
