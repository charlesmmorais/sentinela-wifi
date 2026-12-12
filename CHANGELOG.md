# Changelog

Formato baseado em [Keep a Changelog](https://keepachangelog.com/pt-BR/1.1.0/); versões seguem [SemVer](https://semver.org/lang/pt-BR/).

## [0.1.0] - 2026-12-12

Primeira versão pública.

### Novidades
- Detecção de **movimento** por CSI rodando inteira no ESP32-S3, sem computador: a placa gera o próprio tráfego (ping ao roteador, 100/s).
- Estado de **presença** para quem está parado, com estimativa da **respiração** em rpm (experimental).
- Calibração de 30 s com o ambiente vazio e adaptação lenta à deriva do sinal; recalibra sozinha ao trocar de ponto de acesso.
- **Portal de configuração**: na primeira vez a placa abre a rede `Sentinela-XXXX` para escolher o Wi-Fi pelo celular, sem recompilar. Segure BOOT por 3 s ao ligar para refazer.
- Painel web embarcado em `http://sentinela.local` e API JSON (`/api/estado`, `/api/recalibrar`, `/api/esquecer-wifi`, `/api/versao`).
- Alertas opcionais no **Telegram** com TLS verificado; LED RGB indica o estado.
- Teste do núcleo de processamento com CSI sintético e CI que compila o firmware para ESP32-S3.
