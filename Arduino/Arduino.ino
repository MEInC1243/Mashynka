#include <SoftwareSerial.h>
SoftwareSerial espSerial(11, 12);  // RX, TX
const int ENA = 3;   // PWM
const int IN1 = 4;
const int IN2 = 5;
const int ENB = 6;   // PWM
const int IN3 = 7;
const int IN4 = 8;
const int SERVO1_PIN = 9;
const int SERVO2_PIN = 10;
const uint8_t CMD_MOVE   = 0x01;
const uint8_t CMD_ROTATE = 0x02;
const uint8_t SPEED_MOVE   = 110;
const uint8_t SPEED_ROTATE = 170;
const unsigned long MOVE_MS   = 10000;
const unsigned long ROTATE_MS = 600;
unsigned long moveUntil = 0;
bool moving = false;

void stopMotors() {
    analogWrite(ENA, 0);
    analogWrite(ENB, 0);
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, LOW);
}

void motorA_forward()  { digitalWrite(IN1, LOW);  digitalWrite(IN2, HIGH); }
void motorA_backward() { digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);  }
void motorB_forward()  { digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);  }
void motorB_backward() { digitalWrite(IN3, LOW);  digitalWrite(IN4, HIGH); }

void forward(uint8_t speed) {
    motorA_forward();
    motorB_forward();
    analogWrite(ENA, speed);
    analogWrite(ENB, speed);
}

void rotateLeft(uint8_t speed) {
    motorB_backward();
    motorA_forward();
    analogWrite(ENA, speed);
    analogWrite(ENB, speed);
}

void handleCommand(uint8_t cmd, const char* source) {
    if (cmd == CMD_MOVE) {
        Serial.print(">>> [");
        Serial.print(source);
        Serial.println("] -> MOVE (0x01)");
        forward(SPEED_MOVE);
        moving = true;
        moveUntil = millis() + MOVE_MS;
    }
    else if (cmd == CMD_ROTATE) {
        Serial.print(">>> [");
        Serial.print(source);
        Serial.println("] -> ROTATE (0x02)");
        moving = false;
        rotateLeft(SPEED_ROTATE);
        delay(ROTATE_MS);
        stopMotors();
        while (espSerial.available()) espSerial.read();
        while (Serial.available()) Serial.read();
    }
}

uint8_t parseMonitorChar(char c) {
    switch (c) {
        case '1': case 'm': case 'M': case 'w': case 'W':
            return CMD_MOVE;
        case '2': case 'r': case 'R': case 'a': case 'A':
            return CMD_ROTATE;
        default:
            return 0;
    }
}

void setup() {
    Serial.begin(115200);
    espSerial.begin(115200);
    pinMode(IN1, OUTPUT);
    pinMode(IN2, OUTPUT);
    pinMode(IN3, OUTPUT);
    pinMode(IN4, OUTPUT);
    pinMode(ENA, OUTPUT);
    pinMode(ENB, OUTPUT);
    stopMotors();
    Serial.println("Readme");
    Serial.println("Serial Monitor: 1/m/w = MOVE, 2/r/a = ROTATE, s = STOP");
}

void loop() {
    if (espSerial.available()) {
        handleCommand(espSerial.read(), "ESP");
    }
    if (Serial.available()) {
        char c = Serial.read();
        if (c == 's' || c == 'S') {
            Serial.println(">>> [MONITOR] -> STOP");
            stopMotors();
            moving = false;
        } else {
            uint8_t cmd = parseMonitorChar(c);
            if (cmd != 0) handleCommand(cmd, "MONITOR");
        }
    }
    if (moving && millis() >= moveUntil) {
        stopMotors();
        moving = false;
    }
}