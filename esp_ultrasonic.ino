#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <HTTPClient.h>
#include "esp_camera.h"

// ─── CONFIG ───────────────────────────────────────────────
const char* ssid     = "test";
const char* password = "123456789";

#define BOTtoken  "8814640241:AAFDioqxM19sbfIC7F7FUZPBmil_GA0_4-U"
#define CHAT_ID   "6149878064"

String serverURL = "http://192.168.84.36:5000/predict";

// ─── HARDWARE PINS ────────────────────────────────────────
#define FLASH_LED    4

// HC-SR04 — safe free GPIOs on AI Thinker
#define TRIG_PIN     14   // Output to HC-SR04 TRIG
#define ECHO_PIN     15   // Input from HC-SR04 ECHO  *** needs voltage divider! ***

// ─── TANK DIMENSIONS (your 15 cm sintex model) ────────────
#define SENSOR_TO_FULL_CM   2.0    // cm from sensor face to water when 100% full
#define SENSOR_TO_EMPTY_CM  15.5   // cm from sensor face to tank floor (empty)
#define LOW_WATER_PCT       20     // auto-alert threshold (%)

// ─── CAMERA PINS (AI Thinker) ─────────────────────────────
#define PWDN_GPIO_NUM  32
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM   0
#define SIOD_GPIO_NUM  26
#define SIOC_GPIO_NUM  27
#define Y9_GPIO_NUM    35
#define Y8_GPIO_NUM    34
#define Y7_GPIO_NUM    39
#define Y6_GPIO_NUM    36
#define Y5_GPIO_NUM    21
#define Y4_GPIO_NUM    19
#define Y3_GPIO_NUM    18
#define Y2_GPIO_NUM     5
#define VSYNC_GPIO_NUM 25
#define HREF_GPIO_NUM  23
#define PCLK_GPIO_NUM  22

WiFiClientSecure client;
UniversalTelegramBot bot(BOTtoken, client);
bool lowWaterAlertSent = false;

// ─── ULTRASONIC: MEDIAN OF 5 READINGS ─────────────────────
float getDistanceCM() {
  float r[5]; int valid = 0;
  for (int i = 0; i < 5; i++) {
    digitalWrite(TRIG_PIN, LOW);  delayMicroseconds(2);
    digitalWrite(TRIG_PIN, HIGH); delayMicroseconds(10);
    digitalWrite(TRIG_PIN, LOW);
    long dur = pulseIn(ECHO_PIN, HIGH, 25000);
    if (dur > 0) {
      float d = (dur * 0.0343f) / 2.0f;
      if (d >= 1.0f && d <= (SENSOR_TO_EMPTY_CM + 3.0f)) r[valid++] = d;
    }
    delay(20);
  }
  if (valid == 0) return -1.0f;
  for (int i = 0; i < valid-1; i++)
    for (int j = i+1; j < valid; j++)
      if (r[j] < r[i]) { float t=r[i]; r[i]=r[j]; r[j]=t; }
  return r[valid/2];
}

// ─── LEVEL % ──────────────────────────────────────────────
int waterLevelPct(float dist) {
  if (dist < 0) return -1;
  dist = constrain(dist, SENSOR_TO_FULL_CM, SENSOR_TO_EMPTY_CM);
  return (int)(((SENSOR_TO_EMPTY_CM - dist) / (SENSOR_TO_EMPTY_CM - SENSOR_TO_FULL_CM)) * 100.0f);
}

String waterStatus(int pct) {
  if (pct < 0)   return "Sensor error";
  if (pct <= 10) return "CRITICAL - almost empty";
  if (pct <= 20) return "Low water";
  if (pct <= 50) return "Half full";
  if (pct <= 80) return "Good level";
  return "Full";
}

String levelBar(int pct) {
  String bar = "[";
  int f = (pct > 0) ? (pct / 10) : 0;
  for (int i = 0; i < 10; i++) bar += (i < f) ? "=" : "-";
  return bar + "] " + String(pct) + "%";
}

// ─── CAMERA INIT ──────────────────────────────────────────
bool startCamera() {
  camera_config_t cfg;
  cfg.ledc_channel = LEDC_CHANNEL_0; cfg.ledc_timer = LEDC_TIMER_0;
  cfg.pin_d0=Y2_GPIO_NUM; cfg.pin_d1=Y3_GPIO_NUM; cfg.pin_d2=Y4_GPIO_NUM; cfg.pin_d3=Y5_GPIO_NUM;
  cfg.pin_d4=Y6_GPIO_NUM; cfg.pin_d5=Y7_GPIO_NUM; cfg.pin_d6=Y8_GPIO_NUM; cfg.pin_d7=Y9_GPIO_NUM;
  cfg.pin_xclk=XCLK_GPIO_NUM; cfg.pin_pclk=PCLK_GPIO_NUM;
  cfg.pin_vsync=VSYNC_GPIO_NUM; cfg.pin_href=HREF_GPIO_NUM;
  cfg.pin_sscb_sda=SIOD_GPIO_NUM; cfg.pin_sscb_scl=SIOC_GPIO_NUM;
  cfg.pin_pwdn=PWDN_GPIO_NUM; cfg.pin_reset=RESET_GPIO_NUM;
  cfg.xclk_freq_hz=20000000; cfg.pixel_format=PIXFORMAT_JPEG;
  cfg.frame_size=FRAMESIZE_QVGA; cfg.jpeg_quality=12; cfg.fb_count=2;

  if (esp_camera_init(&cfg) != ESP_OK) { Serial.println("Camera init failed"); return false; }
  delay(500);
  for (int i=0; i<3; i++) { camera_fb_t *fb=esp_camera_fb_get(); if(fb) esp_camera_fb_return(fb); delay(50); }
  Serial.println("Camera ready");
  return true;
}

// ─── CAPTURE FRESH FRAME ──────────────────────────────────
camera_fb_t* captureFreshFrame() {
  digitalWrite(FLASH_LED, HIGH);
  delay(200);
  for (int i=0; i<3; i++) { camera_fb_t *fb=esp_camera_fb_get(); if(fb) esp_camera_fb_return(fb); delay(30); }
  camera_fb_t *fb = esp_camera_fb_get();
  digitalWrite(FLASH_LED, LOW);
  return fb;
}

// ─── SEND PHOTO TO TELEGRAM ───────────────────────────────
void sendPhotoToTelegram(camera_fb_t *fb) {
  WiFiClientSecure pc; pc.setInsecure(); pc.setTimeout(15);
  String head = "--B\r\nContent-Disposition: form-data; name=\"chat_id\"\r\n\r\n"
    + String(CHAT_ID)
    + "\r\n--B\r\nContent-Disposition: form-data; name=\"photo\"; filename=\"tank.jpg\"\r\nContent-Type: image/jpeg\r\n\r\n";
  String tail = "\r\n--B--\r\n";
  if (!pc.connect("api.telegram.org", 443)) { Serial.println("Photo connect failed"); return; }
  pc.println("POST /bot" + String(BOTtoken) + "/sendPhoto HTTP/1.1");
  pc.println("Host: api.telegram.org");
  pc.println("Content-Type: multipart/form-data; boundary=B");
  pc.println("Content-Length: " + String(head.length() + fb->len + tail.length()));
  pc.println("Connection: close"); pc.println();
  pc.print(head); pc.write(fb->buf, fb->len); pc.print(tail);
  unsigned long t=millis();
  while (!pc.available() && millis()-t<5000) delay(10);
  while (pc.available()) Serial.println(pc.readStringUntil('\n'));
  Serial.println("Photo sent");
}

// ─── /capture ─────────────────────────────────────────────
void handleCapture() {
  bot.sendMessage(CHAT_ID, "Capturing image and reading level...", "");

  float dist = getDistanceCM();
  int   pct  = waterLevelPct(dist);

  camera_fb_t *fb = captureFreshFrame();
  if (!fb) { bot.sendMessage(CHAT_ID, "Camera capture failed", ""); return; }

  String aiResult = "UNKNOWN";
  HTTPClient http;
  http.begin(serverURL); http.addHeader("Content-Type","image/jpeg"); http.setTimeout(10000);
  int code = http.POST(fb->buf, fb->len);
  if (code > 0) { aiResult = http.getString(); aiResult.trim(); }
  else aiResult = "Server error";
  http.end();

  sendPhotoToTelegram(fb);
  esp_camera_fb_return(fb);

  String msg  = "Tank Report\n";
  msg += levelBar(pct) + "\n";
  msg += "Distance : " + (dist > 0 ? String(dist,1)+" cm" : "error") + "\n";
  msg += "Status   : " + waterStatus(pct) + "\n";
  msg += "AI result: " + aiResult;
  bot.sendMessage(CHAT_ID, msg, "");
}

// ─── /level ───────────────────────────────────────────────
void handleLevel() {
  float dist = getDistanceCM();
  int   pct  = waterLevelPct(dist);
  String msg = levelBar(pct) + "\n" + waterStatus(pct);
  if (dist > 0) msg += "\nDist: " + String(dist,1) + " cm";
  bot.sendMessage(CHAT_ID, msg, "");
}

// ─── SETUP ────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  pinMode(FLASH_LED, OUTPUT); digitalWrite(FLASH_LED, LOW);
  pinMode(TRIG_PIN,  OUTPUT); digitalWrite(TRIG_PIN,  LOW);
  pinMode(ECHO_PIN,  INPUT);

  WiFi.begin(ssid, password);
  Serial.print("Connecting WiFi");
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println("\nWiFi connected  IP: " + WiFi.localIP().toString());

  client.setInsecure();
  bool camOk = startCamera();

  float dist = getDistanceCM();
  int   pct  = waterLevelPct(dist);

  String msg = camOk ? "Tank Monitor Ready\n" : "Tank Monitor (camera failed)\n";
  msg += levelBar(pct) + "  " + waterStatus(pct) + "\n\n";
  msg += "/capture  photo + AI + level\n/level    quick level check";
  bot.sendMessage(CHAT_ID, msg, "");
}

// ─── LOOP ─────────────────────────────────────────────────
void loop() {
  float dist = getDistanceCM();
  int   pct  = waterLevelPct(dist);

  if (pct >= 0 && pct <= LOW_WATER_PCT && !lowWaterAlertSent) {
    bot.sendMessage(CHAT_ID,
      "LOW WATER ALERT\nTank only " + String(pct) + "% full\n" + waterStatus(pct), "");
    lowWaterAlertSent = true;
  }
  if (pct > LOW_WATER_PCT + 5) lowWaterAlertSent = false;

  int n = bot.getUpdates(bot.last_message_received + 1);
  while (n) {
    String text = bot.messages[0].text;
    Serial.println("CMD: " + text);
    if      (text == "/capture") handleCapture();
    else if (text == "/level")   handleLevel();
    else if (text == "/start" || text == "/help")
      bot.sendMessage(CHAT_ID, "/capture  photo+AI+level\n/level    quick check","");
    n = bot.getUpdates(bot.last_message_received + 1);
  }
  delay(1000);
}
 