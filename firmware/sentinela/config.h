// Sentinela Wi-Fi — configurações.
#pragma once
#include <Arduino.h>

// Credenciais: o normal é configurar pelo portal (rede "Sentinela-XXXX") e elas ficam na NVS.
// Opcional para quem compila: copie secrets.example.h para secrets.h (não vai para o git).
#if __has_include("secrets.h")
#include "secrets.h"
#else
#define WIFI_SSID ""
#define WIFI_SENHA ""
#define TELEGRAM_TOKEN ""
#define TELEGRAM_CHAT_ID ""
#endif

#define NOME_HOST          "sentinela"   // http://sentinela.local
#define PING_INTERVALO_MS  10            // 100 pacotes/s do roteador para a placa
#define POTENCIA_TX        WIFI_POWER_19_5dBm  // reduza (ex.: WIFI_POWER_8_5dBm) se a placa reiniciar
#define ALERTA_INTERVALO_S 120           // intervalo mínimo entre alertas no Telegram
#define DEPURACAO_SERIAL   1             // imprime uma linha de estado por segundo
#define VERSAO             "0.1.0"
#define PINO_BOTAO         0             // BOOT: segure 3 s ao ligar para apagar o Wi-Fi salvo
#define WIFI_TIMEOUT_S     30            // sem conexão nesse tempo -> abre o portal

// LED RGB da placa (GPIO48 na DevKitC-1; algumas placas usam GPIO38). Comente para desativar.
#ifdef RGB_BUILTIN
#define PINO_LED RGB_BUILTIN
#endif

#ifdef PINO_LED
inline void ledRgb(uint8_t r, uint8_t g, uint8_t b) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  rgbLedWrite(PINO_LED, r, g, b);
#else
  neopixelWrite(PINO_LED, r, g, b);
#endif
}
#endif
