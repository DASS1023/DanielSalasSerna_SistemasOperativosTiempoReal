#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>

// Selección automática del núcleo para ESP32 (Uni-core vs Dual-core)
#if CONFIG_FREERTOS_UNICORE
  static const BaseType_t app_cpu = 0;
#else
  static const BaseType_t app_cpu = 1;
#endif

// Parámetros de las Colas
static const uint8_t QUEUE_LEN = 5;

// Instancias de los sensores MPU6050
static Adafruit_MPU6050 mpu1;
static Adafruit_MPU6050 mpu2;

// Handles de las Colas para Sensor 1
static QueueHandle_t q_raw_1;       // Tarea A1 -> Tarea B1 (Dato crudo)
static QueueHandle_t q_filtered_1;  // Tarea B1 -> Tarea A1 (Dato filtrado)

// Handles de las Colas para Sensor 2
static QueueHandle_t q_raw_2;       // Tarea A2 -> Tarea B2 (Dato crudo)
static QueueHandle_t q_filtered_2;  // Tarea B2 -> Tarea A2 (Dato filtrado)

// Mutexes de Protección
static SemaphoreHandle_t mutexSerial; // Protege el puerto Serie
static SemaphoreHandle_t mutexI2C;    // Protege la comunicación I2C compartida

// Factor de suavizado para el Filtro EMA
static const float ALPHA = 0.25f;

// Definición de Pines I2C personalizados para la placa
#define I2C_SDA 21  // Pin SDA (puedes cambiarlo si usas otro GPIO)
#define I2C_SCL 20  // Pin SCL asignado al GPIO 20

// =================================================================
// CANAL 1 - TAREA A: READ MPU1 (0x68) & PRINT FILTRADO
// =================================================================
void tareaSensor1_A(void *parametros) {
  sensors_event_t a, g, temp;
  float valorFiltradoRecibido = 0.0f;

  for (;;) {
    float lecturaRaw = 0.0f;

    // 1. Lectura del MPU1 protegida por el Mutex de I2C
    if (xSemaphoreTake(mutexI2C, pdMS_TO_TICKS(100)) == pdTRUE) {
      mpu1.getEvent(&a, &g, &temp);
      // Tomamos la magnitud de aceleración en Z (o el eje deseado)
      lecturaRaw = a.acceleration.z;
      xSemaphoreGive(mutexI2C);
    } else {
      lecturaRaw = 0.0f; // Fallo de bus I2C
    }

    // 2. Enviar dato crudo a Tarea B1 a través de Queue RAW 1
    if (xQueueSend(q_raw_1, (void *)&lecturaRaw, pdMS_TO_TICKS(50)) != pdTRUE) {
      if (xSemaphoreTake(mutexSerial, portMAX_DELAY) == pdTRUE) {
        Serial.println("[ALERTA A1] Queue Raw 1 llena.");
        xSemaphoreGive(mutexSerial);
      }
    }

    // 3. Recibir dato filtrado enviado por Tarea B1
    if (xQueueReceive(q_filtered_1, (void *)&valorFiltradoRecibido, pdMS_TO_TICKS(200)) == pdTRUE) {
      // 4. Print Filtrado (Protegido con Mutex Serial)
      if (xSemaphoreTake(mutexSerial, portMAX_DELAY) == pdTRUE) {
        Serial.print("Tarea A1 -> [MPU 1 FILTRADO AccZ]: ");
        Serial.println(valorFiltradoRecibido, 2);
        xSemaphoreGive(mutexSerial);
      }
    }

    vTaskDelay(pdMS_TO_TICKS(200)); // Frecuencia de muestreo
  }
}

// =================================================================
// CANAL 1 - TAREA B: FILTRO EMA & PRINT MPU1 RAW
// =================================================================
void tareaFiltro1_B(void *parametros) {
  float lecturaRawRecibida = 0.0f;
  float valorEMA = 0.0f;
  bool primeraLectura = true;

  for (;;) {
    if (xQueueReceive(q_raw_1, (void *)&lecturaRawRecibida, portMAX_DELAY) == pdTRUE) {
      
      // Print Sensor 1 Raw
      if (xSemaphoreTake(mutexSerial, portMAX_DELAY) == pdTRUE) {
        Serial.print("Tarea B1 -> [MPU 1 RAW AccZ]: ");
        Serial.println(lecturaRawRecibida, 2);
        xSemaphoreGive(mutexSerial);
      }

      // Aplicar Filtro EMA
      if (primeraLectura) {
        valorEMA = lecturaRawRecibida;
        primeraLectura = false;
      } else {
        valorEMA = (ALPHA * lecturaRawRecibida) + ((1.0f - ALPHA) * valorEMA);
      }

      // Devolver valor filtrado a Tarea A1
      xQueueSend(q_filtered_1, (void *)&valorEMA, pdMS_TO_TICKS(50));
    }
  }
}

// =================================================================
// CANAL 2 - TAREA A: READ MPU2 (0x69) & PRINT FILTRADO
// =================================================================
void tareaSensor2_A(void *parametros) {
  sensors_event_t a, g, temp;
  float valorFiltradoRecibido = 0.0f;

  for (;;) {
    float lecturaRaw = 0.0f;

    // 1. Lectura del MPU2 protegida por el Mutex de I2C
    if (xSemaphoreTake(mutexI2C, pdMS_TO_TICKS(100)) == pdTRUE) {
      mpu2.getEvent(&a, &g, &temp);
      lecturaRaw = a.acceleration.z;
      xSemaphoreGive(mutexI2C);
    } else {
      lecturaRaw = 0.0f;
    }

    // 2. Enviar dato crudo a Tarea B2
    if (xQueueSend(q_raw_2, (void *)&lecturaRaw, pdMS_TO_TICKS(50)) != pdTRUE) {
      if (xSemaphoreTake(mutexSerial, portMAX_DELAY) == pdTRUE) {
        Serial.println("[ALERTA A2] Queue Raw 2 llena.");
        xSemaphoreGive(mutexSerial);
      }
    }

    // 3. Recibir dato filtrado de Tarea B2
    if (xQueueReceive(q_filtered_2, (void *)&valorFiltradoRecibido, pdMS_TO_TICKS(200)) == pdTRUE) {
      // 4. Print Filtrado
      if (xSemaphoreTake(mutexSerial, portMAX_DELAY) == pdTRUE) {
        Serial.print("Tarea A2 -> [MPU 2 FILTRADO AccZ]: ");
        Serial.println(valorFiltradoRecibido, 2);
        xSemaphoreGive(mutexSerial);
      }
    }

    vTaskDelay(pdMS_TO_TICKS(250)); // Ligeramente desfasado
  }
}

// =================================================================
// CANAL 2 - TAREA B: FILTRO EMA & PRINT MPU2 RAW
// =================================================================
void tareaFiltro2_B(void *parametros) {
  float lecturaRawRecibida = 0.0f;
  float valorEMA = 0.0f;
  bool primeraLectura = true;

  for (;;) {
    if (xQueueReceive(q_raw_2, (void *)&lecturaRawRecibida, portMAX_DELAY) == pdTRUE) {
      
      // Print Sensor 2 Raw
      if (xSemaphoreTake(mutexSerial, portMAX_DELAY) == pdTRUE) {
        Serial.print("Tarea B2 -> [MPU 2 RAW AccZ]: ");
        Serial.println(lecturaRawRecibida, 2);
        xSemaphoreGive(mutexSerial);
      }

      // Aplicar Filtro EMA
      if (primeraLectura) {
        valorEMA = lecturaRawRecibida;
        primeraLectura = false;
      } else {
        valorEMA = (ALPHA * lecturaRawRecibida) + ((1.0f - ALPHA) * valorEMA);
      }

      // Devolver valor filtrado a Tarea A2
      xQueueSend(q_filtered_2, (void *)&valorEMA, pdMS_TO_TICKS(50));
    }
  }
}

void setup() {
  Serial.begin(115200);
  vTaskDelay(pdMS_TO_TICKS(500));

  // Crear Mutexes
  mutexSerial = xSemaphoreCreateMutex();
  mutexI2C    = xSemaphoreCreateMutex();

  // Crear las 4 Colas para los 2 canales
  q_raw_1      = xQueueCreate(QUEUE_LEN, sizeof(float));
  q_filtered_1 = xQueueCreate(QUEUE_LEN, sizeof(float));
  q_raw_2      = xQueueCreate(QUEUE_LEN, sizeof(float));
  q_filtered_2 = xQueueCreate(QUEUE_LEN, sizeof(float));

  // Inicializar bus I2C especificando SDA y SCL (GPIO 20)
  Wire.begin(I2C_SDA, I2C_SCL);

  bool mpu1_ok = mpu1.begin(0x68, &Wire); // MPU1 con AD0 a GND
  bool mpu2_ok = mpu2.begin(0x69, &Wire); // MPU2 con AD0 a 3.3V

  if (mutexSerial != NULL && mutexI2C != NULL &&
      q_raw_1 != NULL && q_filtered_1 != NULL &&
      q_raw_2 != NULL && q_filtered_2 != NULL &&
      mpu1_ok && mpu2_ok) {

    // --- CANAL SENSOR 1 (MPU1) ---
    xTaskCreatePinnedToCore(tareaSensor1_A, "Task_A1", 3072, NULL, 1, NULL, app_cpu);
    xTaskCreatePinnedToCore(tareaFiltro1_B, "Task_B1", 2048, NULL, 1, NULL, app_cpu);

    // --- CANAL SENSOR 2 (MPU2) ---
    xTaskCreatePinnedToCore(tareaSensor2_A, "Task_A2", 3072, NULL, 1, NULL, app_cpu);
    xTaskCreatePinnedToCore(tareaFiltro2_B, "Task_B2", 2048, NULL, 1, NULL, app_cpu);

    if (xSemaphoreTake(mutexSerial, portMAX_DELAY) == pdTRUE) {
      Serial.println("=== SISTEMA DUPLEX CON 2 MPU6050 INICIALIZADO ===");
      xSemaphoreGive(mutexSerial);
    }
  } else {
    Serial.println("Error al inicializar MPU6050 o recursos de FreeRTOS.");
  }

  // Eliminar tarea setup para liberar recursos
  vTaskDelete(NULL);
}

void loop() {
  // Vacío: administrado por FreeRTOS
}