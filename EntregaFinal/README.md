# Entrega final – Monitoreo de nivel de un tanque por Wi-Fi

**Internet de las Cosas · Politécnico Grancolombiano · Grupo 7**
Matías Betancurt Malagón · David Gómez Marín · Ricardo Arnulfo Forero Bonilla

## Caso

Un sensor de nivel en un tanque (simulado con un potenciómetro deslizante) clasifica el nivel en **BAJO / NORMAL / ALTO** con histéresis y publica el cambio por Wi-Fi (MQTT sobre TCP/IP). Una segunda estación (tablero de la bomba) recibe el evento, **enciende la bomba cuando el nivel está BAJO, la apaga y activa la alarma de rebose cuando está ALTO** y devuelve una confirmación (ACK). El emisor enciende su LED verde solo cuando recibe el ACK con el contenido exacto del evento.

## Archivos

| Carpeta / archivo | Contenido |
|---|---|
| `01_Emisor_Tanque/` | ESP32 emisor para Wokwi: `sketch.ino`, `diagram.json`, `libraries.txt` |
| `02_Receptor_Tanque/` | ESP32 receptor para Wokwi: `sketch.ino`, `diagram.json`, `libraries.txt` |
| `03_Uno_ESP8266_Tanque/` | Montaje de referencia pedido en la consigna (Arduino Uno + ESP-01/ESP8266, firmware AT). Compila para Uno (69 % de flash); requiere módulo real |
| `fig1_arquitectura_tanque.png` | Arquitectura de la simulación |
| `fig2_montaje_uno_esp8266.png` | Esquema del montaje Uno + ESP8266 |
| `evidencias/` | Capturas de las pruebas A–E (P0, PA…PE) y de las fallas observadas (PX) |

**Proyectos en Wokwi**
- Receptor (tablero de bomba): https://wokwi.com/projects/482808115357053953
- Emisor (sensor de nivel): https://wokwi.com/projects/482808294663604225

## Hardware probado

Wokwi no incluye el ESP8266, así que las pruebas se hicieron con **dos ESP32 DevKitC V4 simulados**. El montaje Uno + ESP8266 queda documentado y compilado como referencia (carpeta 03), sin prueba física.

## Conexiones

| Estación | Componente | Pin | Función |
|---|---|---|---|
| Emisor | Potenciómetro deslizante (SIG) | GPIO 34 (ADC) | Nivel 0–100 % |
| Emisor | LED verde + 330 Ω | GPIO 25 | Confirmación recibida |
| Receptor | LED azul + 330 Ω | GPIO 26 | Bomba de llenado |
| Receptor | LED rojo + 330 Ω | GPIO 27 | Alarma de nivel alto |
| Uno (ref.) | Potenciómetro | A0 | Nivel |
| Uno (ref.) | ESP-01 TX / RX | D2 / D3 (vía 5 V→3,3 V) | UART a 9600 baudios |
| Uno (ref.) | LED verde + 330 Ω | D8 | Confirmación |

## Configuración de red

| Parámetro | Valor |
|---|---|
| Red Wi-Fi virtual | Wokwi-GUEST, abierta, canal 6 |
| Intermediario | broker.hivemq.com, TCP 1883, MQTT |
| Tema de datos | `poligran/s7/g7-tanque-k7x2/tanque` |
| Tema de confirmaciones | `poligran/s7/g7-tanque-k7x2/recibos` |
| Carga del mensaje | identificador \| secuencia \| estado \| nivel (ej. TX-1a2b3c4d\|3\|ALTO\|91) |

## Lógica de nivel

| Estado | Entra cuando | Sale cuando | Acción en el receptor |
|---|---|---|---|
| BAJO | nivel ≤ 20 % | nivel ≥ 25 % | Bomba ENCENDIDA, alarma OFF |
| NORMAL | entre los umbrales | — | Bomba conserva su estado, alarma OFF |
| ALTO | nivel ≥ 85 % | nivel ≤ 80 % | Bomba APAGADA, alarma ACTIVA |

El nuevo estado debe mantenerse 300 ms antes de publicarse. El receptor descarta eventos repetidos o atrasados (mismo identificador y secuencia menor o igual): los confirma, pero no vuelve a accionar la bomba.

## Pruebas

| Prueba | Acción | Resultado esperado |
|---|---|---|
| A | Ambos conectados, bajar el nivel a menos de 20 % | TX, RX, ACK y CONFIRMADO con el mismo ID; bomba (azul) encendida; verde encendido |
| B | Subir el nivel a más de 85 % | Nueva secuencia ALTO; bomba apagada, alarma (rojo) encendida; verde encendido |
| C | Detener el receptor y llevar el nivel a 50 % | Emisor publica NORMAL; verde apagado; «Sin confirmacion a los 5 s» |
| D | Reiniciar el receptor, esperar «Escuchando» y bajar a menos de 20 % | Nuevo evento recibido y confirmado; el evento de la prueba C no se reenvía |
| E | Con el nivel en BAJO, moverlo varias veces entre 18 % y 23 % | No se publican eventos nuevos (la histéresis filtra la oscilación) |
