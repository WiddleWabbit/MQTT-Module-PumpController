# Pump

[Home](home.md) · Reference: [Pump](reference/pump.md)

## Summary

`Pump` powers the pressure sensor and drives the MCU side of the
pressure AND gate while a command is live. It keeps the two lamps
and the run record. A command on means the pipe should hold
pressure. The motor runs when enable is high and the pressure
switch conducts. Held is that same command while the motor is not
running, including the gap between starts. `nPGD` low means the
MOSFET has enhanced. Current through the shunt opens and closes a
cycle, and a cycle opens only while the motor is running.

A start is that moment enable is on and the switch conducts. The
next start waits 3 seconds. The first start after a chip reset may
happen at once. The loop does not wait. If the switch opens before
those 3 seconds, enable goes low until they have passed and the
sensor stays powered, so the switch can still be read. A run that
has already lasted 3 seconds leaves enable high when the switch
opens. Turn-off, the 3 minute age, and a latched fault drop the
supply and enable on that pass.

The first fault reason latches: slow start, overcurrent,
undercurrent, or a stuck output. The three run faults count only
while the motor should be running, and each one starts again from
zero after the pump stops. Stuck on is the output still up when
the pump should be off. The green lamp follows `nPGD`. The yellow
lamp follows fault. Held and running are both reported as on.
`GET_FAULT` reports the reason.

## Where it sits

`main.cpp` constructs `AvrPumpPort` and `AvrPumpStore`, then `Pump`
with those and the `PumpConfig` built from the product constants. It
passes the pump to `ModuleLink`. `loop()` calls `update(millis())`
with interrupts off. The link calls `turnOn`, `turnOff`, `reset`,
`state`, `readFault`, and the three record reads from the TWI
interrupt.
`setup()` calls `AvrPumpPort::begin()` before it drives `SNS_PIN`.
`begin()` holds the sensor supply off and leaves the pressure pin
an input. The pump powers that supply for a live command and reads
the pin. High means the switch conducts.

## What it creates

```text
Pump
  IPumpPort       supply, enable, the switch, nPGD, lamps, voltage and current counts
  IPumpStore      totals and the fault reason, kept across reset
```

`main.cpp` supplies `AvrPumpPort` and `AvrPumpStore`. Tests supply
`FakePumpPort` and `FakePumpStore`.

## One update

```text
update(nowMs)
  load the store the first time
  sample the switch, nPGD, and the sense pair when a new one is ready
    open a cycle at 300 mA during a start
    track peaks and soft-start
    close the cycle after 150 mA for the off debounce
  a start is enable on and the switch conducting, at most once every 3 seconds
  slow start, overcurrent, and undercurrent only during that start
  stuck on when the pump should be off and the output stays up
  on-command age: held or running turns off
  supply on for held or running; enable when a start is allowed
  green from nPGD; yellow from fault
  program at most one changed totals byte, or the fault byte
```

`turnOn` from off powers the sensor, stores the command time, and
samples the switch. A conducting switch is running when a start is
allowed, and held while the restart gap is still open. An open
switch is held. Both are reported as on. A later `turnOn` while
held or running stores the command time again and leaves the open
cycle alone. `turnOff` from held or running drops the supply and
enable and closes an open cycle. `turnOn` and `turnOff` leave a
fault latched. `reset` returns to off from any phase, drops the
supply, and keeps the totals and the last start time. A later
`turnOn` is accepted.

The switch opening returns running to held. The supply stays on.
Enable goes low when the run is shorter than 3 seconds, and stays
high when the run has already lasted that long. An open cycle waits
for the shunt to close. Current that falls while `nPGD` stays low
closes the cycle and leaves the green lamp on. The green lamp
follows `nPGD`. An open switch with the terminal down is not a run
fault. The terminal still at 10 V, or current still at 300 mA, for
100 ms is stuck on.

## What is stored, and who reads it

The phase, the on-command time, the last start time, the open or
last cycle, and the totals live in RAM. The last start time
survives turn-off, the command age, and `reset`. A chip reset
forgets it. The sensor supply, enable, the switch sample, and the
lamps are driven again each pass. A chip reset starts from off
with the supply held low. `state()` returns `0` off, `1` on,
or `2` fault. The three record reads fill `GET_PUMP_NOW`,
`GET_PUMP_CYCLE`, and `GET_PUMP_TOTALS`. The host reads those
replies.

Totals for a cycle of at least `PUMP_CYCLE_MIN_MS` are written to the
store, one changed byte per `update`. A shorter cycle stays in RAM
until a later long cycle saves the image. After a chip reset the cycle
detail is gone. The counts, lifetime peaks, failed starts, and last
run seconds come back from the store on the first `update`.

The latched reason is byte 224. A chip reset loads it and comes back
faulted, with enable low and the yellow lamp on. `reset()` clears the
RAM fault immediately. The next `update` writes `0` to that byte, and
that pass does not also program a totals byte. A chip reset before
that write comes back faulted.

## See also

- [Pump reference](reference/pump.md) — states, the record, tests.
- [Module link](module-link.md)
- [Architecture](architecture.md)
