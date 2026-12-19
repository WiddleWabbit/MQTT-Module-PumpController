# Architecture reference

[Home](../home.md) · Guide: [Architecture](../architecture.md)

## Purpose

`src/main.cpp` wires this daughterboard. It owns the pins and the
product settings, constructs the adapters, the pump, and the link,
and calls each once per pass.

## Classes

`setup` calls `pumpPort.begin()`, which drives enable and both lamps
low, holds `SENSOR_VCC_PIN` low, leaves `PRESSURE_SENSOR_PIN` and
`nPGD` as inputs, and starts the first sense pair. `setup` then
drives `SNS_PIN` and configures `MOD_PIN`. `loop` samples `pump` with
interrupts off, reads `MOD_PIN`, and calls `ModuleLink::update`. The
objects are `moduleSlave` (`AvrTwi1Slave`), `pumpPort`
(`AvrPumpPort`), `pumpStore` (`AvrPumpStore`), `pump` (`Pump`), and
`moduleLink` (`ModuleLink`).

## States

The sketch has no mode of its own. Listening, assignment, and replies
are the link's states, on the [module link reference](module-link.md).

## Sequences

1. Construction registers the master-write handler. The slave stays off. The pump phase is off. The constructor does not drive pins.
2. `setup` calls `pumpPort.begin()`. Enable and both lamps go low. `SENSOR_VCC_PIN` is an output held low. `PRESSURE_SENSOR_PIN` is an input with no pull-up. `PMP_STATUS_PIN` is an input. The first voltage conversion starts.
3. `setup` sets `SNS_PIN` as an output driven low and sets `MOD_PIN` as an input with pull-up.
4. Each `loop` calls `pump.update(millis())` with interrupts off. That call may program one changed EEPROM byte. It then reads `MOD_PIN` and calls the link. Both calls return without waiting.

The host holds MOD low for `kModGateMaxMs` (5 ms). Because `loop` does
not block, the unconfigured address is enabled on the pass that sees
MOD low.

## Errors

Protocol status bytes come from the link. A handler that runs in the
TWI interrupt finishes inside `kClockStretchMaxMs` (40 ms). Both limits
are in `ModuleProtocol.h`.

## Configuration

Declared in `src/main.cpp`.

| Constant | Value | Port | Role |
| --- | --- | --- | --- |
| `SDA_PIN` | 23 | PE0 | Motherboard SDA, schematic I2C1, TWI1. `Wire1` takes no pin argument |
| `SCL_PIN` | 24 | PE1 | Motherboard SCL, schematic I2C1, TWI1. `Wire1` takes no pin argument |
| `MOD_PIN` | 3 | PD3 | Enumeration select, input pull-up |
| `SNS_PIN` | 4 | PD4 | Seated detect, driven low |
| `SENSOR_VCC_PIN` | 2 | PD2 | Sensor supply, net `Sensor_VCC`. Output. Idle low. High while held or running |
| `PRESSURE_SENSOR_PIN` | 16 | PC2 | Pressure switch, net `Pressure_Sensor`. Input, no pull-up. High means conducting |
| `PI_SNS_PIN` | 14 | PC0 | INA186 OUT. ADC0. Pump current |
| `PV_SNS_PIN` | 15 | PC1 | Pump-terminal divider. ADC1 |
| `P_WARN_PIN` | 8 | PB0 | Yellow warning lamp. High lights it. On while faulted |
| `P_ON_PIN` | 9 | PB1 | Green run lamp. High lights it. Follows `nPGD` low |
| `PMP_EN_PIN` | 25 | PE2 | MCU side of the pressure AND gate. High while a start is allowed. Low during the restart gap, and while off or faulted |
| `PMP_STATUS_PIN` | 26 | PE3 | LM5060 `nPGD`. Low means the switch has enhanced |
| `MODULE_TYPE` | `kTypePumpModule` | | Reported by `GET_IDENTITY` |
| `BOARD_REVISION` | 3 | | High byte of `GET_IDENTITY` firmware |
| `FIRMWARE_REVISION` | 1 | | Low byte of `GET_IDENTITY` firmware. The pair is `0x0301` |
| `PUMP_STATUS_LIMIT_MS` | 300 | | How long current may stay up while `nPGD` stays high |
| `PUMP_COMMAND_LIMIT_MS` | 180000 | | How long held or running may continue after the last `SET_PUMP` on |
| `PUMP_RESTART_LIMIT_MS` | 3000 | | How long after a start the next one waits. The moment stays in RAM |

The sense scale and the cycle thresholds are on the
[pump reference](pump.md).

`kTypePumpModule` is `0x0300` in `ModuleProtocol.h`. MiniCore names
PE0 `SDA1` and PE1 `SCL1`. PC4 and PC5 have no constants and stay
inputs. PB3 (MOSI), PB4 (MISO), PB5 (SCK), and PC6 (reset) are the
ISP pins. The sketch does not drive them.

The image is an ATmega328PB at 8 MHz from the internal oscillator.
PB6 and PB7 are open. `Upload_ISP` programs it with stk500v1 at
19200 on COM3. `fuses_bootloader` sets no bootloader, brown-out
2.7 V, and EEPROM save. The reset pin stays reset, SPI programming
stays enabled, and the watchdog is not started by the fuses. Those
commands are in the firmware `README.md`.

## Tests

Desktop cases and the command that runs them are on the
[pump reference](pump.md) and the
[module link reference](module-link.md).

The image build is:

```text
pio run -e Upload_ISP
```

That environment does not run the desktop tests. The TWI interrupt
path is not executed on the desktop.

## Source

- `src/main.cpp`
- `lib/Drivers/AvrPumpPort.h`
- `lib/Drivers/AvrPumpStore.h`
- `lib/Logic/Pump.h`
- `platformio.ini`

Sources in a library root are compiled when one of its headers is
included. `platformio.ini` does not list `lib_deps` for that reason.
