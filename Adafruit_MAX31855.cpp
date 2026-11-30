/*!
 * @file Adafruit_MAX31855.cpp
 *
 * @mainpage Adafruit MAX31855 Thermocouple Breakout Driver
 *
 * @section intro_sec Introduction
 *
 * This is the documentation for Adafruit's MAX31855 thermocouple breakout
 * driver for the Arduino platform.  It is designed specifically to work with
 * the Adafruit MAX31855 breakout: https://www.adafruit.com/products/269
 *
 * This breakout uses SPI to communicate, 3 pins are required
 * to interface with the breakout.
 *
 * Adafruit invests time and resources providing this open source code,
 * please support Adafruit and open-source hardware by purchasing
 * products from Adafruit!
 *
 * @section dependencies Dependencies
 *
 * This library depends on <a
 * href="https://github.com/adafruit/Adafruit_BusIO"> Adafruit_BusIO</a> being
 * present on your system. Please make sure you have installed the latest
 * version before using this library.
 *
 * @section author Author
 *
 * Written by Limor Fried/Ladyada for Adafruit Industries.
 *
 * @section license License
 *
 * BSD license, all text above must be included in any redistribution.
 *
 */

#include "Adafruit_MAX31855.h"
#ifdef __AVR
#include <avr/pgmspace.h>
#elif defined(ESP8266)
#include <pgmspace.h>
#endif

#include <math.h>
#include <stdlib.h>

/**************************************************************************/
/*!
    @brief  NIST ITS-90 type K reference function: thermoelectric voltage
    for a junction at the given temperature (cold junction at 0 C).

    @param t Temperature in degrees Celsius (-270 to 1372).

    @return Thermoelectric voltage in millivolts.
*/
/**************************************************************************/
static double typeKMillivolts(double t) {
  if (t < 0) {
    return t *
           (3.94501280250E-02 +
            t * (2.36223735980E-05 +
                 t * (-3.28589067840E-07 +
                      t * (-4.99048287770E-09 +
                           t * (-6.75090591730E-11 +
                                t * (-5.74103274280E-13 +
                                     t * (-3.10888728940E-15 +
                                          t * (-1.04516093650E-17 +
                                               t * (-1.98892668780E-20 +
                                                    t * -1.63226974860E-23)))))))));
  }
  double u = t - 126.9686;
  return -1.76004136860E-02 +
         t * (3.89212049750E-02 +
              t * (1.85587700320E-05 +
                   t * (-9.94575928740E-08 +
                        t * (3.18409457190E-10 +
                             t * (-5.60728448890E-13 +
                                  t * (5.60750590590E-16 +
                                       t * (-3.20207200030E-19 +
                                            t * (9.71511471520E-23 +
                                                 t * -1.21047212750E-26)))))))) +
         0.1185976 * exp(-1.183432E-04 * u * u);
}

/**************************************************************************/
/*!
    @brief  NIST ITS-90 type K inverse function: temperature of a junction
    producing the given thermoelectric voltage (cold junction at 0 C).

    @param e Thermoelectric voltage in millivolts.

    @return Temperature in degrees Celsius, or NAN outside the NIST inverse
    range (-5.891 to 54.886 mV, i.e. -200 to 1372 C). About one LSB of the
    chip (0.01 mV) of rounding past either end is accepted.
*/
/**************************************************************************/
static double typeKCelsius(double e) {
  if (e < -5.901 || e > 54.896) {
    return NAN;
  }
  if (e < 0) {
    return e * (2.5173462E+01 +
                e * (-1.1662878E+00 +
                     e * (-1.0833638E+00 +
                          e * (-8.9773540E-01 +
                               e * (-3.7342377E-01 +
                                    e * (-8.6632643E-02 +
                                         e * (-1.0450598E-02 +
                                              e * -5.1920577E-04)))))));
  }
  if (e < 20.644) {
    return e * (2.508355E+01 +
                e * (7.860106E-02 +
                     e * (-2.503131E-01 +
                          e * (8.315270E-02 +
                               e * (-1.228034E-02 +
                                    e * (9.804036E-04 +
                                         e * (-4.413030E-05 +
                                              e * (1.057734E-06 +
                                                   e * -1.052755E-08))))))));
  }
  return -1.318058E+02 +
         e * (4.830222E+01 +
              e * (-1.646031E+00 +
                   e * (5.464731E-02 +
                        e * (-9.650715E-04 +
                             e * (8.802193E-06 + e * -3.110810E-08)))));
}

/**************************************************************************/
/*!
    @brief  Instantiates a new Adafruit_MAX31855 class using software SPI.

    @param _sclk The pin to use for SPI Serial Clock.
    @param _cs The pin to use for SPI Chip Select.
    @param _miso The pin to use for SPI Master In Slave Out.
*/
/**************************************************************************/
Adafruit_MAX31855::Adafruit_MAX31855(int8_t _sclk, int8_t _cs, int8_t _miso)
    : spi_dev(_cs, _sclk, _miso, -1, 1000000) {}

/**************************************************************************/
/*!
    @brief  Instantiates a new Adafruit_MAX31855 class using hardware SPI.

    @param _cs The pin to use for SPI Chip Select.
    @param _spi which spi buss to use.
*/
/**************************************************************************/
Adafruit_MAX31855::Adafruit_MAX31855(int8_t _cs, SPIClass *_spi)
    : spi_dev(_cs, 1000000, SPI_BITORDER_MSBFIRST, SPI_MODE0, _spi) {}

/**************************************************************************/
/*!
    @brief  Setup the HW

    @return True if the device was successfully initialized, otherwise false.
*/
/**************************************************************************/
bool Adafruit_MAX31855::begin(void) {
  initialized = spi_dev.begin();

  return initialized;
}

/**************************************************************************/
/*!
    @brief  Read the internal temperature.

    @return The internal temperature in degrees Celsius.
*/
/**************************************************************************/
double Adafruit_MAX31855::readInternal(void) {
  uint32_t v;

  v = spiread32();

  // ignore bottom 4 bits - they're just thermocouple data
  v >>= 4;

  // pull the bottom 11 bits off
  float internal = v & 0x7FF;
  // check sign bit!
  if (v & 0x800) {
    // Convert to negative value by extending sign and casting to signed type.
    int16_t tmp = 0xF800 | (v & 0x7FF);
    internal = tmp;
  }
  internal *= 0.0625; // LSB = 0.0625 degrees
  // Serial.print("\tInternal Temp: "); Serial.println(internal);
  return internal;
}

/**************************************************************************/
/*!
    @brief  Read the thermocouple temperature.

    The MAX31855K converts assuming a linear 41.276 uV/C type K thermocouple,
    which reads several degrees off at high temperatures (about +7 C near
    760 C). This recovers the thermocouple voltage from the chip's reading and
    converts it with the NIST ITS-90 type K reference and inverse functions,
    using the cold-junction temperature from the same SPI read. Outside the
    NIST inverse range the chip's linear value is returned.

    @return The thermocouple temperature in degrees Celsius.
*/
/**************************************************************************/
double Adafruit_MAX31855::readCelsius(void) {

  int32_t v;

  v = spiread32();

  // cold-junction (internal) temperature from the same read: bits 15..4,
  // 12-bit two's complement, LSB = 0.0625 degrees C
  int16_t internalRaw = (v >> 4) & 0xFFF;
  if (internalRaw & 0x800) {
    internalRaw |= 0xF000;
  }
  double internal = internalRaw * 0.0625;

  // Serial.print("0x"); Serial.println(v, HEX);

  /*
  float internal = (v >> 4) & 0x7FF;
  internal *= 0.0625;
  if ((v >> 4) & 0x800)
    internal *= -1;
  Serial.print("\tInternal Temp: "); Serial.println(internal);
  */

  if (v & faultMask) {
    // uh oh, a serious problem!
    return NAN;
  }

  if (v & 0x80000000) {
    // Negative value, drop the lower 18 bits and explicitly extend sign bits.
    v = 0xFFFFC000 | ((v >> 18) & 0x00003FFF);
  } else {
    // Positive value, just drop the lower 18 bits.
    v >>= 18;
  }
  // Serial.println(v, HEX);

  double centigrade = v;

  // LSB = 0.25 degrees C
  centigrade *= 0.25;

  // NIST ITS-90 type K correction: total EMF = measured junction EMF (as the
  // chip computed it) + EMF of the cold junction, then invert.
  double millivolts =
      (centigrade - internal) * 0.041276 + typeKMillivolts(internal);
  double corrected = typeKCelsius(millivolts);
  return isnan(corrected) ? centigrade : corrected;
}

/**************************************************************************/
/*!
    @brief  Read the error state.

    @return The error state.
*/
/**************************************************************************/
uint8_t Adafruit_MAX31855::readError() { return spiread32() & 0x7; }

/**************************************************************************/
/*!
    @brief  Read the thermocouple temperature.

    @return The thermocouple temperature in degrees Fahrenheit.
*/
/**************************************************************************/
double Adafruit_MAX31855::readFahrenheit(void) {
  float f = readCelsius();
  f *= 9.0;
  f /= 5.0;
  f += 32;
  return f;
}

/**************************************************************************/
/*!
    @brief  Set the faults to check when reading temperature. If any set
    faults occur, temperature reading will return NAN.

    @param faults Faults to check. Use logical OR combinations of preset
    fault masks: MAX31855_FAULT_OPEN, MAX31855_FAULT_SHORT_GND,
    MAX31855_FAULT_SHORT_VCC. Can also enable/disable all fault checks
    using: MAX31855_FAULT_ALL or MAX31855_FAULT_NONE.
*/
/**************************************************************************/
void Adafruit_MAX31855::setFaultChecks(uint8_t faults) {
  faultMask = faults & 0x07;
}

/**************************************************************************/
/*!
    @brief  Read 4 bytes (32 bits) from breakout over SPI.

    @return The raw 32 bit value read.
*/
/**************************************************************************/
uint32_t Adafruit_MAX31855::spiread32(void) {
  uint32_t d = 0;
  uint8_t buf[4];

  // backcompatibility!
  if (!initialized) {
    begin();
  }

  spi_dev.read(buf, 4);

  d = buf[0];
  d <<= 8;
  d |= buf[1];
  d <<= 8;
  d |= buf[2];
  d <<= 8;
  d |= buf[3];

  // Serial.println(d, HEX);

  return d;
}
