<p align="center">
  <img src="docs/banner.svg" alt="Sentinela Wi-Fi — presença, movimento e respiração detectados pelo Wi-Fi" width="100%">
</p>

<p align="center">
  <a href="https://github.com/charlesmmorais/sentinela-wifi/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/charlesmmorais/sentinela-wifi/actions/workflows/ci.yml/badge.svg"></a>
  <img alt="ESP32-S3" src="https://img.shields.io/badge/ESP32--S3-um%20único%20chip-E7352C?logo=espressif&logoColor=white">
  <img alt="Arduino" src="https://img.shields.io/badge/Arduino%20core-3.x%20%7C%204.x-00878F?logo=arduino&logoColor=white">
  <img alt="PlatformIO" src="https://img.shields.io/badge/PlatformIO-pronto-F5822A?logo=platformio&logoColor=white">
  <a href="LICENSE"><img alt="Licença" src="https://img.shields.io/badge/licença-Apache%202.0-blue"></a>
</p>

<p align="center">
  <b>Transforme o Wi-Fi da sua casa num sensor de presença.</b><br>
  Um ESP32-S3 de poucos reais lê como o seu corpo perturba o sinal do roteador e diz se o ambiente está
  <b>vazio</b>, se há <b>alguém parado</b> ou se há <b>movimento</b> — sem câmera, sem wearable, sem nuvem e sem computador ligado.
</p>

<p align="center">
  <a href="#como-gravar">Começar</a> ·
  <a href="#como-a-presença-parada-é-detectada">Como funciona</a> ·
  <a href="#limitações">Limitações</a> ·
  <a href="#testes">Testes</a>
</p>

## Destaques

- 🧠 **Tudo na placa** — a detecção roda num núcleo dedicado do ESP32-S3; o outro cuida do Wi-Fi.
- 📶 **Gera o próprio sinal** — a placa faz ping no roteador 100×/s e lê o CSI de cada resposta.
- 🫁 **Vê quem está parado** — identifica a oscilação da respiração (experimental) quando ninguém se mexe.
- 🎯 **Calibra e se adapta** — aprende o ambiente vazio em 30 s e acompanha a deriva lenta do sinal.
- 🖥️ **Painel embarcado** — `http://sentinela.local`, HTML puro servido pela placa, funciona sem internet.
- 🔔 **Alertas** — mensagem no Telegram com TLS verificado; LED RGB mostra o estado.
- 🔒 **Privacidade por projeto** — nenhuma imagem, áudio ou dado sai da sua rede (exceto o alerta, se ativado).

## Arquitetura

```
ESP32-S3 ──ping 100/s──► Roteador
   ▲                       │ cada resposta passa pelo ambiente
   └──── CSI (64 subportadoras) ◄─┘
   │
   ├─ núcleo 0: Wi-Fi + ping
   ├─ núcleo 1: detecção (movimento + respiração)
   ├─ painel web  → http://sentinela.local
   ├─ LED RGB     → verde vazio · âmbar presença · vermelho movimento
   └─ Telegram    → alerta de movimento (opcional)
```
## O que há de novo

Inspirado no [esp32-wifi-radar](https://github.com/Sudhakaran7/esp32-wifi-radar), mas reescrito do zero:

| | esp32-wifi-radar | Sentinela Wi-Fi |
|---|---|---|
| Hardware | ESP32-C3 + notebook ligado | **só um ESP32-S3** |
| Quem gera o tráfego | script Python no notebook | **a própria placa** (ping ao roteador) |
| Onde roda a detecção | Python no notebook | **na placa**, núcleo dedicado |
| Estados | movimento / parado | **vazio / presença / movimento** |
| Pessoa parada | some da detecção | **detectada pela respiração** (experimental) |
| Limiar | calibração de 10 s, fixo | 30 s + **adaptação lenta** à deriva do ambiente |
| Interface | navegador via notebook, Three.js de CDN | **página servida pela placa**, sem internet |
| Alertas | — | **Telegram** com TLS verificado |

### Como a presença parada é detectada

Movimento grande faz as amplitudes das subportadoras "tremerem" em menos de um segundo; é isso que a nota de movimento mede (coeficiente de variação médio numa janela de 1 s, mantido com somas deslizantes, O(52) por quadro).

Uma pessoa sentada quase não gera essa nota, mas o peito sobe e desce de 7 a 35 vezes por minuto e modula levemente algumas subportadoras. A placa reduz o sinal para 10 Hz, guarda 25,6 s por subportadora e, uma vez por segundo, calcula uma DFT **só nas frequências da respiração** (0,12 – 0,59 Hz, janela de Hann). As 8 subportadoras com mais energia nessa banda votam na frequência; se o pico for nítido e a energia estiver bem acima do nível medido com o ambiente vazio, o estado é **presença** e o painel mostra a frequência estimada em rpm.

Depois de um movimento, o estado fica em **presença** até haver 25 s de sinal limpo: quem entra e senta continua sendo contado; quem sai faz o estado voltar a **vazio**.

> ⚠️ A detecção de respiração é **experimental**, não é medição clínica e não deve ser usada para monitorar a saúde de ninguém. Ela depende muito da posição da placa, do roteador e da pessoa.

## Limitações

- Não conta pessoas, não identifica quem é e não rastreia posição.
- Só redes de **2,4 GHz** (o ESP32 não vê 5 GHz).
- Funciona melhor com a pessoa **entre** a placa e o roteador, a 1–5 m.
- Ventiladores, cortinas e animais geram movimento.
- Alguns roteadores limitam respostas a ping; nesse caso a taxa de quadros cai (veja o painel).

## Hardware

- ESP32-S3 (testado no projeto para a DevKitC-1; qualquer S3 deve servir). PSRAM é usada se existir, mas não é necessária.
- Roteador 2,4 GHz.

## Como gravar

### Arduino IDE

1. Instale o pacote **"esp32 by Espressif" 3.x ou 4.x** (o CI compila com a versão mais recente).
2. Copie `firmware/sentinela/secrets.example.h` para `firmware/sentinela/secrets.h` e preencha o Wi-Fi (e o Telegram, se quiser).
3. Abra `firmware/sentinela/sentinela.ino`, escolha **ESP32S3 Dev Module** e grave.
4. Monitor serial a 115200 mostra o IP e uma linha de estado por segundo.

### PlatformIO

```bash
cp firmware/sentinela/secrets.example.h firmware/sentinela/secrets.h   # e edite
pio run -t upload && pio device monitor
```

## Uso

1. Ligue a placa e **deixe o ambiente vazio por 30 s** (LED amarelo = calibrando).
2. Abra `http://sentinela.local` (ou o IP do monitor serial).
3. Para recalibrar, use o botão do painel.

API: `GET /api/estado` devolve JSON com estado, nota, limiar, rpm, RSSI, quadros/s e as 52 amplitudes; `POST /api/recalibrar` reinicia a calibração.

## Ajustes

Em `firmware/sentinela/csi_dsp.h` (`Config`): `sensibilidade` (menor = mais sensível), `hold_s`, `calib_s`, `presenca_conf`, `presenca_ganho`. Em `config.h`: intervalo do ping, potência de transmissão e intervalo entre alertas.

## Testes

O núcleo de processamento é C++ portátil e tem um teste com CSI sintético (ruído, quantização int8, jitter e saltos de AGC) que percorre o roteiro vazio → entra → sentado → sai → vazio:

```bash
g++ -O2 -std=c++17 -Ifirmware/sentinela test/test_dsp.cpp firmware/sentinela/csi_dsp.cpp -o test/test_dsp
./test/test_dsp 0.25      # frequência respiratória simulada em Hz
```

O CI roda esse teste e compila o firmware para ESP32-S3 a cada push.

## Ideias

- Várias placas e fusão dos sinais para localizar a pessoa por cômodo.
- Integração com Home Assistant via MQTT.
- Usar o HT-LTF (mais subportadoras) quando o roteador responder em 802.11n.

## Créditos e licença

- Ideia original e inspiração: [esp32-wifi-radar](https://github.com/Sudhakaran7/esp32-wifi-radar), de Sudhakaran (Apache 2.0).
- API de CSI: [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-guides/wifi.html#wi-fi-channel-state-information).

Apache License 2.0 — veja [LICENSE](LICENSE).
