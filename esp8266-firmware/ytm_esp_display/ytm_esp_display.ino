/*
 * DeskHub Display v2.5 — PC Smart Display
 * ESP8266 (NodeMCU V3) + TFT 1.8" SPI 160x128 (ST7735) @ 160 MHz
 *
 * Prioridade automática (Modo AUTO):
 *   0. Overlay temporário (~5s): Notificações do PC (Discord, Steam, WhatsApp, Windows)
 *   1. Música (YouTube Music / Spotify Web — 6 modos visuais + letras sincronizadas)
 *   2. Discord (Em chamada de voz — canal, servidor, ondas animadas e cronômetro)
 *   3. Jogo (Steam com capa oficial ou jogos de PC com ícone + tempo + temp GPU)
 *   4. Standby (Relógio 24h + Dia EN + Clima automático + Gato pixel-art interativo)
 *   + Monitor de PC sob demanda (CPU / RAM / GPU / Temp GPU — zero flicker)
 */

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266mDNS.h>
#include <SPI.h>
#include <time.h>
#include <math.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <ArduinoJson.h>
#include "secrets.h"
#include "wifi_portal.h"

// ======================== Configuração da Tela ========================
#define TFT_CS           D8   // GPIO15
#define TFT_DC           D2   // GPIO4 (pino A0 na tela)
#define TFT_RST          D1   // GPIO5 (pino RESET na tela)
#define TFT_TAB_TYPE     INITR_BLACKTAB
#define DISPLAY_ROTATION 1    // 1 = Horizontal normal (160x128) | 3 = Invertido 180°

// ======================== Paleta (RGB565) ========================
constexpr uint16_t COL_BG       = 0x0000; // Preto puro
constexpr uint16_t COL_TEXT     = 0xFFFF; // Branco
constexpr uint16_t COL_MUTED    = 0xAD55; // Cinza claro
constexpr uint16_t COL_TIME     = 0x8C71; // Cinza médio
constexpr uint16_t COL_ACCENT   = 0xF949; // Vermelho YTM (#FF2E4C)
constexpr uint16_t COL_ACCENT2  = 0xFB8C; // Coral suave YTM
constexpr uint16_t COL_SPOTIFY  = 0x1EAC; // Verde Spotify (#1ED760)
constexpr uint16_t COL_SPOTIFY2 = 0x5F51; // Verde menta Spotify (#5CE88A)
constexpr uint16_t COL_DISCORD  = 0x5B3E; // Roxo Discord (#5865F2)
constexpr uint16_t COL_DISCORD2 = 0x9C9F; // Lavanda suave Discord
constexpr uint16_t COL_STEAM    = 0x1CB8; // Azul Steam / Gaming (#1B98E0)
constexpr uint16_t COL_CYAN     = 0x06FF; // Ciano DeskHub / PC Monitor
constexpr uint16_t COL_WHATSAPP = 0x268C; // Verde WhatsApp (#25D366)
constexpr uint16_t COL_BAR_BG   = 0x2965; // Trilha escura
constexpr uint16_t COL_FRAME    = 0x3186; // Moldura / divisória
constexpr uint16_t COL_SUN      = 0xFEA0; // Amarelo ouro
constexpr uint16_t COL_MOON     = 0xFFE8; // Amarelo suave lua
constexpr uint16_t COL_CLOUD    = 0xE71C; // Nuvem clara
constexpr uint16_t COL_CLOUD_DK = 0x9CF3; // Nuvem escura
constexpr uint16_t COL_RAIN     = 0x3DDF; // Azul chuva / ciano
constexpr uint16_t COL_BOLT     = 0xFFE0; // Raio amarelo
constexpr uint16_t COL_CAT_FUR  = 0x31AA; // Pelo escuro visível no preto
constexpr uint16_t COL_CAT_EAR  = 0x6B6D; // Cinza orelha
constexpr uint16_t COL_CAT_PINK = 0xFB56; // Rosa miau
constexpr uint16_t COL_FLOOR    = 0xDD4E; // Chão pontilhado bege

// ======================== Geometria Horizontal (160x128) ========================
constexpr int16_t SCREEN_W      = 160;
constexpr int16_t SCREEN_H      = 128;

// Modo "full" (82x82 centralizado)
constexpr int16_t TOP_BAR_H     = 4;
constexpr int16_t MAX_COVER_DIM = 82;
constexpr int16_t COVER_AREA_Y  = 7;
constexpr int16_t COVER_AREA_H  = 84;
constexpr int16_t TITLE_Y       = 97;
constexpr int16_t ARTIST_Y      = 112;
constexpr uint8_t FULL_MAX_CHARS = 25;

// Modos "spin" (115x115 + anel) e "vinyl" (vinil gráfico 82px + anel + música embaixo)
constexpr int16_t DISC_CX       = 80;
constexpr int16_t DISC_CY       = 64;
constexpr int16_t DISC_D        = 115; // Diâmetro exato 115 px (y = 6..120)
constexpr float   DISC_HALF     = (DISC_D - 1) * 0.5f; // 57.0
constexpr int16_t RING_R_IN     = 59;  // 1px de respiro preto entre capa e anel
constexpr int16_t RING_R_OUT    = 61;  // Anel de 3px (diâmetro 123px)
constexpr int16_t VINYL_CX      = 80;
constexpr int16_t VINYL_CY      = 47;
constexpr int16_t VINYL_R       = 40;  // Disco gráfico de 81 px (y = 7..87)
constexpr int16_t VINYL_RING_IN = 43;  // Anel de progresso (y = 2..92)
constexpr int16_t VINYL_RING_OUT = 45;
constexpr unsigned long SPIN_FRAME_MS = 72;
constexpr unsigned long VINYL_FRAME_MS = 55;
constexpr float   SPIN_STEP_RAD = 0.085f;

// Modo "art" (capa ampliada 104x104)
constexpr int16_t ART_DIM       = 104;

// Modo "eq" (16 bandas animadas)
constexpr uint8_t EQ_BANDS      = 16;
constexpr unsigned long EQ_FRAME_MS = 65;

// Timeouts e intervalos
constexpr unsigned long PLAYING_DISCONNECT_MS    = 25000;
constexpr unsigned long PAUSED_IDLE_MS           = 45000;
constexpr unsigned long PAUSED_YIELD_ACTIVITY_MS = 6000;  // Libera rápido p/ Discord ou Jogo ao pausar
constexpr unsigned long ACTIVITY_TIMEOUT_MS      = 35000;
constexpr unsigned long WEATHER_REFRESH_MS       = 900000;
constexpr unsigned long WEATHER_RETRY_MS         = 60000;

Adafruit_ST7735 tft(TFT_CS, TFT_DC, TFT_RST);
ESP8266WebServer server(80);

// ======================== Modos e Estado ========================
enum DisplayMode {
  MODE_FULL = 0,
  MODE_SPIN,
  MODE_VINYL,
  MODE_ART,
  MODE_EQ,
  MODE_LYRICS,
  MODE_SYS
};

struct TrackState {
  bool active = false;
  bool playing = false;
  bool isSpotify = false;
  String title = "";
  String artist = "";
  String lyricCurrent = "";
  String lyricNext = "";
  int position = 0;
  int duration = 0;
  String coverHash = "";
  int coverSize = MAX_COVER_DIM;
  DisplayMode mode = MODE_FULL;
};

struct DiscordState {
  bool active = false;
  String channel = "";
  String server = "";
  bool muted = false;
  bool deafened = false;
  bool camActive = false;
  int elapsed = 0;
  int memberCount = 0;
  String membersText = "";
  String avatarHash = "";
  int avatarW = 152;
  int avatarH = 38;
  unsigned long lastUpdateMs = 0;
  unsigned long lastTickMs = 0;
};

struct GameState {
  bool active = false;
  String title = "";
  String platform = "Steam";
  int elapsed = 0;
  int totalHours = 0;
  int achUnlocked = 0;
  int achTotal = 0;
  String coverHash = "";
  int coverSize = MAX_COVER_DIM;
  unsigned long lastUpdateMs = 0;
  unsigned long lastTickMs = 0;
};

struct VolumeHudState {
  bool active = false;
  uint8_t level = 50;
  bool muted = false;
  unsigned long startedMs = 0;
  int lastLevel = -1;
  bool lastMuted = false;
};

struct PomodoroState {
  bool running = false;
  bool isBreak = false;
  int totalSec = 25 * 60;
  int remSec = 25 * 60;
  unsigned long lastTickMs = 0;
  int lastRingDeg = -1;
};

struct NotifyState {
  bool active = false;
  String app = "windows"; // "discord" | "steam" | "whatsapp" | "windows"
  String appName = "PC";
  String title = "";
  String body = "";
  unsigned long startedMs = 0;
  unsigned long durationMs = 5500;
  int lastBarW = -1;
};

struct SysStatsState {
  bool valid = false;
  uint8_t cpu = 0;
  uint8_t ram = 0;
  uint8_t gpu = 0;
  int gpuTemp = 0;
  unsigned long lastUpdateMs = 0;
};

enum ActiveScreen {
  SCR_CLOCK = 0,
  SCR_MUSIC,
  SCR_DISCORD,
  SCR_GAME,
  SCR_SYS,
  SCR_POMODORO,
  SCR_VOLUME,
  SCR_NOTIFY
};

enum ViewOverride {
  VIEW_AUTO = 0,
  VIEW_SYS,
  VIEW_CLOCK,
  VIEW_MUSIC,
  VIEW_DISCORD,
  VIEW_GAME,
  VIEW_POMODORO
};

struct MiniGearState {
  bool btOn = false;
  bool prevBtOn = false;
  bool hasPrevBt = false;
  String btName = "Fone BT";
  int btBat = -1;
  bool micMuted = false;
};

TrackState track;
DiscordState discord;
GameState game;
VolumeHudState volHud;
PomodoroState pomo;
NotifyState notify;
SysStatsState sysStats;
MiniGearState gear;
ActiveScreen currentScreen = SCR_CLOCK;
ViewOverride viewOverride = VIEW_AUTO;
unsigned long lastViewChangeMs = 0;

// Flags de renderização diferida (toda escrita pesada na TFT ocorre só no loop!)
bool needModeReset     = false;
bool needHeaderRedraw  = false;
bool needTitleRedraw   = false;
bool needArtistRedraw  = false;
bool needCoverRedraw   = false;
bool needLyricsRedraw  = false;
bool needSpinFrame     = false;
bool needRingRedraw    = false;
bool needDiscordReset  = false;
bool needGameReset     = false;
bool needSysRedraw     = false;
bool needNotifyDraw    = false;
bool needPomoRedraw    = false;
bool needVolumeDraw    = false;
bool needGearBadgeDraw = false;

// Cache incremental (zero flicker) para Monitor PC e Discord Wave
int lastSysCpu = -1;
int lastSysRam = -1;
int lastSysGpu = -1;
int lastSysTemp = -999;
bool lastSysValid = false;
uint8_t lastSysDotMask = 0xFF;
int lastGameGpuTemp = -999;
int lastGameGpuPct = -1;
unsigned long lastDiscordWaveMs = 0;
uint8_t discordWavePhase = 0;
uint8_t discordBarPrev[10] = {0};

unsigned long lastHttpActivityMs = 0;
unsigned long pausedSinceMs = 0;
unsigned long lastTickMs = 0;

// Marquee
int titleScrollOffset = 0;
int artistScrollOffset = 0;
unsigned long lastScrollMs = 0;
unsigned long titlePauseUntilMs = 0;
unsigned long artistPauseUntilMs = 0;

// ======================== Buffer de Capa (Alinhado em 4 bytes!) ========================
alignas(4) uint16_t coverBuf[MAX_COVER_DIM * MAX_COVER_DIM]; // 82 * 82 * 2 = 13.448 bytes
bool hasCoverData = false;
int storedCoverW = 0;
int storedCoverH = 0;
String storedCoverHash = "";

// Spin / Vinyl
int8_t circleHalfW[DISC_D];
float spinAngleRad = 0.0f;
unsigned long lastSpinMs = 0;
int lastRingDeg = -1;

// Equalizador
uint8_t eqCur[EQ_BANDS];
uint8_t eqTarget[EQ_BANDS];
uint8_t eqPeak[EQ_BANDS];
unsigned long lastEqMs = 0;

// Streaming HTTP /cover
int uploadW = MAX_COVER_DIM;
int uploadH = MAX_COVER_DIM;
int uploadRow = 0;
int uploadCol = 0;
bool uploadHasHiByte = false;
uint8_t uploadHiByte = 0;
bool coverUploadActive = false;

// ======================== Relógio, Dia e Clima ========================
struct WeatherState {
  bool hasLocation = false;
  bool hasWeather = false;
  float lat = -23.55f;
  float lon = -46.63f;
  long utcOffsetSec = -10800; // Fallback UTC-3
  float tempC = 0.0f;
  int weatherCode = -1;
  bool isDay = true;
  unsigned long lastFetchMs = 0;
};

WeatherState weather;
String lastClockStr = "";
int lastClockSec = -1;
int lastRenderedMday = -1;
bool weatherDirty = true;

const char* const WEEKDAYS_EN[7] = { "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT" };

// ======================== Gato Pixel-Art Interativo (PROGMEM) ========================
constexpr int16_t CAT_GRID_W = 16;
constexpr int16_t CAT_GRID_H = 11;
constexpr int16_t CAT_SCALE  = 3;
constexpr int16_t CAT_W      = CAT_GRID_W * CAT_SCALE; // 48 px
constexpr int16_t CAT_H      = CAT_GRID_H * CAT_SCALE; // 33 px
constexpr int16_t FLOOR_Y    = 121;
constexpr int16_t CAT_BASE_Y = FLOOR_Y - CAT_H;         // y = 88..120
constexpr int16_t CAT_ZONE_Y = 66;                     // Blindagem do relógio/data/clima

const char SPR_SIT_1[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................",
  "................",
  "......##...#....",
  "......#g###g....",
  "..#..#######.#..",
  ".#....##y##y#...",
  ".#...#######.#..",
  ".#.....wwww.....",
  "..#...#wwww.....",
  "...####www#.....",
  "...####w###w...."
};

const char SPR_SIT_WAG[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................",
  "................",
  "......##...#....",
  "......#g###g....",
  ".#...#######.#..",
  ".#....##y##y#...",
  "..#..#######.#..",
  "..#....wwww.....",
  "..#...#wwww.....",
  "...####www#.....",
  "...####w###w...."
};

const char SPR_SIT_BLINK[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................",
  "................",
  "......##...#....",
  "......#g###g....",
  "..#..#######.#..",
  ".#....#######...",
  ".#...#######.#..",
  ".#.....wwww.....",
  "..#...#wwww.....",
  "...####www#.....",
  "...####w###w...."
};

const char SPR_MEOW[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................",
  "......##...#....",
  "..#...#g###g....",
  ".#...#######.#..",
  ".#....##y##y#...",
  ".#...####p##.#..",
  "..#....wwww.....",
  "..#...#wwww.....",
  "...####www#.....",
  "...####www#.....",
  "...####w###w...."
};

const char SPR_STAND[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................",
  "......##...#....",
  ".#....#g###g....",
  ".#...#######.#..",
  ".#....##y##y#...",
  "..#..#######.#..",
  "..#...#wwww.....",
  "...#####www#....",
  "...#########....",
  "...#.#...#.#....",
  "...w.w...w.w...."
};

const char SPR_WALK_1[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................",
  "......##...#....",
  "..#...#g###g....",
  ".#...#######.#..",
  ".#....##y##y#...",
  "..#..#######.#..",
  "..#...#wwww.....",
  "...#####www#....",
  "...#########....",
  "..#...#.#...#...",
  "..w...w.w...w..."
};

const char SPR_WALK_2[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................",
  "......##...#....",
  ".#....#g###g....",
  ".#...#######.#..",
  "..#...##y##y#...",
  "..#..#######.#..",
  "..#...#wwww.....",
  "...#####www#....",
  "...#########....",
  "....#.#..#.#....",
  "....w.w..w.w...."
};

const char SPR_FRONT[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................",
  "................",
  "....##....##....",
  "....#g####g#....",
  "...##########...",
  "....#y####y#....",
  "...##########...",
  ".....#wwww#.....",
  ".....#wwww#.....",
  ".....#w##w#.....",
  ".....ww##ww....."
};

const char SPR_BACK[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................",
  "................",
  "....##....##....",
  "....########....",
  "....########....",
  "....###..###....",
  "....###..###....",
  "....###..###....",
  "....###..###....",
  "....###..###....",
  "....w######w...."
};

const char SPR_SLEEP_1[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................",
  "................",
  "................",
  "................",
  "................",
  "........#..#....",
  ".......#g##g#...",
  "...##########...",
  "..###########...",
  ".####www#####...",
  "..###wwwwww##..."
};

const char SPR_SLEEP_2[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................",
  "................",
  "................",
  "................",
  "................",
  "................",
  "........#..#....",
  "...####g##g##...",
  "..###########...",
  ".####www#####...",
  "..###wwwwww##..."
};

const char SPR_PLAY_PAW[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................",
  "................",
  "......##...#....",
  ".#....#g###g....",
  ".#...#######.#..",
  "..#...##y##y#...",
  "..#..#######.#..",
  "..#....wwww..w..",
  "...#####www#w...",
  "...####www#.....",
  "...w##w###......"
};

const char SPR_STRETCH[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................",
  "..#.............",
  ".#..............",
  ".#..............",
  "..#.............",
  "..###...##..#...",
  "..####..#g##g...",
  "..#########.#...",
  "..###..#y#y##...",
  "..#.#...wwww....",
  "..w.w....wwww..."
};

const char SPR_GROOM_1[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................",
  "................",
  "......##...#....",
  "......#g###g....",
  "..#..#######.#..",
  ".#....#####w#...",
  ".#...####pww.#..",
  ".#.....wwww.....",
  "..#...#wwww.....",
  "...####www#.....",
  "...####w###w...."
};

const char SPR_GROOM_2[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................",
  "................",
  "......##...#....",
  "......#g###g....",
  "..#..#######.#..",
  ".#....##y##y#...",
  ".#...#####ww.#..",
  ".#.....wwww.....",
  "..#...#wwww.....",
  "...####www#.....",
  "...####w###w...."
};

const char SPR_JUMP[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "......##...#....",
  "......#g###g....",
  ".#...#######.#..",
  ".#....##y##y#...",
  "..#..#######.#..",
  "..#....wwww.....",
  "...#####www#....",
  "...#########....",
  "..#.#.....#.#...",
  "..w.w.....w.w...",
  "................"
};

enum CatAction {
  CAT_SIT = 0,
  CAT_STAND,
  CAT_WALK,
  CAT_MEOW,
  CAT_SPIN,
  CAT_PLAY,
  CAT_SLEEP,
  CAT_STRETCH,
  CAT_GROOM,
  CAT_JUMP,
  CAT_BUTTERFLY,
  CAT_PET
};

struct CatState {
  CatAction action = CAT_SIT;
  int16_t x = 56;
  int16_t yOffset = 0;
  int16_t prevX = 56;
  int16_t prevYOffset = 0;
  bool facingLeft = false;
  uint8_t step = 0;
  unsigned long lastFrameMs = 0;
  unsigned long actionEndMs = 0;
  int8_t walkDir = 1;
  int16_t ballX = 112;
  int16_t ballY = FLOOR_Y - 5;
  int8_t ballVx = 3;
  int8_t ballVy = -3;
  bool ballVisible = false;
  int16_t prevBallX = -10;
  int16_t prevBallY = -10;
};

CatState cat;

// ======================== Utilitários ========================
inline uint16_t themeAccent()  { return track.isSpotify ? COL_SPOTIFY  : COL_ACCENT;  }
inline uint16_t themeAccent2() { return track.isSpotify ? COL_SPOTIFY2 : COL_ACCENT2; }

void initCircleMask() {
  const float r2 = DISC_HALF * DISC_HALF;
  for (int i = 0; i < DISC_D; i++) {
    float dy = (float)i - DISC_HALF;
    float rem = r2 - dy * dy;
    circleHalfW[i] = (rem > 0.0f) ? (int8_t)floorf(sqrtf(rem)) : 0;
  }
}

DisplayMode parseDisplayMode(const char* modeStr) {
  if (!modeStr) return MODE_FULL;
  if (strcmp(modeStr, "spin") == 0)   return MODE_SPIN;
  if (strcmp(modeStr, "vinyl") == 0)  return MODE_VINYL;
  if (strcmp(modeStr, "art") == 0)    return MODE_ART;
  if (strcmp(modeStr, "eq") == 0)     return MODE_EQ;
  if (strcmp(modeStr, "lyrics") == 0) return MODE_LYRICS;
  if (strcmp(modeStr, "sys") == 0)    return MODE_SYS;
  return MODE_FULL;
}

String formatTime(int totalSeconds) {
  if (totalSeconds < 0) totalSeconds = 0;
  int mins = totalSeconds / 60;
  int secs = totalSeconds % 60;
  char buf[12];
  snprintf(buf, sizeof(buf), "%d:%02d", mins, secs);
  return String(buf);
}

void drawCenteredLine(const String& text, int scrollOffset, int16_t y, uint16_t color, uint8_t size = 1, uint8_t maxChars = FULL_MAX_CHARS) {
  int16_t charW = 6 * size;
  int16_t charH = 8 * size;
  tft.fillRect(0, y, SCREEN_W, charH + 1, COL_BG);
  tft.setTextSize(size);
  tft.setTextColor(color, COL_BG);

  if ((int)text.length() <= maxChars) {
    int16_t x = (SCREEN_W - (int)text.length() * charW) / 2;
    if (x < 4) x = 4;
    tft.setCursor(x, y);
    tft.print(text);
    return;
  }

  String looped = text + "   -   " + text;
  int cycle = text.length() + 7;
  int start = scrollOffset % cycle;
  String slice = looped.substring(start, start + maxChars);
  int16_t x = (SCREEN_W - maxChars * charW) / 2;
  if (x < 2) x = 2;
  tft.setCursor(x, y);
  tft.print(slice);
}

void drawWrappedCentered(const String& text, int16_t startY, int maxLines, uint8_t size, uint16_t color, int16_t boxHeight = 0) {
  int16_t charW = 6 * size;
  int16_t lineH = 8 * size + 3;
  int maxCols = (SCREEN_W - 8) / charW;
  if (maxCols < 6) maxCols = 6;

  String lines[6];
  int lineCount = 0;
  String remaining = text;
  remaining.trim();

  while (remaining.length() > 0 && lineCount < maxLines && lineCount < 6) {
    if ((int)remaining.length() <= maxCols) {
      lines[lineCount++] = remaining;
      break;
    }
    int cut = remaining.lastIndexOf(' ', maxCols);
    if (cut <= 0) cut = maxCols;
    lines[lineCount] = remaining.substring(0, cut);
    lines[lineCount].trim();
    lineCount++;
    remaining = remaining.substring(cut);
    remaining.trim();
  }

  if (lineCount == 0) return;

  int16_t totalH = (lineCount - 1) * lineH + (8 * size);
  int16_t y0 = startY;
  if (boxHeight > totalH) {
    y0 = startY + (boxHeight - totalH) / 2;
  }

  tft.setTextSize(size);
  tft.setTextColor(color, COL_BG);
  for (int i = 0; i < lineCount; i++) {
    int16_t tw = lines[i].length() * charW;
    int16_t x = (SCREEN_W - tw) / 2;
    if (x < 2) x = 2;
    tft.setCursor(x, y0 + i * lineH);
    tft.print(lines[i]);
  }
}

void drawTopProgressBar() {
  int fillW = 0;
  if (track.duration > 0) {
    fillW = (int)((long)track.position * SCREEN_W / track.duration);
    fillW = constrain(fillW, 0, SCREEN_W);
  }
  if (fillW > 0) tft.fillRect(0, 0, fillW, TOP_BAR_H, themeAccent());
  if (fillW < SCREEN_W) tft.fillRect(fillW, 0, SCREEN_W - fillW, TOP_BAR_H, COL_BAR_BG);
}

// Mini-logo gráfica do player ativo (YouTube Music ou Spotify)
void drawPlayerLogo(int16_t cx, int16_t cy, int16_t r = 6) {
  if (track.isSpotify) {
    // Logo Spotify: círculo verde + 3 ondas sonoras arqueadas em preto
    tft.fillCircle(cx, cy, r, COL_SPOTIFY);
    if (r >= 6) {
      // Onda superior (larga)
      tft.drawFastHLine(cx - 3, cy - 2, 7, COL_BG);
      tft.drawPixel(cx - 4, cy - 1, COL_BG);
      tft.drawPixel(cx + 4, cy - 1, COL_BG);
      // Onda do meio
      tft.drawFastHLine(cx - 2, cy, 5, COL_BG);
      tft.drawPixel(cx - 3, cy + 1, COL_BG);
      tft.drawPixel(cx + 3, cy + 1, COL_BG);
      // Onda inferior (curta)
      tft.drawFastHLine(cx - 2, cy + 2, 4, COL_BG);
      tft.drawPixel(cx + 2, cy + 3, COL_BG);
    } else {
      tft.drawFastHLine(cx - 2, cy - 2, 5, COL_BG);
      tft.drawPixel(cx - 3, cy - 1, COL_BG);
      tft.drawPixel(cx + 3, cy - 1, COL_BG);
      tft.drawFastHLine(cx - 2, cy, 4, COL_BG);
      tft.drawPixel(cx + 2, cy + 1, COL_BG);
      tft.drawFastHLine(cx - 1, cy + 2, 3, COL_BG);
    }
  } else {
    // Logo YouTube Music: círculo vermelho + anel branco sutil + triângulo play branco
    tft.fillCircle(cx, cy, r, COL_ACCENT);
    if (r >= 6) {
      tft.drawCircle(cx, cy, r - 2, COL_TEXT);
      tft.fillTriangle(cx - 1, cy - 2, cx - 1, cy + 2, cx + 2, cy, COL_TEXT);
    } else {
      tft.fillTriangle(cx - 1, cy - 2, cx - 1, cy + 2, cx + 2, cy, COL_TEXT);
    }
  }
}

// ======================== Modo 1: FULL (82x82 centralizado) ========================
void drawTopBarAndStatus() {
  drawTopProgressBar();

  tft.fillRect(0, 7, 36, 11, COL_BG);
  tft.setTextSize(1);
  tft.setTextColor(themeAccent(), COL_BG);
  tft.setCursor(4, 9);
  tft.print(formatTime(track.position));

  // Ícone sutil Pause/Play invertido (tocando -> || | pausado -> >)
  tft.fillRect(124, 7, 36, 11, COL_BG);
  if (track.playing) {
    tft.fillRect(146, 9, 2, 8, COL_MUTED);
    tft.fillRect(151, 9, 2, 8, COL_MUTED);
  } else {
    tft.fillTriangle(147, 9, 147, 17, 154, 13, themeAccent());
  }
}

inline bool hasMusicCoverReady() {
  return hasCoverData && storedCoverW > 0 && storedCoverH > 0 &&
    storedCoverW <= MAX_COVER_DIM && storedCoverH <= MAX_COVER_DIM &&
    !storedCoverHash.startsWith("steam_") && !storedCoverHash.startsWith("game_") && !storedCoverHash.startsWith("dc_");
}

inline bool hasDiscordAvatarsReady() {
  return hasCoverData && storedCoverW > 0 && storedCoverH > 0 &&
    discord.avatarHash.length() > 0 && storedCoverHash == discord.avatarHash;
}

void drawSquareCover() {
  tft.fillRect(37, COVER_AREA_Y, 86, COVER_AREA_H, COL_BG);

  if (hasMusicCoverReady()) {
    alignas(4) uint16_t rowCopy[MAX_COVER_DIM];
    int16_t cx = (SCREEN_W - storedCoverW) / 2;
    int16_t cy = COVER_AREA_Y + (COVER_AREA_H - storedCoverH) / 2;
    tft.drawRect(cx - 1, cy - 1, storedCoverW + 2, storedCoverH + 2, COL_FRAME);

    for (int row = 0; row < storedCoverH; row++) {
      memcpy(rowCopy, &coverBuf[row * storedCoverW], storedCoverW * sizeof(uint16_t));
      tft.drawRGBBitmap(cx, cy + row, rowCopy, storedCoverW, 1);
      if ((row & 15) == 15) yield();
    }
    return;
  }

  int16_t cx = (SCREEN_W - MAX_COVER_DIM) / 2;
  int16_t cy = COVER_AREA_Y + 1;
  tft.fillRect(cx, cy, MAX_COVER_DIM, MAX_COVER_DIM, 0x10A2);
  tft.drawRect(cx - 1, cy - 1, MAX_COVER_DIM + 2, MAX_COVER_DIM + 2, COL_FRAME);
  tft.fillCircle(SCREEN_W / 2, cy + MAX_COVER_DIM / 2, 14, themeAccent());
  tft.fillTriangle(SCREEN_W / 2 - 4, cy + MAX_COVER_DIM / 2 - 7,
                   SCREEN_W / 2 - 4, cy + MAX_COVER_DIM / 2 + 7,
                   SCREEN_W / 2 + 8, cy + MAX_COVER_DIM / 2, COL_TEXT);
}

void renderFullLayout() {
  tft.fillScreen(COL_BG);
  drawTopBarAndStatus();
  drawSquareCover();
  drawPlayerLogo(148, 82, 6);
  drawCenteredLine(track.title, titleScrollOffset, TITLE_Y, COL_TEXT);
  drawCenteredLine(track.artist, artistScrollOffset, ARTIST_Y, COL_MUTED);
}

// ======================== Modos 2 & 3: SPIN (115x115) e VINYL GRÁFICO ========================
void drawCircularRing(int16_t cx, int16_t cy, int16_t rIn, int16_t rOut, bool forceFull) {
  int targetDeg = 0;
  if (track.duration > 0) {
    targetDeg = (int)((long)track.position * 360 / track.duration);
    targetDeg = constrain(targetDeg, 0, 360);
  }
  if (!forceFull && targetDeg == lastRingDeg) {
    return;
  }

  int startDeg = forceFull ? 0 : min(lastRingDeg, targetDeg);
  int endDeg   = forceFull ? 360 : max(lastRingDeg, targetDeg);
  if (startDeg < 0) startDeg = 0;

  const uint16_t ringCol = themeAccent();
  for (int deg = startDeg; deg < endDeg; deg++) {
    uint16_t col = (deg < targetDeg) ? ringCol : COL_BAR_BG;
    float rad = (deg - 90) * 0.0174532925f;
    float cs = cosf(rad);
    float sn = sinf(rad);
    for (int r = rIn; r <= rOut; r++) {
      int16_t px = cx + (int16_t)roundf(cs * r);
      int16_t py = cy + (int16_t)roundf(sn * r);
      if (px >= 0 && px < SCREEN_W && py >= 0 && py < SCREEN_H) {
        tft.drawPixel(px, py, col);
      }
    }
    if ((deg & 31) == 31) yield();
  }

  lastRingDeg = targetDeg;
}

void renderSpinFrame() {
  if (!hasMusicCoverReady()) {
    return;
  }

  alignas(4) uint16_t spinRow[DISC_D + 4];
  const float scale = (storedCoverW * 0.5f) / DISC_HALF;
  const int32_t cosFixed = (int32_t)(cosf(spinAngleRad) * scale * 1024.0f);
  const int32_t sinFixed = (int32_t)(sinf(spinAngleRad) * scale * 1024.0f);
  const int32_t srcCenterX = ((int32_t)storedCoverW << 9);
  const int32_t srcCenterY = ((int32_t)storedCoverH << 9);
  const int16_t topY = DISC_CY - (DISC_D / 2);

  for (int ry = 0; ry < DISC_D; ry++) {
    int hw = circleHalfW[ry];
    if (hw <= 0) continue;

    int dy = (int)roundf((float)ry - DISC_HALF);
    int spanW = (hw * 2) + 1;
    if (spanW > DISC_D) spanW = DISC_D;

    int32_t u = srcCenterX + (-hw) * cosFixed - dy * sinFixed;
    int32_t v = srcCenterY + (-hw) * sinFixed + dy * cosFixed;

    for (int k = 0; k < spanW; k++) {
      int sx = u >> 10;
      int sy = v >> 10;
      if ((unsigned)sx < (unsigned)storedCoverW && (unsigned)sy < (unsigned)storedCoverH) {
        spinRow[k] = coverBuf[sy * storedCoverW + sx];
      } else {
        spinRow[k] = COL_BG;
      }
      u += cosFixed;
      v += sinFixed;
    }

    tft.drawRGBBitmap(DISC_CX - hw, topY + ry, spinRow, spanW, 1);
    if ((ry & 7) == 7) yield();
  }
}

// Vinil puramente gráfico girando suave + nome da música e cantor embaixo!
void renderGraphicVinylFrame() {
  constexpr int16_t d = VINYL_R * 2 + 1; // 81 px
  alignas(4) uint16_t vRow[d + 2];

  const int32_t cs = (int32_t)(cosf(spinAngleRad) * 256.0f);
  const int32_t sn = (int32_t)(sinf(spinAngleRad) * 256.0f);
  const int32_t r2Max = (int32_t)VINYL_R * VINYL_R;

  constexpr uint16_t COL_VINYL_BASE   = 0x10A2; // Preto-grafite do disco
  constexpr uint16_t COL_VINYL_GROOVE = 0x2945; // Sulcos cinza sutis
  constexpr uint16_t COL_VINYL_SHINE  = 0x5AEB; // Brilho reflexivo girando
  constexpr uint16_t COL_VINYL_RIM    = 0x4228; // Borda externa do LP

  for (int dy = -VINYL_R; dy <= VINYL_R; dy++) {
    int32_t dy2 = (int32_t)dy * dy;
    int hw = (int)floorf(sqrtf((float)(r2Max - dy2)));
    if (hw <= 0) continue;

    int spanW = (hw * 2) + 1;
    for (int k = 0; k < spanW; k++) {
      int dx = k - hw;
      int32_t dist2 = (int32_t)dx * dx + dy2;
      uint16_t pix = COL_VINYL_BASE;

      if (dist2 <= 16) {
        // Furo central (r <= 4)
        pix = COL_BG;
      } else if (dist2 <= 28) {
        // Borda metálica do furo
        pix = COL_MUTED;
      } else if (dist2 <= 196) {
        // Selo central na cor do player (vermelho YTM / verde Spotify) com marcador branco!
        int32_t rx = (dx * cs + dy * sn) >> 8;
        int32_t ry = (-dx * sn + dy * cs) >> 8;
        if (rx > 4 && abs(ry) <= 1) {
          pix = COL_TEXT;
        } else if (dist2 >= 165) {
          pix = themeAccent2();
        } else {
          pix = themeAccent();
        }
      } else if (dist2 >= 1480) {
        // Borda externa do disco
        pix = COL_VINYL_RIM;
      } else {
        // Área dos sulcos do LP com reflexo diagonal giratório
        int32_t rx = (dx * cs + dy * sn) >> 8;
        int32_t ry = (-dx * sn + dy * cs) >> 8;
        bool inSheen = (abs(rx - ry) <= 5) && ((rx > 8 && ry > 8) || (rx < -8 && ry < -8));
        bool inGroove =
          (dist2 >= 1190 && dist2 <= 1255) ||
          (dist2 >= 870  && dist2 <= 930)  ||
          (dist2 >= 590  && dist2 <= 645)  ||
          (dist2 >= 360  && dist2 <= 405);

        if (inSheen) pix = COL_VINYL_SHINE;
        else if (inGroove) pix = COL_VINYL_GROOVE;
      }

      vRow[k] = pix;
    }

    tft.drawRGBBitmap(VINYL_CX - hw, VINYL_CY + dy, vRow, spanW, 1);
    if ((dy & 15) == 15) yield();
  }
}

void renderVinylLayout() {
  tft.fillScreen(COL_BG);
  lastRingDeg = -1;
  drawCircularRing(VINYL_CX, VINYL_CY, VINYL_RING_IN, VINYL_RING_OUT, true);
  renderGraphicVinylFrame();
  drawPlayerLogo(12, 12, 6);
  drawCenteredLine(track.title, titleScrollOffset, 98, COL_TEXT, 1, 25);
  drawCenteredLine(track.artist, artistScrollOffset, 113, COL_MUTED, 1, 25);
}

// ======================== Modo 4: ART (Capa Grande 104x104 + Barra Minimalista) ========================
void drawArtProgressBar() {
  int16_t bx = 12;
  int16_t bw = SCREEN_W - 24;
  int fillW = 0;
  if (track.duration > 0) {
    fillW = (int)((long)track.position * bw / track.duration);
    fillW = constrain(fillW, 0, bw);
  }
  if (fillW > 0) tft.fillRect(bx, 122, fillW, 3, themeAccent());
  if (fillW < bw) tft.fillRect(bx + fillW, 122, bw - fillW, 3, COL_BAR_BG);
}

void drawLargeArtCover() {
  int16_t ax = (SCREEN_W - ART_DIM) / 2; // x = 28
  int16_t ay = 3;

  if (!hasMusicCoverReady()) {
    tft.fillRect(ax, ay, ART_DIM, ART_DIM, 0x10A2);
    tft.drawRect(ax - 1, ay - 1, ART_DIM + 2, ART_DIM + 2, COL_FRAME);
    return;
  }

  tft.drawRect(ax - 1, ay - 1, ART_DIM + 2, ART_DIM + 2, COL_FRAME);
  alignas(4) uint16_t artRow[ART_DIM];

  for (int dy = 0; dy < ART_DIM; dy++) {
    int sy = (dy * storedCoverH) / ART_DIM;
    const uint16_t* srcLine = &coverBuf[sy * storedCoverW];
    for (int dx = 0; dx < ART_DIM; dx++) {
      int sx = (dx * storedCoverW) / ART_DIM;
      artRow[dx] = srcLine[sx];
    }
    tft.drawRGBBitmap(ax, ay + dy, artRow, ART_DIM, 1);
    if ((dy & 15) == 15) yield();
  }
}

void renderArtLayout() {
  tft.fillScreen(COL_BG);
  drawLargeArtCover();
  drawPlayerLogo(13, 13, 6);
  drawCenteredLine(track.title, titleScrollOffset, 110, COL_TEXT, 1, 25);
  drawArtProgressBar();
}

// ======================== Modo 5: EQ (Texto em Destaque + Equalizador 16 Bandas) ========================
void drawEqFooter() {
  int16_t bx = 8;
  int16_t bw = SCREEN_W - 16;
  int fillW = 0;
  if (track.duration > 0) {
    fillW = (int)((long)track.position * bw / track.duration);
    fillW = constrain(fillW, 0, bw);
  }
  if (fillW > 0) tft.fillRect(bx, 112, fillW, 3, themeAccent());
  if (fillW < bw) tft.fillRect(bx + fillW, 112, bw - fillW, 3, COL_BAR_BG);

  tft.fillRect(0, 116, SCREEN_W, 12, COL_BG);
  tft.setTextSize(1);
  tft.setTextColor(themeAccent(), COL_BG);
  tft.setCursor(8, 118);
  tft.print(formatTime(track.position));

  drawPlayerLogo(SCREEN_W / 2, 121, 5);

  String durStr = formatTime(track.duration);
  tft.setTextColor(COL_TIME, COL_BG);
  tft.setCursor(SCREEN_W - 8 - durStr.length() * 6, 118);
  tft.print(durStr);
}

void renderEqLayout() {
  tft.fillScreen(COL_BG);
  drawCenteredLine(track.title, titleScrollOffset, 8, COL_TEXT, 2, 12);
  drawCenteredLine(track.artist, artistScrollOffset, 30, COL_MUTED, 1, 25);
  for (uint8_t i = 0; i < EQ_BANDS; i++) {
    eqCur[i] = 2;
    eqTarget[i] = track.playing ? random(10, 48) : 2;
    eqPeak[i] = 2;
  }
  drawEqFooter();
}

void updateEqAnimation() {
  unsigned long now = millis();
  if (now - lastEqMs < EQ_FRAME_MS) return;
  lastEqMs = now;

  constexpr int16_t eqBaseY = 104;
  constexpr int16_t eqMaxH  = 54;
  constexpr int16_t barW    = 7;
  constexpr int16_t gap     = 2;
  constexpr int16_t startX  = 9; // 16 * 9 - 2 = 142 px -> centralizado!

  for (uint8_t i = 0; i < EQ_BANDS; i++) {
    if (track.playing) {
      if (abs((int)eqCur[i] - (int)eqTarget[i]) <= 5) {
        // Perfil mais alto no centro/graves como um espectro real
        int boost = (i < 10) ? 10 : 0;
        eqTarget[i] = constrain(random(6, 44) + boost, 4, eqMaxH);
      }
      if (eqCur[i] < eqTarget[i]) eqCur[i] = min((int)eqTarget[i], (int)eqCur[i] + 6);
      else eqCur[i] = max((int)eqTarget[i], (int)eqCur[i] - 4);
    } else {
      if (eqCur[i] > 2) eqCur[i] -= 2;
    }

    if (eqCur[i] >= eqPeak[i]) eqPeak[i] = eqCur[i];
    else if (eqPeak[i] > 2) eqPeak[i]--;

    int16_t x = startX + i * (barW + gap);
    int16_t topY = eqBaseY - eqCur[i];

    // Limpa acima da barra
    tft.fillRect(x, eqBaseY - eqMaxH - 2, barW, eqMaxH - eqCur[i] + 2, COL_BG);

    // Barra segmentada com gradiente na cor do player (vermelho YTM ou verde Spotify)
    const uint16_t eqLow = themeAccent();
    const uint16_t eqMid = themeAccent2();
    const uint16_t eqTop = track.isSpotify ? COL_TEXT : COL_SUN;
    for (int16_t y = eqBaseY - 2; y >= topY; y -= 4) {
      int hFromBase = eqBaseY - y;
      uint16_t segCol = (hFromBase > 38) ? eqTop : ((hFromBase > 22) ? eqMid : eqLow);
      tft.fillRect(x, y - 2, barW, 3, segCol);
    }

    // Tracinho de pico branco flutuando
    if (eqPeak[i] > eqCur[i] + 2) {
      tft.fillRect(x, eqBaseY - eqPeak[i] - 2, barW, 2, COL_TEXT);
    }
  }
}

// ======================== Modo 6: LYRICS (Fonte Média/Pequena Padrão, Sem Cortes e Sem Flicker) ========================
void drawLyricsHeader(bool drawTitle) {
  drawTopProgressBar();
  if (drawTitle) {
    tft.fillRect(0, 5, 116, 14, COL_BG);
    drawPlayerLogo(9, 11, 5);
    tft.setTextSize(1);
    tft.setTextColor(COL_TIME, COL_BG);
    String shortTitle = track.title;
    if (shortTitle.length() > 15) shortTitle = shortTitle.substring(0, 14) + ".";
    tft.setCursor(18, 8);
    tft.print(shortTitle);
    tft.drawFastHLine(5, 19, SCREEN_W - 10, COL_FRAME);
  }

  String posStr = formatTime(track.position);
  tft.fillRect(114, 6, 46, 11, COL_BG);
  tft.setTextSize(1);
  tft.setTextColor(themeAccent(), COL_BG);
  tft.setCursor(SCREEN_W - 5 - posStr.length() * 6, 8);
  tft.print(posStr);
}

void drawLyricsBodyOnly() {
  // Limpa apenas o corpo abaixo do cabeçalho -> transição fluida sem piscar a tela inteira!
  tft.fillRect(0, 21, SCREEN_W, SCREEN_H - 21, COL_BG);

  if (track.lyricCurrent.length() > 0) {
    // Fonte padrão uniforme (size 1 = 25 chars/linha, até 5 linhas -> não corta nenhum texto!)
    drawWrappedCentered(track.lyricCurrent, 24, 5, 1, COL_TEXT, 62);

    // Tracinho sutil separando frase atual da próxima
    tft.drawFastHLine(68, 90, 24, COL_FRAME);

    if (track.lyricNext.length() > 0) {
      drawWrappedCentered(track.lyricNext, 94, 3, 1, COL_MUTED, 32);
    }
  } else {
    // Fallback limpo quando a música não tem letra sincronizada
    uint8_t titleSz = (track.title.length() <= 24) ? 2 : 1;
    drawWrappedCentered(track.title, 26, 4, titleSz, COL_TEXT, 56);
    tft.drawFastHLine(66, 88, 28, themeAccent());
    drawWrappedCentered(track.artist, 94, 3, 1, COL_MUTED, 30);
  }
}

void renderLyricsLayout() {
  tft.fillScreen(COL_BG);
  drawLyricsHeader(true);
  drawLyricsBodyOnly();
}

// ======================== Logos de Apps (Discord / Steam / Gamepad / WhatsApp / PC) ========================
uint16_t colorForApp(const String& app) {
  if (app == "discord")  return COL_DISCORD;
  if (app == "steam")    return COL_STEAM;
  if (app == "game")     return COL_STEAM;
  if (app == "whatsapp") return COL_WHATSAPP;
  if (app == "bt")       return 0x1DDF;
  if (app == "pc")       return COL_CYAN;
  return COL_TEXT;
}

void drawAppLogo(const String& app, int16_t cx, int16_t cy, int16_t r = 6) {
  if (app == "discord") {
    tft.fillCircle(cx, cy, r, COL_DISCORD);
    // Silhueta minimalista do Clyde / fone Discord em branco
    tft.fillRoundRect(cx - 3, cy - 2, 7, 5, 2, COL_TEXT);
    tft.drawPixel(cx - 2, cy, COL_DISCORD);
    tft.drawPixel(cx + 2, cy, COL_DISCORD);
  } else if (app == "steam") {
    tft.fillCircle(cx, cy, r, COL_STEAM);
    // Braço mecânico clássico da Steam
    tft.drawCircle(cx + 2, cy - 1, 2, COL_TEXT);
    tft.drawLine(cx - 3, cy + 2, cx + 1, cy - 1, COL_TEXT);
    tft.fillCircle(cx - 2, cy + 2, 1, COL_TEXT);
  } else if (app == "game") {
    tft.fillCircle(cx, cy, r, COL_STEAM);
    // Mini controle (gamepad) branco
    tft.fillRoundRect(cx - 4, cy - 2, 9, 5, 2, COL_TEXT);
    tft.drawPixel(cx - 2, cy, COL_STEAM);
    tft.drawPixel(cx + 2, cy - 1, COL_STEAM);
    tft.drawPixel(cx + 3, cy + 1, COL_STEAM);
  } else if (app == "bt") {
    tft.fillCircle(cx, cy, r, 0x1DDF);
    tft.drawCircle(cx, cy, r - 2, COL_TEXT);
    tft.fillRect(cx - r + 1, cy + 1, (r - 1) * 2, r - 1, 0x1DDF);
    tft.fillRect(cx - (r - 2), cy - 1, 2, 4, COL_TEXT);
    tft.fillRect(cx + (r - 3), cy - 1, 2, 4, COL_TEXT);
  } else if (app == "whatsapp") {
    tft.fillCircle(cx, cy, r, COL_WHATSAPP);
    tft.drawCircle(cx, cy, r - 2, COL_TEXT);
    tft.drawLine(cx - 1, cy - 1, cx + 1, cy + 1, COL_TEXT);
  } else if (app == "pc") {
    tft.fillCircle(cx, cy, r, COL_CYAN);
    tft.drawRect(cx - 4, cy - 3, 9, 6, COL_BG);
    tft.fillRect(cx - 3, cy - 2, 7, 4, COL_TEXT);
    tft.drawFastHLine(cx - 2, cy + 4, 5, COL_BG);
  } else {
    tft.fillCircle(cx, cy, r, COL_FRAME);
    tft.fillCircle(cx, cy - 1, 2, COL_TEXT);
    tft.drawFastHLine(cx - 2, cy + 2, 5, COL_TEXT);
  }
}

// ======================== Overlay: Notificação Pop-up Limpa (~5s) ========================
void updateNotifyCountdownBar() {
  unsigned long elapsed = millis() - notify.startedMs;
  int remW = 0;
  if (elapsed < notify.durationMs) {
    remW = (int)((long)(notify.durationMs - elapsed) * SCREEN_W / notify.durationMs);
    remW = constrain(remW, 0, SCREEN_W);
  }
  if (remW == notify.lastBarW) return;
  uint16_t accent = colorForApp(notify.app);
  if (remW > 0) tft.fillRect(0, 124, remW, 4, accent);
  if (remW < SCREEN_W) tft.fillRect(remW, 124, SCREEN_W - remW, 4, COL_BAR_BG);
  notify.lastBarW = remW;
}

void renderNotifyOverlay() {
  uint16_t accent = colorForApp(notify.app);
  tft.fillScreen(COL_BG);

  // Faixa superior na cor do app + mini-logo + nome do app
  tft.fillRect(0, 0, SCREEN_W, 3, accent);
  drawAppLogo(notify.app, 11, 13, 6);

  tft.setTextSize(1);
  tft.setTextColor(accent, COL_BG);
  String appLabel = notify.appName.length() > 0 ? notify.appName : String("Notificacao");
  if (appLabel.length() > 20) appLabel = appLabel.substring(0, 20);
  tft.setCursor(22, 10);
  tft.print(appLabel);

  tft.drawFastHLine(5, 23, SCREEN_W - 10, COL_FRAME);

  // Remetente / Título em branco + corpo da mensagem em cinza claro
  if (notify.title.length() > 0) {
    drawWrappedCentered(notify.title, 28, 2, 1, COL_TEXT, 22);
    if (notify.body.length() > 0) {
      drawWrappedCentered(notify.body, 56, 5, 1, COL_MUTED, 60);
    }
  } else if (notify.body.length() > 0) {
    drawWrappedCentered(notify.body, 32, 6, 1, COL_TEXT, 82);
  }

  notify.lastBarW = -1;
  updateNotifyCountdownBar();
}

// ======================== Utilitário de Duração ========================
String formatDurationLong(int secs) {
  if (secs < 0) secs = 0;
  int h = secs / 3600;
  int m = (secs % 3600) / 60;
  int s = secs % 60;
  char buf[16];
  if (h > 0) snprintf(buf, sizeof(buf), "%dh%02d", h, m);
  else snprintf(buf, sizeof(buf), "%d:%02d", m, s);
  return String(buf);
}

// ======================== Tela Prioridade 2: Discord Call v2.5.1 (Mic/Fone + Avatares Reais!) ========================
void drawMicIconMini(int16_t x, int16_t y, bool muted) {
  uint16_t col = muted ? COL_ACCENT : COL_SPOTIFY;
  tft.fillRect(x - 1, y - 1, 12, 13, COL_BG);
  // Capsula do microfone
  tft.fillRoundRect(x + 3, y, 4, 6, 2, col);
  // Base em U + haste
  tft.drawFastHLine(x + 2, y + 7, 6, col);
  tft.drawPixel(x + 1, y + 5, col); tft.drawPixel(x + 1, y + 6, col);
  tft.drawPixel(x + 8, y + 5, col); tft.drawPixel(x + 8, y + 6, col);
  tft.drawFastVLine(x + 5, y + 8, 2, col);
  tft.drawFastHLine(x + 3, y + 10, 5, col);
  if (muted) {
    tft.drawLine(x, y + 10, x + 9, y, COL_ACCENT);
    tft.drawLine(x + 1, y + 10, x + 10, y, COL_TEXT);
  }
}

void drawHeadphoneIconMini(int16_t x, int16_t y, bool deafened) {
  uint16_t col = deafened ? COL_ACCENT : COL_SPOTIFY;
  tft.fillRect(x - 1, y - 1, 14, 13, COL_BG);
  // Arco superior do fone
  tft.drawFastHLine(x + 3, y, 6, col);
  tft.drawPixel(x + 2, y + 1, col); tft.drawPixel(x + 9, y + 1, col);
  tft.drawFastVLine(x + 1, y + 2, 4, col);
  tft.drawFastVLine(x + 10, y + 2, 4, col);
  // Conchas esquerda e direita
  tft.fillRect(x + 1, y + 5, 3, 5, col);
  tft.fillRect(x + 8, y + 5, 3, 5, col);
  if (deafened) {
    tft.drawLine(x, y + 10, x + 11, y, COL_ACCENT);
    tft.drawLine(x + 1, y + 10, x + 12, y, COL_TEXT);
  }
}

void drawDiscordAvatarStrip() {
  tft.fillRect(0, 52, SCREEN_W, 44, COL_BG);
  if (hasDiscordAvatarsReady()) {
    int16_t drawW = min(storedCoverW, (int)SCREEN_W);
    int16_t drawH = min(storedCoverH, 42);
    int16_t x0 = (SCREEN_W - drawW) / 2;
    int16_t y0 = 54 + (40 - drawH) / 2;
    alignas(4) uint16_t rowCopy[SCREEN_W];
    for (int row = 0; row < drawH; row++) {
      memcpy(rowCopy, &coverBuf[row * storedCoverW], drawW * sizeof(uint16_t));
      tft.drawRGBBitmap(x0, y0 + row, rowCopy, drawW, 1);
      if ((row & 15) == 15) yield();
    }
    return;
  }

  // Fallback limpo (enquanto avatares carregam ou se RPC ainda nao foi configurado): Emblema + ondas
  tft.drawCircle(SCREEN_W / 2, 74, 18, COL_FRAME);
  tft.fillCircle(SCREEN_W / 2, 74, 16, COL_DISCORD);
  tft.fillRoundRect(SCREEN_W / 2 - 8, 68, 16, 11, 3, COL_TEXT);
  tft.fillCircle(SCREEN_W / 2 - 3, 74, 2, COL_DISCORD);
  tft.fillCircle(SCREEN_W / 2 + 3, 74, 2, COL_DISCORD);
}

void drawDiscordTimerOnly() {
  String tStr = formatDurationLong(discord.elapsed);
  char padded[10];
  snprintf(padded, sizeof(padded), "%6s", tStr.c_str());
  tft.setTextSize(1);
  tft.setTextColor(COL_SPOTIFY, COL_BG);
  tft.setCursor(SCREEN_W - 6 - 36, 9);
  tft.print(padded);

  bool pulse = (discord.elapsed & 1) == 0;
  tft.fillCircle(SCREEN_W - 48, 12, 3, pulse ? COL_SPOTIFY : 0x13A4);
}

void updateDiscordVoiceWave(bool force) {
  if (hasDiscordAvatarsReady()) return; // Quando avatares reais estao visiveis, nao sobrescreve a faixa!
  unsigned long now = millis();
  if (!force && (now - lastDiscordWaveMs < 115)) return;
  lastDiscordWaveMs = now;
  discordWavePhase++;

  static const uint8_t pattern[8][5] = {
    { 4, 10, 18, 12,  6 }, { 7, 15, 11, 18,  8 }, { 5,  9, 16, 10,  4 }, { 9, 18, 13, 15,  7 },
    { 6, 12, 20, 14,  5 }, { 8, 14, 10, 17,  9 }, { 4, 11, 15,  9,  6 }, { 7, 16, 19, 11,  5 }
  };
  constexpr int16_t centerY = 74;
  constexpr int16_t maxHalf = 13;
  for (int i = 0; i < 5; i++) {
    uint8_t hL = min((uint8_t)(pattern[(discordWavePhase + i) & 7][i] / 2 + 2), (uint8_t)maxHalf);
    uint8_t hR = min((uint8_t)(pattern[(discordWavePhase + 3 + (4 - i)) & 7][4 - i] / 2 + 2), (uint8_t)maxHalf);
    int16_t xL = 14 + i * 8;
    int16_t xR = 110 + i * 8;
    uint16_t colL = (i >= 3) ? COL_SPOTIFY : COL_DISCORD2;
    uint16_t colR = (i <= 1) ? COL_SPOTIFY : COL_DISCORD2;

    if (force || hL != discordBarPrev[i]) {
      if (discordBarPrev[i] > hL) {
        int diff = discordBarPrev[i] - hL;
        tft.fillRect(xL, centerY - discordBarPrev[i], 4, diff, COL_BG);
        tft.fillRect(xL, centerY + hL, 4, diff, COL_BG);
      }
      tft.fillRect(xL, centerY - hL, 4, hL * 2, colL);
      discordBarPrev[i] = hL;
    }
    if (force || hR != discordBarPrev[5 + i]) {
      if (discordBarPrev[5 + i] > hR) {
        int diff = discordBarPrev[5 + i] - hR;
        tft.fillRect(xR, centerY - discordBarPrev[5 + i], 4, diff, COL_BG);
        tft.fillRect(xR, centerY + hR, 4, diff, COL_BG);
      }
      tft.fillRect(xR, centerY - hR, 4, hR * 2, colR);
      discordBarPrev[5 + i] = hR;
    }
  }
}

void drawDiscordFooterHint() {
  tft.fillRect(0, 99, SCREEN_W, 28, COL_BG);

  // Linha 1: quem esta falando ou participantes na call
  if (discord.membersText.length() > 0) {
    bool isSpeaking = discord.membersText.startsWith("Falando:");
    drawCenteredLine(discord.membersText, 0, 100, isSpeaking ? COL_SPOTIFY : COL_MUTED, 1, FULL_MAX_CHARS);
  }

  // Linha 2: aviso de jogo em segundo plano OU status de audio
  if (game.active && game.title.length() > 0) {
    String gLine = "JOGO: " + game.title;
    if (gLine.length() > 24) gLine = gLine.substring(0, 23) + ".";
    int16_t x = max(4, (SCREEN_W - (int)gLine.length() * 6 - 8) / 2);
    tft.fillCircle(x + 2, 117, 2, COL_STEAM);
    tft.setTextSize(1); tft.setTextColor(COL_STEAM, COL_BG);
    tft.setCursor(x + 7, 114); tft.print(gLine);
  } else {
    String st = discord.deafened ? "FONE DESATIVADO" : (discord.muted ? "MIC MUTADO" : (discord.camActive ? "VOZ + CAMERA" : "AUDIO ATIVO"));
    uint16_t stCol = (discord.muted || discord.deafened) ? COL_ACCENT : COL_TIME;
    drawCenteredLine(st, 0, 114, stCol, 1, FULL_MAX_CHARS);
  }
}

void renderDiscordScreen() {
  tft.fillScreen(COL_BG);
  memset(discordBarPrev, 0, sizeof(discordBarPrev));

  // Faixa superior roxa Discord (fica vermelha se fone/mic mutado!)
  tft.fillRect(0, 0, SCREEN_W, TOP_BAR_H, (discord.deafened || discord.muted) ? COL_ACCENT : COL_DISCORD);

  // Cabecalho: Icone Mic + Icone Fone + Contador de pessoas + Timer
  drawMicIconMini(7, 8, discord.muted);
  drawHeadphoneIconMini(25, 8, discord.deafened);
  if (discord.memberCount > 0) {
    char cBuf[10];
    snprintf(cBuf, sizeof(cBuf), "%d ON", discord.memberCount);
    tft.setTextSize(1);
    tft.setTextColor(COL_DISCORD2, COL_BG);
    tft.setCursor(45, 9);
    tft.print(cBuf);
  }
  drawDiscordTimerOnly();
  tft.drawFastHLine(6, 22, SCREEN_W - 12, COL_FRAME);

  // Nome da call (branco) + Nome do servidor (roxo suave)
  String chName = discord.channel.length() > 0 ? discord.channel : String("Canal de Voz");
  String srvName = discord.server.length() > 0 ? discord.server : String("Discord");
  drawCenteredLine(chName, titleScrollOffset, 26, COL_TEXT, 1, FULL_MAX_CHARS);
  drawCenteredLine(srvName, artistScrollOffset, 39, COL_DISCORD2, 1, FULL_MAX_CHARS);

  // Faixa de avatares reais das pessoas na call (ou emblema + ondas)
  drawDiscordAvatarStrip();
  updateDiscordVoiceWave(true);
  drawDiscordFooterHint();
}

// ======================== Tela Prioridade 3: Jogo (Steam / PC Game + Arte + Temp GPU) ========================
void drawGameHeaderStats(bool force) {
  // Esquerda: tempo jogando (sem apagar área inteira -> zero flicker)
  String tStr = formatDurationLong(game.elapsed);
  char leftBuf[10];
  snprintf(leftBuf, sizeof(leftBuf), "%-6s", tStr.c_str());
  tft.setTextSize(1);
  tft.setTextColor(COL_STEAM, COL_BG);
  tft.setCursor(4, 9);
  tft.print(leftBuf);

  // Direita: temperatura da GPU se disponível
  int gTemp = (sysStats.valid && sysStats.gpuTemp > 0) ? sysStats.gpuTemp : 0;
  if (force || gTemp != lastGameGpuTemp) {
    lastGameGpuTemp = gTemp;
    tft.fillRect(122, 8, 36, 10, COL_BG);
    if (gTemp > 0) {
      uint16_t tCol = (gTemp >= 80) ? COL_ACCENT : ((gTemp >= 68) ? COL_SUN : COL_SPOTIFY);
      char tBuf[8];
      snprintf(tBuf, sizeof(tBuf), "%dC", gTemp);
      tft.setTextSize(1);
      tft.setTextColor(tCol, COL_BG);
      tft.setCursor(156 - strlen(tBuf) * 6, 9);
      tft.print(tBuf);
    } else {
      tft.fillCircle(150, 12, 3, COL_STEAM);
    }
  }
}

void drawGameSubtitle(bool force) {
  int gPct = sysStats.valid ? (int)sysStats.gpu : -1;
  int slot = (game.elapsed / 5) & 1; // Alterna a cada 5s entre Steam stats (horas/conquistas) e GPU %
  int key = (gPct + 2) * 10 + slot;
  if (!force && key == lastGameGpuPct) return;
  lastGameGpuPct = key;

  String sub = "";
  if ((slot == 0 || gPct < 0) && (game.totalHours > 0 || game.achTotal > 0)) {
    if (game.totalHours > 0) sub += String(game.totalHours) + "h";
    if (game.achTotal > 0) {
      int achPct = (game.achUnlocked * 100) / game.achTotal;
      if (sub.length() > 0) sub += " - ";
      sub += String(game.achUnlocked) + "/" + String(game.achTotal) + " (" + String(achPct) + "%)";
    }
  } else {
    sub = game.platform.length() > 0 ? game.platform : String("PC Game");
    if (gPct >= 0) sub += " - GPU " + String(gPct) + "%";
  }
  drawCenteredLine(sub, 0, ARTIST_Y, COL_STEAM, 1, FULL_MAX_CHARS);
}

void drawGameCover() {
  tft.fillRect(37, COVER_AREA_Y, 86, COVER_AREA_H, COL_BG);

  if (hasCoverData && storedCoverW > 0 && storedCoverH > 0 && storedCoverHash == game.coverHash && game.coverHash.length() > 0) {
    alignas(4) uint16_t rowCopy[MAX_COVER_DIM];
    int16_t cx = (SCREEN_W - storedCoverW) / 2;
    int16_t cy = COVER_AREA_Y + (COVER_AREA_H - storedCoverH) / 2;
    tft.drawRect(cx - 1, cy - 1, storedCoverW + 2, storedCoverH + 2, COL_STEAM);

    for (int row = 0; row < storedCoverH; row++) {
      memcpy(rowCopy, &coverBuf[row * storedCoverW], storedCoverW * sizeof(uint16_t));
      tft.drawRGBBitmap(cx, cy + row, rowCopy, storedCoverW, 1);
      if ((row & 15) == 15) yield();
    }
    return;
  }

  // Fallback limpo com ícone de controle enquanto a arte chega (ou se o jogo não tiver capa)
  int16_t cx = (SCREEN_W - MAX_COVER_DIM) / 2;
  int16_t cy = COVER_AREA_Y + 1;
  tft.fillRect(cx, cy, MAX_COVER_DIM, MAX_COVER_DIM, 0x0862);
  tft.drawRect(cx - 1, cy - 1, MAX_COVER_DIM + 2, MAX_COVER_DIM + 2, COL_STEAM);
  tft.fillCircle(SCREEN_W / 2, cy + MAX_COVER_DIM / 2, 18, COL_STEAM);
  tft.fillRoundRect(SCREEN_W / 2 - 11, cy + MAX_COVER_DIM / 2 - 6, 22, 12, 4, COL_TEXT);
  tft.fillCircle(SCREEN_W / 2 - 5, cy + MAX_COVER_DIM / 2, 2, COL_STEAM);
  tft.fillCircle(SCREEN_W / 2 + 5, cy + MAX_COVER_DIM / 2 - 2, 1, COL_STEAM);
  tft.fillCircle(SCREEN_W / 2 + 7, cy + MAX_COVER_DIM / 2 + 1, 1, COL_STEAM);
}

void renderGameScreen() {
  tft.fillScreen(COL_BG);
  lastGameGpuTemp = -999;
  lastGameGpuPct = -1;

  tft.fillRect(0, 0, SCREEN_W, TOP_BAR_H, COL_STEAM);
  drawGameHeaderStats(true);
  drawGameCover();

  String iconKey = (game.platform == "Steam") ? String("steam") : String("game");
  drawAppLogo(iconKey, 148, 82, 6);

  drawCenteredLine(game.title, titleScrollOffset, TITLE_Y, COL_TEXT, 1, FULL_MAX_CHARS);
  drawGameSubtitle(true);
}

// ======================== Overlay Volume HUD (~1.8s — Zero Flicker) ========================
void renderVolumeHud(bool clearAll) {
  if (clearAll) {
    tft.fillScreen(COL_BG);
    volHud.lastLevel = -1;
  }
  if (!clearAll && volHud.lastLevel == (int)volHud.level && volHud.lastMuted == volHud.muted) return;
  volHud.lastLevel = volHud.level;
  volHud.lastMuted = volHud.muted;

  uint16_t accent = volHud.muted ? COL_ACCENT : COL_CYAN;
  tft.fillRect(0, 0, SCREEN_W, 3, accent);

  // Icone de alto-falante vetorial no topo centro
  tft.fillRect(58, 16, 44, 30, COL_BG);
  tft.fillRect(66, 26, 6, 10, accent);
  tft.fillTriangle(72, 26, 72, 36, 82, 20, accent);
  tft.fillTriangle(72, 26, 72, 36, 82, 42, accent);
  tft.fillTriangle(72, 26, 82, 20, 82, 42, accent);
  if (volHud.muted) {
    tft.drawLine(88, 24, 98, 38, COL_ACCENT);
    tft.drawLine(98, 24, 88, 38, COL_ACCENT);
  } else {
    if (volHud.level > 0)  tft.drawCircle(84, 31, 6, accent);
    if (volHud.level > 45) tft.drawCircle(84, 31, 11, accent);
    tft.fillRect(72, 18, 13, 27, COL_BG);
    tft.fillRect(66, 26, 6, 10, accent);
    tft.fillTriangle(72, 26, 82, 20, 82, 42, accent);
  }

  // Numero grande do volume
  char buf[10];
  if (volHud.muted) strcpy(buf, "MUDO");
  else snprintf(buf, sizeof(buf), "%u%%", volHud.level);
  tft.fillRect(20, 56, 120, 26, COL_BG);
  tft.setTextSize(3);
  tft.setTextColor(volHud.muted ? COL_ACCENT : COL_TEXT, COL_BG);
  tft.setCursor((SCREEN_W - (int)strlen(buf) * 18) / 2, 58);
  tft.print(buf);

  // Barra horizontal grossa
  int16_t bx = 14, bw = 132;
  int fillW = volHud.muted ? 0 : constrain((int)volHud.level * bw / 100, 0, bw);
  tft.drawRoundRect(bx - 2, 94, bw + 4, 16, 4, COL_FRAME);
  if (fillW > 0) tft.fillRect(bx, 96, fillW, 12, accent);
  if (fillW < bw) tft.fillRect(bx + fillW, 96, bw - fillW, 12, COL_BAR_BG);
}

// ======================== Tela Pomodoro Focus (25m / 5m) ========================
void drawPomoRingV2(bool force) {
  int targetDeg = (pomo.totalSec > 0)
    ? constrain((int)((long)(pomo.totalSec - pomo.remSec) * 360 / pomo.totalSec), 0, 360) : 0;
  if (!force && targetDeg == pomo.lastRingDeg) return;
  int startDeg = force ? 0 : min(pomo.lastRingDeg, targetDeg);
  int endDeg   = force ? 360 : max(pomo.lastRingDeg, targetDeg);
  if (startDeg < 0) startDeg = 0;

  uint16_t col = pomo.isBreak ? COL_SPOTIFY : 0xFC60;
  for (int deg = startDeg; deg < endDeg; deg++) {
    uint16_t c = (deg < targetDeg) ? col : COL_BAR_BG;
    float rad = (deg - 90) * 0.0174532925f;
    float cs = cosf(rad), sn = sinf(rad);
    for (int r = 46; r <= 49; r++) {
      tft.drawPixel(80 + (int16_t)roundf(cs * r), 68 + (int16_t)roundf(sn * r), c);
    }
    if ((deg & 31) == 31) yield();
  }
  pomo.lastRingDeg = targetDeg;
}

void drawPomoDigitsV2() {
  char buf[8];
  snprintf(buf, sizeof(buf), "%02d:%02d", pomo.remSec / 60, pomo.remSec % 60);
  tft.setTextSize(2);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setCursor(80 - 30, 56);
  tft.print(buf);

  tft.setTextSize(1);
  tft.setTextColor(pomo.isBreak ? COL_SPOTIFY : 0xFC60, COL_BG);
  const char* st = pomo.running ? (pomo.isBreak ? " PAUSA " : " FOCO  ") : "PAUSADO";
  tft.setCursor(80 - 21, 78);
  tft.print(st);
}

void renderPomodoroScreenV2() {
  tft.fillScreen(COL_BG);
  uint16_t ac = pomo.isBreak ? COL_SPOTIFY : 0xFC60;
  tft.fillRect(0, 0, SCREEN_W, 3, ac);
  drawCenteredLine("POMODORO FOCUS", 0, 7, ac, 1, 25);
  pomo.lastRingDeg = -1;
  drawPomoRingV2(true);
  drawPomoDigitsV2();
}

// ======================== Tela Monitor de PC (CPU / RAM / GPU — ZERO FLICKER!) ========================
uint16_t colorForLoad(uint8_t pct) {
  if (pct >= 85) return COL_ACCENT;
  if (pct >= 60) return COL_SUN;
  return COL_SPOTIFY;
}

void drawStatRowIncremental(const char* label, uint8_t pct, int& cachedPct, int16_t y, bool force) {
  if (!force && cachedPct == (int)pct) return;
  cachedPct = (int)pct;

  uint16_t col = colorForLoad(pct);
  if (force) {
    tft.setTextSize(1);
    tft.setTextColor(COL_TEXT, COL_BG);
    tft.setCursor(8, y);
    tft.print(label);
    tft.drawRect(7, y + 10, 146, 11, COL_FRAME);
  }

  // Sobrescreve texto com largura fixa ("%3u%%") -> zero flicker!
  char pctBuf[8];
  snprintf(pctBuf, sizeof(pctBuf), "%3u%%", pct);
  tft.setTextSize(1);
  tft.setTextColor(col, COL_BG);
  tft.setCursor(152 - 24, y);
  tft.print(pctBuf);

  // Sobrescreve diretamente metade cheia + metade vazia sem apagar para preto antes!
  int fillW = constrain((int)pct * 144 / 100, 0, 144);
  if (fillW > 0) tft.fillRect(8, y + 11, fillW, 9, col);
  if (fillW < 144) tft.fillRect(8 + fillW, y + 11, 144 - fillW, 9, COL_BAR_BG);
}

void drawSysFooterDots(bool force) {
  unsigned long now = millis();
  uint8_t mask = 0;
  if (track.active && track.playing) mask |= 1;
  if (discord.active && (now - discord.lastUpdateMs <= ACTIVITY_TIMEOUT_MS)) mask |= 2;
  if (game.active && (now - game.lastUpdateMs <= ACTIVITY_TIMEOUT_MS)) mask |= 4;
  if (!force && mask == lastSysDotMask) return;
  lastSysDotMask = mask;

  tft.fillRect(0, 115, SCREEN_W, 13, COL_BG);
  tft.setTextSize(1);

  // Indicadores compactos do que está ativo em segundo plano: MUS | DC | JOGO
  tft.fillCircle(14, 121, 3, (mask & 1) ? themeAccent() : COL_BAR_BG);
  tft.setTextColor((mask & 1) ? COL_TEXT : COL_FRAME, COL_BG);
  tft.setCursor(20, 118);
  tft.print("MUS");

  tft.fillCircle(64, 121, 3, (mask & 2) ? COL_DISCORD : COL_BAR_BG);
  tft.setTextColor((mask & 2) ? COL_DISCORD2 : COL_FRAME, COL_BG);
  tft.setCursor(70, 118);
  tft.print("DC");

  tft.fillCircle(108, 121, 3, (mask & 4) ? COL_STEAM : COL_BAR_BG);
  tft.setTextColor((mask & 4) ? COL_STEAM : COL_FRAME, COL_BG);
  tft.setCursor(114, 118);
  tft.print("JOGO");
}

void renderSysMonitorScreen(bool clearAll) {
  if (clearAll || (sysStats.valid != lastSysValid)) {
    clearAll = true;
    lastSysValid = sysStats.valid;
    lastSysCpu = lastSysRam = lastSysGpu = -1;
    lastSysTemp = -999;
    lastSysDotMask = 0xFF;

    tft.fillScreen(COL_BG);
    tft.fillRect(0, 0, SCREEN_W, 3, COL_CYAN);
    tft.setTextSize(1);
    tft.setTextColor(COL_CYAN, COL_BG);
    tft.setCursor(8, 8);
    tft.print("DESKHUB PC");
    tft.drawFastHLine(8, 19, 144, COL_FRAME);
  }

  // Temperatura da GPU (atualização incremental)
  if (clearAll || sysStats.gpuTemp != lastSysTemp) {
    lastSysTemp = sysStats.gpuTemp;
    tft.fillRect(102, 7, 52, 10, COL_BG);
    if (sysStats.gpuTemp > 0) {
      uint16_t tCol = (sysStats.gpuTemp >= 80) ? COL_ACCENT : ((sysStats.gpuTemp >= 68) ? COL_SUN : COL_CYAN);
      char tBuf[10];
      snprintf(tBuf, sizeof(tBuf), "%d C", sysStats.gpuTemp);
      int16_t tx = 152 - strlen(tBuf) * 6;
      tft.setTextSize(1);
      tft.setTextColor(tCol, COL_BG);
      tft.setCursor(tx, 8);
      tft.print(tBuf);
    }
  }

  if (!sysStats.valid) {
    if (clearAll) {
      drawWrappedCentered("Inicie o DeskHub Companion no PC para ver CPU / RAM / GPU", 42, 3, 1, COL_TIME, 56);
    }
    drawSysFooterDots(clearAll);
    return;
  }

  drawStatRowIncremental("CPU", sysStats.cpu, lastSysCpu, 25, clearAll);
  drawStatRowIncremental("RAM", sysStats.ram, lastSysRam, 55, clearAll);
  drawStatRowIncremental("GPU", sysStats.gpu, lastSysGpu, 85, clearAll);
  drawSysFooterDots(clearAll);
}

// ======================== Tela de Descanso: Relógio 24h + Dia (EN) + Clima + Gato ========================
void drawCloudCompact(int16_t x, int16_t y, uint16_t color) {
  tft.fillCircle(x + 6,  y + 9, 5, color);
  tft.fillCircle(x + 12, y + 6, 6, color);
  tft.fillCircle(x + 18, y + 9, 5, color);
  tft.fillRect(x + 6, y + 8, 13, 6, color);
}

void drawSunCompact(int16_t cx, int16_t cy, int16_t r) {
  tft.fillCircle(cx, cy, r, COL_SUN);
  for (int i = 0; i < 8; i++) {
    float a = i * (3.1415926f / 4.0f);
    int16_t x1 = cx + (int16_t)roundf(cosf(a) * (r + 2));
    int16_t y1 = cy + (int16_t)roundf(sinf(a) * (r + 2));
    int16_t x2 = cx + (int16_t)roundf(cosf(a) * (r + 4));
    int16_t y2 = cy + (int16_t)roundf(sinf(a) * (r + 4));
    tft.drawLine(x1, y1, x2, y2, COL_SUN);
  }
}

void drawMoonCompact(int16_t cx, int16_t cy, int16_t r) {
  tft.fillCircle(cx, cy, r, COL_MOON);
  tft.fillCircle(cx + 4, cy - 2, r - 1, COL_BG);
  tft.drawPixel(cx + 7, cy - 5, COL_TEXT);
  tft.drawPixel(cx + 8, cy + 2, COL_MOON);
}

void drawWeatherIcon(int16_t x, int16_t y, int code, bool isDay) {
  tft.fillRect(x - 2, y - 2, 28, 28, COL_BG);

  if (code == 0) {
    if (isDay) drawSunCompact(x + 12, y + 12, 6);
    else drawMoonCompact(x + 12, y + 12, 7);
  } else if (code == 1 || code == 2) {
    if (isDay) drawSunCompact(x + 8, y + 7, 4);
    else drawMoonCompact(x + 8, y + 7, 4);
    drawCloudCompact(x + 1, y + 6, COL_CLOUD);
  } else if (code == 3) {
    drawCloudCompact(x + 4, y + 3, COL_CLOUD_DK);
    drawCloudCompact(x, y + 7, COL_CLOUD);
  } else if (code == 45 || code == 48) {
    drawCloudCompact(x, y + 1, COL_CLOUD_DK);
    tft.drawFastHLine(x + 2, y + 18, 20, COL_MUTED);
    tft.drawFastHLine(x + 5, y + 21, 15, COL_TIME);
  } else if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) {
    drawCloudCompact(x, y + 1, COL_CLOUD_DK);
    for (int i = 0; i < 3; i++) {
      int16_t rx = x + 6 + i * 6;
      tft.drawLine(rx, y + 17, rx - 2, y + 22, COL_RAIN);
    }
  } else if ((code >= 71 && code <= 77) || code == 85 || code == 86) {
    drawCloudCompact(x, y + 1, COL_CLOUD);
    tft.fillCircle(x + 7,  y + 19, 1, COL_TEXT);
    tft.fillCircle(x + 13, y + 21, 1, COL_TEXT);
    tft.fillCircle(x + 19, y + 19, 1, COL_TEXT);
  } else if (code >= 95) {
    drawCloudCompact(x, y + 1, 0x6B4D);
    tft.fillTriangle(x + 12, y + 14, x + 8, y + 19, x + 12, y + 19, COL_BOLT);
    tft.fillTriangle(x + 11, y + 18, x + 15, y + 18, x + 10, y + 24, COL_BOLT);
  } else {
    drawCloudCompact(x, y + 6, COL_CLOUD_DK);
  }
}

// Mini icone Fone Bluetooth (9x8 px) + Mic Mute (7x8 px) no canto direito da barra de clima (x=136..159, y=38..62)
void drawMiniBtHeadphoneIcon(int16_t x, int16_t y, uint16_t col) {
  tft.drawFastHLine(x + 2, y,     5, col);
  tft.drawPixel(x + 1, y + 1, col); tft.drawPixel(x + 7, y + 1, col);
  tft.drawFastVLine(x + 1, y + 2, 3, col);
  tft.drawFastVLine(x + 7, y + 2, 3, col);
  tft.fillRect(x,     y + 4, 2, 4, col);
  tft.fillRect(x + 7, y + 4, 2, 4, col);
}

void drawMiniClockBtBadge() {
  // Limpa apenas a zona do badge a direita do clima (x=139..159, y=37..62)
  tft.fillRect(139, 37, 21, 25, COL_BG);
  if (gear.btOn) {
    uint16_t col = (gear.btBat >= 0 && gear.btBat <= 20) ? COL_ACCENT : 0x1DDF;
    drawMiniBtHeadphoneIcon(145, 39, col);
    tft.setTextSize(1);
    tft.setTextColor(col, COL_BG);
    if (gear.btBat >= 0) {
      String b = (gear.btBat >= 100) ? String("100") : (String(gear.btBat) + "%");
      tft.setCursor(141, 50);
      tft.print(b);
    } else {
      tft.setCursor(144, 50);
      tft.print("BT");
    }
  } else if (gear.micMuted) {
    tft.fillRoundRect(141, 42, 17, 13, 3, 0x5800);
    tft.drawRoundRect(141, 42, 17, 13, 3, COL_ACCENT);
    tft.setTextSize(1);
    tft.setTextColor(COL_TEXT, 0x5800);
    tft.setCursor(144, 45);
    tft.print("M!");
  }
}

// Faixa do meio (y = 35..63): "THU 10 | [ícone] 21°C [BT]"
void drawDateAndWeatherBar() {
  weatherDirty = false;
  tft.fillRect(0, 35, SCREEN_W, 29, COL_BG);

  // Esquerda: sigla do dia da semana em inglês + dia (sem mês e sem ano!)
  time_t now = time(nullptr);
  String wdayStr = "---";
  String dayStr  = "--";
  if (now > 1700000000L) {
    struct tm* t = localtime(&now);
    wdayStr = WEEKDAYS_EN[t->tm_wday % 7];
    char dBuf[4];
    snprintf(dBuf, sizeof(dBuf), "%02d", t->tm_mday);
    dayStr = String(dBuf);
    lastRenderedMday = t->tm_mday;
  }

  tft.setTextSize(2);
  tft.setTextColor(COL_MUTED, COL_BG);
  tft.setCursor(3, 43);
  tft.print(wdayStr);

  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setCursor(41, 43);
  tft.print(dayStr);

  // Divisória vertical sutil
  tft.drawFastVLine(68, 40, 20, COL_FRAME);

  // Direita: ícone do tempo + temperatura compacta para abrir espaco ao mini icone BT!
  drawWeatherIcon(71, 37, weather.weatherCode, weather.isDay);

  String tempStr = weather.hasWeather ? String((int)roundf(weather.tempC)) : "--";
  int16_t tempX = 98;
  int16_t tempY = 43;
  tft.setTextSize(2);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setCursor(tempX, tempY);
  tft.print(tempStr);

  int16_t degX = tempX + tempStr.length() * 12 + 2;
  int16_t degY = tempY + 3;
  tft.drawCircle(degX, degY, 2, COL_TEXT);

  tft.setCursor(degX + 4, tempY);
  tft.print("C");

  drawMiniClockBtBadge();
}

void drawClockDigits(bool forceRedraw) {
  time_t now = time(nullptr);
  char buf[10];

  if (now > 1700000000L) {
    struct tm* t = localtime(&now);
    if (t->tm_mday != lastRenderedMday) {
      weatherDirty = true; // Atualiza THU 10 -> FRI 11 automaticamente à meia-noite!
    }
    if (!forceRedraw && t->tm_sec == lastClockSec) {
      return;
    }
    lastClockSec = t->tm_sec;
    snprintf(buf, sizeof(buf), "%02d:%02d:%02d", t->tm_hour, t->tm_min, t->tm_sec);
  } else {
    if (!forceRedraw && lastClockStr == "--:--:--") {
      return;
    }
    strcpy(buf, "--:--:--");
  }

  String currentStr(buf);
  const int16_t startX = 8;
  const int16_t clockY = 6;

  tft.setTextSize(3);
  for (int i = 0; i < 8; i++) {
    if (forceRedraw || i >= (int)lastClockStr.length() || lastClockStr[i] != currentStr[i]) {
      uint16_t col = (i >= 6) ? COL_ACCENT : COL_TEXT;
      tft.setTextColor(col, COL_BG);
      tft.setCursor(startX + i * 18, clockY);
      tft.write(currentStr[i]);
    }
  }
  lastClockStr = currentStr;
}

// ======================== Gato Interativo (Zona Blindada y >= 66) ========================
uint16_t catColorFromChar(char c) {
  switch (c) {
    case '#': return COL_CAT_FUR;
    case 'g': return COL_CAT_EAR;
    case 'y': return COL_SUN;
    case 'w': return COL_TEXT;
    case 'p': return COL_CAT_PINK;
    default:  return COL_BG;
  }
}

void drawCatFloor() {
  tft.fillRect(0, FLOOR_Y, SCREEN_W, 4, COL_BG);
  tft.fillRect(6,   FLOOR_Y, 8,  3, COL_FLOOR);
  tft.fillRect(19,  FLOOR_Y, 16, 3, COL_FLOOR);
  tft.fillRect(40,  FLOOR_Y, 80, 3, COL_FLOOR);
  tft.fillRect(125, FLOOR_Y, 16, 3, COL_FLOOR);
  tft.fillRect(146, FLOOR_Y, 8,  3, COL_FLOOR);
}

void clearCatHeadroom() {
  tft.fillRect(0, CAT_ZONE_Y, SCREEN_W, CAT_BASE_Y - CAT_ZONE_Y, COL_BG);
}

void drawSafeFillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t col) {
  if (w <= 0 || h <= 0) return;
  if (y < CAT_ZONE_Y) {
    h -= (CAT_ZONE_Y - y);
    y = CAT_ZONE_Y;
  }
  if (y + h > FLOOR_Y) {
    h = FLOOR_Y - y;
  }
  if (h <= 0) return;
  tft.fillRect(x, y, w, h, col);
}

void drawCatSprite(const char (*sprite)[CAT_GRID_W + 1], int16_t x, int16_t y, bool flipX) {
  if (y < CAT_ZONE_Y) y = CAT_ZONE_Y;

  int16_t prevY = CAT_BASE_Y + cat.prevYOffset;
  if (x > cat.prevX)       drawSafeFillRect(cat.prevX, prevY, x - cat.prevX, CAT_H, COL_BG);
  else if (x < cat.prevX)  drawSafeFillRect(x + CAT_W, prevY, cat.prevX - x, CAT_H, COL_BG);
  if (y < prevY)           drawSafeFillRect(x, y + CAT_H, CAT_W, prevY - y, COL_BG);
  else if (y > prevY)      drawSafeFillRect(x, prevY, CAT_W, y - prevY, COL_BG);

  alignas(4) uint16_t rowPixels[CAT_W];
  for (int gy = 0; gy < CAT_GRID_H; gy++) {
    for (int gx = 0; gx < CAT_GRID_W; gx++) {
      int srcX = flipX ? (CAT_GRID_W - 1 - gx) : gx;
      uint16_t col = catColorFromChar(pgm_read_byte(&sprite[gy][srcX]));
      int base = gx * CAT_SCALE;
      rowPixels[base]     = col;
      rowPixels[base + 1] = col;
      rowPixels[base + 2] = col;
    }
    int16_t py = y + gy * CAT_SCALE;
    for (int sy = 0; sy < CAT_SCALE; sy++) {
      if (py + sy >= CAT_ZONE_Y && py + sy < FLOOR_Y) {
        tft.drawRGBBitmap(x, py + sy, rowPixels, CAT_W, 1);
      }
    }
  }

  cat.prevX = x;
  cat.prevYOffset = y - CAT_BASE_Y;
}

void clearYarnBall() {
  if (cat.prevBallX >= 0) {
    drawSafeFillRect(cat.prevBallX - 4, cat.prevBallY - 4, 9, 9, COL_BG);
    cat.prevBallX = -10;
    cat.prevBallY = -10;
  }
}

void drawYarnBall() {
  clearYarnBall();
  if (!cat.ballVisible) return;
  cat.ballY = constrain(cat.ballY, CAT_ZONE_Y + 4, FLOOR_Y - 4);
  tft.fillCircle(cat.ballX, cat.ballY, 3, COL_ACCENT);
  tft.drawPixel(cat.ballX - 1, cat.ballY - 1, COL_TEXT);
  cat.prevBallX = cat.ballX;
  cat.prevBallY = cat.ballY;
}

void drawButterfly(int16_t bx, int16_t by, bool wingsUp) {
  by = constrain(by, CAT_ZONE_Y + 4, FLOOR_Y - 12);
  if (wingsUp) {
    tft.fillRect(bx - 3, by - 2, 2, 2, COL_RAIN);
    tft.fillRect(bx + 2, by - 2, 2, 2, COL_RAIN);
    tft.drawPixel(bx - 3, by - 2, COL_SUN);
    tft.drawPixel(bx + 3, by - 2, COL_SUN);
  } else {
    tft.fillRect(bx - 3, by, 2, 2, COL_RAIN);
    tft.fillRect(bx + 2, by, 2, 2, COL_RAIN);
    tft.drawPixel(bx - 3, by + 1, COL_SUN);
    tft.drawPixel(bx + 3, by + 1, COL_SUN);
  }
  tft.drawFastVLine(bx, by - 1, 3, COL_TEXT);
  cat.prevBallX = bx;
  cat.prevBallY = by;
}

void drawMiniHeart(int16_t x, int16_t y, uint16_t col) {
  if (y < CAT_ZONE_Y) return;
  tft.drawPixel(x + 1, y,     col);
  tft.drawPixel(x + 4, y,     col);
  tft.fillRect(x,      y + 1, 6, 2, col);
  tft.fillRect(x + 1,  y + 3, 4, 1, col);
  tft.fillRect(x + 2,  y + 4, 2, 1, col);
}

void startCatAction(CatAction nextAction) {
  clearCatHeadroom();
  clearYarnBall();
  cat.ballVisible = false;
  cat.yOffset = 0;
  cat.action = nextAction;
  cat.step = 0;
  cat.lastFrameMs = 0;

  unsigned long now = millis();
  switch (nextAction) {
    case CAT_SIT:       cat.actionEndMs = now + random(3800, 6800); break;
    case CAT_STAND:     cat.actionEndMs = now + random(1300, 2200); break;
    case CAT_WALK:
      if (cat.x < 34) cat.walkDir = 1;
      else if (cat.x > 82) cat.walkDir = -1;
      else cat.walkDir = (random(0, 2) == 0) ? 1 : -1;
      cat.facingLeft = (cat.walkDir < 0);
      cat.actionEndMs = now + random(2400, 4400);
      break;
    case CAT_MEOW:      cat.actionEndMs = now + 2200; break;
    case CAT_SPIN:      cat.actionEndMs = now + 2200; break;
    case CAT_PLAY:
      cat.ballVisible = true;
      if (cat.x > 70) { cat.facingLeft = true;  cat.ballX = cat.x - 10; cat.ballVx = -4; }
      else            { cat.facingLeft = false; cat.ballX = cat.x + CAT_W + 10; cat.ballVx = 4; }
      cat.ballY = FLOOR_Y - 5;
      cat.ballVy = -3;
      cat.actionEndMs = now + random(4800, 7200);
      break;
    case CAT_SLEEP:     cat.actionEndMs = now + random(7000, 11000); break;
    case CAT_STRETCH:   cat.actionEndMs = now + 2400; break;
    case CAT_GROOM:     cat.actionEndMs = now + random(3200, 5000); break;
    case CAT_JUMP:      cat.actionEndMs = now + 2000; break;
    case CAT_BUTTERFLY:
      cat.ballVisible = true;
      cat.ballX = (cat.x > 70) ? 24 : 132;
      cat.ballY = 76;
      cat.ballVx = (cat.x > 70) ? 3 : -3;
      cat.ballVy = 1;
      cat.actionEndMs = now + random(5200, 7600);
      break;
    case CAT_PET:
      cat.actionEndMs = now + 3800;
      break;
  }
}

void chooseNextCatAction() {
  if (cat.action == CAT_SLEEP)   { startCatAction(CAT_STRETCH); return; }
  if (cat.action == CAT_STRETCH) { startCatAction(CAT_STAND);   return; }
  if (cat.action == CAT_STAND) {
    int r = random(0, 100);
    if (r < 30)      startCatAction(CAT_WALK);
    else if (r < 50) startCatAction(CAT_SPIN);
    else if (r < 70) startCatAction(CAT_PLAY);
    else if (r < 88) startCatAction(CAT_BUTTERFLY);
    else             startCatAction(CAT_JUMP);
    return;
  }

  int r = random(0, 100);
  if (r < 14)      startCatAction(CAT_SIT);
  else if (r < 26) startCatAction(CAT_WALK);
  else if (r < 38) startCatAction(CAT_MEOW);
  else if (r < 50) startCatAction(CAT_SPIN);
  else if (r < 63) startCatAction(CAT_PLAY);
  else if (r < 76) startCatAction(CAT_BUTTERFLY);
  else if (r < 86) startCatAction(CAT_GROOM);
  else if (r < 93) startCatAction(CAT_JUMP);
  else             startCatAction(CAT_SLEEP);
}

void updateCatAnimation() {
  unsigned long now = millis();
  if (now >= cat.actionEndMs) chooseNextCatAction();

  unsigned long frameInterval = 300;
  if (cat.action == CAT_WALK)      frameInterval = 180;
  if (cat.action == CAT_SPIN)      frameInterval = 190;
  if (cat.action == CAT_PLAY)      frameInterval = 135;
  if (cat.action == CAT_BUTTERFLY) frameInterval = 140;
  if (cat.action == CAT_JUMP)      frameInterval = 170;
  if (cat.action == CAT_GROOM)     frameInterval = 260;
  if (cat.action == CAT_SLEEP)     frameInterval = 650;
  if (cat.action == CAT_MEOW)      frameInterval = 280;
  if (cat.action == CAT_STRETCH)   frameInterval = 400;
  if (cat.action == CAT_PET)       frameInterval = 240;

  if (cat.lastFrameMs != 0 && (now - cat.lastFrameMs < frameInterval)) return;
  cat.lastFrameMs = now;
  cat.step++;

  switch (cat.action) {
    case CAT_SIT: {
      const char (*spr)[CAT_GRID_W + 1] = SPR_SIT_1;
      if ((cat.step % 9) == 0) spr = SPR_SIT_BLINK;
      else if ((cat.step & 1) == 1) spr = SPR_SIT_WAG;
      drawCatSprite(spr, cat.x, CAT_BASE_Y, cat.facingLeft);
      break;
    }
    case CAT_STAND:
      drawCatSprite(SPR_STAND, cat.x, CAT_BASE_Y, cat.facingLeft);
      break;
    case CAT_STRETCH:
      drawCatSprite(SPR_STRETCH, cat.x, CAT_BASE_Y, cat.facingLeft);
      clearCatHeadroom();
      if (cat.step >= 2 && cat.step <= 5) {
        int16_t sx = constrain(cat.x + 16, 8, SCREEN_W - 24);
        tft.setTextSize(1);
        tft.setTextColor(COL_FLOOR, COL_BG);
        tft.setCursor(sx, 76);     tft.print("~");
        tft.setCursor(sx + 8, 72); tft.print("~");
      }
      break;
    case CAT_GROOM:
      drawCatSprite(((cat.step & 1) == 0) ? SPR_GROOM_1 : SPR_GROOM_2, cat.x, CAT_BASE_Y, cat.facingLeft);
      break;
    case CAT_JUMP: {
      bool inAir = ((cat.step & 1) == 1);
      int16_t hop = inAir ? -9 : 0;
      cat.yOffset = hop;
      drawCatSprite(inAir ? SPR_JUMP : SPR_SIT_1, cat.x, CAT_BASE_Y + hop, cat.facingLeft);
      clearCatHeadroom();
      int16_t hx = constrain(cat.x + 20, 8, SCREEN_W - 14);
      int16_t hy = 76 - (cat.step % 4) * 3;
      if (hy >= CAT_ZONE_Y) drawMiniHeart(hx, hy, (cat.step & 1) ? COL_ACCENT : COL_CAT_PINK);
      break;
    }
    case CAT_WALK: {
      cat.x += cat.walkDir * 4;
      if (cat.x <= 8)                    { cat.x = 8; cat.walkDir = 1; cat.facingLeft = false; }
      else if (cat.x >= SCREEN_W - CAT_W - 8) { cat.x = SCREEN_W - CAT_W - 8; cat.walkDir = -1; cat.facingLeft = true; }
      drawCatSprite(((cat.step & 1) == 0) ? SPR_WALK_1 : SPR_WALK_2, cat.x, CAT_BASE_Y, cat.facingLeft);
      break;
    }
    case CAT_MEOW: {
      bool mouthOpen = (cat.step <= 5) && ((cat.step & 1) == 1);
      drawCatSprite(mouthOpen ? SPR_MEOW : SPR_SIT_1, cat.x, CAT_BASE_Y, cat.facingLeft);
      clearCatHeadroom();
      if (cat.step >= 1 && cat.step <= 6) {
        int16_t bx = constrain(cat.facingLeft ? (cat.x - 4) : (cat.x + 14), 6, SCREEN_W - 38);
        tft.drawRoundRect(bx, 71, 35, 13, 3, COL_TEXT);
        tft.setTextSize(1);
        tft.setTextColor(COL_CAT_PINK, COL_BG);
        tft.setCursor(bx + 3, 74);
        tft.print("miau!");
      }
      break;
    }
    case CAT_SPIN: {
      uint8_t phase = cat.step % 4;
      int16_t hop = ((cat.step & 1) == 1) ? -5 : 0;
      cat.yOffset = hop;
      if (phase == 0)      drawCatSprite(SPR_STAND, cat.x, CAT_BASE_Y + hop, false);
      else if (phase == 1) drawCatSprite(SPR_BACK,  cat.x, CAT_BASE_Y + hop, false);
      else if (phase == 2) drawCatSprite(SPR_STAND, cat.x, CAT_BASE_Y + hop, true);
      else                 drawCatSprite(SPR_FRONT, cat.x, CAT_BASE_Y + hop, false);
      break;
    }
    case CAT_PLAY: {
      clearYarnBall();
      cat.ballX += cat.ballVx;
      cat.ballY += cat.ballVy;
      cat.ballVy += 1;
      if (cat.ballY < CAT_ZONE_Y + 6) { cat.ballY = CAT_ZONE_Y + 6; cat.ballVy = 1; }
      if (cat.ballY >= FLOOR_Y - 4)   { cat.ballY = FLOOR_Y - 4; cat.ballVy = -random(3, 5); }
      if (cat.ballX <= 8)             { cat.ballX = 8; cat.ballVx = abs(cat.ballVx); }
      else if (cat.ballX >= SCREEN_W - 8) { cat.ballX = SCREEN_W - 8; cat.ballVx = -abs(cat.ballVx); }

      int16_t catCenter = cat.x + CAT_W / 2;
      cat.facingLeft = (cat.ballX < catCenter);
      int16_t dist = abs(cat.ballX - catCenter);
      if (dist > 34) {
        cat.x = constrain(cat.x + ((cat.ballX > catCenter) ? 4 : -4), 6, SCREEN_W - CAT_W - 6);
        int16_t hop = ((cat.step & 1) == 0) ? -3 : 0;
        drawCatSprite(((cat.step & 1) == 0) ? SPR_WALK_1 : SPR_WALK_2, cat.x, CAT_BASE_Y + hop, cat.facingLeft);
      } else {
        int16_t hop = ((cat.step & 1) == 0) ? -4 : 0;
        drawCatSprite(SPR_PLAY_PAW, cat.x, CAT_BASE_Y + hop, cat.facingLeft);
        if (dist < 26) { cat.ballVx = cat.facingLeft ? -5 : 5; cat.ballVy = -3; }
      }
      drawYarnBall();
      break;
    }
    case CAT_BUTTERFLY: {
      clearYarnBall();
      cat.ballX += cat.ballVx;
      cat.ballY = constrain(cat.ballY + (((cat.step & 2) == 0) ? -2 : 2), CAT_ZONE_Y + 4, 84);
      if (cat.ballX <= 12)               { cat.ballX = 12; cat.ballVx = 3; }
      else if (cat.ballX >= SCREEN_W - 12) { cat.ballX = SCREEN_W - 12; cat.ballVx = -3; }

      int16_t catCenter = cat.x + CAT_W / 2;
      cat.facingLeft = (cat.ballX < catCenter);
      int16_t dist = abs(cat.ballX - catCenter);
      if (dist > 26) {
        cat.x = constrain(cat.x + ((cat.ballX > catCenter) ? 4 : -4), 6, SCREEN_W - CAT_W - 6);
        drawCatSprite(((cat.step & 1) == 0) ? SPR_WALK_1 : SPR_WALK_2, cat.x, CAT_BASE_Y, cat.facingLeft);
      } else {
        bool trying = ((cat.step % 3) == 1);
        int16_t hop = trying ? -8 : 0;
        drawCatSprite(trying ? SPR_JUMP : SPR_PLAY_PAW, cat.x, CAT_BASE_Y + hop, cat.facingLeft);
      }
      drawButterfly(cat.ballX, cat.ballY, (cat.step & 1) == 0);
      break;
    }
    case CAT_SLEEP: {
      drawCatSprite(((cat.step & 1) == 0) ? SPR_SLEEP_1 : SPR_SLEEP_2, cat.x, CAT_BASE_Y, cat.facingLeft);
      clearCatHeadroom();
      int16_t zx = constrain(cat.facingLeft ? (cat.x + 8) : (cat.x + 28), 8, SCREEN_W - 22);
      uint8_t zPhase = cat.step % 3;
      tft.setTextSize(1);
      tft.setTextColor(COL_TIME, COL_BG);  tft.setCursor(zx, 80 - zPhase * 3);     tft.print("z");
      if (zPhase >= 1) { tft.setTextColor(COL_MUTED, COL_BG); tft.setCursor(zx + 7, 73 - zPhase * 2); tft.print("Z"); }
      if (zPhase == 2) { tft.setTextColor(COL_TEXT, COL_BG);  tft.setCursor(zx + 14, 67);             tft.print("z"); }
      break;
    }
    case CAT_PET: {
      // Carinho: olhinhos fechados felizes, coraçõezinhos subindo e "prrr~"
      bool wag = ((cat.step & 1) == 0);
      drawCatSprite(wag ? SPR_SIT_BLINK : SPR_SIT_WAG, cat.x, CAT_BASE_Y, cat.facingLeft);
      clearCatHeadroom();
      int16_t hx = constrain(cat.x + 10, 6, SCREEN_W - 44);
      int16_t offset = (cat.step % 4) * 3;
      drawMiniHeart(hx, 76 - offset, COL_ACCENT);
      drawMiniHeart(hx + 28, 79 - offset, COL_CAT_PINK);
      tft.setTextSize(1);
      tft.setTextColor(COL_CAT_PINK, COL_BG);
      tft.setCursor(hx + 8, 72);
      tft.print("prrr~");
      break;
    }
  }
}

void enterClockScreen() {
  currentScreen = SCR_CLOCK;
  needModeReset = needHeaderRedraw = needTitleRedraw = needArtistRedraw = false;
  needCoverRedraw = needLyricsRedraw = needSpinFrame = needRingRedraw = false;
  needDiscordReset = needGameReset = needSysRedraw = false;
  lastClockStr = "";
  lastClockSec = -1;
  lastRenderedMday = -1;
  tft.fillScreen(COL_BG);
  drawClockDigits(true);
  drawDateAndWeatherBar();
  drawCatFloor();
  cat.prevX = cat.x;
  cat.prevYOffset = 0;
  cat.prevBallX = -10;
  cat.prevBallY = -10;
  startCatAction(CAT_SIT);
  updateCatAnimation();
}

// ======================== Tela de Inicialização — DeskHub PC Smart Display ========================
bool bootFrameDrawn = false;

void drawBootModuleIcons() {
  // 4 mini-emblemas mostrando que é um hub completo do PC: Musica | Discord | Jogos | Monitor PC
  // 1. Música (x=28, y=58)
  tft.fillCircle(28, 58, 11, COL_ACCENT);
  tft.drawCircle(28, 58, 8, COL_TEXT);
  tft.fillTriangle(26, 54, 26, 62, 32, 58, COL_TEXT);

  // 2. Discord (x=62, y=58)
  tft.fillCircle(62, 58, 11, COL_DISCORD);
  tft.fillRoundRect(56, 54, 13, 8, 3, COL_TEXT);
  tft.fillCircle(59, 58, 1, COL_DISCORD);
  tft.fillCircle(65, 58, 1, COL_DISCORD);

  // 3. Jogos / Steam (x=96, y=58)
  tft.fillCircle(96, 58, 11, COL_STEAM);
  tft.fillRoundRect(90, 54, 13, 8, 3, COL_TEXT);
  tft.drawPixel(93, 58, COL_STEAM);
  tft.drawPixel(99, 57, COL_STEAM);
  tft.drawPixel(100, 59, COL_STEAM);

  // 4. PC Monitor / Clima (x=130, y=58)
  tft.fillCircle(130, 58, 11, COL_CYAN);
  tft.fillRect(124, 53, 12, 8, COL_BG);
  tft.fillRect(125, 58, 2, 2, COL_SPOTIFY);
  tft.fillRect(128, 56, 2, 4, COL_SUN);
  tft.fillRect(131, 54, 2, 6, COL_CYAN);
  tft.drawFastHLine(127, 62, 6, COL_BG);
}

void drawBootStatus(const String& line1, const String& line2, int progressPct = -1) {
  if (!bootFrameDrawn) {
    tft.fillScreen(COL_BG);
    // Faixa multicolorida DeskHub no topo
    tft.fillRect(0,   0, 32, 3, COL_ACCENT);
    tft.fillRect(32,  0, 32, 3, COL_SPOTIFY);
    tft.fillRect(64,  0, 32, 3, COL_DISCORD);
    tft.fillRect(96,  0, 32, 3, COL_STEAM);
    tft.fillRect(128, 0, 32, 3, COL_CYAN);

    // Título centralizado: DESKHUB
    tft.setTextSize(2);
    tft.setTextColor(COL_TEXT, COL_BG);
    int16_t titleX = (SCREEN_W - 7 * 12) / 2;
    tft.setCursor(titleX, 11);
    tft.print("DESKHUB");

    // Subtítulo: PC SMART DISPLAY
    tft.setTextSize(1);
    tft.setTextColor(COL_CYAN, COL_BG);
    int16_t subX = (SCREEN_W - 16 * 6) / 2;
    tft.setCursor(subX, 31);
    tft.print("PC SMART DISPLAY");

    drawBootModuleIcons();
    tft.drawFastHLine(14, 76, SCREEN_W - 28, COL_FRAME);
    bootFrameDrawn = true;
  }

  // Atualiza apenas a caixa de status embaixo -> zero piscadas durante o boot!
  tft.fillRect(0, 81, SCREEN_W, 47, COL_BG);
  drawCenteredLine(line1, 0, 84, COL_TEXT, 1, 25);
  drawCenteredLine(line2, 0, 98, COL_MUTED, 1, 25);

  if (progressPct >= 0) {
    int16_t bx = 24;
    int16_t bw = SCREEN_W - 48;
    int fillW = constrain(progressPct * bw / 100, 0, bw);
    tft.drawRect(bx - 1, 113, bw + 2, 6, COL_FRAME);
    if (fillW > 0) tft.fillRect(bx, 114, fillW, 4, COL_CYAN);
    if (fillW < bw) tft.fillRect(bx + fillW, 114, bw - fillW, 4, COL_BAR_BG);
  }
}

// ======================== NTP & API de Clima ========================
void syncNtpClock() {
  configTime(weather.utcOffsetSec, 0, "a.ntp.br", "pool.ntp.org", "time.nist.gov");
}

bool fetchLocationByIp() {
  WiFiClient client;
  HTTPClient http;
  http.setTimeout(4000);
  if (!http.begin(client, "http://ip-api.com/json/?fields=status,lat,lon,offset")) return false;

  int code = http.GET();
  bool ok = false;
  if (code == HTTP_CODE_OK) {
    JsonDocument doc;
    if (!deserializeJson(doc, http.getString())) {
      if (strcmp(doc["status"] | "", "success") == 0) {
        weather.lat = doc["lat"] | weather.lat;
        weather.lon = doc["lon"] | weather.lon;
        weather.utcOffsetSec = doc["offset"] | weather.utcOffsetSec;
        weather.hasLocation = true;
        ok = true;
        syncNtpClock();
      }
    }
  }
  http.end();
  return ok;
}

bool fetchWeatherNow() {
  if (!weather.hasLocation) fetchLocationByIp();

  WiFiClient client;
  HTTPClient http;
  http.setTimeout(5000);
  char url[160];
  snprintf(url, sizeof(url),
    "http://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m,weather_code,is_day",
    weather.lat, weather.lon);

  if (!http.begin(client, url)) return false;

  int code = http.GET();
  bool ok = false;
  if (code == HTTP_CODE_OK) {
    JsonDocument doc;
    if (!deserializeJson(doc, http.getString())) {
      JsonObject cur = doc["current"];
      if (!cur.isNull()) {
        weather.tempC = cur["temperature_2m"] | weather.tempC;
        weather.weatherCode = cur["weather_code"] | 0;
        weather.isDay = (cur["is_day"] | 1) != 0;
        weather.hasWeather = true;
        weatherDirty = true;
        ok = true;
      }
    }
  }
  http.end();
  weather.lastFetchMs = millis();
  return ok;
}

// ======================== Servidor HTTP (Não-Bloqueante) ========================
void sendCorsHeaders() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

void handleOptions() {
  sendCorsHeaders();
  server.send(204);
}

const char* screenNameStr(ActiveScreen s) {
  switch (s) {
    case SCR_MUSIC:    return "music";
    case SCR_DISCORD:  return "discord";
    case SCR_GAME:     return "game";
    case SCR_SYS:      return "sys";
    case SCR_POMODORO: return "pomodoro";
    case SCR_VOLUME:   return "volume";
    case SCR_NOTIFY:   return "notify";
    default:           return "clock";
  }
}

const char* viewNameStr(ViewOverride v) {
  switch (v) {
    case VIEW_SYS:      return "sys";
    case VIEW_CLOCK:    return "clock";
    case VIEW_MUSIC:    return "music";
    case VIEW_DISCORD:  return "discord";
    case VIEW_GAME:     return "game";
    case VIEW_POMODORO: return "pomodoro";
    default:            return "auto";
  }
}

bool isDiscordActive(unsigned long now) {
  return discord.active && (now - discord.lastUpdateMs <= ACTIVITY_TIMEOUT_MS);
}

bool isGameActive(unsigned long now) {
  return game.active && (now - game.lastUpdateMs <= ACTIVITY_TIMEOUT_MS);
}

bool isMusicPriorityActive(unsigned long now) {
  if (!track.active) return false;
  if (track.playing) {
    if (now - lastHttpActivityMs > PLAYING_DISCONNECT_MS) {
      track.playing = false;
      pausedSinceMs = now;
      return false;
    }
    return true;
  }
  unsigned long pauseLimit = (isDiscordActive(now) || isGameActive(now))
    ? PAUSED_YIELD_ACTIVITY_MS
    : PAUSED_IDLE_MS;
  if (pausedSinceMs > 0 && (now - pausedSinceMs > pauseLimit)) {
    return false;
  }
  return true;
}

ActiveScreen computeAutoScreen(unsigned long now) {
  // Ordem estrita de prioridade: 1. Música -> 2. Discord -> 3. Jogo -> 4. Relógio + Gato
  if (isMusicPriorityActive(now)) return SCR_MUSIC;
  if (isDiscordActive(now))       return SCR_DISCORD;
  if (isGameActive(now))          return SCR_GAME;
  return SCR_CLOCK;
}

ActiveScreen computeDesiredScreen(unsigned long now) {
  if (volHud.active) {
    if (now - volHud.startedMs >= 1800) volHud.active = false;
    else return SCR_VOLUME;
  }
  if (notify.active) {
    if (now - notify.startedMs >= notify.durationMs) {
      notify.active = false;
    } else {
      return SCR_NOTIFY;
    }
  }

  switch (viewOverride) {
    case VIEW_SYS:      return SCR_SYS;
    case VIEW_CLOCK:    return SCR_CLOCK;
    case VIEW_POMODORO: return SCR_POMODORO;
    case VIEW_MUSIC:
      if (isMusicPriorityActive(now)) return SCR_MUSIC;
      viewOverride = VIEW_AUTO;
      break;
    case VIEW_DISCORD:
      if (isDiscordActive(now)) return SCR_DISCORD;
      viewOverride = VIEW_AUTO;
      break;
    case VIEW_GAME:
      if (isGameActive(now)) return SCR_GAME;
      viewOverride = VIEW_AUTO;
      break;
    case VIEW_AUTO:
    default:
      break;
  }

  return computeAutoScreen(now);
}

void cycleNextView(unsigned long now) {
  // Monta lista ordenada das telas distintas disponíveis agora (sem repetir!)
  ViewOverride ring[5];
  int count = 0;
  if (isMusicPriorityActive(now)) ring[count++] = VIEW_MUSIC;
  if (isDiscordActive(now))       ring[count++] = VIEW_DISCORD;
  if (isGameActive(now))          ring[count++] = VIEW_GAME;
  ring[count++] = VIEW_SYS;
  ring[count++] = VIEW_CLOCK;

  // Mapeia a tela atualmente visível para encontrar o próximo índice
  ViewOverride curAsView = VIEW_CLOCK;
  if (currentScreen == SCR_MUSIC)        curAsView = VIEW_MUSIC;
  else if (currentScreen == SCR_DISCORD) curAsView = VIEW_DISCORD;
  else if (currentScreen == SCR_GAME)    curAsView = VIEW_GAME;
  else if (currentScreen == SCR_SYS)     curAsView = VIEW_SYS;
  else                                   curAsView = VIEW_CLOCK;

  int curIdx = -1;
  for (int i = 0; i < count; i++) {
    if (ring[i] == curAsView) { curIdx = i; break; }
  }
  int nextIdx = (curIdx + 1) % count;
  ViewOverride chosen = ring[nextIdx];

  // Se voltou exatamente para a tela de maior prioridade do AUTO, reativa VIEW_AUTO!
  ActiveScreen autoTarget = computeAutoScreen(now);
  bool matchesAuto =
    (chosen == VIEW_MUSIC   && autoTarget == SCR_MUSIC)   ||
    (chosen == VIEW_DISCORD && autoTarget == SCR_DISCORD) ||
    (chosen == VIEW_GAME    && autoTarget == SCR_GAME)    ||
    (chosen == VIEW_CLOCK   && autoTarget == SCR_CLOCK);

  viewOverride = matchesAuto ? VIEW_AUTO : chosen;
}

void handlePing() {
  sendCorsHeaders();
  String json = String("{\"ok\":true,\"device\":\"deskhub-esp\",\"version\":\"2.9.0\",\"res\":\"160x128\",\"ip\":\"") +
    WiFi.localIP().toString() +
    "\",\"ssid\":\"" + WiFi.SSID() +
    "\",\"rssi\":" + String(WiFi.RSSI()) +
    ",\"uptime\":" + String(millis() / 1000) +
    ",\"reconnects\":" + String(dhWifiReconnectCount) +
    ",\"btOn\":" + (gear.btOn ? "true" : "false") +
    ",\"btBat\":" + String(gear.btBat) +
    ",\"micMuted\":" + (gear.micMuted ? "true" : "false") +
    ",\"screen\":\"" + screenNameStr(currentScreen) +
    "\",\"view\":\"" + viewNameStr(viewOverride) + "\"}";
  server.send(200, "application/json", json);
}

void handleGear() {
  sendCorsHeaders();
  if (!server.hasArg("plain")) { server.send(400, "application/json", "{}"); return; }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) { server.send(400, "application/json", "{}"); return; }
  bool newBt  = doc["btOn"] | false;
  int  newBat = doc["btBat"] | -1;
  bool newMic = doc["micMuted"] | false;
  bool changed = (newBt != gear.btOn) || (newBat != gear.btBat) || (newMic != gear.micMuted);

  gear.btOn     = newBt;
  gear.btName   = String(doc["btName"] | "Fone BT");
  gear.btBat    = newBat;
  gear.micMuted = newMic;

  if (gear.hasPrevBt && (gear.btOn != gear.prevBtOn)) {
    notify.app = "bt";
    notify.appName = gear.btOn ? "Bluetooth" : "BT Off";
    notify.title = gear.btName;
    if (gear.btOn) {
      notify.body = (gear.btBat >= 0) ? ("Conectado • " + String(gear.btBat) + "%") : String("Fone conectado!");
    } else {
      notify.body = "Fone desconectado";
    }
    notify.durationMs = 3000;
    notify.startedMs = millis();
    notify.active = true;
    needNotifyDraw = true;
  }
  gear.prevBtOn = gear.btOn;
  gear.hasPrevBt = true;
  if (changed) needGearBadgeDraw = true;
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleVolume() {
  sendCorsHeaders();
  if (!server.hasArg("plain")) { server.send(400, "application/json", "{}"); return; }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) { server.send(400, "application/json", "{}"); return; }
  volHud.level = constrain(doc["level"] | 0, 0, 100);
  volHud.muted = doc["muted"] | false;
  volHud.startedMs = millis();
  volHud.active = true;
  needVolumeDraw = true;
  server.send(200, "application/json", "{\"ok\":true}");
}

void handlePomodoroCommand() {
  sendCorsHeaders();
  String act = server.hasArg("action") ? server.arg("action") : String("toggle");
  act.toLowerCase();
  if (act == "reset") {
    pomo.running = false;
    pomo.remSec = pomo.totalSec;
  } else if (act == "mode") {
    pomo.running = false;
    pomo.isBreak = !pomo.isBreak;
    pomo.totalSec = pomo.isBreak ? (5 * 60) : (25 * 60);
    pomo.remSec = pomo.totalSec;
  } else {
    pomo.running = !pomo.running;
    pomo.lastTickMs = millis();
  }
  viewOverride = VIEW_POMODORO;
  needPomoRedraw = true;
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleViewCommand() {
  sendCorsHeaders();
  String m = server.hasArg("mode") ? server.arg("mode") : String("");
  if (m.length() == 0 && server.hasArg("plain")) {
    JsonDocument doc;
    if (!deserializeJson(doc, server.arg("plain"))) {
      m = String(doc["mode"] | "");
    }
  }
  m.toLowerCase();
  unsigned long now = millis();

  // Debounce de 300ms apenas para comandos de toggle/ciclo (evita duplo clique/piscada)
  bool isToggleCmd = (m == "next" || m == "toggle_sys");
  if (isToggleCmd && (now - lastViewChangeMs < 300)) {
    String json = String("{\"ok\":true,\"debounced\":true,\"view\":\"") + viewNameStr(viewOverride) +
      "\",\"screen\":\"" + screenNameStr(computeDesiredScreen(now)) + "\"}";
    server.send(200, "application/json", json);
    return;
  }

  if (m == "auto") {
    viewOverride = VIEW_AUTO;
  } else if (m == "sys" || m == "pc") {
    viewOverride = VIEW_SYS;
  } else if (m == "clock" || m == "standby") {
    viewOverride = VIEW_CLOCK;
  } else if (m == "pomodoro") {
    viewOverride = VIEW_POMODORO;
  } else if (m == "music") {
    viewOverride = isMusicPriorityActive(now) ? VIEW_MUSIC : VIEW_AUTO;
  } else if (m == "discord") {
    viewOverride = isDiscordActive(now) ? VIEW_DISCORD : VIEW_AUTO;
  } else if (m == "game" || m == "steam") {
    viewOverride = isGameActive(now) ? VIEW_GAME : VIEW_AUTO;
  } else if (m == "toggle_sys") {
    viewOverride = (currentScreen == SCR_SYS || viewOverride == VIEW_SYS) ? VIEW_AUTO : VIEW_SYS;
  } else if (m == "next" || m == "cycle") {
    cycleNextView(now);
  }

  lastViewChangeMs = now;
  ActiveScreen nextScr = computeDesiredScreen(now);
  String json = String("{\"ok\":true,\"view\":\"") + viewNameStr(viewOverride) +
    "\",\"screen\":\"" + screenNameStr(nextScr) + "\"}";
  server.send(200, "application/json", json);
}

void handleNotify() {
  sendCorsHeaders();
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"missing body\"}");
    return;
  }

  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json", "{\"error\":\"invalid json\"}");
    return;
  }

  notify.app = String(doc["app"] | "windows");
  notify.app.toLowerCase();
  notify.appName = String(doc["appName"] | "Notificacao");
  notify.title = String(doc["title"] | "");
  notify.body = String(doc["body"] | "");
  unsigned long dur = doc["durationMs"] | 5500;
  notify.durationMs = constrain(dur, 2000UL, 12000UL);
  notify.startedMs = millis();
  notify.active = true;
  needNotifyDraw = true;

  server.send(200, "application/json", "{\"ok\":true}");
}

void handleActivity() {
  sendCorsHeaders();
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"missing body\"}");
    return;
  }

  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json", "{\"error\":\"invalid json\"}");
    return;
  }

  unsigned long now = millis();

  // Formato novo v2.5: recebe estado simultâneo de Discord E Jogo no mesmo JSON!
  if (doc["discord"].is<JsonObject>() || doc["game"].is<JsonObject>()) {
    if (doc["discord"].is<JsonObject>()) {
      JsonObject d = doc["discord"];
      bool dActive = d["active"] | false;
      if (!dActive) {
        discord.active = false;
      } else {
        String newCh   = String(d["channel"] | "Canal de Voz");
        String newSrv  = String(d["server"] | "Discord");
        bool newMuted  = d["muted"] | false;
        bool newDeaf   = d["deafened"] | false;
        bool newCam    = d["cam"] | false;
        int newElap    = d["elapsed"] | 0;
        int newCount   = d["memberCount"] | 0;
        String newMem  = String(d["membersText"] | "");
        String newAvH  = String(d["avatarHash"] | "");
        int newAvW     = d["avatarW"] | 152;
        int newAvHpx   = d["avatarH"] | 38;
        bool changed   = (!discord.active) || (newCh != discord.channel) ||
                         (newSrv != discord.server) || (newMuted != discord.muted) ||
                         (newDeaf != discord.deafened) || (newCam != discord.camActive) ||
                         (newCount != discord.memberCount) || (newMem != discord.membersText);
        discord.active = true;
        discord.channel = newCh;
        discord.server = newSrv;
        discord.muted = newMuted;
        discord.deafened = newDeaf;
        discord.camActive = newCam;
        discord.elapsed = newElap;
        discord.memberCount = newCount;
        discord.membersText = newMem;
        discord.avatarHash = newAvH;
        discord.avatarW = newAvW;
        discord.avatarH = newAvHpx;
        discord.lastUpdateMs = now;
        discord.lastTickMs = now;
        if (changed && currentScreen == SCR_DISCORD) {
          titleScrollOffset = 0;
          artistScrollOffset = 0;
          needDiscordReset = true;
        }
      }
    }

    if (doc["game"].is<JsonObject>()) {
      JsonObject g = doc["game"];
      bool gActive = g["active"] | false;
      bool prevGameActive = game.active;
      String prevGameTitle = game.title;
      if (!gActive) {
        game.active = false;
      } else {
        String newTitle = String(g["title"] | "");
        String newPlat  = String(g["platform"] | "Steam");
        String newHash  = String(g["coverHash"] | "");
        int newSize     = constrain(g["coverSize"] | MAX_COVER_DIM, 48, MAX_COVER_DIM);
        int newElap     = g["elapsed"] | 0;
        int newHrs      = g["totalHours"] | 0;
        int newAchU     = g["achUnlocked"] | 0;
        int newAchT     = g["achTotal"] | 0;
        bool changed    = (!game.active) || (newTitle != game.title) || (newPlat != game.platform);
        game.active = true;
        game.title = newTitle;
        game.platform = newPlat;
        game.elapsed = newElap;
        game.totalHours = newHrs;
        game.achUnlocked = newAchU;
        game.achTotal = newAchT;
        game.coverHash = newHash;
        game.coverSize = newSize;
        game.lastUpdateMs = now;
        game.lastTickMs = now;
        if (changed && currentScreen == SCR_GAME) {
          titleScrollOffset = 0;
          artistScrollOffset = 0;
          needGameReset = true;
        }
      }
      if ((prevGameActive != game.active || prevGameTitle != game.title) && currentScreen == SCR_DISCORD) {
        needDiscordReset = true;
      }
    }
  } else {
    // Fallback compatível com formato legado v2.2
    bool active = doc["active"] | false;
    if (!active) {
      discord.active = false;
      game.active = false;
    } else {
      String t = String(doc["type"] | "steam");
      if (t == "discord") {
        discord.active = true;
        discord.channel = String(doc["title"] | "Canal de Voz");
        discord.server = String(doc["subtitle"] | "Discord");
        discord.elapsed = doc["elapsed"] | 0;
        discord.lastUpdateMs = now;
        discord.lastTickMs = now;
      } else {
        game.active = true;
        game.title = String(doc["title"] | "");
        game.platform = String(doc["subtitle"] | "Steam");
        game.elapsed = doc["elapsed"] | 0;
        game.coverHash = String(doc["coverHash"] | "");
        game.coverSize = constrain(doc["coverSize"] | MAX_COVER_DIM, 48, MAX_COVER_DIM);
        game.lastUpdateMs = now;
        game.lastTickMs = now;
      }
    }
  }

  // Prioridade do buffer de imagem: 1. Musica -> 2. Avatares Discord -> 3. Capa Jogo
  bool musicUsingCover = isMusicPriorityActive(now);
  bool needDiscordAvatars = (!musicUsingCover) && discord.active && (discord.avatarHash.length() > 0) &&
    (!hasCoverData || storedCoverHash != discord.avatarHash);
  bool needCover = (!musicUsingCover) && (!discord.active) && game.active && (game.coverHash.length() > 0) &&
    (!hasCoverData || storedCoverHash != game.coverHash || storedCoverW != game.coverSize);

  String resp = String("{\"ok\":true,\"needDiscordAvatars\":") + (needDiscordAvatars ? "true" : "false") +
    ",\"needCover\":" + (needCover ? "true" : "false") +
    ",\"screen\":\"" + screenNameStr(computeDesiredScreen(now)) + "\"}";
  server.send(200, "application/json", resp);
}

void handleSysStats() {
  sendCorsHeaders();
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"missing body\"}");
    return;
  }

  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json", "{\"error\":\"invalid json\"}");
    return;
  }

  sysStats.cpu = constrain(doc["cpu"] | 0, 0, 100);
  sysStats.ram = constrain(doc["ram"] | 0, 0, 100);
  sysStats.gpu = constrain(doc["gpu"] | 0, 0, 100);
  sysStats.gpuTemp = doc["gpuTemp"] | 0;
  sysStats.valid = true;
  sysStats.lastUpdateMs = millis();

  // Telemetria pura: NUNCA altera viewOverride (evita brigas/piscadas ao trocar tela!)
  if (currentScreen == SCR_SYS) {
    needSysRedraw = true;
  }

  server.send(200, "application/json", "{\"ok\":true}");
}

void handleCatCommand() {
  sendCorsHeaders();
  String act = server.hasArg("action") ? server.arg("action") : String("pet");
  act.toLowerCase();

  CatAction chosen = CAT_PET;
  if (act == "call" || act == "meow") {
    chosen = CAT_MEOW;
    cat.x = 56;
    cat.facingLeft = false;
  } else if (act == "play" || act == "ball") {
    chosen = CAT_PLAY;
  } else if (act == "butterfly") {
    chosen = CAT_BUTTERFLY;
  } else if (act == "spin") {
    chosen = CAT_SPIN;
  } else if (act == "sleep") {
    chosen = CAT_SLEEP;
  } else if (act == "jump") {
    chosen = CAT_JUMP;
  } else if (act == "stretch") {
    chosen = CAT_STRETCH;
  } else {
    chosen = CAT_PET;
  }

  if (currentScreen == SCR_CLOCK) {
    startCatAction(chosen);
    updateCatAnimation();
  }

  server.send(200, "application/json", "{\"ok\":true,\"action\":\"" + act + "\"}");
}

void handleTrack() {
  sendCorsHeaders();
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"missing body\"}");
    return;
  }

  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json", "{\"error\":\"invalid json\"}");
    return;
  }

  lastHttpActivityMs = millis();

  const char* modeRaw = doc["displayMode"] | "full";
  DisplayMode newMode = parseDisplayMode(modeRaw);
  bool modeChanged = (newMode != track.mode);

  // Se o usuário escolheu explicitamente "7. Monitor de PC" na extensão (ou saiu dele), respeita via viewOverride
  if (modeChanged) {
    if (newMode == MODE_SYS) {
      viewOverride = VIEW_SYS;
    } else if (track.mode == MODE_SYS && viewOverride == VIEW_SYS) {
      viewOverride = VIEW_AUTO;
    }
    track.mode = newMode;
  }

  bool active = doc["active"] | false;
  if (!active) {
    track.active = false;
    track.playing = false;
    server.send(200, "application/json", "{\"ok\":true,\"state\":\"inactive\",\"needCover\":false}");
    return;
  }

  const char* titleAsciiRaw  = doc["titleAscii"] | "";
  const char* titleRaw       = doc["title"] | "Sem titulo";
  const char* artistAsciiRaw = doc["artistAscii"] | "";
  const char* artistRaw      = doc["artist"] | "YouTube Music";
  const char* lyricCurRaw    = doc["lyricLine"] | "";
  const char* lyricNextRaw   = doc["lyricNext"] | "";
  const char* sourceRaw      = doc["source"] | "ytm";

  String newTitle  = (titleAsciiRaw[0] != '\0') ? String(titleAsciiRaw) : String(titleRaw);
  String newArtist = (artistAsciiRaw[0] != '\0') ? String(artistAsciiRaw) : String(artistRaw);
  String newLyricC = String(lyricCurRaw);
  String newLyricN = String(lyricNextRaw);
  String newCoverHash = String(doc["coverHash"] | "");
  int newCoverSize = constrain(doc["coverSize"] | MAX_COVER_DIM, 48, MAX_COVER_DIM);
  bool newPlaying  = doc["playing"] | false;
  bool newSpotify  = (strcmp(sourceRaw, "spotify") == 0);
  int newPos       = doc["position"] | 0;
  int newDur       = doc["duration"] | 0;

  bool titleChanged   = (newTitle != track.title);
  bool artistChanged  = (newArtist != track.artist);
  bool lyricChanged   = (newLyricC != track.lyricCurrent) || (newLyricN != track.lyricNext);
  bool sourceChanged  = (newSpotify != track.isSpotify);
  bool sizeChanged    = (newCoverSize != track.coverSize);

  if (!newPlaying) {
    if (track.playing || pausedSinceMs == 0) pausedSinceMs = millis();
  } else {
    pausedSinceMs = 0;
  }

  track.active       = true;
  track.playing      = newPlaying;
  track.isSpotify    = newSpotify;
  track.title        = newTitle;
  track.artist       = newArtist;
  track.lyricCurrent = newLyricC;
  track.lyricNext    = newLyricN;
  track.position     = newPos;
  track.duration     = newDur;
  track.coverHash    = newCoverHash;
  track.coverSize    = newCoverSize;
  lastTickMs         = millis();

  bool needCover = (newCoverHash.length() > 0) &&
    (!hasCoverData || storedCoverHash != newCoverHash || storedCoverW != newCoverSize);

  if (currentScreen != SCR_MUSIC) {
    // Não mexe na tela diretamente se o usuário estiver em outra tela fixa ou transição
    String resp = String("{\"ok\":true,\"needCover\":") + (needCover ? "true" : "false") + "}";
    server.send(200, "application/json", resp);
    return;
  }

  if (titleChanged || modeChanged) {
    titleScrollOffset = 0;
    titlePauseUntilMs = millis() + 1800;
  }
  if (artistChanged || modeChanged) {
    artistScrollOffset = 0;
    artistPauseUntilMs = millis() + 1800;
  }

  if (modeChanged || sourceChanged) {
    needModeReset = true;
  } else {
    switch (track.mode) {
      case MODE_FULL:
        needHeaderRedraw = true;
        if (titleChanged)  needTitleRedraw = true;
        if (artistChanged) needArtistRedraw = true;
        if (sizeChanged || newCoverHash.length() == 0) {
          if (newCoverHash.length() == 0) hasCoverData = false;
          needCoverRedraw = true;
        }
        break;
      case MODE_SPIN:
        needRingRedraw = true;
        break;
      case MODE_VINYL:
        needRingRedraw = true;
        if (titleChanged)  needTitleRedraw = true;
        if (artistChanged) needArtistRedraw = true;
        break;
      case MODE_ART:
        needHeaderRedraw = true;
        if (titleChanged) needTitleRedraw = true;
        if (sizeChanged)  needCoverRedraw = true;
        break;
      case MODE_EQ:
        needHeaderRedraw = true;
        if (titleChanged)  needTitleRedraw = true;
        if (artistChanged) needArtistRedraw = true;
        break;
      case MODE_LYRICS:
        if (titleChanged) needTitleRedraw = true;
        if (titleChanged || artistChanged || lyricChanged) needLyricsRedraw = true;
        needHeaderRedraw = true;
        break;
      case MODE_SYS:
        break;
    }
  }

  String resp = String("{\"ok\":true,\"needCover\":") + (needCover ? "true" : "false") + "}";
  server.send(200, "application/json", resp);
}

void handleCoverUpload() {
  HTTPUpload& upload = server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    int reqW = server.hasArg("w") ? server.arg("w").toInt() : track.coverSize;
    int reqH = server.hasArg("h") ? server.arg("h").toInt() : reqW;
    reqW = constrain(reqW, 16, SCREEN_W);
    reqH = constrain(reqH, 16, SCREEN_H);
    // Garante que cabe no coverBuf (82*82 = 6724 pixels -> suporta 82x82 e 152x38!)
    while ((long)reqW * reqH > (long)MAX_COVER_DIM * MAX_COVER_DIM && reqH > 16) reqH--;
    uploadW = reqW;
    uploadH = reqH;
    uploadRow = 0;
    uploadCol = 0;
    uploadHasHiByte = false;
    coverUploadActive = true;
    lastHttpActivityMs = millis();
  } else if (upload.status == UPLOAD_FILE_WRITE && coverUploadActive) {
    const uint8_t* data = upload.buf;
    const size_t len = upload.currentSize;
    for (size_t i = 0; i < len && uploadRow < uploadH; i++) {
      if (!uploadHasHiByte) {
        uploadHiByte = data[i];
        uploadHasHiByte = true;
      } else {
        coverBuf[uploadRow * uploadW + uploadCol] = ((uint16_t)uploadHiByte << 8) | data[i];
        uploadHasHiByte = false;
        uploadCol++;
        if (uploadCol >= uploadW) {
          uploadCol = 0;
          uploadRow++;
        }
      }
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    coverUploadActive = false;
    if (uploadRow >= uploadH) {
      storedCoverW = uploadW;
      storedCoverH = uploadH;
      hasCoverData = true;
      storedCoverHash = server.hasArg("hash") ? server.arg("hash") : track.coverHash;

      if (currentScreen == SCR_MUSIC) {
        if (track.mode == MODE_SPIN) {
          needSpinFrame = true;
          needRingRedraw = true;
        } else if (track.mode == MODE_FULL || track.mode == MODE_ART) {
          needCoverRedraw = true;
        }
      } else if (currentScreen == SCR_GAME) {
        needCoverRedraw = true;
      } else if (currentScreen == SCR_DISCORD && storedCoverHash.startsWith("dc_")) {
        needCoverRedraw = true;
      }
    }
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    coverUploadActive = false;
  }
}

void handleCoverComplete() {
  sendCorsHeaders();
  server.send(200, "application/json", "{\"ok\":true}");
}

// ======================== Conexão Wi-Fi Comercial (EEPROM + Fallback + Captive Portal) ========================
const DhWifiFallback WIFI_FALLBACKS[] = {
  { WIFI_SSID_1, WIFI_PASSWORD_1 },
  { WIFI_SSID_1, WIFI_PASSWORD_1B },
  { WIFI_SSID_2, WIFI_PASSWORD_2 }
};
constexpr size_t WIFI_FALLBACK_COUNT = sizeof(WIFI_FALLBACKS) / sizeof(WIFI_FALLBACKS[0]);

void renderWifiPortalScreen(const String& statusMsg = "") {
  tft.fillScreen(COL_BG);
  tft.fillRect(0, 0, SCREEN_W, 3, COL_CYAN);
  drawCenteredLine("CONFIGURAR WI-FI", 0, 9, COL_CYAN, 1, 25);
  tft.drawFastHLine(8, 22, 144, COL_FRAME);

  drawCenteredLine("1. Conecte na rede:", 0, 30, COL_MUTED, 1, 25);
  tft.fillRoundRect(10, 42, 140, 20, 4, 0x10A2);
  tft.drawRoundRect(10, 42, 140, 20, 4, COL_CYAN);
  drawCenteredLine(dhWifiApName, 0, 48, COL_TEXT, 1, 22);

  drawCenteredLine("2. Acesse no celular:", 0, 70, COL_MUTED, 1, 25);
  drawCenteredLine("http://192.168.4.1", 0, 84, COL_SPOTIFY, 1, 25);

  String st = statusMsg.length() > 0 ? statusMsg : String("Aguardando configuracao...");
  drawCenteredLine(st, 0, 108, (statusMsg.length() > 0) ? COL_ACCENT : COL_TIME, 1, 25);
}

void bootUiProgressBridge(const String& l1, const String& l2, int pct) {
  String s2 = l2;
  if (s2.length() > 22) s2 = s2.substring(0, 22);
  drawBootStatus(l1, s2, pct);
}

bool connectWiFi() {
  bootFrameDrawn = false;
  drawBootStatus("Buscando Wi-Fi...", "Iniciando DeskHub v2.8", 12);
  if (dhWifiConnectSavedOrFallback(WIFI_FALLBACKS, WIFI_FALLBACK_COUNT, bootUiProgressBridge, MDNS_HOSTNAME)) {
    Serial.printf("\nDeskHub conectado em \"%s\" | IP: %s\n",
      WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
    return true;
  }
  Serial.println("\nNenhuma rede conectada -> iniciando Captive Portal DeskHub-Setup");
  dhWifiStartPortal("DeskHub-Setup");
  renderWifiPortalScreen();
  return false;
}

void registerAllHttpRoutes() {
  server.on("/ping", HTTP_GET, handlePing);
  server.on("/ping", HTTP_OPTIONS, handleOptions);
  server.on("/track", HTTP_POST, handleTrack);
  server.on("/track", HTTP_OPTIONS, handleOptions);
  server.on("/cover", HTTP_POST, handleCoverComplete, handleCoverUpload);
  server.on("/cover", HTTP_OPTIONS, handleOptions);
  server.on("/notify", HTTP_POST, handleNotify);
  server.on("/notify", HTTP_OPTIONS, handleOptions);
  server.on("/activity", HTTP_POST, handleActivity);
  server.on("/activity", HTTP_OPTIONS, handleOptions);
  server.on("/sysstats", HTTP_POST, handleSysStats);
  server.on("/sysstats", HTTP_OPTIONS, handleOptions);
  server.on("/gear", HTTP_POST, handleGear);
  server.on("/gear", HTTP_OPTIONS, handleOptions);
  server.on("/view", HTTP_POST, handleViewCommand);
  server.on("/view", HTTP_GET, handleViewCommand);
  server.on("/view", HTTP_OPTIONS, handleOptions);
  server.on("/volume", HTTP_POST, handleVolume);
  server.on("/volume", HTTP_OPTIONS, handleOptions);
  server.on("/pomodoro", HTTP_POST, handlePomodoroCommand);
  server.on("/pomodoro", HTTP_GET, handlePomodoroCommand);
  server.on("/pomodoro", HTTP_OPTIONS, handleOptions);
  server.on("/cat", HTTP_POST, handleCatCommand);
  server.on("/cat", HTTP_GET, handleCatCommand);
  server.on("/cat", HTTP_OPTIONS, handleOptions);
  dhWifiRegisterRoutes(server);
}

// ======================== Setup & Loop ========================
void setup() {
  Serial.begin(115200);
  delay(100);
  randomSeed(micros() ^ ESP.getCycleCount());

  dhWifiInitEeprom();
  initCircleMask();

  tft.initR(TFT_TAB_TYPE);
  tft.setSPISpeed(27000000);
  tft.setRotation(DISPLAY_ROTATION);
  tft.setTextWrap(false);
  tft.fillScreen(COL_BG);

  registerAllHttpRoutes();
  bool wifiOk = connectWiFi();
  server.begin();
  Serial.println("DeskHub Display v2.8 HTTP iniciado na porta 80 (/wifi ativo).");

  if (wifiOk) {
    drawBootStatus("Online!", WiFi.localIP().toString(), 82);
    syncNtpClock();
    fetchLocationByIp();
    fetchWeatherNow();
    drawBootStatus("Pronto!", WiFi.localIP().toString(), 100);
    delay(900);
    enterClockScreen();
  }
}

void loop() {
  server.handleClient();
  if (dhWifiPortalActive) dhDnsServer.processNextRequest();
  else MDNS.update();

  // Troca de Wi-Fi solicitada via /wifi/save
  if (dhWifiPendingConnect && millis() >= dhWifiActionAtMs) {
    dhWifiPendingConnect = false;
    bootFrameDrawn = false;
    bool ok = dhWifiTryConnectSingle(dhWifiPendingSsid.c_str(), dhWifiPendingPass.c_str(), 12000, bootUiProgressBridge, 25);
    if (ok) {
      dhWifiStopPortal();
      if (MDNS.begin(MDNS_HOSTNAME)) MDNS.addService("http", "tcp", 80);
      drawBootStatus("Wi-Fi Conectado!", WiFi.localIP().toString(), 90);
      syncNtpClock();
      fetchLocationByIp();
      fetchWeatherNow();
      drawBootStatus("Novo IP:", WiFi.localIP().toString(), 100);
      delay(2200);
      enterClockScreen();
    } else if (dhWifiPortalActive) {
      renderWifiPortalScreen("Falha: confira senha");
    } else {
      dhWifiStartPortal("DeskHub-Setup");
      renderWifiPortalScreen("Falha ao conectar");
    }
    return;
  }

  // Modo Portal AP sob demanda (/wifi/portal)
  if (dhWifiPendingPortal && millis() >= dhWifiActionAtMs) {
    dhWifiPendingPortal = false;
    dhWifiStartPortal("DeskHub-Setup");
    renderWifiPortalScreen("Portal ativado!");
    return;
  }

  if (dhWifiPortalActive) {
    if (dhWifiShouldAutoRetryFromPortal(WIFI_FALLBACKS, WIFI_FALLBACK_COUNT)) {
      bootFrameDrawn = false;
      if (dhWifiConnectSavedOrFallback(WIFI_FALLBACKS, WIFI_FALLBACK_COUNT, bootUiProgressBridge, MDNS_HOSTNAME, 1)) {
        dhWifiStopPortal();
        syncNtpClock();
        fetchWeatherNow();
        enterClockScreen();
      } else {
        renderWifiPortalScreen();
      }
    }
    return;
  }

  if (dhWifiNeedsHardReconnect()) {
    if (connectWiFi()) {
      enterClockScreen();
    }
    return;
  }

  unsigned long now = millis();

  // Ticker independente do Pomodoro em segundo plano
  if (pomo.running && (now - pomo.lastTickMs >= 1000)) {
    pomo.lastTickMs = now;
    if (pomo.remSec > 0) {
      pomo.remSec--;
      if (currentScreen == SCR_POMODORO) { drawPomoRingV2(false); drawPomoDigitsV2(); }
    } else {
      pomo.running = false;
      notify.app = "pc"; notify.appName = "Pomodoro";
      notify.title = pomo.isBreak ? "Pausa encerrada!" : "Foco concluido!";
      notify.body = pomo.isBreak ? "Hora de voltar ao foco." : "Hora de descansar 5 min!";
      notify.durationMs = 5500; notify.startedMs = now; notify.active = true; needNotifyDraw = true;
    }
  }

  ActiveScreen desired = computeDesiredScreen(now);

  // Transição limpa e única entre telas
  if (desired != currentScreen) {
    currentScreen = desired;
    switch (desired) {
      case SCR_VOLUME:
        needVolumeDraw = false;
        renderVolumeHud(true);
        return;
      case SCR_POMODORO:
        needPomoRedraw = false;
        renderPomodoroScreenV2();
        return;
      case SCR_NOTIFY:
        needNotifyDraw = false;
        renderNotifyOverlay();
        return;
      case SCR_CLOCK:
        enterClockScreen();
        return;
      case SCR_MUSIC:
        titleScrollOffset = 0;
        artistScrollOffset = 0;
        titlePauseUntilMs = now + 1800;
        artistPauseUntilMs = now + 1800;
        needModeReset = true;
        break;
      case SCR_DISCORD:
        titleScrollOffset = 0;
        artistScrollOffset = 0;
        titlePauseUntilMs = now + 1800;
        artistPauseUntilMs = now + 1800;
        needDiscordReset = true;
        break;
      case SCR_GAME:
        titleScrollOffset = 0;
        artistScrollOffset = 0;
        titlePauseUntilMs = now + 1800;
        artistPauseUntilMs = now + 1800;
        needGameReset = true;
        break;
      case SCR_SYS:
        needSysRedraw = false;
        renderSysMonitorScreen(true);
        return;
    }
  }

  // ---- Overlay de Volume HUD (~1.8s) ----
  if (currentScreen == SCR_VOLUME) {
    if (needVolumeDraw) { needVolumeDraw = false; renderVolumeHud(false); }
    return;
  }

  // ---- Tela Pomodoro Focus ----
  if (currentScreen == SCR_POMODORO) {
    if (needPomoRedraw) { needPomoRedraw = false; renderPomodoroScreenV2(); }
    return;
  }

  // ---- Overlay de Notificação (~5s) ----
  if (currentScreen == SCR_NOTIFY) {
    if (needNotifyDraw) {
      needNotifyDraw = false;
      renderNotifyOverlay();
    } else {
      updateNotifyCountdownBar();
    }
    return;
  }

  // ---- Tela Monitor de PC (CPU / RAM / GPU — Zero Flicker) ----
  if (currentScreen == SCR_SYS) {
    if (needSysRedraw) {
      needSysRedraw = false;
      renderSysMonitorScreen(false);
    } else {
      drawSysFooterDots(false);
    }
    return;
  }

  // ---- Tela Prioridade 2: Discord Call ----
  if (currentScreen == SCR_DISCORD) {
    if (needDiscordReset) {
      needDiscordReset = false;
      needCoverRedraw = false;
      renderDiscordScreen();
      return;
    }
    if (needCoverRedraw) {
      needCoverRedraw = false;
      drawDiscordAvatarStrip();
    }
    updateDiscordVoiceWave(false);
    if (now - discord.lastTickMs >= 1000) {
      discord.lastTickMs = now;
      discord.elapsed++;
      drawDiscordTimerOnly();
    }
    if (now - lastScrollMs >= 240) {
      lastScrollMs = now;
      String chName = discord.channel.length() > 0 ? discord.channel : String("Canal de Voz");
      String srvName = discord.server.length() > 0 ? discord.server : String("Discord");
      if ((int)chName.length() > FULL_MAX_CHARS && now >= titlePauseUntilMs) {
        titleScrollOffset++;
        if (titleScrollOffset >= (int)chName.length() + 7) { titleScrollOffset = 0; titlePauseUntilMs = now + 1800; }
        drawCenteredLine(chName, titleScrollOffset, 26, COL_TEXT, 1, FULL_MAX_CHARS);
      }
      if ((int)srvName.length() > FULL_MAX_CHARS && now >= artistPauseUntilMs) {
        artistScrollOffset++;
        if (artistScrollOffset >= (int)srvName.length() + 7) { artistScrollOffset = 0; artistPauseUntilMs = now + 1800; }
        drawCenteredLine(srvName, artistScrollOffset, 39, COL_DISCORD2, 1, FULL_MAX_CHARS);
      }
    }
    return;
  }

  // ---- Tela Prioridade 3: Jogo (Steam / PC Game) ----
  if (currentScreen == SCR_GAME) {
    if (needGameReset) {
      needGameReset = false;
      needCoverRedraw = false;
      renderGameScreen();
      return;
    }
    if (needCoverRedraw) {
      needCoverRedraw = false;
      drawGameCover();
    }
    if (now - game.lastTickMs >= 1000) {
      game.lastTickMs = now;
      game.elapsed++;
      drawGameHeaderStats(false);
      drawGameSubtitle(false);
    }
    if (now - lastScrollMs >= 240) {
      lastScrollMs = now;
      if ((int)game.title.length() > FULL_MAX_CHARS && now >= titlePauseUntilMs) {
        titleScrollOffset++;
        if (titleScrollOffset >= (int)game.title.length() + 7) { titleScrollOffset = 0; titlePauseUntilMs = now + 1800; }
        drawCenteredLine(game.title, titleScrollOffset, TITLE_Y, COL_TEXT, 1, FULL_MAX_CHARS);
      }
    }
    return;
  }

  // ---- Tela de Descanso (Relógio + Dia EN + Clima + Gato + Mini Icone BT) ----
  if (currentScreen == SCR_CLOCK) {
    drawClockDigits(false);
    if (weatherDirty) drawDateAndWeatherBar();
    else if (needGearBadgeDraw) { needGearBadgeDraw = false; drawMiniClockBtBadge(); }
    updateCatAnimation();

    unsigned long interval = weather.hasWeather ? WEATHER_REFRESH_MS : WEATHER_RETRY_MS;
    if (now - weather.lastFetchMs >= interval) {
      fetchWeatherNow();
      drawDateAndWeatherBar();
    }
    return;
  }

  // ---- Tela Prioridade 1: Música (6 modos) ----
  if (needModeReset) {
    needModeReset = false;
    needHeaderRedraw = needTitleRedraw = needArtistRedraw = false;
    needCoverRedraw = needLyricsRedraw = needSpinFrame = needRingRedraw = false;

    DisplayMode renderMode = (track.mode == MODE_SYS) ? MODE_FULL : track.mode;
    switch (renderMode) {
      case MODE_FULL:   renderFullLayout(); break;
      case MODE_SPIN:
        tft.fillScreen(COL_BG);
        lastRingDeg = -1;
        drawCircularRing(DISC_CX, DISC_CY, RING_R_IN, RING_R_OUT, true);
        drawPlayerLogo(11, 11, 6);
        if (hasMusicCoverReady()) renderSpinFrame();
        break;
      case MODE_VINYL:  renderVinylLayout(); break;
      case MODE_ART:    renderArtLayout(); break;
      case MODE_EQ:     renderEqLayout(); break;
      case MODE_LYRICS: renderLyricsLayout(); break;
      case MODE_SYS:    break;
    }
    return;
  }

  // ---- Ticker local de 1s para progresso suave ----
  bool tickedSecond = false;
  if (track.active && track.playing && (now - lastTickMs >= 1000)) {
    lastTickMs = now;
    if (track.duration > 0 && track.position < track.duration) {
      track.position++;
      tickedSecond = true;
    }
  }

  // ---- Atualizações por Modo ----
  DisplayMode activeMusicMode = (track.mode == MODE_SYS) ? MODE_FULL : track.mode;
  switch (activeMusicMode) {
    case MODE_SPIN: {
      if (needRingRedraw || tickedSecond) {
        needRingRedraw = false;
        drawCircularRing(DISC_CX, DISC_CY, RING_R_IN, RING_R_OUT, false);
      }
      bool dueFrame = track.playing && hasMusicCoverReady() && (now - lastSpinMs >= SPIN_FRAME_MS);
      if (needSpinFrame || dueFrame) {
        if (dueFrame) {
          spinAngleRad += SPIN_STEP_RAD;
          if (spinAngleRad >= 6.2831853f) spinAngleRad -= 6.2831853f;
        }
        lastSpinMs = now;
        needSpinFrame = false;
        renderSpinFrame();
      }
      break;
    }

    case MODE_VINYL: {
      if (needRingRedraw || tickedSecond) {
        needRingRedraw = false;
        drawCircularRing(VINYL_CX, VINYL_CY, VINYL_RING_IN, VINYL_RING_OUT, false);
      }
      if (needTitleRedraw)  { needTitleRedraw = false;  drawCenteredLine(track.title, titleScrollOffset, 98, COL_TEXT, 1, 25); }
      if (needArtistRedraw) { needArtistRedraw = false; drawCenteredLine(track.artist, artistScrollOffset, 113, COL_MUTED, 1, 25); }

      bool dueFrame = track.playing && (now - lastSpinMs >= VINYL_FRAME_MS);
      if (needSpinFrame || dueFrame) {
        if (dueFrame) {
          spinAngleRad += SPIN_STEP_RAD;
          if (spinAngleRad >= 6.2831853f) spinAngleRad -= 6.2831853f;
        }
        lastSpinMs = now;
        needSpinFrame = false;
        renderGraphicVinylFrame();
      }

      if (now - lastScrollMs >= 240) {
        lastScrollMs = now;
        if ((int)track.title.length() > 25 && now >= titlePauseUntilMs) {
          titleScrollOffset++;
          if (titleScrollOffset >= (int)track.title.length() + 7) { titleScrollOffset = 0; titlePauseUntilMs = now + 1800; }
          drawCenteredLine(track.title, titleScrollOffset, 98, COL_TEXT, 1, 25);
        }
        if ((int)track.artist.length() > 25 && now >= artistPauseUntilMs) {
          artistScrollOffset++;
          if (artistScrollOffset >= (int)track.artist.length() + 7) { artistScrollOffset = 0; artistPauseUntilMs = now + 1800; }
          drawCenteredLine(track.artist, artistScrollOffset, 113, COL_MUTED, 1, 25);
        }
      }
      break;
    }

    case MODE_FULL:
      if (needHeaderRedraw || tickedSecond) { needHeaderRedraw = false; drawTopBarAndStatus(); }
      if (needCoverRedraw)  { needCoverRedraw = false;  drawSquareCover(); }
      if (needTitleRedraw)  { needTitleRedraw = false;  drawCenteredLine(track.title, titleScrollOffset, TITLE_Y, COL_TEXT); }
      if (needArtistRedraw) { needArtistRedraw = false; drawCenteredLine(track.artist, artistScrollOffset, ARTIST_Y, COL_MUTED); }
      if (now - lastScrollMs >= 240) {
        lastScrollMs = now;
        if ((int)track.title.length() > FULL_MAX_CHARS && now >= titlePauseUntilMs) {
          titleScrollOffset++;
          if (titleScrollOffset >= (int)track.title.length() + 7) { titleScrollOffset = 0; titlePauseUntilMs = now + 1800; }
          drawCenteredLine(track.title, titleScrollOffset, TITLE_Y, COL_TEXT);
        }
        if ((int)track.artist.length() > FULL_MAX_CHARS && now >= artistPauseUntilMs) {
          artistScrollOffset++;
          if (artistScrollOffset >= (int)track.artist.length() + 7) { artistScrollOffset = 0; artistPauseUntilMs = now + 1800; }
          drawCenteredLine(track.artist, artistScrollOffset, ARTIST_Y, COL_MUTED);
        }
      }
      break;

    case MODE_ART:
      if (needHeaderRedraw || tickedSecond) { needHeaderRedraw = false; drawArtProgressBar(); }
      if (needCoverRedraw) { needCoverRedraw = false; drawLargeArtCover(); }
      if (needTitleRedraw) { needTitleRedraw = false; drawCenteredLine(track.title, titleScrollOffset, 110, COL_TEXT, 1, 25); }
      if (now - lastScrollMs >= 240) {
        lastScrollMs = now;
        if ((int)track.title.length() > 25 && now >= titlePauseUntilMs) {
          titleScrollOffset++;
          if (titleScrollOffset >= (int)track.title.length() + 7) { titleScrollOffset = 0; titlePauseUntilMs = now + 1800; }
          drawCenteredLine(track.title, titleScrollOffset, 110, COL_TEXT, 1, 25);
        }
      }
      break;

    case MODE_EQ:
      if (needHeaderRedraw || tickedSecond) { needHeaderRedraw = false; drawEqFooter(); }
      if (needTitleRedraw)  { needTitleRedraw = false;  drawCenteredLine(track.title, titleScrollOffset, 8, COL_TEXT, 2, 12); }
      if (needArtistRedraw) { needArtistRedraw = false; drawCenteredLine(track.artist, artistScrollOffset, 30, COL_MUTED, 1, 25); }
      updateEqAnimation();
      if (now - lastScrollMs >= 260) {
        lastScrollMs = now;
        if ((int)track.title.length() > 12 && now >= titlePauseUntilMs) {
          titleScrollOffset++;
          if (titleScrollOffset >= (int)track.title.length() + 7) { titleScrollOffset = 0; titlePauseUntilMs = now + 1800; }
          drawCenteredLine(track.title, titleScrollOffset, 8, COL_TEXT, 2, 12);
        }
        if ((int)track.artist.length() > 25 && now >= artistPauseUntilMs) {
          artistScrollOffset++;
          if (artistScrollOffset >= (int)track.artist.length() + 7) { artistScrollOffset = 0; artistPauseUntilMs = now + 1800; }
          drawCenteredLine(track.artist, artistScrollOffset, 30, COL_MUTED, 1, 25);
        }
      }
      break;

    case MODE_LYRICS:
      if (needTitleRedraw) {
        needTitleRedraw = false;
        needHeaderRedraw = false;
        drawLyricsHeader(true);
      } else if (needHeaderRedraw || tickedSecond) {
        needHeaderRedraw = false;
        drawLyricsHeader(false);
      }
      if (needLyricsRedraw) {
        needLyricsRedraw = false;
        drawLyricsBodyOnly();
      }
      break;

    case MODE_SYS:
      break;
  }
}
