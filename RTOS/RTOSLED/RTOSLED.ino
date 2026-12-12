#include <Arduino.h>

// Definición de GPIOs para la ESP32-S3 WROOM
const int PIN_VERDE    = 4; // GPIO 4 -> LED Verde
const int PIN_AMARILLO = 5; // GPIO 5 -> LED Amarillo
const int PIN_ROJO     = 6; // GPIO 6 -> LED Rojo

// Tiempos de cada estado en milisegundos
const uint32_t TIEMPO_VERDE_MS    = 3000; // 3 Segundos
const uint32_t TIEMPO_AMARILLO_MS = 1000; // 1 Segundo
const uint32_t TIEMPO_ROJO_MS     = 3000; // 3 Segundos

// Identificadores de Tareas (Task Handles)
TaskHandle_t hSemaforo = NULL;
TaskHandle_t hMonitor  = NULL;

// Máquina de Estados
enum EstadoSemaforo {
  ESTADO_VERDE,
  ESTADO_AMARILLO,
  ESTADO_ROJO
};

volatile EstadoSemaforo estadoActual = ESTADO_VERDE;

// --- TAREA 1: MAQUINA DE ESTADOS DEL SEMÁFORO (CORE 1) ---
void vTaskSemaforo(void *pvParameters) {
  pinMode(PIN_VERDE, OUTPUT);
  pinMode(PIN_AMARILLO, OUTPUT);
  pinMode(PIN_ROJO, OUTPUT);

  // Inicialización apagado
  digitalWrite(PIN_VERDE, LOW);
  digitalWrite(PIN_AMARILLO, LOW);
  digitalWrite(PIN_ROJO, LOW);

  // Variable para control determinista del tiempo
  TickType_t xLastWakeTime = xTaskGetTickCount();

  for (;;) {
    // 1. ESTADO VERDE
    estadoActual = ESTADO_VERDE;
    digitalWrite(PIN_VERDE, HIGH);
    digitalWrite(PIN_AMARILLO, LOW);
    digitalWrite(PIN_ROJO, LOW);
    vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(TIEMPO_VERDE_MS));

    // 2. ESTADO AMARILLO (Parpadeo rápido)
    estadoActual = ESTADO_AMARILLO;
    digitalWrite(PIN_VERDE, LOW);
    for (int i = 0; i < 5; i++) {
      digitalWrite(PIN_AMARILLO, HIGH);
      vTaskDelay(pdMS_TO_TICKS(100));
      digitalWrite(PIN_AMARILLO, LOW);
      vTaskDelay(pdMS_TO_TICKS(100));
    }

    // 3. ESTADO ROJO
    estadoActual = ESTADO_ROJO;
    digitalWrite(PIN_ROJO, HIGH);
    vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(TIEMPO_ROJO_MS));
    digitalWrite(PIN_ROJO, LOW);
  }
}

// --- TAREA 2: MONITOR DE SISTEMA Y TELEMETRÍA (CORE 0) ---
void vTaskMonitor(void *pvParameters) {
  for (;;) {
    // Revisa la memoria libre (Stack) que le queda a la tarea del semáforo
    UBaseType_t uxHighWaterMark = uxTaskGetStackHighWaterMark(hSemaforo);

    Serial.print("[RTOS Core ");
    Serial.print(xPortGetCoreID());
    Serial.print("] Estado Semáforo: ");

    switch (estadoActual) {
      case ESTADO_VERDE:    Serial.print("VERDE   "); break;
      case ESTADO_AMARILLO: Serial.print("AMARILLO"); break;
      case ESTADO_ROJO:     Serial.print("ROJO    "); break;
    }

    Serial.print(" | Stack libre (Palabras): ");
    Serial.println(uxHighWaterMark);

    // Muestra telemetría cada 1.5 segundos
    vTaskDelay(pdMS_TO_TICKS(1500));
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n==============================================");
  Serial.println("  SISTEMA DE SEMÁFORO FREERTOS (ESP32-S3)     ");
  Serial.println("==============================================");

  // Crear Tarea del Semáforo en el Núcleo 1 (Prioridad Alta = 2)
  xTaskCreatePinnedToCore(
    vTaskSemaforo,     // Función de la tarea
    "Task_Semaforo",   // Nombre textual
    2048,              // Tamaño de Stack
    NULL,              // Parámetros
    2,                 // Prioridad
    &hSemaforo,        // Handle
    1                  // Core 1
  );

  // Crear Tarea de Monitoreo en el Núcleo 0 (Prioridad Baja = 1)
  xTaskCreatePinnedToCore(
    vTaskMonitor,      // Función de la tarea
    "Task_Monitor",    // Nombre textual
    2048,              // Tamaño de Stack
    NULL,              // Parámetros
    1,                 // Prioridad
    &hMonitor,         // Handle
    0                  // Core 0
  );
}

void loop() {
  // Elimina el hilo 'loop' por defecto para liberar la memoria asignada a setup/loop
  vTaskDelete(NULL);
}