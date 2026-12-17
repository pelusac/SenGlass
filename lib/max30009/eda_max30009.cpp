/**
 * @file eda_max30009.cpp
 * @brief Implementation of the MAX30009 EDA acquisition class.
 *
 * @author Alberto J. Molina
 * @author Alejandro Gallardo
 * @copyright SenGlass (EDA)
 *
 * @details
 * This file implements the methods declared in eda_max30009.hpp
 * for configuring and acquiring electrodermal activity (EDA)
 * measurements using the MAX30009 bioimpedance analog front-end.
 * This file contains the class with the necesary methods to configure and use the MAX30009 for EDA in SenGlass The MAX30009 transmitter 
 * is configured to generate a current sine wave of 100Hz (F_BIOZ), on EL1 and EL4 pins, 
 * while the sampling rate for receiver of 50Hz (SR_BIOZ) on the same pins (Bipolar configuration).
 * These parameters can not be changed. Recommended reading ranges from 20ms to 500ms.
 *
 * The implementation provides:
 *
 * - MAX30009 initialization and PLL configuration.
 * - Configuration of the bioimpedance transmitter and receiver.
 * - I2C register read and write operations.
 * - FIFO data acquisition.
 * - In-phase (I) and quadrature (Q) signal processing.
 * - ADC data decoding.
 * - Impedance magnitude calculation.
 *
 * @section configuration Hardware configuration
 *
 * The MAX30009 is configured with the following acquisition parameters:
 *
 * - Excitation frequency (F_BIOZ): 100 Hz.
 * - Receiver sampling rate (SR_BIOZ): 50 Hz.
 * - Excitation electrodes: EL1 and EL4.
 * - Bipolar measurement configuration.
 *
 * The excitation voltage, current range and analog gain are selected
 * through the configuration constants defined in eda_max30009.hpp.
 *
 * @section communication I2C communication
 *
 * The MAX30009 is controlled through the Arduino TwoWire interface.
 * Register operations are performed using the device I2C address
 * defined by MAX30009_ADDR.
 *
 * @note The register configuration is based on the MAX30009
 * register definitions provided by Analog Devices.
 *
 * @see eda_max30009.hpp
 */


#include <Arduino.h>
#include <Wire.h>
#include "max30009.h"
#include <math.h>
#include "eda_max30009.hpp"

/**
 * @brief Constructs the MAX30009 EDA interface.
 *
 * Associates the class with the I2C bus used for communication
 * with the MAX30009.
 *
 * @param wirePort Reference to the TwoWire I2C interface.
 *
 * @note The default I2C interface is Wire.
 */
eda_max30009::eda_max30009(TwoWire& wirePort = Wire) : _Wire(wirePort)
{
    //running=start();
};

/**
 * @brief Initializes and starts the MAX30009.
 *
 * Executes the complete startup sequence:
 *
 * 1. Calculates the analog gain and impedance conversion scale.
 * 2. Resets and initializes the MAX30009.
 * 3. Configures the PLL and bioimpedance acquisition registers.
 *
 * If the startup procedure is successful, the running variable
 * is updated with the configuration status.
 *
 * @return Initialization status.
 */
uint8_t eda_max30009::start(void)
{
  // Calculate the gain and conversion scale according to
  // the selected analog configuration.
    calcula_escala_ganancia();  //Sets gain and scale

    // Reset and initialize the MAX30009.
    if(bootup())  
        running=configuraMAX30009();
    return running;
};

/**
 * @brief Resets and initializes the MAX30009.
 *
 * Performs the initial configuration required before programming
 * the bioimpedance acquisition registers.
 *
 * The procedure includes:
 *
 * - Waiting for the device startup.
 * - Disabling the PLL.
 * - Disabling the bioimpedance analog blocks.
 * - Enabling the PLL.
 * - Waiting for the PLL frequency lock condition.
 *
 * @return
 * - 1: Startup sequence completed.
 * - 0: An I2C register operation failed.
 *
 * @warning The PLL lock loop currently has no timeout.
 * A communication or hardware failure preventing PLL lock
 * may cause this function to wait indefinitely.
 */
uint8_t eda_max30009::bootup(void)    
{
    //SoftReset
    uint8_t data;
    // Allow the MAX30009 to complete its initial startup.
    delay(500);
    // Disable the PLL.
    if( writeRegister8(MAX30009_ADDR,PLL_CONFIGURATION_1_REGISTER,0) )
        return 0;  
    // Disable the bandgap reference and I/Q acquisition channels.
    if( writeRegister8(MAX30009_ADDR,BIOZ_CONFIGURATION_1_REGISTER,0) )
        return 0;  ; 
    // Enable the PLL.
    if( writeRegister8(MAX30009_ADDR,PLL_CONFIGURATION_1_REGISTER,1<<PLL_EN_SHIFT) )
        return 0; 
    
    //Wait until PLL is locked
    do
    {
       readRegister8(MAX30009_ADDR,STATUS_1_REGISTER,&data);
    } while ( (data & FREQ_LOCK_EN_MASK)==0);  
    
    return 1;
};

/**
 * @brief Configures the MAX30009 for EDA acquisition.
 *
 * Programs the internal registers required to generate the
 * excitation signal and acquire the corresponding bioimpedance
 * measurements.
 *
 * The configuration includes:
 *
 * - PLL reference clock and frequency divider settings.
 * - ADC and DAC oversampling ratios.
 * - Bioimpedance transmitter configuration.
 * - Bioimpedance receiver configuration.
 * - FIFO operation and interrupt generation.
 * - Electrode multiplexer configuration.
 * - Lead bias configuration.
 *
 * @section pll PLL configuration
 *
 * The internal 32768 Hz reference clock is selected.
 *
 * The PLL multiplication factor is configured using:
 *
 * - MDIV = 799, corresponding to a multiplication factor of 800.
 *
 * Therefore:
 *
 * PLL_CLK = 32768 x 800 = 26.2144 MHz.
 *
 * The receiver sampling frequency is determined by:
 *
 * SR_BIOZ = PLL_CLK / (NDIV x BIOZ_ADC_OSR)
 *
 * With NDIV = 1024 and BIOZ_ADC_OSR = 512:
 *
 * SR_BIOZ = 50 Hz.
 *
 * The transmitter excitation frequency is determined by:
 *
 * F_BIOZ = PLL_CLK / (KDIV x BIOZ_DAC_OSR)
 *
 * The configured divider values produce the intended excitation
 * frequency of 100 Hz.
 *
 * @section transmitter Transmitter configuration
 *
 * The MAX30009 transmitter is configured in current-drive mode.
 * The excitation voltage and current range are selected using
 * Vpk and Idrv.
 *
 * @section receiver Receiver configuration
 *
 * Both in-phase (I) and quadrature (Q) acquisition channels
 * are enabled.
 *
 * The receiver gain, filtering and demodulation settings are
 * configured according to the EDA measurement requirements.
 *
 * @section fifo FIFO configuration
 *
 * The FIFO is configured to generate an A_FULL interrupt
 * when the programmed threshold is reached.
 *
 * @section electrodes Electrode configuration
 *
 * The electrode multiplexer is configured for bipolar acquisition
 * using EL1 and EL4.
 *
 * @return
 * - 1: Configuration completed successfully.
 * - 0: An I2C register operation failed.
 * - 4: Initial PLL configuration register write failed.
 *
 * @note The return code 4 is specific to one error condition.
 * Other configuration errors return 0.
 *
 * @warning The configuration values and register fields should
 * be checked against the MAX30009 datasheet before modifying
 * the acquisition parameters.
 */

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


    // ---------------------------------------------------------------
    // PLL reference clock configuration
    // ---------------------------------------------------------------
    uint8_t pll_reg4=0,pll_reg3=0;
    





    // Select the internal 32768 Hz reference clock.
    pll_reg4 = (1 << CLK_FREQ_SEL_SHIFT)  | //Selects 32768Hz
                (0 << REF_CLK_SEL_SHIFT)  | //Internal clock
                (0 <<CLK_FINE_TUNE_SHIFT);  //Clk tune sets to 0
    error= writeRegister8(MAX30009_ADDR,PLL_CONFIGURATION_4_REGISTER,pll_reg4);
    if(error) {return 0;}
 
    // Configure the PLL lock detection window.
    pll_reg3 = 1<<PLL_LOCK_WNDW_SHIFT;
    error=writeRegister8(MAX30009_ADDR,PLL_CONFIGURATION_3_REGISTER,pll_reg3);
    if(error) return 0;


    // ---------------------------------------------------------------
    // PLL frequency configuration
    // ---------------------------------------------------------------

    // MDIV = 799 gives a PLL multiplication factor of 800.
    // PLL_CLK = 32768 Hz x 800 = 26.2144 MHz.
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

    // Temporarily disable the PLL before programming its dividers.
    pll_reg1 = 0;
    error = writeRegister8(MAX30009_ADDR,PLL_CONFIGURATION_1_REGISTER,pll_reg1);
    if(error) return 4;
    delay(100);

    // ---------------------------------------------------------------
    // Initial bioimpedance configuration
    // ---------------------------------------------------------------

    // Configure ADC and DAC oversampling ratios and enable
    // the internal bandgap reference.
    bioz_config_reg1 =  (6<< BIOZ_ADC_OSR_SHIFT)  //DAC_OSR = 256
          | (3<<BIOZ_DAC_OSR_SHIFT)   //ADC_OSR = 512
          | (1 <<BIOZ_BG_EN_SHIFT);   //Bandgap Enabled
    
    // Read the status register after the initial configuration.
    error=writeRegister8(MAX30009_ADDR,BIOZ_CONFIGURATION_1_REGISTER,bioz_config_reg1);
    if(error) return 0;
    error=readRegister8(MAX30009_ADDR,STATUS_1_REGISTER,&data);  //??
    if(error) return 0;

    // ---------------------------------------------------------------
    // Enable PLL and program frequency dividers
    // ---------------------------------------------------------------

    // Configure:
    // - PLL_EN: Enable PLL.
    // - MDIV: PLL multiplication factor.
    // - NDIV: Receiver clock divider.
    // - KDIV: Transmitter clock divider.
    pll_reg1 =  (1<<PLL_EN_SHIFT) |   //Enable PLL
                ((mdiv>>8) << MDIV_MSB_SHIFT) |  //Sets high MDiv bits
                 (1<<NDIV_SHIFT)  |  //Sets Ndiv to 1024
                 (10<<KDIV_SHIFT); //Sets Kdiv to 1024
    
    // Store the lower eight bits of MDIV.
    pll_reg2 = (mdiv&0x00ff);   //Mdiv=799 so M = 800
 


    error= writeRegister8(MAX30009_ADDR,PLL_CONFIGURATION_2_REGISTER,pll_reg2);
    if(error) return 0;

    error= writeRegister8(MAX30009_ADDR,PLL_CONFIGURATION_1_REGISTER,pll_reg1);
    if(error) return 0;

    // Allow the PLL to stabilize.
    delay(400);

    // ---------------------------------------------------------------
    // Enable bioimpedance acquisition channels
    // ---------------------------------------------------------------

    // Enable:
    // - Internal bandgap reference.
    // - In-phase (I) measurement channel.
    // - Quadrature (Q) measurement channel.
    // The bandgap, and  I, Q measurements must be enabled
    bioz_config_reg1 =  (6<< BIOZ_ADC_OSR_SHIFT) | 
                        (3<<BIOZ_DAC_OSR_SHIFT)| 
                        (1<<BIOZ_BG_EN_SHIFT)|
                        (1<<BIOZ_I_EN_SHIFT)|
                        (1<<BIOZ_Q_EN_SHIFT);
    //bioz_config_reg1 =  (6<< BIOZ_ADC_OSR_SHIFT) | (3<<BIOZ_DAC_OSR_SHIFT);
    
    error= writeRegister8(MAX30009_ADDR,BIOZ_CONFIGURATION_1_REGISTER,bioz_config_reg1);
    if(error) return 0;

    // ---------------------------------------------------------------
    // FIFO configuration
    // ---------------------------------------------------------------
    uint8_t fifo_conf1=0,fifo_conf2=0;  

    // Configure the FIFO almost-full threshold.
    // The threshold is programmed to 10 FIFO samples.
    // Each acquisition period generates I and Q data entries.
    fifo_conf1 = 256- 246;  //Number of samples to be stored before asserting the A_FIFO
                            //Every 10 samples (5 I + 5Q) the FIFO must be read

    // Configure FIFO operation:
    // - Disable FIFO marker insertion.
    // - Flush FIFO.
    // - Select almost-full interrupt type.
    // - Clear FIFO status flags when reading FIFO/status registers.
    // - Enable FIFO rollover.
    fifo_conf2 =(0<<FIFO_MARK_SHIFT) | //Introduce Mark
                (1<<FLUSH_FIFO_SHIFT) |  //Empty the FIFO
                (0<<A_FULL_TYPE_SHIFT) | 
                (1<<FIFO_STAT_CLR_SHIFT) | //Makes flag gets emptied by fifo read or status reg read
                (1<<FIFO_RO_SHIFT);    //Flush FIFO, Reset A_full bit in stat_clr_shift by reading SR1 or reading FIFO data register, roll over FIFO
    error=writeRegister8(MAX30009_ADDR, FIFO_CONFIGURATION_1_REGISTER,fifo_conf1);
    if(error) return 0;
    error=writeRegister8(MAX30009_ADDR, FIFO_CONFIGURATION_2_REGISTER,fifo_conf2);
    if(error) return 0;


    // ---------------------------------------------------------------
    // Bioimpedance transmitter configuration
    // ---------------------------------------------------------------
    uint8_t bioz_conf3=0, bioz_conf6=0;

    bioz_conf3 = 0x18; //Current drive, DDS 20mVpk, R=5.5k, No ext-R  DEBE SER 0X08
    bioz_conf6 = 0x45; //No ext-C (esto hay que habilitarlo en la aplicación final)
                       //AMP_RGE &_Bw (medium-low)
                       //BIOZ_DC_RESTORE (for fast recovery from lead-off detection)

    // Configure the transmitter:
    // - No external resistor.
    // - Lead-off rapid detection disabled.
    // - Excitation voltage selected by Vpk.
    // - Excitation current range selected by Idrv.
    // - Current-drive operating mode.
    bioz_conf3= (0<<BIOZ_EXT_RES_SHIFT) |  //No external resistor
                (0<<LOFF_RAPID_SHIFT) | // Lead off condition after 128ms
                (Vpk<<BIOZ_VDRV_MAG_SHIFT) | //50mVpk, 100mVpk, 250mVpk, 500mV
                (Idrv<<BIOZ_IDRV_RGE_SHIFT) | //552K, 110.5k, 5.525k, 276 ohmios
                (0<<BIOZ_DRV_MODE_SHIFT); //0:Current, 1:Voltage, 2:H-bridge, 3:Standby
    
    // Configure the transmitter analog front-end:
    // - No external capacitor.
    // - Enable DC restoration.
    // - Normal driver operation.
    // - Normal DAC operation.
    // - Medium-low amplifier gain range.
    // - Medium-low amplifier bandwidth.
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


    // ---------------------------------------------------------------
    // Bioimpedance receiver configuration
    // ---------------------------------------------------------------
    uint8_t bioz_conf5=0, bioz_conf2=0,bioz_conf7=0;

    /*    bioz_conf5 = 0xF0; //Bypass HPF
                        //BioZGain = 1v/v
                        //high power mode (low noise)
                        //Enable bioz demodulador clocki*/  
    
    // Configure receiver gain and analog filtering:
    // - Gain selected by G.
    // - Input high-pass filter disabled.
    // - High-power, low-noise mode.
    // - Demodulation clock enabled
    bioz_conf5 = (G<< BIOZ_GAIN_SHIFT) | //0:1V/V, 1:2V/V, 2:5V/V, 3: 10 Gain
                 (15<< BIOZ_AHPF_SHIFT) | // Disable input HP filter
                 (0<< BIOZ_INA_MODE_SHIFT) | //0:High power mode (low noise) 1:Low power mode
                 (0<< BIOZ_DM_DIS_SHIFT); //0: Enable dem. clock (permite medida directa) 1:Disabled

   /* bioz_conf2 = 0x3c;  //Bypass DHPF
                        //Low-pass filter fc = 0.25 x SR_BIOZ
                        //Threshold compare to Z
                        //Disable lead-off comparison*/
    // Configure digital filters and impedance comparison:
    // - Digital high-pass filter bypassed.
    // - Digital low-pass filter selection = 3.
    // - Bioimpedance threshold comparison disabled.
    // - Impedance magnitude selected for comparison.
    bioz_conf2 = (0 << BIOZ_DHPF_SHIFT) | //0:Bypass, 1:0.00025*SR, 2 O 3: 0.002xSR
                 (3 << BIOZ_DLPF_SHIFT) | //0:Bypass, 1:0.0005*SR, 2: 0.02*SR, 3: 0.08*SR, 4-7:0.25*SR  
                 (0 << EN_BIOZ_THRESH_SHIFT) | //0:Disable, 1:Enable lead off comparison
                 (2 << BIOZ_CMP_SHIFT); // 0: I, 1:Q, 2:Z, 3:do not use

    //bioz_conf7 = 0x0;
    // Configure receiver clock and channel operation:
    // - Receiver disabled when transmitter is in standby.
    // - Q channel uses quadrature clock phase.
    // - Normal I channel clock phase.
    // - INA chopping disabled.
    // - Chopping frequency selection = 0.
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
  
    // ---------------------------------------------------------------
    // Lead bias and Bioimpedance multiplexer configuration
    // ---------------------------------------------------------------
    uint8_t lead_bias=0, bioz_mux1=0,bioz_mux2=0,bioz_mux3=0;

    // Configure lead bias:
    // - Select the 100 MOhm bias resistance.
    // - Enable bias on the positive input.
    // - Enable bias on the negative input.
    lead_bias = (1 <<RBIAS_VALUE_SHIFT) |  //100M ohms 
                (1<<EN_RBIAS_BIP_SHIFT) |  //Enable BIP shift
                (1<<EN_RBIAS_BIN_SHIFT);   //Enable BIN shift
    error=writeRegister8(MAX30009_ADDR,LEAD_BIAS_CONFIGURATION_1_REGISTER,lead_bias);
    if(error) return 0;

    // Enable the bioimpedance input multiplexer.
    bioz_mux1 = (1<<MUX_EN_SHIFT);  //Elx pins connected

    error=writeRegister8(MAX30009_ADDR,BIOZ_MUX_CONFIGURATION_1_REGISTER,bioz_mux1); //Habilita mux e inhabilita modo calibración
    if(error) return 0;
    
    // Configure the internal input loading:
    // - Select the 1 MOhm GSR resistor selection.
    // - Disable internal GSR test loads.
    // - Disable external input loading.
    // - Enable internal input loading compensation.
    bioz_mux2 = (3 << BMUX_GSR_RSEL_SHIFT) |  // 101k for test (options 25.7k, 101k, 505k and 1M)
                (0 << GSR_LOAD_EN_SHIFT) |   //Enable test loads for GSR
                (0 << EN_EXT_INLOAD_SHIFT)|  //Disable external guard 
                (1 << EN_INT_INLOAD_SHIFT);  //Enable compensating input capacitive loading
    error=writeRegister8(MAX30009_ADDR,BIOZ_MUX_CONFIGURATION_2_REGISTER,bioz_mux2);   
    if(error) return 0;

    // Assign the bipolar input and driver electrodes:
    // - BIP: EL1.
    // - BIN: EL4.
    // - DRVP: EL1.
    // - DRVN: EL4.
    bioz_mux3 = (0 << BIP_ASSIGN_SHIFT) | //0:EL1,EL2A,EL2B,-
                (0 << BIN_ASSIGN_SHIFT) | //0:EL4,EL3A,EL3B,-
                (0 << DRVP_ASSIGN_SHIFT) | //Depends on DRV_MODE 0:EL1,EL2A,EL2B,-
                (0 << DRVN_ASSIGN_SHIFT); //Depends on DRV_MODE 0:EL4,EL3A,EL3B,-  
    error=writeRegister8(MAX30009_ADDR,BIOZ_MUX_CONFIGURATION_3_REGISTER,bioz_mux3);
    if(error) return 0;

    //Leads-off detection is not used in this project right now

    //To test the use of the BIOZ
    uint8_t load_test=0;


    // ---------------------------------------------------------------
    // Interrupt configuration
    // ---------------------------------------------------------------

    // Enable the FIFO almost-full interrupt.
    // The MAX30009 interrupt output is configured as open-drain
    //By default INT pin is configured as open-drain
    uint8_t int_en_reg_1=0;
    int_en_reg_1 = (1 << A_FULL_EN_SHIFT);
    error=writeRegister8(MAX30009_ADDR,INTERRUPT_ENABLE_1_REGISTER,int_en_reg_1);
    if(error) return 0;


    return 1;
}

/**
 * @brief Converts a raw 20-bit ADC value into a signed integer.
 *
 * The MAX30009 ADC measurements are represented using 20-bit
 * two's-complement format.
 *
 * This function first masks the input to retain only the 20
 * least significant bits and then performs sign extension
 * to obtain the corresponding signed 32-bit value.
 *
 * @param raw Unsigned raw ADC measurement.
 *
 * @return Signed 32-bit representation of the original measurement.
 *
 * @note Negative values are represented using two's-complement encoding.
 */
int32_t eda_max30009::decode20(uint32_t raw)
{
    // Keep only the 20 least significant bits.
    raw &= 0x000FFFFF;  // Maintain 20 bits

    // Check the sign bit and perform two's-complement conversion.
    if (raw & ADC_SIGN) {
        return (int32_t)(raw - ADC_RANGE);
    }
    return (int32_t)raw;
}

/**
 * @brief Calculates the impedance magnitude from I and Q measurements.
 *
 * Converts the raw in-phase and quadrature ADC measurements
 * into signed values and applies the conversion scale.
 *
 * The impedance magnitude is calculated as:
 *
 * Z = sqrt(I^2 + Q^2)
 *
 * where I and Q are the scaled in-phase and quadrature components.
 *
 * @param rawI Raw 20-bit in-phase measurement.
 * @param rawQ Raw 20-bit quadrature measurement.
 *
 * @return Calculated impedance magnitude.
 *
 * @note The conversion scale is calculated by
 * calcula_escala_ganancia().
 */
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


/**
 * @brief Calculates the analog gain and impedance conversion scale.
 *
 * Determines the conversion parameters using the selected values
 * of G, Vpk and Idrv.
 *
 * The function uses the MAX30009 configuration options to obtain:
 *
 * - Analog gain.
 * - Excitation voltage.
 * - Current drive resistance.
 * - Peak excitation current.
 * - Digital-to-impedance conversion scale.
 *
 * The excitation current is calculated as:
 *
 * Ipk = Vpk / Rdrv
 *
 * The conversion scale is calculated as:
 *
 * scale = 2^19 x gain x (2/PI) x Ipk
 *
 * @note When Idrv is set to 0, the excitation voltage is reduced
 * by a factor of four according to the device configuration.
 *
 * @note The calculated gain and scale values are stored in the
 * corresponding class variables.
 */
void eda_max30009::calcula_escala_ganancia(void)
{
  /*This function calculates some parameters needed for the 
  conversion to impedance. Parameters G, Vpk, and Idrv are
  global constants that are used in function configuraMAX30009() 
   */
  // Retrieve the selected analog configuration.
    uint8_t g = G;
    uint8_t V = Vpk;
    uint8_t I = Idrv;
    

    float voltage,resistor,Ipk;

    // ---------------------------------------------------------------
    // Analog gain selection
    // ---------------------------------------------------------------
    switch(g)  //According to datasheet
    {
      case 0: gain=1.0; break; 
      case 1: gain=2.0; break;
      case 2: gain=5.0; break;
      default: gain = 10.0; break;
    };

    // ---------------------------------------------------------------
    // Excitation voltage selection
    // ---------------------------------------------------------------
    switch(V)//According to datasheet
    {
      case 0: voltage=50e-3; break;
      case 1: voltage=100e-3; break;
      case 2: voltage=250e-3; break;
      default: voltage=500e-3;break;
    };

    // ---------------------------------------------------------------
    // Current drive resistance selection
    // ---------------------------------------------------------------
    switch(I)//According to datasheet
    {
      case 0: resistor=552.5e3;break;
      case 1: resistor=110.5e3;break;
      case 2: resistor=5.525e3;break;
      default: resistor=276.26;break;
    };

    // The first current range uses a reduced excitation voltage.
    if(I==0)
      voltage=voltage/4.0; //According to datasheet

    // Calculate the peak excitation current.
    Ipk = voltage/resistor; 

    // Calculate the conversion scale used to obtain impedance
    // from the digitized I and Q measurements.
    scale =  (float)(1UL << 19)* gain* (2.0f / PI) * Ipk; //Conversion scale

};


/**
 * @brief Reads and processes the available FIFO measurements.
 *
 * Retrieves the available data from the MAX30009 FIFO and separates
 * the in-phase (I) and quadrature (Q) measurement samples.
 *
 * The acquisition procedure consists of:
 *
 * 1. Reading the FIFO sample counter.
 * 2. Reading the available FIFO data.
 * 3. Reconstructing the 24-bit FIFO words.
 * 4. Identifying I and Q measurements.
 * 5. Accumulating the corresponding samples.
 * 6. Calculating the average I and Q values.
 * 7. Converting the averaged measurements into impedance magnitude.
 *
 * Each FIFO entry contains three bytes.
 *
 * The FIFO data format uses the upper bits to identify the
 * measurement channel and the lower 20 bits to represent
 * the ADC measurement.
 *
 * @param res Pointer to the variable where the resulting
 * impedance magnitude is stored.
 *
 * @return
 * - 1: FIFO data successfully read and processed.
 * - 0: An I2C communication operation failed.
 *
 * @note The maximum number of samples processed by this
 * implementation is limited to 50 FIFO entries.
 *
 * @warning The caller must provide a valid, non-null pointer.
 */
uint8_t eda_max30009::readData(float *res)
{
    uint8_t status;  
    uint8_t cont,cont1;  

    // Number of FIFO entries available.
    uint16_t counter; //Number of samples in FIFO

    // Temporary buffer for FIFO data.
    // Each FIFO entry occupies three bytes.
    uint8_t buffer[500];  //This buffer is enough to receive 50 samples x 2 x 3btyes long

    // Indexes for the I and Q sample arrays.
    uint8_t i_pos=0,q_pos=0;  //indexes to the i, q matrixes

    // Arrays used to store I and Q measurements.
    uint32_t i[50],q[50];  //i,q matrixes
    uint32_t temp=0;

    // Accumulators for I and Q measurements.
    uint32_t i_avg=0,q_avg=0; //Averages  
    uint8_t j;

    //Read the number of samples in FIFO
    // ---------------------------------------------------------------
    // Read FIFO sample counter
    // ---------------------------------------------------------------
    status = readRegister8(MAX30009_ADDR,FIFO_COUNTER_1_REGISTER,&cont1);
    if(status) return 0;

    // Extract the most significant bit of the FIFO counter.
    cont1&=0x80;
    status = readRegister8(MAX30009_ADDR,FIFO_COUNTER_2_REGISTER,&cont);
    if(status) return 0;

    // Reconstruct the 9-bit FIFO sample counter.
    counter = ((cont1>>7)<<8) | cont;  //Number of samples in FIFO

    // ---------------------------------------------------------------
    // Read FIFO data
    // ---------------------------------------------------------------
    status=readBurst(MAX30009_ADDR,FIFO_DATA_REGISTER_REGISTER,buffer,counter*3); //Read data
    if(status) return 0;

    // Limit the number of processed FIFO entries.
    if(counter>50)
      counter=50;  //Limit the result to 50 samples.
    
    // ---------------------------------------------------------------
    // Separate I and Q measurements
    // ---------------------------------------------------------------
    for(j=0;j<counter;j++)
    {
       // Reconstruct the 24-bit FIFO word from its three bytes.
      temp = (buffer[3*j]<<16) | (buffer[3*j+1]<<8) | (buffer[3*j+2]); //Compose raw data from bytes

      // Retain the 24-bit FIFO word.
      temp &= 0x00ffffff; //Mask most significant bytes

      // Identify an in-phase (I) measurement.
      if( (temp&0x00f00000) == (1<<20))  //Check for I measure
      {

          // Extract the 20-bit ADC measurement.
          //i[i_pos] = decode20(temp);
          i[i_pos]= (temp & 0x000fffff);  //Store i measure

          // Accumulate the I measurement.
          i_avg+=i[i_pos];     //Add it to average

          // Advance the I sample index.
          i_pos++;    //Advance pointer to i matrix
      }else
      // Identify a quadrature (Q) measurement.
      if( (temp&0x00f00000) == (2<<20))  //Check for Q measure
      {   
          // Extract the 20-bit ADC measurement.
          q[q_pos]= (temp & 0x000fffff);  //Store q measure

          // Accumulate the Q measurement.
          //q[q_pos] = decode20(temp);
          q_avg+=q[q_pos];   //Add it to q average

          // Advance the Q sample index.
          q_pos++;    //Advance pointer
      }

    }
  
  // ---------------------------------------------------------------
  // Calculate average I and Q measurements
  // ---------------------------------------------------------------

  if(i_pos!=0)
      i_avg=i_avg/i_pos;   
  if(q_pos!=0)
      q_avg=q_avg/q_pos;

  // ---------------------------------------------------------------
  // Convert the averaged I and Q measurements into impedance
  // ---------------------------------------------------------------
  *res=convert_MAX30009_data(i_avg,q_avg);  //Conversion
  return 1;
     

};

/**
 * @brief Writes one byte to a MAX30009 register through I2C.
 *
 * Starts an I2C transmission, sends the target register address
 * followed by the data byte, and terminates the transmission.
 *
 * @param i2cAddress I2C slave address.
 * @param reg Target register address.
 * @param value Data byte to write.
 *
 * @return Status returned by TwoWire::endTransmission().
 *
 * @see readRegister8()
 * @see readBurst()
 */
uint8_t eda_max30009::writeRegister8(uint8_t i2cAddress, uint8_t reg, uint8_t value) {
  // Start communication with the MAX30009.
  _Wire.beginTransmission(i2cAddress);

  // Select the register to be written.
  _Wire.write(reg);   

  // Send the register data.
  _Wire.write(value); 

  // End the transmission and return its status.
  uint8_t status = _Wire.endTransmission();
  return status;  
}

/**
 * @brief Reads one byte from a MAX30009 register through I2C.
 *
 * Performs a register-address write followed by a repeated-start
 * condition and a one-byte read operation.
 *
 * @param i2cAddress I2C slave address.
 * @param reg Register address to read.
 * @param value Pointer to the variable where the received byte
 * is stored.
 *
 * @return
 * - 0: I2C transmission completed successfully.
 * - Non-zero: I2C transmission error.
 *
 * @note The function uses endTransmission(false) to keep control
 * of the I2C bus before requesting the register value.
 *
 * @warning The current implementation does not explicitly check
 * whether a byte was actually received before returning success.
 */
uint8_t eda_max30009::readRegister8(uint8_t i2cAddress, uint8_t reg,uint8_t *value) {

  // Select the register to be read.
  _Wire.beginTransmission(i2cAddress);
  _Wire.write(reg);

  // Generate a repeated-start condition.
  uint8_t error = _Wire.endTransmission(false); 

  if(error==0)
  {

     // Request one byte from the selected register.
    _Wire.requestFrom(i2cAddress, (uint8_t)1);

    // Store the received byte.
    if (_Wire.available()) {
      *value= _Wire.read();
    }
  }
  return error; 
}

/**
 * @brief Reads a sequence of consecutive bytes from the MAX30009.
 *
 * Performs a burst read operation through the I2C interface.
 *
 * The function first selects the initial register address and then
 * requests the specified number of bytes using a repeated-start
 * condition.
 *
 * The received bytes are stored sequentially in the destination buffer.
 *
 * @param i2cAddress I2C slave address.
 * @param startReg First register address to read.
 * @param buffer Destination buffer for the received data.
 * @param len Number of bytes to read.
 *
 * @return
 * - 0: All requested bytes were received.
 * - 1: Error while selecting the initial register.
 * - 2: Number of received bytes differs from the requested length.
 *
 * @note This method is used to retrieve the MAX30009 FIFO data,
 * where each entry contains three bytes.
 *
 * @warning The current implementation uses an 8-bit length argument
 * when calling TwoWire::requestFrom(). The requested length must
 * therefore fit within the supported I2C transaction size.
 */
uint8_t eda_max30009::readBurst(uint8_t i2cAddress, uint8_t startReg, uint8_t *buffer, size_t len) 
{
  uint8_t error = 0;

  // Select the initial register address.
  _Wire.beginTransmission(i2cAddress);
  _Wire.write(startReg);

  // Generate a repeated-start condition.
  if (_Wire.endTransmission(false) != 0) {
    error=1;
    return error;
  }

  // Request the specified number of bytes.
  uint8_t bytesReceived = _Wire.requestFrom(i2cAddress, (uint8_t)len);

  // Store the received bytes in the destination buffer.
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
