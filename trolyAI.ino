/*
 * TRO LY AI DE BAN - GIAI DOAN 2: NOI CHUYEN VOI GEMINI
 * ESP32 + micro INMP441 + loa MAX98357A + man 1.54" ST7789 (240x240)
 *
 *   GIU nut BOOT  -> mat "DANG NGHE" (mat xanh, cot song theo giong noi)
 *   THA nut       -> mat "SUY NGHI" (mat nhin len, dau ... chay)
 *   Gemini tra loi bang giong noi qua loa -> mat "DANG NOI" (mieng mo theo tieng)
 *   Chu Gemini noi hien o duoi man (bo dau)
 *   Dang noi ma bam nut -> ngat loi, hoi cau moi
 *
 * Dung Gemini Live API (WebSocket, am thanh 2 chieu).
 *
 * Thu vien (Library Manager):
 *   (KHONG can thu vien WebSockets nua - code tu doc WebSocket theo kieu luong)
 *   - Adafruit ST7735 and ST7789 Library, Adafruit GFX Library
 * Board: ESP32 Dev Module | Partition Scheme: Huge APP (3MB No OTA)
 *
 * NOI DAY (giu nguyen nhu cac buoc truoc):
 *   Micro INMP441: VDD -> 3V3  GND -> GND  L/R -> GND  WS -> D25  SCK -> D32  SD -> D33
 *   Loa MAX98357A: Vin -> VIN  GND -> GND  BCLK -> D26  LRC -> D27  DIN -> D13
 *   Man 1.54":     GND -> GND  VCC -> 3V3  SCL -> D18  SDA -> D23  RST -> D4  DC -> D2  CS -> D15  BL -> 3V3
 *   Nut: dung nut BOOT co san tren ESP32
 *
 * !!! API KEY la bi mat: KHONG chia se file nay sau khi da dien key !!!
 */

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <driver/i2s.h>
#include "mbedtls/base64.h"
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>

// ===================== CAI DAT =====================
const char *WIFI_SSID = "Ten-wifi";
const char *WIFI_PASS = "Pass-wifi";
const char *API_KEY   = "Gemini-API-key";   // lay o aistudio.google.com -> Get API key

#define MODEL  "models/gemini-3.8-live"   // neu bao loi model: thu "models/gemini-3.1-flash-live-preview"
#define VOICE  "Kore"                     // giong noi: Kore, Aoede, Puck, Charon...
const char *SYSTEM_PROMPT =
  "Ban la tro ly de ban than thien cua Da, dat tren ban o Da Nang. "
  "Luon tra loi bang tieng Viet tu nhien, ngan gon 1-3 cau, giong vui ve. "
  "Neu nguoi dung noi tieng Nga hoac tieng Anh thi tra loi bang ngon ngu do.";

#define VOLUME     0.7f    // am luong loa 0.1 .. 1.0
#define MIC_GAIN   0.6f    // he so khuech dai micro. Xem dong "Muc giong" trong Serial de chinh
#define BTN_PIN    0       // nut BOOT
#define ROTATION   2       // man nguoc chieu -> doi thanh 0
// ===================================================

// Chan
#define MIC_WS 25
#define MIC_SCK 32
#define MIC_SD 33
#define SPK_BCLK 26
#define SPK_LRC 27
#define SPK_DIN 13
#define TFT_CS 15
#define TFT_DC 2
#define TFT_RST 4

#define MIC_PORT I2S_NUM_0
#define SPK_PORT I2S_NUM_1
#define MIC_RATE 16000
#define SPK_RATE 24000          // Gemini tra am thanh 24 kHz
#define SEND_SAMPLES 1600       // gui moi 100 ms

// Mau
#define BLACK  0x0000
#define WHITE  0xFFFF
#define GRAY   0x8410
#define DGRAY  0x2945
#define CYAN   0x07FF
#define GREEN  0x07E0
#define YELLOW 0xFFE0
#define RED    0xF800
#define BLUE   0x3B7F

Adafruit_ST7789 tft(TFT_CS, TFT_DC, TFT_RST);
WiFiClientSecure net;
#define WS_HOST "generativelanguage.googleapis.com"

enum State { ST_WIFI, ST_CONNECTING, ST_READY, ST_LISTENING, ST_THINKING, ST_SPEAKING, ST_OFFLINE };
volatile State state = ST_WIFI;
volatile bool faceDirty = true;
volatile int speakLevel = 0;
int micLevel = 0;
String reply = "";              // chu Gemini dang noi (da bo dau)
volatile bool replyDirty = false;
uint32_t lastAudioMs = 0;

// Khai bao truoc (co tham so mac dinh)
long findStr(const char *buf, size_t len, const char *needle, size_t from = 0);
void eyes(uint16_t c, int h = 60, int dy = 0);
void flushAudio();
void pumpMic();
void handleButton();
void handleMessage(uint8_t *payload, size_t len);
void sendSetup();
void sendJson(const String &s);


// ---------- Tieng Viet co dau -> khong dau ----------
const char *VN_GROUPS[] = {
  "aàáảãạăằắẳẵặâầấẩẫậ", "AÀÁẢÃẠĂẰẮẲẴẶÂẦẤẨẪẬ", "dđ", "DĐ",
  "eèéẻẽẹêềếểễệ", "EÈÉẺẼẸÊỀẾỂỄỆ", "iìíỉĩị", "IÌÍỈĨỊ",
  "oòóỏõọôồốổỗộơờớởỡợ", "OÒÓỎÕỌÔỒỐỔỖỘƠỜỚỞỠỢ",
  "uùúủũụưừứửữự", "UÙÚỦŨỤƯỪỨỬỮỰ", "yỳýỷỹỵ", "YỲÝỶỸỴ"
};

uint32_t nextCodepoint(const char *s, int &i) {
  uint8_t c = s[i];
  if (c < 0x80) { i += 1; return c; }
  if ((c & 0xE0) == 0xC0) { uint32_t cp = ((c & 0x1F) << 6) | (s[i+1] & 0x3F); i += 2; return cp; }
  if ((c & 0xF0) == 0xE0) { uint32_t cp = ((c & 0x0F) << 12) | ((s[i+1] & 0x3F) << 6) | (s[i+2] & 0x3F); i += 3; return cp; }
  if ((c & 0xF8) == 0xF0) { i += 4; return 0x1F600; }
  i += 1; return '?';
}

char baseChar(uint32_t cp) {
  for (const char *g : VN_GROUPS) {
    int j = 0;
    while (g[j]) if (nextCodepoint(g, j) == cp) return g[0];
  }
  return 0;
}


// Them 1 ky tu Unicode vao chuoi ASCII (bo dau tieng Viet)
void appendCp(String &out, uint32_t cp) {
  if (cp >= 0xD800 && cp <= 0xDFFF) return;      // nua emoji -> bo
  if (cp < 0x80) { out += (char)cp; return; }
  char b = baseChar(cp);
  if (b) out += b;
  else if (cp < 0x1F000) out += '?';
}

// ===================== MICRO =====================
int32_t micRaw[256 * 2];
int16_t sendBuf[SEND_SAMPLES];
int sendCount = 0;
int micSlot = -1;
int32_t peakLevel = 0;
uint32_t clipCount = 0, sentSamples = 0;
long levelSum = 0;
int32_t dcOffset = 0;

void micInit() {
  i2s_config_t c = {};
  c.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX);
  c.sample_rate = MIC_RATE;
  c.bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT;
  c.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  c.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  c.dma_buf_count = 6;          // 6 x 256 mau = 96 ms dem (tiet kiem RAM cho goi tin lon)
  c.dma_buf_len = 256;
  i2s_pin_config_t p = {};
  p.mck_io_num = I2S_PIN_NO_CHANGE;
  p.bck_io_num = MIC_SCK;
  p.ws_io_num = MIC_WS;
  p.data_out_num = I2S_PIN_NO_CHANGE;
  p.data_in_num = MIC_SD;
  i2s_driver_install(MIC_PORT, &c, 0, NULL);
  i2s_set_pin(MIC_PORT, &p);
}

// Doc het du lieu micro dang co (khong cho). Tra ve so mau doc duoc vao out.
int readMic(int16_t *out, int maxOut) {
  size_t bytes = 0;
  i2s_read(MIC_PORT, micRaw, sizeof(micRaw), &bytes, 0);
  int n = bytes / 8;
  if (n == 0) return 0;
  if (micSlot < 0) {                                   // tim kenh co micro (dao dong lon hon)
    double var[2];
    for (int ch = 0; ch < 2; ch++) {
      double m = 0, q = 0;
      for (int i = 0; i < n; i++) m += micRaw[2 * i + ch] >> 14;
      m /= n;
      for (int i = 0; i < n; i++) { double d = (micRaw[2 * i + ch] >> 14) - m; q += d * d; }
      var[ch] = q / n;
    }
    micSlot = var[1] > var[0] ? 1 : 0;
    Serial.printf("Micro o kenh %d\n", micSlot);
  }
  n = min(n, maxOut);
  long sum = 0;
  for (int i = 0; i < n; i++) {
    int32_t v = micRaw[2 * i + micSlot] >> 14;
    dcOffset += (v - dcOffset) >> 8;
    v = (int32_t)((v - dcOffset) * MIC_GAIN);
    if (v > 32767 || v < -32768) clipCount++;
    v = constrain(v, -32768, 32767);
    if (out) out[i] = (int16_t)v;
    sum += abs(v);
    if (abs(v) > peakLevel) peakLevel = abs(v);
  }
  micLevel = sum / n;
  return n;
}

// ===================== LOA =====================
void spkInit() {
  i2s_config_t c = {};
  c.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
  c.sample_rate = SPK_RATE;
  c.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  c.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  c.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  c.dma_buf_count = 4;          // bo dem chinh nam o "ring", DMA chi can nho
  c.dma_buf_len = 256;
  c.tx_desc_auto_clear = true;
  i2s_pin_config_t p = {};
  p.mck_io_num = I2S_PIN_NO_CHANGE;
  p.bck_io_num = SPK_BCLK;
  p.ws_io_num = SPK_LRC;
  p.data_out_num = SPK_DIN;
  p.data_in_num = I2S_PIN_NO_CHANGE;
  i2s_driver_install(SPK_PORT, &c, 0, NULL);
  i2s_set_pin(SPK_PORT, &p);
  i2s_zero_dma_buffer(SPK_PORT);
}

// ---------- Bo dem am thanh (chong ngat quang) ----------
// Mang chuyen am thanh khong deu -> gom truoc PREBUF_MS roi moi phat,
// mot task rieng (nhan 0) day am thanh ra loa lien tuc.
#define RING_SAMPLES 16384          // ~0.68 s am thanh 24 kHz (32 KB)
#define PREBUF_MS    350            // gom bao nhieu ms truoc khi phat (tang len 500 neu van giat)
int16_t ring[RING_SAMPLES];
volatile uint32_t ringHead = 0, ringTail = 0;   // head: ghi vao, tail: doc ra
volatile bool playing = false, turnDone = false;
volatile uint32_t underruns = 0;

uint32_t ringCount() { return ringHead - ringTail; }
void ringClear() { ringTail = ringHead; playing = false; }

uint8_t pcmBuf[1024];

// Dua 1 mau am thanh vao bo dem (cho neu day)
volatile bool skipAudio = false;
void ringPush(int16_t v) {
  while (ringCount() >= RING_SAMPLES) {             // bo dem day -> cho loa phat bot
    if (digitalRead(BTN_PIN) == LOW) { skipAudio = true; return; }   // bam nut -> bo, hoi cau moi
    delay(3);
  }
  ring[ringHead % RING_SAMPLES] = v;
  ringHead++;
}

// Task phat am thanh: chay rieng tren nhan 0
void playTask(void *) {
  static int16_t out[256 * 2];
  const uint32_t prebuf = SPK_RATE * PREBUF_MS / 1000;
  for (;;) {
    uint32_t avail = ringCount();
    if (!playing) {
      if (avail >= prebuf || (turnDone && avail > 0)) playing = true;
      else { vTaskDelay(5); continue; }
    }
    if (avail == 0) {                                   // het du lieu
      playing = false;
      if (!turnDone) underruns++;
      continue;
    }
    int n = min(avail, (uint32_t)256);
    long sum = 0;
    for (int i = 0; i < n; i++) {
      int16_t v = (int16_t)(ring[ringTail % RING_SAMPLES] * VOLUME);
      ringTail++;
      out[2 * i] = out[2 * i + 1] = v;
      sum += abs(v);
    }
    speakLevel = sum / n;
    lastAudioMs = millis();
    size_t w;
    i2s_write(SPK_PORT, out, n * 4, &w, portMAX_DELAY);
  }
}

int16_t stereoBuf[1024];

void beep(int freq, int ms) {
  int total = SPK_RATE * ms / 1000;
  for (int done = 0; done < total; done += 512) {
    int k = min(512, total - done);
    for (int i = 0; i < k; i++) {
      int16_t v = (int16_t)(4000 * VOLUME * sinf(2 * PI * freq * (done + i) / SPK_RATE));
      stereoBuf[2 * i] = stereoBuf[2 * i + 1] = v;
    }
    size_t w;
    i2s_write(SPK_PORT, stereoBuf, k * 4, &w, portMAX_DELAY);
  }
}

// ===================== DOC JSON TU GEMINI =====================
// Tim chuoi needle trong buf[from..len)
long findStr(const char *buf, size_t len, const char *needle, size_t from) {
  size_t nl = strlen(needle);
  for (size_t i = from; i + nl <= len; i++)
    if (memcmp(buf + i, needle, nl) == 0) return i;
  return -1;
}

// Sau vi tri key, tim gia tri chuoi "..." -> tra ve [start, end)
bool stringValue(const char *buf, size_t len, long keyPos, size_t &start, size_t &end) {
  long colon = findStr(buf, len, ":", keyPos);
  if (colon < 0) return false;
  long q = findStr(buf, len, "\"", colon);
  if (q < 0) return false;
  size_t i = q + 1;
  while (i < len && !(buf[i] == '"' && buf[i - 1] != '\\')) i++;
  start = q + 1;
  end = i;
  return i < len;
}

// Doc chuoi JSON (co the co \uXXXX, \" ...) -> chu khong dau
String jsonText(const char *s, size_t n) {
  String out;
  for (size_t i = 0; i < n;) {
    char c = s[i];
    if (c == '\\' && i + 1 < n) {
      char e = s[i + 1];
      if (e == 'u' && i + 5 < n) {
        char hex[5] = {s[i + 2], s[i + 3], s[i + 4], s[i + 5], 0};
        appendCp(out, strtol(hex, nullptr, 16));
        i += 6;
      } else { out += (e == 'n') ? ' ' : e; i += 2; }
    } else if ((uint8_t)c < 0x80) { out += c; i++; }
    else {
      int j = 0;
      char cbuf[5] = {0};
      int L = ((uint8_t)c & 0xE0) == 0xC0 ? 2 : ((uint8_t)c & 0xF0) == 0xE0 ? 3 : 4;
      for (int k = 0; k < L && i + k < n; k++) cbuf[k] = s[i + k];
      appendCp(out, nextCodepoint(cbuf, j));
      i += L;
    }
  }
  return out;
}


void sendSetup() {
  String s = "{\"setup\":{\"model\":\"" MODEL "\","
             "\"generationConfig\":{\"responseModalities\":[\"AUDIO\"],"
             "\"speechConfig\":{\"voiceConfig\":{\"prebuiltVoiceConfig\":{\"voiceName\":\"" VOICE "\"}}}},"
             "\"systemInstruction\":{\"parts\":[{\"text\":\"";
  s += SYSTEM_PROMPT;
  s += "\"}]},"
       "\"realtimeInputConfig\":{\"automaticActivityDetection\":{\"disabled\":true}},"
       "\"outputAudioTranscription\":{}}}";
  sendJson(s);
  Serial.println("Da gui cau hinh, cho Gemini san sang...");
}

void setState(State s) {
  if (state != s) { state = s; faceDirty = true; }
}

void handleMessage(uint8_t *payload, size_t len) {
  const char *b = (const char *)payload;

  if (findStr(b, len, "\"setupComplete\"") >= 0) {
    Serial.println("Gemini SAN SANG. Giu nut BOOT de noi.");
    setState(ST_READY);
    beep(880, 80); beep(1320, 80);
    return;
  }
  if (findStr(b, len, "\"goAway\"") >= 0) Serial.println("Gemini sap ngat phien, se tu ket noi lai");
  if (findStr(b, len, "\"interrupted\"") >= 0) {
    ringClear();
    i2s_zero_dma_buffer(SPK_PORT);
    return;
  }

  // Chu cua loi noi
  long tk = findStr(b, len, "\"outputTranscription\"");
  if (tk >= 0) {
    long tx = findStr(b, len, "\"text\"", tk);
    size_t st, en;
    if (tx >= 0 && stringValue(b, len, tx, st, en)) {
      reply += jsonText(b + st, en - st);
      if (reply.length() > 300) reply = reply.substring(reply.length() - 300);
      replyDirty = true;
    }
  }

  if (findStr(b, len, "\"turnComplete\"") >= 0) {
    Serial.println("Gemini: " + reply);
    turnDone = true;                                   // phat not phan con lai trong bo dem
    if (state == ST_THINKING) setState(ST_READY);
  }

  long er = findStr(b, len, "\"error\"");
  if (er >= 0) { Serial.print("Loi tu Gemini: "); Serial.write(payload, min(len, (size_t)300)); Serial.println(); }
}

// ===================== WEBSOCKET TU VIET (doc theo luong) =====================
// Khong can chua ca goi tin trong RAM: am thanh base64 duoc giai ma ngay khi
// tung byte den va dua thang vao bo dem loa. Phan chu (trang thai, transcript)
// duoc gom vao textBuf (nho) de xu ly khi het goi.
bool wsOnline = false;
uint32_t msgCount = 0, lastTryMs = 0;
uint8_t frameBuf[4800];               // bo dem gui 1 khung (audio 100 ms ~ 4.3 KB)

void wsClose() {
  if (wsOnline) Serial.printf("Mat ket noi Gemini (da nhan %u goi). Dang thu lai...\n", msgCount);
  net.stop();
  wsOnline = false;
  setState(ST_OFFLINE);
}

bool wsSendFrame(uint8_t opcode, const uint8_t *data, size_t len) {
  if (!wsOnline || len + 14 > sizeof(frameBuf)) return false;
  size_t h = 0;
  frameBuf[h++] = 0x80 | opcode;                    // FIN + loai khung
  if (len < 126) frameBuf[h++] = 0x80 | len;
  else { frameBuf[h++] = 0x80 | 126; frameBuf[h++] = len >> 8; frameBuf[h++] = len & 0xFF; }
  uint8_t mask[4];
  uint32_t r = esp_random();
  memcpy(mask, &r, 4);
  memcpy(frameBuf + h, mask, 4); h += 4;
  for (size_t i = 0; i < len; i++) frameBuf[h + i] = data[i] ^ mask[i & 3];
  size_t total = h + len, done = 0;
  uint32_t t0 = millis();
  while (done < total && millis() - t0 < 5000) {
    int w = net.write(frameBuf + done, total - done);
    if (w > 0) done += w; else delay(1);
  }
  if (done < total) { Serial.println("Gui that bai"); wsClose(); return false; }
  return true;
}

void sendJson(const String &s) { wsSendFrame(0x1, (const uint8_t *)s.c_str(), s.length()); }

bool readExact(uint8_t *buf, size_t n) {
  uint32_t t0 = millis();
  size_t got = 0;
  while (got < n) {
    int a = net.available();
    if (a > 0) {
      int r = net.read(buf + got, min((size_t)a, n - got));
      if (r > 0) { got += r; t0 = millis(); }
    } else {
      if (!net.connected() || millis() - t0 > 8000) return false;
      delay(1);
    }
  }
  return true;
}

bool wsConnect() {
  Serial.println("Dang ket noi Gemini...");
  net.setInsecure();
  net.setTimeout(10000);
  if (!net.connect(WS_HOST, 443)) { Serial.println("Khong ket noi duoc may chu"); return false; }
  uint8_t rnd[16];
  for (int i = 0; i < 16; i++) rnd[i] = esp_random() & 0xFF;
  char key[32]; size_t kl = 0;
  mbedtls_base64_encode((unsigned char *)key, sizeof(key), &kl, rnd, 16);
  key[kl] = 0;
  String req = "GET /ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent?key=";
  req += API_KEY;
  req += " HTTP/1.1\r\nHost: " WS_HOST "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
         "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: ";
  req += key;
  req += "\r\n\r\n";
  net.print(req);
  String status = net.readStringUntil('\n');
  if (status.indexOf(" 101") < 0) {
    Serial.println("May chu tu choi: " + status);
    net.stop();
    return false;
  }
  while (true) {                                    // bo qua phan header con lai
    String line = net.readStringUntil('\n');
    if (line.length() <= 1) break;
  }
  wsOnline = true;
  msgCount = 0;
  Serial.println("Da ket noi Gemini");
  setState(ST_CONNECTING);
  sendSetup();
  return true;
}

// ---- Bo phan tich JSON theo luong ----
static const char KEY_DATA[] = "\"data\"";
enum ParseSt { P_TEXT, P_AFTERKEY, P_B64 };
ParseSt pst;
int keyIdx;
char textBuf[3072];
size_t textLen;
char quad[4]; int qn;
uint8_t pendLo; bool havePend;
uint32_t msgAudioBytes;

int8_t b64val(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

void audioByte(uint8_t b) {
  msgAudioBytes++;
  if (!havePend) { pendLo = b; havePend = true; return; }
  havePend = false;
  if (skipAudio || state == ST_LISTENING) return;
  ringPush((int16_t)(pendLo | (b << 8)));
}

void startAudio() {
  havePend = false; qn = 0;
  if (state != ST_LISTENING && state != ST_SPEAKING) {
    setState(ST_SPEAKING);
    reply = ""; replyDirty = true; turnDone = false; underruns = 0;
  }
}

void textByte(char c) { if (textLen < sizeof(textBuf) - 1) textBuf[textLen++] = c; }

void parseByte(char c) {
  switch (pst) {
    case P_TEXT:
      textByte(c);
      if (c == KEY_DATA[keyIdx]) { if (++keyIdx == 6) { pst = P_AFTERKEY; keyIdx = 0; } }
      else keyIdx = (c == '"') ? 1 : 0;
      break;
    case P_AFTERKEY:
      textByte(c);
      if (c == ':' || c == ' ') break;
      if (c == '"') { pst = P_B64; startAudio(); }
      else pst = P_TEXT;
      break;
    case P_B64:
      if (c == '"') { pst = P_TEXT; textByte(c); break; }
      quad[qn++] = c;
      if (qn == 4) {
        qn = 0;
        int8_t v0 = b64val(quad[0]), v1 = b64val(quad[1]), v2 = b64val(quad[2]), v3 = b64val(quad[3]);
        if (v0 < 0 || v1 < 0) break;
        audioByte((v0 << 2) | (v1 >> 4));
        if (v2 >= 0) audioByte(((v1 & 0xF) << 4) | (v2 >> 2));
        if (v2 >= 0 && v3 >= 0) audioByte(((v2 & 0x3) << 6) | v3);
      }
      break;
  }
}

void beginMessage() {
  pst = P_TEXT; keyIdx = 0; textLen = 0; msgAudioBytes = 0; skipAudio = false;
}

void endMessage() {
  msgCount++;
  if (msgAudioBytes) lastAudioMs = millis();
  textBuf[textLen] = 0;
  handleMessage((uint8_t *)textBuf, textLen);
}

// Doc mot khung WebSocket (neu co du lieu)
void wsPoll() {
  if (!wsOnline) {
    if (WiFi.status() == WL_CONNECTED && millis() - lastTryMs > 3000) {
      lastTryMs = millis();
      if (!wsConnect()) setState(ST_OFFLINE);
    }
    return;
  }
  if (!net.connected()) { wsClose(); return; }
  static bool inMessage = false;
  while (net.available() >= 2) {
    uint8_t h[2];
    if (!readExact(h, 2)) { wsClose(); return; }
    bool fin = h[0] & 0x80;
    uint8_t op = h[0] & 0x0F;
    uint64_t len = h[1] & 0x7F;
    if (len == 126) { uint8_t e[2]; if (!readExact(e, 2)) { wsClose(); return; } len = (e[0] << 8) | e[1]; }
    else if (len == 127) {
      uint8_t e[8]; if (!readExact(e, 8)) { wsClose(); return; }
      len = 0; for (int i = 0; i < 8; i++) len = (len << 8) | e[i];
    }
    if (op == 0x8) {                                 // may chu dong ket noi
      uint8_t cb[125]; size_t n = min((uint64_t)125, len);
      readExact(cb, n);
      int code = n >= 2 ? (cb[0] << 8) | cb[1] : 0;
      Serial.printf("Gemini dong ket noi, ma %d: ", code);
      if (n > 2) Serial.write(cb + 2, n - 2);
      Serial.println();
      wsClose();
      return;
    }
    if (op == 0x9 || op == 0xA) {                    // ping / pong
      uint8_t pb[125]; size_t n = min((uint64_t)125, len);
      readExact(pb, n);
      if (op == 0x9) wsSendFrame(0xA, pb, n);
      continue;
    }
    if (op == 0x1 || op == 0x2) { beginMessage(); inMessage = true; }
    // doc noi dung theo tung khuc nho
    uint8_t chunk[512];
    uint64_t left = len;
    while (left > 0) {
      size_t n = min((uint64_t)sizeof(chunk), left);
      if (!readExact(chunk, n)) { wsClose(); return; }
      for (size_t i = 0; i < n; i++) parseByte((char)chunk[i]);
      left -= n;
    }
    if (fin && inMessage) {
      inMessage = false;
      if (state == ST_THINKING || msgCount < 2)
        Serial.printf("[goi %u] %u byte am thanh, RAM %u\n", msgCount + 1, msgAudioBytes, ESP.getFreeHeap());
      endMessage();
    }
    handleButton();                                  // cho phep bam nut giua cac goi
  }
}

// ===================== MAT BIEU CAM =====================
#define EYE_Y 92
#define EYE_W 44
#define EYE_H 60
#define EYE_L 74
#define EYE_R 166
#define MOUTH_Y 168

void label(const char *t, uint16_t c) {
  tft.fillRect(0, 0, 240, 28, BLACK);
  tft.setTextSize(2);
  tft.setTextColor(c);
  tft.setCursor((240 - strlen(t) * 12) / 2, 6);
  tft.print(t);
}

void eyes(uint16_t c, int h, int dy) {
  tft.fillRect(0, 40, 240, 105, BLACK);
  tft.fillRoundRect(EYE_L - EYE_W / 2, EYE_Y - h / 2 + dy, EYE_W, h, 18, c);
  tft.fillRoundRect(EYE_R - EYE_W / 2, EYE_Y - h / 2 + dy, EYE_W, h, 18, c);
}

void mouthClear() { tft.fillRect(40, 146, 160, 52, BLACK); }

void smile(uint16_t c) {
  mouthClear();
  for (int t = 0; t < 5; t++) {                               // cung cuoi day 5px
    for (int x = -40; x <= 40; x++) {
      int y = MOUTH_Y - 6 + (x * x) / 70 + t;
      tft.drawPixel(120 + x, y, c);
    }
  }
}

void textArea() {
  tft.fillRect(0, 200, 240, 40, BLACK);
  tft.setTextSize(1);
  tft.setTextColor(GRAY);
  String t;
  if (state == ST_SPEAKING || (state == ST_READY && reply.length())) t = reply;
  else if (state == ST_READY) t = "Giu nut BOOT de noi";
  else if (state == ST_LISTENING) t = "Tha nut khi noi xong";
  if (t.length() > 120) t = t.substring(t.length() - 120);        // 3 dong cuoi
  tft.setTextColor(state == ST_SPEAKING || reply.length() ? WHITE : GRAY);
  tft.setCursor(0, 202);
  tft.setTextWrap(true);
  tft.print(t);
}

void drawFace() {
  switch (state) {
    case ST_WIFI:       label("DANG VAO WIFI", BLUE);   eyes(DGRAY, 10); mouthClear(); break;
    case ST_CONNECTING: label("DANG KET NOI", BLUE);    eyes(GRAY, 10);  mouthClear(); break;
    case ST_OFFLINE:    label("MAT KET NOI", RED);      eyes(RED, 10);   mouthClear(); break;
    case ST_READY:      label("SAN SANG", WHITE);       eyes(WHITE);     smile(WHITE); break;
    case ST_LISTENING:  label("DANG NGHE...", CYAN);    eyes(CYAN, EYE_H + 8); mouthClear(); break;
    case ST_THINKING:   label("SUY NGHI...", YELLOW);   eyes(YELLOW, 34, -16); mouthClear(); break;
    case ST_SPEAKING:   label("DANG NOI", GREEN);       eyes(GREEN);     mouthClear(); break;
  }
  textArea();
}

void animate() {
  static uint32_t last = 0, lastBlink = 0;
  static int frame = 0;
  if (millis() - last < 80) return;
  last = millis();
  frame++;

  if (state == ST_LISTENING) {                       // cot song theo giong noi
    mouthClear();
    for (int i = 0; i < 9; i++) {
      int h = constrain(micLevel / 40 + random(0, 6) - 3 + (i % 2) * 3, 3, 46);
      tft.fillRoundRect(48 + i * 16, MOUTH_Y - h / 2, 10, h, 4, CYAN);
    }
  } else if (state == ST_THINKING) {                 // dau ... chay
    mouthClear();
    for (int i = 0; i < 3; i++)
      tft.fillCircle(96 + i * 24, MOUTH_Y, (frame % 3 == i) ? 9 : 5, YELLOW);
  } else if (state == ST_SPEAKING) {                 // mieng mo theo am thanh
    mouthClear();
    int h = millis() - lastAudioMs < 300 ? constrain(speakLevel / 60, 4, 44) : 4;
    tft.fillRoundRect(80, MOUTH_Y - h / 2, 80, h, min(h / 2, 20), GREEN);
  } else if (state == ST_READY && millis() - lastBlink > 4000) {   // chop mat
    lastBlink = millis();
    eyes(WHITE, 8);
    delay(120);
    eyes(WHITE);
  }

  if (replyDirty) { replyDirty = false; textArea(); }
}

// ===================== NUT BAM =====================
void handleButton() {
  static bool was = false;
  bool now = digitalRead(BTN_PIN) == LOW;
  if (now && !was) {                                   // bat dau noi
    if (state == ST_READY || state == ST_SPEAKING || state == ST_THINKING) {
      ringClear();
      i2s_zero_dma_buffer(SPK_PORT);
      sendCount = 0;
      for (int k = 0; k < 8 && readMic(nullptr, 256) > 0; k++) {}   // bo du lieu cu
      peakLevel = 0; clipCount = 0; sentSamples = 0; levelSum = 0;
      reply = "";
      sendJson("{\"realtimeInput\":{\"activityStart\":{}}}");
      setState(ST_LISTENING);
      Serial.println(">> Dang nghe...");
    }
  }
  if (!now && was && state == ST_LISTENING) {          // noi xong
    pumpMic();
    flushAudio();
    sendJson("{\"realtimeInput\":{\"activityEnd\":{}}}");
    long avg = sentSamples ? levelSum / sentSamples : 0;
    Serial.printf("Muc giong: TB %ld, dinh %d, bi meo %u mau, thoi gian %.1f s (dung ra phai ~ thoi gian ban giu nut)\n",
                  avg, peakLevel, clipCount, sentSamples / (float)MIC_RATE);
    setState(ST_THINKING);
    Serial.println(">> Gui xong, cho Gemini tra loi...");
  }
  was = now;
}

// ===================== GUI AM THANH =====================
char b64Buf[4400];

void flushAudio() {
  if (sendCount == 0) return;
  size_t olen = 0;
  mbedtls_base64_encode((unsigned char *)b64Buf, sizeof(b64Buf), &olen,
                        (const unsigned char *)sendBuf, sendCount * 2);
  b64Buf[olen] = 0;
  String m = "{\"realtimeInput\":{\"audio\":{\"mimeType\":\"audio/pcm;rate=16000\",\"data\":\"";
  m += b64Buf;
  m += "\"}}}";
  sendJson(m);
  sendCount = 0;
}

void pumpMic() {
  static int16_t tmp[256];
  for (int k = 0; k < 8; k++) {                 // doc het du lieu dang cho trong DMA
    int n = readMic(tmp, 256);
    if (n == 0) return;
    if (state != ST_LISTENING) continue;
    levelSum += (long)micLevel * n;
    sentSamples += n;
    for (int i = 0; i < n; i++) {
      sendBuf[sendCount++] = tmp[i];
      if (sendCount == SEND_SAMPLES) flushAudio();
    }
  }
}

// ===================== SETUP / LOOP =====================
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== TRO LY AI - GEMINI ===");
  pinMode(BTN_PIN, INPUT_PULLUP);

  tft.init(240, 240);
  tft.setSPISpeed(20000000);
  tft.setRotation(ROTATION);
  tft.fillScreen(BLACK);
  drawFace();

  micInit();
  spkInit();
  xTaskCreatePinnedToCore(playTask, "play", 4096, NULL, 5, NULL, 0);

  if (String(API_KEY).startsWith("DIEN_")) {
    Serial.println("!!! Chua dien API_KEY trong code !!!");
    label("CHUA CO API KEY", RED);
    while (true) delay(1000);
  }

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED) { delay(300); Serial.print("."); }
  Serial.println("\nWiFi OK: " + WiFi.localIP().toString());

  setState(ST_CONNECTING);
  drawFace();
  lastTryMs = millis() - 5000;                      // ket noi ngay o vong loop dau tien
  Serial.printf("Bo nho trong: %u byte, khoi lon nhat %u\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
}

void loop() {
  wsPoll();
  handleButton();
  pumpMic();
  if (faceDirty) { faceDirty = false; drawFace(); }
  animate();
  // Noi xong: da het bo dem -> ve trang thai san sang
  if (state == ST_SPEAKING && ringCount() == 0 && !playing &&
      (turnDone || millis() - lastAudioMs > 4000)) {
    if (underruns) Serial.printf("Am thanh bi hut du lieu %u lan (mang cham) -> tang PREBUF_MS\n", underruns);
    setState(ST_READY);
  }
}