#include <Arduino.h>

#define LED_RGB_PIN 48 // GPIO del LED RGB integrado en Freenove ESP32-S3

TimerHandle_t xBlink;
bool estadoLED = false;

void BlinkFc(TimerHandle_t xTimer) {
  estadoLED = !estadoLED;
  
  if (estadoLED) {
    // Encender LED en color Azul (R=0, G=0, B=64)
    neopixelWrite(LED_RGB_PIN, 0, 0, 64); 
  } else {
    // Apagar LED (R=0, G=0, B=0)
    neopixelWrite(LED_RGB_PIN, 0, 0, 0);  
  }
}

void setup() {
  Serial.begin(115200);

  xBlink = xTimerCreate("BlinkRGB",
                        pdMS_TO_TICKS(500),
                        pdTRUE,
                        NULL,
                        BlinkFc);

  if (xBlink != NULL) {
    xTimerStart(xBlink, 0);
  }
}

void loop() {
  // Vacío
}