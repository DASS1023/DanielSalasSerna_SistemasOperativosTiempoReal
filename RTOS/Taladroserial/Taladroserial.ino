#include <Arduino.h>

// --- CONFIGURACIÓN DE PINES ---
#define PIN_SENSOR_SH 4  // GPIO 4: Entrada física para detectar Pieza Gruesa / Delgada

// Identificadores de las 5 tareas FSM
TaskHandle_t hTaskP0      = NULL;
TaskHandle_t hTaskP1      = NULL;
TaskHandle_t hTaskP2_P6   = NULL;
TaskHandle_t hTaskP5      = NULL;
TaskHandle_t hTaskP3_P4   = NULL;

// Variables de estado del proceso
volatile float posicionTaladro = 0.0; // 0.0 mm a 100.0 mm
volatile bool esPiezaGruesa = false;  // Determinado por el pin físico

// Flags de modo para la Tarea P2/P6
#define MODO_P2 1
#define MODO_P6 2

// Función auxiliar de monitoreo en consola
void imprimirEstado(const char* nombreEstado, bool motor, const char* accion) {
  Serial.print("TIPO: ");
  Serial.print(esPiezaGruesa ? "PIEZA GRUESA" : "PIEZA DELGADA");
  Serial.print(" | ");
  Serial.print(nombreEstado);
  Serial.print(" | POS: ");
  if (posicionTaladro < 10) Serial.print(" ");
  Serial.print(posicionTaladro, 1);
  Serial.print("mm | MOTOR: ");
  Serial.print(motor ? "ON " : "OFF");
  Serial.print(" | [");
  int barras = (int)(posicionTaladro / 5.0);
  for (int i = 0; i < 20; i++) {
    if (i < barras) Serial.print("=");
    else if (i == barras) Serial.print(">");
    else Serial.print(" ");
  }
  Serial.print("] -> ");
  Serial.println(accion);
}

// =============================================================
// TAREA 1: ESTADO P0 (Lectura del Pin Físico e Inicio)
// =============================================================
void vTaskP0_Espera(void *pvParameters) {
  for (;;) {
    posicionTaladro = 0.0;
    
    imprimirEstado("P0_ESPERA             ", false, "Esperando inicio de ciclo...");
    vTaskDelay(pdMS_TO_TICKS(1500));

    // Lectura del pin físico GPIO 4
    // Pulsado (LOW)  = Pieza Gruesa
    // Suelto  (HIGH) = Pieza Delgada
    if (digitalRead(PIN_SENSOR_SH) == LOW) {
      esPiezaGruesa = true;
      imprimirEstado("P0_ESPERA             ", false, "Botón PULSADO -> Detectada PIEZA GRUESA");
    } else {
      esPiezaGruesa = false;
      imprimirEstado("P0_ESPERA             ", false, "Botón SUELTO  -> Detectada PIEZA DELGADA");
    }

    vTaskDelay(pdMS_TO_TICKS(1000));

    // Transfiere el control a la Tarea P1
    xTaskNotifyGive(hTaskP1);

    // Queda bloqueada hasta que la Tarea P3/P4 complete todo el ciclo
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  }
}

// =============================================================
// TAREA 2: ESTADO P1 (Bajada Rápida)
// =============================================================
void vTaskP1_BajaRapida(void *pvParameters) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY); // Espera activación desde P0

    while (posicionTaladro < 30.0) { // Avanza rápido hasta a1 (30 mm)
      posicionTaladro += 5.0;
      imprimirEstado("P1_BAJA_RAPIDO        ", false, "Descenso rápido");
      vTaskDelay(pdMS_TO_TICKS(100));
    }

    // Transfiere control a la Tarea P2/P6 en MODO_P2
    xTaskNotify(hTaskP2_P6, MODO_P2, eSetValueWithOverwrite);
  }
}

// =============================================================
// TAREA 3: ESTADOS P2 Y P6 (Taladrado Lento / Reingreso)
// =============================================================
void vTaskP2_P6_Barrenado(void *pvParameters) {
  uint32_t modo;
  for (;;) {
    xTaskNotifyWait(0, ULONG_MAX, &modo, portMAX_DELAY);

    if (modo == MODO_P2) {
      // Penetración inicial hasta profundidad media a2 (60 mm)
      while (posicionTaladro < 60.0) {
        posicionTaladro += 2.0;
        imprimirEstado("P2_BAJA_LENTO_GIRA     ", true, "Taladrando...");
        vTaskDelay(pdMS_TO_TICKS(150));
      }

      // Desviación si se detectó Pieza Gruesa (sensor sh activo)
      if (esPiezaGruesa) {
        xTaskNotifyGive(hTaskP5); // Pasa a Tarea P5 (Desahogo)
        continue;
      }

      // Si es pieza delgada, avanza directo a fondo a3 (100 mm)
      while (posicionTaladro < 100.0) {
        posicionTaladro += 2.0;
        imprimirEstado("P2_BAJA_LENTO_GIRA     ", true, "Taladrando pieza delgada...");
        vTaskDelay(pdMS_TO_TICKS(150));
      }

      xTaskNotifyGive(hTaskP3_P4); // Pasa a Tarea P3/P4 (Retorno)

    } else if (modo == MODO_P6) {
      // Reingreso a fondo tras el ciclo de desahogo (P6)
      while (posicionTaladro < 100.0) {
        posicionTaladro += 2.0;
        imprimirEstado("P6_DESAHOGO_BAJA_LENTO", true, "Reingreso a fondo de barrenado...");
        vTaskDelay(pdMS_TO_TICKS(150));
      }

      xTaskNotifyGive(hTaskP3_P4); // Pasa a Tarea P3/P4 (Retorno)
    }
  }
}

// =============================================================
// TAREA 4: ESTADO P5 (Desahogo / Subida Lenta)
// =============================================================
void vTaskP5_Desahogo(void *pvParameters) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY); // Espera activación desde P2

    // Retorno lento con motor girando para limpiar viruta hasta a1 (30 mm)
    while (posicionTaladro > 30.0) {
      posicionTaladro -= 2.0;
      imprimirEstado("P5_DESAHOGO_SUBE_LENTO", true, "Retirando viruta (Desahogo)...");
      vTaskDelay(pdMS_TO_TICKS(150));
    }

    // Regresa el control a la Tarea P2/P6 configurada en MODO_P6
    xTaskNotify(hTaskP2_P6, MODO_P6, eSetValueWithOverwrite);
  }
}

// =============================================================
// TAREA 5: ESTADOS P3 Y P4 (Retorno Lento y Rápido)
// =============================================================
void vTaskP3_P4_Retorno(void *pvParameters) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY); // Espera finalización de perforación

    // P3: Subida lenta con motor encendido hasta a2 (60 mm)
    while (posicionTaladro > 60.0) {
      posicionTaladro -= 2.0;
      imprimirEstado("P3_SUBE_LENTO_GIRA     ", true, "Extrayendo broca...");
      vTaskDelay(pdMS_TO_TICKS(150));
    }

    // P4: Subida rápida a posición de reposo a0 (0 mm)
    while (posicionTaladro > 0.0) {
      posicionTaladro -= 5.0;
      if (posicionTaladro < 0.0) posicionTaladro = 0.0;
      imprimirEstado("P4_SUBE_RAPIDO        ", false, "Retorno rápido a inicio");
      vTaskDelay(pdMS_TO_TICKS(100));
    }

    // Notifica a la Tarea 1 (P0) para iniciar el siguiente ciclo
    xTaskNotifyGive(hTaskP0);
  }
}

// =============================================================
// SETUP
// =============================================================
void setup() {
  Serial.begin(115200);
  delay(1000);

  // Configuración del Pin del Sensor/Botón en GPIO 4 con Pull-Up interno
  pinMode(PIN_SENSOR_SH, INPUT_PULLUP);

  Serial.println("\n=========================================================");
  Serial.println("  FSM FREERTOS - CONTROL POR PIN FÍSICO (GPIO 4)");
  Serial.println("=========================================================\n");

  // Creación de las 5 tareas de la FSM
  xTaskCreatePinnedToCore(vTaskP0_Espera,       "FSM_P0",    2048, NULL, 2, &hTaskP0,    1);
  xTaskCreatePinnedToCore(vTaskP1_BajaRapida,   "FSM_P1",    2048, NULL, 2, &hTaskP1,    1);
  xTaskCreatePinnedToCore(vTaskP2_P6_Barrenado, "FSM_P2_P6", 2048, NULL, 2, &hTaskP2_P6, 1);
  xTaskCreatePinnedToCore(vTaskP5_Desahogo,     "FSM_P5",    2048, NULL, 2, &hTaskP5,    1);
  xTaskCreatePinnedToCore(vTaskP3_P4_Retorno,   "FSM_P3_P4", 2048, NULL, 2, &hTaskP3_P4, 1);
}

void loop() {
  vTaskDelete(NULL);
}