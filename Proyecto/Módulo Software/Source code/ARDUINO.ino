// HORIZON - Arduino UNO
// Un solo codigo: sensores, LCD, LEDs, luz, puerta, boton y pagina web de la laptop.
// El Arduino NO se comunica con la ESP32-CAM: la camara trabaja sola con las imagenes.
// Pines segun la guia de conexiones:
//   A0 = MQ-3 (etanol)    A1 = MQ-135 (etileno)    A4/A5 = LCD I2C
//   D2 = pulsador         D3 = reed de la puerta
//   D4 = LED verde        D5 = LED amarillo         D6 = LED rojo
//   D9 = tira LED blanca (MOSFET)
//   D13 = LED "L" de la placa: se prende igual que la tira (sirve para revisar)
//
// COMO DECIDE: mira cuanto CRECEN las lecturas con la puerta cerrada.
//   Una fruta desgastada suelta mas gas, asi que la lectura sube mas rapido.
//   crecimiento = promedio de las 20 lecturas finales - lectura al empezar
//   No depende del aire limpio, asi que ya no hay que calibrarlo.
//   La pantalla muestra ppm APROXIMADOS en la escala del proyecto
//   (platano 0-50 ppm, pimiento 0-5 ppm). No son ppm medidos en laboratorio.
//
// BOTON:
//   Puerta abierta -> cambia el producto (platano / pimiento)
//   Puerta cerrada -> mide 50 s: 30 s juntando gas + 20 s de lecturas
//   Mete la fruta, cierra la puerta y aprieta el boton enseguida.
//
// COMANDOS (Monitor Serie a 9600 o botones de la pagina):
//   1 = platano   2 = pimiento   X = medir el lote   L = prender/apagar la luz
//   F = fruta fresca   M = madura   D = desgastada  (referencias con fruta real)
//   V = ver valores    B = borrar las referencias del producto elegido
//   P = prueba de luz: la tira se prende 2 s y se apaga 2 s, cinco veces
//
// LINEA PARA LA PAGINA DE LA LAPTOP (cada segundo por USB; no cambiar los nombres):
//   MQ3:170,MQ135:12,PUERTA:1,PROD:1,LUZ:1,FASE:0,FALTA:0,NRES:0,INI3:0,INI135:0,
//   CRECE3:0,CRECE135:0,INDICE:0,PPM:0,DEST:-1,NIVEL:0
//   FASE: 0 espera, 1 juntando gas, 2 midiendo, 3 resultado, 4 referencia guardada
//   DEST: 0 venta regular, 1 con descuento, 2 prioritaria 24h, -1 sin medir
//   PPM va en decimas: 235 = 23.5 ppm aproximados

#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <EEPROM.h>

LiquidCrystal_I2C lcd(0x27, 16, 2);   // si no se ve nada, prueba 0x3F

int PUERTA_CERRADA = 0;     // el reed da 0 con el iman cerca; si sale al reves, pon 1
int ESPERA_SEGUNDOS = 30;   // tiempo juntando gas antes de las 20 lecturas

// Umbrales de crecimiento PROVISIONALES.
// Se reemplazan solos cuando miden fruta real con F, M y D.
int MEDIO_DEFECTO_PLATANO = 15;
int ALTO_DEFECTO_PLATANO = 40;
int MEDIO_DEFECTO_PIMIENTO = 8;
int ALTO_DEFECTO_PIMIENTO = 20;

// Prueba de ustedes con la puerta abierta: platano bueno por debajo de 180
// en el MQ-3 y platano malo de 180 para arriba.
// Si el MQ-3 ya empieza en este valor o mas, sale rojo aunque no crezca rapido.
// 0 = no usar esta regla (el pimiento todavia no tiene ese dato).
int NIVEL_ROJO_PLATANO = 180;
int NIVEL_ROJO_PIMIENTO = 0;

// Escala de ppm aproximados del proyecto, en decimas (150 = 15.0 ppm)
// Platano 0-50 ppm y pimiento 0-5 ppm; la mitad (25 y 2.5) cae en "con descuento"
int PPM_MEDIO_PLATANO = 150;    // desde aqui: con descuento
int PPM_ALTO_PLATANO = 350;     // desde aqui: prioritaria 24h
int PPM_MAX_PLATANO = 500;
int PPM_MEDIO_PIMIENTO = 15;
int PPM_ALTO_PIMIENTO = 35;
int PPM_MAX_PIMIENTO = 50;

// Crecimientos medidos con fruta real (-1 = todavia no medido)
int fresco1 = -1;
int maduro1 = -1;
int desgastado1 = -1;       // platano
int fresco2 = -1;
int maduro2 = -1;
int desgastado2 = -1;       // pimiento

// Umbrales en uso (salen de las mediciones con fruta real)
int medio1 = 0;
int alto1 = 0;
int medio2 = 0;
int alto2 = 0;

int producto = 1;           // 1 = platano, 2 = pimiento
int luz = 1;                // 1 = tira LED prendida
int hayResultado = 0;       // 1 = se esta mostrando un resultado
int ciclos = 0;
int mq3 = 0;                // ultima lectura del MQ-3 (0-1023)
int mq135 = 0;              // ultima lectura del MQ-135 (0-1023)
int inicio3 = 0;            // lectura del MQ-3 al empezar la medicion
int inicio135 = 0;          // lectura del MQ-135 al empezar la medicion
int crece3 = 0;             // cuanto crecio el MQ-3
int crece135 = 0;           // cuanto crecio el MQ-135
int indice = 0;             // el mayor crecimiento de los dos
int ppm = 0;                // ppm aproximados en decimas
int porNivel = 0;           // 1 = salio rojo por la regla del nivel
int puertaAntes = 2;        // ultimo estado de la puerta mostrado en la pantalla
int fase = 0;               // 0 espera, 1 juntando gas, 2 midiendo, 3 resultado, 4 referencia
int falta = 0;              // segundos que faltan
int nres = 0;               // lotes medidos desde que se prendio
int destino = -1;           // 0 verde, 1 amarillo, 2 rojo, -1 sin medir

int leerPromedio(int pin) {
  int suma = 0;
  int i = 0;
  for (i = 0; i < 5; i++) {
    suma = suma + analogRead(pin);
    delay(15);
  }
  return suma / 5;
}

int puertaCerrada() {
  if (bitRead(PIND, 3) == PUERTA_CERRADA) {
    return 1;
  } else {
    return 0;
  }
}

int botonPresionado() {
  if (bitRead(PIND, 2) == 0) {
    return 1;
  } else {
    return 0;
  }
}

void apagarLeds() {
  bitClear(PORTD, 4);
  bitClear(PORTD, 5);
  bitClear(PORTD, 6);
}

void ponerLuz(int valor) {
  luz = valor;
  if (luz == 1) {
    bitSet(PORTB, 1);      // D9 en HIGH (5 V): el MOSFET prende la tira
    bitSet(PORTB, 5);      // D13: LED "L" de la placa prendido
  } else {
    bitClear(PORTB, 1);    // D9 en LOW (0 V)
    bitClear(PORTB, 5);
  }
}

int medioActual() {
  if (producto == 1) {
    return medio1;
  } else {
    return medio2;
  }
}

int altoActual() {
  if (producto == 1) {
    return alto1;
  } else {
    return alto2;
  }
}

int nivelRojoActual() {
  if (producto == 1) {
    return NIVEL_ROJO_PLATANO;
  } else {
    return NIVEL_ROJO_PIMIENTO;
  }
}

// Pasa el crecimiento a ppm aproximados (en decimas) usando los umbrales:
//   crecimiento 0      -> 0 ppm
//   crecimiento medio  -> PPM_MEDIO (empieza "con descuento")
//   crecimiento alto   -> PPM_ALTO  (empieza "prioritaria 24h")
// Se usa long porque las multiplicaciones pasan de 32767.
int ppmAproximado(int valor) {
  long v = valor;
  long medio = medioActual();
  long alto = altoActual();
  long pMedio = PPM_MEDIO_PLATANO;
  long pAlto = PPM_ALTO_PLATANO;
  long pMax = PPM_MAX_PLATANO;
  long r = 0;

  if (producto == 2) {
    pMedio = PPM_MEDIO_PIMIENTO;
    pAlto = PPM_ALTO_PIMIENTO;
    pMax = PPM_MAX_PIMIENTO;
  }

  if (v <= 0) {
    r = 0;
  } else if (v < medio) {
    r = pMedio * v / medio;
  } else if (v < alto) {
    r = pMedio + (pAlto - pMedio) * (v - medio) / (alto - medio);
  } else {
    r = pAlto + (pAlto - pMedio) * (v - alto) / (alto - medio);
  }
  if (r > pMax) {
    r = pMax;
  }
  return r;
}

void imprimirPpm(int decimas) {
  lcd.print(decimas / 10);
  lcd.print(".");
  lcd.print(decimas % 10);
}

void enviarLinea() {
  // F("...") guarda el texto en la memoria del programa y no gasta RAM
  Serial.print(F("MQ3:"));
  Serial.print(mq3);
  Serial.print(F(",MQ135:"));
  Serial.print(mq135);
  Serial.print(F(",PUERTA:"));
  Serial.print(puertaCerrada());   // 1 = cerrada, 0 = abierta
  Serial.print(F(",PROD:"));
  Serial.print(producto);
  Serial.print(F(",LUZ:"));
  Serial.print(luz);
  Serial.print(F(",FASE:"));
  Serial.print(fase);
  Serial.print(F(",FALTA:"));
  Serial.print(falta);
  Serial.print(F(",NRES:"));
  Serial.print(nres);
  Serial.print(F(",INI3:"));
  Serial.print(inicio3);
  Serial.print(F(",INI135:"));
  Serial.print(inicio135);
  Serial.print(F(",CRECE3:"));
  Serial.print(crece3);
  Serial.print(F(",CRECE135:"));
  Serial.print(crece135);
  Serial.print(F(",INDICE:"));
  Serial.print(indice);
  Serial.print(F(",PPM:"));
  Serial.print(ppm);
  Serial.print(F(",DEST:"));
  Serial.print(destino);
  Serial.print(F(",NIVEL:"));
  Serial.println(porNivel);
}

void enviarReferencias() {
  // Referencias con fruta real, umbrales y escala de ppm de cada producto
  Serial.print(F("F1:"));
  Serial.print(fresco1);
  Serial.print(F(",M1:"));
  Serial.print(maduro1);
  Serial.print(F(",D1:"));
  Serial.print(desgastado1);
  Serial.print(F(",MED1:"));
  Serial.print(medio1);
  Serial.print(F(",ALT1:"));
  Serial.print(alto1);
  Serial.print(F(",NR1:"));
  Serial.print(NIVEL_ROJO_PLATANO);
  Serial.print(F(",PM1:"));
  Serial.print(PPM_MEDIO_PLATANO);
  Serial.print(F(",PA1:"));
  Serial.print(PPM_ALTO_PLATANO);
  Serial.print(F(",PX1:"));
  Serial.println(PPM_MAX_PLATANO);

  Serial.print(F("F2:"));
  Serial.print(fresco2);
  Serial.print(F(",M2:"));
  Serial.print(maduro2);
  Serial.print(F(",D2:"));
  Serial.print(desgastado2);
  Serial.print(F(",MED2:"));
  Serial.print(medio2);
  Serial.print(F(",ALT2:"));
  Serial.print(alto2);
  Serial.print(F(",NR2:"));
  Serial.print(NIVEL_ROJO_PIMIENTO);
  Serial.print(F(",PM2:"));
  Serial.print(PPM_MEDIO_PIMIENTO);
  Serial.print(F(",PA2:"));
  Serial.print(PPM_ALTO_PIMIENTO);
  Serial.print(F(",PX2:"));
  Serial.println(PPM_MAX_PIMIENTO);
}

// Prende y apaga la tira para revisar la conexion.
// Si el LED "L" de la placa parpadea y la tira no, el problema es de cables.
void pruebaLuz(int veces, int espera) {
  int i = 0;
  lcd.clear();
  lcd.print("Prueba de luz");
  for (i = 0; i < veces; i++) {
    ponerLuz(1);
    lcd.setCursor(0, 1);
    lcd.print("D9=5V prendida  ");
    Serial.println(F("Luz: D9 = 5V"));   // F() guarda el texto en la memoria del programa y no gasta RAM
    enviarLinea();
    delay(espera);
    ponerLuz(0);
    lcd.setCursor(0, 1);
    lcd.print("D9=0V apagada   ");
    Serial.println(F("Luz: D9 = 0V"));
    enviarLinea();
    delay(espera);
  }
  ponerLuz(1);
}

void mostrarLecturas() {
  lcd.setCursor(0, 1);
  lcd.print("M3:");
  lcd.print(mq3);
  lcd.print(" M135:");
  lcd.print(mq135);
  lcd.print("    ");
}

void mostrarProducto() {
  if (producto == 1) {
    lcd.print("Platano");
  } else {
    lcd.print("Pimiento");
  }
}

void pantallaEspera() {
  lcd.clear();
  lcd.setCursor(0, 0);
  mostrarProducto();
  if (producto == 1) {
    lcd.print(" ");          // "Platano" es mas corto que "Pimiento"
  }
  if (puertaCerrada() == 1) {
    lcd.print(" cerrada");
  } else {
    lcd.print(" abierta");
  }
  puertaAntes = puertaCerrada();
  mostrarLecturas();
}

void borrarResultado() {
  hayResultado = 0;
  fase = 0;
  destino = -1;
  apagarLeds();
}

void cambiarProducto() {
  if (producto == 1) {
    producto = 2;
  } else {
    producto = 1;
  }
  borrarResultado();
  enviarLinea();
  lcd.clear();
  lcd.print("Producto:");
  lcd.setCursor(0, 1);
  mostrarProducto();
  delay(1000);
  pantallaEspera();
}

// ---------------------------------------------------------------
// Umbrales a partir de las mediciones con fruta real
//   medio = entre fresca y madura
//   alto  = entre madura y desgastada
// ---------------------------------------------------------------
void calcularUmbrales(int fresco, int maduro, int desgastado, int medioDefecto, int altoDefecto, int prod) {
  int medio = medioDefecto;
  int alto = altoDefecto;

  if (fresco >= 0 && maduro >= 0) {
    medio = (fresco + maduro) / 2;
  } else if (fresco >= 0 && desgastado >= 0) {
    medio = (2 * fresco + desgastado) / 3;   // sin madura: a un tercio del camino
  }

  if (maduro >= 0 && desgastado >= 0) {
    alto = (maduro + desgastado) / 2;
  } else if (fresco >= 0 && desgastado >= 0) {
    alto = (fresco + 2 * desgastado) / 3;    // sin madura: a dos tercios del camino
  }

  if (medio < 1) {
    medio = 1;
  }
  if (alto <= medio) {
    alto = medio + 1;
  }

  if (prod == 1) {
    medio1 = medio;
    alto1 = alto;
  } else {
    medio2 = medio;
    alto2 = alto;
  }
}

void recalcularUmbrales() {
  calcularUmbrales(fresco1, maduro1, desgastado1, MEDIO_DEFECTO_PLATANO, ALTO_DEFECTO_PLATANO, 1);
  calcularUmbrales(fresco2, maduro2, desgastado2, MEDIO_DEFECTO_PIMIENTO, ALTO_DEFECTO_PIMIENTO, 2);
}

void guardarEeprom() {
  EEPROM.put(6, fresco1);
  EEPROM.put(8, maduro1);
  EEPROM.put(10, desgastado1);
  EEPROM.put(12, fresco2);
  EEPROM.put(14, maduro2);
  EEPROM.put(16, desgastado2);
  EEPROM.put(20, 2026);      // marca: referencias del metodo de crecimiento
}

void leerEeprom() {
  int marca = 0;
  EEPROM.get(20, marca);
  if (marca == 2026) {
    EEPROM.get(6, fresco1);
    EEPROM.get(8, maduro1);
    EEPROM.get(10, desgastado1);
    EEPROM.get(12, fresco2);
    EEPROM.get(14, maduro2);
    EEPROM.get(16, desgastado2);
  } else {
    // Las referencias viejas eran de otro metodo: se empiezan de cero
    guardarEeprom();
  }
  recalcularUmbrales();
}

void guardarReferencia(int etapa, int valor) {
  if (producto == 1) {
    if (etapa == 1) {
      fresco1 = valor;
    } else if (etapa == 2) {
      maduro1 = valor;
    } else {
      desgastado1 = valor;
    }
  } else {
    if (etapa == 1) {
      fresco2 = valor;
    } else if (etapa == 2) {
      maduro2 = valor;
    } else {
      desgastado2 = valor;
    }
  }
  guardarEeprom();
  recalcularUmbrales();
}

void borrarReferencias() {
  if (producto == 1) {
    fresco1 = -1;
    maduro1 = -1;
    desgastado1 = -1;
    Serial.println(F("Referencias del platano borradas"));
  } else {
    fresco2 = -1;
    maduro2 = -1;
    desgastado2 = -1;
    Serial.println(F("Referencias del pimiento borradas"));
  }
  guardarEeprom();
  recalcularUmbrales();
  enviarReferencias();
}

void imprimirReferencia(int valor) {
  if (valor < 0) {
    Serial.print(F("sin medir"));
  } else {
    Serial.print(F("+"));
    Serial.print(valor);
  }
}

void verValores() {
  Serial.println(F("----- HORIZON -----"));
  Serial.print(F("Platano  fresco "));
  imprimirReferencia(fresco1);
  Serial.print(F(", maduro "));
  imprimirReferencia(maduro1);
  Serial.print(F(", desgastado "));
  imprimirReferencia(desgastado1);
  Serial.print(F(" -> descuento desde +"));
  Serial.print(medio1);
  Serial.print(F(", prioritaria desde +"));
  Serial.println(alto1);

  Serial.print(F("Pimiento fresco "));
  imprimirReferencia(fresco2);
  Serial.print(F(", maduro "));
  imprimirReferencia(maduro2);
  Serial.print(F(", desgastado "));
  imprimirReferencia(desgastado2);
  Serial.print(F(" -> descuento desde +"));
  Serial.print(medio2);
  Serial.print(F(", prioritaria desde +"));
  Serial.println(alto2);
  Serial.println(F("-------------------"));
  enviarReferencias();
}

// ---------------------------------------------------------------
// Medicion: guarda la lectura del inicio, junta gas 30 s y mide 20 s.
// Devuelve el mayor crecimiento, o -1 si abrieron la puerta.
// ---------------------------------------------------------------
void calcularCrecimiento(int valor3, int valor135) {
  crece3 = valor3 - inicio3;
  crece135 = valor135 - inicio135;
  if (crece3 < 0) {
    crece3 = 0;
  }
  if (crece135 < 0) {
    crece135 = 0;
  }
}

int mayorCrecimiento() {
  if (crece135 > crece3) {
    return crece135;
  } else {
    return crece3;
  }
}

void mostrarAvance() {
  lcd.setCursor(0, 1);
  lcd.print("Faltan ");
  lcd.print(falta);
  lcd.print("s +");
  lcd.print(mayorCrecimiento());
  lcd.print("    ");
}

int medirCrecimiento() {
  int i = 0;
  int suma3 = 0;
  int suma135 = 0;

  apagarLeds();
  porNivel = 0;
  inicio3 = leerPromedio(A0);
  inicio135 = leerPromedio(A1);
  calcularCrecimiento(inicio3, inicio135);

  lcd.clear();
  lcd.print("Juntando gas");
  fase = 1;
  for (i = 0; i < ESPERA_SEGUNDOS; i++) {
    if (puertaCerrada() == 0) {
      return -1;
    }
    mq3 = analogRead(A0);
    mq135 = analogRead(A1);
    calcularCrecimiento(mq3, mq135);
    falta = ESPERA_SEGUNDOS + 20 - i;
    mostrarAvance();
    enviarLinea();
    delay(925);    // + ~75 ms de enviar los datos = 1 s
  }

  lcd.clear();
  lcd.print("Midiendo...");
  fase = 2;
  for (i = 0; i < 20; i++) {
    if (puertaCerrada() == 0) {
      return -1;
    }
    mq3 = analogRead(A0);
    mq135 = analogRead(A1);
    suma3 = suma3 + mq3;
    suma135 = suma135 + mq135;
    calcularCrecimiento(mq3, mq135);
    falta = 20 - i;
    mostrarAvance();
    enviarLinea();
    delay(925);    // 20 lecturas, una por segundo = 20 s (925 ms + ~75 ms de enviar)
  }
  falta = 0;

  // Crecimiento final: promedio de las 20 lecturas menos la lectura del inicio
  calcularCrecimiento(suma3 / 20, suma135 / 20);
  return mayorCrecimiento();
}

void avisoCancelado() {
  lcd.clear();
  lcd.print("Cancelado:");
  lcd.setCursor(0, 1);
  lcd.print("abriste puerta");
  Serial.println(F("Cancelado: se abrio la puerta"));
  fase = 0;
  falta = 0;
  delay(1500);
  pantallaEspera();
}

void medirLote() {
  int medio = medioActual();
  int alto = altoActual();

  indice = medirCrecimiento();
  if (indice < 0) {
    indice = 0;
    avisoCancelado();
    return;
  }

  // Regla de la prueba con puerta abierta: si el MQ-3 ya empezo alto, va a rojo
  if (nivelRojoActual() > 0 && inicio3 >= nivelRojoActual() && indice < alto) {
    indice = alto;
    porNivel = 1;
  }
  ppm = ppmAproximado(indice);

  lcd.clear();
  lcd.setCursor(0, 0);
  mostrarProducto();
  lcd.print(" ~");
  imprimirPpm(ppm);
  lcd.print("ppm");
  lcd.setCursor(0, 1);
  if (indice >= alto) {
    bitSet(PORTD, 6);
    lcd.print("Prioritaria 24h");
    destino = 2;
  } else if (indice >= medio) {
    bitSet(PORTD, 5);
    lcd.print("Con descuento");
    destino = 1;
  } else {
    bitSet(PORTD, 4);
    lcd.print("Venta regular");
    destino = 0;
  }
  hayResultado = 1;
  fase = 3;
  nres = nres + 1;
  enviarLinea();

  Serial.print(F("Resultado: crecio MQ3 +"));
  Serial.print(crece3);
  Serial.print(F(", MQ135 +"));
  Serial.print(crece135);
  Serial.print(F(" (descuento desde +"));
  Serial.print(medio);
  Serial.print(F(", prioritaria desde +"));
  Serial.print(alto);
  Serial.print(F(") ~"));
  Serial.print(ppm / 10);
  Serial.print(F("."));
  Serial.print(ppm % 10);
  Serial.println(F(" ppm aprox"));
  if (porNivel == 1) {
    Serial.print(F("Rojo porque el MQ-3 empezo en "));
    Serial.println(inicio3);
  }
}

void medirReferencia(int etapa) {
  int valor = 0;

  if (puertaCerrada() == 0) {
    Serial.println(F("Pon la fruta y cierra la puerta antes de medir"));
    return;
  }

  Serial.println(F("Midiendo referencia... no abras la puerta"));
  valor = medirCrecimiento();
  if (valor < 0) {
    avisoCancelado();
    return;
  }
  guardarReferencia(etapa, valor);

  lcd.clear();
  lcd.print("Guardado:");
  lcd.setCursor(0, 1);
  if (etapa == 1) {
    lcd.print("Fresco +");
  } else if (etapa == 2) {
    lcd.print("Maduro +");
  } else {
    lcd.print("Desgast +");
  }
  lcd.print(valor);
  hayResultado = 1;
  fase = 4;
  enviarLinea();

  verValores();
}

// Un comando llega por USB (Monitor Serie o pagina de la laptop)
void atenderComando(int c) {
  if (c == '1' || c == '2') {
    if (c == '1') {
      producto = 1;
      Serial.println(F("Producto: platano"));
    } else {
      producto = 2;
      Serial.println(F("Producto: pimiento"));
    }
    borrarResultado();
    pantallaEspera();
    enviarLinea();
  } else if (c == 'X' || c == 'x') {
    if (puertaCerrada() == 0) {
      Serial.println(F("Cierra la puerta para medir el lote"));
    } else {
      medirLote();
    }
  } else if (c == 'L' || c == 'l') {
    if (luz == 1) {
      ponerLuz(0);
      Serial.println(F("Luz apagada"));
    } else {
      ponerLuz(1);
      Serial.println(F("Luz prendida"));
    }
    enviarLinea();
  } else if (c == 'F' || c == 'f') {
    medirReferencia(1);
  } else if (c == 'M' || c == 'm') {
    medirReferencia(2);
  } else if (c == 'D' || c == 'd') {
    medirReferencia(3);
  } else if (c == 'P' || c == 'p') {
    pruebaLuz(5, 2000);
    enviarLinea();
    pantallaEspera();
  } else if (c == 'V' || c == 'v') {
    verValores();
  } else if (c == 'B' || c == 'b') {
    borrarReferencias();
  }
}

void atenderSerie() {
  if (Serial.available() > 0) {
    atenderComando(Serial.read());
  }
}

void setup() {
  Serial.begin(9600);

  // D2 (pulsador) y D3 (reed) como entradas con pull-up
  bitClear(DDRD, 2);
  bitSet(PORTD, 2);
  bitClear(DDRD, 3);
  bitSet(PORTD, 3);

  // D4, D5 y D6 (LEDs) como salidas, apagados
  bitSet(DDRD, 4);
  bitSet(DDRD, 5);
  bitSet(DDRD, 6);
  apagarLeds();

  // D9 (tira LED) y D13 (LED "L") como salidas, y la luz PRENDIDA todo el tiempo:
  // la camara siempre tiene luz y el calor de la tira no cambia durante la medicion
  bitSet(DDRB, 1);
  bitSet(DDRB, 5);
  ponerLuz(1);

  leerEeprom();

  lcd.init();
  lcd.backlight();
  lcd.print("HORIZON");
  delay(1000);

  // Al arrancar la tira parpadea 3 veces y queda prendida
  pruebaLuz(3, 400);
  lcd.clear();
  lcd.print("HORIZON");
  lcd.setCursor(0, 1);
  lcd.print("Luz prendida");
  mq3 = leerPromedio(A0);
  mq135 = leerPromedio(A1);
  delay(1000);
  pantallaEspera();
  enviarReferencias();
}

void loop() {
  // Al abrir la puerta se borra el resultado anterior
  if (hayResultado == 1 && puertaCerrada() == 0) {
    borrarResultado();
    pantallaEspera();
  }

  // Si la puerta cambia, se actualiza la pantalla de espera
  if (hayResultado == 0 && puertaCerrada() != puertaAntes) {
    pantallaEspera();
  }

  // Comandos del Monitor Serie o de la pagina de la laptop
  atenderSerie();

  if (botonPresionado() == 1) {
    delay(50);   // antirrebote
    if (botonPresionado() == 1) {
      if (puertaCerrada() == 0) {
        cambiarProducto();   // puerta abierta: el boton elige el producto
      } else {
        medirLote();         // puerta cerrada: mide
      }
      while (botonPresionado() == 1) {
        delay(10);   // espera a que suelten el boton
      }
    }
  }

  // Cada segundo: lee los sensores, avisa a la laptop y actualiza la pantalla
  ciclos = ciclos + 1;
  if (ciclos == 100) {
    ciclos = 0;
    mq3 = leerPromedio(A0);
    mq135 = leerPromedio(A1);
    enviarLinea();
    if (hayResultado == 0) {
      mostrarLecturas();
    }
  }

  delay(10);
}