# DeskHub Display v2.5 — PC Smart Display (ESP8266 + TFT 1.8")

Transforme um **ESP8266 (NodeMCU V3)** com telinha **1.8" TFT SPI 160×128 (ST7735)** em uma central completa de mesa para o seu PC: **Música (YouTube Music & Spotify Web)**, **Chamadas do Discord**, **Jogos (Steam + PC Games)**, **Notificações do Windows**, **Monitor de Hardware (CPU / RAM / GPU)** e **Tela de Descanso com Relógio 24h, Clima e Gato Pixel-Art Interativo**.

---

## Ordem de Prioridade Automática (Modo `AUTO`)

Quando o visor está no modo automático, ele alterna sozinho seguindo exatamente esta prioridade:

0. **Notificações Pop-up (~5s)** — Overlay temporário do Windows (Discord, Steam, WhatsApp, etc.) que volta suavemente para a tela anterior.
1. **Música (Prioridade 1)** — YouTube Music *(tema vermelho + mini-logo YTM)* ou Spotify Web *(tema verde + mini-logo Spotify)* com **6 modos visuais**:
   - `full`: Barra superior, tempo, capa `82×82`, música e artista
   - `spin`: Capa circular `Ø115 px` girando + anel circular de progresso
   - `vinyl`: Disco de vinil gráfico girando + anel + título/artista
   - `art`: Capa ampliada `104×104` + barra minimalista
   - `eq`: Título em destaque + equalizador animado de 16 bandas
   - `lyrics`: Letras sincronizadas linha a linha via LRCLIB
2. **Discord (Prioridade 2)** — Detecta chamadas de voz/câmera (Discord, PTB, Canary, Vesktop, Legcord) com emblema animado, ondas de voz, canal/servidor persistentes (mesmo minimizado na bandeja), cronômetro ao vivo e aviso discreto se houver jogo em segundo plano.
3. **Jogo (Prioridade 3)** — Detecta jogos da **Steam** (nome via manifesto local + capa oficial `82×82`) e **30+ jogos populares de PC** (Valorant, LoL, Minecraft, Fortnite, FiveM/GTA V, Roblox, Genshin, Rocket League, etc., extraindo automaticamente o ícone `.exe`) + tempo de sessão + temperatura e uso da GPU.
4. **Standby (Descanso)** — Relógio 24h (`HH:MM` branco + `SS` vermelho via NTP), dia da semana em inglês + dia (`SUN 13`), ícone colorido do tempo + temperatura automática por IP e **gato frajola pixel-art interativo** com 12 comportamentos.

---

## Troca de Tela e Atalhos Globais (PC Companion)

O **DeskHub Companion** roda silenciosamente na bandeja do Windows com trava de instância única (Mutex), `MOD_NOREPEAT` e debounce — **zero piscadas ou conflitos**:

| Atalho | Ação |
| :--- | :--- |
| **`Ctrl + Alt + T`** | **Trocar Tela** (cicla limpo entre as telas ativas, Monitor de PC e Relógio+Gato) |
| **`Ctrl + Alt + P`** | **Monitor de PC** (liga/desliga CPU, RAM, GPU e Temp GPU sem piscar) |
| **`Ctrl + Alt + C`** | Fazer carinho no gato |
| **`Ctrl + Alt + M`** | Chamar o gato (Miau) |
| **`Ctrl + Alt + B`** | Jogar bolinha para o gato |
| **Duplo clique na bandeja** | Trocar para a próxima tela |

---

## Pinagem (NodeMCU V3 + TFT 1.8" SPI ST7735)

| Tela TFT | NodeMCU V3 |
| :--- | :--- |
| `VCC` | `3V3` |
| `GND` | `GND` |
| `LED` | `3V3` |
| `SCK` | `D5` (GPIO14) |
| `SDA` (MOSI) | `D7` (GPIO13) |
| `CS` | `D8` (GPIO15) |
| `A0` / `DC` | `D2` (GPIO4) |
| `RESET` | `D1` (GPIO5) |

---

## Estrutura do Projeto

- `esp8266-firmware/ytm_esp_display/` — Firmware DeskHub v2.5 (`160 MHz`, ST7735, servidor HTTP local porta 80). Copie `secrets.example.h` para `secrets.h` e preencha seu Wi-Fi 2.4 GHz.
- `pc-companion/` — App de bandeja do Windows (`Iniciar_DeskHub.vbs` / `deskhub_companion.ps1` + `read_toasts.py` + `config.json`).
- `firefox-extension/` — Extensão Firefox (`DeskHub Display — YTM & Spotify v2.5.0`), compatível com AMO (`strict_min_version: 142.0`).

---

## Endpoints HTTP no ESP8266

| Endpoint | Método | Função |
| :--- | :--- | :--- |
| `/ping` | `GET` | Status do DeskHub (`version`, `ip`, `screen`, `view`) |
| `/view?mode=...` | `POST/GET` | Troca de tela (`auto`, `next`, `toggle_sys`, `sys`, `clock`, `music`, `discord`, `game`) |
| `/track` | `POST` | Atualiza música, modo visual e letra sincronizada |
| `/cover` | `POST` | Upload binário RGB565 (`82×82`) da capa da música ou jogo |
| `/activity` | `POST` | Estado simultâneo de Discord (voz/câmera) e Jogo (Steam/PC) |
| `/sysstats` | `POST` | Telemetria pura de CPU %, RAM %, GPU % e Temp GPU °C |
| `/notify` | `POST` | Pop-up temporário de notificação (~5s) |
| `/cat?action=...` | `POST/GET` | Comandos interativos para o gato (`pet`, `call`, `play`, `butterfly`, `spin`, `sleep`) |
