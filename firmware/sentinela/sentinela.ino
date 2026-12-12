/*
  Sentinela Wi-Fi — sensor de presença por CSI que roda inteiro num ESP32-S3.

  - A própria placa gera o tráfego: faz ping no roteador 100x/s e lê o CSI de cada resposta.
  - Processamento no núcleo 1 (o Wi-Fi fica no núcleo 0): movimento + respiração (experimental).
  - Painel web servido pela placa em http://sentinela.local (sem internet, sem bibliotecas externas).
  - Alertas opcionais no Telegram com TLS verificado.
  - Primeira vez: a placa abre a rede "Sentinela-XXXX" para configurar o Wi-Fi pelo celular.

  Arduino IDE: placa "ESP32S3 Dev Module", pacote "esp32 by Espressif" 3.x ou 4.x.
  PlatformIO: veja platformio.ini na raiz do repositório.
*/
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>

#include <new>

#include "alerta.h"
#include "config.h"
#include "csi_dsp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "lwip/ip_addr.h"
#include "ping/ping_sock.h"
#include "provisionamento.h"
#include "web_ui.h"

using sentinela::Estado;

struct QuadroCsi {
  int64_t t_us;
  int8_t rssi;
  uint8_t len;
  int8_t buf[128];
};

static QueueHandle_t filaCsi;
static SemaphoreHandle_t trava;
static uint8_t macRoteador[6];
static volatile bool macPronto = false;
static volatile bool pedirRecalibracao = false;
static volatile uint32_t descartados = 0;

static sentinela::Detector* detector;  // ~120 KB: alocado no heap (PSRAM se houver)
static sentinela::Snapshot publico;
static int8_t rssiPublico = 0;
static float fpsPublico = 0;

static WebServer servidor(80);
static esp_ping_handle_t sessaoPing = nullptr;

// ---------- CSI (roda na tarefa do driver Wi-Fi: curto e sem rede) ----------
static void aoReceberCsi(void*, wifi_csi_info_t* info) {
  if (!info || !info->buf || !macPronto || info->len < 128) return;
  if (memcmp(info->mac, macRoteador, 6) != 0) return;  // só quadros enviados pelo roteador
  QuadroCsi q;
  q.t_us = esp_timer_get_time();
  q.rssi = info->rx_ctrl.rssi;
  q.len = 128;  // LLTF: 64 subportadoras x (imag, real)
  memcpy(q.buf, info->buf, 128);
  if (xQueueSend(filaCsi, &q, 0) != pdTRUE) descartados++;
}

static void ativarCsi() {
  wifi_csi_config_t cfg = {};
  cfg.lltf_en = true;
  cfg.htltf_en = false;
  cfg.stbc_htltf2_en = false;
  cfg.ltf_merge_en = true;
  cfg.channel_filter_en = true;
  cfg.manu_scale = false;
  cfg.shift = 0;
  esp_err_t e1 = esp_wifi_set_csi_config(&cfg);
  esp_err_t e2 = esp_wifi_set_csi_rx_cb(aoReceberCsi, nullptr);
  esp_err_t e3 = esp_wifi_set_csi(true);
  if (e1 || e2 || e3) Serial.printf("CSI: falha ao ativar (%d, %d, %d)\n", e1, e2, e3);
  else Serial.println("CSI ativo");
}

// ---------- Tráfego: ping ao roteador (cada resposta = 1 leitura de CSI) ----------
static void iniciarPing() {
  if (sessaoPing) {
    esp_ping_stop(sessaoPing);
    esp_ping_delete_session(sessaoPing);
    sessaoPing = nullptr;
  }
  IPAddress gw = WiFi.gatewayIP();
  esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
  IP_ADDR4(&cfg.target_addr, gw[0], gw[1], gw[2], gw[3]);
  cfg.count = ESP_PING_COUNT_INFINITE;
  cfg.interval_ms = PING_INTERVALO_MS;
  cfg.timeout_ms = 1000;
  cfg.data_size = 8;
  esp_ping_callbacks_t cbs = {};
  if (esp_ping_new_session(&cfg, &cbs, &sessaoPing) == ESP_OK) {
    esp_ping_start(sessaoPing);
    Serial.printf("Ping a %s a cada %d ms\n", gw.toString().c_str(), PING_INTERVALO_MS);
  } else {
    Serial.println("Falha ao criar sessão de ping");
  }
}

// ---------- LED ----------
static void led(Estado e) {
#ifdef PINO_LED
  uint8_t r = 0, g = 0, b = 0;
  switch (e) {
    case Estado::Aguardando: b = 8; break;
    case Estado::Calibrando: r = 8; g = 8; break;
    case Estado::Vazio:      g = 6; break;
    case Estado::Presenca:   r = 20; g = 10; break;
    case Estado::Movimento:  r = 40; break;
  }
  neopixelWrite(PINO_LED, r, g, b);
#endif
}

// ---------- Processamento (núcleo 1) ----------
static void tarefaDsp(void*) {
  QuadroCsi q;
  Estado anterior = Estado::Aguardando;
  uint32_t n = 0;
  int64_t tFps = esp_timer_get_time(), tLog = tFps;
  float fps = 0;
  for (;;) {
    if (pedirRecalibracao) {
      pedirRecalibracao = false;
      detector->recalibrar();
      Serial.println("Recalibrando: deixe o ambiente vazio por 30 s");
    }
    if (xQueueReceive(filaCsi, &q, pdMS_TO_TICKS(500)) != pdTRUE) continue;
    detector->processar(q.buf, q.len, q.t_us * 1e-6);
    n++;
    int64_t agora = q.t_us;
    if (agora - tFps >= 1000000) {
      fps = n * 1e6f / (agora - tFps);
      n = 0;
      tFps = agora;
    }
    const sentinela::Snapshot& s = detector->snapshot();
    xSemaphoreTake(trava, portMAX_DELAY);
    publico = s;
    rssiPublico = q.rssi;
    fpsPublico = fps;
    xSemaphoreGive(trava);

    if (s.estado != anterior) {
      led(s.estado);
      Serial.printf("Estado: %s\n", sentinela::nomeEstado(s.estado));
      if (s.estado == Estado::Movimento && anterior != Estado::Calibrando &&
          anterior != Estado::Aguardando)
        alerta::notificar("Sentinela: movimento detectado.");
      anterior = s.estado;
    }
#if DEPURACAO_SERIAL
    if (agora - tLog >= 1000000) {
      tLog = agora;
      Serial.printf("%-10s score %.2f/%.2f  resp %.1f rpm (conf %.1f)  %.0f q/s  RSSI %d  perdidos %u\n",
                    sentinela::nomeEstado(s.estado), s.score, s.limiar, s.rpm, s.confianca, fps,
                    q.rssi, (unsigned)descartados);
    }
#endif
  }
}

// ---------- Web ----------
static void rotaEstado() {
  sentinela::Snapshot s;
  int8_t rssi;
  float fps;
  xSemaphoreTake(trava, portMAX_DELAY);
  s = publico;
  rssi = rssiPublico;
  fps = fpsPublico;
  xSemaphoreGive(trava);

  char json[900];
  int o = snprintf(json, sizeof json,
                   "{\"estado\":\"%s\",\"score\":%.3f,\"limiar\":%.3f,\"rpm\":%.1f,\"conf\":%.2f,"
                   "\"calib\":%.1f,\"rssi\":%d,\"fps\":%.0f,\"quadros\":%u,\"amp\":[",
                   sentinela::nomeEstado(s.estado), s.score, s.limiar, s.rpm, s.confianca,
                   s.calib_restante, rssi, fps, (unsigned)s.quadros);
  for (int j = 0; j < sentinela::kUsed && o < (int)sizeof json - 8; j++)
    o += snprintf(json + o, sizeof json - o, j ? ",%u" : "%u", s.amp[j]);
  snprintf(json + o, sizeof json - o, "]}");
  servidor.sendHeader("Cache-Control", "no-store");
  servidor.send(200, "application/json", json);
}

static void configurarWeb() {
  servidor.on("/", HTTP_GET, [] { servidor.send_P(200, "text/html; charset=utf-8", PAGINA_HTML); });
  servidor.on("/api/estado", HTTP_GET, rotaEstado);
  servidor.on("/api/recalibrar", HTTP_POST, [] {
    pedirRecalibracao = true;
    servidor.send(200, "application/json", "{\"ok\":true}");
  });
  servidor.on("/api/esquecer-wifi", HTTP_POST, [] {
    servidor.send(200, "application/json", "{\"ok\":true}");
    delay(500);
    prov::apagar();
    ESP.restart();
  });
  servidor.on("/api/versao", HTTP_GET, [] { servidor.send(200, "application/json", "{\"versao\":\"" VERSAO "\"}"); });
  servidor.onNotFound([] { servidor.send(404, "text/plain", "nao encontrado"); });
  servidor.begin();
}

// ---------- Arduino ----------
void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);
  Serial.println("\nSentinela Wi-Fi " VERSAO);

  void* mem = heap_caps_malloc(sizeof(sentinela::Detector), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!mem) mem = heap_caps_malloc(sizeof(sentinela::Detector), MALLOC_CAP_8BIT);
  if (!mem) {
    Serial.println("Sem memória para o detector");
    for (;;) delay(1000);
  }
  detector = new (mem) sentinela::Detector();
  Serial.printf("Detector: %u bytes\n", (unsigned)sizeof(sentinela::Detector));

  filaCsi = xQueueCreate(64, sizeof(QuadroCsi));
  trava = xSemaphoreCreateMutex();
  led(Estado::Aguardando);

  // BOOT pressionado ao ligar por 3 s: esquece o Wi-Fi salvo e abre o portal.
  pinMode(PINO_BOTAO, INPUT_PULLUP);
  if (digitalRead(PINO_BOTAO) == LOW) {
    unsigned long tb = millis();
    while (digitalRead(PINO_BOTAO) == LOW && millis() - tb < 3000) delay(10);
    if (millis() - tb >= 3000) {
      Serial.println("Botão BOOT: apagando credenciais salvas");
      prov::apagar();
    }
  }

  prov::Credenciais cred = prov::carregar();
  if (cred.ssid.isEmpty()) prov::portal();

  WiFi.mode(WIFI_STA);
  WiFi.setHostname(NOME_HOST);
  WiFi.setSleep(false);  // sem economia de energia: fluxo de CSI estável
  WiFi.setAutoReconnect(true);
  WiFi.begin(cred.ssid.c_str(), cred.senha.c_str());
  WiFi.setTxPower(POTENCIA_TX);
  Serial.printf("Conectando a '%s'", cred.ssid.c_str());
  unsigned long tw = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - tw > WIFI_TIMEOUT_S * 1000UL) {
      Serial.println("\nNão conectou: abrindo o portal de configuração");
      prov::portal();
    }
    delay(300);
    Serial.print(".");
  }
  Serial.printf("\nConectado: http://%s  (canal %d, RSSI %d dBm)\n", WiFi.localIP().toString().c_str(),
                WiFi.channel(), WiFi.RSSI());
  memcpy(macRoteador, WiFi.BSSID(), 6);
  macPronto = true;

  ativarCsi();
  xTaskCreatePinnedToCore(tarefaDsp, "dsp", 8192, nullptr, 5, nullptr, 1);
  iniciarPing();
  if (MDNS.begin(NOME_HOST)) MDNS.addService("http", "tcp", 80);
  configurarWeb();
  alerta::iniciar(cred.tgToken.c_str(), cred.tgChat.c_str());
  Serial.printf("Painel: http://%s.local  —  calibrando: deixe o ambiente vazio por 30 s\n", NOME_HOST);
  if (alerta::ativo()) alerta::notificar("Sentinela ligada e calibrando.");
}

void loop() {
  servidor.handleClient();

  // Reconexão: o Arduino reconecta sozinho; aqui atualizamos o roteador e o ping.
  static bool conectado = true;
  bool agora = WiFi.status() == WL_CONNECTED;
  if (!agora && conectado) {
    macPronto = false;
    Serial.println("Wi-Fi caiu; aguardando reconexão");
  } else if (agora && !conectado) {
    // Outro ponto de acesso (mesh/repetidor) = outro canal de rádio: precisa recalibrar.
    if (memcmp(macRoteador, WiFi.BSSID(), 6) != 0) pedirRecalibracao = true;
    memcpy(macRoteador, WiFi.BSSID(), 6);
    macPronto = true;
    iniciarPing();
    Serial.println("Wi-Fi reconectado");
  }
  conectado = agora;
  delay(2);
}
