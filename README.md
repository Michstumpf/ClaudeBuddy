# ClaudeBuddy

Um mascote de mesa (ESP32-C5 NM-CYD-C5, tela 2.8" touch) que mostra o que as sessões do Claude Code estão fazendo, deixa aprovar permissões com um toque e recebe ditado por voz.

```
 Buddy (ESP32 / simulador) ◀──WebSocket──▶ buddy-hub (Ubuntu) ◀──HTTP── hooks do Claude Code
                                               │
                                               └── tmux send-keys ──▶ sessões em tmux
```

## Peças

| Pasta | O que é |
|---|---|
| `hub/` | Servidor (FastAPI). Recebe hooks, mantém o estado das sessões, segura pedidos de permissão esperando o Buddy, entrega ditado via tmux. |
| `hooks/buddy_hook.py` | Hook do Claude Code. Só stdlib. Se o hub estiver fora do ar, não faz nada e o Claude Code segue normal. |
| `simulator/` | O Buddy no navegador, com a tela 320×240 exata, para desenvolver antes do hardware. Ditado via Web Speech API (Chrome/Edge). |
| `firmware/` | Firmware do ESP32 (LVGL), testado no Wokwi com capturas de cada tela. Ver `firmware/README.md`. |
| `tests/` | `pytest` |

## Rodando

```bash
python3 -m venv .venv && .venv/bin/pip install -r requirements-dev.txt
# Ubuntu sem python3-venv: uv venv .venv && uv pip install --python .venv/bin/python -r requirements-dev.txt
.venv/bin/python -m pytest -q tests
cd hub && ../.venv/bin/python -m buddy_hub            # http://localhost:8765
# na rede local (para o ESP32): --host 0.0.0.0
```

O token é criado em `~/.config/claude-buddy/token` na primeira execução (ou use `BUDDY_TOKEN`). Abra `http://localhost:8765/` e cole o token no painel.

### Ligando nas sessões do Claude Code

1. Clone este repo no Ubuntu (o exemplo usa `~/ClaudeBuddy`; ajuste o caminho se clonar em outro lugar).
2. Mescle `hooks/settings.example.json` em `~/.claude/settings.json`. Sessões já abertas recarregam os hooks sozinhas.
3. Rode as sessões dentro do tmux para o ditado funcionar: `tmux new -s portrait-api claude`.

Nome da sessão no Buddy, em ordem de prioridade: o nome dado com `/rename`, o nome da sessão tmux, o nome que o Claude Code gera (ex.: `git-d6`), a pasta.

### Registro local de sessões

O hub também lê `~/.claude/sessions/<pid>.json`, que o Claude Code mantém para cada processo aberto (a cada 3 s; `BUDDY_SESSIONS_DIR=""` desliga). Com isso:

- sessões que ainda não dispararam nenhum hook aparecem mesmo assim;
- o status se corrige onde os hooks são cegos: Esc no meio de uma resposta não dispara `Stop`, e negar um diálogo no terminal não dispara `PostToolUse`;
- diálogos de permissão abertos no terminal aparecem como `waiting`;
- processos que morreram sem `SessionEnd` viram `offline`.

Sessões que só chegam por hook (outras máquinas, eventos falsos do simulador) não têm esse registro: se ficarem `working` por 10 min sem nenhum evento (`BUDDY_STALE_WORKING`), voltam para `idle`.

O arquivo só vence quando é mais novo que o último hook, então nunca desfaz um evento que acabou de chegar. Só vale para sessões na mesma máquina do hub.

## Ditado por voz no Ubuntu (segurar F9)

`ptt/buddy_ptt.py` (Wayland ou X11), dois jeitos:

- **toque** no F9 e só fale: envia sozinho depois de 1,5 s de silêncio (`BUDDY_PTT_SILENCE`), ou num segundo toque; sem fala nenhuma em 8 s, cancela;
- **segure** o F9 enquanto fala e solte para enviar.

O áudio é gravado com `pw-record`, transcrito pelo hub (`POST /api/transcribe`, faster-whisper em CPU, nada sai de casa) e digitado na janela em foco, seguido de Enter. Funciona em qualquer terminal ou app, com ou sem tmux.

```bash
uv pip install --python .venv/bin/python -r hub/requirements-stt.txt evdev
# uma vez, com sudo: ler o teclado (/dev/input) e criar o teclado virtual (/dev/uinput)
sudo usermod -aG input $USER
echo 'KERNEL=="uinput", GROUP="input", MODE="0660", OPTIONS+="static_node=uinput"' | sudo tee /etc/udev/rules.d/80-uinput.rules
sudo udevadm control --reload && sudo udevadm trigger
# saia da sessão e entre de novo (o grupo novo só vale depois disso)
cp deploy/systemd/*.service ~/.config/systemd/user/
systemctl --user daemon-reload && systemctl --user enable --now claude-buddy-hub claude-buddy-ptt
journalctl --user -u claude-buddy-ptt -f
```

- **Como funciona no Linux:** o F9 é lido direto do teclado (`/dev/input`, evdev) e o texto é digitado por um teclado virtual (`/dev/uinput`), porque no Wayland nenhum app pode observar ou simular teclas pelo servidor gráfico. O teclado virtual usa o layout ABNT2: letras acentuadas saem pelas teclas mortas (´ e depois a = á), como uma pessoa digita; caracteres sem tecla (emoji) são pulados. No Windows continua o `pynput`.
- **Cuidado com o grupo `input`:** qualquer programa do seu usuário passa a poder ler as teclas.
- O hub sobe sozinho no login (`claude-buddy-hub.service`); o PTT sobe com a sessão gráfica (`claude-buddy-ptt.service`). Os caminhos assumem o clone em `~/personal/ClaudeBuddy`.
- Configuração: `BUDDY_PTT_KEY` (padrão `f9`), `BUDDY_PTT_ENTER=0` para só digitar sem Enter, `BUDDY_STT_MODEL` no hub (padrão `small`; `large-v3-turbo` acerta mais jargão, mas é bem mais lento em CPU), `BUDDY_STT_LANGUAGE` (padrão `pt`; vazio = detectar), `BUDDY_STT_BEAM_SIZE` (padrão `1`, o mais rápido; `5` acerta um pouco mais, mas é 2-3× mais lento em CPU).
- O modelo carrega na primeira transcrição (~600 MB de RAM no hub) e fica em memória.
- Apertar por menos de 0,4 s conta como toque; frases que o Whisper inventa no silêncio ("Legendas pela comunidade Amara.org") são descartadas.

## Resposta falada

Quando uma pergunta é **feita por voz** (F9 ou ditado pelo Buddy), o hub fala a resposta da sessão quando ela termina. Perguntas digitadas continuam em silêncio, então as outras sessões não viram narração.

- **Como o hub sabe:** guarda o texto de cada transcrição por 60 s; o `UserPromptSubmit` que chega com esse texto (ou começando por ele) marca a sessão, e o `Stop` dela é falado.
- **O que é falado:** um resumo de 1-2 frases escrito pelo **Claude Haiku** (`summarizer.py`), com a pergunta como contexto. Chave em `~/.config/claude-buddy/anthropic_key` (ou `BUDDY_ANTHROPIC_API_KEY`) — use a chave **aprovada pela Portrait**, porque perguntas por voz em sessões da Portrait mandam a resposta para ela. Sem chave, ou se o Haiku falhar ou demorar mais de 6 s, fala as primeiras 1-3 frases da resposta sem código, tabelas, links, emojis ou markdown (`speakable()` em `tts.py`).
- **Custo do Haiku:** cada chamada grava só números (data, tokens de entrada/saída, custo em US$) em `~/.local/share/claude-buddy/haiku_usage.jsonl`, nunca texto. Totais do mês em `GET /api/usage` e no painel do simulador. Uma fala custa ~US$ 0,001-0,003.
- **Modo noite:** dizer "boa noite" (ou "vou dormir", "encerrando por hoje") por voz, numa frase curta, faz o Buddy dormir: rosto dormindo, sem bipes, sem falar. Pedidos de aprovação ainda aparecem, sem bipe. Acorda com "bom dia", com qualquer outro ditado ou com um toque na tela.
- **Voz:** **XTTS-v2 na GPU do desktop** (o mesmo worker da transcrição, rota `/speak`; voz `BUDDY_XTTS_SPEAKER`, padrão "Gilberto Mathias", ou `BUDDY_XTTS_SPEAKER_WAV` para clonar uma voz de um WAV de 6-30 s). Se o desktop estiver indisponível, ocupado ou sem a voz instalada, o hub fala com o **Piper** local (~0,15 s por frase; vozes pt-BR `faber` (padrão), `cadu`, `jeff` em `BUDDY_TTS_VOICE`). A licença do modelo XTTS-v2 é só para uso não comercial.
- **Onde toca** (`BUDDY_SPEAK_ON`): `auto` (padrão) toca no Buddy/simulador se houver um conectado, senão nas caixas do hub (`pw-play`); também `local`, `devices`, `off`. O Buddy recebe `{"type":"speech","id","session","text","url"}` e busca o WAV em `GET /api/speech/<id>?token=…`.

```bash
uv pip install --python .venv/bin/python -r hub/requirements-tts.txt
mkdir -p ~/.local/share/claude-buddy/voices && cd ~/.local/share/claude-buddy/voices
~/personal/ClaudeBuddy/.venv/bin/python -m piper.download_voices pt_BR-faber-medium
```

## Rede: quem alcança o hub

Por padrão o hub só atende a própria máquina. Para o CoreS3 (WiFi de casa) e outras máquinas (Tailscale), em `~/.config/claude-buddy/config.toml`:

```toml
[hub]
listen = "0.0.0.0"
allowed_networks = ["127.0.0.0/8", "::1/128", "100.64.0.0/10", "192.168.0.0/24"]  # + Tailscale + casa
```

Fora dessas redes o hub responde 403 (e fecha WebSockets), **mesmo com o token certo** — o Ubuntu é um notebook que entra em outras redes.

Com `listen` fora do localhost, o hub também se anuncia por mDNS (`_claude-buddy._tcp`, só nos endereços dessas redes; nunca Docker, Tailscale nem loopback). O Buddy acha o hub por aí, então o IP do notebook pode mudar. Precisa do pacote `zeroconf` (`hub/requirements.txt`).

## Configuração da instalação

`hub/config.example.toml` lista tudo o que dá para ajustar (cidade padrão, voz, modelo do Whisper, worker da GPU, piadas…). Copie para `~/.config/claude-buddy/config.toml` (ou aponte `BUDDY_CONFIG`) e deixe só o que quiser mudar.

Prioridade, da menor para a maior: padrões do código < `config.toml` < variáveis `BUDDY_*` (ex.: no `override.conf` do systemd). A seção `[defaults]` só vale para uma instalação nova: o que for escolhido na tela de configurações fica em `~/.config/claude-buddy/prefs.json` (apague-o para voltar aos padrões).

## Piadas, clima e configurações

- **Piadas:** de vez em quando (padrão: a cada ~45 min, com variação) o Buddy conta uma piada num balão e, se ativado, em voz alta. O Claude Haiku escreve cada piada com um **tema e um formato sorteados pelo hub** (25 temas, sem repetir os últimos 6; pergunta e resposta, trocadilho, "qual é o cúmulo", mini diálogo…). Cerca de 1 em 5 comenta o momento, com um só detalhe: a hora, o clima ou quantas sessões trabalham (só contagens, nunca nomes, prompts ou respostas). As últimas piadas ficam em `~/.local/share/claude-buddy/jokes.json`, para não repetir depois de reiniciar. Só com o Buddy tranquilo: nunca com aprovação pendente, sessão esperando ou no modo noite, e só com um Buddy conectado.
- **Suas piadas:** `~/.config/claude-buddy/jokes.txt`, uma por linha, com `{a|b|c}` para variar trechos (modelo e um prompt para pedir piadas a uma IA em `hub/jokes.example.txt`). Com a chave do Haiku, ~30% das piadas vêm desse arquivo; sem a chave ou se a API falhar, só dele (ou da lista embutida, se ele não existir). Relido a cada piada.
- **Clima:** temperatura de fora (Open-Meteo, gratuito, sem chave) no canto do rosto, atualizada a cada 15 min. A **cidade** se escolhe no painel do simulador ("Cidade do clima"; aceita "São José, SC" para desempatar, e prioriza cidades do Brasil): o hub procura antes de aceitar e mantém a anterior se não achar. Sem cidade escolhida, ou com a busca fora do ar, usa a cidade padrão do `config.toml` (Canoas).
- **Bateria:** placas com bateria (CoreS3) mostram um ícone na barra de baixo (verde, amarelo até 40%, vermelho até 15%, "+" carregando) e o reportam ao hub a cada 30 s. Com 10% ou menos, o rosto pede "bateria fraca, me carrega?"; o hub avisa no Ubuntu (notificação) ao cair para 15% e 5%; o brilho cai com a bateria baixa e no modo noite. O painel do simulador tem uma "Bateria (simulada)" para testar tudo sem o hardware. O ícone pode ser ocultado em ⚙ → "Indicador de bateria" (o aviso de bateria fraca no rosto continua).
- **Avisos:** o hub manda `{"type":"notice","kind","text","url"?}`; o Buddy mostra no balão com um bipe (e fala, quando vem com áudio). Usado por: **tarefa longa** (⚙ → "Aviso de tarefa longa": 10/15/30/60 min ou desligado; avisa uma vez quando uma sessão trabalha esse tempo) e **pomodoro**.
- **Pomodoro:** 25 min de foco + 5 de pausa (ou 15+5 / 50+10 em Ajustes → Pomodoro), em ciclos. Liga e desliga em ⚙ ou por voz ("Buddy, pomodoro" / "para o pomodoro"); a contagem aparece no centro da barra e as viradas são faladas. Durante o foco o Buddy fica em **modo foco** (`focus` no estado): sem piadas.
- **Resumo do dia:** ao dizer "boa noite", antes de dormir o Buddy fala o resumo: sessões usadas, commits do dia (seus, pelo `git log` dos repositórios das sessões), aprovações, conversas por voz, a tarefa mais longa e pomodoros (`daystats.py`; contagens salvas em `~/.local/share/claude-buddy/today.json`; `daily_summary` desliga).
- **Uso do Claude no mês:** estimado dos registros locais do Claude Code (`~/.claude/projects`, mensagens contadas uma vez por id) a preços de API — num plano por assinatura nada disso é cobrado por token (`claude_usage.py`). Aparece no painel do simulador; `GET /api/today` traz isso e o resumo do dia.
- **GitHub:** com o `gh` logado na máquina do hub, a cada 5 min ele vê os PRs esperando sua revisão e os seus PRs com CI falhando (`github_watch.py`, uma consulta GraphQL). O cabeçalho da lista mostra "4 PRs · 1 CI ✕"; o que muda (pedido de revisão novo, CI que ficou vermelho) vira aviso no balão. Avisos assim esperam o modo foco acabar. `github` nas preferências desliga.
- **Agenda:** com o "Endereço secreto no formato iCal" do Google Agenda em `~/.config/claude-buddy/calendar_url` (ou `[calendar] ics_url`), o hub avisa falando 10 min antes de cada reunião e fica em **modo foco durante ela** (sem piadas; avisos do GitHub esperam). A barra mostra "Daily em 24 min" / "em reunião". Ignora eventos de dia inteiro e os que você recusou (`[calendar] email`). Dependências: `hub/requirements-calendar.txt`.
- **Jira e Slack** (desligados até ter credenciais, `work_watch.py`): Jira avisa ticket novo para você e mudança de status dos seus (`[jira] site`/`email` + token em `~/.config/claude-buddy/jira_token`); Slack avisa menções, dizendo só quem e onde, nunca o texto (user token `xoxp-…` com `search:read` em `~/.config/claude-buddy/slack_token`). Avisos esperam o modo foco acabar.
- **Visual (skin):** em ⚙ → "Visual": **Clássico** (o mascote inteiro) ou **Só os olhos**, para quando o Buddy estiver numa carcaça com o formato do mascote. Nessa skin a tela fica na cor do corpo e o estado aparece pela cor do fundo: laranja (normal), amarelo (esperando você), verde (terminou), cinza (offline), mais escuro à noite.
- **Tamanho real:** o painel do simulador tem um botão que mostra a tela no tamanho físico do CoreS3 (2", 40,6 mm de largura), com calibração por um cartão de crédito.
- **Sessões no tmux:** o Buddy só consegue ditar numa sessão específica se ela roda no tmux (o hub digita pelo `tmux send-keys`). `deploy/shell/claude-tmux.sh` troca o alias `claudea` por uma função que abre o Claude Code numa sessão do tmux com o nome da pasta (`BUDDY_SESSION=nome` escolhe outro; `claudea /resume` também funciona). Instalação: `source ~/personal/ClaudeBuddy/deploy/shell/claude-tmux.sh` no `~/.bashrc` e `cp deploy/shell/tmux.conf ~/.tmux.conf` (rolagem com o mouse, Esc sem atraso, Shift+Enter). Para sessões fora do tmux, o destino **⌨ Janela em foco** digita onde estiver o foco, como o F9 (`session_id: "focus"`).
- **Microfone (Ajustes → Som e tela → Microfone):** liga um botão 🎤 no canto do rosto. Toque, fale (a tela mostra uma onda com a sua voz), **Enviar** ou **Cancelar**; o hub só transcreve (`POST /api/transcribe?commands=0`), o Buddy mostra o texto e você escolhe a sessão (as sem tmux ficam apagadas; a última usada vem marcada) ou **Comando de voz** (`{"type":"command","text"}` → `command_result`).
- **Chacoalhar:** o Buddy fica tonto (olhos em espiral, balançando, estrelas em volta da cabeça) até a piada chegar.
- **Menu (toque no rosto):** botões grandes para Sessões, Ajustes, Piada e Pomodoro (tela própria com o tempo grande, iniciar/parar/pular). Volta ao rosto em 10 s sem toque.
- **Ajustes (em páginas, ‹ › e "1/3"):** *Piadas* (ligadas, faladas, intervalo 15/30/45/60/120 min), *Som e tela* (volume Mudo/Baixo/Médio/Alto; brilho Automático/Baixo/Médio/Alto, em que modo noite e bateria baixa ainda escurecem; visual; indicador de bateria), *Pomodoro* (foco + pausa: 15+5, 25+5 ou 50+10 min), *Avisos e clima* (temperatura, aviso de tarefa longa), *WiFi e hub* (no Buddy, "Configurar" abre o portal Buddy-setup). Salvas em `~/.config/claude-buddy/prefs.json`.
- Protocolo: Buddy → hub `{"type":"settings","values":{…}}` e `{"type":"joke_now"}`; hub → Buddy `{"type":"joke","text":"…","url"?}` e o estado traz `settings` e `weather`.

## Transcrição na GPU do desktop (opcional)

O hub manda o áudio primeiro para um worker na GPU do desktop Windows (`buddy_hub.worker`, faster-whisper `large-v3-turbo` em CUDA) e transcreve na própria CPU se o desktop estiver desligado, demorar mais de 1 s para responder ao `/health`, estiver com a GPU no limite (≥ 90% de uso ou menos de 300 MB de VRAM livre; os modelos ficam carregados, e uma transcrição usa ~1 s de GPU, então um jogo aberto não basta para desviar — a CPU do hub transcreve bem pior) ou falhar. O modelo local só carrega quando o fallback acontece.

```
F9 / Buddy ──áudio──▶ hub (Ubuntu) ──Tailscale──▶ worker (desktop, GPU) ──texto──▶ hub ──▶ digitado no Ubuntu
                         └── desktop indisponível: CPU do hub
```

### 1. Tailscale nas duas máquinas

- **Ubuntu:** `curl -fsSL https://tailscale.com/install.sh | sh && sudo tailscale up`
- **Desktop:** instale pelo site (tailscale.com/download) e entre na mesma conta.
- Confira no Ubuntu: `tailscale status` mostra o desktop pelo nome (MagicDNS) e `ping <nome-do-desktop>` responde.

### 2. Desktop Windows

1. Driver NVIDIA atualizado (o CUDA Toolkit **não** é necessário; o runtime vem pelo pip).
2. `winget install Python.Python.3.12 Git.Git`
3. Clone o repo (privado; o Git for Windows abre o login do GitHub no navegador): `git clone https://github.com/Michstumpf/ClaudeBuddy.git`
4. Num PowerShell **como administrador**, na pasta do repo:
   ```powershell
   powershell -ExecutionPolicy Bypass -File deploy\windows\install-worker.ps1
   ```
   O script cria o venv, instala as dependências (incluindo a voz XTTS-v2: PyTorch com CUDA + coqui-tts, ~3 GB; `-NoVoice` pula), pede o token do hub (`cat ~/.config/claude-buddy/token` no Ubuntu), testa a GPU (baixa ~1,6 GB na primeira vez), libera a porta 8766 no firewall **só para a faixa do Tailscale** e agenda o worker para subir no login, escondido. Log em `%LOCALAPPDATA%\ClaudeBuddy\worker.log`. Pode rodar de novo depois de um `git pull`.
5. **Para atualizar depois:** clique duas vezes em `deploy\windows\restart-worker.cmd`. Ele faz `git pull`, reinicia a tarefa e espera o worker responder (~1-2 min, por causa da voz). Se der "acesso negado", clique com o botão direito → "Executar como administrador". Se mudarem as dependências, rode o `install-worker.ps1` de novo.

### 3. Ubuntu: apontar o hub para o desktop

```bash
systemctl --user edit claude-buddy-hub      # adicione as duas linhas abaixo
#   [Service]
#   Environment=BUDDY_STT_REMOTE=http://<nome-do-desktop>:8766
systemctl --user restart claude-buddy-hub
curl -s http://<nome-do-desktop>:8766/health -H "X-Buddy-Token: $(cat ~/.config/claude-buddy/token)"
```

Cada transcrição registra no log do hub onde rodou: `on remote:cuda` (GPU) ou `on cpu` (fallback, com o motivo).

## Ditado no notebook Windows

O mesmo `ptt/buddy_ptt.py` roda no Windows (grava com `sounddevice`; bipes no lugar das notificações: um = ouvindo, dois = enviado) e manda o áudio ao hub pelo Tailscale. Pré-requisitos: Tailscale no notebook (mesma conta pessoal) e o hub escutando na tailnet (seção "Rede"). No notebook, na pasta do repo:

```powershell
powershell -ExecutionPolicy Bypass -File deploy\windows\install-ptt.ps1   # -Hub http://dell:8765 -Key f9
```

Cria `.venv-ptt`, pede o token do hub, testa a conexão e agenda o atalho para o login. Log em `%LOCALAPPDATA%\ClaudeBuddy\ptt.log`.

## Comandos de voz

Ditando pelo F9 (ou pelo Buddy), o hub reconhece estes pedidos e cuida deles em vez de digitar o texto na janela em foco (`hub/buddy_hub/intents.py`; nomes de sessão comparados sem acento, pontuação ou espaços, e um começo do nome basta):

| Diga | O que acontece |
|---|---|
| "Manda para a HIPAA: roda os testes" (também envia/pede/escreve…) | Entrega "roda os testes" na sessão HIPAA (precisa estar no tmux); a resposta dela volta falada. |
| "O que a DataHub está fazendo?" / "Como está a HIPAA?" / "Status do git-d6" | O Buddy responde falando o estado e um resumo da última resposta dela. |
| "Pode aprovar" / "Nega" | Decide o pedido de aprovação pendente — só se houver exatamente um e ele não for perigoso. Sem pedido pendente, a frase é digitada normalmente (pode ser uma resposta à sessão). |
| "Pomodoro" / "Para o pomodoro" | Liga/desliga o pomodoro. |
| "Boa noite" / "Bom dia" | Modo noite (e o texto também é digitado). |

## Comportamento das aprovações

- O hook `PermissionRequest` só espera o Buddy **se houver um Buddy conectado**. Sem Buddy, devolve na hora e o diálogo normal aparece.
- Com Buddy: espera até `BUDDY_APPROVAL_TIMEOUT` (padrão 20 s). Sem toque, cai para o diálogo normal (terminal / Remote Control).
- Comandos perigosos (`rm -rf`, `git push --force`, `reset --hard`, `sudo`, deploy…) aparecem marcados e **não podem ser aprovados por voz**, só por toque.
- Em modo `bypassPermissions` não há pedidos de permissão, então o Buddy só mostra status.
- O modo padrão do Claude Code agora é **auto mode**, que decide sozinho a maioria das permissões. Para aprovar pelo Buddy, use manual mode (shift+tab).

## Protocolo do dispositivo (WebSocket `/ws?token=…`)

Hub → Buddy: `{"type":"state","sessions":[…],"pending":[…],"devices":N,"event":{"kind":"done|attention|approval","session":"…"}}`

Buddy → hub:
- `{"type":"decision","id":"…","behavior":"allow|deny","via":"touch|voice"}`
- `{"type":"dictate","session_id":"…","text":"…"}`
- `{"type":"ping"}`
- `{"type":"night","on":bool}` (tela virada para baixo / levantada), `{"type":"pomodoro","action":"start|stop|skip"}`, `{"type":"settings","values":{…}}`, `{"type":"joke_now"}`, `{"type":"touch"}`
- `{"type":"battery","percent":0-100,"charging":bool}` (placas com bateria, a cada 30 s): o hub repassa no estado (`battery`) e avisa no Ubuntu ao cair para 15% e 5%.

Hub → Buddy também: `{"type":"speech","id":"…","session":"…","text":"…","url":"/api/speech/…"}` (resposta falada; o WAV pede `?token=`).

O firmware do ESP32 vai falar exatamente esse protocolo; o simulador é a referência.

## Roadmap

- [x] Fase 0–2: hub, hooks, aprovação, ditado via tmux, simulador
- [ ] Atalho de ditado no notebook Windows → hub
- [x] STT no hub (faster-whisper em CPU) + segurar F9 no Ubuntu
- [x] Worker de STT na GPU do desktop + fallback para a CPU do hub
- [ ] Firmware ESP32-C5 (LVGL + LovyanGFX), testado no Wokwi
- [ ] Carcaça impressa (Bambu A1)
- [x] Resposta falada a perguntas por voz (Piper local)
- [ ] Resumo falado com o Claude Haiku; voz mais natural na GPU (XTTS/Kokoro)
