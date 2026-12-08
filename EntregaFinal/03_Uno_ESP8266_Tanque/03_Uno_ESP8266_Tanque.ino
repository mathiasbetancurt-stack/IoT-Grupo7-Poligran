/*
 * Entrega final IoT - Grupo 7 - Politecnico Grancolombiano
 * Caso: monitoreo de nivel de un tanque por Wi-Fi (MQTT sobre TCP/IP)
 * MONTAJE DE REFERENCIA solicitado en la consigna: Arduino Uno + ESP8266
 * (ESP-01 con firmware AT) en el papel de EMISOR. Requiere modulo real:
 * Wokwi no incluye el ESP8266, por eso las pruebas se hicieron con ESP32.
 *   Uno D2 (RX) <- TX del ESP-01     Uno D3 (TX) -> adaptador 5V->3,3V -> RX del ESP-01
 *   ESP-01 alimentado con 3,3 V regulados; GND comun.
 *
 * Un potenciometro simula el sensor de nivel (0-100 %). El programa
 * clasifica el nivel en BAJO / NORMAL / ALTO con histeresis y publica
 * un evento solo cuando cambia el estado. El receptor devuelve el mismo
 * mensaje como confirmacion (ACK); al llegar, se enciende el LED verde.
 *
 * Carga del mensaje: identificador | secuencia | estado | nivel %
 * Basado en el ejemplo 03_Uno_ESP8266 del Escenario 7 (prof. J. Figueroa).
 */
#include <SoftwareSerial.h>
#include <WiFiEspAT.h>
#include <PubSubClient.h>

SoftwareSerial radio(2, 3);           // RX, TX del Uno hacia el ESP8266
const char ssid[]  = "SU_RED";        // Ajustar localmente; no subir claves al repositorio
const char clave[] = "SU_CLAVE";

// Mismo codigo de grupo en emisor y receptor (menos de 20 caracteres).
#define GRUPO "g7-tanque-k7x2"
const char* datos   = "poligran/s7/" GRUPO "/tanque";
const char* recibos = "poligran/s7/" GRUPO "/recibos";

WiFiClient transporte;
PubSubClient mqtt(transporte);
char cliente[30];
unsigned long ultimaConexion = 0, intentoWifi = 0;

#define PIN_SENSOR A0   // Potenciometro = sensor de nivel (entrada analogica)
#define PIN_LED    8    // LED verde (330 ohm) = confirmacion recibida

// Umbrales del nivel (%) con histeresis para evitar eventos repetidos
// cuando el nivel oscila cerca de un limite.
#define BAJO_ENTRA   20   // <= 20 %  -> BAJO
#define BAJO_SALE    25   // >= 25 %  -> deja de ser BAJO
#define ALTO_ENTRA   85   // >= 85 %  -> ALTO
#define ALTO_SALE    80   // <= 80 %  -> deja de ser ALTO
#define TIEMPO_ESTABLE 300  // ms que el nuevo estado debe mantenerse

enum Estado { BAJO, NORMAL, ALTO };
const char* NOMBRE[] = { "BAJO", "NORMAL", "ALTO" };

Estado estable, candidato;
unsigned long cambio = 0, contador = 0, enviadoEn = 0;
char pendiente[80] = "";
bool avisoEmitido = false;
int nivelMostrado = -10;
unsigned long mostradoEn = 0;

int leerNivel() {
  long suma = 0;
  for (int i = 0; i < 8; i++) suma += analogRead(PIN_SENSOR);  // promedio de 8 lecturas
  return map(suma / 8, 0, 1023, 0, 100);   // ADC de 10 bits del Uno
}

Estado clasificar(int nivel, Estado actual) {
  switch (actual) {
    case BAJO:
      if (nivel >= ALTO_ENTRA) return ALTO;
      if (nivel >= BAJO_SALE)  return NORMAL;
      return BAJO;
    case ALTO:
      if (nivel <= BAJO_ENTRA) return BAJO;
      if (nivel <= ALTO_SALE)  return NORMAL;
      return ALTO;
    default:
      if (nivel <= BAJO_ENTRA) return BAJO;
      if (nivel >= ALTO_ENTRA) return ALTO;
      return NORMAL;
  }
}

void alRecibir(char*, byte* contenido, unsigned int longitud) {
  // La confirmacion es valida solo si trae el contenido exacto del ultimo evento.
  if (pendiente[0] && longitud == strlen(pendiente) &&
      memcmp(contenido, pendiente, longitud) == 0) {
    Serial.print("CONFIRMADO por receptor: "); Serial.println(pendiente);
    digitalWrite(PIN_LED, HIGH);
    pendiente[0] = 0;
  }
}

void prepararRed() {
  Serial.begin(115200);
  radio.begin(9600);                  // UART del modulo AT a 9600 baudios
  WiFi.init(radio);
  randomSeed(analogRead(A1));         // identificador distinto en cada arranque
  snprintf(cliente, sizeof(cliente), "uno-%04lx", (unsigned long)random(0x10000));
  mqtt.setServer("broker.hivemq.com", 1883);
  mqtt.setCallback(alRecibir);
  // Keep-alive de 60 s: margen para la UART por software a 9600 baudios.
  mqtt.setKeepAlive(60);
}

void atenderRed() {
  if (WiFi.status() != WL_CONNECTED) {
    if (millis() - intentoWifi >= 8000) {
      intentoWifi = millis();
      WiFi.begin(ssid, clave);
    }
    return;
  }
  if (!mqtt.connected() && millis() - ultimaConexion >= 5000) {
    ultimaConexion = millis();
    if (mqtt.connect(cliente) && mqtt.subscribe(recibos)) {
      Serial.print("IP local: "); Serial.println(WiFi.localIP());
      Serial.print("Escuchando: "); Serial.println(recibos);
    } else mqtt.disconnect();
  }
  mqtt.loop();
}

void setup() {
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);
  prepararRed();
  int nivel = leerNivel();
  estable = candidato = clasificar(nivel, NORMAL);
  Serial.print("Nivel inicial: "); Serial.print(nivel);
  Serial.print(" % -> "); Serial.println(NOMBRE[estable]);
}

void loop() {
  atenderRed();
  int nivel = leerNivel();
  Estado lectura = clasificar(nivel, estable);

  // Muestra el nivel cuando cambia al menos 3 puntos (maximo 4 veces por segundo).
  if (abs(nivel - nivelMostrado) >= 3 && millis() - mostradoEn >= 250) {
    nivelMostrado = nivel;
    mostradoEn = millis();
    Serial.print("Nivel: "); Serial.print(nivel); Serial.println(" %");
  }


  if (lectura != candidato) {        // posible cambio: empieza a contar
    candidato = lectura;
    cambio = millis();
  }
  if (candidato != estable && millis() - cambio >= TIEMPO_ESTABLE) {
    estable = candidato;
    if (pendiente[0]) Serial.println("Evento anterior sin confirmar al cambiar el nivel");
    snprintf(pendiente, sizeof(pendiente), "%s|%lu|%s|%d",
             cliente, ++contador, NOMBRE[estable], nivel);
    digitalWrite(PIN_LED, LOW);
    enviadoEn = millis();
    avisoEmitido = false;
    if (mqtt.connected() && mqtt.publish(datos, pendiente)) {
      Serial.print("TX: "); Serial.println(pendiente);
    } else {
      Serial.print("SIN ENVIO: "); Serial.println(pendiente);
      pendiente[0] = 0;
    }
  }
  if (pendiente[0] && !avisoEmitido && millis() - enviadoEn >= 5000) {
    Serial.print("Sin confirmacion a los 5 s: "); Serial.println(pendiente);
    avisoEmitido = true;
  }
  delay(5);
}
