// Sentinela Wi-Fi — configurações.
#pragma once

// Credenciais: copie secrets.example.h para secrets.h e preencha (secrets.h não vai para o git).
#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#warning "secrets.h não encontrado: usando secrets.example.h (preencha o Wi-Fi antes de gravar)"
#endif

#define NOME_HOST          "sentinela"   // http://sentinela.local
#define PING_INTERVALO_MS  10            // 100 pacotes/s do roteador para a placa
#define POTENCIA_TX        WIFI_POWER_19_5dBm  // reduza (ex.: WIFI_POWER_8_5dBm) se a placa reiniciar
#define ALERTA_INTERVALO_S 120           // intervalo mínimo entre alertas no Telegram
#define DEPURACAO_SERIAL   1             // imprime uma linha de estado por segundo

// LED RGB da placa (GPIO48 na DevKitC-1; algumas placas usam GPIO38). Comente para desativar.
#ifdef RGB_BUILTIN
#define PINO_LED RGB_BUILTIN
#endif
