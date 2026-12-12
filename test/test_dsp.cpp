// Teste do núcleo DSP no PC com CSI sintético.
//   g++ -O2 -std=c++17 -I../firmware/sentinela test_dsp.cpp ../firmware/sentinela/csi_dsp.cpp -o test_dsp && ./test_dsp
//
// Cenário: sala vazia (calibração) -> alguém entra -> fica sentado respirando -> sai -> sala vazia.
// O simulador inclui ruído, quantização int8, jitter de tempo e saltos de ganho (AGC) do roteador.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>

#include "csi_dsp.h"

using namespace sentinela;

struct Fase { double ini, fim; const char* nome; };
static const Fase kRoteiro[] = {
    {0, 35, "vazio"}, {35, 45, "entra"}, {45, 100, "sentado"}, {100, 105, "sai"}, {105, 165, "vazio"}};

static const char* fase(double t) {
  for (auto& f : kRoteiro) if (t >= f.ini && t < f.fim) return f.nome;
  return "fim";
}

int main(int argc, char** argv) {
  double resp_hz = argc > 1 ? atof(argv[1]) : 0.25;  // 15 rpm
  std::mt19937 rng(42);
  std::uniform_real_distribution<float> U(0, 1);
  std::normal_distribution<float> N(0, 1);

  float A[64], phi[64], c[64], mf[64][3], mp[64][3];
  for (int k = 0; k < 64; k++) {
    A[k] = 20 + 40 * U(rng);
    phi[k] = 6.283f * U(rng);
    c[k] = 2 * U(rng) - 1;
    for (int h = 0; h < 3; h++) { mf[k][h] = 0.5f + 2.5f * U(rng); mp[k][h] = 6.283f * U(rng); }
  }

  Detector det;
  double t = 0, ganho = 1.0;
  int8_t buf[128];
  int erros = 0, conf_presenca = 0, n_presenca_resp = 0;
  double rpm_soma = 0;
  Estado ultimo = Estado::Aguardando;
  int seg_ant = -1;

  while (t < 165) {
    t += 0.01 + 0.002 * N(rng);  // ~100 Hz com jitter
    if (U(rng) < 0.002) ganho = 0.75 + 0.5 * U(rng);  // salto de AGC (limitado, como no roteador)
    const char* f = fase(t);
    bool mov = f[0] == 'e' || (f[0] == 's' && f[1] == 'a');
    bool sentado = f[0] == 's' && f[1] == 'e';
    for (int k = 0; k < 64; k++) {
      float m = 0;
      if (mov)
        for (int h = 0; h < 3; h++) m += 0.08f * sinf(6.283f * mf[k][h] * t + mp[k][h]);
      if (sentado) m += 0.03f * c[k] * sinf(6.283f * resp_hz * t);
      float amp = A[k] * ganho * (1 + m);
      float re = amp * cosf(phi[k]) + 0.7f * N(rng), im = amp * sinf(phi[k]) + 0.7f * N(rng);
      auto q = [](float v) { return (int8_t)std::max(-127.f, std::min(127.f, roundf(v))); };
      buf[2 * k] = q(im);
      buf[2 * k + 1] = q(re);
    }
    det.processar(buf, 128, t);
    const Snapshot& s = det.snapshot();

    int seg = (int)t;
    if (seg != seg_ant && seg % 5 == 0) {
      printf("t=%3ds  fase=%-8s estado=%-10s score=%5.2f limiar=%5.2f conf=%4.1f energia=%7.3f nivel=%7.3f rpm=%4.1f\n",
             seg, f, nomeEstado(s.estado), s.score, s.limiar, s.confianca, s.energia, s.nivel_vazio, s.rpm);
    }
    seg_ant = seg;
    if (s.estado != ultimo) { printf("   -> %.1fs: %s\n", t, nomeEstado(s.estado)); ultimo = s.estado; }

    // Verificações (com margem para os atrasos naturais do detector)
    auto exige = [&](bool ok, const char* o) {
      if (!ok) { erros++; if (erros < 15) printf("   ERRO t=%.2f: esperado %s, obtido %s\n", t, o, nomeEstado(s.estado)); }
    };
    if (t > 32 && t < 35) exige(s.estado == Estado::Vazio, "vazio");
    if (t > 36 && t < 45) exige(s.estado == Estado::Movimento, "movimento");
    if (t > 48 && t < 100) exige(s.estado == Estado::Presenca, "presenca");
    if (t > 101 && t < 105) exige(s.estado == Estado::Movimento, "movimento");
    if (t > 140) exige(s.estado == Estado::Vazio, "vazio");
    if (t > 80 && t < 100) {
      conf_presenca++;
      if (s.rpm > 0) { n_presenca_resp++; rpm_soma += s.rpm; }
    }
  }
  double rpm_med = n_presenca_resp ? rpm_soma / n_presenca_resp : 0;
  printf("\nrespiração detectada em %d/%d quadros (80–100 s), rpm médio %.1f (esperado %.1f)\n",
         n_presenca_resp, conf_presenca, rpm_med, resp_hz * 60);
  if (n_presenca_resp < conf_presenca * 0.8) { printf("ERRO: respiração pouco detectada\n"); erros++; }
  if (std::fabs(rpm_med - resp_hz * 60) > 1.5) { printf("ERRO: rpm fora da tolerância\n"); erros++; }
  printf(erros ? "FALHOU (%d erros)\n" : "OK\n", erros);
  return erros ? 1 : 0;
}
