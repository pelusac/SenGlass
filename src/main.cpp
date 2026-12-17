/**
 * @project SenGlasses
 * @file main.cpp
 * @authors Alberto J. Molina, Alejandro Gallardo
 * @brief Biological signal acquisition system based on the ESP32 platform
 * @details
 * SenGlasses is a wearable system designed for the acquisition of physiological signals, including photoplethysmography (PPG),
 * electrodermal activity (EDA), and skin temperature. 
 * 
 * The system integrates multiple sensors through an I2C communication bus and uses FreeRTOS tasks for concurrent data acquisition.
 * Acquired measurements are transferred wirelessly using UDP communication over a WIFI network.
*/
///solo un test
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

/**
 * Hardware adquisition parameters
*/

// I2C communication pins
#define SDA_PIN 21
#define SCL_PIN 22
//Maximum number of floating point  values in a data packet
#define MAX_BUFFER_SIZE 50

//Number of PPG samples stored before generating a data packet
#define PPG_BUFFER_SIZE 50

//EDA buffer
#define EDA_BUFFER_SIZE 20

/**
 * Sensors instances 
*/
// Instances of the sensors used for physiological signal acquisition

MAX30105 bioSensor;
MLX90632 tempSensor;
eda_max30009 sensorBioimpedancia(Wire);

/**
 * Sensor identification
*/
//Numerical identifier used to distinguish the different physiological signals within the transmitted data packets.
enum sensorType {
    SENSOR_PPG = 0,
    SENSOR_EDA = 1,
    SENSOR_ST =2
};

/**
 * Data packet definitions
*/
//Data structure used to organize sensor measurements before transfering.
//The packed attribute prevents compiler-generated padding, maintaining a fixed binary packed layout.
struct __attribute__((packed)) dataPacket {
    uint8_t sensorType;         //Sensor identifier (8 bits)
    uint16_t count;             //Packet counter (16 bits)
    float data[MAX_BUFFER_SIZE];//Measurement array ( 32-bit floating-point values)
};

/**
 * Global packet counters by each sensor.
*/
uint16_t count_ppg = 0;
uint16_t count_eda = 0;
uint16_t count_st = 0;

/**
 * Synchronization and data management
*/
// Mutex used to ensure exclusive access to shared I2C bus.
SemaphoreHandle_t i2cMutex;

//FreRTOS queue used to transfer acquired sensor data from taks to the UDP communication task.
QueueHandle_t queueSensor;

/**
 * Global variables for debugger
*/
volatile uint32_t greenRawGlobal = 0;
volatile float tempPielGlobal = 0.0;



/**
 * WiFi and UDP configuration
*/
//WiFi network, credentials and UDP destination configuration.
//These parameters must be adapted to the network environment.
const char *ssid = "smartChairEPS";          //  Cambiar por tu red
const char *password = "smartChairEPS";    //  Cambiar por tu contraseña

//Broadcast destination address for UDP.
const char *udpAddress = "255.255.255.255";  //  Cambiar por la IP de tu PC/Servidor
const int udpPort = 12345;                 // Puerto UDP
/* const char *ssid = "MiFibra-B9DE";          //  Cambiar por tu red
const char *password = "hrsYC9kR";    //  Cambiar por tu contraseña
const char *udpAddress = "255.255.255.255";  //  Cambiar por la IP de tu PC/Servidor
const int udpPort = 12345;                 // Puerto UDP */

//UDP communication instance.
WiFiUDP udp;




/**
 * @brief PPG acquisition task using the MAX30101 sensor.
 *
 * This task periodically retrieves green-channel PPG measurements
 * from the sensor FIFO. The I2C mutex is used to ensure exclusive
 * access to the shared communication bus.
 *
 * An exponential moving average (EMA) filter is applied to the
 * acquired measurements to obtain a smoothed PPG signal.
 *
 * Raw measurements are stored in a local buffer. Once the buffer
 * reaches its maximum capacity, a data packet is generated and
 * transferred to the shared FreeRTOS queue.
 *
 * Task execution period: 4 ms (250 Hz).
 *
 * @param pvParameters FreeRTOS task parameters (unused).
 */

void TaskMAX30101( void *pvParameters ){
    //vTaskSuspend(NULL);
    //Initialize the reference tick count for periodic task execution.
    TickType_t xLastWakeTime = xTaskGetTickCount();

    //Define the task execution period (4ms)(250Hz)
    const TickType_t xFrequency = pdMS_TO_TICKS(4); 

    //Buffer used to temporarily store PPG measurements.
    static float ppgBuffer[PPG_BUFFER_SIZE];
    static uint8_t ppgIndex = 0;

    //EMA filter state and smoothing coefficient.
    static float ppgFiltered = 0.0f;
    const float alpha = 0.2f; 

    for ( ;; ){
        
        //Maintain the periodic execution schedule
        if ((xTaskGetTickCount() - xLastWakeTime) > xFrequency) {
            xLastWakeTime = xTaskGetTickCount();
        }
        //Wait until the next scheduled execution time.
        vTaskDelayUntil(&xLastWakeTime, xFrequency);

        //Request exclusive access to the I2C bus.
        //The task waits for a maximun of 10ms.
        if (xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(10)) == pdTRUE) {

            //Check whether new measurement are available in the sensor FIFO.
            bioSensor.check();

            while (bioSensor.available()) {

                //Retrieve the latest green-channel PPG measurement.
                uint32_t greenVal = bioSensor.getFIFOGreen();

                //Update the global variable with the latest raw measurement.
                greenRawGlobal = greenVal;

                //Advance to the next FIFO sample.
                bioSensor.nextSample();

                //Apply an exponential moving average (EMA) filter.
                //The firs measurement initalizes the filter state.
                if( ppgFiltered == 0.0f ){
                     ppgFiltered = (float)greenVal; 
                } else {
                    ppgFiltered = (alpha * (float)greenVal) + ((1.0f - alpha) * ppgFiltered);
                }
                
                // Difplay filtered and raw PPG for debugging.
                Serial.print(">PPGFiltered:");
                Serial.println(ppgFiltered);
                Serial.print(">PPGRaw:");
                Serial.println(greenVal);

                //Update the PPG acquisition counter.
                count_ppg++;

                //Store the raw measurement in the local acquisition buffer.
                ppgBuffer[ppgIndex++] = (float)greenVal;

                //Generate a data packet when the vuffer is full
                if ( ppgIndex >= PPG_BUFFER_SIZE ){

                    dataPacket biosensorData;
                    biosensorData.sensorType = SENSOR_PPG;
                    biosensorData.count = count_ppg;

                    //Copy the buffered PPG measurements into the data packet.
                    memcpy(biosensorData.data, ppgBuffer, sizeof(ppgBuffer));

                    //Transfer the packet to the shared sensor data queue.
                    xQueueSend( queueSensor, &biosensorData, 0); 

                    //Reset the buffer index.
                    ppgIndex = 0;
                //Serial.println(greenRawGlobal);
                }
            }
            //Release the I2C bus.
            xSemaphoreGive(i2cMutex);
        }
    }
}

/**
 * @brief Skin temperature acquisition task using the MLX90632 sensor.
 *
 * This task periodically reads the infrared object temperature
 * measured by the MLX90632 sensor.
 *
 * Access to the shared I2C bus is protected by a mutex to prevent
 * simultaneous communication requests from different acquisition tasks.
 *
 * Each temperature measurement is stored in a data packet and
 * transferred to the shared FreeRTOS queue for UDP transmission.
 *
 * Task execution period: 200 ms (5 Hz).
 *
 * @param pvParameters FreeRTOS task parameters (unused).
 */

void TaskMLX90632(void *pvParameters) {

    // Suspend the task until explicitly resumed.
    vTaskSuspend(NULL);

    // Initialize the reference tick count for periodic execution.
    TickType_t xLastWakeTime = xTaskGetTickCount();

    // Define the task execution period (200 ms)(5Hz).
    const TickType_t xFrequency = pdMS_TO_TICKS(200); 

    for (;;) {

        // Adjust the reference time if the task execution is delayed.
        if ((xTaskGetTickCount() - xLastWakeTime) > xFrequency) {
            xLastWakeTime = xTaskGetTickCount();
        }
        // Wait until the next scheduled execution time.
        vTaskDelayUntil( &xLastWakeTime, xFrequency);

        // Request exclusive access to the I2C bus.
        if (xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            
           // Acquire the infrared object temperature measurement.
            tempPielGlobal = tempSensor.getObjectTemp();

            // Display the measured temperature for debugging.
            Serial.print(">TEMP:");
            Serial.println(tempPielGlobal);

            // Release the I2C bus after completing the measurement.
            xSemaphoreGive(i2cMutex);

            // Create a data packet containing the temperature measurement.
            dataPacket tempData;
            tempData.sensorType = SENSOR_ST;

            // Update the temperature acquisition counter.
            count_st++;
            tempData.count = count_st;

            // Store the temperature measurement in the first data field.
            tempData.data[0] = (float)tempPielGlobal;

            // Transfer the packet to the shared sensor data queue.
            xQueueSend( queueSensor, &tempData, 0); 
            // for debugging
            //Serial.printf("- TEMP objeto: %.2f °C | GREEN RAW: %u -\n", tempPielGlobal, greenRawGlobal);
        }
    }
}

/**
 * @brief EDA acquisition task using the MAX30009 sensor.
 *
 * This task periodically retrieves electrodermal activity (EDA)
 * measurements through the MAX30009 sensor interface.
 *
 * Sensor acquisition is performed only when the sensor reports
 * that it is running. The I2C mutex protects access to the shared
 * communication bus.
 *
 * Each acquired measurement is stored in a data packet and
 * transferred to the shared FreeRTOS queue.
 *
 * Task execution period: 20 ms (50 Hz).
 *
 * @param pvParameters FreeRTOS task parameters (unused).
 */

void TaskMAX30009 (void *pvParameters){

    // Suspend the task until explicitly resumed.
    vTaskSuspend(NULL);

    // Initialize the reference tick count for periodic execution.
    TickType_t xLastWakeTime = xTaskGetTickCount();

    // Define the task execution period (20 ms)(50Hz).
    const TickType_t xFrequency = pdMS_TO_TICKS(20); 

    // Variable used to store the acquired EDA measurement.
    float edaData = 0.0;
    for(;;){

        // Adjust the reference time if the task execution is delayed.
        if ((xTaskGetTickCount() - xLastWakeTime) > xFrequency) {
            xLastWakeTime = xTaskGetTickCount();
        }

        // Wait until the next scheduled execution time.
        vTaskDelayUntil( &xLastWakeTime, xFrequency); //20ms

        // Request exclusive access to the I2C bus.
        if (xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
            ////! QUITAR LA NEGACIón
            // Check whether the MAX30009 sensor is operating.
            if ( sensorBioimpedancia.isRunning()){

                // Create a data packet for the EDA measurement.
                dataPacket tempData;
                tempData.sensorType = SENSOR_EDA;

                // Update the EDA acquisition counter.
                count_eda++;
                tempData.count = count_eda;
                
                // Retrieve the latest EDA measurement.
                sensorBioimpedancia.readData( &edaData );

                // Store the acquired measurement in the data packet.
                tempData.data[0] = edaData;
                
                // Transfer the packet to the shared sensor data queue.
                xQueueSend( queueSensor, &tempData, 0); 
            }

            // Release the I2C bus after completing sensor operations.
            xSemaphoreGive( i2cMutex );
        }
    }
}

/**
 * @brief UDP communication task for wireless sensor data transmission.
 *
 * This task continuously monitors the shared FreeRTOS queue and
 * retrieves data packets generated by the sensor acquisition tasks.
 *
 * When a packet is received and a WiFi connection is available,
 * its binary representation is transmitted to the configured
 * UDP destination address and port.
 *
 * Queue reception uses an indefinite blocking wait, allowing the
 * task to remain inactive until new sensor data becomes available.
 *
 * @param pvParameters FreeRTOS task parameters (unused).
 */

void TaskUDP(void *pvParameters) {
    //vTaskSuspend(NULL);
    // Temporary structure used to receive sensor data packets.
    dataPacket dataSensor;
    for (;;) {
        
        // Wait indefinitely until a new data packet is available.
        if(xQueueReceive(queueSensor, &dataSensor, portMAX_DELAY) == pdTRUE){

            // Check whether the ESP32 is connected to the WiFi network.
            if (WiFi.status() == WL_CONNECTED) {
                //uint32_t samples = 1;
                //Serial.println("conectado a wifi");

                // Initialize a UDP packet addressed to the configured destination.
                udp.beginPacket(udpAddress, udpPort);


                /* if( dataSensor.sensorType == SENSOR_PPG ){
                    samples = PPG_BUFFER_SIZE;
                    udp.write((uint8_t*)&dataSensor, sizeof(dataSensor));
                } */

                // Transmit the complete binary data packet.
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
                
                // Finalize and send the UDP packet.
                udp.endPacket();
            }
        }
    }
}

/**
 * @brief Initializes the SenGlasses hardware and software components.
 *
 * This function performs the initial configuration of the ESP32
 * platform, including serial communication, the I2C bus, WiFi
 * connectivity, and the synchronization mechanisms required by
 * the FreeRTOS tasks.
 *
 * The three physiological sensors (MAX30101, MLX90632 and MAX30009)
 * are initialized and configured according to their respective
 * acquisition requirements.
 *
 * Finally, the FreeRTOS tasks responsible for sensor acquisition
 * and UDP communication are created and assigned to specific
 * processor cores and priority levels.
 */

void setup() {
    
    // Initialize serial communication for debugging and monitoring.
    Serial.begin(115200);

    // Initialize the I2C communication bus using the configured GPIO pins.
    Wire.begin(SDA_PIN, SCL_PIN);

    // Configure the I2C clock frequency to 400 kHz.
    Wire.setClock(400000); 

    /**
     * WiFi network initialization.
    */

    // Start the connection process using the configured network credentials.
    Serial.printf("\nConnecting to WiFi network: %s", ssid);
    WiFi.begin(ssid, password);
    
    // Wait for WiFi connection, with a maximum of 20 attempts.
    int reintentos = 0;
    while (WiFi.status() != WL_CONNECTED && reintentos < 20) {
        delay(500);
        Serial.print(".");
        reintentos++;
    }

    if (WiFi.status() == WL_CONNECTED) {

        // Display the ESP32 IP address after successful connection.
        Serial.printf("\n[OK] WiFi connected. ESP32 IP address: %s\n", WiFi.localIP().toString().c_str());
        
        // Initialize the UDP communication socket.
        udp.begin(udpPort); 
    } else {

        //Report a connection failure through the serial interface.
        Serial.println("\n[ERROR] Unable to connect to WiFi. Check SSID and password.");
    }

    /**
     * FreeRTOS synchronization and data queue initialization
    */

    // Create a mutex to control concurrent access to the I2C bus.
    i2cMutex = xSemaphoreCreateMutex();

    // Create a queue capable of storing up to 100 sensor data packets.
    queueSensor = xQueueCreate(100, sizeof(dataPacket));

    // Verify successful mutex creation.
    if (i2cMutex == NULL) {
        Serial.println("Error: Unable to create I2C mutex");
        while (1); 
    }
    /**
     * MAX30009 sensor initialization
    */

    // Initialize the MAX30009 sensor interface.
    sensorBioimpedancia.start();

    /* while(sensorBioimpedancia.isRunning()!=1)
    {
        Serial.println("[ERROR] No pudo iniciarse");
        Serial.println(sensorBioimpedancia.isRunning());
        sensorBioimpedancia.start();
    }
    Serial.println("[OK] Sensor bioimpedancia funcionando correctamente"); */
    
    /**
     * MAX30101 sensor initialization and configuration
    */

    //Initialize communication with the MAX30101 sensor using the I2C bus.
    if (!bioSensor.begin(Wire, I2C_SPEED_FAST)) {
        Serial.println("[ERROR] MAX30101 not detected at address 0x57");
    } else {
        Serial.println("[OK] MAX30101 detected at address 0x57");
        /**
         * 0x1F 6,2 mA 0x3F 12,6 mA 0x5F 19 mA 0x7F 25,4 mA 0x9F 31,8 mA 0xFF 50 mA aprox Led current values.
        */
        byte powerLevel = 0x1F;     // LED current configurationv (~6mA)
        byte sampleAverage = 4;     // Number of consecutive samples averaged by the sensor. Options: 1, 2, 4, 8, 16, 32
        byte ledMode = 3;           // Enable three-LED operating mode (Red, IR and Green).
        int sampleRate = 1000;      // Configure the sensor sampling rate.100 Hz (100 sample/sec) //Options: 50, 100, 200, 400, 800, 1000, 1600, 3200
        int pulseWidth = 215;       // Configure the LED pulse width and ADC resolution. Pulse width 411 us 18bits //Options: 69, 118, 215(17bits), 411 OJO con 411 us el tiempo entre pulsos es de 1107us más de 1ms
        int adcRange = 4096;        // Configure the analog-to-digital converter measurement range.: 2048, 4096, 8192, 16384
        
        // Apply the acquisition configuration to the MAX30101.
        bioSensor.setup(powerLevel, sampleAverage, ledMode, sampleRate, pulseWidth, adcRange);

        // Disable the Red and Infrared LED channels.
        bioSensor.setPulseAmplitudeRed(0);
        bioSensor.setPulseAmplitudeIR(0);

        // Configure the Green LED channel for PPG acquisition.
        bioSensor.setPulseAmplitudeGreen(0x1F);
    }

    /**
     * MLX90632 infrared temperature sensor initialization.
    */

    // Initialize the MLX90632 sensor using its I2C address (0x3B).
    MLX90632::status statusError;


    if (!tempSensor.begin(0x3B, Wire, statusError)) {
        Serial.println("[ERROR] not detected at address 0x3B");
    } else {
        Serial.println("[OK] MLX90632 detected at address 0x3B");
    }

    
    /**
     * FreeRTOS task creation and processor core assignment
    */

    // Create the MAX30101 PPG acquisition task.
    // Assigned to core 1 with priority level 4.
    xTaskCreatePinnedToCore(
        TaskMAX30101,     // Task function
        "TaskMAX30101",   // Task name
        4096,             // Stack size (bytes)
        NULL,             // Task parameters
        4,                // Task priority
        NULL,             // Task handle
        1                 // Processor core assignment
    );

    // Create the MLX90632 temperature acquisition task.
    // Assigned to core 1 with priority level 2.
    xTaskCreatePinnedToCore(
        TaskMLX90632,     // Task function
        "TaskMLX90632",   // Task name
        4096,             // Stack size (bytes)
        NULL,             // Task parameters
        2,                // Task priority
        NULL,             // Task handle
        1                 // Processor core assignment
    );

    // Create the MAX30009 EDA acquisition task.
    // Assigned to core 1 with priority level 3.
    xTaskCreatePinnedToCore(
        TaskMAX30009,     // Task function
        "TaskMAX30009",   // Task name
        4096,             // Stack size (bytes)
        NULL,             // Task parameters
        3,                // Task priority
        NULL,             // Task handle
        1                 // Processor core assignment
    );
   
    // Create the UDP communication task.
    // Assigned to core 0 with priority level 1.
    xTaskCreatePinnedToCore(
        TaskUDP,          // Task function
        "TaskUDP",        // Task name
        4096,             // Stack size (bytes)
        NULL,             // Task parameters
        1,                // Task priority
        NULL,             // Task handle
        0                 // Processor core assignment
    ); 

    // Indicate that the FreeRTOS task initialization sequence is complete.
    Serial.println("\n....FreeRTOS initialized successfully");
}

 
/**
 * @brief Main Arduino application loop.
 *
 * The main loop does not perform any active acquisition or data
 * processing operations. These activities are handled independently
 * by the FreeRTOS tasks created during system initialization.
 */
void loop() {
}