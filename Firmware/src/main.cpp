#include <Arduino.h>

#include "AvrPumpPort.h"
#include "AvrPumpStore.h"
#include "AvrTwi1Slave.h"
#include "ModuleLink.h"
#include "ModuleProtocol.h"
#include "Pump.h"


// ========== Board pins ==========

// MiniCore numbers for the ATmega328PB.
//
// Motherboard bus is schematic I2C1. It is the chip's TWI1 peripheral:
// PE0 is SDA and PE1 is SCL. MiniCore names those SDA1 and SCL1.
// Wire1 owns these pins in hardware.
//
// PB3, PB4, PB5, and PC6 are the ISP pins. This sketch does not drive
// them. PC4 and PC5 stay unused inputs. PB6 and PB7 stay inputs.
const uint8_t SDA_PIN = 23;
const uint8_t SCL_PIN = 24;
const uint8_t MOD_PIN = 3;
const uint8_t SNS_PIN = 4;

// Sensor_VCC. The pump powers this while a command is live.
const uint8_t SENSOR_VCC_PIN = 2;

// Pressure_Sensor. High means the switch is conducting.
const uint8_t PRESSURE_SENSOR_PIN = 16;

// INA186 OUT and the pump-terminal divider. ADC0 and ADC1, AVCC
// reference. AREF is only a capacitor to ground.
const uint8_t PI_SNS_PIN = 14;
const uint8_t PV_SNS_PIN = 15;

// Yellow warning LED and green pump-on LED. A high lights the LED.
const uint8_t P_WARN_PIN = 8;
const uint8_t P_ON_PIN = 9;

// MCU side of the pressure AND gate, and LM5060 nPGD.
const uint8_t PMP_EN_PIN = 25;
const uint8_t PMP_STATUS_PIN = 26;

static_assert(SDA_PIN == 23, "PE0 is motherboard SDA.");
static_assert(SCL_PIN == 24, "PE1 is motherboard SCL.");
static_assert(MOD_PIN == 3, "PD3 is MOD.");
static_assert(SNS_PIN == 4, "PD4 is SNS.");
static_assert(SENSOR_VCC_PIN == 2, "PD2 is the sensor supply.");
static_assert(PRESSURE_SENSOR_PIN == 16, "PC2 is the pressure switch.");
static_assert(PI_SNS_PIN == 14, "PC0 is pump current.");
static_assert(PV_SNS_PIN == 15, "PC1 is pump voltage.");
static_assert(P_WARN_PIN == 8, "PB0 is the yellow warning LED.");
static_assert(P_ON_PIN == 9, "PB1 is the green pump-on LED.");
static_assert(PMP_EN_PIN == 25, "PE2 is pump enable.");
static_assert(PMP_STATUS_PIN == 26, "PE3 is pump status.");


// ========== Product settings ==========

const uint16_t MODULE_TYPE = module_protocol::kTypePumpModule;

// Identity firmware bytes are board revision, then firmware revision.
const uint8_t BOARD_REVISION = 3;
const uint8_t FIRMWARE_REVISION = 1;
const uint16_t FIRMWARE_VERSION =
    static_cast<uint16_t>((static_cast<uint16_t>(BOARD_REVISION) << 8) |
                          FIRMWARE_REVISION);

// How long current may stay up while nPGD stays high. Past the
// LM5060 timers on this board: startup about 157 ms, transition
// about 72 ms, overcurrent about 85 ms.
const uint32_t PUMP_STATUS_LIMIT_MS = 300;

// How long held or running may continue after the last SET_PUMP on.
// The motherboard repeats that command about once a minute.
const uint32_t PUMP_COMMAND_LIMIT_MS = 3UL * 60UL * 1000UL;

// How long after a start the next one waits. A start is enable on
// and the switch conducting. The moment stays in RAM.
const uint32_t PUMP_RESTART_LIMIT_MS = 3000;

// A cycle opens at 300 mA and closes after 150 mA for 20 ms.
// 10000 mV is settled. A cycle shorter than 200 ms is kept in RAM
// and is written with the next longer one.
const uint16_t PUMP_ON_MILLIAMPS = 300;
const uint16_t PUMP_OFF_MILLIAMPS = 150;
const uint32_t PUMP_OFF_DEBOUNCE_MS = 20;
const uint16_t PUMP_SETTLED_MILLIVOLTS = 10000;
const uint32_t PUMP_CYCLE_MIN_MS = 200;

// 5000 mA for 60 ms trips before the LM5060 overcurrent timer.
// Below 300 mA while the terminal stays at 10 V for 1 s is an open
// load. Enable low for 100 ms with the terminal still at 10 V, or
// with current still at 300 mA, is a MOSFET that did not turn off.
const uint16_t PUMP_OVERCURRENT_MILLIAMPS = 5000;
const uint32_t PUMP_OVERCURRENT_LIMIT_MS = 60;
const uint16_t PUMP_UNDERCURRENT_MILLIAMPS = 300;
const uint32_t PUMP_UNDERCURRENT_LIMIT_MS = 1000;
const uint32_t PUMP_STUCK_ON_LIMIT_MS = 100;

// 10-bit counts at 3.300 V. 720 counts is 12000 mV. 620 counts is
// 4000 mA. mV = counts * 50 / 3. mA = counts * 6600 / 1023.
const uint16_t PUMP_MILLIVOLTS_NUM = 50;
const uint16_t PUMP_MILLIVOLTS_DEN = 3;
const uint16_t PUMP_MILLIAMPS_NUM = 6600;
const uint16_t PUMP_MILLIAMPS_DEN = 1023;


// ========== Modules ==========

AvrTwi1Slave moduleSlave;
AvrPumpPort pumpPort(PMP_EN_PIN, PMP_STATUS_PIN, P_ON_PIN, P_WARN_PIN,
                     PV_SNS_PIN, PI_SNS_PIN, SENSOR_VCC_PIN,
                     PRESSURE_SENSOR_PIN);
AvrPumpStore pumpStore;
const PumpConfig pumpConfig = {
  PUMP_STATUS_LIMIT_MS,
  PUMP_COMMAND_LIMIT_MS,
  PUMP_ON_MILLIAMPS,
  PUMP_OFF_MILLIAMPS,
  PUMP_OFF_DEBOUNCE_MS,
  PUMP_SETTLED_MILLIVOLTS,
  PUMP_CYCLE_MIN_MS,
  PUMP_MILLIVOLTS_NUM,
  PUMP_MILLIVOLTS_DEN,
  PUMP_MILLIAMPS_NUM,
  PUMP_MILLIAMPS_DEN,
  PUMP_OVERCURRENT_MILLIAMPS,
  PUMP_OVERCURRENT_LIMIT_MS,
  PUMP_UNDERCURRENT_MILLIAMPS,
  PUMP_UNDERCURRENT_LIMIT_MS,
  PUMP_STUCK_ON_LIMIT_MS,
  PUMP_RESTART_LIMIT_MS
};
Pump pump(pumpPort, pumpStore, pumpConfig);
ModuleLink moduleLink(moduleSlave, pump, MODULE_TYPE, FIRMWARE_VERSION);


// ========== Application ==========

/**
 * Drives the pump idle and starts the sense pair. Enable, the
 * sensor supply, and both lamps are low. The pressure pin is an
 * input. Then SNS goes low so the motherboard sees this module
 * seated, and MOD is an input with pull-up. The slave stays off
 * until MOD is low.
 *
 * @return Nothing.
 */
void setup()
{
  pumpPort.begin();

  pinMode(SNS_PIN, OUTPUT);
  digitalWrite(SNS_PIN, LOW);
  pinMode(MOD_PIN, INPUT_PULLUP);
}

/**
 * Samples the pump, then gates the unconfigured address on MOD.
 * A low MOD enables 0x0A. After SET_ADDRESS the link keeps that
 * address. Pump commands and the record reads run from the TWI
 * interrupt, so the sample runs with interrupts off. The sample
 * also applies the on-command age and may program one EEPROM byte.
 * This loop does not block, so the host's 5 ms MOD gate is met.
 *
 * @return Nothing.
 */
void loop()
{
  noInterrupts();
  pump.update(millis());
  interrupts();

  const bool modIsLow = digitalRead(MOD_PIN) == LOW;
  moduleLink.update(modIsLow);
}
