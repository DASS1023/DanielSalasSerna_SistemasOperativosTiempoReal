#include <Arduino.h>

// --- ASIGNACIÓN DE PINES FÍSICOS ---
const int PIN_BTN_INI = 1; // Botón de Inicio (Pulsador)
const int PIN_SW_SH   = 2; // Switch Pieza Gruesa (ON = Gruesa, OFF = Delgada)

const int PIN_LED_BAJA_RAPIDO = 4; // LED 1
const int PIN_LED_BAJA_LENTO  = 5; // LED 2
const int PIN_LED_SUBE_RAPIDO = 6; // LED 3
const int PIN_LED_SUBE_LENTO  = 7; // LED 4
const int PIN_LED_MOTOR       = 8; // LED 5

// --- ESTRUCTURAS DE DATOS ---
struct EstadoSensores {
  bool ini;
  bool a0; // 0 mm (Reposo)
  bool a1; // 30 mm (Aproximación)
  bool a2; // 60 mm (Profundidad Media)
  bool a3; // 100 mm (Fondo)
  bool sh; // Pieza Gruesa (Físico)
};

struct ComandoActuadores {
  bool bajaRapido;
  bool bajaLento;
  bool subeRapido;
  bool subeLento;
  bool giraMotor;
};

enum EstadoFSM {
  P0_ESPERA,
  P1_BAJA_RAPIDO,
  P2_BAJA_LENTO_GIRA,
  P3_SUBE_LENTO_GIRA,
  P4_SUBE_RAPIDO,
  P5_DESAHOGO_SUBE_LENTO,
  P6_DESAHOGO_BAJA_LENTO
};

// Variables Globales
QueueHandle_t qSensores;
QueueHandle_t qActuadores;
volatile EstadoFSM estadoActual = P0_ESPERA;
volatile float posicionTaladro = 0.0;

// ==========================================
// TAREA 1: MÁQUINA DE ESTADOS FINITA (FSM)
// ==========================================
void vTaskFSM(void *pvParameters) {
  EstadoSensores sens;
  ComandoActuadores act = {false, false, false, false, false};

  for (;;) {
    if (xQueuePeek(qSensores, &sens, pdMS_TO_TICKS(20))) {
      switch (estadoActual) {
        case P0_ESPERA:
          act = {false, false, false, false, false};
          if (sens.ini && sens.a0) {
            estadoActual = P1_BAJA_RAPIDO;
          }
          break;

        case P1_BAJA_RAPIDO:
          act = {true, false, false, false, false};
          if (sens.a1) {
            estadoActual = P2_BAJA_LENTO_GIRA;
          }
          break;

        case P2_BAJA_LENTO_GIRA:
          act = {false, true, false, false, true};
          if (sens.sh && sens.a2) {
            estadoActual = P5_DESAHOGO_SUBE_LENTO; // Desviación Pieza Gruesa
          } else if (sens.a3) {
            estadoActual = P3_SUBE_LENTO_GIRA;      // Pieza Delgada completa
          }
          break;

        case P5_DESAHOGO_SUBE_LENTO:
          act = {false, false, false, true, true};
          if (sens.a1) {
            estadoActual = P6_DESAHOGO_BAJA_LENTO;
          }
          break;

        case P6_DESAHOGO_BAJA_LENTO:
          act = {false, true, false, false, true};
          if (sens.a3) {
            estadoActual = P3_SUBE_LENTO_GIRA;
          }
          break;

        case P3_SUBE_LENTO_GIRA:
          act = {false, false, false, true, true};
          if (sens.a2) {
            estadoActual = P4_SUBE_RAPIDO;
          }
          break;

        case P4_SUBE_RAPIDO:
          act = {false, false, true, false, false};
          if (sens.a0) {
            estadoActual = P0_ESPERA;
          }
          break;
      }
      xQueueOverwrite(qActuadores, &act);
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

// ==========================================
// TAREA 2: LECTURA FÍSICA Y PLANTA VIRTUAL
// ==========================================
void vTaskSimuladorPlanta(void *pvParameters) {
  pinMode(PIN_BTN_INI, INPUT_PULLUP);
  pinMode(PIN_SW_SH,   INPUT_PULLUP);

  ComandoActuadores act = {false, false, false, false, false};
  EstadoSensores sens;

  for (;;) {
    xQueuePeek(qActuadores, &act, 0);

    // Cinemática virtual del taladro (Avanza según orden FSM)
    if (act.bajaRapido) posicionTaladro += 2.5;
    if (act.bajaLento)  posicionTaladro += 0.8;
    if (act.subeLento)  posicionTaladro -= 0.8;
    if (act.subeRapido) posicionTaladro -= 2.5;

    // Límites físicos
    if (posicionTaladro < 0.0)   posicionTaladro = 0.0;
    if (posicionTaladro > 100.0) posicionTaladro = 100.0;

    // Sensores virtuales de posición
    sens.a0 = (posicionTaladro <= 2.0);
    sens.a1 = (posicionTaladro >= 28.0 && posicionTaladro <= 32.0);
    sens.a2 = (posicionTaladro >= 58.0 && posicionTaladro <= 62.0);
    sens.a3 = (posicionTaladro >= 98.0);

    // Lectura de ENTRADAS FÍSICAS (Lógica invertida por Pull-up)
    sens.ini = !digitalRead(PIN_BTN_INI);
    sens.sh  = !digitalRead(PIN_SW_SH);

    xQueueOverwrite(qSensores, &sens);
    vTaskDelay(pdMS_TO_TICKS(40));
  }
}

// ==========================================
// TAREA 3: CONTROL DE LEDS FÍSICOS
// ==========================================
void vTaskControlActuadores(void *pvParameters) {
  pinMode(PIN_LED_BAJA_RAPIDO, OUTPUT);
  pinMode(PIN_LED_BAJA_LENTO,  OUTPUT);
  pinMode(PIN_LED_SUBE_RAPIDO, OUTPUT);
  pinMode(PIN_LED_SUBE_LENTO,  OUTPUT);
  pinMode(PIN_LED_MOTOR,       OUTPUT);

  ComandoActuadores act;

  for (;;) {
    if (xQueuePeek(qActuadores, &act, pdMS_TO_TICKS(40))) {
      digitalWrite(PIN_LED_BAJA_RAPIDO, act.bajaRapido ? HIGH : LOW);
      digitalWrite(PIN_LED_BAJA_LENTO,  act.bajaLento  ? HIGH : LOW);
      digitalWrite(PIN_LED_SUBE_RAPIDO, act.subeRapido ? HIGH : LOW);
      digitalWrite(PIN_LED_SUBE_LENTO,  act.subeLento  ? HIGH : LOW);
      digitalWrite(PIN_LED_MOTOR,       act.giraMotor  ? HIGH : LOW);
    }
    vTaskDelay(pdMS_TO_TICKS(40));
  }
}

// ==========================================
// TAREA 4: MONITOR SERIAL Y TELEMETRÍA
// ==========================================
void vTaskMonitorSerial(void *pvParameters) {
  ComandoActuadores act;
  EstadoSensores sens;

  for (;;) {
    xQueuePeek(qActuadores, &act, 0);
    xQueuePeek(qSensores, &sens, 0);

    Serial.print("PIEZA: ");
    Serial.print(sens.sh ? "[GRUESA]" : "[DELGADA]");
    Serial.print(" | ESTADO: ");

    switch (estadoActual) {
      case P0_ESPERA:              Serial.print("P0_ESPERA             "); break;
      case P1_BAJA_RAPIDO:         Serial.print("P1_BAJA_RAPIDO        "); break;
      case P2_BAJA_LENTO_GIRA:      Serial.print("P2_BAJA_LENTO_GIRA     "); break;
      case P5_DESAHOGO_SUBE_LENTO: Serial.print("P5_DESAHOGO_SUBE_LENTO"); break;
      case P6_DESAHOGO_BAJA_LENTO: Serial.print("P6_DESAHOGO_BAJA_LENTO"); break;
      case P3_SUBE_LENTO_GIRA:      Serial.print("P3_SUBE_LENTO_GIRA     "); break;
      case P4_SUBE_RAPIDO:         Serial.print("P4_SUBE_RAPIDO        "); break;
    }

    Serial.print(" | POS: ");
    if (posicionTaladro < 10) Serial.print(" ");
    Serial.print(posicionTaladro, 1);
    Serial.print("mm | MOTOR: ");
    Serial.print(act.giraMotor ? "ON " : "OFF");

    Serial.print(" | [");
    int barras = (int)(posicionTaladro / 5.0);
    for (int i = 0; i < 20; i++) {
      if (i < barras) Serial.print("=");
      else if (i == barras) Serial.print(">");
      else Serial.print(" ");
    }
    Serial.println("]");

    vTaskDelay(pdMS_TO_TICKS(150));
  }
}

// ==========================================
// TAREA 5: SUPERVISOR DE RECURSOS RTOS
// ==========================================
void vTaskSupervisorRTOS(void *pvParameters) {
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

// ==========================================
// SETUP
// ==========================================
void setup() {
  Serial.begin(115200);
  delay(1000);

  qSensores   = xQueueCreate(1, sizeof(EstadoSensores));
  qActuadores = xQueueCreate(1, sizeof(ComandoActuadores));

  xTaskCreatePinnedToCore(vTaskFSM,               "FSM",        2048, NULL, 3, NULL, 1);
  xTaskCreatePinnedToCore(vTaskSimuladorPlanta,  "Planta",     2048, NULL, 2, NULL, 1);
  xTaskCreatePinnedToCore(vTaskControlActuadores,"Actuadores", 2048, NULL, 2, NULL, 1);
  xTaskCreatePinnedToCore(vTaskMonitorSerial,     "Monitor",    3072, NULL, 1, NULL, 0);
  xTaskCreatePinnedToCore(vTaskSupervisorRTOS,   "Supervisor", 2048, NULL, 1, NULL, 0);
}

void loop() {
  vTaskDelete(NULL);
}