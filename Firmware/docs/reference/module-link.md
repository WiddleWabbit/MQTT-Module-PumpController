# Module link reference

[Home](../home.md) · Guide: [Module link](../module-link.md)

## Purpose

Slave side of the module protocol for one pump module. It accepts an
address while MOD is low, then identifies as the type and firmware
version it was given, with protocol version 1.

Frame layout, CRC-8/SMBus, and command bytes are in
`lib/Interfaces/ModuleProtocol.h`. If this page and that header
disagree, the header wins.

## Classes

`ModuleLink(IModuleSlavePort& port, Pump& pump, uint16_t typeId, uint16_t firmwareVersion)`
binds the port and the pump, and registers the master-write handler.
The slave stays off. Copy and assignment are deleted.

`update(bool modIsLow)` is the call `loop` makes.

The port methods the link uses are `enable`, `disable`, `setAddress`,
`setReply`, and `setMasterWriteHandler`. `setReply` copies the bytes
before it returns.

## States

`kUnconfiguredAddress` is `0x0A`.

```text
boot, MOD high          slave off; stored address is 0x0A
MOD low                 enable 0x0A once
MOD low again           no second enable
MOD high, no address    disable once
SET_ADDRESS accepted    setAddress(new); stay enabled; assigned
MOD high after that     stay enabled at the new address
```

## Sequences

A master write is checked in this order:

1. A null buffer, or fewer than `kMinFrameBytes` (3), replies `BadLength`.
2. The length byte must be from 2 through `2 + kMaxPayload`, and the buffer size must be that length plus one. Otherwise `BadLength`.
3. CRC-8/SMBus over the bytes the length covers must match the CRC byte. Otherwise `BadCrc`, and the address stays as it is.
4. The command runs.

A reply is `kMaxFrameBytes` (19) long. The real frame comes first. The
rest is `0xFF`. `SET_ADDRESS`, accepted or refused as an address, queues
no reply.

On the AVR the handler runs from the TWI interrupt. On the desktop,
`FakeModuleSlavePort::deliver` calls it. It finishes inside
`kClockStretchMaxMs`.

## Commands

| Command | When | Result |
| --- | --- | --- |
| `PING` | empty payload | status `Ok`, empty payload. Worked reply starts `02 00 2A` |
| `PING` | any payload | `BadLength` |
| `GET_IDENTITY` | empty payload | type, protocol 1, firmware version |
| `GET_IDENTITY` | any payload | `BadLength` |
| `GET_FAULT` | empty payload | `Ok` and 2 bytes: reason, then index. Reason 0 is no fault. This pump's index is 0. Does not refresh the on-command age |
| `GET_FAULT` | any payload | `BadLength`. The pump is unchanged |
| `SET_ADDRESS` | enabled, not yet assigned, one payload byte, address `0x10`–`0x6F` | `setAddress`, no reply. Slot 1 is `03 03 10 F2` |
| `SET_ADDRESS` | payload length is not 1 | `BadLength`, no commit |
| `SET_ADDRESS` | disabled, already assigned, or address outside `0x10`–`0x6F` | no reply, no commit |
| `GET_PUMP_STATE` | empty payload | `Ok` and one state byte. See the [pump reference](pump.md). This read does not refresh the on-command age |
| `GET_PUMP_STATE` | any payload | `BadLength`. The pump is unchanged |
| `SET_PUMP` | one byte, `0` or `1` | `Ok` and the state byte. Off drops the sensor supply and enable. On powers the supply and holds enable when a start is allowed. Inside the restart gap enable stays low. A further on refreshes the on-command age. A fault stays faulted. The gap is on the [pump reference](pump.md) |
| `SET_PUMP` | empty, two bytes, or a byte other than `0` or `1` | `BadLength`. The pump is unchanged |
| `RESET_PUMP` | empty payload | clears a fault, drops the sensor supply, and drops enable. The last start time stays, so a following on inside the gap leaves enable low. `Ok` and the state byte |
| `RESET_PUMP` | any payload | `BadLength`. The pump is unchanged |
| `GET_PUMP_NOW` | empty payload | `Ok` and 8 bytes. See the layout below. Does not refresh the on-command age |
| `GET_PUMP_NOW` | any payload | `BadLength`. The pump is unchanged |
| `GET_PUMP_CYCLE` | empty payload | `Ok` and 16 bytes. The open cycle, else the last one that closed, else zeros |
| `GET_PUMP_CYCLE` | any payload | `BadLength`. The pump is unchanged |
| `GET_PUMP_TOTALS` | empty payload | `Ok` and 16 bytes. Lifetime counts. Peaks move while a cycle is still open |
| `GET_PUMP_TOTALS` | any payload | `BadLength`. The pump is unchanged |
| any other command, including `ECHO` and `GET_SENSOR_COUNT` | | `UnknownCmd` |

Identity payload, big-endian: type high, type low, `kProtocolVersion`,
firmware high, firmware low. `kIdentityPayloadLen` is 5. The sketch
passes board revision 3 and firmware revision 1, packed as
`0x0301`. For `kTypePumpModule` and protocol 1 the worked frame is
`07 00 03 00 01 03 01 E6`. The desktop identity test still uses
firmware `0x0001`, frame `07 00 03 00 01 00 01 D9`.

`GET_FAULT` reasons for this pump are slow start `1`, overcurrent
`2`, undercurrent `3`, and stuck on `4`. The rules are on the
[pump reference](pump.md).

`GET_PUMP_NOW` is 8 bytes, big-endian:

| Offset | Field |
| --- | --- |
| 0 | Phase. `0` off, `1` held, `2` running, `3` fault |
| 1 | Flags. Bit 0 `nPGD` low (`0x01`). Bit 1 enable high (`0x02`). Bit 2 a completed cycle since the last entry to off (`0x04`). Bit 3 the pressure switch pin high (`0x08`) |
| 2-3 | Millivolts now |
| 4-5 | Milliamps now |
| 6-7 | Open-cycle run seconds, or 0 |

The enable flag follows the driven enable output. The switch flag follows the pin, including after the supply has dropped while the pin is still high.

`GET_PUMP_CYCLE` is 16 bytes. Each field is a big-endian `u16`, in
order: peak millivolts, minimum millivolts after power-good (0 until
then), peak milliamps, average millivolts, average milliamps,
soft-start milliseconds (0 if never settled), power-good milliseconds
(0 until `nPGD` goes low), run seconds.

`GET_PUMP_TOTALS` is 16 bytes, big-endian: completed cycles (`u32`),
total conducting seconds (`u32`), lifetime peak millivolts (`u16`),
lifetime peak milliamps (`u16`), failed starts (`u16`), last completed
run seconds (`u16`).

A 16-byte payload uses length field 18. The CRC is the last byte of
the 19-byte reply, so that reply has no `0xFF` pad. A held sample at
720 voltage counts and 620 current counts, the switch open and
`nPGD` still high, is now `0A 00 01 02 2E E0 0F A0 00 00 10`. The
cycle stays closed, so the cycle reply and the totals reply are both
`12 00` followed by sixteen `00` bytes and CRC `FA`. Field meanings
are on the [pump reference](pump.md).

`SET_ADDRESS` commits from the stop callback, before the motherboard
releases MOD. A later `SET_ADDRESS` is ignored. `0x00` is not an
assignable address. `isAssignableAddress` accepts `kMinAssignedAddress`
through `kMaxAssignedAddress`.

## Errors

| Status | Constant | When |
| --- | --- | --- |
| `Ok` | `kStatusOk` (`0x00`) | PING, identity, or a pump command |
| `BadCrc` | `kStatusBadCrc` (`0x01`) | CRC byte does not match |
| `UnknownCmd` | `kStatusUnknownCmd` (`0x02`) | Command this type does not implement |
| `BadLength` | `kStatusBadLength` (`0x03`) | Short frame, length mismatch, or a payload length the command rejects |

A refused `SET_ADDRESS` leaves the address in place and queues no
status. The header also defines `Busy` and `Unsupported`. This link
does not send them.

## Configuration

`typeId` and `firmwareVersion` are constructor arguments. The sketch
passes `MODULE_TYPE` and `FIRMWARE_VERSION`, listed on the
[architecture reference](architecture.md). `GET_IDENTITY` reports the
values it was given.

## Tests

`test/test_desktop/test_module_link.cpp` drives `FakeModuleSlavePort`.

| Test | Path |
| --- | --- |
| `testCrc8SmbusCheckValue` | ASCII `123456789` returns `0xF4` |
| `testBootWithModHighLeavesSlaveDisabled` | MOD high at boot leaves the slave off |
| `testModLowEnablesUnconfiguredAddressAndModHighDisables` | `0x0A` follows MOD until assignment; a second call does not enable or disable again |
| `testPingReplyMatchesWorkedFrame` | `02 00 2A` and 19-byte `0xFF` pad |
| `testIdentityReportsPumpModule` | Type `0x0300`, protocol 1, firmware 1, CRC `0xD9` |
| `testSuppliedFirmwareVersion` | Identity uses the constructor values (`0x1234`, firmware 2) |
| `testSetAddressCommitsAndSurvivesModHigh` | Request `03 03 10 F2`. A write while off does not commit. Then commit `0x10`, ignore `0x11`, stay on after MOD rises, and still answer PING |
| `testSetAddressAcceptsTopOfRange` | `0x6F` commits and queues no reply |
| `testSetAddressRejectsBadCrcAndIllegalAddresses` | Bad CRC, `0x00`, `0x0A`, and `0x70` stay at `0x0A` |
| `testUnknownCommandAndMalformedFrames` | `ECHO`, `GET_SENSOR_COUNT`, truncated frame, extra byte, bad CRC, PING with a payload, empty `SET_ADDRESS` |
| `testEnumerationSequence` | PING, assign `0x10`, MOD high, PING, identity |
| `testGetPumpStateWhenOff` | `GET_PUMP_STATE` is `Ok` and off. Enable stays low |
| `testGetPumpStateRejectsPayload` | A payload is `BadLength`. The pump stays off |
| `testSetPumpOnAndOff` | `SET` on powers the supply and holds enable. `SET` off drops both |
| `testSetPumpRejectsBadPayload` | Fault, empty, and two-byte `SET` payloads are `BadLength` |
| `testSetPumpWhileFaultedStaysFault` | `SET` on or off while faulted returns fault and leaves enable low |
| `testResetClearsFault` | `RESET` returns off. A later `SET` on, once the restart gap has passed, runs |
| `testResetRejectsPayload` | A payload is `BadLength` and the fault stays |
| `testStartTimeoutReportsFault` | `GET` during the loaded window is on, green off. After the limit it is fault, yellow on |
| `testRunningReportsOnAndGreen` | `SET` on with `nPGD` low reports on and lights green |
| `testRepeatedSetOnRefreshesCommandAge` | A second `SET` on does not call `setEnable`. The pump stays on until the command age after that second command. Green stays on while `nPGD` stays low |
| `testPollAndResetDoNotRefreshCommandAge` | `PING` and `GET_PUMP_STATE` leave the command age on the last `SET` on. `RESET` from on returns off and leaves green on while `nPGD` stays low |
| `testGetPumpRecordsWhenIdle` | The three record reads before a sample are zeros. Now is 8 bytes. Cycle and totals are 16 |
| `testGetPumpNowReportsHeldSample` | A held 12000 mV / 4000 mA sample with the switch open. The cycle and the lifetime peaks stay zero |
| `testGetPumpRecordsRejectPayload` | A payload on any record read is `BadLength`. The pump stays off |
| `testGetPumpRecordsDoNotRefreshCommandAge` | The three reads, including a rejected one, leave the command age on the last `SET` on |
| `testGetFaultWhenIdle` | `GET_FAULT` before a fault is reason 0 and index 0 |
| `testGetFaultReportsSlowStart` | A loaded start that misses power-good reports slow start |
| `testGetFaultRejectsPayload` | A payload is `BadLength`. The pump stays off |
| `testGetFaultDoesNotRefreshCommandAge` | `GET_FAULT`, including a rejected one, leaves the command age on the last `SET` on |

Pump state-machine cases are on the [pump reference](pump.md).
`test_module_link.cpp` calls `runPumpTests()`.

```text
C:\Users\Nathan\.platformio\penv\Scripts\platformio.exe test -e native
```

## Source

- `lib/Logic/ModuleLink.h`
- `lib/Logic/ModuleLink.cpp`
- `test/test_desktop/test_module_link.cpp`
- `test/test_desktop/fakes/FakeModuleSlavePort.h`
- `test/test_desktop/fakes/FakePumpPort.h`
- `test/test_desktop/fakes/FakePumpStore.h`
