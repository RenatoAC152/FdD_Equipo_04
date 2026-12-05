# Source code

Código fuente del módulo de software de **HORIZON**, estación de triaje de plátano y pimiento rojo (Equipo 04, Fundamentos de Diseño, UPCH).

El sistema tiene **dos programas independientes que no se comunican entre sí**:

- El **Arduino UNO** se encarga de los sensores de gas y de la interfaz local.
- La **ESP32-CAM** se encarga de las imágenes y de su comparación con la base de datos.

```
Arduino UNO  (MQ-3, MQ-135, puerta, pulsador, LCD, LEDs, tira LED)
     │ USB, 9600 baudios
     ▼
Laptop: página del encargado (http://127.0.0.1:5000)

ESP32-CAM  (cámara OV2640 + flash)
     │ Wi-Fi propia "HORIZON-Equipo04"       │ HTTPS
     ▼                                       ▼
Celular: página de la cámara           Neon PostgreSQL
(http://192.168.4.1)                   (tabla referencias_estado)
```

## Archivos

La página del encargado y su servidor se consultan en la [revisión publicada por Jherson](https://github.com/jhersoncortez-cmyk/Horizon/tree/0630fa3ba14e465696fc052a7b07a03cb3f83658). La web envía `A` y este firmware espera `X` para iniciar. La vista del historial forma parte de las capturas de prueba del informe.

| Archivo | Va en | Descripción |
|---|---|---|
| [ARDUINO.ino](<ARDUINO.ino>) | Arduino UNO | Lee los sensores MQ-3 y MQ-135, mide el lote, muestra el resultado en el LCD y los LEDs, y envía los datos por USB. |
| [ESP32-CAM.ino](<ESP32-CAM.ino>) | ESP32-CAM (AI-Thinker) | Toma la foto con flash, calcula su firma de color y textura, la compara con las referencias de Neon y borra la foto. Incluye la página web de la cámara. |
| [Horizon-page.html](<Horizon-page.html>) | Navegador | Vista previa de la página de la cámara con datos de ejemplo. |
| [DB-HORIZON.png](<DB-HORIZON.png>) | — | Captura del proyecto "Horizon" en Neon. |

---

## ARDUINO.ino — Arduino UNO

### Conexiones

| Pin | Componente |
|---|---|
| A0 | Sensor MQ-3 (etanol) |
| A1 | Sensor MQ-135 (señal analógica de gases) |
| A4 / A5 | LCD 16×2 I²C (dirección 0x27; si no se ve nada, 0x3F) |
| D2 | Pulsador (pull-up interno) |
| D3 | Contacto magnético de la puerta (MC-38) |
| D4 / D5 / D6 | LED verde / amarillo / rojo |
| D9 | Tira LED blanca, por el MOSFET |
| D13 | LED "L" de la placa: se prende igual que la tira (sirve para revisar) |

### Cómo decide

1. El usuario mete la fruta, cierra la puerta y presiona el pulsador.
2. El Arduino guarda la lectura inicial, junta gas durante **30 s** y luego toma **20 lecturas**, una por segundo.
3. **Crecimiento** = promedio de las 20 lecturas − lectura inicial. Se usa el mayor de los dos sensores. Una fruta desgastada suelta más gas, así que sus lecturas crecen más rápido.
4. El crecimiento se compara con dos umbrales:

| LED | Destino |
|---|---|
| Verde | Venta regular |
| Amarillo | Con descuento |
| Rojo | Prioritaria 24 h (donación o compost) |

- **Umbrales:** salen de la calibración con fruta real (comandos F, M y D). Cada umbral queda a mitad de camino entre dos estados y se guarda en la EEPROM. Mientras no se calibre, se usan valores provisionales: plátano 15 y 40; pimiento 8 y 20.
- **Regla del nivel:** si el MQ-3 ya empieza en **180 o más**, el plátano sale rojo. Este valor viene de una prueba del equipo con la puerta abierta.
- **ppm aproximados:** el LCD muestra un valor en la escala del proyecto (plátano 0–50 ppm, pimiento 0–5 ppm). Es una escala experimental sin calibración metrológica para etileno.

### Comandos (Monitor Serie a 9600 o página del encargado)

| Comando | Acción |
|---|---|
| `1` / `2` | Elegir plátano / pimiento |
| `X` | Medir el lote |
| `F` / `M` / `D` | Guardar fruta fresca / madura / desgastada como referencia |
| `V` | Ver referencias y umbrales |
| `B` | Borrar las referencias del producto elegido |
| `L` | Prender o apagar la tira LED |
| `P` | Prueba de luz: la tira parpadea 5 veces |

### Datos que envía cada segundo

```
MQ3:170,MQ135:12,PUERTA:1,PROD:1,LUZ:1,FASE:0,FALTA:0,NRES:0,INI3:0,INI135:0,CRECE3:0,CRECE135:0,INDICE:0,PPM:0,DEST:-1,NIVEL:0
```

- `FASE`: 0 espera, 1 juntando gas, 2 midiendo, 3 resultado, 4 referencia guardada.
- `DEST`: 0 venta regular, 1 con descuento, 2 prioritaria 24 h, −1 sin medir.
- `PPM`: va en décimas (235 = 23,5 ppm).

### Cómo subirlo

1. Arduino IDE → *Herramientas → Placa →* **Arduino Uno**.
2. Instalar la librería **LiquidCrystal I2C** desde el gestor de librerías. `Wire` y `EEPROM` ya vienen con el IDE.
3. Al abrir `ARDUINO.ino`, el IDE pide moverlo a una carpeta con el mismo nombre (`ARDUINO/`): aceptar.
4. Si la página de la laptop está abierta, cerrarla antes de subir, porque ocupa el puerto.

---

## ESP32-CAM.ino — ESP32-CAM (AI-Thinker)

### Qué hace

1. Toma una foto de 320×240 con el **flash** (GPIO4) y la achica a 200×200.
2. Calcula una **firma de 464 números**, la misma receta que la de las referencias cargadas con OpenCV:
   - Color: histograma HSV de 12×6×6 (432 valores).
   - Bordes: histograma Sobel de 16 valores.
   - Rugosidad: desviación en ventanas de 8×8, 16 valores.
   - Pesos: plátano 85 % color / 15 % textura; pimiento 20 % / 80 %.
3. Envía la firma a **Neon** por HTTPS. La base de datos la compara con todas las referencias del producto en `referencias_estado` (similitud = (coseno + 1) × 50) y devuelve la más parecida.
4. **Borra la foto**: no se guarda en ningún lado. La página muestra el estado, el destino, el % de parecido y la foto de referencia más similar.

| Estado en la base de datos | Destino sugerido |
|---|---|
| `verde` | Venta regular (aún no madura) |
| `optimo` | Venta regular |
| `maduro_promo` | Con descuento |
| `descomposicion` | Prioritaria 24 h / donación o compost |

El producto se puede elegir o dejar que la cámara lo detecte por el color predominante: amarillo para plátano, rojo para pimiento.

### Redes

- **Red propia** `HORIZON-Equipo04` (clave `horizon2026`): para abrir la página en **http://192.168.4.1**.
- **Red con internet** (por ejemplo, el hotspot de un celular, de 2,4 GHz): para llegar a Neon. Se configura en `secretos.h`.

### `secretos.h` (no está en el repositorio a propósito)

Crear este archivo en la **misma carpeta** que `ESP32-CAM.ino` y llenarlo. **Nunca subirlo a GitHub.**

```cpp
// secretos.h - datos privados de la ESP32-CAM. NO subir a GitHub.
const char* WIFI_INTERNET = "NOMBRE_DEL_WIFI";
const char* CLAVE_INTERNET = "CLAVE_DEL_WIFI";
const char* NEON_URL = "PEGA_AQUI_LA_CONEXION_DE_NEON";   // empieza con postgresql://
```

### Rutas de la página

| Ruta | Qué devuelve |
|---|---|
| `/` | La página de la cámara (HTML, CSS y JS dentro de la variable `PAGINA`) |
| `/estado` | Estado de la cámara, del internet y los últimos 10 análisis |
| `/analizar?p=auto\|platano\|pimiento` | Toma la foto, la compara y devuelve el resultado |
| `/vista` | Una foto para acomodar la fruta (no se guarda) |

### Cómo subirlo

1. Arduino IDE con el paquete **esp32** de Espressif → *Placa:* **AI Thinker ESP32-CAM**.
2. Poner `ESP32-CAM.ino` y `secretos.h` en una carpeta llamada `ESP32-CAM/`.
3. Programar con un adaptador USB-TTL, o con el Arduino UNO como puente: RESET del UNO a GND, pin 0 → U0R, pin 1 → U0T, IO0 a GND y presionar RST.
4. Si aparece `Sketch too big`: *Partition Scheme →* **Huge APP**.
5. La tabla `referencias_estado` debe tener fotos con su `histograma_json` (cargadas con `cargar_referencias.py`).

---

## Horizon-page.html — vista previa de la página de la cámara

Es la misma página que sirve la ESP32-CAM, pero con **datos de ejemplo** para verla sin la placa. Para verla: descargar el archivo, abrirlo en el navegador y presionar **"Tomar foto y comparar"**.

La página real va dentro de `ESP32-CAM.ino`, porque el navegador solo puede hablar con la cámara desde su red local. Una página en GitHub Pages (`https`) no puede controlar un aparato `http` local, y la red de la cámara no tiene internet.

## DB-HORIZON.png — base de datos en Neon

Proyecto **Horizon** en Neon: rama `production`, PostgreSQL 18, región AWS US East 2 (Ohio), plan gratuito. Ahí está la tabla `referencias_estado`, con las fotos de referencia y sus firmas.

![Proyecto Horizon en Neon](<DB-HORIZON.png>)

---

## Seguridad

- La conexión de Neon (con su contraseña) va **solo** en `secretos.h`, que no se sube.
- Si la contraseña se compartió por error, cambiarla en Neon: *Roles → Reset password*.
