#include <Arduino.h>
#include <Adafruit_NeoPixel.h>

// =================================================================
// 1. CONFIGURACIÓN DE HARDWARE Y JUEGO
// =================================================================
#define PIN_TIRA_LED     16    // Pin de datos DIN de la tira Steren
#define TOTAL_LEDS_TIRA  150   // Total del rollo de 5 m (se apagan los que no se usan)
#define LEDS_JUEGO       30    // 30 LEDs (~1 m) activos para el juego

#define PIN_JUMPER       4     // Jumper a GND (INPUT_PULLUP -> activo en LOW)
#define DEBOUNCE_MS      50    // Antirrebote para contacto manual con jumper

// Velocidades y escalonamiento cada 2 puntos (mayor ms = más lento)
#define VELOCIDAD_INICIAL_MS  160
#define VELOCIDAD_MINIMA_MS   40
#define PASO_ACELERACION_MS   8     // Reducción del periodo cada 2 puntos
#define PUNTOS_POR_ACELERO    2     // Aumenta velocidad cada 2 puntos
#define TIEMPO_HOLD_RESET_MS  2000  // Mantener 2 segundos tocando GND para reiniciar

Adafruit_NeoPixel tira(TOTAL_LEDS_TIRA, PIN_TIRA_LED, NEO_GRB + NEO_KHZ800);

// =================================================================
// 2. ESTADOS, EVENTOS Y PRIMITIVAS FREERTOS
// =================================================================
enum EstadoJuego {
  ESTADO_LISTO,      // Esperando saque inicial
  ESTADO_IDA,        // Pelota avanzando hacia el extremo lejano (0 -> LEDS_JUEGO-1)
  ESTADO_REGRESO,    // Pelota regresando hacia el jugador (LEDS_JUEGO-1 -> 0)
  ESTADO_GAME_OVER   // Fallo por tiempo o golpe fuera de margen
};

enum EventoSistema {
  EV_TICK_PELOTA,    // Software Timer periódico: mueve la pelota un paso
  EV_JUMPER_PULSADO, // Toque corto a GND: sacar o devolver pelota
  EV_JUMPER_HOLD_2S  // Software Timer One-Shot (2s): reiniciar partida
};

struct EstadoPingPong {
  EstadoJuego estado;
  int posPelota;
  int puntaje;
  int record;
  int margenActual;    // 3 LEDs (<2 pts), 2 LEDs (2..6 pts), 1 LED (>=7 pts)
  uint32_t periodoMs;
  uint8_t destelloGolpe;
  const char* eventoTexto;
};

EstadoPingPong juego;

SemaphoreHandle_t xMutexEstado  = NULL;
QueueHandle_t     xQueueEventos = NULL;
TimerHandle_t     xTimerPelota  = NULL;
TimerHandle_t     xTimerReset   = NULL;

TaskHandle_t hTaskJumper = NULL;
TaskHandle_t hTaskLogica = NULL;
TaskHandle_t hTaskSalida = NULL;

// =================================================================
// 3. FUNCIONES DE DIFICULTAD DINÁMICA
// =================================================================
int calcularMargenPorPuntaje(int pts) {
  if (pts >= 7) return 1;
  if (pts >= 2) return 2;
  return 3; // Inicio (0 y 1 puntos): 3 LEDs de tolerancia
}

uint32_t calcularPeriodoPorPuntaje(int pts) {
  int escalones = pts / PUNTOS_POR_ACELERO; // Sube cada 2 puntos
  long periodo  = (long)VELOCIDAD_INICIAL_MS - ((long)escalones * PASO_ACELERACION_MS);
  if (periodo < (long)VELOCIDAD_MINIMA_MS) {
    periodo = VELOCIDAD_MINIMA_MS;
  }
  return (uint32_t)periodo;
}

// =================================================================
// 4. CALLBACKS DE SOFTWARE TIMERS (SIN BLOQUEOS NI DELAY)
// =================================================================
void vCallbackTimerPelota(TimerHandle_t xTimer) {
  EventoSistema ev = EV_TICK_PELOTA;
  xQueueSend(xQueueEventos, &ev, 0);
}

void vCallbackTimerReset(TimerHandle_t xTimer) {
  if (digitalRead(PIN_JUMPER) == LOW) {
    EventoSistema ev = EV_JUMPER_HOLD_2S;
    xQueueSend(xQueueEventos, &ev, 0);
  }
}

// =================================================================
// 5. AUXILIAR DE REINICIO
// =================================================================
void resetearPartida(const char* motivo) {
  xTimerStop(xTimerPelota, 0);
  juego.estado        = ESTADO_LISTO;
  juego.posPelota     = 0;
  juego.puntaje       = 0;
  juego.margenActual  = calcularMargenPorPuntaje(0);
  juego.periodoMs     = calcularPeriodoPorPuntaje(0);
  juego.destelloGolpe = 0;
  juego.eventoTexto   = motivo;
  Serial.printf("\n[REINICIO] %s | Pts=0 | Margen=%d LEDs | Periodo=%lu ms\n",
                motivo, juego.margenActual, (unsigned long)juego.periodoMs);
}

// =================================================================
// 6. TAREA 1: LECTURA DE JUMPER CON ANTIRREBOTE Y HOLD DE 2s (PRIO 3 - CORE 1)
// =================================================================
void vTaskJumper(void *pvParameters) {
  bool estadoAnterior = HIGH;

  for (;;) {
    bool actual = digitalRead(PIN_JUMPER);

    // Jumper toca GND (flanco de bajada)
    if (estadoAnterior == HIGH && actual == LOW) {
      vTaskDelay(pdMS_TO_TICKS(DEBOUNCE_MS));
      if (digitalRead(PIN_JUMPER) == LOW) {
        xTimerStart(xTimerReset, 0);

        EventoSistema ev = EV_JUMPER_PULSADO;
        xQueueSend(xQueueEventos, &ev, 0);
      }
    }
    // Jumper se separa de GND antes de completar los 2 segundos
    else if (estadoAnterior == LOW && actual == HIGH) {
      vTaskDelay(pdMS_TO_TICKS(20));
      if (digitalRead(PIN_JUMPER) == HIGH) {
        xTimerStop(xTimerReset, 0);
      }
    }

    estadoAnterior = actual;
    vTaskDelay(pdMS_TO_TICKS(15));
  }
}

// =================================================================
// 7. TAREA 2: LÓGICA DEL JUEGO (PRIO 2 - CORE 1)
// =================================================================
void vTaskLogica(void *pvParameters) {
  EventoSistema ev;

  for (;;) {
    if (xQueueReceive(xQueueEventos, &ev, portMAX_DELAY) == pdTRUE) {
      if (xSemaphoreTake(xMutexEstado, portMAX_DELAY) == pdTRUE) {

        if (ev == EV_JUMPER_HOLD_2S) {
          resetearPartida("Reinicio por mantener jumper 2s");
        }
        else if (ev == EV_JUMPER_PULSADO) {
          if (juego.estado == ESTADO_LISTO) {
            juego.estado      = ESTADO_IDA;
            juego.posPelota   = 1;
            juego.eventoTexto = "Saque realizado";
            xTimerChangePeriod(xTimerPelota, pdMS_TO_TICKS(juego.periodoMs), 0);
            xTimerStart(xTimerPelota, 0);
            Serial.printf("[JUEGO] Saque! Margen inicial: %d LEDs (0..%d) | Periodo: %lu ms\n",
                          juego.margenActual, juego.margenActual - 1, (unsigned long)juego.periodoMs);
          }
          else if (juego.estado == ESTADO_REGRESO) {
            // Verifica si la pelota está dentro del margen dinámico (0 .. margenActual - 1)
            if (juego.posPelota < juego.margenActual) {
              juego.puntaje++;
              if (juego.puntaje > juego.record) {
                juego.record = juego.puntaje;
              }

              juego.estado        = ESTADO_IDA;
              juego.destelloGolpe = 3;
              juego.eventoTexto   = "Devolucion correcta!";

              // Actualiza margen según puntaje (3 -> 2 en 2 pts; 2 -> 1 en 7 pts)
              juego.margenActual = calcularMargenPorPuntaje(juego.puntaje);

              // Aumenta velocidad cada 2 puntos
              uint32_t nuevoPeriodo = calcularPeriodoPorPuntaje(juego.puntaje);
              if (nuevoPeriodo != juego.periodoMs) {
                juego.periodoMs = nuevoPeriodo;
                xTimerChangePeriod(xTimerPelota, pdMS_TO_TICKS(juego.periodoMs), 0);
                Serial.printf("[ACELERO] ¡%d puntos! Nuevo periodo=%lu ms | Margen=%d LEDs\n",
                              juego.puntaje, (unsigned long)juego.periodoMs, juego.margenActual);
              } else {
                Serial.printf("[GOLPE OK] Pos=%d | Pts=%d | Record=%d | Margen=%d LEDs | Periodo=%lu ms\n",
                              juego.posPelota, juego.puntaje, juego.record,
                              juego.margenActual, (unsigned long)juego.periodoMs);
              }
            } else {
              juego.estado      = ESTADO_GAME_OVER;
              juego.eventoTexto = "Golpe temprano (fuera de margen)";
              xTimerStop(xTimerPelota, 0);
              Serial.printf("[GAME OVER] Golpeaste en LED %d (margen actual: 0..%d)\n",
                            juego.posPelota, juego.margenActual - 1);
            }
          }
          else if (juego.estado == ESTADO_IDA) {
            juego.estado      = ESTADO_GAME_OVER;
            juego.eventoTexto = "Golpe mientras iba de ida";
            xTimerStop(xTimerPelota, 0);
            Serial.println("[GAME OVER] Golpeaste mientras la pelota iba de ida.");
          }
        }
        else if (ev == EV_TICK_PELOTA) {
          if (juego.destelloGolpe > 0) {
            juego.destelloGolpe--;
          }

          if (juego.estado == ESTADO_IDA) {
            juego.posPelota++;
            if (juego.posPelota >= LEDS_JUEGO - 1) {
              juego.posPelota   = LEDS_JUEGO - 1;
              juego.estado      = ESTADO_REGRESO;
              juego.eventoTexto = "Rebote en extremo, regresa";
            }
          }
          else if (juego.estado == ESTADO_REGRESO) {
            juego.posPelota--;
            if (juego.posPelota < 0) {
              juego.posPelota   = 0;
              juego.estado      = ESTADO_GAME_OVER;
              juego.eventoTexto = "No devolviste a tiempo";
              xTimerStop(xTimerPelota, 0);
              Serial.printf("[GAME OVER] Se paso de la zona de golpeo. Puntaje final: %d\n", juego.puntaje);
            }
          }
        }

        xSemaphoreGive(xMutexEstado);
      }
    }
  }
}

// =================================================================
// 8. TAREA 3: RENDERIZADO EN TIRA LED (PRIO 1 - CORE 0)
// =================================================================
void vTaskSalida(void *pvParameters) {
  EstadoPingPong copia;

  for (;;) {
    if (xSemaphoreTake(xMutexEstado, pdMS_TO_TICKS(20)) == pdTRUE) {
      copia = juego;
      xSemaphoreGive(xMutexEstado);

      tira.clear(); // Mantiene apagados los LEDs fuera del tramo de juego

      if (copia.estado == ESTADO_GAME_OVER) {
        // Marca la tolerancia actual en rojo al perder
        for (int i = 0; i < copia.margenActual; i++) {
          tira.setPixelColor(i, tira.Color(180, 0, 0));
        }
      } else {
        // Ilumina solo los LEDs correspondientes al margen actual (3, 2 o 1 LED)
        uint32_t colorMargen = (copia.destelloGolpe > 0) ? tira.Color(0, 200, 40)
                                                       : tira.Color(0, 40, 100);
        for (int i = 0; i < copia.margenActual; i++) {
          tira.setPixelColor(i, colorMargen);
        }

        // Marca el extremo opuesto de rebote
        tira.setPixelColor(LEDS_JUEGO - 1, tira.Color(70, 0, 90));

        // Dibuja pelota y estela corta
        if (copia.posPelota >= 0 && copia.posPelota < LEDS_JUEGO) {
          if (copia.estado == ESTADO_IDA && copia.posPelota > 0) {
            tira.setPixelColor(copia.posPelota - 1, tira.Color(45, 25, 0));
          } else if (copia.estado == ESTADO_REGRESO && copia.posPelota < LEDS_JUEGO - 1) {
            tira.setPixelColor(copia.posPelota + 1, tira.Color(0, 45, 45));
          }
          tira.setPixelColor(copia.posPelota, tira.Color(255, 210, 0));
        }
      }

      tira.show();
    }

    vTaskDelay(pdMS_TO_TICKS(25));
  }
}

// =================================================================
// 9. SETUP
// =================================================================
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("=== PING PONG RTOS (MARGEN DINAMICO 3->2->1 + ACELERO CADA 2 PTS) ===");
  Serial.println("Toque corto a GND: Sacar / Golpear dentro de zona marcada");
  Serial.println("Mantener 2s en GND: Reiniciar partida");

  pinMode(PIN_JUMPER, INPUT_PULLUP);

  tira.begin();
  tira.setBrightness(70);
  tira.clear();
  tira.show();

  xMutexEstado  = xSemaphoreCreateMutex();
  xQueueEventos = xQueueCreate(10, sizeof(EventoSistema));

  xTimerPelota = xTimerCreate("TimerPelota",
                              pdMS_TO_TICKS(VELOCIDAD_INICIAL_MS),
                              pdTRUE,
                              NULL,
                              vCallbackTimerPelota);

  xTimerReset  = xTimerCreate("TimerReset2s",
                              pdMS_TO_TICKS(TIEMPO_HOLD_RESET_MS),
                              pdFALSE,
                              NULL,
                              vCallbackTimerReset);

  if (xMutexEstado != NULL && xQueueEventos != NULL && xTimerPelota != NULL && xTimerReset != NULL) {
    juego.record = 0;
    resetearPartida("Listo para iniciar");

    xTaskCreatePinnedToCore(vTaskJumper, "TaskJumper", 2048, NULL, 3, &hTaskJumper, 1);
    xTaskCreatePinnedToCore(vTaskLogica, "TaskLogica", 3072, NULL, 2, &hTaskLogica, 1);
    xTaskCreatePinnedToCore(vTaskSalida, "TaskSalida", 3072, NULL, 1, &hTaskSalida, 0);
  }
}

void loop() {
  vTaskDelete(NULL);
}