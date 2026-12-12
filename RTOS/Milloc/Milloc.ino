#if CONFIG_FREERTOS_UNICORE
  static const BaseType_t app_cpu = 0;
#else
  static const BaseType_t app_cpu = 1;
#endif

//TAREA

void testTask (void *parameter){
  while(1){
    int a = 1;
    int b[100];
    for (int i=0; i<100; i++){
      b[i] = a + 1;
    }
    Serial.println(b[0]);
    Serial.print("---------Stack---------"); // Para saber donde comienza
    Serial.println(uxTaskGetStackHighWaterMark(NULL));
    Serial.print("----------Heap---------"); // Para saber donde comienza
    Serial.println(xPortGetFreeHeapSize());
    int *ptr = (int*)pvPortMalloc(1024 * sizeof(int));
    // Condición para realizar alguna acción antes de que exista un desbordamiento
    if (ptr==NULL){
      Serial.println("Sin espacio en memoria");
      vPortFree(NULL);
    } else {
      for (int i=0; i<1024;i++){
        ptr[i]=3;
      }
    }
    Serial.print("Espacio libre despues de Malloc (bytes): ");
    Serial.println(xPortGetFreeHeapSize());
    vTaskDelay(100 / portTICK_PERIOD_MS);
  }
}

void setup() {
  Serial.begin(115200);
  vTaskDelay(100 / portTICK_PERIOD_MS);
  Serial.println();
  Serial.println("Memoria FreeRTOS");

  xTaskCreatePinnedToCore(testTask,
                          "Prueba tarea",
                          1500,
                          NULL,
                          1,
                          NULL,
                          app_cpu);
  vTaskDelete(NULL);
}

void loop() {
  // put your main code here, to run repeatedly:

}
