#include <Arduino.h>

SemaphoreHandle_t mutexRecurso;

void vTareaBaja(void *pvParameters) {
  for (;;) {
    Serial.printf("[BAJA] Pidiendo Mutex | Prio actual: %d\n", (int)uxTaskPriorityGet(NULL));
    xSemaphoreTake(mutexRecurso, portMAX_DELAY);

    Serial.printf("[BAJA] Tomo el Mutex | Prio inicial dentro: %d\n", (int)uxTaskPriorityGet(NULL));

    for (volatile long i = 0; i < 1500000; i++) {
      // Trabajo dentro de la seccion critica
    }

    // Si TareaAlta ya pidio el Mutex mientras trabajabamos, aqui veras Prio = 3
    Serial.printf("[BAJA] Antes de soltar Mutex | Prio actual: %d\n", (int)uxTaskPriorityGet(NULL));
    xSemaphoreGive(mutexRecurso);
    Serial.printf("[BAJA] Mutex liberado | Prio despues de soltar: %d\n", (int)uxTaskPriorityGet(NULL));

    vTaskDelay(pdMS_TO_TICKS(2000));
  }
}

void vTareaMedia(void *pvParameters) {
  vTaskDelay(pdMS_TO_TICKS(100));

  for (;;) {
    Serial.printf("   [MEDIA] Ejecutandose | Prio actual: %d\n", (int)uxTaskPriorityGet(NULL));
    for (volatile long i = 0; i < 2000000; i++) {
      // Trabajo de prioridad media
    }
    vTaskDelay(pdMS_TO_TICKS(1500));
  }
}

void vTareaAlta(void *pvParameters) {
  vTaskDelay(pdMS_TO_TICKS(250));

  for (;;) {
    Serial.printf("      [ALTA] Pidiendo Mutex | Prio actual: %d\n", (int)uxTaskPriorityGet(NULL));
    xSemaphoreTake(mutexRecurso, portMAX_DELAY);
    Serial.printf("      [ALTA] Obtuvo Mutex | Prio actual: %d\n", (int)uxTaskPriorityGet(NULL));
    xSemaphoreGive(mutexRecurso);

    vTaskDelay(pdMS_TO_TICKS(2000));
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  mutexRecurso = xSemaphoreCreateMutex();

  if (mutexRecurso != NULL) {
    xTaskCreatePinnedToCore(vTareaBaja,  "TareaBaja",  2048, NULL, 1, NULL, 1);
    xTaskCreatePinnedToCore(vTareaMedia, "TareaMedia", 2048, NULL, 2, NULL, 1);
    xTaskCreatePinnedToCore(vTareaAlta,  "TareaAlta",  2048, NULL, 3, NULL, 1);
  }
}

void loop() {
  vTaskDelete(NULL);
}