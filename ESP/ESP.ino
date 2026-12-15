#include "esp_camera.h"
#include <WiFi.h>

const char* ap_ssid = "ESP32-CAM-AP";
const char* ap_password = "password123";

WiFiServer streamServer(80);
WiFiServer controlServer(81);

#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

bool need_rotate = false;
bool can_move = true;
void sendCommand(uint8_t cmd) {
    Serial.write(cmd);
}

void handleControlCommands() {
    WiFiClient controlClient = controlServer.available();
    if (!controlClient) return;
    controlClient.setNoDelay(true);
    controlClient.setTimeout(100);
    String req = controlClient.readStringUntil('\r');
    while (controlClient.available()) {
        controlClient.read();
    }
    if (req.indexOf("/rotate") != -1) {
        need_rotate = true;
        can_move = false;
        sendCommand(0x02); // 0x02 = ROTATE
    } 
    else if (req.indexOf("/move") != -1) {
        need_rotate = false;
        can_move = true;
        sendCommand(0x01); // 0x01 = MOVE
    }
    controlClient.print("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nConnection: close\r\nContent-Length: 2\r\n\r\nOK");
    controlClient.flush();
    delay(5);
    controlClient.stop();
}

void setup() {
    Serial.begin(115200);
    pinMode(4, OUTPUT);
    digitalWrite(4, LOW);
    camera_config_t config = {};
    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer = LEDC_TIMER_0;
    config.pin_d0 = Y2_GPIO_NUM;
    config.pin_d1 = Y3_GPIO_NUM;
    config.pin_d2 = Y4_GPIO_NUM;
    config.pin_d3 = Y5_GPIO_NUM;
    config.pin_d4 = Y6_GPIO_NUM;
    config.pin_d5 = Y7_GPIO_NUM;
    config.pin_d6 = Y8_GPIO_NUM;
    config.pin_d7 = Y9_GPIO_NUM;
    config.pin_xclk = XCLK_GPIO_NUM;
    config.pin_pclk = PCLK_GPIO_NUM;
    config.pin_vsync = VSYNC_GPIO_NUM;
    config.pin_href = HREF_GPIO_NUM;
    config.pin_sccb_sda = SIOD_GPIO_NUM;
    config.pin_sccb_scl = SIOC_GPIO_NUM;
    config.pin_pwdn = PWDN_GPIO_NUM;
    config.pin_reset = RESET_GPIO_NUM;
    config.xclk_freq_hz = 20000000;
    config.pixel_format = PIXFORMAT_JPEG;
    config.frame_size = FRAMESIZE_QVGA;
    config.jpeg_quality = 12;
    if (psramFound()) {
        config.fb_location = CAMERA_FB_IN_PSRAM;
        config.fb_count = 2;
        config.grab_mode = CAMERA_GRAB_LATEST;
    } else {
        config.frame_size = FRAMESIZE_QQVGA;
        config.fb_location = CAMERA_FB_IN_DRAM;
        config.fb_count = 1;
        config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
    }
    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
        return;
    }
    WiFi.mode(WIFI_AP);
    WiFi.setSleep(false);
    if (!WiFi.softAP(ap_ssid, ap_password)) {
        return;
    }
    streamServer.begin();
    controlServer.begin();
}

void loop() {
    handleControlCommands();
    WiFiClient client = streamServer.available();
    if (!client) {
        delay(1);
        return;
    }
    client.setNoDelay(true);
    client.setTimeout(2);
    unsigned long start = millis();
    while (client.connected() && (millis() - start < 2000)) {
        if (client.available()) {
            String line = client.readStringUntil('\n');
            if (line == "\r" || line.length() == 0) {
                break;
            }
        } else {
            delay(1);
        }
    }
    if (!client.connected()) {
        client.stop();
        return;
    }
    client.print(
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: multipart/x-mixed-replace; boundary=frame\r\n"
        "Cache-Control: no-cache\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Connection: close\r\n\r\n"
    );
    while (client.connected()) {
        handleControlCommands();
        camera_fb_t *fb = esp_camera_fb_get();
        if (!fb) {
            delay(1);
            continue;
        }
        char header[96];
        int headerLen = snprintf(
            header,
            sizeof(header),
            "--frame\r\n"
            "Content-Type: image/jpeg\r\n"
            "Content-Length: %u\r\n\r\n",
            (unsigned int)fb->len
        );
        bool ok = client.connected();
        if (ok) {
            ok = client.write((const uint8_t*)header, headerLen) == (size_t)headerLen;
        }
        if (ok) {
            ok = client.write(fb->buf, fb->len) == fb->len;
        }
        if (ok) {
            ok = client.write((const uint8_t*)"\r\n", 2) == 2;
        }
        esp_camera_fb_return(fb);

        if (!ok) {
            break;
        }
    }
    client.stop();
}