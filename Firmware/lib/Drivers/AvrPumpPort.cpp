#include "AvrPumpPort.h"

#if defined(__AVR_ATmega328PB__)

#include <Arduino.h>


// ========== Construction ==========

AvrPumpPort* AvrPumpPort::_active = nullptr;

/**
 * Stores the pins. The levels and the ADC are applied in begin().
 *
 * @param enablePin MCU side of the pressure AND gate. PMP_EN_PIN in main.cpp.
 * @param statusPin LM5060 nPGD. PMP_STATUS_PIN in main.cpp.
 * @param runningLampPin Green lamp. P_ON_PIN in main.cpp.
 * @param warningLampPin Yellow lamp. P_WARN_PIN in main.cpp.
 * @param voltagePin Pump-terminal divider. PV_SNS_PIN in main.cpp.
 * @param currentPin INA186 OUT. PI_SNS_PIN in main.cpp.
 * @param sensorSupplyPin Pressure-switch feed. SENSOR_VCC_PIN in main.cpp.
 * @param pressurePin Pressure switch. PRESSURE_SENSOR_PIN in main.cpp.
 */
AvrPumpPort::AvrPumpPort(uint8_t enablePin, uint8_t statusPin,
                         uint8_t runningLampPin, uint8_t warningLampPin,
                         uint8_t voltagePin, uint8_t currentPin,
                         uint8_t sensorSupplyPin, uint8_t pressurePin)
  : _enablePin(enablePin),
    _statusPin(statusPin),
    _runningLampPin(runningLampPin),
    _warningLampPin(warningLampPin),
    _voltagePin(voltagePin),
    _currentPin(currentPin),
    _sensorSupplyPin(sensorSupplyPin),
    _pressurePin(pressurePin),
    _voltageMux(0),
    _currentMux(0),
    _voltageCounts(0),
    _currentCounts(0),
    _fresh(false),
    _stage(kStageIdle),
    _lastStartMs(0),
    _begun(false)
{
}


// ========== Public API ==========

/**
 * Drives enable, the sensor supply, and both lamps low, then makes
 * those pins outputs. The status pin and the pressure pin are
 * inputs. Starts the first sense pair.
 *
 * @return Nothing.
 */
void AvrPumpPort::begin()
{
  digitalWrite(_enablePin, LOW);
  pinMode(_enablePin, OUTPUT);
  digitalWrite(_sensorSupplyPin, LOW);
  pinMode(_sensorSupplyPin, OUTPUT);
  digitalWrite(_runningLampPin, LOW);
  pinMode(_runningLampPin, OUTPUT);
  digitalWrite(_warningLampPin, LOW);
  pinMode(_warningLampPin, OUTPUT);
  pinMode(_statusPin, INPUT);
  pinMode(_pressurePin, INPUT);

  _voltageMux = static_cast<uint8_t>(analogPinToChannel(_voltagePin));
  _currentMux = static_cast<uint8_t>(analogPinToChannel(_currentPin));
  _active = this;
  _begun = true;

  // 8 MHz / 64 is 125 kHz. AVCC is the reference. AREF is a
  // capacitor to ground. 10-bit, right adjusted. The prescaler is
  // set while the ADC is disabled. The digital input buffers stay on.
  ADMUX = static_cast<uint8_t>(1U << REFS0);
  ADCSRB = 0;
  ADCSRA = static_cast<uint8_t>((1U << ADIF) | (1U << ADPS2) |
                                (1U << ADPS1));
  ADCSRA = static_cast<uint8_t>((1U << ADEN) | (1U << ADIE) |
                                (1U << ADPS2) | (1U << ADPS1));
  _startVoltage();
}

/**
 * Drives the MCU side of the pressure AND gate.
 *
 * @param on True to drive the command high.
 * @return Nothing.
 */
void AvrPumpPort::setEnable(bool on)
{
  digitalWrite(_enablePin, on ? HIGH : LOW);
}

/**
 * Drives the pressure-switch feed.
 *
 * @param on True to power the switch.
 * @return Nothing.
 */
void AvrPumpPort::setSensorSupply(bool on)
{
  digitalWrite(_sensorSupplyPin, on ? HIGH : LOW);
}

/**
 * Reads the pressure switch.
 *
 * @return True when the sense pin reads high.
 */
bool AvrPumpPort::switchIsHigh()
{
  return digitalRead(_pressurePin) == HIGH;
}

/**
 * Reads nPGD.
 *
 * @return True when the status pin reads low.
 */
bool AvrPumpPort::statusIsLow()
{
  return digitalRead(_statusPin) == LOW;
}

/**
 * Drives the green lamp.
 *
 * @param on True to light the lamp.
 * @return Nothing.
 */
void AvrPumpPort::setRunningLamp(bool on)
{
  digitalWrite(_runningLampPin, on ? HIGH : LOW);
}

/**
 * Drives the yellow lamp.
 *
 * @param on True to light the lamp.
 * @return Nothing.
 */
void AvrPumpPort::setWarningLamp(bool on)
{
  digitalWrite(_warningLampPin, on ? HIGH : LOW);
}

/**
 * Returns the latest pair and clears fresh. Starts the next pair
 * when the ADC is idle and the last start was at least 1 ms ago.
 * Does not wait for a conversion.
 *
 * @return Latest pair. Counts are unchanged when fresh is false.
 */
PumpSense AvrPumpPort::readSense()
{
  PumpSense sense;
  sense.voltageCounts = _voltageCounts;
  sense.currentCounts = _currentCounts;
  sense.fresh = _fresh;
  _fresh = false;

  if (!_begun || _stage != kStageIdle)
  {
    return sense;
  }

  const uint32_t elapsed = static_cast<uint32_t>(millis() - _lastStartMs);
  if (elapsed >= kPairIntervalMs)
  {
    _startVoltage();
  }
  return sense;
}

/**
 * ADC result entry. Forwards to the port begin() armed.
 *
 * @return Nothing.
 */
void AvrPumpPort::serviceAdcInterrupt()
{
  if (_active == nullptr)
  {
    return;
  }
  _active->_onResult();
}



// ========== Conversions ==========

/**
 * Stores one ADC result. A voltage result starts the current
 * conversion. A current result marks the pair fresh.
 *
 * @return Nothing.
 */
void AvrPumpPort::_onResult()
{
  const uint8_t low = ADCL;
  const uint16_t counts =
      static_cast<uint16_t>(low | (static_cast<uint16_t>(ADCH) << 8));
  ADCSRA |= static_cast<uint8_t>(1U << ADIF);

  if (_stage == kStageVoltage)
  {
    _voltageCounts = counts;
    _stage = kStageCurrent;
    ADMUX = static_cast<uint8_t>((1U << REFS0) | (_currentMux & 0x0F));
    ADCSRA |= static_cast<uint8_t>(1U << ADSC);
    return;
  }

  if (_stage == kStageCurrent)
  {
    _currentCounts = counts;
    _fresh = true;
    _stage = kStageIdle;
  }
}


/**
 * Starts the voltage conversion of a new pair.
 *
 * @return Nothing.
 */
void AvrPumpPort::_startVoltage()
{
  _stage = kStageVoltage;
  _lastStartMs = millis();
  ADMUX = static_cast<uint8_t>((1U << REFS0) | (_voltageMux & 0x0F));
  ADCSRA |= static_cast<uint8_t>(1U << ADIF);
  ADCSRA |= static_cast<uint8_t>(1U << ADSC);
}


// ========== Interrupt ==========

/**
 * Forwards one ADC result into the armed port.
 */
ISR(ADC_vect)
{
  AvrPumpPort::serviceAdcInterrupt();
}

#endif
