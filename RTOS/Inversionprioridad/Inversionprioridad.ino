#include <Arduino.h>

SemaphoreHandle_t semaforoRecurso;

void vTareaBaja(void *pvParameters) {
  for (;;) {
    Serial.printf("[BAJA] Pidiendo Semaforo | Prio actual: %d\n", (int)uxTaskPriorityGet(NULL));
    if (xSemaphoreTake(semaforoRecurso, portMAX_DELAY) == pdTRUE) {

      Serial.printf("[BAJA] Tomo el Semaforo | Prio inicial dentro: %d\n", (int)uxTaskPriorityGet(NULL));

      for (volatile long i = 0; i < 4000000; i++) {
        // Trabajo largo dentro de la seccion critica
      }

      // Aqui seguira marcando Prio = 1 aunque TareaAlta este esperando
      Serial.printf("[BAJA] Antes de soltar Semaforo | Prio actual: %d\n", (int)uxTaskPriorityGet(NULL));
      xSemaphoreGive(semaforoRecurso);
      Serial.printf("[BAJA] Semaforo liberado | Prio actual: %d\n", (int)uxTaskPriorityGet(NULL));
    }

    vTaskDelay(pdMS_TO_TICKS(2000));
  }
}

void vTareaMedia(void *pvParameters) {
  vTaskDelay(pdMS_TO_TICKS(100));

  for (;;) {
    Serial.printf("   [MEDIA] Interrumpiendo | Prio actual: %d\n", (int)uxTaskPriorityGet(NULL));
    for (volatile long i = 0; i < 5000000; i++) {
      // Trabajo de prioridad media
    }
    Serial.printf("   [MEDIA] Termino bloque | Prio actual: %d\n", (int)uxTaskPriorityGet(NULL));
    vTaskDelay(pdMS_TO_TICKS(1500));
  }
}

void vTareaAlta(void *pvParameters) {
  vTaskDelay(pdMS_TO_TICKS(250));

  for (;;) {
    Serial.printf("      [ALTA] Pidiendo Semaforo | Prio actual: %d\n", (int)uxTaskPriorityGet(NULL));
    xSemaphoreTake(semaforoRecurso, portMAX_DELAY);
    Serial.printf("      [ALTA] Obtuvo Semaforo | Prio actual: %d\n", (int)uxTaskPriorityGet(NULL));
    xSemaphoreGive(semaforoRecurso);

    vTaskDelay(pdMS_TO_TICKS(2000));
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  semaforoRecurso = xSemaphoreCreateBinary();

  if (semaforoRecurso != NULL) {
    xSemaphoreGive(semaforoRecurso);

    xTaskCreatePinnedToCore(vTareaBaja,  "TareaBaja",  2048, NULL, 1, NULL, 1);
    xTaskCreatePinnedToCore(vTareaMedia, "TareaMedia", 2048, NULL, 2, NULL, 1);
    xTaskCreatePinnedToCore(vTareaAlta,  "TareaAlta",  2048, NULL, 3, NULL, 1);
  }
}

void loop() {
  vTaskDelete(NULL);
}