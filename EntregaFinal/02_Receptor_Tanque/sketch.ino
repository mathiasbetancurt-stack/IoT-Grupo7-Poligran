/*
 * Entrega final IoT - Grupo 7 - Politecnico Grancolombiano
 * Caso: monitoreo de nivel de un tanque por Wi-Fi (MQTT sobre TCP/IP)
 * Estacion 2 - RECEPTOR (tablero de control de la bomba)
 *
 * Recibe el evento de nivel, controla la bomba de llenado y la alarma
 * de rebose, y devuelve el mismo mensaje como confirmacion (ACK).
 *   BAJO   -> bomba ENCENDIDA (LED azul), alarma apagada
 *   NORMAL -> bomba conserva su estado (control por histeresis)
 *   ALTO   -> bomba APAGADA, alarma de rebose ENCENDIDA (LED rojo)
 * Descarta eventos repetidos o atrasados comparando identificador y
 * secuencia (se confirman igual, pero no vuelven a actuar sobre la bomba).
 *
 * Basado en el ejemplo 02_Receptor del Escenario 7 (prof. J. Figueroa).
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

#define ROL "RX"
#define PIN_BOMBA   26   // LED azul = bomba de llenado
#define PIN_ALARMA  27   // LED rojo = alarma de nivel alto (rebose)

bool bomba = false, alarma = false;   // estado de las salidas
char ultimoId[30] = "";
unsigned long ultimaSecuencia = 0;

void alRecibir(char*, byte* contenido, unsigned int longitud) {
  char mensaje[80], copia[80];
  if (longitud == 0 || longitud >= sizeof(mensaje)) return;
  memcpy(mensaje, contenido, longitud);
  mensaje[longitud] = 0;
  strcpy(copia, mensaje);            // strtok modifica el texto; se conserva el original

  // Formato esperado: identificador|secuencia|estado|nivel
  char* id     = strtok(copia, "|");
  char* sec    = strtok(NULL, "|");
  char* estado = strtok(NULL, "|");
  char* nivel  = strtok(NULL, "|");
  if (!id || !sec || !estado || !nivel) return;
  if (strcmp(estado, "BAJO") && strcmp(estado, "NORMAL") && strcmp(estado, "ALTO")) return;
  unsigned long secuencia = strtoul(sec, NULL, 10);

  Serial.print("RX: "); Serial.println(mensaje);

  bool repetido = strcmp(id, ultimoId) == 0 && secuencia <= ultimaSecuencia;
  if (repetido) {
    Serial.println("Evento repetido o atrasado: se confirma pero no se ejecuta");
  } else {
    strncpy(ultimoId, id, sizeof(ultimoId) - 1);
    ultimaSecuencia = secuencia;
    if (strcmp(estado, "BAJO") == 0) {
      bomba = true;  alarma = false;
    } else if (strcmp(estado, "ALTO") == 0) {
      bomba = false; alarma = true;
    } else {
      alarma = false;                  // NORMAL: la bomba sigue como estaba
    }
    digitalWrite(PIN_BOMBA, bomba ? HIGH : LOW);
    digitalWrite(PIN_ALARMA, alarma ? HIGH : LOW);
    Serial.print("Nivel "); Serial.print(nivel); Serial.print(" % -> Bomba: ");
    Serial.print(bomba ? "ENCENDIDA" : "APAGADA");
    Serial.print(" | Alarma: "); Serial.println(alarma ? "ACTIVA" : "OFF");
  }

  if (mqtt.publish(recibos, mensaje)) {
    Serial.print("ACK enviado: "); Serial.println(mensaje);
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
    if (mqtt.connect(cliente) && mqtt.subscribe(datos)) {
      estuvoConectado = true;
      Serial.print("IP local: "); Serial.println(WiFi.localIP());
      Serial.print("Escuchando: "); Serial.println(datos);
    } else {
      Serial.println("Conexion o suscripcion pendiente");
      mqtt.disconnect();
    }
  }
  mqtt.loop();
}

void setup() {
  pinMode(PIN_BOMBA, OUTPUT);
  pinMode(PIN_ALARMA, OUTPUT);
  digitalWrite(PIN_BOMBA, LOW);
  digitalWrite(PIN_ALARMA, LOW);
  prepararRed();
  Serial.println("Receptor iniciado. Conectando a Wokwi-GUEST...");
}

void loop() { atenderRed(); delay(5); }
