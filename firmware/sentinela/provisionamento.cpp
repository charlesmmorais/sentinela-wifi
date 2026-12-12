// Sentinela Wi-Fi — credenciais em NVS e portal de configuração (modo AP).
#include "provisionamento.h"

#include <DNSServer.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>

#include "config.h"

namespace prov {
namespace {
const char* kNs = "sentinela";

String escapar(const String& s) {
  String o;
  o.reserve(s.length() + 8);
  for (char c : s) {
    switch (c) {
      case '&': o += "&amp;"; break;
      case '<': o += "&lt;"; break;
      case '>': o += "&gt;"; break;
      case '"': o += "&quot;"; break;
      case '\'': o += "&#39;"; break;
      default: o += c;
    }
  }
  return o;
}

const char kCabecalho[] PROGMEM = R"HTML(<!doctype html><html lang="pt-BR"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Configurar Sentinela Wi-Fi</title>
<style>body{margin:0;font:16px system-ui,sans-serif;background:#0d1117;color:#e6edf3}
main{max-width:420px;margin:auto;padding:20px}h1{font-size:22px}p{color:#8b949e}
label{display:block;margin:14px 0 4px;font-size:13px;color:#8b949e}
input{width:100%;box-sizing:border-box;padding:10px;border-radius:8px;border:1px solid #30363d;background:#161b22;color:#e6edf3;font-size:16px}
button{margin-top:20px;width:100%;padding:12px;border:0;border-radius:8px;background:#238636;color:#fff;font-size:16px;font-weight:600}
details{margin-top:18px}summary{cursor:pointer;color:#58a6ff}</style></head><body><main>)HTML";
}  // namespace

Credenciais carregar() {
  Credenciais c;
  Preferences p;
  if (p.begin(kNs, true)) {
    c.ssid = p.getString("ssid", "");
    c.senha = p.getString("senha", "");
    c.tgToken = p.getString("tg_token", "");
    c.tgChat = p.getString("tg_chat", "");
    p.end();
  }
  if (c.ssid.isEmpty()) {
    c.ssid = WIFI_SSID;
    c.senha = WIFI_SENHA;
  }
  if (c.tgToken.isEmpty()) {
    c.tgToken = TELEGRAM_TOKEN;
    c.tgChat = TELEGRAM_CHAT_ID;
  }
  return c;
}

void salvar(const Credenciais& c) {
  Preferences p;
  p.begin(kNs, false);
  p.putString("ssid", c.ssid);
  p.putString("senha", c.senha);
  p.putString("tg_token", c.tgToken);
  p.putString("tg_chat", c.tgChat);
  p.end();
}

void apagar() {
  Preferences p;
  p.begin(kNs, false);
  p.clear();
  p.end();
}

void portal() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP_STA);
  delay(100);

  int n = WiFi.scanNetworks();
  String redes;
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (s.length()) redes += "<option value=\"" + escapar(s) + "\">" + String(WiFi.RSSI(i)) + " dBm</option>";
  }

  uint64_t mac = ESP.getEfuseMac();
  char nome[24];
  snprintf(nome, sizeof nome, "Sentinela-%04X", (unsigned)((mac >> 32) & 0xFFFF));
  WiFi.softAP(nome);
  IPAddress ip = WiFi.softAPIP();
  Serial.printf("Portal de configuração: conecte-se à rede '%s' e abra http://%s\n", nome, ip.toString().c_str());

  DNSServer dns;
  dns.start(53, "*", ip);
  WebServer srv(80);
  Credenciais atual = carregar();
  uint32_t ultimoUso = millis();

  srv.on("/", HTTP_GET, [&] {
    ultimoUso = millis();
    String h = FPSTR(kCabecalho);
    h += "<h1>📡 Sentinela Wi-Fi</h1><p>Escolha a rede de <b>2,4 GHz</b> que a placa vai monitorar.</p>"
         "<form method=post action=/salvar><label>Rede (SSID)</label>"
         "<input name=ssid list=redes required autocomplete=off value=\"" + escapar(atual.ssid) + "\">"
         "<datalist id=redes>" + redes + "</datalist>"
         "<label>Senha</label><input name=senha type=password autocomplete=off>"
         "<details><summary>Alertas no Telegram (opcional)</summary>"
         "<label>Token do bot</label><input name=tg_token autocomplete=off value=\"" + escapar(atual.tgToken) + "\">"
         "<label>Chat ID</label><input name=tg_chat autocomplete=off value=\"" + escapar(atual.tgChat) + "\">"
         "</details><button>Salvar e reiniciar</button></form></main></body></html>";
    srv.send(200, "text/html; charset=utf-8", h);
  });

  srv.on("/salvar", HTTP_POST, [&] {
    Credenciais c;
    c.ssid = srv.arg("ssid");
    c.senha = srv.arg("senha");
    c.tgToken = srv.arg("tg_token");
    c.tgChat = srv.arg("tg_chat");
    c.ssid.trim();
    c.tgToken.trim();
    c.tgChat.trim();
    if (c.ssid.isEmpty()) {
      srv.send(400, "text/plain; charset=utf-8", "Informe a rede.");
      return;
    }
    salvar(c);
    String h = FPSTR(kCabecalho);
    h += "<h1>Salvo ✅</h1><p>A placa vai reiniciar e entrar na rede <b>" + escapar(c.ssid) +
         "</b>. Depois, reconecte o celular à sua rede e abra <b>http://" NOME_HOST ".local</b>.</p></main></body></html>";
    srv.send(200, "text/html; charset=utf-8", h);
    delay(1500);
    ESP.restart();
  });

  // Portal cativo: qualquer endereço leva ao formulário.
  srv.onNotFound([&] {
    srv.sendHeader("Location", String("http://") + ip.toString() + "/", true);
    srv.send(302, "text/plain", "");
  });
  srv.begin();

  for (;;) {
    dns.processNextRequest();
    srv.handleClient();
#ifdef PINO_LED
    neopixelWrite(PINO_LED, 0, 0, (millis() / 500) % 2 ? 20 : 0);  // azul piscando
#endif
    if (millis() - ultimoUso > 5UL * 60 * 1000) {
      Serial.println("Portal sem uso por 5 min: reiniciando para tentar o Wi-Fi salvo");
      ESP.restart();
    }
    delay(2);
  }
}

}  // namespace prov
