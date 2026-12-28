# Proyectos de Luma 1.0

Guardados por Luma 1.0.0 (compilado desde la etiqueta `1.0.0`) con un programa
que crea canales, presets, efectos, regiones y un flow con la API de la 1.0, y
los guarda con su `ProjectManager`. Los usa `tests/tst_migration.cpp`.

- **Teatro 1.0**: 12 canales, 3 presets, EQ, reverb, delay y distorsión (que la
  2.0 ya no tiene), tono y velocidad, región, orden de canales, cuadrícula, un
  flow y una pista fuera del proyecto. La ruta de esa pista se cambió después a
  `/media/otro-equipo/sonido/externo.wav`, que no existe en ningún equipo: así
  el test comprueba el aviso de pistas que faltan.
- **Radio 1.0**: 8 canales y un solo preset.

No se deben volver a guardar con la 2.0: son la referencia del formato 1.0.
