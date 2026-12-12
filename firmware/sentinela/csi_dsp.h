// Sentinela Wi-Fi — núcleo de processamento de CSI.
// Código portátil (sem dependências do Arduino) para poder ser testado no PC.
#pragma once
#include <stdint.h>

namespace sentinela {

constexpr int kUsed = 52;            // subportadoras úteis do LLTF (±1..±26)
constexpr int kJanela = 100;         // quadros por nota de movimento (~1 s a 100 Hz)
constexpr int kDecim = 10;           // 100 Hz -> 10 Hz para a análise lenta
constexpr int kRespLen = 256;        // 25,6 s de histórico a 10 Hz
constexpr int kBinLo = 3;            // 3 * 10/256 Hz ≈ 0,12 Hz ≈ 7 rpm
constexpr int kBinHi = 15;           // 15 * 10/256 Hz ≈ 0,59 Hz ≈ 35 rpm
constexpr int kBins = kBinHi - kBinLo + 1;
constexpr int kTop = 8;              // subportadoras mais sensíveis usadas na votação
constexpr int kMaxCalib = 4096;

enum class Estado : uint8_t { Aguardando, Calibrando, Vazio, Presenca, Movimento };
const char* nomeEstado(Estado e);

struct Config {
  float fs_hz = 100.f;          // taxa nominal de quadros
  float calib_s = 30.f;         // calibração com a sala vazia
  float sensibilidade = 4.f;    // múltiplos da dispersão acima da linha de base
  float hold_s = 1.5f;          // mantém "Movimento" após o último pico
  float presenca_conf = 3.5f;   // pico espectral / média da banda respiratória
  float presenca_ganho = 3.f;   // energia na banda acima do nível da sala vazia
  float deriva_alpha = 0.001f;  // adaptação lenta da linha de base com a sala vazia
};

struct Snapshot {
  Estado estado = Estado::Aguardando;
  float score = 0, limiar = 0;          // movimento
  float rpm = 0, confianca = 0;         // respiração estimada (experimental)
  float energia = 0, nivel_vazio = -1;  // energia na banda respiratória
  float calib_restante = 0;
  uint32_t quadros = 0;
  uint8_t amp[kUsed] = {};              // amplitude normalizada * 100 (para a interface)
};

class Detector {
 public:
  explicit Detector(const Config& c = Config());
  // buf: pares (imaginário, real) int8, na ordem entregue pelo ESP-IDF; n_bytes = info->len.
  // Retorna false se o quadro foi descartado.
  bool processar(const int8_t* buf, int n_bytes, double t_s);
  void recalibrar();
  const Snapshot& snapshot() const { return snap_; }
  const Config& config() const { return cfg_; }

 private:
  void movimento(const float* a);
  void respiracao(const float* a);
  void analisar();
  void decidir(double t);
  void reiniciar();

  Config cfg_;
  Snapshot snap_;
  float score_ = 0;

  // janela deslizante para o movimento
  float jan_[kJanela][kUsed];
  float soma_[kUsed], soma2_[kUsed];
  int jpos_ = 0, jcheio_ = 0;
  uint32_t desdeRecalc_ = 0;

  // calibração e limiar
  bool calibrando_ = true;
  double tCalib0_ = -1;
  float calib_[kMaxCalib];
  int nCalib_ = 0;
  float base_ = 0, disp_ = 0, limiar_ = 0;
  double tUltimoMov_ = -1e9;

  // análise lenta (respiração)
  float acum_[kUsed];
  int nAcum_ = 0;
  float resp_[kRespLen][kUsed];
  int rpos_ = 0, rcheio_ = 0, desdeAnalise_ = 0;
  int limpo_ = 0;  // amostras lentas desde o último movimento
  bool novaAnalise_ = false;
  float hann_[kRespLen];
  float cos_[kBins][kRespLen], sin_[kBins][kRespLen];
  float espectro_[kUsed][kBins];
  float energia_ = 0, rpm_ = 0, conf_ = 0, nivelVazio_ = -1;
  bool respOk_ = false;
};

}  // namespace sentinela
