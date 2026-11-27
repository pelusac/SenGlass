/********** 
  @ SenGlass (EDA)  
  @ Authors: Alberto J. Molina, Alejandro Gallardo

This file contains the class with the necesary methods to configure and 
use the MAX30009 for EDA in SenGlass

The MAX30009 transmitter is configured to generate a current sine wave of 100Hz (F_BIOZ),
on EL1 and EL4 pins, while the sampling rate for receiver of 50Hz (SR_BIOZ) on the
same pins (Bipolar configuration). These parameters can not be changed. 

Recommended reading ranges from 20ms to 500ms. 


************/


#include <Arduino.h>
#include <Wire.h>
#include "max30009.h"
#include <math.h>
#include "eda_max30009.hpp"


eda_max30009::eda_max30009(TwoWire& wirePort = Wire) : _Wire(wirePort)
{
    //running=start();
};

uint8_t eda_max30009::start(void)
{
    calcula_escala_ganancia();  //Sets gain and scale
    if(bootup())  
        running=configuraMAX30009();
    return running;
};

uint8_t eda_max30009::bootup(void)    
{
    //SoftReset
    uint8_t data;
    delay(500);

    if( writeRegister8(MAX30009_ADDR,PLL_CONFIGURATION_1_REGISTER,0) )
        return 0;  //Reset PLL_EN
    if( writeRegister8(MAX30009_ADDR,BIOZ_CONFIGURATION_1_REGISTER,0) )
        return 0;  ; //Reset BG_EN, Q_EN, I_EN
    if( writeRegister8(MAX30009_ADDR,PLL_CONFIGURATION_1_REGISTER,1<<PLL_EN_SHIFT) )
        return 0;  //Reset PLL_EN
    do
    {
       readRegister8(MAX30009_ADDR,STATUS_1_REGISTER,&data);
    } while ( (data & FREQ_LOCK_EN_MASK)==0);  //Wait until PLL is locked
    
    return 1;
};



uint8_t eda_max30009::configuraMAX30009(void)
{
    //Thiese functions allows configuring MAX30009 for EDA measurements
    //at a SR of 50Hz and a generation frequenzy of 100Hz
    uint8_t error,data;
    //To begin with, the PLL must be enabled by setting the PLL_EN, bit 0
    //in registrer PLL_CONFIGURATION_1_REGISTER (0X17). This register also
    //contains bits to configure SR_BIOZ and F_BIOZ. Namely, MDIV, NDIV and 
    //KDIV. Since the number of bits of MDIV is too long to be stored in just
    //one register, the PLL_CONFIGURATION_2_REGISTER stores their LS bits.
    
    // PLL_CLK must be in the range of [14Mhz, 28Mhz], and the PLL uses a reference
    // clock that can be external, or internal (32KHz, 32768Hz). PLL_CONFIGURATION_4_REGISTER
    // allows selection the internal reference to 32768Hz

    uint8_t pll_reg4=0,pll_reg3=0;
    





    //Clock selection
    pll_reg4 = (1 << CLK_FREQ_SEL_SHIFT)  | //Selects 32768Hz
                (0 << REF_CLK_SEL_SHIFT)  | //Internal clock
                (0 <<CLK_FINE_TUNE_SHIFT);  //Clk tune sets to 0
    error= writeRegister8(MAX30009_ADDR,PLL_CONFIGURATION_4_REGISTER,pll_reg4);
    if(error) {return 0;}
 
    
    pll_reg3 = 1<<PLL_LOCK_WNDW_SHIFT;
    error=writeRegister8(MAX30009_ADDR,PLL_CONFIGURATION_3_REGISTER,pll_reg3);
    if(error) return 0;



    uint16_t mdiv = 799;

    //The PLL_CLK = 32768 * 800 = 26214400Hz, which means that MDIV must be 799
    //The SR_BIOZ depends on PLL_CLK, NDIV, and BIOZ_ADC_OSR
    // SR_BIOZ = PLL_CLK/(NDIV*BIOZ_ADC_OSR)
    // For NDIV = 1024 and BIOZ_ADC_OSR =  512, SR_BIOZ = 50Hz
    // NDIV is in PLL_CONFIGURATION_1_REGISTER and BIOZ_ADC_OSR in  BIOZ_CONFIGURATION_1_REGISTER
    // By setting PLL_CONFIGURATION_1_REGISTER[5], the NDIV is configured as 1024, 0 otherwise.
    // By writting 6 in BIOZ_CONFIGURATION_1_REGISTER[5:3], the divisor is set to 512 

    //The F_BIOZ depends on PLL_CLK, KDIV, and BIOZ_DAC_OSR
    //F_BIOZ = PLL_CLK/(KDIV*BIOZ_DAC_OSR) = 100Hz
    //K_DIV is in PLL_CONFIGURATION_1_REGISTER and BIOZ_DAC_OSR in BIOZ_CONFIGURATION_1_REGISTER
    //By writting 10 in KDIV, the PLL_CLK is divided by 1024
    //By writting 3 in BIOZ_ADC_OSR, the divisor is configured to 256

    //Important: The relation between F_BIOZ y SR_BIOZ must be 0.5 or an integer

    uint8_t pll_reg1=0, pll_reg2=0, bioz_config_reg1=0;


    pll_reg1 = 0;
    error = writeRegister8(MAX30009_ADDR,PLL_CONFIGURATION_1_REGISTER,pll_reg1);
    if(error) return 4;
    delay(100);
    bioz_config_reg1 =  (6<< BIOZ_ADC_OSR_SHIFT)  //DAC_OSR = 256
          | (3<<BIOZ_DAC_OSR_SHIFT)   //ADC_OSR = 512
          | (1 <<BIOZ_BG_EN_SHIFT);   //Bandgap Enabled
    error=writeRegister8(MAX30009_ADDR,BIOZ_CONFIGURATION_1_REGISTER,bioz_config_reg1);
    if(error) return 0;
    error=readRegister8(MAX30009_ADDR,STATUS_1_REGISTER,&data);  //??
    if(error) return 0;


    pll_reg1 =  (1<<PLL_EN_SHIFT) |   //Enable PLL
                ((mdiv>>8) << MDIV_MSB_SHIFT) |  //Sets high MDiv bits
                 (1<<NDIV_SHIFT)  |  //Sets Ndiv to 1024
                 (10<<KDIV_SHIFT); //Sets Kdiv to 1024
    pll_reg2 = (mdiv&0x00ff);   //Mdiv=799 so M = 800
 


    error= writeRegister8(MAX30009_ADDR,PLL_CONFIGURATION_2_REGISTER,pll_reg2);
    if(error) return 0;

    error= writeRegister8(MAX30009_ADDR,PLL_CONFIGURATION_1_REGISTER,pll_reg1);
    if(error) return 0;
    delay(400);
 
    // The bandgap, and  I, Q measurements must be enabled

    bioz_config_reg1 =  (6<< BIOZ_ADC_OSR_SHIFT) | 
                        (3<<BIOZ_DAC_OSR_SHIFT)| 
                        (1<<BIOZ_BG_EN_SHIFT)|
                        (1<<BIOZ_I_EN_SHIFT)|
                        (1<<BIOZ_Q_EN_SHIFT);
    //bioz_config_reg1 =  (6<< BIOZ_ADC_OSR_SHIFT) | (3<<BIOZ_DAC_OSR_SHIFT);
    
    error= writeRegister8(MAX30009_ADDR,BIOZ_CONFIGURATION_1_REGISTER,bioz_config_reg1);
    if(error) return 0;

    uint8_t fifo_conf1=0,fifo_conf2=0;  

    fifo_conf1 = 256- 246;  //Number of samples to be stored before asserting the A_FIFO
                            //Every 10 samples (5 I + 5Q) the FIFO must be read
    fifo_conf2 =(0<<FIFO_MARK_SHIFT) | //Introduce Mark
                (1<<FLUSH_FIFO_SHIFT) |  //Empty the FIFO
                (0<<A_FULL_TYPE_SHIFT) | 
                (1<<FIFO_STAT_CLR_SHIFT) | //Makes flag gets emptied by fifo read or status reg read
                (1<<FIFO_RO_SHIFT);    //Flush FIFO, Reset A_full bit in stat_clr_shift by reading SR1 or reading FIFO data register, roll over FIFO
    error=writeRegister8(MAX30009_ADDR, FIFO_CONFIGURATION_1_REGISTER,fifo_conf1);
    if(error) return 0;
    error=writeRegister8(MAX30009_ADDR, FIFO_CONFIGURATION_2_REGISTER,fifo_conf2);
    if(error) return 0;


    //BioZ transmitter configuration
    uint8_t bioz_conf3=0, bioz_conf6=0;

    bioz_conf3 = 0x18; //Current drive, DDS 20mVpk, R=5.5k, No ext-R  DEBE SER 0X08
    bioz_conf6 = 0x45; //No ext-C (esto hay que habilitarlo en la aplicación final)
                       //AMP_RGE &_Bw (medium-low)
                       //BIOZ_DC_RESTORE (for fast recovery from lead-off detection)

    bioz_conf3= (0<<BIOZ_EXT_RES_SHIFT) |  //No external resistor
                (0<<LOFF_RAPID_SHIFT) | // Lead off condition after 128ms
                (Vpk<<BIOZ_VDRV_MAG_SHIFT) | //50mVpk, 100mVpk, 250mVpk, 500mV
                (Idrv<<BIOZ_IDRV_RGE_SHIFT) | //552K, 110.5k, 5.525k, 276 ohmios
                (0<<BIOZ_DRV_MODE_SHIFT); //0:Current, 1:Voltage, 2:H-bridge, 3:Standby
    
    bioz_conf6= (0<<BIOZ_EXT_CAP_SHIFT) | //No external capacitor (habilitar en la aplicación final)
                (1<<BIOZ_DC_RESTORE_SHIFT)| //0:Normal, 1:Restore siwtch closed. 10M feedback. Mantiene DC incluso en lead off condition
                (0<<BIOZ_DRV_RESET_SHIFT)| //0:Normal, 1:DAC disabled & reset switch closed
                (0<<BIOZ_DAC_RESET_SHIFT)| //0:Normal, 1:DDS out sets to 0
                (1<<BIOZ_AMP_RGE_SHIFT)| //0:low, 1:medium-low, 2:medium-high, 3:high
                (1<<BIOZ_AMP_BW_SHIFT); //0:low, 1:medium-low, 2:medium-high, 3:high

    error=writeRegister8(MAX30009_ADDR, BIOZ_CONFIGURATION_3_REGISTER ,bioz_conf3);
    if(error) return 0;

    error=writeRegister8(MAX30009_ADDR, BIOZ_CONFIGURATION_6_REGISTER ,bioz_conf6);
    if(error) return 0;


    //BioZ receiver configuration
    uint8_t bioz_conf5=0, bioz_conf2=0,bioz_conf7=0;

    /*    bioz_conf5 = 0xF0; //Bypass HPF
                        //BioZGain = 1v/v
                        //high power mode (low noise)
                        //Enable bioz demodulador clocki
  */  bioz_conf5 = (G<< BIOZ_GAIN_SHIFT) | //0:1V/V, 1:2V/V, 2:5V/V, 3: 10 Gain
                 (15<< BIOZ_AHPF_SHIFT) | // Disable input HP filter
                 (0<< BIOZ_INA_MODE_SHIFT) | //0:High power mode (low noise) 1:Low power mode
                 (0<< BIOZ_DM_DIS_SHIFT); //0: Enable dem. clock (permite medida directa) 1:Disabled

   /* bioz_conf2 = 0x3c;  //Bypass DHPF
                        //Low-pass filter fc = 0.25 x SR_BIOZ
                        //Threshold compare to Z
                        //Disable lead-off comparison*/
    bioz_conf2 = (0 << BIOZ_DHPF_SHIFT) | //0:Bypass, 1:0.00025*SR, 2 O 3: 0.002xSR
                 (3 << BIOZ_DLPF_SHIFT) | //0:Bypass, 1:0.0005*SR, 2: 0.02*SR, 3: 0.08*SR, 4-7:0.25*SR  
                 (0 << EN_BIOZ_THRESH_SHIFT) | //0:Disable, 1:Enable lead off comparison
                 (2 << BIOZ_CMP_SHIFT); // 0: I, 1:Q, 2:Z, 3:do not use

    //bioz_conf7 = 0x0;
    bioz_conf7 = (0<<BIOZ_STBYON_SHIFT) | // 0: Disable Rx if Tx is in stdby, 1:Enable Rx although Tx is in stdby
                 (0<<BIOZ_Q_CLK_PHASE_SHIFT) | //0:Normal (the Q channel is in quadrature), 1: (the Q channels uses I clock)
                 (0<<BIOZ_I_CLK_PHASE_SHIFT) | //0: Normal
                 (0<<BIOZ_INA_CHOP_EN_SHIFT) | //0: Disabled 1:Bioz_adc_clk/2 enabled
                 (0<<BIOZ_CH_FSEL_SHIFT) ; //0: Fchop = Bioz_CLK/8, 1: Fchop = Bioz_clk/4 
    error=writeRegister8(MAX30009_ADDR,BIOZ_CONFIGURATION_5_REGISTER,bioz_conf5);
    if(error) return 0;
    error=writeRegister8(MAX30009_ADDR,BIOZ_CONFIGURATION_2_REGISTER,bioz_conf2);
    if(error) return 0;
    error=writeRegister8(MAX30009_ADDR,BIOZ_CONFIGURATION_7_REGISTER,bioz_conf7);
    if(error) return 0;
  
    // BIOZ_MUX configuration
    uint8_t lead_bias=0, bioz_mux1=0,bioz_mux2=0,bioz_mux3=0;

    lead_bias = (1 <<RBIAS_VALUE_SHIFT) |  //100M ohms 
                (1<<EN_RBIAS_BIP_SHIFT) |  //Enable BIP shift
                (1<<EN_RBIAS_BIN_SHIFT);   //Enable BIN shift
    error=writeRegister8(MAX30009_ADDR,LEAD_BIAS_CONFIGURATION_1_REGISTER,lead_bias);
    if(error) return 0;

    bioz_mux1 = (1<<MUX_EN_SHIFT);  //Elx pins connected

    error=writeRegister8(MAX30009_ADDR,BIOZ_MUX_CONFIGURATION_1_REGISTER,bioz_mux1); //Habilita mux e inhabilita modo calibración
    if(error) return 0;
    bioz_mux2 = (3 << BMUX_GSR_RSEL_SHIFT) |  // 101k for test (options 25.7k, 101k, 505k and 1M)
                (0 << GSR_LOAD_EN_SHIFT) |   //Enable test loads for GSR
                (0 << EN_EXT_INLOAD_SHIFT)|  //Disable external guard 
                (1 << EN_INT_INLOAD_SHIFT);  //Enable compensating input capacitive loading
    error=writeRegister8(MAX30009_ADDR,BIOZ_MUX_CONFIGURATION_2_REGISTER,bioz_mux2);   
    if(error) return 0;
    bioz_mux3 = (0 << BIP_ASSIGN_SHIFT) | //0:EL1,EL2A,EL2B,-
                (0 << BIN_ASSIGN_SHIFT) | //0:EL4,EL3A,EL3B,-
                (0 << DRVP_ASSIGN_SHIFT) | //Depends on DRV_MODE 0:EL1,EL2A,EL2B,-
                (0 << DRVN_ASSIGN_SHIFT); //Depends on DRV_MODE 0:EL4,EL3A,EL3B,-  
    error=writeRegister8(MAX30009_ADDR,BIOZ_MUX_CONFIGURATION_3_REGISTER,bioz_mux3);
    if(error) return 0;

    //Leads-off detection is not used in this project right now

    //To test the use of the BIOZ
    uint8_t load_test=0;


    /*Interrupt Enable */
    //By default INT pin is configured as open-drain
    uint8_t int_en_reg_1=0;
    int_en_reg_1 = (1 << A_FULL_EN_SHIFT);
    error=writeRegister8(MAX30009_ADDR,INTERRUPT_ENABLE_1_REGISTER,int_en_reg_1);
    if(error) return 0;


    return 1;
}

int32_t eda_max30009::decode20(uint32_t raw)
{
    raw &= 0x000FFFFF;  // Maintain 20 bits

    if (raw & ADC_SIGN) {
        return (int32_t)(raw - ADC_RANGE);
    }
    return (int32_t)raw;
}


float eda_max30009::convert_MAX30009_data(uint32_t rawI, uint32_t rawQ)
{
    int32_t codeI = decode20(rawI);
    int32_t codeQ = decode20(rawQ);

    float i = (float)codeI / (scale);
    float q = (float)codeQ / (scale);

    float Zmag = sqrtf(i * i + q * q);

    /*Serial.printf("Codigo I: %ld\n", (long)codeI);
    Serial.printf("Codigo Q: %ld\n", (long)codeQ);

    Serial.printf("I convertido: %.6f\n", I);
    Serial.printf("Q convertido: %.6f\n", Q);*/
    //if(Zmag>100)
    //  Serial.printf("Z: %.6f\n", Zmag);
    //Serial.println("------------------------");

    return Zmag;
}


void eda_max30009::calcula_escala_ganancia(void)
{
  /*This function calculates some parameters needed for the 
  conversion to impedance. Parameters G, Vpk, and Idrv are
  global constants that are used in function configuraMAX30009() 
   */
    uint8_t g = G;
    uint8_t V = Vpk;
    uint8_t I = Idrv;
    

    float voltage,resistor,Ipk;
    switch(g)  //According to datasheet
    {
      case 0: gain=1.0; break; 
      case 1: gain=2.0; break;
      case 2: gain=5.0; break;
      default: gain = 10.0; break;
    };
    switch(V)//According to datasheet
    {
      case 0: voltage=50e-3; break;
      case 1: voltage=100e-3; break;
      case 2: voltage=250e-3; break;
      default: voltage=500e-3;break;
    };
    switch(I)//According to datasheet
    {
      case 0: resistor=552.5e3;break;
      case 1: resistor=110.5e3;break;
      case 2: resistor=5.525e3;break;
      default: resistor=276.26;break;
    };

    if(I==0)
      voltage=voltage/4.0; //According to datasheet

    Ipk = voltage/resistor; 

    scale =  (float)(1UL << 19)* gain* (2.0f / PI) * Ipk; //Conversion scale

};

uint8_t eda_max30009::readData(float *res)
{
    uint8_t status;  
    uint8_t cont,cont1;  
    uint16_t counter; //Number of samples in FIFO
    uint8_t buffer[500];  //This buffer is enough to receive 50 samples x 2 x 3btyes long
    uint8_t i_pos=0,q_pos=0;  //indexes to the i, q matrixes
    uint32_t i[50],q[50];  //i,q matrixes
    uint32_t temp=0;
    uint32_t i_avg=0,q_avg=0; //Averages  
    uint8_t j;

    //Read the number of samples in FIFO
    status = readRegister8(MAX30009_ADDR,FIFO_COUNTER_1_REGISTER,&cont1);
    if(status) return 0;
    cont1&=0x80;
    status = readRegister8(MAX30009_ADDR,FIFO_COUNTER_2_REGISTER,&cont);
    if(status) return 0;
    counter = ((cont1>>7)<<8) | cont;  //Number of samples in FIFO
    status=readBurst(MAX30009_ADDR,FIFO_DATA_REGISTER_REGISTER,buffer,counter*3); //Read data
    if(status) return 0;
    if(counter>50)
      counter=50;  //Limit the result to 50 samples.
      
    for(j=0;j<counter;j++)
    {
   
      temp = (buffer[3*j]<<16) | (buffer[3*j+1]<<8) | (buffer[3*j+2]); //Compose raw data from bytes
      temp &= 0x00ffffff; //Mask most significant bytes
      if( (temp&0x00f00000) == (1<<20))  //Check for I measure
      {
          //i[i_pos] = decode20(temp);
          i[i_pos]= (temp & 0x000fffff);  //Store i measure
          i_avg+=i[i_pos];     //Add it to average
          i_pos++;    //Advance pointer to i matrix
      }else
      if( (temp&0x00f00000) == (2<<20))  //Check for Q measure
      { 
          q[q_pos]= (temp & 0x000fffff);  //Store q measure
          //q[q_pos] = decode20(temp);
          q_avg+=q[q_pos];   //Add it to q average
          q_pos++;    //Advance pointer
      }

    }
  if(i_pos!=0)
      i_avg=i_avg/i_pos;   
  if(q_pos!=0)
      q_avg=q_avg/q_pos;
  *res=convert_MAX30009_data(i_avg,q_avg);  //Conversion
  return 1;
     

};

uint8_t eda_max30009::writeRegister8(uint8_t i2cAddress, uint8_t reg, uint8_t value) {
  _Wire.beginTransmission(i2cAddress);
  _Wire.write(reg);   // Dirección del registro objetivo
  _Wire.write(value); // Dato que queremos escribir
  uint8_t status = _Wire.endTransmission();
  return status;  
}

uint8_t eda_max30009::readRegister8(uint8_t i2cAddress, uint8_t reg,uint8_t *value) {
  _Wire.beginTransmission(i2cAddress);
  _Wire.write(reg);
  uint8_t error = _Wire.endTransmission(false); // Restart (mantiene el control del bus)

  if(error==0)
  {
    _Wire.requestFrom(i2cAddress, (uint8_t)1);
    if (_Wire.available()) {
      *value= _Wire.read();
    }
  }
  return error; 
}

uint8_t eda_max30009::readBurst(uint8_t i2cAddress, uint8_t startReg, uint8_t *buffer, size_t len) 
{
  uint8_t error = 0;

  _Wire.beginTransmission(i2cAddress);
  _Wire.write(startReg);
  if (_Wire.endTransmission(false) != 0) {
    error=1;
    return error;
  }

  uint8_t bytesReceived = _Wire.requestFrom(i2cAddress, (uint8_t)len);
  if (bytesReceived == len) {
    for (size_t i = 0; i < len; i++) {
      buffer[i] = _Wire.read();
    }
  }else 
    error = 2;
  return error;
}

/*
4. Códigos de Error Comunes en Wire.endTransmission()
Cuando ejecutas Wire.endTransmission(), la función devuelve un número entero que indica el estado del bus:
0: Éxito (ACK recibido correctamente).
1: Buffer de datos demasiado largo para transmitir.
2: NACK recibido al enviar la dirección del dispositivo (el sensor no está conectado o la dirección es errónea).
3: NACK recibido al enviar los datos/registros (el registro no existe o el dispositivo no acepta el comando).
4: Otro error de bus (conflicto de líneas SDA/SCL, falta de resistencias pull-up o problemas de alimentación).
*/
