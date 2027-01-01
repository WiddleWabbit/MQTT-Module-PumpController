# MQTT Module Pump Controller

*This Module is in testing and not fully tested.*

Module for the [MQTT Modular Controller Board](https://github.com/WiddleWabbit/MQTT-ModularControllerBoard). Controls and powers a single small 12 V pump.

## Features

- ATmega328PB microcontroller
- I²C communication with motherboard on TWI1 (PE0 SDA, PE1 SCL)
- N-channel MOSFET + LM5060 high-side driver for pump control
- Overvoltage, undervoltage, and overcurrent protection
- Flyback diode, TVS, and filtering on pump output
- Green LED (pump running) and yellow LED (fault)
- ISP programming on the module header (RESET, MISO, SCK, MOSI)
- Adjustable passives for different pumps
- Maximum continuous pump current: 5 A

## Architecture

### Core Components

- **Microcontroller**: ATmega328PB, 8 MHz internal oscillator. The crystal pins are open
- **Pump Driver**: N-channel MOSFET paired with LM5060
- **Maximum Pump Current**: 5 A continuous
- **Programming**: ISP on the module header. The firmware does not drive RESET, MISO, SCK, or MOSI. Those pins are only for the programmer. Brown-out is 2.7 V and EEPROM is kept across chip erase

### Protection (LM5060)

- **Overvoltage**: Triggers at 15.6 V (rising), releases at 13.7 V (falling)
- **Undervoltage**: Triggers at 9.3 V (falling), releases at 10.5 V (rising)
- **Overcurrent**: Fault threshold ~5.69 A
- **Timing**:
  - Startup threshold: ~157 ms
  - Transition threshold: ~72 ms
  - Overcurrent threshold: ~85 ms

### Output Protection

- Flyback diode across pump screw terminals
- TVS diode on output
- Filtering and smoothing capacitors
- 0 Ω resistor on output line (for testing / future provision)

### Pin Mapping (ATmega328PB)

| Function | Port |
| --- | --- |
| Sensor supply | PD2 |
| MOD | PD3 |
| SNS | PD4 |
| Yellow lamp | PB0 |
| Green lamp | PB1 |
| Current sense | PC0 |
| Voltage sense | PC1 |
| Pressure sense | PC2 |
| SDA | PE0 |
| SCL | PE1 |
| Pump enable | PE2 |
| Power-good | PE3 |

PC4 and PC5 are unused inputs. PB3 (MOSI), PB4 (MISO), PB5 (SCK), and PC6 (RESET) are the ISP pins. The firmware leaves them alone.

### Communication

- I²C on TWI1 (PE0 SDA, PE1 SCL) to the motherboard
- Motherboard sense (SNS) and MOD connected as listed above

### Indicators

- Green LED: Pump running
- Yellow LED: Fault condition

## Setup and Build

**Firmware**: [Firmware/README.md](Firmware/README.md).

**Programming**:
- ISP on the module header, through an Arduino as ISP
- Burn fuses with `pio run -e fuses_bootloader -t fuses`
- Upload with `pio run -e Upload_ISP -t upload`

**Hardware Notes**:
- Capacitors and resistors may be adjusted for different pumps
- Pump must not exceed 5 A continuous current on current configuration
- Conforms to the modular controller board 2x10 header interface

## Repository Contents

- KiCad schematic and PCB files
- Project configuration
- Backups folder
- Outputs folder

# First Run

### Terminal
docker exec -u root -it <containerID> chown -R 1000:1000 /home/dev/.config/gh /home/dev/.config/git /home/dev/.grok

### Inside Container
git config --global --add safe.directory /workspaces/MQTT-Module-PumpController
gh auth login
git config --global user.name "Your Name"
git config --global user.email "you@example.com"
grok 

## License

This documentation is part of the MQTT-Module-PumpController project and is licensed under the CERN Open Hardware Licence Version 2 - Permissive (CERN-OHL-P-2.0).  
You may redistribute and modify this documentation under the terms of the CERN-OHL-P-2.0.  
This documentation is distributed WITHOUT ANY EXPRESS OR IMPLIED WARRANTY, INCLUDING OF MERCHANTABILITY, SATISFACTORY QUALITY AND FITNESS FOR A PARTICULAR PURPOSE. See the CERN-OHL-P-2.0 for applicable conditions.