# Armonias VST (primera versión)

Instalar: Visual Studio 2022 (C++ para escritorio), CMake y Git.
Compilar: `cmake -B build -A x64` y `cmake --build build --config Release`
Copiar `build/VocalHarmony_artefacts/Release/VST3/Armonias VST.vst3` a `C:\Program Files\Common Files\VST3\`.

En FL Studio: Manage plugins > Find installed plugins, añade Armonias VST a un canal del mixer,
arrastra el WAV de tu voz al plugin (o usa CARGAR VOZ), ANALYZE, GENERATE, PREVIEW.

VST3 no puede leer los clips de la playlist ni escribir en ella. Por eso se carga el archivo y
se exporta desde el panel; luego arrastra los WAV desde el Explorador a la playlist.

Los archivos cargados y ajustes no se guardan con el proyecto de FL Studio: exporta antes de cerrar.

Pendiente: grabar desde la pista, reverb/delay/chorus, FORMANT, TUNING, MIX, UNDO/REDO,
armonía personalizada por nota y medidores.
