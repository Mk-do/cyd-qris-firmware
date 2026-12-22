#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <LittleFS.h>
#include <AnimatedGIF.h>
#include <UniversalTelegramBot.h>
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>
#include <Preferences.h>
#include <qrcode.h>
#include <driver/i2s.h>
#include <math.h>
#include <limits>
#include <new>
#include <time.h>

#include "MediaManager.h"
#include "TelegramRootCA.h"
#include "VoiceClips.h"
#include "WebUI.h"

namespace {

constexpr int TOUCH_CLK = 25;
constexpr int TOUCH_MISO = 39;
constexpr int TOUCH_MOSI = 32;
constexpr int TOUCH_CS = 33;
constexpr int TOUCH_IRQ = 36;

constexpr int LED_RED = 4;
constexpr int LED_GREEN = 16;
constexpr int LED_BLUE = 17;
constexpr bool LED_ACTIVE_LOW = true;
constexpr int SPEAKER_PIN = 26;
constexpr uint32_t AUDIO_SAMPLE_RATE = 8000;
constexpr uint8_t AUDIO_DMA_BUFFER_COUNT = 8;
constexpr uint16_t AUDIO_DMA_BUFFER_LENGTH = 128;
constexpr uint32_t MAX_MEDIA_PLAYBACK_MS = 10000;
constexpr uint16_t MAX_GIF_WIDTH = 320;
constexpr uint16_t MAX_GIF_HEIGHT = 84;

constexpr int TOUCH_MIN_X = 200;
constexpr int TOUCH_MAX_X = 3800;
constexpr int TOUCH_MIN_Y = 200;
constexpr int TOUCH_MAX_Y = 3800;
constexpr bool TOUCH_SWAP_XY = true;
constexpr bool TOUCH_INVERT_X = true;
constexpr bool TOUCH_INVERT_Y = false;

constexpr uint32_t PAYMENT_SCREEN_MS = 15000;
constexpr uint32_t WIFI_RETRY_MS = 10000;
constexpr uint32_t TELEGRAM_POLL_MS = 1500;
constexpr uint32_t TOUCH_DEBOUNCE_MS = 350;
constexpr uint32_t PORTAL_IDLE_TIMEOUT_MS = 10UL * 60UL * 1000UL;
constexpr byte DNS_PORT = 53;
constexpr uint8_t BACKLIGHT_CHANNEL = 7;
constexpr uint16_t UI_BACKGROUND = 0x0821;
constexpr uint16_t UI_PANEL = 0x112A;
constexpr uint16_t UI_HEADER = 0x0C1A;
constexpr uint16_t UI_BORDER = 0x228C;
constexpr uint16_t UI_ACCENT = 0x4DDF;

const IPAddress PORTAL_IP(192, 168, 4, 1);
const IPAddress PORTAL_GATEWAY(192, 168, 4, 1);
const IPAddress PORTAL_MASK(255, 255, 255, 0);

TFT_eSPI tft;
SPIClass touchSpi(HSPI);
XPT2046_Touchscreen touch(TOUCH_CS, TOUCH_IRQ);
WiFiClientSecure telegramClient;
UniversalTelegramBot bot("", telegramClient);
Preferences preferences;
WebServer webServer(80);
DNSServer dnsServer;
AnimatedGIF paymentGif;

struct Transaction {
  uint64_t amount = 0;
  time_t timestamp = 0;
  long updateId = 0;
};

enum class Screen : uint8_t { Standby, Payment, History, Setup };
Transaction history[5];
String wifiSsid;
String wifiPassword;
String telegramToken;
String telegramChatId;
String setupSsid;
String setupPassword;
uint64_t dailyTotal = 0;
uint32_t dailyTransactionCount = 0;
uint32_t lastWifiAttemptAt = 0;
uint32_t lastTelegramPollAt = 0;
uint32_t lastTelegramCheckPersistAt = 0;
uint32_t lastReportAttemptAt = 0;
uint32_t lastTouchAt = 0;
uint32_t lastPortalActivityAt = 0;
uint32_t lastClockDrawAt = 0;
uint32_t lastStatusDrawAt = 0;
uint32_t lastAnimationFrameAt = 0;
uint32_t paymentStartedAt = 0;
uint32_t dayKey = 0;
uint8_t animationFrame = 0;
uint32_t lastReportDayKey = 0;
uint32_t lastTelegramCheckEpoch = 0;
uint64_t currentPayment = 0;
long lastProcessedUpdateId = 0;
uint8_t speechVolume = 80;
uint8_t displayBrightness = 100;
uint8_t clockStyle = 0;
uint8_t dailyReportHour = 21;
uint8_t animationStyle = 3;
Screen screen = Screen::Standby;
bool timeConfigured = false;
bool portalActive = false;
bool speechMuted = false;
bool speechTestOverride = false;
bool dailyReportEnabled = true;
bool littleFsReady = false;
volatile bool paymentAudioPlaying = false;
MediaManager mediaManager(preferences, webServer, lastPortalActivityAt);

void drawPaymentAnimation();



void setLed(bool red, bool green, bool blue) {
  const auto writeLed = [](int pin, bool on) {
    digitalWrite(pin, LED_ACTIVE_LOW ? !on : on);
  };
  writeLed(LED_RED, red);
  writeLed(LED_GREEN, green);
  writeLed(LED_BLUE, blue);
}

void setStandbyLed() { setLed(false, false, true); }
void setPaymentLed() { setLed(false, true, false); }

bool timeIsValid() {
  return time(nullptr) > 1700000000;
}

uint32_t localDayKey(const tm& localTime) {
  return static_cast<uint32_t>((localTime.tm_year + 1900) * 10000 +
                               (localTime.tm_mon + 1) * 100 +
                               localTime.tm_mday);
}

String formatRupiah(uint64_t amount) {
  char rawDigits[24];
  snprintf(rawDigits, sizeof(rawDigits), "%llu",
           static_cast<unsigned long long>(amount));
  String digits(rawDigits);
  String grouped;
  grouped.reserve(digits.length() + digits.length() / 3);
  for (size_t i = 0; i < digits.length(); ++i) {
    if (i > 0 && (digits.length() - i) % 3 == 0) grouped += '.';
    grouped += digits[i];
  }
  return "Rp " + grouped;
}

void drawHeader(const char* title) {
  tft.fillRect(0, 0, 320, 36, UI_HEADER);
  tft.drawFastHLine(0, 35, 320, UI_BORDER);
  tft.setTextColor(TFT_WHITE, UI_HEADER);
  tft.setTextSize(2);
  tft.setCursor(13, 10);
  tft.print(title);
}

void drawStatus() {
  const uint16_t color = WiFi.status() == WL_CONNECTED ? TFT_GREEN : TFT_RED;
  tft.fillRoundRect(240, 7, 70, 22, 10, UI_PANEL);
  tft.fillCircle(250, 18, 3, color);
  tft.setTextSize(1);
  tft.setTextColor(TFT_LIGHTGREY, UI_PANEL);
  tft.setCursor(258, 14);
  tft.print(WiFi.status() == WL_CONNECTED ? "ONLINE" : "OFFLINE");
}

void drawClock() {
  tft.fillRoundRect(10, 45, 300, 87, UI_PANEL, 14);
  tft.drawRoundRect(10, 45, 300, 87, 14, UI_BORDER);
  tm localTime{};
  if (getLocalTime(&localTime, 5)) {
    char timeText[10];
    char shortTimeText[6];
    char secondsText[3];
    char dateText[40];
    strftime(timeText, sizeof(timeText), "%H:%M:%S", &localTime);
    strftime(shortTimeText, sizeof(shortTimeText), "%H:%M", &localTime);
    strftime(secondsText, sizeof(secondsText), "%S", &localTime);
    static const char* weekdays[] = {
        "Minggu", "Senin", "Selasa", "Rabu", "Kamis", "Jumat", "Sabtu"};
    static const char* months[] = {"Jan", "Feb", "Mar", "Apr", "Mei", "Jun",
                                   "Jul", "Agu", "Sep", "Okt", "Nov", "Des"};
    snprintf(dateText, sizeof(dateText), "%s, %02d %s %04d",
             weekdays[localTime.tm_wday], localTime.tm_mday,
             months[localTime.tm_mon], localTime.tm_year + 1900);

    if (clockStyle == 1) {
      tft.setTextColor(UI_ACCENT, UI_PANEL);
      tft.setTextSize(5);
      tft.setCursor(79, 53);
      tft.print(shortTimeText);
      tft.setTextColor(TFT_WHITE, UI_PANEL);
      tft.setTextSize(2);
      tft.setCursor(250, 79);
      tft.print(secondsText);
      tft.setTextColor(TFT_LIGHTGREY, UI_PANEL);
      tft.setTextSize(1);
      tft.setCursor(97, 111);
      tft.print(dateText);
    } else if (clockStyle == 2) {
      constexpr float CLOCK_PI = 3.14159265f;
      constexpr float DEGREES_TO_RADIANS = CLOCK_PI / 180.0f;
      constexpr int CENTER_X = 62;
      constexpr int CENTER_Y = 88;
      constexpr int RADIUS = 31;
      tft.drawCircle(CENTER_X, CENTER_Y, RADIUS, UI_ACCENT);
      for (uint8_t mark = 0; mark < 12; ++mark) {
        const float angle =
            (mark * 30.0f - 90.0f) * DEGREES_TO_RADIANS;
        const int innerRadius = mark % 3 == 0 ? RADIUS - 7 : RADIUS - 4;
        tft.drawLine(
            CENTER_X + static_cast<int>(cosf(angle) * innerRadius),
            CENTER_Y + static_cast<int>(sinf(angle) * innerRadius),
            CENTER_X + static_cast<int>(cosf(angle) * (RADIUS - 2)),
            CENTER_Y + static_cast<int>(sinf(angle) * (RADIUS - 2)),
            TFT_LIGHTGREY);
      }
      const float secondAngle =
          (localTime.tm_sec * 6.0f - 90.0f) * DEGREES_TO_RADIANS;
      const float minuteAngle =
          ((localTime.tm_min + localTime.tm_sec / 60.0f) * 6.0f - 90.0f) *
          DEGREES_TO_RADIANS;
      const float hourAngle =
          ((localTime.tm_hour % 12 + localTime.tm_min / 60.0f) * 30.0f -
           90.0f) *
          DEGREES_TO_RADIANS;
      tft.drawLine(CENTER_X, CENTER_Y,
                   CENTER_X + static_cast<int>(cosf(hourAngle) * 15),
                   CENTER_Y + static_cast<int>(sinf(hourAngle) * 15), TFT_WHITE);
      tft.drawLine(CENTER_X, CENTER_Y,
                   CENTER_X + static_cast<int>(cosf(minuteAngle) * 23),
                   CENTER_Y + static_cast<int>(sinf(minuteAngle) * 23), UI_ACCENT);
      tft.drawLine(CENTER_X, CENTER_Y,
                   CENTER_X + static_cast<int>(cosf(secondAngle) * 25),
                   CENTER_Y + static_cast<int>(sinf(secondAngle) * 25), TFT_RED);
      tft.fillCircle(CENTER_X, CENTER_Y, 3, TFT_YELLOW);

      tft.setTextColor(UI_ACCENT, UI_PANEL);
      tft.setTextSize(3);
      tft.setCursor(119, 62);
      tft.print(shortTimeText);
      tft.setTextColor(TFT_LIGHTGREY, UI_PANEL);
      tft.setTextSize(1);
      tft.setCursor(120, 104);
      tft.print(secondsText);
      tft.setCursor(150, 104);
      tft.print("DETIK");
      tft.setCursor(120, 119);
      tft.print(dateText);
    } else {
      tft.setTextColor(UI_ACCENT, UI_PANEL);
      tft.setTextSize(4);
      tft.setCursor(64, 57);
      tft.print(timeText);
      tft.setTextColor(TFT_LIGHTGREY, UI_PANEL);
      tft.setTextSize(1);
      tft.setCursor(97, 111);
      tft.print(dateText);
    }
  } else {
    tft.setTextColor(TFT_YELLOW, UI_PANEL);
    tft.setTextSize(2);
    tft.setCursor(56, 80);
    tft.print("Menunggu sinkronisasi waktu");
  }
}

void drawStandby() {
  screen = Screen::Standby;
  setStandbyLed();
  tft.fillScreen(UI_BACKGROUND);
  drawHeader("CYD QRIS");
  drawStatus();
  drawClock();

  tft.fillRoundRect(10, 140, 300, 59, UI_PANEL, 12);
  tft.drawRoundRect(10, 140, 300, 59, 12, UI_BORDER);
  tft.setTextColor(TFT_LIGHTGREY, UI_PANEL);
  tft.setTextSize(1);
  tft.setCursor(21, 148);
  tft.print("TOTAL PEMASUKAN HARI INI");
  tft.setCursor(249, 148);
  tft.print(dailyTransactionCount);
  tft.print(" TRX");
  tft.setTextColor(TFT_GREEN, UI_PANEL);
  const String totalText = formatRupiah(dailyTotal);
  tft.setTextSize(totalText.length() <= 14 ? 2 : 1);
  tft.setCursor(21, 168);
  tft.print(formatRupiah(dailyTotal));
  tft.fillRoundRect(8, 207, 148, 27, 8, 0x123F);
  tft.fillRoundRect(164, 207, 148, 27, 8, UI_HEADER);
  tft.setTextColor(TFT_WHITE, 0x123F);
  tft.setTextSize(1);
  tft.setCursor(57, 217);
  tft.print("RIWAYAT  >");
  tft.setTextColor(UI_ACCENT, UI_HEADER);
  tft.setCursor(207, 217);
  tft.print("AKTIFKAN WEBUI");
}

void drawPayment() {
  screen = Screen::Payment;
  setPaymentLed();
  tft.fillScreen(UI_BACKGROUND);
  drawHeader("PEMBAYARAN MASUK");
  tft.fillRoundRect(8, 40, 304, 87, 16, TFT_DARKGREEN);
  tft.drawRoundRect(8, 40, 304, 87, 16, TFT_GREEN);
  tft.fillRoundRect(8, 132, 304, 100, 16, UI_PANEL);
  tft.drawRoundRect(8, 132, 304, 100, 16, UI_BORDER);
  tft.setTextColor(TFT_WHITE, TFT_DARKGREEN);
  tft.setTextSize(3);
  tft.setCursor(119, 48);
  tft.print("LUNAS");
  tft.drawFastHLine(35, 127, 250, 0x4FE0);
  tft.setTextColor(TFT_YELLOW, UI_PANEL);
  String amount = formatRupiah(currentPayment);
  const uint8_t amountSize = amount.length() <= 14 ? 3 : 2;
  const int16_t textWidth = amount.length() * 6 * amountSize;
  tft.setTextSize(amountSize);
  tft.setCursor((320 - textWidth) / 2, 165);
  tft.print(amount);
  tft.setTextColor(TFT_WHITE, UI_PANEL);
  tft.setTextSize(1);
  tft.setCursor(135, 208);
  tft.print("Terima kasih!");
  animationFrame = 0;
  lastAnimationFrameAt = 0;
  if (!littleFsReady || mediaManager.activeGifSlot() < 0 ||
      !LittleFS.exists(mediaManager.gifPath(mediaManager.activeGifSlot()).c_str())) {
    drawPaymentAnimation();
  }
}

void drawPaymentAnimation() {
  if (screen != Screen::Payment) return;
  tft.fillRect(22, 43, 30, 70, TFT_DARKGREEN);
  tft.fillRect(250, 43, 65, 70, TFT_DARKGREEN);
  if (animationStyle == 0) return;

  if (animationStyle == 1 || animationStyle == 3) {
    const int bounce = animationFrame % 8 < 4
                           ? animationFrame % 4 * 2
                           : (7 - animationFrame % 8) * 2;
    const int centerY = 79 - bounce;
    tft.fillCircle(282, centerY, 18, TFT_YELLOW);
    tft.drawCircle(282, centerY, 18, 0xFD20);
    tft.fillCircle(276, centerY - 4, 2, TFT_BLACK);
    tft.fillCircle(288, centerY - 4, 2, TFT_BLACK);
    tft.drawPixel(278, centerY + 5, TFT_BLACK);
    tft.drawPixel(282, centerY + 7, TFT_BLACK);
    tft.drawPixel(286, centerY + 5, TFT_BLACK);
  }

  if (animationStyle == 2 || animationStyle == 3) {
    static const uint16_t colors[] = {
        TFT_CYAN, TFT_YELLOW, TFT_WHITE, 0xF81F, TFT_GREEN, 0xFD20};
    for (uint8_t i = 0; i < 6; ++i) {
      const int x = i % 2 == 0 ? 27 + (i * 3) % 17 : 299 - (i * 5) % 17;
      const int y = 46 + (animationFrame * (i + 2) + i * 13) % 65;
      if (i % 3 == 0) tft.fillRoundRect(x, y, 4, 8, 2, colors[i]);
      else tft.fillCircle(x, y, 2, colors[i]);
    }
  }
  ++animationFrame;
}

uint16_t paymentGifLine[MAX_GIF_WIDTH];

void* openPaymentGif(const char*, int32_t* fileSize) {
  const String path = mediaManager.gifPath(mediaManager.activeGifSlot());
  File* file =
      new (std::nothrow) File(LittleFS.open(path.c_str(), "r"));
  if (file == nullptr || !*file) {
    delete file;
    return nullptr;
  }
  *fileSize = static_cast<int32_t>(file->size());
  return file;
}

void closePaymentGif(void* handle) {
  File* file = static_cast<File*>(handle);
  if (file != nullptr) {
    file->close();
    delete file;
  }
}

int32_t readPaymentGif(GIFFILE* gifFile, uint8_t* buffer, int32_t length) {
  File* file = static_cast<File*>(gifFile->fHandle);
  if (file == nullptr || length <= 0) return 0;
  const int32_t bytesRead = static_cast<int32_t>(file->read(buffer, length));
  gifFile->iPos += bytesRead;
  return bytesRead;
}

int32_t seekPaymentGif(GIFFILE* gifFile, int32_t position) {
  File* file = static_cast<File*>(gifFile->fHandle);
  if (file == nullptr || position < 0 || !file->seek(position)) return -1;
  gifFile->iPos = position;
  return position;
}

void drawPaymentGifLine(GIFDRAW* draw) {
  const int canvasX = (320 - draw->iCanvasWidth) / 2;
  const int screenY = 40 + draw->iY + draw->y;
  if (screenY < 40 || screenY >= 124) return;

  const int firstX = max(0, canvasX + draw->iX);
  const int lastX = min(320, canvasX + draw->iX + draw->iWidth);
  if (lastX <= firstX) return;

  const int sourceOffset = firstX - canvasX - draw->iX;
  const int count = lastX - firstX;
  for (int i = 0; i < count; ++i) {
    const uint8_t colorIndex = draw->pPixels[sourceOffset + i];
    paymentGifLine[i] =
        draw->ucHasTransparency && colorIndex == draw->ucTransparent
            ? TFT_DARKGREEN
            : draw->pPalette[colorIndex];
  }
  tft.pushImage(firstX, screenY, count, 1, paymentGifLine);
}

struct PaymentAudioBuffer {
  uint8_t* samples;
  size_t length;
  uint8_t volume;
};

void playPaymentAudioTask(void* argument) {
  PaymentAudioBuffer* audio = static_cast<PaymentAudioBuffer*>(argument);
  i2s_config_t config{};
  config.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_TX |
                                        I2S_MODE_DAC_BUILT_IN);
  config.sample_rate = AUDIO_SAMPLE_RATE;
  config.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  config.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
  config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  config.intr_alloc_flags = 0;
  config.dma_buf_count = AUDIO_DMA_BUFFER_COUNT;
  config.dma_buf_len = AUDIO_DMA_BUFFER_LENGTH;
  config.use_apll = false;
  config.tx_desc_auto_clear = true;
  config.fixed_mclk = 0;

  if (i2s_driver_install(I2S_NUM_0, &config, 0, nullptr) != ESP_OK) {
    Serial.println("Unable to start I2S DAC for uploaded notification audio");
    free(audio->samples);
    delete audio;
    paymentAudioPlaying = false;
    vTaskDelete(nullptr);
    return;
  }
  if (i2s_set_pin(I2S_NUM_0, nullptr) != ESP_OK ||
      i2s_set_dac_mode(I2S_DAC_CHANNEL_LEFT_EN) != ESP_OK) {
    Serial.println("Unable to configure the GPIO 26 audio output");
    i2s_driver_uninstall(I2S_NUM_0);
    free(audio->samples);
    delete audio;
    paymentAudioPlaying = false;
    vTaskDelete(nullptr);
    return;
  }

  int16_t output[128];
  size_t position = 0;
  while (position < audio->length) {
    const size_t count = min(sizeof(output) / sizeof(output[0]),
                             audio->length - position);
    for (size_t i = 0; i < count; ++i) {
      const int16_t centered = static_cast<int16_t>(audio->samples[position + i]) -
                               128;
      output[i] = static_cast<int16_t>(
          centered * 256L * audio->volume / 100);
    }
    size_t written = 0;
    if (i2s_write(I2S_NUM_0, output, count * sizeof(output[0]), &written,
                  portMAX_DELAY) != ESP_OK) {
      break;
    }
    position += written / sizeof(output[0]);
  }

  vTaskDelay(pdMS_TO_TICKS(AUDIO_DMA_BUFFER_COUNT *
                           AUDIO_DMA_BUFFER_LENGTH * 1000UL /
                           AUDIO_SAMPLE_RATE));
  i2s_zero_dma_buffer(I2S_NUM_0);
  i2s_driver_uninstall(I2S_NUM_0);
  dacWrite(SPEAKER_PIN, 128);
  free(audio->samples);
  delete audio;
  paymentAudioPlaying = false;
  vTaskDelete(nullptr);
}

PaymentAudioBuffer* loadPaymentAudio() {
  const String path = mediaManager.wavPath(mediaManager.activeWavSlot());
  if (!littleFsReady || speechMuted || path.isEmpty() ||
      !LittleFS.exists(path.c_str())) {
    return nullptr;
  }

  File file = LittleFS.open(path, "r");
  if (!file || file.size() <= 44 ||
      file.size() > MediaManager::MAX_WAV_FILE_BYTES) {
    return nullptr;
  }
  const size_t sampleCount = file.size() - 44;
  uint8_t* samples = static_cast<uint8_t*>(malloc(sampleCount));
  PaymentAudioBuffer* audio = new (std::nothrow) PaymentAudioBuffer{
      samples, sampleCount, speechVolume};
  if (samples == nullptr || audio == nullptr ||
      !file.seek(44) || file.read(samples, sampleCount) != sampleCount) {
    free(samples);
    delete audio;
    return nullptr;
  }
  return audio;
}

bool startPaymentAudio(PaymentAudioBuffer* audio) {
  if (audio == nullptr) return false;
  paymentAudioPlaying = true;
  if (xTaskCreatePinnedToCore(playPaymentAudioTask, "payment-audio", 4096,
                              audio, 3, nullptr, 0) != pdPASS) {
    paymentAudioPlaying = false;
    free(audio->samples);
    delete audio;
    return false;
  }
  return true;
}

bool openPaymentGif() {
  const String path = mediaManager.gifPath(mediaManager.activeGifSlot());
  if (!littleFsReady || path.isEmpty() ||
      !LittleFS.exists(path.c_str())) return false;
  if (!paymentGif.open(path.c_str(), openPaymentGif, closePaymentGif,
                       readPaymentGif, seekPaymentGif, drawPaymentGifLine)) {
    return false;
  }
  if (paymentGif.getCanvasWidth() > MAX_GIF_WIDTH ||
      paymentGif.getCanvasHeight() > MAX_GIF_HEIGHT) {
    paymentGif.close();
    return false;
  }
  return true;
}

void playPaymentMedia() {
  PaymentAudioBuffer* audio = loadPaymentAudio();
  const uint32_t audioDuration =
      audio == nullptr ? 0 : audio->length * 1000UL / AUDIO_SAMPLE_RATE;
  bool gifOpen = openPaymentGif();
  GIFINFO gifInfo{};
  if (gifOpen) paymentGif.getInfo(&gifInfo);
  const uint32_t gifDuration =
      gifOpen && gifInfo.iDuration > 0
          ? min(static_cast<uint32_t>(gifInfo.iDuration),
                MAX_MEDIA_PLAYBACK_MS)
          : gifOpen ? 3000UL
          : 0;
  const uint32_t targetDuration =
      min(max(audioDuration, gifDuration), MAX_MEDIA_PLAYBACK_MS);
  const bool audioStarted = startPaymentAudio(audio);
  if (targetDuration == 0 && !audioStarted) {
    if (gifOpen) paymentGif.close();
    return;
  }

  const uint32_t startedAt = millis();
  uint32_t lastBuiltInFrameAt = 0;
  uint32_t nextGifFrameAt = 0;
  while (screen == Screen::Payment &&
         (millis() - startedAt < targetDuration || paymentAudioPlaying)) {
    const uint32_t now = millis();
    if (gifOpen && static_cast<int32_t>(now - nextGifFrameAt) >= 0) {
      int frameDelay = 100;
      if (!paymentGif.playFrame(false, &frameDelay)) {
        paymentGif.close();
        gifOpen = openPaymentGif();
        if (!gifOpen) continue;
        frameDelay = 100;
      }
      nextGifFrameAt = now + static_cast<uint32_t>(max(frameDelay, 20));
    } else if (!gifOpen && now - lastBuiltInFrameAt >= 140) {
      lastBuiltInFrameAt = now;
      drawPaymentAnimation();
    }
    yield();
    delay(1);
  }
  if (gifOpen) paymentGif.close();
}

void drawHistory() {
  screen = Screen::History;
  setStandbyLed();
  tft.fillScreen(UI_BACKGROUND);
  drawHeader("RIWAYAT TERAKHIR");
  drawStatus();

  for (int i = 0; i < 5; ++i) {
    const int y = 39 + i * 36;
    tft.fillRoundRect(8, y, 304, 31, 7, UI_PANEL);
    tft.drawRoundRect(8, y, 304, 31, 7, UI_BORDER);
    if (history[i].amount == 0) {
      tft.setTextColor(TFT_DARKGREY, UI_PANEL);
      tft.setTextSize(1);
      tft.setCursor(19, y + 12);
      tft.print("Belum ada transaksi");
      continue;
    }

    char timeText[18] = "Waktu tidak ada";
    tm localTime{};
    if (localtime_r(&history[i].timestamp, &localTime)) {
      strftime(timeText, sizeof(timeText), "%d/%m %H:%M", &localTime);
    }
    tft.setTextColor(UI_ACCENT, UI_PANEL);
    tft.setTextSize(1);
    tft.setCursor(17, y + 11);
    tft.print(timeText);
    tft.setTextColor(TFT_GREEN, UI_PANEL);
    String amountText = formatRupiah(history[i].amount);
    const uint8_t amountSize = amountText.length() <= 14 ? 2 : 1;
    tft.setTextSize(amountSize);
    tft.setCursor(310 - amountText.length() * 6 * amountSize, y + 7);
    tft.print(amountText);
  }
  tft.setTextColor(TFT_LIGHTGREY, UI_BACKGROUND);
  tft.setTextSize(1);
  tft.setCursor(238, 225);
  tft.print("WEBUI");
  tft.setCursor(12, 225);
  tft.print("Sentuh untuk kembali");
}

void drawSetupQrCode() {
  constexpr uint8_t QR_VERSION = 4;
  constexpr uint16_t QR_MODULES = QR_VERSION * 4 + 17;
  constexpr uint16_t QR_BUFFER_SIZE =
      (QR_MODULES * QR_MODULES + 7) / 8;
  constexpr uint8_t MODULE_SCALE = 3;
  constexpr uint8_t QUIET_ZONE = 4;
  constexpr int QR_X = 8;
  constexpr int QR_Y = 52;

  const String wifiPayload =
      "WIFI:T:WPA;S:" + setupSsid + ";P:" + setupPassword + ";;";
  QRCode qrCode{};
  uint8_t qrData[QR_BUFFER_SIZE];
  if (qrcode_initText(&qrCode, qrData, QR_VERSION, ECC_LOW,
                      wifiPayload.c_str()) != 0) {
    Serial.println("Failed to generate setup Wi-Fi QR code");
    tft.setTextColor(TFT_RED, UI_BACKGROUND);
    tft.setTextSize(1);
    tft.setCursor(QR_X, QR_Y);
    tft.print("QR Wi-Fi gagal dibuat");
    return;
  }

  const int qrSize = (qrCode.size + QUIET_ZONE * 2) * MODULE_SCALE;
  tft.fillRect(QR_X, QR_Y, qrSize, qrSize, TFT_WHITE);
  for (uint8_t y = 0; y < qrCode.size; ++y) {
    for (uint8_t x = 0; x < qrCode.size; ++x) {
      if (qrcode_getModule(&qrCode, x, y)) {
        tft.fillRect(QR_X + (x + QUIET_ZONE) * MODULE_SCALE,
                     QR_Y + (y + QUIET_ZONE) * MODULE_SCALE,
                     MODULE_SCALE, MODULE_SCALE, TFT_BLACK);
      }
    }
  }
}

String makeSetupPassword() {
  constexpr char PASSWORD_CHARACTERS[] =
      "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789";
  String password;
  password.reserve(12);
  for (uint8_t i = 0; i < 12; ++i) {
    password += PASSWORD_CHARACTERS[
        esp_random() % (sizeof(PASSWORD_CHARACTERS) - 1)];
  }
  return password;
}

void drawSetupScreen() {
  screen = Screen::Setup;
  setLed(false, false, true);
  tft.fillScreen(UI_BACKGROUND);
  drawHeader("WEBUI AKTIF");
  drawSetupQrCode();
  tft.setTextColor(TFT_WHITE, UI_BACKGROUND);
  tft.setTextSize(1);
  tft.setCursor(143, 57);
  tft.print("1. Pindai QR untuk Wi-Fi");
  tft.setCursor(143, 79);
  tft.print("2. Buka browser:");
  tft.setTextColor(UI_ACCENT, UI_BACKGROUND);
  tft.setCursor(143, 95);
  tft.print("http://192.168.4.1");
  tft.setTextColor(TFT_LIGHTGREY, UI_BACKGROUND);
  tft.setCursor(143, 121);
  tft.print("Jaringan:");
  tft.setTextColor(TFT_WHITE, UI_BACKGROUND);
  tft.setCursor(143, 137);
  tft.print(setupSsid);
  tft.setTextColor(TFT_LIGHTGREY, UI_BACKGROUND);
  tft.setCursor(143, 155);
  tft.print("Sandi Wi-Fi:");
  tft.setTextColor(UI_ACCENT, UI_BACKGROUND);
  tft.setTextSize(2);
  tft.setCursor(143, 171);
  tft.print(setupPassword);
  tft.setTextColor(TFT_LIGHTGREY, UI_BACKGROUND);
  tft.setTextSize(1);
  tft.setCursor(18, 220);
  tft.print("Sentuh layar untuk mematikan WebUI");
}

void persistHistory() {
  for (int i = 0; i < 5; ++i) {
    const String amountKey = "amount" + String(i);
    const String timeKey = "epoch" + String(i);
    const String updateKey = "update" + String(i);
    preferences.putULong64(amountKey.c_str(), history[i].amount);
    preferences.putULong(timeKey.c_str(),
                         static_cast<uint32_t>(history[i].timestamp));
    preferences.putLong(updateKey.c_str(), history[i].updateId);
  }
  preferences.putULong64("daily", dailyTotal);
  preferences.putUInt("daykey", dayKey);
  preferences.putUInt("dailyCount", dailyTransactionCount);
}

void loadSettingsAndHistory() {
  preferences.begin("qris", false);
  wifiSsid = preferences.getString("ssid", "");
  wifiPassword = preferences.getString("wifiPassword", "");
  telegramToken = preferences.getString("botToken", "");
  telegramChatId = preferences.getString("chatId", "");
  bot.updateToken(telegramToken);
  speechVolume = preferences.getUChar("volume", 80);
  displayBrightness = preferences.getUChar("brightness", 100);
  if (displayBrightness < 20) displayBrightness = 20;
  if (displayBrightness > 100) displayBrightness = 100;
  clockStyle = preferences.getUChar("clockStyle", 0);
  if (clockStyle > 2) clockStyle = 0;
  mediaManager.loadSettings();
  speechMuted = preferences.getBool("muted", false);
  dailyReportEnabled = preferences.getBool("reportEnabled", true);
  dailyReportHour = preferences.getUChar("reportHour", 21);
  animationStyle = preferences.getUChar("animationStyle", 3);
  lastProcessedUpdateId = preferences.getLong("lastUpdate", 0);
  lastTelegramCheckEpoch = preferences.getUInt("lastTgCheck", 0);
  lastReportDayKey = preferences.getUInt("reportDay", 0);

  for (int i = 0; i < 5; ++i) {
    const String amountKey = "amount" + String(i);
    const String timeKey = "epoch" + String(i);
    const String updateKey = "update" + String(i);
    history[i].amount = preferences.getULong64(amountKey.c_str(), 0);
    history[i].timestamp = preferences.getULong(timeKey.c_str(), 0);
    history[i].updateId = preferences.getLong(updateKey.c_str(), 0);
  }
  dailyTotal = preferences.getULong64("daily", 0);
  dayKey = preferences.getUInt("daykey", 0);
  dailyTransactionCount = preferences.getUInt("dailyCount", 0);
}

void resetDailyTotalIfNeeded() {
  tm localTime{};
  if (!getLocalTime(&localTime, 5)) return;
  const uint32_t today = localDayKey(localTime);
  if (today != dayKey) {
    dayKey = today;
    dailyTotal = 0;
    dailyTransactionCount = 0;
    persistHistory();
    if (screen == Screen::Standby) drawStandby();
  }
}

bool parseAmount(const String& text, uint64_t& amount) {
  String upper = text;
  upper.toUpperCase();
  int position = upper.indexOf("RP");
  if (position < 0) return false;
  position += 2;

  uint64_t parsed = 0;
  bool foundDigit = false;
  while (position < static_cast<int>(text.length())) {
    const char c = text[position++];
    if (c >= '0' && c <= '9') {
      foundDigit = true;
      const uint64_t digit = static_cast<uint8_t>(c - '0');
      if (parsed > (std::numeric_limits<uint64_t>::max() - digit) / 10) {
        return false;
      }
      parsed = parsed * 10 + digit;
    } else if (foundDigit && (c == '.' || c == ',' || c == ' ')) {
      continue;
    } else if (!foundDigit && (c == ' ' || c == ':' || c == '.' || c == ',')) {
      continue;
    } else if (foundDigit) {
      break;
    }
  }
  if (!foundDigit || parsed == 0) return false;
  amount = parsed;
  return true;
}

void playVoice(VoiceId id) {
  if (speechMuted && !speechTestOverride) return;
  if (id >= VOICE_COUNT) return;
  VoiceClip clip{};
  memcpy_P(&clip, &VOICE_CLIPS[id], sizeof(clip));
  const uint32_t samplePeriodUs = 1000000UL / VOICE_SAMPLE_RATE;
  uint32_t nextSampleAt = micros();
  for (uint32_t i = 0; i < clip.length; ++i) {
    const int centered = static_cast<int>(
                             pgm_read_byte(VOICE_PCM + clip.offset + i)) -
                         128;
    const int adjusted = 128 + centered * speechVolume / 100;
    dacWrite(SPEAKER_PIN, static_cast<uint8_t>(adjusted));
    nextSampleAt += samplePeriodUs;
    while (static_cast<int32_t>(nextSampleAt - micros()) > 0) {}
    if ((i & 0xFF) == 0) {
      yield();
      const uint32_t now = millis();
      if (screen == Screen::Payment && animationStyle != 0 &&
          now - lastAnimationFrameAt >= 140) {
        lastAnimationFrameAt = now;
        drawPaymentAnimation();
      }
    }
  }
  dacWrite(SPEAKER_PIN, 128);
  delay(55);
}

void speakUnderThousand(uint16_t number) {
  static const VoiceId digits[] = {
      VOICE_NOL, VOICE_SATU, VOICE_DUA, VOICE_TIGA, VOICE_EMPAT,
      VOICE_LIMA, VOICE_ENAM, VOICE_TUJUH, VOICE_DELAPAN, VOICE_SEMBILAN};

  if (number >= 100) {
    const uint8_t hundreds = number / 100;
    if (hundreds == 1) playVoice(VOICE_SERATUS);
    else {
      playVoice(digits[hundreds]);
      playVoice(VOICE_RATUS);
    }
    number %= 100;
  }
  if (number >= 20) {
    playVoice(digits[number / 10]);
    playVoice(VOICE_PULUH);
    number %= 10;
  } else if (number == 10) {
    playVoice(VOICE_SEPULUH);
    return;
  } else if (number == 11) {
    playVoice(VOICE_SEBELAS);
    return;
  } else if (number >= 12) {
    playVoice(digits[number - 10]);
    playVoice(VOICE_BELAS);
    return;
  }
  if (number > 0) playVoice(digits[number]);
}

void speakRupiah(uint64_t amount) {
  playVoice(VOICE_NOTIFICATION);
  delay(180);
  if (amount > 999999999999999ULL) {
    playVoice(VOICE_TOO_LARGE);
    return;
  }

  static const uint64_t scales[] = {
      1000000000000ULL, 1000000000ULL, 1000000ULL, 1000ULL};
  static const VoiceId scaleVoices[] = {
      VOICE_TRILIUN, VOICE_MILIAR, VOICE_JUTA, VOICE_RIBU};
  bool spokeNumber = false;
  for (size_t i = 0; i < 4; ++i) {
    const uint16_t group = static_cast<uint16_t>(amount / scales[i]);
    if (group == 0) continue;
    if (i == 3 && group == 1) {
      playVoice(VOICE_SERIBU);
    } else {
      speakUnderThousand(group);
      playVoice(scaleVoices[i]);
    }
    amount %= scales[i];
    spokeNumber = true;
  }
  if (amount > 0) {
    speakUnderThousand(static_cast<uint16_t>(amount));
    spokeNumber = true;
  }
  if (!spokeNumber) playVoice(VOICE_NOL);
  playVoice(VOICE_RUPIAH);
}

bool hasPaymentUpdate(long updateId) {
  for (const Transaction& item : history) {
    if (updateId != 0 && item.updateId == updateId) return true;
  }
  return false;
}

void recordPayment(uint64_t amount, long updateId) {
  if (dailyTotal > std::numeric_limits<uint64_t>::max() - amount) {
    Serial.println("Rejected QRIS update: daily total would overflow");
    return;
  }

  for (int i = 4; i > 0; --i) history[i] = history[i - 1];
  history[0].amount = amount;
  history[0].timestamp = timeIsValid() ? time(nullptr) : 0;
  history[0].updateId = updateId;
  dailyTotal += amount;
  ++dailyTransactionCount;
  persistHistory();

  currentPayment = amount;
  paymentStartedAt = millis();
  drawPayment();
  playPaymentMedia();
  drawPayment();
  speakRupiah(amount);
}

void sendTelegramReply(const String& text) {
  if (!bot.sendMessage(telegramChatId, text, "")) {
    Serial.println("Telegram reply failed");
  }
}

void handleTelegramCommand(const String& text) {
  const int separator = text.indexOf(' ');
  String command = separator < 0 ? text : text.substring(0, separator);
  String argument = separator < 0 ? "" : text.substring(separator + 1);
  command.toLowerCase();
  argument.trim();
  const int mention = command.indexOf('@');
  if (mention >= 0) command.remove(mention);

  if (command == "/help" || command == "/start") {
    sendTelegramReply(
        "Perintah CYD QRIS:\n/status - status koneksi\n/hariini - total hari ini"
        "\n/riwayat - 5 transaksi terakhir\n/mute atau /suara"
        "\n/volume 0-100\n/test - uji ucapan");
  } else if (command == "/status") {
    String status = "Wi-Fi: ";
    status += WiFi.status() == WL_CONNECTED ? "terhubung" : "terputus";
    status += telegramToken.isEmpty() ? "\nTelegram: token belum diatur"
                                      : "\nTelegram: polling aktif";
    status += "\nPemeriksaan terakhir: ";
    if (lastTelegramCheckEpoch != 0) {
      const time_t lastCheck = static_cast<time_t>(lastTelegramCheckEpoch);
      tm checkTime{};
      if (localtime_r(&lastCheck, &checkTime)) {
        char checkText[24];
        strftime(checkText, sizeof(checkText), "%d/%m %H:%M WIB", &checkTime);
        status += checkText;
      } else {
        status += "tersimpan";
      }
    } else {
      status += "belum tersedia";
    }
    status += "\nSuara: ";
    status += speechMuted ? "senyap" : "aktif";
    status += " (" + String(speechVolume) + "%)";
    status += "\nPemasukan hari ini: " + formatRupiah(dailyTotal);
    status += " (" + String(dailyTransactionCount) + " transaksi)";
    if (timeIsValid()) {
      tm localTime{};
      if (getLocalTime(&localTime, 5)) {
        char timeText[24];
        strftime(timeText, sizeof(timeText), "%d/%m/%Y %H:%M WIB", &localTime);
        status += "\nWaktu: ";
        status += timeText;
      }
    } else {
      status += "\nWaktu: belum tersinkron";
    }
    sendTelegramReply(status);
  } else if (command == "/hariini") {
    sendTelegramReply("Pemasukan hari ini: " + formatRupiah(dailyTotal) +
                      "\nJumlah transaksi: " + String(dailyTransactionCount));
  } else if (command == "/riwayat") {
    String result = "5 transaksi terakhir:";
    for (const Transaction& item : history) {
      if (item.amount == 0) continue;
      result += "\n- " + formatRupiah(item.amount);
    }
    sendTelegramReply(result);
  } else if (command == "/mute") {
    speechMuted = true;
    preferences.putBool("muted", true);
    sendTelegramReply("Ucapan transaksi dimatikan. Gunakan /suara untuk mengaktifkan.");
  } else if (command == "/suara") {
    speechMuted = false;
    preferences.putBool("muted", false);
    sendTelegramReply("Ucapan transaksi diaktifkan.");
  } else if (command == "/volume") {
    if (argument.isEmpty()) {
      sendTelegramReply("Volume saat ini " + String(speechVolume) +
                        "%. Atur dengan /volume 0 sampai /volume 100.");
      return;
    }
    bool numeric = true;
    for (size_t i = 0; i < argument.length(); ++i) {
      if (argument[i] < '0' || argument[i] > '9') numeric = false;
    }
    const int value = argument.toInt();
    if (!numeric || value < 0 || value > 100) {
      sendTelegramReply("Volume harus antara 0 dan 100.");
      return;
    }
    speechVolume = static_cast<uint8_t>(value);
    preferences.putUChar("volume", speechVolume);
    sendTelegramReply("Volume ucapan diatur ke " + String(speechVolume) + "%.");
  } else if (command == "/test") {
    if (speechMuted || speechVolume == 0) {
      sendTelegramReply("Ucapan sedang senyap. Aktifkan dengan /suara.");
      return;
    }
    sendTelegramReply("Memutar contoh ucapan Rp 25.000.");
    speakRupiah(25000);
  }
}

void handleTelegramMessage(const int index) {
  if (bot.messages[index].chat_id != telegramChatId) return;
  const String text = bot.messages[index].text;
  if (text.startsWith("/")) {
    handleTelegramCommand(text);
    return;
  }

  String upper = text;
  upper.toUpperCase();
  if (upper.indexOf("QRIS") < 0) return;

  uint64_t amount = 0;
  if (parseAmount(text, amount) &&
      !hasPaymentUpdate(bot.messages[index].update_id)) {
    recordPayment(amount, bot.messages[index].update_id);
  }
}

void handlePortalActivity() { lastPortalActivityAt = millis(); }

void handlePortalConfig() {
  lastPortalActivityAt = millis();
  const bool wifiConnected = WiFi.status() == WL_CONNECTED;
  const String body =
      "{\"ssid\":\"" + jsonEscape(wifiSsid) +
      "\",\"telegramConfigured\":" +
      ((telegramToken.length() && telegramChatId.length()) ? "true" : "false") +
      ",\"wifiConnected\":" + (wifiConnected ? "true" : "false") +
      ",\"rssi\":" + String(wifiConnected ? WiFi.RSSI() : 0) +
      ",\"ip\":\"" + (wifiConnected ? WiFi.localIP().toString() : "") +
      "\",\"lastTelegramCheck\":" + String(lastTelegramCheckEpoch) +
      ",\"speechVolume\":" + String(speechVolume) +
      ",\"displayBrightness\":" + String(displayBrightness) +
      ",\"clockStyle\":" + String(clockStyle) +
      ",\"speechMuted\":" + (speechMuted ? "true" : "false") +
      ",\"reportEnabled\":" + (dailyReportEnabled ? "true" : "false") +
      ",\"reportHour\":" + String(dailyReportHour) +
      ",\"animationStyle\":" + String(animationStyle) + "}";
  webServer.send(200, "application/json", body);
}

void handleWifiScan() {
  lastPortalActivityAt = millis();
  WiFi.scanDelete();
  const int count = WiFi.scanNetworks(false, true);
  String body = "[";
  bool first = true;
  for (int i = 0; i < count; ++i) {
    const String name = WiFi.SSID(i);
    if (name.isEmpty()) continue;
    if (!first) body += ',';
    first = false;
    body += "{\"ssid\":\"" + jsonEscape(name) + "\",\"rssi\":" +
            String(WiFi.RSSI(i)) + ",\"secure\":" +
            (WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "false" : "true") +
            "}";
  }
  body += ']';
  WiFi.scanDelete();
  webServer.send(200, "application/json", body);
}

bool validChatId(const String& value) {
  if (value.isEmpty()) return false;
  for (size_t i = 0; i < value.length(); ++i) {
    if (i == 0 && value[i] == '-') continue;
    if (value[i] < '0' || value[i] > '9') return false;
  }
  return value != "-";
}

void handlePortalTestTelegram() {
  lastPortalActivityAt = millis();
  if (WiFi.status() != WL_CONNECTED) {
    webServer.send(503, "text/plain; charset=utf-8",
                   "CYD belum terhubung ke Wi-Fi internet.");
    return;
  }
  String testToken = webServer.arg("botToken");
  String testChatId = webServer.arg("chatId");
  testToken.trim();
  testChatId.trim();
  if (testToken.isEmpty()) testToken = telegramToken;
  if (testChatId.isEmpty()) testChatId = telegramChatId;
  if (testToken.isEmpty() || !validChatId(testChatId)) {
    webServer.send(400, "text/plain; charset=utf-8",
                   "Isi bot token dan chat ID terlebih dahulu.");
    return;
  }

  bot.updateToken(testToken);
  const bool tokenValid = bot.getMe();
  const bool messageSent =
      tokenValid && bot.sendMessage(testChatId, "CYD QRIS: uji Telegram berhasil.", "");
  bot.updateToken(telegramToken);

  if (tokenValid && messageSent) {
    lastTelegramCheckEpoch = timeIsValid() ? time(nullptr) : 0;
    preferences.putUInt("lastTgCheck", lastTelegramCheckEpoch);
    webServer.send(200, "text/plain; charset=utf-8",
                   "Berhasil: bot valid dan pesan uji sudah dikirim.");
  } else if (tokenValid) {
    webServer.send(400, "text/plain; charset=utf-8",
                   "Token valid, tetapi pesan gagal dikirim. Pastikan chat sudah /start.");
  } else {
    webServer.send(400, "text/plain; charset=utf-8",
                   "Gagal menghubungi bot. Periksa Wi-Fi dan token.");
  }
}

void handlePortalTestVoice() {
  lastPortalActivityAt = millis();
  speechTestOverride = true;
  speakRupiah(25000);
  speechTestOverride = false;
  webServer.send(200, "text/plain; charset=utf-8",
                 "Contoh suara selesai. Jika tidak terdengar, periksa speaker GPIO26.");
}

void handlePortalSave() {
  lastPortalActivityAt = millis();
  String newSsid = webServer.arg("ssid");
  if (newSsid.isEmpty()) {
    webServer.send(400, "text/plain; charset=utf-8", "Pilih jaringan Wi-Fi.");
    return;
  }

  String newWifiPassword = webServer.arg("wifiPassword");
  const bool openNetwork = webServer.hasArg("openNetwork");
  if (newWifiPassword.isEmpty() && newSsid == wifiSsid && !openNetwork) {
    newWifiPassword = wifiPassword;
  }

  String newToken = webServer.arg("botToken");
  String newChatId = webServer.arg("chatId");
  const int newVolume = webServer.arg("speechVolume").toInt();
  const int newBrightness = webServer.arg("displayBrightness").toInt();
  const int newClockStyle = webServer.arg("clockStyle").toInt();
  const int newReportHour = webServer.arg("reportHour").toInt();
  const int newAnimationStyle = webServer.arg("animationStyle").toInt();
  newToken.trim();
  newChatId.trim();
  if (newVolume < 0 || newVolume > 100 ||
      newBrightness < 20 || newBrightness > 100 ||
      newClockStyle < 0 || newClockStyle > 2 ||
      newReportHour < 0 || newReportHour > 23 ||
      newAnimationStyle < 0 || newAnimationStyle > 3) {
    webServer.send(400, "text/plain; charset=utf-8",
                   "Nilai volume, jam laporan, atau animasi tidak valid.");
    return;
  }
  if (webServer.hasArg("clearTelegram")) {
    newToken = "";
    newChatId = "";
  } else {
    if (newToken.isEmpty()) newToken = telegramToken;
    if (newChatId.isEmpty()) newChatId = telegramChatId;
    if (newToken.isEmpty() != newChatId.isEmpty()) {
      webServer.send(400, "text/plain; charset=utf-8",
                     "Isi bot token dan chat ID, atau kosongkan keduanya.");
      return;
    }
    if (!newChatId.isEmpty() && !validChatId(newChatId)) {
      webServer.send(400, "text/plain; charset=utf-8",
                     "Chat ID harus berupa angka (boleh diawali tanda minus).");
      return;
    }
  }

  if (newToken != telegramToken) {
    lastProcessedUpdateId = 0;
    preferences.putLong("lastUpdate", 0);
    for (Transaction& item : history) item.updateId = 0;
    persistHistory();
  }
  preferences.putString("ssid", newSsid);
  preferences.putString("wifiPassword", newWifiPassword);
  preferences.putString("botToken", newToken);
  preferences.putString("chatId", newChatId);
  preferences.putUChar("volume", static_cast<uint8_t>(newVolume));
  preferences.putUChar("brightness", static_cast<uint8_t>(newBrightness));
  preferences.putUChar("clockStyle", static_cast<uint8_t>(newClockStyle));
  preferences.putBool("muted", webServer.hasArg("speechMuted"));
  preferences.putBool("reportEnabled", webServer.hasArg("reportEnabled"));
  preferences.putUChar("reportHour", static_cast<uint8_t>(newReportHour));
  preferences.putUChar("animationStyle",
                       static_cast<uint8_t>(newAnimationStyle));
  displayBrightness = static_cast<uint8_t>(newBrightness);
  ledcWrite(BACKLIGHT_CHANNEL, displayBrightness * 255U / 100U);

  webServer.send(200, "text/html; charset=utf-8",
                 "<!doctype html><meta charset='utf-8'><meta name='viewport' "
                 "content='width=device-width'><h2>Pengaturan tersimpan</h2>"
                 "<p>CYD akan restart dan mencoba tersambung ke jaringan baru. "
                 "Hubungkan ponsel kembali ke Wi-Fi biasa.</p>");
  delay(800);
  ESP.restart();
}

void startConfigPortal() {
  portalActive = true;
  lastPortalActivityAt = millis();
  WiFi.mode(WIFI_AP_STA);
  if (!WiFi.softAPConfig(PORTAL_IP, PORTAL_GATEWAY, PORTAL_MASK)) {
    tft.fillScreen(TFT_BLACK);
    tft.setTextColor(TFT_RED, TFT_BLACK);
    tft.setTextSize(2);
    tft.setCursor(20, 80);
    tft.print("Gagal mengatur IP setup");
    return;
  }

  String mac = WiFi.macAddress();
  mac.replace(":", "");
  String suffix = mac.substring(mac.length() - 6);
  suffix.toUpperCase();
  setupSsid = "CYD-QRIS-" + suffix;
  setupPassword = makeSetupPassword();
  if (!WiFi.softAP(setupSsid.c_str(), setupPassword.c_str())) {
    tft.fillScreen(TFT_BLACK);
    tft.setTextColor(TFT_RED, TFT_BLACK);
    tft.setTextSize(2);
    tft.setCursor(20, 80);
    tft.print("Gagal memulai Wi-Fi setup");
    return;
  }

  dnsServer.start(DNS_PORT, "*", PORTAL_IP);
  const WebUiHandlers handlers = {
      handlePortalActivity, handlePortalConfig, handleWifiScan,
      handlePortalSave, handlePortalTestTelegram, handlePortalTestVoice};
  registerWebUiRoutes(webServer, mediaManager, handlers);
  webServer.begin();
  drawSetupScreen();
}

void stopConfigPortal() {
  dnsServer.stop();
  webServer.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  portalActive = false;
  drawStandby();
}

void serviceConfigPortal() {
  if (portalActive &&
      millis() - lastPortalActivityAt >= PORTAL_IDLE_TIMEOUT_MS) {
    stopConfigPortal();
  }
}

void startWiFi() {
  if (wifiSsid.isEmpty()) {
    startConfigPortal();
    return;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(wifiSsid.c_str(), wifiPassword.c_str());
  lastWifiAttemptAt = millis();
}

void serviceWiFi() {
  if (portalActive) return;
  if (WiFi.status() == WL_CONNECTED) {
    if (!timeConfigured) {
      configTzTime("WIB-7", "pool.ntp.org", "time.google.com");
      timeConfigured = true;
    }
    return;
  }

  if (millis() - lastWifiAttemptAt >= WIFI_RETRY_MS) {
    WiFi.reconnect();
    lastWifiAttemptAt = millis();
  }
}

void serviceTelegram() {
  if (portalActive || telegramToken.isEmpty() || telegramChatId.isEmpty() ||
      WiFi.status() != WL_CONNECTED ||
      millis() - lastTelegramPollAt < TELEGRAM_POLL_MS) return;
  lastTelegramPollAt = millis();

  const int count = bot.getUpdates(lastProcessedUpdateId + 1);
  if (timeIsValid()) {
    lastTelegramCheckEpoch = static_cast<uint32_t>(time(nullptr));
    if (millis() - lastTelegramCheckPersistAt >= 60000) {
      preferences.putUInt("lastTgCheck", lastTelegramCheckEpoch);
      lastTelegramCheckPersistAt = millis();
    }
  }
  for (int i = 0; i < count; ++i) {
    const long updateId = bot.messages[i].update_id;
    if (updateId <= lastProcessedUpdateId) continue;
    handleTelegramMessage(i);
    lastProcessedUpdateId = updateId;
    preferences.putLong("lastUpdate", lastProcessedUpdateId);
  }
}

void serviceDailyReport() {
  if (!dailyReportEnabled || portalActive || telegramToken.isEmpty() ||
      telegramChatId.isEmpty() || WiFi.status() != WL_CONNECTED) return;

  tm localTime{};
  if (!getLocalTime(&localTime, 5)) return;
  const uint32_t today = localDayKey(localTime);
  if (localTime.tm_hour < dailyReportHour || lastReportDayKey == today) return;
  if (lastReportAttemptAt != 0 &&
      millis() - lastReportAttemptAt < 300000) return;
  lastReportAttemptAt = millis();

  char dateText[20];
  strftime(dateText, sizeof(dateText), "%d/%m/%Y", &localTime);
  const String report =
      "Laporan pemasukan " + String(dateText) + "\nTotal: " +
      formatRupiah(dailyTotal) + "\nJumlah transaksi: " +
      String(dailyTransactionCount);
  if (bot.sendMessage(telegramChatId, report, "")) {
    lastReportDayKey = today;
    preferences.putUInt("reportDay", lastReportDayKey);
  }
}

bool getTouchPoint(int16_t& x, int16_t& y) {
  if (!touch.touched()) return false;
  const TS_Point point = touch.getPoint();

  long rawX = constrain(point.x, TOUCH_MIN_X, TOUCH_MAX_X);
  long rawY = constrain(point.y, TOUCH_MIN_Y, TOUCH_MAX_Y);
  long mappedX = map(rawX, TOUCH_MIN_X, TOUCH_MAX_X, 0, 319);
  long mappedY = map(rawY, TOUCH_MIN_Y, TOUCH_MAX_Y, 0, 239);

  if (TOUCH_SWAP_XY) {
    const long temp = mappedX;
    mappedX = mappedY * 319L / 239L;
    mappedY = temp * 239L / 319L;
  }
  if (TOUCH_INVERT_X) mappedX = 319 - mappedX;
  if (TOUCH_INVERT_Y) mappedY = 239 - mappedY;

  x = static_cast<int16_t>(constrain(mappedX, 0, 319));
  y = static_cast<int16_t>(constrain(mappedY, 0, 239));
  return true;
}

void serviceTouch() {
  int16_t x, y;
  if (!getTouchPoint(x, y) || millis() - lastTouchAt < TOUCH_DEBOUNCE_MS) return;
  lastTouchAt = millis();

  if (screen == Screen::Setup) {
    stopConfigPortal();
  } else if (screen == Screen::History) {
    if (x >= 225 && y >= 210) startConfigPortal();
    else drawStandby();
  } else if (screen == Screen::Standby && y >= 205) {
    if (x >= 160) startConfigPortal();
    else drawHistory();
  }
}

void serviceScreens() {
  const uint32_t now = millis();
  if (screen == Screen::Payment &&
      now - paymentStartedAt >= PAYMENT_SCREEN_MS) {
    drawStandby();
  }
  if (screen == Screen::Payment && animationStyle != 0 &&
      now - lastAnimationFrameAt >= 140) {
    lastAnimationFrameAt = now;
    drawPaymentAnimation();
  }
  if (screen == Screen::Standby && now - lastClockDrawAt >= 1000) {
    lastClockDrawAt = now;
    drawClock();
  }
  if (now - lastStatusDrawAt >= 5000) {
    lastStatusDrawAt = now;
    if (screen == Screen::Standby || screen == Screen::History) drawStatus();
  }
  resetDailyTotalIfNeeded();
  serviceDailyReport();
}

}  // namespace

void setup() {
  Serial.begin(115200);
  pinMode(TFT_BL, OUTPUT);
  pinMode(LED_RED, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_BLUE, OUTPUT);
  pinMode(SPEAKER_PIN, OUTPUT);
  setStandbyLed();

  tft.init();
  tft.setRotation(1);
  ledcSetup(BACKLIGHT_CHANNEL, 5000, 8);
  ledcAttachPin(TFT_BL, BACKLIGHT_CHANNEL);
  touchSpi.begin(TOUCH_CLK, TOUCH_MISO, TOUCH_MOSI, TOUCH_CS);
  touch.begin(touchSpi);
  touch.setRotation(0);

  telegramClient.setCACert(TELEGRAM_ROOT_CA);
  telegramClient.setTimeout(3000);
  bot.longPoll = 0;

  littleFsReady = LittleFS.begin(false, "/littlefs", 10, "spiffs");
  if (!littleFsReady) {
    Serial.println("LittleFS mount failed; custom media is disabled");
  } else {
    paymentGif.begin(GIF_PALETTE_RGB565_BE);
  }
  mediaManager.begin(littleFsReady);
  loadSettingsAndHistory();
  ledcWrite(BACKLIGHT_CHANNEL, displayBrightness * 255U / 100U);
  startWiFi();
  if (!portalActive) drawStandby();
}

void loop() {
  if (portalActive) {
    dnsServer.processNextRequest();
    webServer.handleClient();
    serviceTouch();
    serviceConfigPortal();
    delay(2);
    return;
  }

  serviceWiFi();
  serviceTelegram();
  serviceTouch();
  serviceScreens();
  delay(5);
}
