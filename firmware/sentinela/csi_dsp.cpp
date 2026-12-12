// Sentinela Wi-Fi — núcleo de processamento de CSI.
#include "csi_dsp.h"

#include <algorithm>
#include <math.h>
#include <string.h>

namespace sentinela {

namespace {
// Posições no buffer LLTF (20 MHz): 0..31 = subportadoras 0..31, 32..63 = -32..-1.
// Úteis: +1..+26 (posições 1..26) e -26..-1 (posições 38..63).
struct Indices {
  uint8_t v[kUsed];
  Indices() {
    int n = 0;
    for (int k = 1; k <= 26; k++) v[n++] = k;
    for (int k = 38; k <= 63; k++) v[n++] = k;
  }
};
const Indices kIdx;
constexpr float kPi = 3.14159265358979f;

float mediana(float* v, int n) {
  std::nth_element(v, v + n / 2, v + n);
  return v[n / 2];
}
}  // namespace

const char* nomeEstado(Estado e) {
  switch (e) {
    case Estado::Aguardando: return "aguardando";
    case Estado::Calibrando: return "calibrando";
    case Estado::Vazio:      return "vazio";
    case Estado::Presenca:   return "presenca";
    case Estado::Movimento:  return "movimento";
  }
  return "?";
}

Detector::Detector(const Config& c) : cfg_(c) {
  for (int n = 0; n < kRespLen; n++) {
    hann_[n] = 0.5f - 0.5f * cosf(2 * kPi * n / (kRespLen - 1));
    for (int b = 0; b < kBins; b++) {
      float w = 2 * kPi * (kBinLo + b) * n / kRespLen;
      cos_[b][n] = cosf(w);
      sin_[b][n] = sinf(w);
    }
  }
  reiniciar();
}

void Detector::reiniciar() {
  memset(soma_, 0, sizeof soma_);
  memset(soma2_, 0, sizeof soma2_);
  memset(acum_, 0, sizeof acum_);
  jpos_ = jcheio_ = 0;
  desdeRecalc_ = 0;
  nAcum_ = 0;
  rpos_ = rcheio_ = desdeAnalise_ = 0;
  limpo_ = 0;
  calibrando_ = true;
  tCalib0_ = -1;
  nCalib_ = 0;
  respOk_ = false;
  nivelVazio_ = -1;
  energia_ = rpm_ = conf_ = 0;
  tUltimoMov_ = -1e9;
  snap_ = Snapshot();
}

void Detector::recalibrar() { reiniciar(); }

bool Detector::processar(const int8_t* buf, int n_bytes, double t_s) {
  if (!buf || n_bytes < 128) return false;
  float a[kUsed];
  float s = 0;
  for (int j = 0; j < kUsed; j++) {
    int k = kIdx.v[j];
    float im = buf[2 * k], re = buf[2 * k + 1];
    a[j] = sqrtf(re * re + im * im);
    s += a[j];
  }
  float media = s / kUsed;
  if (media < 1.f) return false;  // quadro vazio/corrompido
  // Normalização por quadro: anula os saltos do ganho automático (AGC) do roteador.
  float inv = 1.f / media;
  for (int j = 0; j < kUsed; j++) {
    a[j] *= inv;
    float v = a[j] * 100.f;
    snap_.amp[j] = v > 255.f ? 255 : (uint8_t)v;
  }
  snap_.quadros++;
  movimento(a);
  respiracao(a);
  decidir(t_s);
  return true;
}

// Nota de movimento: coeficiente de variação médio das subportadoras numa janela de ~1 s,
// mantido com somas deslizantes (O(52) por quadro).
void Detector::movimento(const float* a) {
  float* sai = jan_[jpos_];
  if (jcheio_ == kJanela) {
    for (int j = 0; j < kUsed; j++) {
      soma_[j] -= sai[j];
      soma2_[j] -= sai[j] * sai[j];
    }
  } else {
    jcheio_++;
  }
  for (int j = 0; j < kUsed; j++) {
    sai[j] = a[j];
    soma_[j] += a[j];
    soma2_[j] += a[j] * a[j];
  }
  jpos_ = (jpos_ + 1) % kJanela;

  // Recalcula as somas de tempos em tempos para não acumular erro de arredondamento.
  if (++desdeRecalc_ >= 1000 && jcheio_ == kJanela) {
    desdeRecalc_ = 0;
    for (int j = 0; j < kUsed; j++) {
      double s = 0, s2 = 0;
      for (int i = 0; i < kJanela; i++) {
        s += jan_[i][j];
        s2 += (double)jan_[i][j] * jan_[i][j];
      }
      soma_[j] = (float)s;
      soma2_[j] = (float)s2;
    }
  }

  if (jcheio_ < kJanela) return;
  float cv = 0;
  const float invN = 1.f / kJanela;
  for (int j = 0; j < kUsed; j++) {
    float m = soma_[j] * invN;
    float var = soma2_[j] * invN - m * m;
    if (var > 0 && m > 1e-3f) cv += sqrtf(var) / m;
  }
  score_ = cv / kUsed * 100.f;
}

// Série lenta (10 Hz) por subportadora para procurar a oscilação da respiração.
void Detector::respiracao(const float* a) {
  for (int j = 0; j < kUsed; j++) acum_[j] += a[j];
  if (++nAcum_ < kDecim) return;
  float* dst = resp_[rpos_];
  for (int j = 0; j < kUsed; j++) {
    dst[j] = acum_[j] / kDecim;
    acum_[j] = 0;
  }
  nAcum_ = 0;
  rpos_ = (rpos_ + 1) % kRespLen;
  if (rcheio_ < kRespLen) rcheio_++;
  if (limpo_ < 1000000) limpo_++;
  if (rcheio_ == kRespLen && ++desdeAnalise_ >= 10) {  // uma análise por segundo
    desdeAnalise_ = 0;
    analisar();
  }
}

// DFT só nas frequências da respiração (0,12–0,59 Hz), com janela de Hann.
// Cada subportadora calcula seu espectro; as kTop com mais energia "votam" na frequência.
void Detector::analisar() {
  float pband[kUsed];
  for (int j = 0; j < kUsed; j++) {
    float m = 0;
    for (int n = 0; n < kRespLen; n++) m += resp_[n][j];
    m /= kRespLen;
    float re[kBins] = {}, im[kBins] = {};
    for (int n = 0; n < kRespLen; n++) {
      float x = (resp_[(rpos_ + n) % kRespLen][j] - m) * hann_[n];
      for (int b = 0; b < kBins; b++) {
        re[b] += x * cos_[b][n];
        im[b] += x * sin_[b][n];
      }
    }
    pband[j] = 0;
    for (int b = 0; b < kBins; b++) {
      espectro_[j][b] = re[b] * re[b] + im[b] * im[b];
      pband[j] += espectro_[j][b];
    }
  }

  int ord[kUsed];
  for (int j = 0; j < kUsed; j++) ord[j] = j;
  std::partial_sort(ord, ord + kTop, ord + kUsed,
                    [&](int x, int y) { return pband[x] > pband[y]; });

  float S[kBins] = {};
  float e = 0;
  for (int t = 0; t < kTop; t++) {
    int j = ord[t];
    e += pband[j];
    if (pband[j] <= 0) continue;
    for (int b = 0; b < kBins; b++) S[b] += espectro_[j][b] / pband[j];
  }
  int pk = 0;
  float soma = 0;
  for (int b = 0; b < kBins; b++) {
    soma += S[b];
    if (S[b] > S[pk]) pk = b;
  }
  float media = soma / kBins;
  conf_ = media > 0 ? S[pk] / media : 0;

  // Interpolação parabólica para refinar o pico entre dois bins.
  float d = 0;
  if (pk > 0 && pk < kBins - 1) {
    float y0 = S[pk - 1], y1 = S[pk], y2 = S[pk + 1];
    float den = y0 - 2 * y1 + y2;
    if (den < 0) d = 0.5f * (y0 - y2) / den;
  }
  float fd = cfg_.fs_hz / kDecim;
  rpm_ = (kBinLo + pk + d) * fd / kRespLen * 60.f;
  // Energia comparável entre análises: média das kTop, em unidades de (amplitude normalizada)²
  energia_ = e / kTop * 1e3f;
  respOk_ = true;
  novaAnalise_ = true;
}

void Detector::decidir(double t) {
  snap_.score = score_;
  snap_.energia = energia_;
  snap_.confianca = conf_;
  bool nova = novaAnalise_;
  novaAnalise_ = false;

  if (jcheio_ < kJanela) {
    snap_.estado = Estado::Aguardando;
    return;
  }

  if (calibrando_) {
    if (tCalib0_ < 0) tCalib0_ = t;
    if (nCalib_ < kMaxCalib) calib_[nCalib_++] = score_;
    float resta = cfg_.calib_s - (float)(t - tCalib0_);
    snap_.estado = Estado::Calibrando;
    snap_.calib_restante = resta > 0 ? resta : 0;
    if (resta > 0 || nCalib_ < 50) return;

    // Mediana e MAD calculadas no próprio buffer (sem cópia de 16 KB na pilha).
    float med = mediana(calib_, nCalib_);
    for (int i = 0; i < nCalib_; i++) calib_[i] = fabsf(calib_[i] - med);
    float mad = mediana(calib_, nCalib_) * 1.4826f;
    base_ = med;
    disp_ = std::max(mad, 0.05f * med);
    limiar_ = base_ + cfg_.sensibilidade * disp_;
    nivelVazio_ = respOk_ ? energia_ : -1;
    calibrando_ = false;
    limpo_ = kRespLen;  // a sala estava vazia: o histórico lento já está "limpo"
    snap_.calib_restante = 0;
  }

  snap_.limiar = limiar_;
  if (score_ > limiar_) {
    tUltimoMov_ = t;
    limpo_ = 0;
  }

  Estado e;
  bool respira = respOk_ && conf_ >= cfg_.presenca_conf &&
                 (nivelVazio_ <= 0 || energia_ > cfg_.presenca_ganho * nivelVazio_);
  if (t - tUltimoMov_ < cfg_.hold_s) {
    e = Estado::Movimento;
  } else if (limpo_ < kRespLen) {
    // Acabou de haver movimento e ainda não há 25 s de sinal limpo:
    // alguém provavelmente continua no ambiente.
    e = Estado::Presenca;
  } else {
    e = respira ? Estado::Presenca : Estado::Vazio;
  }

  if (e == Estado::Vazio) {
    // Acompanha a deriva lenta do ambiente (temperatura, móveis, roteador).
    if (score_ < limiar_) {
      base_ += cfg_.deriva_alpha * (score_ - base_);
      limiar_ = base_ + cfg_.sensibilidade * disp_;
    }
    if (nova) {
      if (nivelVazio_ <= 0 || energia_ < nivelVazio_) nivelVazio_ = energia_;
      else nivelVazio_ += 0.02f * (energia_ - nivelVazio_);
    }
  }

  snap_.estado = e;
  snap_.limiar = limiar_;
  snap_.nivel_vazio = nivelVazio_;
  snap_.rpm = (e == Estado::Presenca && respira && limpo_ >= kRespLen) ? rpm_ : 0;
}

}  // namespace sentinela
