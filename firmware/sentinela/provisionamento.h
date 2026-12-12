// Sentinela Wi-Fi — credenciais em NVS e portal de configuração (modo AP).
#pragma once
#include <Arduino.h>

namespace prov {

struct Credenciais {
  String ssid, senha, tgToken, tgChat;
};

// Lê da NVS; se vazia, usa o que estiver em secrets.h (opcional).
Credenciais carregar();
void salvar(const Credenciais& c);
void apagar();

// Abre a rede "Sentinela-XXXX" com portal cativo em 192.168.4.1.
// Reinicia a placa ao salvar, ou após 5 minutos sem uso (para tentar o Wi-Fi de novo).
[[noreturn]] void portal();

}  // namespace prov
