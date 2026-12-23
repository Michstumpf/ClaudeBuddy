# ClaudeBuddy: contexto do projeto

Projeto pessoal do Michael (não é da Portrait). Responda em português.
Commits com a identidade pessoal: `Michael Stumpf Sampaio <michstumpf@gmail.com>` (já configurada no repo; confira com `git config user.email` após clonar e ajuste se precisar).

## O que é

Mascote de mesa num **M5Stack CoreS3** (ESP32-S3, tela 2" 320×240 touch, 2 microfones, alto-falante, sensor de proximidade/luz, acelerômetro, RTC, câmera) com o **Battery Module 13.2 (1500 mAh)**, comprado em 2026-10-02 no lugar da ideia original (ESP32-C5 NM-CYD-C5, que fica como "Buddy de status" opcional, sem áudio). O Buddy:
- mostra o estado das sessões do Claude Code (rostos: trabalhando, esperando, terminou, dormindo, offline);
- aprova/nega `PermissionRequest` com um toque;
- recebe ditado por voz e entrega na sessão certa;
- responde falando (respostas resumidas, piadas e avisos pelo alto-falante).

O CoreS3 está em uso na mesa: tela, toque, bateria, áudio (ditar, comandos de voz, falas) e sensores funcionam. Gravação pelo USB-C (direto no notebook, não pela dock; regra udev `70-m5stack.rules` dá acesso a `/dev/ttyACM0`) ou por OTA (ver `firmware/README.md`). As telas continuam validadas primeiro no simulador e no Wokwi (ESP32-S3 + ILI9341, mesma resolução). A carcaça vira capa/suporte de TV retrô para o CoreS3.

Estado do hardware (2026-12-22):
- **Redes:** o Buddy guarda até 5 redes WiFi (hoje MS_WIFI e RNV_MT_MESH, que não se enxergam) e acha o hub por mDNS (`_claude-buddy._tcp`). O cliente mDNS do ESP32 não traz os registros A, então o hub também manda os endereços no TXT `addrs` e o Buddy escolhe o da própria sub-rede. Se o WiFi conecta mas o hub não aparece em 1 min, ele passa para a próxima rede salva; a que alcançou o hub vira a primeira. Nova rede: `firmware/tools/add_wifi.py "SSID"` (pede a senha sem eco).
- **Tela girada 90°:** o Michael observa que reinícios por software (OTA, `_restart` pela serial, "Reiniciar" no menu) costumam deixá-la girada; gravar pelo USB (reset por hardware, motivo 11) e não mandar `_restart` sem pedir. Detalhes: o driver detectado é o certo (ILI9342C), mas a geometria sobe "em pé" (240x320 após `setRotation(1)`). Causa não achada no M5GFX. O boot registra a geometria e a restaura quando vem errada; a cada conexão o Buddy manda um `hello` (painel, motivo do reset) que o hub loga como `device connected: ...`. A correção automática ainda não foi vista agindo.
- **Pendente de calibrar:** sensor de luz (lê só 0-27) e limiar de proximidade.

## Máquinas do Michael

| Máquina | Papel |
|---|---|
| **Notebook Ubuntu** | Trabalho pesado com Claude Code (Portrait). **Hub mora aqui.** Sessões em tmux nomeado com Remote Control. |
| Notebook Windows | Unidade móvel (sofá). Remote Control, Jira, Git. Futuro atalho de ditado → hub. |
| Desktop Windows RTX 3070 Ti | Jogos; opcional como servidor de STT na GPU (faster-whisper large-v3-turbo), com fallback para CPU no Ubuntu. |

Rede entre elas: Tailscale na **conta pessoal** (`michstumpf@gmail.com`; o Ubuntu chegou a entrar na tailnet `portraitspa.com` por engano e foi trocado). Nomes: `dell` (Ubuntu), `desktop-pc01` (desktop). Áudio/transcrição nunca saem de casa; contexto da Portrait não sai do Ubuntu.

## Decisões de arquitetura

- **Fonte da verdade: sessões em tmux nomeado no Ubuntu.** Terminal, Remote Control e Buddy são só janelas para a mesma sessão.
- **Entrada (ditado): `tmux send-keys -l`**, entra como se o usuário digitasse. Evita o problema do Wayland (sem xdotool/ydotool).
- **Saída (status): hooks do Claude Code** → `hooks/buddy_hook.py` → `POST /hook`. `Stop` traz `last_assistant_message` (não precisa ler o transcript).
- **Aprovação: hook `PermissionRequest`** (só dispara quando um diálogo apareceria, ao contrário de `PreToolUse`). Saída: `{"hookSpecificOutput":{"hookEventName":"PermissionRequest","decision":{"behavior":"allow|deny"}}}`; saída vazia = diálogo normal.
  - Sem Buddy conectado → responde na hora (não atrasa nada).
  - Com Buddy → espera `BUDDY_APPROVAL_TIMEOUT` (20 s), depois cai para o diálogo normal.
  - Comandos perigosos só aprovam por toque, nunca por voz.
- **Mensagens entre sessões (SendMessage) NÃO são base do projeto.** Testado em 2026-10-01: a entrega funciona e chega rotulada como "outra sessão", mas a sessão de destino não agiu sozinha e, quando instruída, não encontrou a mensagem nas próprias ferramentas. Serve no máximo como extra para avisos.
- **Fase 3 (agente falante):** recepcionista rápido (Haiku) com ferramentas sobre as sessões; STT faster-whisper com prompt inicial de jargão técnico; TTS Piper.

## Estado atual

Feito (fases 0–2):
- `hub/` FastAPI: estado das sessões, broker de aprovações, ditado (tmux ou dry-run), WebSocket do dispositivo. Protocolo no README.
- `hooks/buddy_hook.py` (stdlib, no-op se o hub cair) + `hooks/settings.example.json`.
- `simulator/index.html`: tela 320×240, rostos, lista, aprovação, ditado via Web Speech API, painel de eventos falsos.
  - O rosto é um sprite em pixel art do mascote do Claude Code, refeito a partir do logo do terminal (`BODY`/`EYES` no JS; 1 unidade = 10 px). **Uso pessoal apenas:** trocar por um personagem próprio antes de publicar o repo ou a carcaça. A grade de pixels porta direto para o firmware (LVGL canvas).
  - Na lista há um botão "◀ Buddy"; lista e detalhe voltam sozinhos para o rosto após 30 s sem toque.
- `hub/buddy_hub/local_sessions.py`: lê `~/.claude/sessions/<pid>.json` (nome do `/rename`, busy/idle/waiting, pane tmux) e corrige o que os hooks não reportam. Detalhes no README.
- `hub/buddy_hub/stt.py` + `POST /api/transcribe`: faster-whisper `small` em CPU, carregado na primeira chamada. `av<16` fixado (o faster-whisper 1.2.x quebra com PyAV 16+).
- `ptt/buddy_ptt.py`: F9 no Ubuntu, tocar e só falar (para no silêncio) ou segurar → `pw-record` → hub → digita na janela em foco + Enter. Desde o Ubuntu 26.04 (só Wayland, 2026-10-14): F9 lido por evdev e digitação por teclado virtual uinput com mapa ABNT2 (usuário no grupo `input` + regra udev do `/dev/uinput`, ver README). `pynput` só no Windows. O venv usa o Python 3.12 do uv (o 3.14 do sistema quebrou o venv antigo).
- `deploy/systemd/`: `claude-buddy-hub` (sobe no login) e `claude-buddy-ptt` (sobe com a sessão gráfica). Substituem o hub em tmux.
- Simulador: o rótulo de "trabalhando" imita o spinner do Claude Code (`· ✢ ✳ ✶ ✻ ✽` + verbos como "Accomplishing…"); ao terminar mostra "✻ Brewed for 1m 3s · <sessão>".
- `hub/buddy_hub/worker.py`: worker de STT na GPU (Windows/CUDA, `large-v3-turbo`), com `/health` que diz "ocupado" quando a GPU está em uso; `RemoteFirst` no hub tenta o worker e cai para a CPU.
- `hub/buddy_hub/tts.py`: resposta falada (Piper, voz `pt_BR-faber-medium` em `~/.local/share/claude-buddy/voices`). Toca no Buddy/simulador se houver um conectado, senão nas caixas do Ubuntu. O hub nunca loga o texto de prompts nem respostas (as sessões da Portrait também reportam).
- `jokes.py`, `weather.py`, `prefs.py`: piadas (Haiku + lista local), clima (Open-Meteo) e preferências da tela ⚙.
- `tests/`: 181 testes passando (`pytest -q tests`; `pytest.ini` com timeout de 30 s por teste).

**Validado no Ubuntu em 2026-10-01** com uma sessão real em tmux: status, ditado via `tmux send-keys`, aprovar e negar (pelo Buddy falso via WebSocket e pelo simulador no Chrome), timeout caindo para o diálogo normal.

Aprendizados da validação:
- Esc no meio de uma resposta não dispara `Stop`; negar no terminal não dispara `PostToolUse`. O registro local cobre os dois.
- Sessões já abertas recarregam os hooks quando o `settings.json` muda.
- O modo padrão do Claude Code agora é auto mode; aprovação pelo Buddy só faz sentido em manual mode.
- Instalador do Windows: o Windows PowerShell 5.1 transforma qualquer linha de stderr de um programa nativo em erro fatal com `ErrorActionPreference=Stop` (por isso o `Invoke-Native`); o Ctrl+V nem sempre funciona no `Read-Host`, use o botão direito.
- O backend de ditado é escolhido quando o hub sobe: instalar o tmux depois exige reiniciar o hub.
- No Ubuntu o hub roda como serviço systemd de usuário (`deploy/systemd/`); logs em `journalctl --user -u claude-buddy-hub -f`.

## Próximos passos (em ordem)

1. ~~No Ubuntu: validar hub + hooks + tmux com uma sessão real~~ (feito em 2026-10-01; clone em `~/personal/ClaudeBuddy`).
2. Atalho de ditado no notebook Windows (segurar tecla → mic → STT → `POST /api/dictate` no hub via Tailscale).
3. ~~STT na GPU do desktop~~ (instalado em 2026-10-01): worker `large-v3-turbo` em CUDA no `desktop-pc01` (RTX 3070 Ti, ~2 GB de VRAM), tarefa agendada no login, firewall só para o Tailscale; hub com `BUDDY_STT_REMOTE=http://desktop-pc01:8766` em `~/.config/systemd/user/claude-buddy-hub.service.d/override.conf`. Com o desktop ligado, o hub fica em ~50 MB de RAM (o modelo local só carrega no fallback).
4. Firmware (`firmware/`, ver `firmware/README.md`): **começado em 2026-10-01**. PlatformIO (pioarduino, Arduino core 3.x) + LVGL 9 + LovyanGFX + ArduinoJson, simulado no Wokwi com ESP32-S3 + ILI9341 (o C5 é alpha lá). Feito: protocolo + regras do rosto (testes no host), tela do rosto com sprite, olhos por humor, spinner, clima, balão de piada, barra de status; `tools/screens.py` tira uma captura de cada estado numa só simulação. Token do Wokwi CLI em `~/.config/claude-buddy/wokwi_token`. Telas de lista, sessão, aprovação (com contagem regressiva por `expires_in`) e configurações feitas e testadas com toques simulados; `tools/hub_bridge.py` liga o Buddy simulado ao hub real. WiFi + WebSocket feitos (`src/net/hub_link.cpp`, config por variáveis na compilação ou `_config` pela serial, salva em NVS); no Wokwi gratuito o WiFi conecta mas o hub não é alcançável (gateway privado é pago), então o WebSocket será validado no CoreS3. Depois vieram ditado, hub na rede de casa, portal WiFi, OTA e o ambiente da placa real (`m5_cores3`), todos em uso.
5. Carcaça na Bambu A1 (estilo TV retrô com antena + LED; OpenSCAD paramétrico; mic na frente, speaker em câmara separada; PLA/PETG; sem logo da Anthropic se publicar).
6. Agente falante: resposta falada a perguntas por voz, com resumo do **Claude Haiku** (`summarizer.py`, chave da Portrait em `~/.config/claude-buddy/anthropic_key`) e voz **XTTS-v2 na GPU** (`/speak` no worker; fallback Piper). Modo noite por voz ("boa noite"/"bom dia"). **Falta:** a chave do Haiku no Ubuntu e rodar de novo o `install-worker.ps1` no desktop para instalar a voz (o XTTS nunca rodou de verdade ainda); o alto-falante do Buddy já fala (download do áudio em segundo plano desde 2026-12-22).

## Ideias aprovadas (backlog)

**Planos detalhados:** `docs/plans/wake-word.md` (palavra de ativação "Ei, Buddy" com microWakeWord treinado na RTX 3070 Ti; aprovado, aguardando para começar).

Feito em 2026-10-04: avisos + pomodoro + tarefa longa + modo foco; comandos de voz (mandar para sessão, status, aprovar); resumo do dia + uso do Claude no mês; GitHub; agenda (iCal); Jira/Slack (sem credenciais ainda); hub com allowlist de redes (hoje: local + Tailscale); ditado no Windows; firmware: portal Buddy-setup, OTA, voz no CoreS3 (ditar, comandos, falas), sensores (chacoalhar, tela para baixo, proximidade, luz). Pendentes de você: celular (Tailscale + HTTPS), URL iCal da agenda, tokens Jira/Slack, Tailscale + instalador no notebook Windows; pendentes do hardware: ajustar limiares de luz/proximidade, "Ei, Buddy".
Feito em 2026-10-03: bateria (ícone, aviso na tela, alerta no Ubuntu em 15%/5%, brilho menor). Feito em 2026-10-02: skin "só os olhos" (simulador + firmware), cidade do clima configurável, `config.toml`, tamanho real no simulador.

Feito: piadas no balão (faladas, com opção de desligar), temperatura de fora, tela de configurações (2026-10-01).

Próximas, que o Michael aprovou:
- **Temperatura ambiente:** sensor AHT20 ou BME280 (I2C, R$ 15-30) na placa; o sensor interno do ESP32 mede o chip, não o ar.
- **Resumo do dia** ao dar boa noite: sessões, commits, a tarefa mais longa.
- **Próxima reunião** do Google Calendar ("Daily em 10 min").
- **Custo do mês** do Claude na tela (inspirado no desk-display).
- **Aviso de tarefa longa:** sessão trabalhando há mais de ~15 min.
- **Pomodoro** com aviso de pausa.

## Rodando

```bash
python3 -m venv .venv && .venv/bin/pip install -r requirements-dev.txt   # ou uv, se faltar python3-venv
.venv/bin/python -m pytest -q tests
cd hub && ../.venv/bin/python -m buddy_hub            # --host 0.0.0.0 para o ESP32 na LAN
```
Token: `~/.config/claude-buddy/token` (ou `BUDDY_TOKEN`). Simulador: `http://localhost:8765/`.
