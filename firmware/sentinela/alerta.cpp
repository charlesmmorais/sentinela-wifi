// Sentinela Wi-Fi — alertas no Telegram.
// Usa o cliente HTTP do ESP-IDF com o pacote de certificados raiz (TLS verificado).
#include "alerta.h"

#include <Arduino.h>
#include <string.h>

#include "config.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_timer.h"

namespace alerta {
namespace {
struct Msg { char texto[160]; };
QueueHandle_t fila = nullptr;
int64_t ultimoEnvio = -1;
char token[96] = "", chat[32] = "";

void codificar(const char* in, char* out, size_t cap) {
  static const char* hex = "0123456789ABCDEF";
  size_t o = 0;
  for (const unsigned char* p = (const unsigned char*)in; *p && o + 4 < cap; p++) {
    if (isalnum(*p) || strchr("-_.~", *p)) out[o++] = *p;
    else { out[o++] = '%'; out[o++] = hex[*p >> 4]; out[o++] = hex[*p & 15]; }
  }
  out[o] = 0;
}

void enviar(const char* texto) {
  char url[160];
  snprintf(url, sizeof url, "https://api.telegram.org/bot%s/sendMessage", token);
  char cod[480], corpo[560];
  codificar(texto, cod, sizeof cod);
  int n = snprintf(corpo, sizeof corpo, "chat_id=%s&text=%s", chat, cod);

  esp_http_client_config_t cfg = {};
  cfg.url = url;
  cfg.method = HTTP_METHOD_POST;
  cfg.timeout_ms = 8000;
  cfg.crt_bundle_attach = esp_crt_bundle_attach;
  esp_http_client_handle_t c = esp_http_client_init(&cfg);
  if (!c) return;
  esp_http_client_set_header(c, "Content-Type", "application/x-www-form-urlencoded");
  esp_http_client_set_post_field(c, corpo, n);
  esp_err_t e = esp_http_client_perform(c);
  int st = esp_http_client_get_status_code(c);
  esp_http_client_cleanup(c);
  Serial.printf("[alerta] Telegram: %s (HTTP %d)\n", e == ESP_OK ? "ok" : esp_err_to_name(e), st);
}

void tarefa(void*) {
  Msg m;
  for (;;) {
    if (xQueueReceive(fila, &m, portMAX_DELAY) == pdTRUE) enviar(m.texto);
  }
}
}  // namespace

bool ativo() { return token[0] && chat[0]; }

void iniciar(const char* tk, const char* ch) {
  strncpy(token, tk ? tk : "", sizeof token - 1);
  strncpy(chat, ch ? ch : "", sizeof chat - 1);
  if (!ativo() || fila) return;
  fila = xQueueCreate(4, sizeof(Msg));
  xTaskCreatePinnedToCore(tarefa, "alerta", 8192, nullptr, 1, nullptr, 0);
}

void notificar(const char* texto) {
  if (!fila) return;
  int64_t agora = esp_timer_get_time();
  if (ultimoEnvio >= 0 && agora - ultimoEnvio < (int64_t)ALERTA_INTERVALO_S * 1000000) return;
  ultimoEnvio = agora;
  Msg m;
  strncpy(m.texto, texto, sizeof m.texto - 1);
  m.texto[sizeof m.texto - 1] = 0;
  xQueueSend(fila, &m, 0);
}

}  // namespace alerta
