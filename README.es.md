# District Planner — un mod de planificación y construcción para Workers & Resources: Soviet Republic

<p align="center">
  <img src="docs/img/logo.png" alt="District Planner" width="160">
</p>

<p align="center"><b>Mod gratuito. Si te gusta, puedes apoyar su desarrollo:</b></p>

<p align="center">
  <a href="https://github.com/sponsors/Jaroslawczyk"><img alt="GitHub Sponsors" src="https://img.shields.io/badge/GitHub%20Sponsors-Sponsor-EA4AAA?style=for-the-badge&logo=githubsponsors&logoColor=white"></a>
  <a href="https://ko-fi.com/jaroslaw_moder"><img alt="Ko-fi" src="https://img.shields.io/badge/Ko--fi-Support-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white"></a>
  <a href="https://www.buymeacoffee.com/jaroslaw_moder"><img alt="Buy Me a Coffee" src="https://img.shields.io/badge/Buy%20Me%20a%20Coffee-Donate-FFDD00?style=for-the-badge&logo=buymeacoffee&logoColor=black"></a>
  <a href="https://www.patreon.com/c/Jaroslaw_moder"><img alt="Patreon" src="https://img.shields.io/badge/Patreon-Support-F96854?style=for-the-badge&logo=patreon&logoColor=white"></a>
  <a href="https://www.donationalerts.com/r/jaroslaw_moder"><img alt="DonationAlerts" src="https://img.shields.io/badge/DonationAlerts-Donate-F57D07?style=for-the-badge"></a>
  <a href="https://youtube.com/@jaroslaw-moder"><img alt="YouTube" src="https://img.shields.io/badge/YouTube-Subscribe-FF0000?style=for-the-badge&logo=youtube&logoColor=white"></a>
</p>

**Languages:** English · [Русский](README.ru.md) · [Polski](README.pl.md) · [Français](README.fr.md) · [Español](README.es.md) · [简体中文](README.zh.md)

District Planner es un mod no oficial para *Workers & Resources: Soviet Republic*. Delimitas un trozo de terreno en
el mapa y eliges qué debe haber allí. El mod dibuja sobre el mundo del juego un plan completo: viviendas,
servicios, calles, accesos, caminos peatonales, paradas de autobús, nodos de suministros y líneas eléctricas.
Después **construye todo el plan en el juego real con un solo botón**. Construye en el modo de construcción que
hayas seleccionado en el juego, y el juego cobra como de costumbre.

Además de distritos residenciales, el mod planifica parques, zonas industriales con cadenas de producción, rutas
de carretera y ferrocarril con puentes, túneles e intercambiadores. También calcula el transporte público,
muestra estadísticas de zona y demuele zonas.

La interfaz está **en inglés por defecto**. En *Ajustes* se pueden elegir diez idiomas más: Русский, Polski,
Deutsch, Français, 简体中文, Español, العربية, Slovenčina, Čeština, Српски.

> **Versiones del juego compatibles:** ambas opciones de inicio, 64 bits. DirectX 11.1 (`SOVIET64.exe`): 1.1.1.13 y las builds de Steam 26898154 / 26953348. DirectX 11.0 (`SOVIET.exe`): build de Steam 26953348.
> En cualquier otra versión el mod sigue dibujando planes, pero los botones de construcción quedan desactivados.
> Las funciones internas del juego cambian de dirección entre versiones, y llamar a una dirección equivocada
> haría que el juego se cerrara. Entonces el registro muestra `direct build calls: this game build is not supported`.

---

## Contenido

1. [Instalación](#instalación)
2. [Uso del mod](#uso-del-mod)
3. [Cómo funciona — y por qué así](#cómo-funciona--y-por-qué-así)
4. [Arquitectura](#arquitectura)
5. [De dónde proceden los datos](#de-dónde-proceden-los-datos)
6. [Traducciones](#traducciones)
7. [Compilación desde el código fuente](#compilación-desde-el-código-fuente)
8. [Depuración y banderas de prueba](#depuración-y-banderas-de-prueba)
9. [Limitaciones](#limitaciones)
10. [Licencias y descargo de responsabilidad](#licencias-y-descargo-de-responsabilidad)

---

## Instalación

**No hay que compilar ni instalar nada** — el mod es un solo archivo.

1. Descarga `DistrictPlanner-vX.Y.Z.zip` desde [Releases](https://github.com/Jaroslawczyk/SovietRepubPlanner/releases/latest).
2. Descomprime `dinput8.dll` en la carpeta del juego, junto a `SOVIET64.exe`. Sirve cualquiera de los dos botones de inicio (DirectX 11.0 u 11.1).
   (Steam: clic derecho en el juego → *Administrar* → *Ver archivos locales*).
3. Inicia el juego como siempre y carga una partida. Los 8 botones del mod aparecen a la derecha; **F8** abre el planificador.
4. Para desinstalar, borra `dinput8.dll` de la carpeta del juego.

Solo hace falta Windows 10/11 (64 bits): sin Visual C++ Redistributable, sin .NET, sin cargador de mods. Si otro mod ya
usa `dinput8.dll` (algunos cargadores de mods lo hacen), solo se puede instalar uno de los dos.
Compilarlo uno mismo solo hace falta para el desarrollo — véase [Compilación desde el código fuente](#compilación-desde-el-código-fuente).

Vale cualquier tarjeta gráfica en la que funcione el juego. La interfaz se adapta a la resolución de pantalla; el tamaño se cambia en los ajustes del mod.

**Linux / Steam Deck** (sin probar): añade `WINEDLLOVERRIDES="dinput8=n,b" %command%` a las opciones de lanzamiento del juego en Steam, o Proton no cargará el `dinput8.dll` del mod.

El mod escribe estos archivos junto al exe:

| Archivo | Finalidad |
|---|---|
| `DistrictPlanner.log` | Registro: qué se cargó, enganchó, planificó y construyó, además de los errores |
| `DistrictPlanner.ini` | Posiciones y tamaños de las ventanas de ImGui |
| `DistrictPlanner.settings.txt` | Tus elecciones (idioma, tipos de carretera, normas …) |
| `DistrictPlanner.metrics.txt` | Tiempos y contadores de llamadas para diagnóstico |

**Guarda antes de construir.** Una construcción o una nivelación del terreno no se pueden deshacer con un solo botón.

---

## Uso del mod

Una vez cargada una partida, aparece una columna de ocho botones en el lado derecho de la pantalla. Cada uno abre una ventana.
El botón del distrito (también **F8**) se puede arrastrar.

| Botón | Ventana | Qué hace |
|---|---|---|
| Casas | **District Planner** | Distrito residencial dentro de cualquier contorno |
| Árboles | **Parques** | Parques, rótulos hechos de plantas, pinceles de plantación |
| Fábrica | **Industria** | Cadena de producción y zona industrial para ella |
| Carretera | **Infraestructura** | Rutas de carretera / ferrocarril con puentes, túneles, intercambiadores |
| Autobús | **Transporte público** | Qué vehículos, y cuántos, necesita una línea |
| Gráfico | **Zona** | Qué hace falta para terminar una zona y qué consumen y producen sus edificios |
| Excavadora | **Eliminar** | Demoler todo lo que haya en una zona marcada |
| Engranaje | **Ajustes** | Idioma, paradas automáticas, releer los datos del juego |

### District Planner (pestañas)

- **Área** — cómo marcar el terreno:
  - *Rectángulo*: dos clics en esquinas opuestas.
  - *Polígono*: haz clic en cada esquina y ciérralo pulsando el primer punto o con **Intro**.
  - *Pincel*: mantén pulsado el botón izquierdo y pinta. El radio es ajustable. **Intro** o *Hecho* termina.
  - El clic derecho cancela. *Restablecer* borra el área. *Al plan* mueve la cámara hasta él.

  Esta pestaña también incluye: rotación de la disposición o alineación con las carreteras del juego, resaltado
  de pendientes fuertes, desnivel permitido bajo un edificio, objetivo de población, densidad, tipo de disposición
  y una ronda perimetral a lo largo del contorno.
- **Casas** — qué edificios residenciales usar, como iconos (en el orden del menú de construcción del juego) o
  como tabla con búsqueda, filtros y proporciones. Si no eliges nada, el mod elige por sí mismo.
- **Servicios** — tiendas, guarderías, escuelas, sanidad, etc. Puedes activar cada uno, elegir el edificio y
  fijar su norma (uno por cada N habitantes). Los servicios se colocan según la demanda y la distancia a pie.
- **Carreteras** — tipos de calles, accesos y caminos peatonales, y paradas de autobús. Las paradas se colocan
  automáticamente según la cobertura a pie, o a mano. Las paradas se pueden arrastrar por el mapa, y el plan se
  recalcula.
- **Suministros** — nodos de agua, alcantarillado, calefacción y electricidad con sus radios de servicio y
  cargas reales.
- **Parques / Listos / Boceto** — parques dentro del distrito, conjuntos de distritos ya preparados (aldea,
  poblado, manzana de jrushchovkas, microdistrito, manzana de casco antiguo) y una vista de boceto rápido.

El resumen de la parte inferior muestra casas, residentes, longitudes, movimientos de tierra, distancias a
paradas y servicios, y lo que no cupo.

- **Nivelar el terreno bajo los edificios** — instantáneo y gratuito; se salta la economía del juego.
- **Construir todo de una vez** — orden: calles, edificios, accesos, caminos peatonales, comprobación de
  entradas, líneas de suministros. El propio juego comprueba cada pieza. Si el juego rechaza una pieza, el mod
  prueba otras variantes y después repara los huecos. El resultado se escribe en la parte inferior del panel y en
  el registro (`instant build summary`).

### Otras ventanas

- **Parques** — nueve estilos de parque (formal, paisajístico, deportivo, bulevar, plaza conmemorativa …) con
  densidad y semilla. Los *parques listos* son conjuntos fijos. *Rótulos* escribe texto con árboles o arbustos.
  *Plantación* es un conjunto de pinceles: una franja, un perímetro (cuadrado, círculo, polígono) o un área, con
  las especies de plantas y proporciones elegidas, y figuras (símbolos o tu propia imagen) dibujadas con plantas.
- **Industria** — elige un producto y una producción anual. El mod construye toda la cadena de proveedores
  (primero en profundidad), almacenes, cintas transportadoras y logística, y los dispone en una zona industrial
  que tú delimitas. Los *complejos listos* son conjuntos fijos, como una planta alimentaria o una acería.
- **Infraestructura** — una *ruta* de carretera o ferrocarril dibujada por puntos: tipo de carretera, puentes
  sobre el agua, túneles a través de colinas, carreteras de sentido único y paralelas, curvas ajustadas a las
  reglas del juego. *Intercambiadores* ofrece tréboles, diamantes, trompetas y empalmes ferroviarios (paso
  elevado, ramal, triángulo de inversión).
  El ferrocarril tiene sus propias reglas: arcos que se continúan entre sí, como los dibuja la herramienta del
  juego; una segunda vía a 6 m o más; estaciones en sus puntos intermedios; accesos rectos a
  los puentes; no cruza una carretera en su curva.
  La ruta se traza con rectas y arcos suaves teniendo en cuenta la altura: en la montaña sube en zigzag, el terreno
  se nivela en una plataforma limpia con taludes naturales (opcionalmente una sola para las dos calzadas, desde 12 m).
  El modo *a través* toma el camino más corto: desmontes profundos y terraplenes altos, con deslizadores de pendiente y profundidad.
- **Infraestructura → Tráfico** — cruces y calles del tráfico propio del juego, con clics en el mapa:
  - Modo de cruce: sin señales, vías preferentes o semáforos. Los giros permitidos desde cada entrada se dibujan como
    arcos y flechas sobre el asfalto. Un giro se puede prohibir a todos o solo a coches, autobuses, camiones,
    maquinaria agrícola, tranvías o trenes. Los vehículos que ya circulan buscan enseguida otro camino.
  - Límites de velocidad 30–90, prohibiciones por tipo y peso de vehículo, calles de sentido único, quitar señales,
    mejorar una calle a cualquier tipo de vía (también bulevar), farolas y postes al otro lado.
  - **Trenes por carretera:** una vía con raíles de tranvía se puede unir al ferrocarril con puertas de tranvía. El
    tren circula por ella entero, respeta los límites y señales, se detiene en rojo, guarda distancia con los
    vehículos y otros trenes de delante, y coches y autobuses esperan en vez de chocar con el tren.
  - **Señales para trenes y tranvías** en vías con raíles: dividen la vía en cantones; un tren o tranvía espera ante
    la señal mientras el cantón hasta la siguiente señal está ocupado.
  - Coches, autobuses y camiones no adelantan en los últimos 100 m antes de un cruce ni en vías con raíles.
  - Los semáforos del juego solo funcionan con electricidad de una subestación cerca del cruce. La pestaña lo avisa
    cuando un cruce tiene semáforos sin corriente.
- **Transporte público** — marca una línea (A, paradas, B) e introduce los pasajeros por día. El mod sugiere el
  tipo de transporte y el número de vehículos, usando la lista de vehículos del juego, los precios, los años y
  los países.
- **Zona** — recursos y dinero necesarios para terminar todo lo de la zona, trabajadores con una carga elegida,
  y lo que los edificios consumen y producen.
- **Eliminar** — marca una zona y confirma. Los edificios y las obras se eliminan directamente. Las carreteras,
  líneas y árboles se eliminan con el pincel *Demoler* del propio juego.

---

## Cómo funciona — y por qué así

### Por qué una DLL y no un mod de scripts

El lenguaje de scripts integrado en el juego (scripts Pyrois en `media_soviet/scripts`) no puede colocar edificios
ni trazar carreteras. Los archivos ini del juego describen edificios pero no contienen lógica de planificación.
Por tanto, la única forma de *construir* desde un mod es ejecutar código dentro del proceso del juego y llamar a
las propias funciones de construcción del juego. Este mod hace eso.

### Entrar en el juego: el proxy `dinput8.dll`

El juego carga `dinput8.dll` desde su propia carpeta antes que la del sistema, que es el orden estándar de
búsqueda de DLL de Windows. El mod exporta las mismas funciones que la biblioteca DirectInput real
(`src/dinput8.def`) y reenvía cada llamada a `C:\Windows\System32\dinput8.dll`. Por eso instalarlo es solo copiar
un archivo, y desinstalarlo es solo borrarlo. No se modifica ningún archivo del juego.

### Ver y controlar el motor: ganchos IAT en `C3DDLL64.dll`

El motor del juego `C3DDLL64.dll` exporta unos 2200 métodos de C++ con nombre (`C3D_CAMERA`, `C3D_TERRAIN`,
`C3D_INPUT`, `C3D_BUILDING`, `C3D_FOREST` …). `SOVIET64.exe` los importa por nombre. El mod reescribe entradas de
la **tabla de direcciones de importación** del exe, de modo que el juego llama primero al mod y este llama
después al original (`src/engine.cpp`). Esto es estable entre actualizaciones del juego, porque los nombres de
importación no cambian, a diferencia de las direcciones del código. A través de estos ganchos el mod lee la
cámara, las alturas del terreno, el ratón y el teclado, los edificios existentes y los bosques.

### Dibujar el panel: `IDXGISwapChain::Present`

La superposición se dibuja con Dear ImGui sobre DirectX 11. El mod engancha el `Present` de la cadena de
intercambio del juego. El gancho se instala **tarde**, después de que el juego haya creado su propio dispositivo:
engancharlo antes hacía que el juego se cerrara al arrancar. La entrada pasa por un gancho `WH_GETMESSAGE`, no
por subclasificación de la ventana, y los bytes del ratón y del teclado se leen directamente del objeto
`C3D_INPUT`. El juego usa DirectInput en modo exclusivo, por lo que los mensajes normales de ventana nunca llegan.

### Construir: llamar a las propias herramientas del juego

La lógica de construcción (colocar edificios, carreteras, caminos peatonales, líneas de suministros) vive dentro
de `SOVIET64.exe`, que no tiene símbolos. Se encontró mediante ingeniería inversa: referencias cruzadas de
cadenas, la tabla de funciones `.pdata`, desensamblado y registro de las propias llamadas del juego mientras un
jugador usa una herramienta. El mod llama a las mismas funciones que las herramientas del juego:

- **Edificios** — la función de actualización de la herramienta de construcción con «colocar si es válido», el
  mismo camino que usa el juego al pegar una zona copiada. La rotación y el espejado se pasan directamente.
- **Líneas** (carreteras, caminos peatonales, ferrocarril, tuberías, cables, puentes, túneles) — las funciones
  *start / update / commit* del gestor de redes, con ajuste a los objetos existentes.
- **Sonda de validez** — antes de confirmar, el mod lee la bandera *valid* de la vista previa (`mgr+0x315`). Así
  puede probar muchas variantes (otro ángulo, otro punto, un cable subterráneo en lugar de una línea aérea)
  **sin construir nada**, en lugar de adivinar las reglas del juego.
- **Los árboles** se plantan dentro del propio `C3D_FOREST::Refresh` del motor, en el hilo de renderizado, porque
  plantar desde otro hilo hacía fallar el renderizador.

Cada una de estas llamadas se ejecuta **en el hilo de actualización del juego**. El mod llega ahí mediante su
gancho de `CommonInterfaceGetButtonPress("TOOL_CANCEL")`, que el juego consulta en cada fotograma. Llamar desde
cualquier otro hilo corrompe el estado del juego.

Como el propio juego acepta o rechaza cada pieza y la cobra, el mod nunca edita el dinero, los recursos ni los
archivos de guardado. Todo lo que se construye es construcción corriente del juego. Solo *Nivelar el terreno*
escribe el terreno directamente, y el panel lo indica.

### Distintas versiones del juego

Las direcciones de las funciones del exe y los desplazamientos de los campos del objeto de estado del juego
cambian con cada actualización. El mod mantiene una tabla por versión (`kBuilds` en `src/engine.cpp`), que
reconoce por el `SizeOfImage` del exe. En una versión desconocida los botones de construcción se desactivan en
lugar de arriesgarse a un fallo. El método de adaptación se describe en [docs/internals.md](docs/internals.md).

---

## Arquitectura

```
SOVIET64.exe ──loads──▶ dinput8.dll (this mod)
                          │
   main.cpp ──────────────┤  exportaciones proxy → System32\dinput8.dll
                          │  gancho tardío de IDXGISwapChain::Present → fotograma de ImGui
                          │  gancho WH_GETMESSAGE, fuentes, carga de iconos/texturas (WIC, DDS)
                          │
   engine.cpp ────────────┤  ganchos IAT en las importaciones de C3DDLL64 (cámara, terreno, entrada, edificios, bosque)
                          │  tabla de direcciones por versión (kBuilds), acceso al estado del juego (G)
                          │  cola de trabajos de construcción instantánea ejecutada en el hilo del juego
                          │  informes de redes (lo que está realmente conectado), análisis de zona, demolición
                          │
   catalog.cpp ───────────┤  tipos de edificio desde media_soviet/buildings_types/*.ini + .bbox y carpetas DLC,
                          │  conexiones, cargas (fórmulas de calor/electricidad del exe), nombres de soviet<Lang>.btf
                          │
   planner.cpp ───────────┤  geometría pura: contorno → calles, manzanas, hileras de casas, servicios, paradas,
                          │  caminos peatonales, nodos y líneas de suministros; red peatonal (Dijkstra)
                          │
   ui.cpp ────────────────┤  ventanas, pestañas, selección en el mapa, vista previa del plan sobre el terreno, ajustes
     ├─ parks.inl, plants.inl, plantbrush.inl, plantfigures.inl   parques y plantación
     ├─ industry.inl                                              cadenas de producción, zonas industriales
     ├─ transport.inl                                             calculadora de transporte, rutas, banderas de prueba
     ├─ interchange.inl                                           intercambiadores de carretera y ferrocarril
     ├─ zone.inl, demolish.inl, presets.inl                       estadísticas de zona, eliminación, conjuntos listos
                          │
   i18n.cpp + lang_data.inl  traducción T(), conformación del árabe y orden de derecha a izquierda
   diag.cpp / diag.h         llamadas protegidas, rastro de fallos, métricas, asserts de ImGui al registro
```

### Hilos

| Hilo | Qué se ejecuta en él |
|---|---|
| Hilo de renderizado (gancho `Present`) | Interfaz ImGui, dibujo de la superposición, plantación de árboles dentro de `C3D_FOREST::Refresh` |
| Hilo de actualización del juego (gancho de consulta `TOOL_CANCEL`) | Cada llamada al código de construcción del exe: edificios, líneas, demolición, ajuste, sondas |
| Hilo de trabajo del plan | Reconstrucción del plan (`RegenStart` / `RegenPoll` en `ui.cpp`) para que el juego nunca se congele |

La interfaz nunca llama directamente al código de construcción. Pone **trabajos instantáneos** en una cola
(`eng::QueueInstant`), y el hilo del juego ejecuta unos pocos por fotograma. El resultado de cada trabajo se
comprueba contra las redes reales del juego: la longitud de los vectores de los gestores y los registros de
conexión de los edificios. Así, el resumen informa de lo que realmente existe, no de lo que se pidió.

### Flujo del plan

1. **Contorno** (rectángulo, polígono o pincel) → polígono en coordenadas del mundo.
2. **Ráster**: alturas del terreno, pendientes, edificios existentes, carreteras y agua leídos del motor.
3. **Planificador** (`planner.cpp`): esqueleto de calles (anillo / cuadrícula / aldea), manzanas, hileras de casas
   elegidas del catálogo, servicios según la demanda y la distancia a pie, paradas según la cobertura, red de
   caminos peatonales, nodos de suministros dentro de sus radios reales.
4. **Vista previa**: el plan dibujado sobre el terreno (pendientes, desmonte/terraplén, fantasmas de edificios, líneas).
5. **Construcción**: trabajos en cola en el orden calles → edificios → accesos → caminos peatonales →
   suministros, cada uno comprobado; las piezas rechazadas reciben variantes; los huecos se reparan; se escribe
   un informe de redes.

### Robustez

- `diag::Guard` / `DIAG_SCOPE` envuelven las llamadas arriesgadas en manejadores SEH y de excepciones de C++. Un
  fallo se registra con módulo + desplazamiento y un rastro de lo que se estaba ejecutando, y el mod desactiva esa
  función en lugar de matar el juego.
- Los asserts de ImGui se fuerzan como líneas de registro (`src/imgui_assert.h`).
- `build\dinput8.map` convierte un desplazamiento registrado en un nombre de función.

---

## De dónde proceden los datos

El mod **no contiene archivos del juego**. Todo se lee en tiempo de ejecución desde tu instalación:

| Datos | Origen |
|---|---|
| Edificios: tamaño, entradas, conexiones, trabajadores, capacidad, consumo, producción, estilo | `media_soviet/buildings_types/*.ini`, `*.bbox`; DLC: `media_soviet/dlc*/buildings/<id>/building.ini` |
| Iconos de edificios | `media_soviet/editor/tool_<id>.png`, DLC `imagegui.png` |
| Nombres de edificios, vehículos, países, recursos | `media_soviet/soviet<Language>.btf` (las traducciones del propio juego) |
| Vehículos: capacidad, velocidad, precio, años, país, imagen | `media_soviet/{vehicles,trains,helicopters,airplanes}/<id>/script.ini`, `preview.dds` |
| Cargas de calor / electricidad, radios de servicio, códigos de rechazo | obtenidos por ingeniería inversa de `SOVIET64.exe` (documentados en `docs/`) |
| Terreno, objetos existentes, estado de construcción, precios | leídos en vivo del motor y del estado del juego |

Todo lo aprendido sobre el juego está anotado en [docs/](docs/README.md), con una etiqueta de origen para cada
dato (files / game / code / unverified): las reglas en `mechanics.md`, las direcciones del exe en `internals.md`,
tablas generadas de todos los edificios y cargas, y la hoja de ruta del desarrollo.

---

## Traducciones

- El código escribe cada cadena de la interfaz en ruso, envuelta en `T("…")`. El texto en ruso es la clave.
- `tools/lang/strings.json` contiene todas las claves con su texto en inglés. `tools/lang/<code>.json` contiene los otros
  idiomas, y `tools/lang/names_ar.json` contiene los nombres árabes de los objetos del juego, porque el juego no
  tiene archivo en árabe.
- Los nombres de edificios y vehículos proceden del propio archivo `.btf` del juego para el idioma elegido. Si
  falta un nombre, se usa el inglés.
- El árabe lo conforma el mod (formas de letras unidas, lam-alef) y lo ordena de derecha a izquierda, porque
  ImGui solo dibuja texto de izquierda a derecha.
- La fuente es Segoe UI con Tahoma y Microsoft YaHei combinadas. Los glifos se cargan bajo demanda, de modo que
  el chino y el árabe funcionan sin un atlas de fuente enorme.

Para añadir o cambiar una cadena:

```bat
python tools\lang_extract.py      :: recoge las claves de src\ en tools\lang\strings.json
rem   añade el texto en inglés y las traducciones en tools\lang\*.json
python tools\lang_check.py        :: todas las claves presentes, mismo orden de %d/%s, mismos ##id y \n
python tools\gen_lang.py          :: escribe src\lang_data.inl
build.bat
```

---

## Compilación desde el código fuente

Requisitos: Windows, Visual Studio o Build Tools con la carga de trabajo «C++ x64», git, y Python 3 para las
herramientas de traducción.

```bat
git clone git@github.com:Jaroslawczyk/SovietRepubPlanner.git DistrictPlanner
cd DistrictPlanner
build.bat
```

`build.bat` encuentra Visual Studio mediante `vswhere`. En la primera ejecución clona Dear ImGui en
`third_party\imgui` en un commit fijado y probado. Salida: `build\dinput8.dll` y `build\dinput8.map`. Copia la
DLL junto a `SOVIET64.exe`.

Arneses de prueba sin conexión (no hace falta el juego): `tools\plan_test.bat` y `tools\park_test.bat` compilan el
planificador con un motor simulado y renderizan el plan en un PNG.

---

## Depuración y banderas de prueba

El registro es `DistrictPlanner.log`, junto a `SOVIET64.exe`. Los archivos de bandera colocados junto al exe el mod
los lee una vez y los borra:

| Archivo | Contenido | Efecto |
|---|---|---|
| `DistrictPlanner.selftest` | `1` normal, `3` denso, `4` aldea, `5` contorno libre con ronda perimetral | Planifica un distrito de prueba en terreno llano libre cerca de la cámara |
| `DistrictPlanner.instant` | — | Construye el plan actual |
| `DistrictPlanner.netreport` | `x z r` | Escribe en `DistrictPlanner.report.txt` lo que está realmente conectado alrededor de un punto |
| `DistrictPlanner.uitest` | `set`, `inf`, `tr …`, `park`, `off` | Abre o cierra ventanas (para capturas de pantalla) |
| `DistrictPlanner.lang` | `en`, `de`, `zh` … | Cambia el idioma de la interfaz |
| `DistrictPlanner.hide` | — | Oculta la superposición para capturas de pantalla limpias |
| `DistrictPlanner.goto` / `.lookat` | `x z` | Mueve la cámara |
| `DistrictPlanner.stamptest` | `kind idx [x z angle]` | Coloca un conjunto listo (1 distrito, 2 parque, 3 industria) |
| `DistrictPlanner.tool` | `<tool name>` | Selecciona una herramienta del juego y registra sus llamadas start/update/commit (para ingeniería inversa) |
| `DistrictPlanner.trban` | `x z from to 0\|1 [who]` | Prohíbe o permite un giro en un cruce (ángulos en grados; who: `0x10000` tranvías, `0x20000` trenes) |
| `DistrictPlanner.trcross` | `x z mode` | Modo de cruce: 0 sin señales, 1 preferentes, 2 semáforos |
| `DistrictPlanner.trsig` | `x z dx dz 0\|1` | Pone o quita una señal para trenes y tranvías en una vía con raíles |
| `DistrictPlanner.trfuel` | `1` / `0` | Llena los depósitos de todos los vehículos ferroviarios / solo los anota en el registro |

`tools\launch.ps1 -Restart` inicia el juego y entra en la última partida guardada en aproximadamente un minuto.
`tools\shot.ps1` hace una captura de pantalla de la ventana del juego. `tools\*test.ps1` son pruebas dentro del
juego con un solo comando.

---

## Limitaciones

- Windows, DirectX 11, 64 bits; construir solo es posible en las versiones del juego 1.1.1.13, 26898154 y 26953348 (la planificación funciona en todas).
- La ventana del juego debe estar en primer plano mientras se ejecuta una construcción instantánea. El juego no
  actualiza el mundo en segundo plano.
- En disposiciones muy densas, una pieza de calle, un camino peatonal o una subestación pueden quedar sin
  conectar. El panel y el informe de redes muestran esos huecos en rojo.
- Las traducciones están asistidas por máquina, con los términos del juego tomados de los propios archivos de
  idioma del juego. Los textos emergentes largos en árabe con saltos de línea pueden envolverse desde el extremo
  equivocado.
- El mod no está afiliado con el desarrollador. Una actualización del juego puede romperlo hasta que se añada una
  nueva tabla de direcciones.

---

## Apoyar el proyecto

El mod es gratuito y seguirá siéndolo. Si te ahorra tiempo, una donación voluntaria me ayuda a mantenerlo funcionando tras las actualizaciones del juego. Las donaciones no dan funciones adicionales. Los informes de errores en GitHub son igual de valiosos.

- [GitHub Sponsors](https://github.com/sponsors/Jaroslawczyk)
- [Ko-fi](https://ko-fi.com/jaroslaw_moder)
- [Buy Me a Coffee](https://www.buymeacoffee.com/jaroslaw_moder)
- [Patreon](https://www.patreon.com/c/Jaroslaw_moder)
- [DonationAlerts](https://www.donationalerts.com/r/jaroslaw_moder)

---

## Licencias y descargo de responsabilidad

- **Dear ImGui** — licencia MIT, © Omar Cornut. Se descarga al compilar y no forma parte de este repositorio.
- Las fuentes (Segoe UI, Tahoma, Microsoft YaHei) se cargan desde tu instalación de Windows y no se distribuyen.
- El mod no contiene archivos del juego. *Workers & Resources: Soviet Republic* es © 3Division. Este proyecto no
  está afiliado a 3Division ni cuenta con su respaldo.
- Úsalo bajo tu propia responsabilidad y conserva copias de seguridad de tus partidas guardadas.
