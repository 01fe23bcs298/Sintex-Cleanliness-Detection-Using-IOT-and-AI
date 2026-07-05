#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <HTTPClient.h>
#include "esp_camera.h"

const char* ssid="test";
const char* password="123456789";

#define BOTtoken "8814640241:AAFDioqxM19sbfIC7F7FUZPBmil_GA0_4-U"
#define CHAT_ID "6149878064"

String serverURL=
"http://192.168.84.36:5000/predict";

WiFiClientSecure client;
UniversalTelegramBot bot(BOTtoken,client);

#define PWDN_GPIO_NUM 32
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM 0

#define SIOD_GPIO_NUM 26
#define SIOC_GPIO_NUM 27

#define Y9_GPIO_NUM 35
#define Y8_GPIO_NUM 34
#define Y7_GPIO_NUM 39
#define Y6_GPIO_NUM 36
#define Y5_GPIO_NUM 21
#define Y4_GPIO_NUM 19
#define Y3_GPIO_NUM 18
#define Y2_GPIO_NUM 5

#define VSYNC_GPIO_NUM 25
#define HREF_GPIO_NUM 23
#define PCLK_GPIO_NUM 22

void startCamera(){

camera_config_t config;

config.ledc_channel=LEDC_CHANNEL_0;
config.ledc_timer=LEDC_TIMER_0;

config.pin_d0=Y2_GPIO_NUM;
config.pin_d1=Y3_GPIO_NUM;
config.pin_d2=Y4_GPIO_NUM;
config.pin_d3=Y5_GPIO_NUM;
config.pin_d4=Y6_GPIO_NUM;
config.pin_d5=Y7_GPIO_NUM;
config.pin_d6=Y8_GPIO_NUM;
config.pin_d7=Y9_GPIO_NUM;

config.pin_xclk=XCLK_GPIO_NUM;

config.pin_pclk=PCLK_GPIO_NUM;
config.pin_vsync=VSYNC_GPIO_NUM;
config.pin_href=HREF_GPIO_NUM;

config.pin_sscb_sda=SIOD_GPIO_NUM;
config.pin_sscb_scl=SIOC_GPIO_NUM;

config.pin_pwdn=PWDN_GPIO_NUM;
config.pin_reset=RESET_GPIO_NUM;

config.xclk_freq_hz=20000000;

config.pixel_format=PIXFORMAT_JPEG;

config.frame_size=FRAMESIZE_VGA;

config.jpeg_quality=10;

config.fb_count=1;

esp_camera_init(&config);
}

void setup(){

Serial.begin(115200);

WiFi.begin(ssid,password);

while(WiFi.status()!=WL_CONNECTED){

delay(500);

Serial.print(".");
}

Serial.println();

Serial.println("WiFi Connected");

Serial.print("IP Address: ");

Serial.println(
WiFi.localIP()
);

client.setInsecure();

startCamera();

bot.sendMessage(
CHAT_ID,
"ESP32 Ready\nSend /capture",
""
);
}

void loop(){

  int numNewMessages =
  bot.getUpdates(
  bot.last_message_received+1
  );

  while(numNewMessages){

    String text =
    bot.messages[0].text;

    if(text=="/capture"){

      Serial.println(
      "Capture command received"
      );

      camera_fb_t *fb =
      esp_camera_fb_get();

      if(!fb){

        Serial.println(
        "Camera Failed"
        );

        bot.sendMessage(
        CHAT_ID,
        "Camera Failed",
        ""
        );

        return;
      }

      Serial.println(
      "Image Captured"
      );

      HTTPClient http;

      Serial.println(
      "Connecting AI server..."
      );

      http.begin(
      serverURL
      );

      http.addHeader(
      "Content-Type",
      "image/jpeg"
      );

      int code =
      http.POST(
      fb->buf,
      fb->len
      );

      Serial.print(
      "HTTP Code: "
      );

      Serial.println(code);

      if(code>0){

        String result =
        http.getString();

        Serial.print(
        "AI Result: "
        );

        Serial.println(
        result
        );

        bot.sendMessage(
        CHAT_ID,
        "Tank Status: "+result,
        ""
        );
      }

      else{

        Serial.println(
        "POST FAILED"
        );

        bot.sendMessage(
        CHAT_ID,
        "Server Connection Failed",
        ""
        );
      }

      http.end();

      esp_camera_fb_return(
      fb
      );

    }

    numNewMessages =
    bot.getUpdates(
    bot.last_message_received+1
    );

  }

  delay(1000);

}