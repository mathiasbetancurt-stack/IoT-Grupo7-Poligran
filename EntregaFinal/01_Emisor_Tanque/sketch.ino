/*
 * Entrega final IoT - Grupo 7 - Politecnico Grancolombiano
 * Caso: monitoreo de nivel de un tanque por Wi-Fi (MQTT sobre TCP/IP)
 * Estacion 1 - EMISOR (sensor de nivel en el tanque)
 *
 * Un potenciometro simula el sensor de nivel (0-100 %). El programa
 * clasifica el nivel en BAJO / NORMAL / ALTO con histeresis y publica
 * un evento solo cuando cambia el estado. El receptor devuelve el mismo
 * mensaje como confirmacion (ACK); al llegar, se enciende el LED verde.
 *
 * Carga del mensaje: identificador | secuencia | estado | nivel %
 * Basado en el ejemplo 01_Emisor del Escenario 7 (prof. J. Figueroa).
 */
#include <WiFi.h>
#include <esp_system.h>
#include <PubSubClient.h>

// Mismo codigo de grupo en emisor y receptor (menos de 20 caracteres).
#define GRUPO "g7-tanque-k7x2"
const char* datos   = "poligran/s7/" GRUPO "/tanque";
const char* recibos = "poligran/s7/" GRUPO "/recibos";

WiFiClient transporte;
PubSubClient mqtt(transporte);
char cliente[30];
bool estuvoConectado = false;
unsigned long ultimaConexion = 0, avisoWifi = 0, intentoWifi = 0;
bool wifiAnunciado = false;

#define ROL "TX"
#define PIN_SENSOR 34   // Potenciometro = sensor de nivel (entrada analogica)
#define PIN_LED    25   // LED verde = confirmacion recibida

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
int nivel = 0;                 // ultimo nivel leido (%)
unsigned long lecturaEn = 0;
unsigned long mostradoEn = 0;

int leerNivel() {
  long suma = 0;
  for (int i = 0; i < 8; i++) suma += analogRead(PIN_SENSOR);  // promedio de 8 lecturas
  return map(suma / 8, 0, 4095, 0, 100);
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
  WiFi.mode(WIFI_STA);
  WiFi.begin("Wokwi-GUEST", "", 6);
  intentoWifi = millis();
  snprintf(cliente, sizeof(cliente), "%s-%08lx", ROL, (unsigned long)esp_random());
  mqtt.setServer("broker.hivemq.com", 1883);
  mqtt.setCallback(alRecibir);
  // El simulador corre mas lento que el tiempo real (30-80 %). El reloj del
  // ESP32 cuenta el keep-alive en tiempo simulado, pero el broker lo vigila en
  // tiempo real (1,5 x keep-alive). Con 15 s el broker cerraba la sesion; se
  // amplia a 3600 s para que la sesion no expire durante las pruebas.
  mqtt.setKeepAlive(3600);
  mqtt.setSocketTimeout(4);
}

void atenderRed() {
  // Informa el estado del Wi-Fi y reintenta la asociacion cada 20 s.
  if (WiFi.status() != WL_CONNECTED) {
    wifiAnunciado = false;
    if (millis() - avisoWifi >= 5000) {
      avisoWifi = millis();
      Serial.print("Wi-Fi: esperando conexion (estado ");
      Serial.print(WiFi.status()); Serial.println(")");
    }
    if (millis() - intentoWifi >= 20000) {
      intentoWifi = millis();
      Serial.println("Wi-Fi: reintentando con Wokwi-GUEST...");
      WiFi.disconnect();
      WiFi.begin("Wokwi-GUEST", "", 6);
    }
  } else if (!wifiAnunciado) {
    wifiAnunciado = true;
    Serial.println("Wi-Fi conectado. Conectando al broker MQTT...");
  }
  if (WiFi.status() == WL_CONNECTED && !mqtt.connected() &&
      millis() - ultimaConexion >= 5000) {
    ultimaConexion = millis();
    if (estuvoConectado) {
      Serial.print("Conexion MQTT perdida (estado "); Serial.print(mqtt.state());
      Serial.println("). Reconectando...");
      estuvoConectado = false;
    }
    if (mqtt.connect(cliente) && mqtt.subscribe(recibos)) {
      estuvoConectado = true;
      Serial.print("IP local: "); Serial.println(WiFi.localIP());
      Serial.print("Escuchando: "); Serial.println(recibos);
    } else {
      Serial.println("Conexion o suscripcion pendiente");
      mqtt.disconnect();
    }
  }
  mqtt.loop();
}

void setup() {
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);
  analogReadResolution(12);
  prepararRed();
  nivel = leerNivel();
  estable = candidato = clasificar(nivel, NORMAL);
  Serial.print("Nivel inicial: "); Serial.print(nivel);
  Serial.print(" % -> "); Serial.println(NOMBRE[estable]);
}

void loop() {
  atenderRed();
  if (millis() - lecturaEn < 100) { delay(10); return; }  // sensor cada 100 ms
  lecturaEn = millis();
  nivel = leerNivel();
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
