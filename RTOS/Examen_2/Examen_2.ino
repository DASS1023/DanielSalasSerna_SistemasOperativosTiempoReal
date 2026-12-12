#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>


#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET    -1
#define SCREEN_ADDRESS 0x3C
#define SNAKE_SIZE     4  

// Pines asignados para ESP32-S3
#define PIN_JOY_X  2
#define PIN_JOY_Y  1
#define PIN_JOY_SW 3
#define PIN_BUZZER 4
#define PIN_SDA    8
#define PIN_SCL    9

#define UMBRAL_MOVIMIENTO 1000
#define GAME_SPEED_MS     250  

#define INVERTIR_X -1  
#define INVERTIR_Y  1
#define INTERCAMBIAR_EJES false

enum Direction { DIR_UP, DIR_DOWN, DIR_LEFT, DIR_RIGHT, DIR_NONE };
enum SoundEvent { SOUND_NONE, SOUND_EAT, SOUND_GAMEOVER, SOUND_START };

struct Point {
    int16_t x;
    int16_t y;
};

struct GameState {
    Point* body;          
    uint16_t length;     
    uint16_t maxLength;    
    Direction currentDir;  
    Point food;          
    bool gameOver;
    uint16_t score;
};

QueueHandle_t xQueueDirection;
QueueHandle_t xQueueSound;
SemaphoreHandle_t xMutexGameState;

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
GameState game;

int xCentro = 2048;
int yCentro = 2048;

TaskHandle_t hTaskJoystick   = NULL;
TaskHandle_t hTaskGameLogic  = NULL;
TaskHandle_t hTaskDisplay    = NULL;

void vTaskJoystick(void *pvParameters);
void vTaskGameLogic(void *pvParameters);
void vTaskDisplay(void *pvParameters);
void vTaskBuzzer(void *pvParameters);
void vTaskSupervisoraMemoria(void *pvParameters);
void spawnFood();
void initGame();

void spawnFood() {
    bool validPosition = false;
    while (!validPosition) {
        game.food.x = (random(0, (SCREEN_WIDTH / SNAKE_SIZE))) * SNAKE_SIZE;
        game.food.y = (random(0, (SCREEN_HEIGHT / SNAKE_SIZE))) * SNAKE_SIZE;
        
        validPosition = true;
        // Evitar que la comida aparezca sobre el cuerpo
        for (uint16_t i = 0; i < game.length; i++) {
            if (game.body[i].x == game.food.x && game.body[i].y == game.food.y) {
                validPosition = false;
                break;
            }
        }
    }
}

void initGame() {
    if (game.body != NULL) {
        vPortFree(game.body);
        game.body = NULL;
    }
    
    game.maxLength = 50; 
    game.body = (Point*) pvPortMalloc(sizeof(Point) * game.maxLength);
    
    if (game.body == NULL) {
        Serial.println("ERROR CRÍTICO: Sin memoria Heap suficiente en FreeRTOS!");
        vTaskDelete(NULL);
        return;
    }

    game.length = 3;
    game.body[0] = {64, 32};
    game.body[1] = {60, 32};
    game.body[2] = {56, 32};
    game.currentDir = DIR_RIGHT;
    game.gameOver = false;
    game.score = 0;

    spawnFood();

    SoundEvent sound = SOUND_START;
    if (xQueueSound != NULL) {
        xQueueSend(xQueueSound, &sound, 0);
    }
}

// ==========================================
// 6. SETUP
// ==========================================
void setup() {
    Serial.begin(115200);
    
    pinMode(PIN_JOY_SW, INPUT_PULLUP);
    pinMode(PIN_BUZZER, OUTPUT);
    analogReadResolution(12); 
    Wire.begin(PIN_SDA, PIN_SCL);

    if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
        Serial.println(F("Error al iniciar pantalla SSD1306"));
        for (;;);
    }

    display.clearDisplay();
    display.display();

    delay(500);
    xCentro = analogRead(PIN_JOY_X);
    yCentro = analogRead(PIN_JOY_Y);
    Serial.printf("Joystick Calibrado -> Centro X: %d | Centro Y: %d\n", xCentro, yCentro);

    // Mutex
    xMutexGameState = xSemaphoreCreateMutex();

    // Queues
    xQueueDirection = xQueueCreate(2, sizeof(Direction));
    xQueueSound     = xQueueCreate(5, sizeof(SoundEvent));

    if (xMutexGameState != NULL && xQueueDirection != NULL && xQueueSound != NULL) {
        
        initGame();

        // Tareas
        xTaskCreatePinnedToCore(
            vTaskJoystick, "JoystickTask", 2048, NULL, 3, &hTaskJoystick, 1
        );

        xTaskCreatePinnedToCore(
            vTaskGameLogic, "GameLogicTask", 4096, NULL, 2, &hTaskGameLogic, 1
        );

        xTaskCreatePinnedToCore(
            vTaskDisplay, "DisplayTask", 3072, NULL, 1, &hTaskDisplay, 0
        );

        xTaskCreatePinnedToCore(
            vTaskBuzzer, "BuzzerTask", 2048, NULL, 1, NULL, 0
        );

        // Memoria
        xTaskCreatePinnedToCore(
            vTaskSupervisoraMemoria, "Supervisor", 2048, NULL, 1, NULL, 0
        );
    }
}

void loop() {
    vTaskDelete(NULL); 
}

// Tarea 1
void vTaskJoystick(void *pvParameters) {
    const TickType_t xDelay = pdMS_TO_TICKS(30);
    
    for (;;) {
        int xVal = analogRead(PIN_JOY_X);
        int yVal = analogRead(PIN_JOY_Y);

        int deltaX = (xVal - xCentro) * INVERTIR_X;
        int deltaY = (yVal - yCentro) * INVERTIR_Y;

        if (INTERCAMBIAR_EJES) {
            int temp = deltaX;
            deltaX = deltaY;
            deltaY = temp;
        }

        Direction newDir = DIR_NONE;

        if (abs(deltaX) > UMBRAL_MOVIMIENTO || abs(deltaY) > UMBRAL_MOVIMIENTO) {
            if (abs(deltaX) > abs(deltaY)) {
                if (deltaX < -UMBRAL_MOVIMIENTO)      newDir = DIR_LEFT;
                else if (deltaX > UMBRAL_MOVIMIENTO) newDir = DIR_RIGHT;
            } else {
                if (deltaY < -UMBRAL_MOVIMIENTO)      newDir = DIR_UP;
                else if (deltaY > UMBRAL_MOVIMIENTO) newDir = DIR_DOWN;
            }
        }

        if (newDir != DIR_NONE) {
            xQueueSend(xQueueDirection, &newDir, 0);
        }

        vTaskDelay(xDelay);
    }
}

// Tarea 2
void vTaskGameLogic(void *pvParameters) {
    TickType_t xLastWakeTime = xTaskGetTickCount();
    Direction inputDir;

    for (;;) {
        vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(GAME_SPEED_MS));

        if (xSemaphoreTake(xMutexGameState, portMAX_DELAY) == pdTRUE) {
            
            if (game.gameOver) {
                if (digitalRead(PIN_JOY_SW) == LOW) {
                    initGame();
                    vTaskDelay(pdMS_TO_TICKS(200));
                }
                xSemaphoreGive(xMutexGameState);
                continue;
            }

            if (xQueueReceive(xQueueDirection, &inputDir, 0) == pdTRUE) {
                if ((inputDir == DIR_UP    && game.currentDir != DIR_DOWN)  ||
                    (inputDir == DIR_DOWN  && game.currentDir != DIR_UP)    ||
                    (inputDir == DIR_LEFT  && game.currentDir != DIR_RIGHT) ||
                    (inputDir == DIR_RIGHT && game.currentDir != DIR_LEFT)) {
                    game.currentDir = inputDir;
                }
            }

            Point newHead = game.body[0];
            switch (game.currentDir) {
                case DIR_UP:    newHead.y -= SNAKE_SIZE; break;
                case DIR_DOWN:  newHead.y += SNAKE_SIZE; break;
                case DIR_LEFT:  newHead.x -= SNAKE_SIZE; break;
                case DIR_RIGHT: newHead.x += SNAKE_SIZE; break;
                default: break;
            }

            if (newHead.x < 0)                      newHead.x = SCREEN_WIDTH - SNAKE_SIZE;
            else if (newHead.x >= SCREEN_WIDTH)     newHead.x = 0;

            if (newHead.y < 0)                      newHead.y = SCREEN_HEIGHT - SNAKE_SIZE;
            else if (newHead.y >= SCREEN_HEIGHT)    newHead.y = 0;

            bool ateFood = (newHead.x == game.food.x && newHead.y == game.food.y);

            uint16_t checkLimit = ateFood ? game.length : (game.length - 1);
            for (uint16_t i = 0; i < checkLimit; i++) {
                if (game.body[i].x == newHead.x && game.body[i].y == newHead.y) {
                    game.gameOver = true;
                    SoundEvent sound = SOUND_GAMEOVER;
                    xQueueSend(xQueueSound, &sound, 0);
                    break;
                }
            }

            if (game.gameOver) {
                xSemaphoreGive(xMutexGameState);
                continue;
            }

            if (ateFood) {
                game.score += 10;
                game.length++;

                SoundEvent sound = SOUND_EAT;
                xQueueSend(xQueueSound, &sound, 0);

                if (game.length >= game.maxLength) {
                    game.maxLength += 20;
                    Point* newBody = (Point*) pvPortMalloc(sizeof(Point) * game.maxLength);
                    if (newBody != NULL) {
                        for (uint16_t i = 0; i < game.length - 1; i++) {
                            newBody[i] = game.body[i];
                        }
                        vPortFree(game.body);
                        game.body = newBody;
                    }
                }

                spawnFood();
            }

            for (int i = game.length - 1; i > 0; i--) {
                game.body[i] = game.body[i - 1];
            }
            game.body[0] = newHead;

            xSemaphoreGive(xMutexGameState);
        }
    }
}

// Tarea 3
void vTaskDisplay(void *pvParameters) {
    const TickType_t xDelay = pdMS_TO_TICKS(33);

    for (;;) {
        if (xSemaphoreTake(xMutexGameState, pdMS_TO_TICKS(20)) == pdTRUE) {
            
            display.clearDisplay();

            if (game.gameOver) {
                display.setTextSize(1);
                display.setTextColor(SSD1306_WHITE);
                display.setCursor(35, 15);
                display.println(F("GAME OVER"));
                display.setCursor(35, 32);
                display.printf("Score: %d", game.score);
                display.setCursor(8, 48);
                display.println(F("Presiona SW (Reset)"));
            } else {
                display.fillRect(game.food.x, game.food.y, SNAKE_SIZE, SNAKE_SIZE, SSD1306_WHITE);

                for (uint16_t i = 0; i < game.length; i++) {
                    if (i == 0) {
                        display.fillRect(game.body[i].x, game.body[i].y, SNAKE_SIZE, SNAKE_SIZE, SSD1306_WHITE);
                    } else {
                        display.drawRect(game.body[i].x, game.body[i].y, SNAKE_SIZE, SNAKE_SIZE, SSD1306_WHITE);
                    }
                }
            }

            display.display();
            xSemaphoreGive(xMutexGameState);
        }

        vTaskDelay(xDelay);
    }
}

// Tarea 4
void vTaskBuzzer(void *pvParameters) {
    SoundEvent event;

    for (;;) {
        if (xQueueReceive(xQueueSound, &event, portMAX_DELAY) == pdTRUE) {
            switch (event) {
                case SOUND_EAT:
                    tone(PIN_BUZZER, 1047, 40);
                    vTaskDelay(pdMS_TO_TICKS(45));
                    tone(PIN_BUZZER, 1318, 50);
                    vTaskDelay(pdMS_TO_TICKS(55));
                    noTone(PIN_BUZZER);
                    break;

                case SOUND_GAMEOVER:
                    tone(PIN_BUZZER, 494, 150);
                    vTaskDelay(pdMS_TO_TICKS(160));
                    tone(PIN_BUZZER, 466, 150);
                    vTaskDelay(pdMS_TO_TICKS(160));
                    tone(PIN_BUZZER, 440, 150);
                    vTaskDelay(pdMS_TO_TICKS(160));
                    tone(PIN_BUZZER, 349, 350);
                    vTaskDelay(pdMS_TO_TICKS(360));
                    noTone(PIN_BUZZER);
                    break;

                case SOUND_START:
                    tone(PIN_BUZZER, 523, 80);
                    vTaskDelay(pdMS_TO_TICKS(90));
                    tone(PIN_BUZZER, 659, 100);
                    vTaskDelay(pdMS_TO_TICKS(110));
                    noTone(PIN_BUZZER);
                    break;

                default:
                    break;
            }
        }
    }
}

// Tarea 5
void vTaskSupervisoraMemoria(void *pvParameters) {
    for (;;) {
        Serial.println("\n========== DIAGNÓSTICO DE MEMORIA FREERTOS ==========");
        Serial.printf("Heap Libre Global: %d bytes\n", xPortGetFreeHeapSize());

        if (hTaskJoystick != NULL) {
            Serial.printf("Stack Min. Joystick:  %d bytes libres\n", uxTaskGetStackHighWaterMark(hTaskJoystick));
        }
        if (hTaskGameLogic != NULL) {
            Serial.printf("Stack Min. Logica:    %d bytes libres\n", uxTaskGetStackHighWaterMark(hTaskGameLogic));
        }
        if (hTaskDisplay != NULL) {
            Serial.printf("Stack Min. Display:   %d bytes libres\n", uxTaskGetStackHighWaterMark(hTaskDisplay));
        }
        Serial.println("======================================================\n");

        vTaskDelay(pdMS_TO_TICKS(4000)); // Monitoreo cada 4 segundos
    }
}