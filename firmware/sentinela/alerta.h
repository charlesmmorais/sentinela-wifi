// Sentinela Wi-Fi — alertas no Telegram em tarefa própria (não bloqueia a detecção).
#pragma once

namespace alerta {
void iniciar();
bool ativo();
// Enfileira uma mensagem; respeita ALERTA_INTERVALO_S entre envios.
void notificar(const char* texto);
}  // namespace alerta
