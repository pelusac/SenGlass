/**
 * @project SenGlasses
 * @file main.cpp
 * @authors Alberto J. Molina, Alejandro Gallardo
 * @brief Biological signal acquisition system based on the ESP32 platform
 * SenGlasses is a wearable system designed for the acquisition of physiological signals, including photoplethysmography (PPG),
 * electrodermal activity (EDA), and skin temperature. 
 * 
 * The system integrates multiple sensors through an I2C communication bus and uses FreeRTOS tasks for concurrent data acquisition.
 * Acquired measurements are transferred wirelessly using UDP communication over a WIFI network.
*/

/**
 * Libraries
*/
// Arduino framework and hardware communications interfaces

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WiFiUdp.h>

// FreRTOS libraries for task management and synchronization

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

// Sensors libraries

#include "eda_max30009.hpp"
#include "MAX30105.h"
#include "SparkFun_MLX90632_Arduino_Library.h"


#define SDA_PIN 21
#define SCL_PIN 22
#define MAX_BUFFER_SIZE 50
#define PPG_BUFFER_SIZE 50
#define EDA_BUFFER_SIZE 20

//Instancias a las clases de los sensores
MAX30105 bioSensor;
MLX90632 tempSensor;
eda_max30009 sensorBioimpedancia(Wire);

//nomenclatura sensores index
enum sensorType {
    SENSOR_PPG = 0,
    SENSOR_EDA = 1,
    SENSOR_ST =2
};

//structura para los datos
//Dato = estructura con identificador contador y dato
struct __attribute__((packed)) dataPacket {
    uint8_t sensorType; //8 bits
    uint16_t count;     //16 bits
    float data[MAX_BUFFER_SIZE];         //32 bits 7bytes en total ahora no lo sé
};

//contadores paquetes
uint16_t count_ppg = 0;
uint16_t count_eda = 0;
uint16_t count_st = 0;


// Objeto Mutex para proteger el bus I2C-Recomendado IA
SemaphoreHandle_t i2cMutex;

//Objeto para la cola de datos de los sensores
QueueHandle_t queueSensor;


volatile uint32_t greenRawGlobal = 0;
volatile float tempPielGlobal = 0.0;



// Configuración de red WiFi y destino UDP
const char *ssid = "smartChairEPS";          //  Cambiar por tu red
const char *password = "smartChairEPS";    //  Cambiar por tu contraseña
const char *udpAddress = "255.255.255.255";  //  Cambiar por la IP de tu PC/Servidor
const int udpPort = 12345;                 // Puerto UDP
/* const char *ssid = "MiFibra-B9DE";          //  Cambiar por tu red
const char *password = "hrsYC9kR";    //  Cambiar por tu contraseña
const char *udpAddress = "255.255.255.255";  //  Cambiar por la IP de tu PC/Servidor
const int udpPort = 12345;                 // Puerto UDP */


WiFiUDP udp;




/**
 * TASK 1 Lectura MAX30101 Núcleo 1 250Hz
*/
void TaskMAX30101( void *pvParameters ){
    //vTaskSuspend(NULL);
    TickType_t xLastWakeTime = xTaskGetTickCount();
    const TickType_t xFrequency = pdMS_TO_TICKS(4); // 250 Hz (4 ms)
    static float ppgBuffer[PPG_BUFFER_SIZE];
    static uint8_t ppgIndex = 0;
    //Variable filtro EMA
    static float ppgFiltered = 0.0f;
    const float alpha = 0.2f; 
    for ( ;; ){
         
        if ((xTaskGetTickCount() - xLastWakeTime) > xFrequency) {
            xLastWakeTime = xTaskGetTickCount();
        }
        //Sustituimos vTaskDelay por un retardo preciso de 4ms-250Hz
        vTaskDelayUntil(&xLastWakeTime, xFrequency);
        //Solicita control del bus I2C. Espera máximo 10 ms si está trabajando
        if (xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
            bioSensor.check();
            while (bioSensor.available()) {
                uint32_t greenVal = bioSensor.getFIFOGreen();
                greenRawGlobal = greenVal;
                bioSensor.nextSample();

                //FILTRO EMA CHATGPT
                if( ppgFiltered == 0.0f ){
                     ppgFiltered = (float)greenVal; // Inicialización en la primera muestra
                } else {
                    ppgFiltered = (alpha * (float)greenVal) + ((1.0f - alpha) * ppgFiltered);
                }
                
                Serial.print(">PPGFiltered:");
                Serial.println(ppgFiltered);
                Serial.print(">PPGRaw:");
                Serial.println(greenVal);

                count_ppg++;
                ppgBuffer[ppgIndex++] = (float)greenVal;
                if ( ppgIndex >= PPG_BUFFER_SIZE ){
                    dataPacket biosensorData;
                    biosensorData.sensorType = SENSOR_PPG;
                    biosensorData.count = count_ppg;
                    memcpy(biosensorData.data, ppgBuffer, sizeof(ppgBuffer));
                    xQueueSend( queueSensor, &biosensorData, 0); 
                    ppgIndex = 0;
                //Serial.println(greenRawGlobal);
                }
            }
            //  liberamos el i2c
            xSemaphoreGive(i2cMutex);
        }
        // 3. Pausa breve (4 ms ~250Hz) para ceder tiempo al planificador de FreeRTOS---Recomendado IA--es correcto pausar una tarea sn bloquear el procesador
        //vTaskDelay(pdMS_TO_TICKS(4));
       
    }
}

/**
 * TASK 2 Lectura MLX90632
*/
void TaskMLX90632(void *pvParameters) {
    vTaskSuspend(NULL);
    TickType_t xLastWakeTime = xTaskGetTickCount();
    const TickType_t xFrequency = pdMS_TO_TICKS(200); // 5 Hz (200 ms)
    for (;;) {
        //Si la tarea se atrasa se resetea el tiempo  CHATGPT
        if ((xTaskGetTickCount() - xLastWakeTime) > xFrequency) {
            xLastWakeTime = xTaskGetTickCount();
        }
         //Ejecución precisa a 5Hz 200ms
        vTaskDelayUntil( &xLastWakeTime, xFrequency);
        // solicita el uso del I2c si se está procesando algo, como la fifo del max30101 espera sin bloqueos 100ms
        if (xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            
            // Leemos la temperatura del objeto/piel
            tempPielGlobal = tempSensor.getObjectTemp();
            Serial.print(">TEMP:");
            Serial.println(tempPielGlobal);
            // Liberamos el bus I2C 
            xSemaphoreGive(i2cMutex);
            dataPacket tempData;
            tempData.sensorType = SENSOR_ST;
            count_st++;
            tempData.count = count_st;
            tempData.data[0] = (float)tempPielGlobal;
            xQueueSend( queueSensor, &tempData, 0); 
            // Mostramos por la consola debug
            //Serial.printf("- TEMP objeto: %.2f °C | GREEN RAW: %u -\n", tempPielGlobal, greenRawGlobal);
        }
        //  Espera no bloqueante 1 segundo entre lecturas de temperatura
        //vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

/**
 * TASK 3 Lectura MAX30009 Prueba
 */
void TaskMAX30009 (void *pvParameters){
    vTaskSuspend(NULL);
    TickType_t xLastWakeTime = xTaskGetTickCount();
    const TickType_t xFrequency = pdMS_TO_TICKS(20); // 50 Hz (20 ms)
    float edaData = 0.0;
    for(;;){
        if ((xTaskGetTickCount() - xLastWakeTime) > xFrequency) {
            xLastWakeTime = xTaskGetTickCount();
        }
        vTaskDelayUntil( &xLastWakeTime, xFrequency); //20ms
        if (xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
            ////! QUITAR LA NEGACIón
            if ( sensorBioimpedancia.isRunning()){
                dataPacket tempData;
                tempData.sensorType = SENSOR_EDA;
                count_eda++;
                tempData.count = count_eda;
                //tempData.data[0] = random();
                sensorBioimpedancia.readData( &edaData );
                tempData.data[0] = edaData;
                //Serial.println(edaData);
                xQueueSend( queueSensor, &tempData, 0); 
            }
            xSemaphoreGive( i2cMutex );
        }
    }
}

/**
 * TASK 4 Gestión UDP
*/
void TaskUDP(void *pvParameters) {
    //vTaskSuspend(NULL);
    dataPacket dataSensor;
    for (;;) {
        //vTaskDelay(pdMS_TO_TICKS(250)); // Enviar cada 500 ms no bloqueante
        if(xQueueReceive(queueSensor, &dataSensor, portMAX_DELAY) == pdTRUE){
            if (WiFi.status() == WL_CONNECTED) {
                //uint32_t samples = 1;
                //Serial.println("conectado a wifi");
                udp.beginPacket(udpAddress, udpPort);
                /* if( dataSensor.sensorType == SENSOR_PPG ){
                    samples = PPG_BUFFER_SIZE;
                    udp.write((uint8_t*)&dataSensor, sizeof(dataSensor));
                } */
                udp.write((uint8_t*)&dataSensor, sizeof(dataSensor));
                //para debugger
                /* uint16_t tempMillis = millis();
                Serial.println( tempMillis); */
                //udp.printf("%u,%u,", dataSensor.sensorType, dataSensor.count);
                
                /* for( uint32_t i = 0; i < samples; i++ ){
                    udp.printf("%.2f",  dataSensor.data[i]);
                }
                 udp.printf("\n"); */
                //Serial.printf("%u,%u,%.2f\n", dataSensor.sensorType, dataSensor.count, dataSensor.data[0]);
                
                udp.endPacket();
            }
        }
    }
}

void setup() {
    Serial.begin(115200);
    Wire.begin(SDA_PIN, SCL_PIN);
    Wire.setClock(400000); 

    Serial.printf("\nConectando a la red WiFi: %s", ssid);
    WiFi.begin(ssid, password);
    
    int reintentos = 0;
    while (WiFi.status() != WL_CONNECTED && reintentos < 20) {
        delay(500);
        Serial.print(".");
        reintentos++;
    }

    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("\n[OK] WiFi Conectado. IP del ESP32: %s\n", WiFi.localIP().toString().c_str());
        
        // Iniciamos el socket UDP
        udp.begin(udpPort); 
    } else {
        Serial.println("\n[ERROR] No se pudo conectar al WiFi. Revisa el SSID/Password.");
    }

    // 2. Creamos el Semáforo Mutex para el bus I2C
    i2cMutex = xSemaphoreCreateMutex();
    queueSensor = xQueueCreate(100, sizeof(dataPacket));

    if (i2cMutex == NULL) {
        Serial.println("Error: No se pudo crear el Mutex I2C");
        while (1); // Detenemos la ejecución si falla la memoria---COPIADO DE IA
    }

    sensorBioimpedancia.start();
    /* while(sensorBioimpedancia.isRunning()!=1)
    {
        Serial.println("[ERROR] No pudo iniciarse");
        Serial.println(sensorBioimpedancia.isRunning());
        sensorBioimpedancia.start();
    }
    Serial.println("[OK] Sensor bioimpedancia funcionando correctamente"); */
    
    if (!bioSensor.begin(Wire, I2C_SPEED_FAST)) {
        Serial.println("[ERROR] MAX30101 no detectado en 0x57");
    } else {
        Serial.println("[OK] MAX30101 detectado en 0x57");
        /**
         * 0x1F 6,2 mA 0x3F 12,6 mA 0x5F 19 mA 0x7F 25,4 mA 0x9F 31,8 mA 0xFF 50 mA aprox.
        */
        byte powerLevel = 0x1F;   // Potencia de LED (~6mA)
        byte sampleAverage = 4;   // Promedia 4 muestras para suavizar la onda Options: 1, 2, 4, 8, 16, 32
        byte ledMode = 3;          // Modo 3 LEDs (Rojo e Infrarrojo y verde)
        int sampleRate = 1000;      // 100 Hz (100 muestras/seg) //Options: 50, 100, 200, 400, 800, 1000, 1600, 3200
        int pulseWidth = 215;      // Ancho de pulso de 411 us 18bits //Options: 69, 118, 215(17bits), 411 OJO con 411 us el tiempo entre pulsos es de 1107us más de 1ms
        int adcRange = 4096;       // Rango ADC Options: 2048, 4096, 8192, 16384
        
        bioSensor.setup(powerLevel, sampleAverage, ledMode, sampleRate, pulseWidth, adcRange);
        bioSensor.setPulseAmplitudeRed(0);
        bioSensor.setPulseAmplitudeIR(0);
        bioSensor.setPulseAmplitudeGreen(0x1F);
        
    }

    // 3. Inicialización del MLX90632 (Temperatura Infrarroja) en 0x3B
    MLX90632::status statusError;
    if (!tempSensor.begin(0x3B, Wire, statusError)) {
        Serial.println("[ERROR] MLX90632 no detectado en 0x3B");
    } else {
        Serial.println("[OK] MLX90632 detectado en 0x3B");
    }

    // Tarea MAX30101 -> Núcleo 0 (Prioridad 2, mayor prioridad para no perder muestras)
    xTaskCreatePinnedToCore(
        TaskMAX30101,     // Función de la tarea
        "TaskMAX30101",   // Nombre descriptivo
        4096,             // Tamaño de la pila (Stack size en bytes)
        NULL,             // Parámetros de entrada
        4,                // Prioridad (4 = Alta)
        NULL,             // Manejador de la tarea
        1                 // Núcleo 1
    );

    // Tarea MLX90632 -> Núcleo 1 (Prioridad 1)
    xTaskCreatePinnedToCore(
        TaskMLX90632,     // Función de la tarea
        "TaskMLX90632",   // Nombre descriptivo
        4096,             // Tamaño de la pila
        NULL,             // Parámetros de entrada
        2,                // Prioridad (1 = Normal)
        NULL,             // Manejador de la tarea
        1                 // Núcleo 1
    );

    // Tarea MLX90632 -> Núcleo 1 (Prioridad 1)
    xTaskCreatePinnedToCore(
        TaskMAX30009,     // Función de la tarea
        "TaskMAX30009",   // Nombre descriptivo
        4096,             // Tamaño de la pila
        NULL,             // Parámetros de entrada
        3,                // Prioridad (1 = Normal)
        NULL,             // Manejador de la tarea
        1                 // Núcleo 1
    );
   
    //Tarea UDP 
    xTaskCreatePinnedToCore(
        TaskUDP,      
        "TaskUDP",      
        4096, 
        NULL, 
        1, 
        NULL, 
        0
    ); 

    Serial.println("\n....FreRTOS iniciado bien");
}

 

void loop() {
    //vTaskDelay(pdMS_TO_TICKS(1000));
    /* static unsigned long lastTime = 0;
    unsigned long currentTime = millis();
    static uint32_t averagePPG;
    static uint8_t count;
    if (currentTime - lastTime >= 4)
    {
        //averagePPG = greenRawGlobal;
        averagePPG += greenRawGlobal;
        count++;
        lastTime = currentTime;
        if (count >= 15 ){
            averagePPG = averagePPG / count;
            Serial.print(">PPG:");
            Serial.println(averagePPG);
            averagePPG = 0;
            count = 0;
        }
    } */
}