#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#define ANCHO_PANTALLA 128
#define ALTO_PANTALLA  64
#define OLED_RESET     -1
#define DIRECCION_OLED 0x3C

Adafruit_SSD1306 display(ANCHO_PANTALLA, ALTO_PANTALLA, &Wire, OLED_RESET);

#define PIN_JOY_X 34 
#define PIN_JOY_Y 35

#define TAM_BLOQUE 4
#define MAX_X (ANCHO_PANTALLA / TAM_BLOQUE) 
#define MAX_Y (ALTO_PANTALLA / TAM_BLOQUE)  

enum Direccion { ARRIBA, ABAJO, IZQUIERDA, DERECHA };

struct Punto {
  int x;
  int y;
};

QueueHandle_t qDireccion = NULL;     
SemaphoreHandle_t mutexJuego = NULL; 

TaskHandle_t hTaskJoystick = NULL;
TaskHandle_t hTaskLogica   = NULL;
TaskHandle_t hTaskPantalla = NULL;

Punto *cuerpoSerpiente = NULL; 
int longitudSerpiente = 3;
Punto manzana;
Direccion direccionActual = DERECHA;
bool juegoTerminado = false;
int puntaje = 0;

void generarManzana() {
  manzana.x = random(0, MAX_X);
  manzana.y = random(0, MAX_Y);
}

void reiniciarJuego() {
  if (cuerpoSerpiente != NULL) {
    vPortFree(cuerpoSerpiente);
    cuerpoSerpiente = NULL;
  }

  longitudSerpiente = 3;

  cuerpoSerpiente = (Punto *)pvPortMalloc(sizeof(Punto) * 100); 

  if (cuerpoSerpiente == NULL) {
    Serial.println("[ERROR MEMORIA]: No se pudo asignar Heap para la serpiente.");
    return;
  }

  cuerpoSerpiente[0] = {10, 8};
  cuerpoSerpiente[1] = {9, 8};
  cuerpoSerpiente[2] = {8, 8};

  direccionActual = DERECHA;
  juegoTerminado = false;
  puntaje = 0;
  generarManzana();
}

// TAREA 1
void vTaskJoystick(void *pvParameters) {
  Direccion nuevaDir;

  for (;;) {
    int valorX = analogRead(PIN_JOY_X);
    int valorY = analogRead(PIN_JOY_Y);

    bool eventoDetectado = false;

    if (valorX < 1000) { nuevaDir = IZQUIERDA; eventoDetectado = true; }
    else if (valorX > 3000) { nuevaDir = DERECHA; eventoDetectado = true; }
    else if (valorY < 1000) { nuevaDir = ARRIBA;    eventoDetectado = true; }
    else if (valorY > 3000) { nuevaDir = ABAJO;     eventoDetectado = true; }

    if (eventoDetectado) {
      xQueueSend(qDireccion, &nuevaDir, 0);
    }

    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

// Tarea 2
void vTaskLogicaJuego(void *pvParameters) {
  Direccion dirRecibida;

  for (;;) {
    if (xQueueReceive(qDireccion, &dirRecibida, 0) == pdTRUE) {
      if ((dirRecibida == ARRIBA && direccionActual != ABAJO) ||
          (dirRecibida == ABAJO && direccionActual != ARRIBA) ||
          (dirRecibida == IZQUIERDA && direccionActual != DERECHA) ||
          (dirRecibida == DERECHA && direccionActual != IZQUIERDA)) {
        direccionActual = dirRecibida;
      }
    }

    if (xSemaphoreTake(mutexJuego, portMAX_DELAY) == pdTRUE) {
      
      if (!juegoTerminado) {
        for (int i = longitudSerpiente - 1; i > 0; i--) {
          cuerpoSerpiente[i] = cuerpoSerpiente[i - 1];
        }

        if (direccionActual == ARRIBA)    cuerpoSerpiente[0].y--;
        if (direccionActual == ABAJO)     cuerpoSerpiente[0].y++;
        if (direccionActual == IZQUIERDA) cuerpoSerpiente[0].x--;
        if (direccionActual == DERECHA)   cuerpoSerpiente[0].x++;

        if (cuerpoSerpiente[0].x < 0 || cuerpoSerpiente[0].x >= MAX_X ||
            cuerpoSerpiente[0].y < 0 || cuerpoSerpiente[0].y >= MAX_Y) {
          juegoTerminado = true;
        }

        for (int i = 1; i < longitudSerpiente; i++) {
          if (cuerpoSerpiente[0].x == cuerpoSerpiente[i].x &&
              cuerpoSerpiente[0].y == cuerpoSerpiente[i].y) {
            juegoTerminado = true;
          }
        }

        // Comer Manzana
        if (cuerpoSerpiente[0].x == manzana.x && cuerpoSerpiente[0].y == manzana.y) {
          if (longitudSerpiente < 99) {
            longitudSerpiente++;
          }
          puntaje += 10;
          generarManzana();
        }
      } else {
        int valorX = analogRead(PIN_JOY_X);
        if (valorX < 1000 || valorX > 3000) {
          reiniciarJuego();
        }
      }

      xSemaphoreGive(mutexJuego);
    }

    vTaskDelay(pdMS_TO_TICKS(120));
  }
}

// Tarea 3
void vTaskPantalla(void *pvParameters) {
  for (;;) {
    if (xSemaphoreTake(mutexJuego, portMAX_DELAY) == pdTRUE) {
      
      display.clearDisplay();

      if (!juegoTerminado) {
        for (int i = 0; i < longitudSerpiente; i++) {
          display.fillRect(cuerpoSerpiente[i].x * TAM_BLOQUE,
                           cuerpoSerpiente[i].y * TAM_BLOQUE,
                           TAM_BLOQUE - 1, TAM_BLOQUE - 1, SSD1306_WHITE);
        }

        // Dibuja la Manzana
        display.fillCircle(manzana.x * TAM_BLOQUE + 2,
                           manzana.y * TAM_BLOQUE + 2,
                           TAM_BLOQUE / 2, SSD1306_WHITE);
      } else {
        // Pantalla de Game Over
        display.setTextSize(1);
        display.setTextColor(SSD1306_WHITE);
        display.setCursor(30, 20);
        display.print("GAME OVER");
        display.setCursor(20, 35);
        display.print("Puntaje: ");
        display.print(puntaje);
        display.setCursor(10, 50);
        display.print("Mueve Joy p/ Volver");
      }

      display.display();

      xSemaphoreGive(mutexJuego);
    }

    vTaskDelay(pdMS_TO_TICKS(33));
  }
}

// Tarea 4
void vTaskSupervisoraMemoria(void *pvParameters) {
  for (;;) {
    Serial.println("\n========== DIAGNÓSTICO DE MEMORIA FREERTOS ==========");
    Serial.print("Heap Libre Global: ");
    Serial.print(xPortGetFreeHeapSize());
    Serial.println(" bytes");

    if (hTaskJoystick != NULL) {
      Serial.print("Stack Minimo Task Joystick: ");
      Serial.print(uxTaskGetStackHighWaterMark(hTaskJoystick));
      Serial.println(" bytes");
    }
    if (hTaskLogica != NULL) {
      Serial.print("Stack Minimo Task Logica: ");
      Serial.print(uxTaskGetStackHighWaterMark(hTaskLogica));
      Serial.println(" bytes");
    }
    if (hTaskPantalla != NULL) {
      Serial.print("Stack Minimo Task Pantalla: ");
      Serial.print(uxTaskGetStackHighWaterMark(hTaskPantalla));
      Serial.println(" bytes");
    }
    Serial.println("======================================================\n");

    vTaskDelay(pdMS_TO_TICKS(4000)); // Reporte cada 4 segundos
  }
}

void setup() {
  Serial.begin(115200);

  if (!display.begin(SSD1306_SWITCHCAPVCC, DIRECCION_OLED)) {
    Serial.println("[ERROR]: No se detecto pantalla OLED I2C.");
    for (;;);
  }

  qDireccion = xQueueCreate(5, sizeof(Direccion)); 
  mutexJuego = xSemaphoreCreateMutex();           

  if (qDireccion == NULL || mutexJuego == NULL) {
    Serial.println("[ERROR CRÍTICO]: Fallo la creacion de Cola o Mutex.");
    for (;;);
  }

  reiniciarJuego();

  xTaskCreatePinnedToCore(vTaskJoystick,          "Joystick",  2048, NULL, 3, &hTaskJoystick, 1);
  xTaskCreatePinnedToCore(vTaskLogicaJuego,       "Logica",    3072, NULL, 2, &hTaskLogica,   1);
  xTaskCreatePinnedToCore(vTaskPantalla,          "Pantalla",  3072, NULL, 1, &hTaskPantalla, 0);
  xTaskCreatePinnedToCore(vTaskSupervisoraMemoria,"Supervisor",2048, NULL, 1, NULL,          0);
}

void loop() {
  vTaskDelete(NULL); 
}