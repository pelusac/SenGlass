/********** 
  @ SenGlass (EDA)  
  @ Authors: Alberto J. Molina, Alejandro Gallardo

This file contains the class with the necesary methods to configure and 
use the MAX30009 for EDA in SenGlass

The MAX30009 transmitter is configured to generate a current sine wave of 100Hz (F_BIOZ),
on EL1 and EL4 pins, while the sampling rate for receiver of 50Hz (SR_BIOZ) on the
same pins (Bipolar configuration). These parameters can not be changed.

Recommended reading ranges from 20ms to 500ms. 


There are three main functions to operate with MAX30009

        uint8_t start(void);   //It serves to initialize and configure the registers 
        uint8_t readData(float *);  //It returns the measurement 
        uint8_t isRunning(void){return running;}; //After starting the device to verify if it is workin

As explained above, the EDA is sampling data at a rate of 50Hz (20ms). If we call the readData
functions every 200ms, the returned measurement is the average of the measures obtained 
during that interval (in the example, the average of the  previous 10 samples.) 

************/



#include <Arduino.h>


/*
Enlace a programa 
https://github.com/analogdevicesinc/MAX32655_MAX30009/blob/main/bioZ.c
*/

//Definición de constantes para la medida de la bioimpedancia
//
//  La ganancia GAIN SEsf figa en bioz_config_5, en los bits 1,0
//  Permite seleccionar entre los siguientes valores
//  0: 1V/V  1:2V/V  2:5V/V 3:10V/V
//
#define G  0
// Voltaje del generador DDS del bloque de TX
// Se configura en  BIOZ_VDRV_MAG, correspondiente a los bits [5,4] del
// registro bioz_config_3. Permite seleccionar entre los siguientes valores:
//  0: 50mV  1:100mV  2:250mV 3:500mV
//
#define Vpk 1
// Selección de la intensidad en modo corriente. 
//Si no se pone resistencia, ésta depende de la selección de 1 entre 4 resistencias
//internas que se configuran en IOZ_IDRV_MAG, correspondiente a los biits 3,2
//del registro bioz_config_3.
// 
//  0: 552.5k (Vdrv reduced by 4)  1:110.5k  2:5.525k 3:276,26
#define Idrv 1

/*  La configuración mejor es para Idrv=1 y V=1. que permite, según los valores que
se muestran a continuación, el rango máximo de impedancias permitidas. 

I = 1 V = 0  452.49nA  50.0mV  2.21 M\Omega  0.4525 uS 
      V = 1  904.98nA  100.0mV 1.10 M\Omega  0.9050 uS
      V = 2  2.262uA   250.0mV 442.08 k\Omega 2.262  uS
      V = 3  4.525uA   500.0mV 221.00 k\Omega 4.525  uS
*/



// Definición de pines I2C para ESP32 (los valores por defecto son SDA=21, SCL=22)
#define I2C_SDA 21
#define I2C_SCL 22

// Dirección I2C del dispositivo esclavo objetivo )
#define MAX30009_ADDR 0x68







// MAX30009
constexpr uint8_t ADC_BITS = 20;
constexpr int32_t ADC_SIGN = 1L << (ADC_BITS - 1);
constexpr int32_t ADC_RANGE = 1L << ADC_BITS;


class  eda_max30009
{

    TwoWire& _Wire;  // Reference to the shared  I2C bus

    uint8_t running;  //This variable is set to 1 when MAX30009 is operating correctly
    float gain,scale; //Gain and scale needed to obtain the impedance

    uint8_t g = G;    
    uint8_t V = Vpk;
    uint8_t I = Idrv;
    

    //Methods
    uint8_t readRegister8(uint8_t i2cAddress, uint8_t reg,uint8_t *value);
    uint8_t writeRegister8(uint8_t i2cAddress, uint8_t reg, uint8_t value);
    uint8_t readBurst(uint8_t i2cAddress, uint8_t startReg, uint8_t *buffer, size_t len);
    uint8_t bootup(void);  //To reset and bootup the max30009
    uint8_t configuraMAX30009(void);  //Configuation function
    void calcula_escala_ganancia(void);  //Get the gain and scale values 
    float convert_MAX30009_data(uint32_t rawI, uint32_t rawQ);  //convert raw data into impedance
    int32_t decode20(uint32_t raw);  //Decode raw datao to a int32

    public:

        eda_max30009(TwoWire&);  //Constructor. It assigns the I2C object.
        uint8_t start(void);    //Starts MAX30009. After data running should be at 1.
        uint8_t readData(float *);  //Returns averaged data during the reading interval
        uint8_t isRunning(void){return running;}; 
        float getScale(void){return scale;};
        float getGain(void){return gain;};

};



