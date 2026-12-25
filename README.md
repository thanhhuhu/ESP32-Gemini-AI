# 🤖 ESP32 Gemini AI – Trợ lý AI để bàn

Trợ lý giọng nói chạy trên **ESP32**, nói chuyện với **Google Gemini Live API**. Bạn giữ nút để nói, thả nút ra là Gemini trả lời bằng giọng nói tiếng Việt qua loa. Màn hình 1.54" hiện một khuôn mặt thay đổi theo từng trạng thái.

> Toàn bộ mạch lắp trên breadboard, không cần hàn. Chạy được trên ESP32 thường (không có PSRAM).

---

## ✨ Tính năng

- 🎙️ **Giữ để nói**: giữ nút BOOT để nói, thả ra để gửi câu hỏi
- 🔊 **Trả lời bằng giọng nói**: âm thanh truyền 2 chiều theo thời gian thực qua WebSocket
- 😊 **Mặt biểu cảm**: sẵn sàng 😊 → đang nghe 👂 → suy nghĩ 🤔 → đang nói 😄
- 📝 **Hiện chữ** câu trả lời trên màn hình (không dấu)
- ✋ **Ngắt lời**: bấm nút khi Gemini đang nói để hỏi câu mới
- 🧠 **Tiết kiệm RAM**: tự đọc WebSocket theo luồng, gói tin lớn bao nhiêu cũng chỉ dùng khoảng 4 KB
- 🎵 **Chống giật tiếng**: bộ đệm 0,68 s và task phát loa chạy riêng trên lõi 0
- 🔁 **Tự kết nối lại** khi mất mạng

---

## 🧩 Linh kiện

| Linh kiện | Ghi chú |
|---|---|
| ESP32 DevKit V1 (30 chân) | Không cần PSRAM |
| Micro I2S **INMP441** | Thu giọng ở 16 kHz |
| Mạch khuếch đại I2S **MAX98357A** | Phát âm thanh ở 24 kHz |
| Loa 3 W (4–8 Ω) | Nối vào cọc +/− của MAX98357A |
| Màn TFT **1.54" ST7789** 240×240 | SPI |
| Tụ hoá 1000 µF | Lọc nguồn cho mạch loa (khuyên dùng) |
| Breadboard + dây đực–cái | |

---

## 🗺️ Sơ đồ khối

```mermaid
flowchart LR
    MIC[🎙️ INMP441<br/>I2S 16 kHz] --> ESP
    BTN[🔘 Nút BOOT<br/>GPIO0] --> ESP
    ESP[ESP32 DevKit V1] --> AMP[MAX98357A<br/>I2S 24 kHz] --> SPK[🔊 Loa]
    ESP --> TFT[🖥️ ST7789 1.54″<br/>SPI]
    ESP <-->|WiFi · WebSocket wss| GEM[☁️ Gemini Live API]
```

---

## 🔌 Nối dây

| Linh kiện | Chân linh kiện | Chân ESP32 |
|---|---|---|
| **INMP441** | VDD | 3V3 |
| | GND, L/R | GND |
| | WS | D25 |
| | SCK | D32 |
| | SD | D33 |
| **MAX98357A** | Vin | VIN (5 V) |
| | GND | GND |
| | BCLK | D26 |
| | LRC | D27 |
| | DIN | D13 |
| **ST7789 1.54"** | VCC, BL | 3V3 |
| | GND | GND |
| | SCL | D18 |
| | SDA | D23 |
| | RES | D4 |
| | DC | D2 |
| | CS | D15 |
| **Nút** | — | BOOT (GPIO0), có sẵn trên ESP32 |

> 💡 Cắm tụ 1000 µF giữa Vin (+) và GND (−) của MAX98357A để tiếng đỡ rè. Mic và màn dùng **3V3**, mạch loa dùng **VIN 5 V**.

---

## 🛠️ Cài đặt

### 1. Arduino IDE
- Cài **ESP32 board** (Espressif, bản 3.x)
- Board: **ESP32 Dev Module**
- Partition Scheme: **Huge APP (3MB No OTA/1MB SPIFFS)**

### 2. Thư viện (Library Manager)
- `Adafruit ST7735 and ST7789 Library`
- `Adafruit GFX Library`

> Không cần cài thư viện WebSockets: code tự xử lý WebSocket.

### 3. Lấy API key Gemini
1. Vào [Google AI Studio](https://aistudio.google.com) và chọn **Get API key**
2. Tạo key mới

### 4. Sửa cấu hình trong `trolyAI.ino`
```cpp
const char *WIFI_SSID = "Ten-wifi";
const char *WIFI_PASS = "Pass-wifi";
const char *API_KEY   = "Gemini-API-key";
```

> ⚠️ **Không commit API key hay mật khẩu WiFi lên GitHub.** Hãy để chữ giữ chỗ trong repo và chỉ điền giá trị thật trên máy của bạn.

### 5. Nạp code
Chọn đúng cổng COM của ESP32 rồi bấm Upload. Nếu bị kẹt ở `Connecting...`, giữ nút BOOT cho đến khi hiện `Writing...`.

---

## ▶️ Cách dùng

1. Cấp nguồn rồi chờ loa kêu **2 tiếng tít** và màn hiện **SẴN SÀNG**
2. **Giữ** nút BOOT, nói câu hỏi (cách mic khoảng 10–20 cm)
3. **Thả** nút, mặt chuyển sang **SUY NGHĨ**
4. Gemini trả lời qua loa, mặt chuyển sang **ĐANG NÓI** và chữ hiện ở dưới
5. Muốn ngắt lời thì bấm nút lần nữa

```mermaid
stateDiagram-v2
    [*] --> SanSang: kết nối xong
    SanSang --> DangNghe: giữ BOOT
    DangNghe --> SuyNghi: thả nút
    SuyNghi --> DangNoi: có âm thanh
    DangNoi --> SanSang: phát hết câu trả lời
    DangNoi --> DangNghe: bấm nút (ngắt lời)
```

---

## ⚙️ Tuỳ chỉnh

Các thông số ở đầu file `trolyAI.ino`:

| Thông số | Mặc định | Tác dụng |
|---|---|---|
| `MODEL` | `models/gemini-3.8-live` | Báo lỗi model thì thử `models/gemini-3.1-flash-live-preview` |
| `VOICE` | `Kore` | Giọng đọc: Kore, Aoede, Puck, Charon… |
| `SYSTEM_PROMPT` | Trả lời tiếng Việt, ngắn 1–3 câu | Tính cách của trợ lý |
| `VOLUME` | `0.7` | Âm lượng loa (0.1 – 1.0) |
| `MIC_GAIN` | `0.6` | Độ nhạy mic |
| `PREBUF_MS` | `350` | Thời gian gom âm thanh trước khi phát; tăng lên 500 nếu tiếng còn giật |
| `ROTATION` | `2` | Xoay màn hình (thử 0 nếu màn bị ngược) |

**Chỉnh mic:** mỗi lần thả nút, Serial Monitor (115200) in ra một dòng như sau:
```
Muc giong: TB 2100, dinh 15000, bi meo 0 mau, thoi gian 1.8 s
```
- `dinh` dưới 5000: tiếng nhỏ quá, tăng `MIC_GAIN`
- `bi meo` lớn hơn khoảng 100: tiếng to quá, giảm `MIC_GAIN`

---

## 🐞 Xử lý lỗi thường gặp

| Hiện tượng | Cách xử lý |
|---|---|
| `Sketch too big` | Chọn Partition **Huge APP** |
| `Could not open COMx` / semaphore timeout | Chọn sai cổng (thường là cổng Bluetooth). Rút dây USB ra xem cổng nào biến mất, đó là cổng của ESP32 |
| `May chu tu choi` | API key sai hoặc hết hạn |
| `Gemini dong ket noi, ma ...` | Đọc lý do in kèm; thường do model hoặc key |
| Màn **CHƯA CO API KEY** | Chưa điền `API_KEY` |
| Gemini hiểu sai câu hỏi | Chỉnh `MIC_GAIN`, nói gần mic hơn, giữ nút thêm nửa giây sau khi nói xong |
| Tiếng trả lời bị giật | Tăng `PREBUF_MS`; dùng WiFi mạnh hơn |
| Loa rè | Giảm `VOLUME`, thêm tụ 1000 µF, kiểm tra dây loa |

---

## 🧠 Cách hoạt động (kỹ thuật)

- **Gửi:** mic I2S 32 bit được chuyển về PCM 16 bit, 16 kHz. Cứ 100 ms code mã hoá base64 rồi gửi `realtimeInput.audio`. Phát hiện giọng nói tự động bị tắt, thay bằng `activityStart` / `activityEnd` khi bấm và thả nút.
- **Nhận:** WebSocket được đọc từng khúc 512 byte. Code tìm trường `"data"` rồi giải mã base64 ngay khi dữ liệu đến, đưa thẳng vào bộ đệm vòng, nên không cần giữ cả gói tin (có gói tới khoảng 44 KB) trong RAM.
- **Phát:** một task FreeRTOS trên lõi 0 lấy dữ liệu từ bộ đệm vòng 16.384 mẫu và đẩy ra I2S ở 24 kHz.
- **Hiển thị:** Adafruit ST7789 vẽ mặt hoạt hình. Chữ phiên âm (`outputTranscription`) được chuyển sang tiếng Việt không dấu.

---

## 🚀 Hướng phát triển

- [ ] Đồng hồ và lịch khi không trò chuyện
- [ ] Hẹn giờ, báo thức bằng giọng nói (function calling)
- [ ] Gửi và nhận tin nhắn Telegram
- [ ] Trang web cài đặt WiFi và API key
- [ ] Chạy bằng pin 18650, làm vỏ hộp

---

## 👤 Tác giả

**thanhhuhu** – dự án cá nhân về ESP32 và AI.

Nếu thấy hữu ích, hãy cho repo một ⭐ nhé!
