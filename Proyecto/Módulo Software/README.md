# Módulo Software

Software de **HORIZON**, estación IoT de triaje para reducir la merma de plátano y pimiento rojo en minimarkets (Equipo 04, Fundamentos de Diseño, UPCH).

El módulo tiene **dos subsistemas independientes**, que no se comunican entre sí. Si uno falla, el otro sigue funcionando.

| Subsistema | Código | Qué hace |
|---|---|---|
| Sensores de gas | [ARDUINO.ino](<Source%20code/ARDUINO.ino>) | El Arduino UNO mide etanol (MQ-3) y etileno (MQ-135) durante 50 s, decide el destino del lote según cuánto crecen las lecturas y lo muestra en el LCD y los LEDs. |
| Imágenes | [ESP32-CAM.ino](<Source%20code/ESP32-CAM.ino>) | La ESP32-CAM toma la foto con flash, la compara con las fotos de referencia de la base de datos Neon y la borra. |

## Contenido

- [Source code](<Source%20code/README.md>): explicación completa de cada archivo.
  - [ARDUINO.ino](<Source%20code/ARDUINO.ino>): firmware del Arduino UNO (sensores, LCD, LEDs, pulsador, puerta y tira LED).
  - [ESP32-CAM.ino](<Source%20code/ESP32-CAM.ino>): firmware de la ESP32-CAM (foto con flash, firma de color y textura, comparación en Neon y página web).
  - [Horizon-page.html](<Source%20code/Horizon-page.html>): vista previa de la página de la cámara, con datos de ejemplo.
  - [DB-HORIZON.png](<Source%20code/DB-HORIZON.png>): proyecto "Horizon" en Neon (PostgreSQL).

## Entornos de usuario

| Entorno | Dispositivo | Acceso |
|---|---|---|
| Interfaz local (LCD 16×2, LEDs y pulsador) | Arduino UNO | En la estación |
| Página del encargado | Laptop conectada al Arduino por USB | `http://127.0.0.1:5000` |
| Página de la cámara | ESP32-CAM | Red Wi-Fi `HORIZON-Equipo04`, en `http://192.168.4.1` |

## Tecnologías

| Parte | Tecnología |
|---|---|
| Firmware | C++ en Arduino IDE (Arduino UNO y ESP32-CAM AI-Thinker) |
| Página de la cámara | HTML, CSS y JavaScript dentro de `ESP32-CAM.ino` |
| Base de datos | PostgreSQL en Neon, tabla `referencias_estado`, consultada por HTTPS |

## Cómo usarlo

1. Subir [ARDUINO.ino](<Source%20code/ARDUINO.ino>) al Arduino UNO.
2. Subir [ESP32-CAM.ino](<Source%20code/ESP32-CAM.ino>) a la ESP32-CAM. Los pasos están en el [README de Source code](<Source%20code/README.md>).
3. **Gases:** meter la fruta, cerrar la puerta y presionar el pulsador. A los 50 s, el LCD y el LED muestran el destino.
4. **Imagen:** conectar el celular a `HORIZON-Equipo04`, abrir `http://192.168.4.1` y presionar **"Tomar foto y comparar"**.

Para ver la página de la cámara sin la placa, abrir [Horizon-page.html](<Source%20code/Horizon-page.html>) en el navegador.

## Base de datos

![Proyecto Horizon en Neon](<Source%20code/DB-HORIZON.png>)
