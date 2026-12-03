// HORIZON - ESP32-CAM (AI-Thinker)
// Solo imagenes: toma la foto con flash, la compara con las fotos de referencia
// de la base de datos (Neon, tabla referencias_estado) y BORRA la foto.
// No se comunica con el Arduino.
//
// ANTES DE SUBIR: llena secretos.h (WiFi con internet y conexion de Neon).
// PLACA EN EL ARDUINO IDE: "AI Thinker ESP32-CAM"
//
// PARA VERLO: conecta el celular a la red WiFi "HORIZON-Equipo04"
//             (clave horizon2026) y abre http://192.168.4.1
//
// COMO COMPARA (igual que cargar_referencias.py):
//   1. Foto con flash (320x240), se achica a 200x200.
//   2. Firma de 464 numeros: color HSV 12x6x6 (432) + bordes (16) + rugosidad (16).
//      Pesos: platano 85% color / 15% textura; pimiento 20% color / 80% textura.
//   3. La base de datos compara la firma con todas las referencias del producto
//      (similitud = (coseno + 1) x 50) y devuelve la mas parecida.
//   4. La foto se borra: no se guarda en ningun lado.

#include "esp_camera.h"
#include "img_converters.h"
#include <WiFi.h>
#include <WebServer.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include "secretos.h"

// Red WiFi propia de la camara, para abrir la pagina
const char* RED_PAGINA = "HORIZON-Equipo04";
const char* CLAVE_PAGINA = "horizon2026";   // minimo 8 letras

#define FLASH_GPIO_NUM 4   // LED blanco (flash) de la ESP32-CAM
int USAR_FLASH = 1;        // 1 = foto con flash, 0 = sin flash

// Pines de la camara de la ESP32-CAM AI-Thinker
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

#define LADO 200           // la foto se achica a 200x200, igual que en Python
#define LARGO_FIRMA 464    // 12*6*6 + 16 + 16

WebServer server(80);

int camaraOk = 0;
int ordenRGB = 1;          // 1 = el decodificador entrega R,G,B; 0 = entrega B,G,R
float firma[LARGO_FIRMA];

// Ultimo resultado
String rProducto = "";
float rConfianza = 0;
int rAuto = 0;
String rEtapa = "";
float rSimilitud = 0;
String rReferencia = "";   // foto de referencia mas parecida (base64, viene de la base de datos)
String rError = "";

// Ultimos 10 analisis
String hProducto[10];
String hEtapa[10];
float hSimilitud[10];
unsigned long hTiempo[10];
int hCant = 0;

// Imagen JPEG de 16x16 completamente roja: sirve para saber en que orden
// entrega los colores el decodificador de esta version de la libreria
const uint8_t JPG_ROJO[] = {
  0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 0x4A, 0x46, 0x49, 0x46, 0x00, 0x01, 0x01, 0x00, 0x00, 0x01,
  0x00, 0x01, 0x00, 0x00, 0xFF, 0xDB, 0x00, 0x43, 0x00, 0x03, 0x02, 0x02, 0x03, 0x02, 0x02, 0x03,
  0x03, 0x03, 0x03, 0x04, 0x03, 0x03, 0x04, 0x05, 0x08, 0x05, 0x05, 0x04, 0x04, 0x05, 0x0A, 0x07,
  0x07, 0x06, 0x08, 0x0C, 0x0A, 0x0C, 0x0C, 0x0B, 0x0A, 0x0B, 0x0B, 0x0D, 0x0E, 0x12, 0x10, 0x0D,
  0x0E, 0x11, 0x0E, 0x0B, 0x0B, 0x10, 0x16, 0x10, 0x11, 0x13, 0x14, 0x15, 0x15, 0x15, 0x0C, 0x0F,
  0x17, 0x18, 0x16, 0x14, 0x18, 0x12, 0x14, 0x15, 0x14, 0xFF, 0xDB, 0x00, 0x43, 0x01, 0x03, 0x04,
  0x04, 0x05, 0x04, 0x05, 0x09, 0x05, 0x05, 0x09, 0x14, 0x0D, 0x0B, 0x0D, 0x14, 0x14, 0x14, 0x14,
  0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14,
  0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14,
  0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0xFF, 0xC0,
  0x00, 0x11, 0x08, 0x00, 0x10, 0x00, 0x10, 0x03, 0x01, 0x22, 0x00, 0x02, 0x11, 0x01, 0x03, 0x11,
  0x01, 0xFF, 0xC4, 0x00, 0x1F, 0x00, 0x00, 0x01, 0x05, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
  0x0A, 0x0B, 0xFF, 0xC4, 0x00, 0xB5, 0x10, 0x00, 0x02, 0x01, 0x03, 0x03, 0x02, 0x04, 0x03, 0x05,
  0x05, 0x04, 0x04, 0x00, 0x00, 0x01, 0x7D, 0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21,
  0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xA1, 0x08, 0x23,
  0x42, 0xB1, 0xC1, 0x15, 0x52, 0xD1, 0xF0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0A, 0x16, 0x17,
  0x18, 0x19, 0x1A, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A,
  0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A,
  0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A,
  0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99,
  0x9A, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7,
  0xB8, 0xB9, 0xBA, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5,
  0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xF1,
  0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFA, 0xFF, 0xC4, 0x00, 0x1F, 0x01, 0x00, 0x03,
  0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
  0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0xFF, 0xC4, 0x00, 0xB5, 0x11, 0x00,
  0x02, 0x01, 0x02, 0x04, 0x04, 0x03, 0x04, 0x07, 0x05, 0x04, 0x04, 0x00, 0x01, 0x02, 0x77, 0x00,
  0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13,
  0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xA1, 0xB1, 0xC1, 0x09, 0x23, 0x33, 0x52, 0xF0, 0x15,
  0x62, 0x72, 0xD1, 0x0A, 0x16, 0x24, 0x34, 0xE1, 0x25, 0xF1, 0x17, 0x18, 0x19, 0x1A, 0x26, 0x27,
  0x28, 0x29, 0x2A, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
  0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
  0x6A, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88,
  0x89, 0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6,
  0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9, 0xBA, 0xC2, 0xC3, 0xC4,
  0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xE2,
  0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9,
  0xFA, 0xFF, 0xDA, 0x00, 0x0C, 0x03, 0x01, 0x00, 0x02, 0x11, 0x03, 0x11, 0x00, 0x3F, 0x00, 0xF9,
  0xD2, 0x8A, 0x28, 0xAF, 0xC3, 0x0F, 0xF5, 0x4C, 0xFF, 0xD9,
};

const char PAGINA[] = R"rawliteral(
<!DOCTYPE html>
<html lang="es">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>HORIZON - camara</title>
<link rel="icon" href="data:,">
<style>
body{font-family:Arial,sans-serif;background:#f3f4f6;color:#111827;margin:0;padding:14px}
main{max-width:720px;margin:0 auto}
.tarjeta{background:#fff;border-radius:12px;padding:16px;margin-bottom:14px;box-shadow:0 2px 8px rgba(0,0,0,.06)}
h1{margin:0 0 12px;font-size:24px}h1 small{font-size:14px;color:#6b7280;font-weight:normal}
h2{margin:0 0 10px;font-size:18px}
.conexion{display:flex;align-items:center;gap:10px;padding:10px 12px;border-radius:10px;margin-bottom:14px;font-weight:bold;font-size:14px;border:1px solid}
.punto{width:10px;height:10px;border-radius:50%;flex:none}
.conectado{background:#f0fdf4;color:#166534;border-color:#bbf7d0}.conectado .punto{background:#16a34a}
.desconectado{background:#fef2f2;color:#991b1b;border-color:#fecaca}.desconectado .punto{background:#dc2626}
.apagado{background:#f8fafc;color:#475569;border-color:#e2e8f0}.apagado .punto{background:#94a3b8}
.fila{display:flex;gap:8px;flex-wrap:wrap;margin-top:12px}
button{padding:10px 14px;border-radius:8px;border:1px solid #cbd5e1;background:#fff;font-weight:bold;font-size:14px;cursor:pointer}
button.primario{background:#16a34a;color:#fff;border-color:#16a34a;font-size:16px;padding:12px 18px}
button.activo{background:#111827;color:#fff;border-color:#111827}
button:disabled{opacity:.45;cursor:not-allowed}
.aviso{font-weight:bold;color:#374151;min-height:1em;margin:12px 0 0}.aviso.error{color:#b91c1c}
.etapa{display:inline-block;font-size:26px;font-weight:bold;padding:6px 12px;border-radius:10px}
.verde{background:#dcfce7;color:#166534}.amarillo{background:#fef9c3;color:#854d0e}.rojo{background:#fee2e2;color:#991b1b}
.dato{margin:10px 0 0;font-size:16px}.dato strong{font-size:18px}
.barra{height:10px;background:#e5e7eb;border-radius:999px;overflow:hidden;margin-top:6px}
#barra-sim{height:100%;width:0;background:#2563eb}
.nota{font-size:13px;color:#6b7280;margin:10px 0 0}
img{width:100%;border-radius:8px;background:#e5e7eb;display:block;margin-top:10px}
table{width:100%;border-collapse:collapse;font-size:14px;table-layout:fixed}th,td{text-align:left;padding:7px 4px;border-bottom:1px solid #e5e7eb;overflow-wrap:anywhere}
@media(max-width:480px){table{font-size:12px}}
.oculto{display:none}
</style>
</head>
<body>
<main>
  <div id="barra" class="conexion apagado"><span class="punto"></span><span id="txt-con">Conectando con la ESP32-CAM...</span></div>

  <section class="tarjeta">
    <h1>HORIZON <small>Equipo 04 · cámara</small></h1>
    <p class="nota" style="margin-top:0">Producto:</p>
    <div class="fila" style="margin-top:6px">
      <button id="p-auto" onclick="elegir('auto')">Detectar solo</button>
      <button id="p-platano" onclick="elegir('platano')">🍌 Plátano</button>
      <button id="p-pimiento" onclick="elegir('pimiento')">🌶️ Pimiento</button>
    </div>
    <div class="fila">
      <button class="primario" id="b-analizar" onclick="analizar()">Tomar foto y comparar</button>
    </div>
    <p id="aviso" class="aviso"></p>
    <p class="nota">La foto se toma con flash, se compara con las fotos de la base de datos y se borra.</p>
  </section>

  <section class="tarjeta">
    <h2 id="t-res">Resultado</h2>
    <p id="res-vacio" class="nota">Todavía no hay análisis. Pon la fruta frente a la cámara y presiona Tomar foto y comparar.</p>
    <div id="res" class="oculto">
      <span id="r-etapa" class="etapa">—</span>
      <p class="dato">Destino sugerido: <strong id="r-destino">—</strong></p>
      <p class="dato">Producto: <strong id="r-producto">—</strong></p>
      <p class="dato">Parecido con la base de datos: <strong id="r-sim">—</strong></p>
      <div class="barra"><div id="barra-sim"></div></div>
      <p class="nota">Foto más parecida en la base de datos:</p>
      <img id="r-ref" alt="Foto de referencia más parecida">
    </div>
  </section>

  <section class="tarjeta">
    <h2>Ver la cámara</h2>
    <button onclick="vista()">Ver lo que ve la cámara</button>
    <img id="vista" class="oculto" alt="Vista de la cámara">
    <p class="nota">Sirve para acomodar la fruta. Esta foto tampoco se guarda.</p>
  </section>

  <section class="tarjeta">
    <h2>Últimos análisis</h2>
    <table>
      <thead><tr><th>Hace</th><th>Producto</th><th>Estado</th><th>Parecido</th></tr></thead>
      <tbody id="hist"><tr><td colspan="4" class="nota">Todavía no hay análisis.</td></tr></tbody>
    </table>
  </section>
</main>

<script>
const ETAPAS = {
  verde: ["Verde", "Venta regular (aún no madura)", "verde"],
  optimo: ["Óptimo", "Venta regular", "verde"],
  maduro_promo: ["Maduro", "Con descuento", "amarillo"],
  descomposicion: ["Descomposición", "Prioritaria 24h / donación o compost", "rojo"]
};
const PRODUCTOS = {platano: "Plátano", pimiento: "Pimiento"};
let producto = localStorage.getItem("horizon_cam_producto") || "auto";
let ocupado = false;

function $(id) { return document.getElementById(id); }

function elegir(p) {
  producto = p;
  localStorage.setItem("horizon_cam_producto", p);
  ["auto", "platano", "pimiento"].forEach(function (x) { $("p-" + x).classList.toggle("activo", x === p); });
}

function tiempo(seg) {
  if (seg < 60) return seg + " s";
  return Math.round(seg / 60) + " min";
}

function mostrarResultado(r) {
  const e = ETAPAS[r.etapa] || [r.etapa, "—", "amarillo"];
  $("res").classList.remove("oculto");
  $("res-vacio").classList.add("oculto");
  $("r-etapa").textContent = e[0];
  $("r-etapa").className = "etapa " + e[2];
  $("r-destino").textContent = e[1];
  $("r-producto").textContent = (PRODUCTOS[r.producto] || r.producto) + (r.auto ? " (detectado por color, " + r.confianza + " %)" : "");
  $("r-sim").textContent = r.similitud + " %";
  $("barra-sim").style.width = Math.min(100, r.similitud) + "%";
  if (r.ref) { $("r-ref").src = "data:image/jpeg;base64," + r.ref; $("r-ref").classList.remove("oculto"); }
  else { $("r-ref").classList.add("oculto"); }
}

async function analizar() {
  if (ocupado) return;
  ocupado = true;
  $("b-analizar").disabled = true;
  $("aviso").classList.remove("error");
  $("aviso").textContent = "Tomando foto y comparando con la base de datos... (unos segundos)";
  try {
    const res = await fetch("/analizar?p=" + producto, {cache: "no-store"});
    const r = await res.json();
    if (r.ok) {
      $("aviso").textContent = "Listo. La foto tomada ya se borró.";
      mostrarResultado(r);
    } else {
      $("aviso").textContent = r.error;
      $("aviso").classList.add("error");
    }
  } catch (err) {
    $("aviso").textContent = "No responde la ESP32-CAM: revisa que sigas conectado a la red HORIZON-Equipo04";
    $("aviso").classList.add("error");
  }
  ocupado = false;
  $("b-analizar").disabled = false;
  actualizar();
}

function vista() {
  $("vista").src = "/vista?t=" + Date.now();
  $("vista").classList.remove("oculto");
}

async function actualizar() {
  if (ocupado) return;
  let e = null;
  try {
    const res = await fetch("/estado", {cache: "no-store"});
    e = await res.json();
  } catch (err) { e = null; }

  const barra = $("barra");
  if (!e) {
    barra.className = "conexion apagado";
    $("txt-con").textContent = "Sin conexión con la ESP32-CAM: conéctate a la red WiFi HORIZON-Equipo04";
    return;
  }
  if (!e.camara) {
    barra.className = "conexion desconectado";
    $("txt-con").textContent = "La cámara no inició: revisa el cable plano de la cámara";
  } else if (!e.secretos) {
    barra.className = "conexion desconectado";
    $("txt-con").textContent = "Falta llenar secretos.h (WiFi con internet y conexión de Neon)";
  } else if (!e.internet) {
    barra.className = "conexion desconectado";
    $("txt-con").textContent = "Sin internet: la cámara no se conecta a " + e.red + " (revisa la clave y que sea de 2.4 GHz)";
  } else {
    barra.className = "conexion conectado";
    $("txt-con").textContent = "Cámara lista · internet por " + e.red;
  }

  const tb = $("hist");
  tb.innerHTML = "";
  if (e.hist.length === 0) {
    tb.innerHTML = '<tr><td colspan="4" class="nota">Todavía no hay análisis.</td></tr>';
    return;
  }
  e.hist.forEach(function (h) {
    const tr = document.createElement("tr");
    const et = ETAPAS[h.etapa] ? ETAPAS[h.etapa][0] : h.etapa;
    [tiempo(h.hace), PRODUCTOS[h.producto] || h.producto, et, h.similitud + " %"].forEach(function (c) {
      const td = document.createElement("td"); td.textContent = c; tr.appendChild(td);
    });
    tb.appendChild(tr);
  });
}

elegir(producto);
actualizar();
setInterval(actualizar, 3000);
</script>
</body>
</html>
)rawliteral";

// ---------------------------------------------------------------
// Foto
// ---------------------------------------------------------------

// Toma una foto con flash. Hay que devolverla con esp_camera_fb_return.
camera_fb_t* tomarFotoConFlash() {
  camera_fb_t* fb = NULL;
  int i = 0;
  if (USAR_FLASH == 1) {
    digitalWrite(FLASH_GPIO_NUM, HIGH);
    delay(150);                      // la camara se ajusta a la luz del flash
  }
  // Descarta 2 fotos viejas o tomadas antes del flash
  for (i = 0; i < 2; i++) {
    fb = esp_camera_fb_get();
    if (fb != NULL) {
      esp_camera_fb_return(fb);
    }
  }
  fb = esp_camera_fb_get();
  digitalWrite(FLASH_GPIO_NUM, LOW);
  return fb;
}

// Decodifica la imagen roja de prueba y mira si el primer color es el rojo
void detectarOrdenColor() {
  uint8_t prueba[16 * 16 * 3];
  if (fmt2rgb888(JPG_ROJO, sizeof(JPG_ROJO), PIXFORMAT_JPEG, prueba)) {
    if (prueba[0] > prueba[2]) {
      ordenRGB = 1;
    } else {
      ordenRGB = 0;
    }
  }
  Serial.print("Orden de colores del decodificador: ");
  if (ordenRGB == 1) {
    Serial.println("R,G,B");
  } else {
    Serial.println("B,G,R");
  }
}

// ---------------------------------------------------------------
// Firma de la imagen (misma receta que cargar_referencias.py con OpenCV)
// ---------------------------------------------------------------

// Color RGB a HSV de 8 bits, igual que cv2.COLOR_BGR2HSV (H 0-179, S y V 0-255)
void colorAHsv(int b, int g, int r, int* h, int* s, int* v) {
  int maximo = b;
  int minimo = b;
  int dif = 0;
  int hh = 0;
  if (g > maximo) { maximo = g; }
  if (r > maximo) { maximo = r; }
  if (g < minimo) { minimo = g; }
  if (r < minimo) { minimo = r; }
  dif = maximo - minimo;
  *v = maximo;

  if (maximo == 0) {
    *s = 0;
  } else {
    *s = (dif * (int)(255.0 * 4096.0 / maximo + 0.5) + 2048) >> 12;
  }

  if (dif == 0) {
    *h = 0;
    return;
  }
  if (maximo == r) {
    hh = g - b;
  } else if (maximo == g) {
    hh = b - r + 2 * dif;
  } else {
    hh = r - g + 4 * dif;
  }
  hh = (hh * (int)(180.0 * 4096.0 / (6.0 * dif) + 0.5) + 2048) >> 12;
  if (hh < 0) {
    hh = hh + 180;
  }
  *h = hh;
}

// Indice valido con borde "reflejo 101" (el borde que usa OpenCV)
int reflejar(int i, int n) {
  if (i < 0) {
    return -i;
  }
  if (i >= n) {
    return 2 * n - 2 - i;
  }
  return i;
}

void normalizar(float* v, int n) {
  float suma = 0;
  int i = 0;
  for (i = 0; i < n; i++) {
    suma = suma + v[i] * v[i];
  }
  suma = sqrtf(suma);
  if (suma > 0) {
    for (i = 0; i < n; i++) {
      v[i] = v[i] / suma;
    }
  }
}

// Achica una imagen BGR (ancho x alto) a 200x200 con interpolacion lineal (como cv2.resize)
void achicar(uint8_t* bgr, int ancho, int alto, uint8_t* pequena) {
  float escalaX = (float)ancho / LADO;
  float escalaY = (float)alto / LADO;
  int x = 0;
  int y = 0;
  int c = 0;
  for (y = 0; y < LADO; y++) {
    float fy = (y + 0.5f) * escalaY - 0.5f;
    int y0 = (int)floorf(fy);
    float ay = fy - y0;
    if (y0 < 0) { y0 = 0; ay = 0; }
    if (y0 >= alto - 1) { y0 = alto - 1; ay = 0; }
    int y1 = y0 + 1;
    if (y1 > alto - 1) { y1 = alto - 1; }
    for (x = 0; x < LADO; x++) {
      float fx = (x + 0.5f) * escalaX - 0.5f;
      int x0 = (int)floorf(fx);
      float ax = fx - x0;
      if (x0 < 0) { x0 = 0; ax = 0; }
      if (x0 >= ancho - 1) { x0 = ancho - 1; ax = 0; }
      int x1 = x0 + 1;
      if (x1 > ancho - 1) { x1 = ancho - 1; }
      for (c = 0; c < 3; c++) {
        float p00 = bgr[(y0 * ancho + x0) * 3 + c];
        float p01 = bgr[(y0 * ancho + x1) * 3 + c];
        float p10 = bgr[(y1 * ancho + x0) * 3 + c];
        float p11 = bgr[(y1 * ancho + x1) * 3 + c];
        float arriba = p00 + (p01 - p00) * ax;
        float abajo = p10 + (p11 - p10) * ax;
        pequena[(y * LADO + x) * 3 + c] = (uint8_t)(arriba + (abajo - arriba) * ay + 0.5f);
      }
    }
  }
}

// Calcula la firma de 464 numeros de una imagen BGR de 200x200
void firmaVisual(uint8_t* pequena, uint8_t* gris, String producto) {
  float color[432];
  float textura[32];
  int i = 0;
  int x = 0;
  int y = 0;
  int h = 0;
  int s = 0;
  int v = 0;
  float pesoColor = 0.85;
  float pesoTextura = 0.15;

  for (i = 0; i < 432; i++) { color[i] = 0; }
  for (i = 0; i < 32; i++) { textura[i] = 0; }

  // Histograma de color HSV: 12 x 6 x 6 cajas
  for (i = 0; i < LADO * LADO; i++) {
    int b = pequena[i * 3];
    int g = pequena[i * 3 + 1];
    int r = pequena[i * 3 + 2];
    colorAHsv(b, g, r, &h, &s, &v);
    color[(h * 12 / 180) * 36 + (s * 6 / 256) * 6 + (v * 6 / 256)] += 1;
    gris[i] = (b * 1868 + g * 9617 + r * 4899 + 8192) >> 14;   // igual que cv2.COLOR_BGR2GRAY
  }
  normalizar(color, 432);

  // Textura: bordes (Sobel) y rugosidad (desviacion en ventanas de 8x8)
  for (y = 0; y < LADO; y++) {
    for (x = 0; x < LADO; x++) {
      int ya = reflejar(y - 1, LADO);
      int yb = reflejar(y + 1, LADO);
      int xa = reflejar(x - 1, LADO);
      int xb = reflejar(x + 1, LADO);
      float gx = (gris[ya * LADO + xb] + 2.0f * gris[y * LADO + xb] + gris[yb * LADO + xb])
               - (gris[ya * LADO + xa] + 2.0f * gris[y * LADO + xa] + gris[yb * LADO + xa]);
      float gy = (gris[yb * LADO + xa] + 2.0f * gris[yb * LADO + x] + gris[yb * LADO + xb])
               - (gris[ya * LADO + xa] + 2.0f * gris[ya * LADO + x] + gris[ya * LADO + xb]);
      float borde = sqrtf(gx * gx + gy * gy);
      if (borde > 255) { borde = 255; }
      int caja = (int)floorf(borde * 16.0f / 255.0f);
      if (caja < 16) { textura[caja] += 1; }    // 255 justo queda fuera, igual que OpenCV

      float suma = 0;
      float suma2 = 0;
      int dy = 0;
      int dx = 0;
      for (dy = -4; dy < 4; dy++) {
        for (dx = -4; dx < 4; dx++) {
          float p = gris[reflejar(y + dy, LADO) * LADO + reflejar(x + dx, LADO)];
          suma = suma + p;
          suma2 = suma2 + p * p;
        }
      }
      float media = suma / 64.0f;
      float varianza = suma2 / 64.0f - media * media;
      if (varianza < 0) { varianza = 0; }
      float rugosidad = sqrtf(varianza);
      if (rugosidad > 255) { rugosidad = 255; }
      caja = (int)floorf(rugosidad * 16.0f / 255.0f);
      if (caja < 16) { textura[16 + caja] += 1; }
    }
  }
  normalizar(textura, 16);
  normalizar(textura + 16, 16);
  normalizar(textura, 32);

  if (producto == "pimiento") {
    pesoColor = 0.20;
    pesoTextura = 0.80;
  }
  for (i = 0; i < 432; i++) { firma[i] = color[i] * pesoColor; }
  for (i = 0; i < 32; i++) { firma[432 + i] = textura[i] * pesoTextura; }
  normalizar(firma, LARGO_FIRMA);
}

// Platano (amarillo) o pimiento (rojo) segun el color que mas aparece (como en Python)
String detectarProducto(uint8_t* pequena, float* confianza) {
  int amarillo = 0;
  int rojo = 0;
  int i = 0;
  int h = 0;
  int s = 0;
  int v = 0;
  for (i = 0; i < LADO * LADO; i++) {
    colorAHsv(pequena[i * 3], pequena[i * 3 + 1], pequena[i * 3 + 2], &h, &s, &v);
    if (h >= 18 && h <= 35 && s >= 70 && v >= 70) {
      amarillo = amarillo + 1;
    }
    if ((h <= 12 || h >= 168) && s >= 80 && v >= 70) {
      rojo = rojo + 1;
    }
  }
  float pctAmarillo = amarillo * 100.0 / (LADO * LADO);
  float pctRojo = rojo * 100.0 / (LADO * LADO);
  if (pctAmarillo >= pctRojo) {
    *confianza = min(99.0, round((55.0 + pctAmarillo * 1.5) * 10) / 10.0);
    return "platano";
  }
  *confianza = min(99.0, round((55.0 + pctRojo * 1.5) * 10) / 10.0);
  return "pimiento";
}

// Toma la foto, calcula la firma y BORRA la foto. Devuelve "" si salio bien.
String fotoAFirma(String productoPedido) {
  camera_fb_t* fb = NULL;
  uint8_t* imagen = NULL;
  uint8_t* pequena = NULL;
  uint8_t* gris = NULL;
  int ancho = 0;
  int alto = 0;
  int i = 0;

  fb = tomarFotoConFlash();
  if (fb == NULL) {
    return "No se pudo tomar la foto";
  }
  ancho = fb->width;
  alto = fb->height;
  imagen = (uint8_t*) ps_malloc(ancho * alto * 3);
  pequena = (uint8_t*) ps_malloc(LADO * LADO * 3);
  gris = (uint8_t*) ps_malloc(LADO * LADO);
  if (imagen == NULL || pequena == NULL || gris == NULL) {
    esp_camera_fb_return(fb);
    free(imagen);
    free(pequena);
    free(gris);
    return "No hay memoria para analizar la foto";
  }
  if (!fmt2rgb888(fb->buf, fb->len, fb->format, imagen)) {
    esp_camera_fb_return(fb);
    free(imagen);
    free(pequena);
    free(gris);
    return "No se pudo leer la foto";
  }
  esp_camera_fb_return(fb);     // la foto original se borra aqui

  // Deja los colores en orden B,G,R (el que usa OpenCV)
  if (ordenRGB == 1) {
    for (i = 0; i < ancho * alto; i++) {
      uint8_t t = imagen[i * 3];
      imagen[i * 3] = imagen[i * 3 + 2];
      imagen[i * 3 + 2] = t;
    }
  }

  achicar(imagen, ancho, alto, pequena);
  free(imagen);                 // y su copia tambien

  if (productoPedido == "platano" || productoPedido == "pimiento") {
    rProducto = productoPedido;
    rAuto = 0;
    rConfianza = 100;
  } else {
    rProducto = detectarProducto(pequena, &rConfianza);
    rAuto = 1;
  }
  firmaVisual(pequena, gris, rProducto);

  free(pequena);
  free(gris);
  return "";
}

// ---------------------------------------------------------------
// Base de datos (Neon por HTTPS)
// ---------------------------------------------------------------

// La firma se compara con todas las referencias del producto dentro de la base de datos
const char* CONSULTA =
  "SELECT r.id, r.etapa_estado, "
  "round(((sum(e.v::float8 * q.x) / nullif(sqrt(sum(e.v::float8 * e.v::float8)), 0) + 1) * 50)::numeric, 1) AS similitud, "
  "r.imagen_base64 "
  "FROM referencias_estado r "
  "CROSS JOIN LATERAL json_array_elements_text(r.histograma_json::json) WITH ORDINALITY AS e(v, i) "
  "JOIN unnest($1::float8[]) WITH ORDINALITY AS q(x, i) ON q.i = e.i "
  "WHERE r.producto = $2 AND json_array_length(r.histograma_json::json) = 464 "
  "GROUP BY r.id "
  "ORDER BY similitud DESC NULLS LAST LIMIT 1";

int secretosListos() {
  if (String(NEON_URL).startsWith("postgres") && String(WIFI_INTERNET) != "NOMBRE_DEL_WIFI") {
    return 1;
  }
  return 0;
}

// https://api.<resto del host>/sql  (el host sale de la conexion de Neon)
String direccionNeon() {
  String url = NEON_URL;
  int arroba = url.indexOf('@');
  int barra = url.indexOf('/', arroba);
  String host = url.substring(arroba + 1, barra);
  int dosPuntos = host.indexOf(':');
  if (dosPuntos >= 0) {
    host = host.substring(0, dosPuntos);
  }
  return "https://api" + host.substring(host.indexOf('.')) + "/sql";
}

// Lee el texto entre comillas que empieza en pos. Devuelve la posicion siguiente.
int leerTexto(String& json, int pos, String& valor) {
  valor = "";
  while (pos < (int)json.length() && json.charAt(pos) != '"' && json.charAt(pos) != 'n') {
    pos = pos + 1;
  }
  if (pos >= (int)json.length()) {
    return pos;
  }
  if (json.charAt(pos) == 'n') {   // null
    return pos + 4;
  }
  pos = pos + 1;
  while (pos < (int)json.length() && json.charAt(pos) != '"') {
    if (json.charAt(pos) == '\\') {
      pos = pos + 1;
    }
    valor += json.charAt(pos);
    pos = pos + 1;
  }
  return pos + 1;
}

// Envia la firma a la base de datos y guarda la referencia mas parecida
String compararEnBaseDatos() {
  WiFiClientSecure cliente;
  HTTPClient http;
  String cuerpo = "";
  String respuesta = "";
  String id = "";
  int codigo = 0;
  int pos = 0;
  int i = 0;

  cuerpo.reserve(6000);
  cuerpo = "{\"query\":\"";
  cuerpo += CONSULTA;
  cuerpo += "\",\"params\":[\"{";
  for (i = 0; i < LARGO_FIRMA; i++) {
    if (i > 0) {
      cuerpo += ",";
    }
    cuerpo += String(firma[i], 6);
  }
  cuerpo += "}\",\"";
  cuerpo += rProducto;
  cuerpo += "\"]}";

  cliente.setInsecure();   // HTTPS sin revisar el certificado (para no cargar certificados en la placa)
  if (!http.begin(cliente, direccionNeon())) {
    return "No se pudo abrir la conexion con Neon";
  }
  http.setTimeout(20000);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Neon-Connection-String", NEON_URL);
  http.addHeader("Neon-Raw-Text-Output", "true");
  http.addHeader("Neon-Array-Mode", "true");
  codigo = http.POST(cuerpo);
  respuesta = http.getString();
  http.end();

  if (codigo != 200) {
    pos = respuesta.indexOf("\"message\":");
    if (pos >= 0) {
      String mensaje = "";
      leerTexto(respuesta, pos + 10, mensaje);
      return "Error de la base de datos: " + mensaje;
    }
    if (codigo < 0) {
      return "No se pudo conectar con Neon: revisa que el WiFi de secretos.h tenga internet";
    }
    return "La base de datos no respondio (codigo " + String(codigo) + ")";
  }

  pos = respuesta.indexOf("\"rows\":[");
  if (pos < 0) {
    return "Respuesta rara de la base de datos";
  }
  pos = pos + 8;
  if (respuesta.charAt(pos) == ']') {
    return "No hay fotos de referencia de " + rProducto + " en la base de datos";
  }
  String sim = "";
  pos = leerTexto(respuesta, pos, id);
  pos = leerTexto(respuesta, pos, rEtapa);
  pos = leerTexto(respuesta, pos, sim);
  pos = leerTexto(respuesta, pos, rReferencia);
  rSimilitud = sim.toFloat();
  return "";
}

void guardarHistorial() {
  int i = 0;
  for (i = 9; i > 0; i--) {
    hProducto[i] = hProducto[i - 1];
    hEtapa[i] = hEtapa[i - 1];
    hSimilitud[i] = hSimilitud[i - 1];
    hTiempo[i] = hTiempo[i - 1];
  }
  hProducto[0] = rProducto;
  hEtapa[0] = rEtapa;
  hSimilitud[0] = rSimilitud;
  hTiempo[0] = millis();
  if (hCant < 10) {
    hCant = hCant + 1;
  }
}

// ---------------------------------------------------------------
// Pagina web
// ---------------------------------------------------------------
void manejarRaiz() {
  server.send(200, "text/html", PAGINA);
}

void manejarEstado() {
  int i = 0;
  String j = "{\"camara\":" + String(camaraOk);
  j += ",\"secretos\":" + String(secretosListos());
  j += ",\"internet\":" + String(WiFi.status() == WL_CONNECTED ? 1 : 0);
  j += ",\"red\":\"" + String(WIFI_INTERNET) + "\",\"hist\":[";
  for (i = 0; i < hCant; i++) {
    if (i > 0) {
      j += ",";
    }
    j += "{\"hace\":" + String((millis() - hTiempo[i]) / 1000);
    j += ",\"producto\":\"" + hProducto[i] + "\",\"etapa\":\"" + hEtapa[i] + "\"";
    j += ",\"similitud\":" + String(hSimilitud[i], 1) + "}";
  }
  j += "]}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

void responderError(String mensaje) {
  mensaje.replace("\"", "'");     // las comillas romperian la respuesta a la pagina
  mensaje.replace("\\", "/");
  rError = mensaje;
  Serial.println(mensaje);
  server.send(200, "application/json", "{\"ok\":0,\"error\":\"" + mensaje + "\"}");
}

void manejarAnalizar() {
  String error = "";
  if (camaraOk == 0) {
    responderError("La camara no inicio: revisa el cable plano de la camara");
    return;
  }
  if (secretosListos() == 0) {
    responderError("Falta llenar secretos.h con el WiFi con internet y la conexion de Neon");
    return;
  }
  if (WiFi.status() != WL_CONNECTED) {
    responderError("La camara no tiene internet: revisa WIFI_INTERNET y CLAVE_INTERNET en secretos.h");
    return;
  }

  error = fotoAFirma(server.arg("p"));
  if (error != "") {
    responderError(error);
    return;
  }
  error = compararEnBaseDatos();
  if (error != "") {
    responderError(error);
    return;
  }
  guardarHistorial();
  Serial.println("Resultado: " + rProducto + " " + rEtapa + " " + String(rSimilitud, 1) + " %");

  String j = "{\"ok\":1,\"producto\":\"" + rProducto + "\"";
  j += ",\"auto\":" + String(rAuto);
  j += ",\"confianza\":" + String(rConfianza, 1);
  j += ",\"etapa\":\"" + rEtapa + "\"";
  j += ",\"similitud\":" + String(rSimilitud, 1);
  j += ",\"ref\":\"" + rReferencia + "\"}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

// Vista de la camara para acomodar la fruta (no se guarda)
void manejarVista() {
  camera_fb_t* fb = NULL;
  if (camaraOk == 0) {
    server.send(503, "text/plain", "La camara no inicio");
    return;
  }
  fb = tomarFotoConFlash();
  if (fb == NULL) {
    server.send(500, "text/plain", "No se pudo tomar la foto");
    return;
  }
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "image/jpeg", (const char*)fb->buf, fb->len);
  esp_camera_fb_return(fb);
}

// ---------------------------------------------------------------
// Camara
// ---------------------------------------------------------------
void iniciarCamara() {
  camera_config_t config = {};
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = FRAMESIZE_QVGA;  // 320x240: suficiente para la firma de 200x200
  config.jpeg_quality = 10;
  config.fb_count = 1;
  config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  if (psramFound()) {
    config.fb_location = CAMERA_FB_IN_PSRAM;
  } else {
    config.fb_location = CAMERA_FB_IN_DRAM;
  }

  if (esp_camera_init(&config) == ESP_OK) {
    camaraOk = 1;
    Serial.println("Camara lista");
  } else {
    camaraOk = 0;
    Serial.println("La camara no inicio");
  }
}

void setup() {
  Serial.begin(115200);

  // Flash apagado al arrancar
  pinMode(FLASH_GPIO_NUM, OUTPUT);
  digitalWrite(FLASH_GPIO_NUM, LOW);

  iniciarCamara();
  detectarOrdenColor();

  // Dos redes a la vez: la propia (para la pagina) y la que tiene internet (para Neon)
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(RED_PAGINA, CLAVE_PAGINA, 1, 0, 8);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  if (secretosListos() == 1) {
    WiFi.begin(WIFI_INTERNET, CLAVE_INTERNET);
  }

  server.on("/", manejarRaiz);
  server.on("/estado", manejarEstado);
  server.on("/analizar", manejarAnalizar);
  server.on("/vista", manejarVista);
  server.begin();

  Serial.print("Red de la pagina: ");
  Serial.println(RED_PAGINA);
  Serial.print("Pagina: http://");
  Serial.println(WiFi.softAPIP());
}

void loop() {
  server.handleClient();
  delay(2);
}