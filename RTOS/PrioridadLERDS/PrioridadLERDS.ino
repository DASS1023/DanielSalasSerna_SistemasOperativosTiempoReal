#include <Arduino.h>

// =================================================================
// CAMBIA A 'false' PARA VER INVERSIÓN DE PRIORIDAD (Semáforo Binario)
// CAMBIA A 'true'  PARA VER HERENCIA DE PRIORIDAD (Mutex)
// =================================================================
#define USAR_MUTEX true

// Pines físicos en Freenove ESP32-S3
#define LED_RECURSO 7   // LED 1: Recurso compartido (controlado por Tarea Baja / Alta)
#define LED_MEDIA   15  // LED 2: Activo cuando corre la Tarea Media
#define PIN_BOTON   1   // Botón a GND (INPUT_PULLUP): dispara evento de Tarea Alta

SemaphoreHandle_t xRecurso = NULL;

// Simula trabajo pesado sin usar vTaskDelay para que la tarea compita por CPU
void simularCargaCPU(unsigned long iteraciones) {
  for (volatile unsigned long i = 0; i < iteraciones; i++) {
    __asm__ __volatile__("nop");
  }
}

// =================================================================
// TAREA BAJA (Prioridad 1): Toma el recurso y tarda en liberarlo
// =================================================================
void vTareaBaja(void *pvParameters) {
  for (;;) {
    Serial.printf("[BAJA Prio 1] Pidiendo recurso... (Prio actual: %d)\n", (int)uxTaskPriorityGet(NULL));

    if (xSemaphoreTake(xRecurso, portMAX_DELAY) == pdTRUE) {
      digitalWrite(LED_RECURSO, HIGH);
      Serial.printf("[BAJA Prio 1] Recurso TOMADO | LED1 ON | Prio: %d\n", (int)uxTaskPriorityGet(NULL));

      // Trabajo lento en sección crítica: da tiempo a que presiones el botón y entre la Media
      for (int paso = 0; paso < 6; paso++) {
        simularCargaCPU(1200000);
        // Cede un micro-respiro para que el planificador evalúe prioridades en el mismo núcleo
        vTaskDelay(pdMS_TO_TICKS(150));
      }

      Serial.printf("[BAJA Prio 1] Antes de soltar recurso | Prio actual: %d\n", (int)uxTaskPriorityGet(NULL));
      digitalWrite(LED_RECURSO, LOW);
      xSemaphoreGive(xRecurso);
      Serial.printf("[BAJA Prio 1] Recurso LIBERADO | LED1 OFF | Prio final: %d\n\n", (int)uxTaskPriorityGet(NULL));
    }

    vTaskDelay(pdMS_TO_TICKS(2500));
  }
}

// =================================================================
// TAREA MEDIA (Prioridad 2): No usa el recurso, pero consume CPU
// =================================================================
void vTareaMedia(void *pvParameters) {
  vTaskDelay(pdMS_TO_TICKS(300)); // Arranca tras la Tarea Baja

  for (;;) {
    digitalWrite(LED_MEDIA, HIGH);
    Serial.printf("   [MEDIA Prio 2] Trabajando en CPU... | LED2 ON | Prio: %d\n", (int)uxTaskPriorityGet(NULL));

    simularCargaCPU(3500000);

    digitalWrite(LED_MEDIA, LOW);
    Serial.printf("   [MEDIA Prio 2] Pausa | LED2 OFF\n");
    vTaskDelay(pdMS_TO_TICKS(1800));
  }
}

// =================================================================
// TAREA ALTA (Prioridad 3): Se activa con el botón y pide el recurso
// =================================================================
void vTareaAlta(void *pvParameters) {
  for (;;) {
    // Espera a que el botón sea presionado (estado LOW por INPUT_PULLUP)
    if (digitalRead(PIN_BOTON) == LOW) {
      vTaskDelay(pdMS_TO_TICKS(40)); // Antirrebote básico
      if (digitalRead(PIN_BOTON) == LOW) {
        unsigned long tInicio = millis();
        Serial.printf("      [ALTA Prio 3] ¡Botón presionado! Pidiendo recurso...\n");

        if (xSemaphoreTake(xRecurso, portMAX_DELAY) == pdTRUE) {
          unsigned long esperaMs = millis() - tInicio;
          digitalWrite(LED_RECURSO, HIGH);
          Serial.printf("      [ALTA Prio 3] ¡Recurso OBTENIDO tras %lu ms! Atendiendo evento...\n", esperaMs);

          vTaskDelay(pdMS_TO_TICKS(250));
          digitalWrite(LED_RECURSO, LOW);
          xSemaphoreGive(xRecurso);
          Serial.printf("      [ALTA Prio 3] Evento atendido y recurso liberado.\n\n");
        }

        // Espera a que sueltes el botón para no disparar en ráfaga
        while (digitalRead(PIN_BOTON) == LOW) {
          vTaskDelay(pdMS_TO_TICKS(20));
        }
      }
    }

    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  pinMode(LED_RECURSO, OUTPUT);
  pinMode(LED_MEDIA, OUTPUT);
  pinMode(PIN_BOTON, INPUT_PULLUP);

  digitalWrite(LED_RECURSO, LOW);
  digitalWrite(LED_MEDIA, LOW);

#if USAR_MUTEX
  xRecurso = xSemaphoreCreateMutex();
  Serial.println("=== MODO: MUTEX (CON HERENCIA DE PRIORIDAD) ===");
#else
  xRecurso = xSemaphoreCreateBinary();
  if (xRecurso != NULL) {
    xSemaphoreGive(xRecurso); // Disponible desde el inicio
  }
  Serial.println("=== MODO: SEMÁFORO BINARIO (SIN HERENCIA - POSIBLE INVERSIÓN) ===");
#endif

  if (xRecurso != NULL) {
    // Todas en Core 1 para observar con claridad el planificador por prioridades
    xTaskCreatePinnedToCore(vTareaBaja,  "TareaBaja",  2048, NULL, 1, NULL, 1);
    xTaskCreatePinnedToCore(vTareaMedia, "TareaMedia", 2048, NULL, 2, NULL, 1);
    xTaskCreatePinnedToCore(vTareaAlta,  "TareaAlta",  2048, NULL, 3, NULL, 1);
  }
}

void loop() {
  vTaskDelete(NULL);
}