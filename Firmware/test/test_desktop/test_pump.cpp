#include <unity.h>

#include "ModuleProtocol.h"
#include "Pump.h"
#include "fakes/FakePumpPort.h"
#include "fakes/FakePumpStore.h"

namespace
{

constexpr uint32_t kLimitMs = 300;
constexpr uint32_t kCommandLimitMs = 3UL * 60UL * 1000UL;
constexpr uint32_t kRestartLimitMs = 3000;
constexpr uint32_t kFiveMinuteRunMs = 5UL * 60UL * 1000UL;
constexpr uint16_t kFaultAddress = 224;
constexpr uint16_t kLoadedCounts = 620;
constexpr uint16_t kTwelveVoltCounts = 720;
constexpr uint16_t kTenVoltCounts = 600;
constexpr uint16_t kRampCounts = 100;

/**
 * Product scale and limits. A test overrides a field when the
 * constructor argument is what it is checking.
 *
 * @param statusLimitMs Load-fault window.
 * @param commandLimitMs On-command age.
 * @param restartLimitMs Gap after a start before the next one.
 * @return Settings copied into the pump.
 */
PumpConfig makeConfig(uint32_t statusLimitMs, uint32_t commandLimitMs,
                      uint32_t restartLimitMs = kRestartLimitMs)
{
  PumpConfig config;
  config.statusLimitMs = statusLimitMs;
  config.commandLimitMs = commandLimitMs;
  config.onMilliamps = 300;
  config.offMilliamps = 150;
  config.offDebounceMs = 20;
  config.settledMillivolts = 10000;
  config.cycleMinMs = 200;
  config.millivoltsNum = 50;
  config.millivoltsDen = 3;
  config.milliampsNum = 6600;
  config.milliampsDen = 1023;
  config.overcurrentMilliamps = 5000;
  config.overcurrentLimitMs = 60;
  config.undercurrentMilliamps = 300;
  config.undercurrentLimitMs = 1000;
  config.stuckOnLimitMs = 100;
  config.restartLimitMs = restartLimitMs;
  return config;
}

/**
 * One pump and the fakes it drives.
 */
struct Rig
{
  FakePumpPort port;
  FakePumpStore store;
  Pump pump;

  /**
   * Builds a pump with the given limits and the product scale.
   *
   * @param limitMs Load-fault window.
   * @param commandLimitMs On-command age.
   * @param restartLimitMs Gap after a start before the next one.
   */
  explicit Rig(uint32_t limitMs = kLimitMs,
               uint32_t commandLimitMs = kCommandLimitMs,
               uint32_t restartLimitMs = kRestartLimitMs)
    : pump(port, store, makeConfig(limitMs, commandLimitMs, restartLimitMs))
  {
  }
};

/**
 * Supply off, enable low, yellow off, state off. The green lamp
 * follows power-good and is not part of this check.
 *
 * @param rig Pump under test.
 * @return Nothing.
 */
void expectIdle(const Rig& rig)
{
  TEST_ASSERT_FALSE(rig.port.sensorSupply);
  TEST_ASSERT_FALSE(rig.port.enable);
  TEST_ASSERT_FALSE(rig.port.warningLamp);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpStateOff, rig.pump.state());
}

/**
 * Supply on, enable on, phase held, yellow off, state on.
 * The green lamp follows power-good.
 *
 * @param rig Pump under test.
 * @return Nothing.
 */
void expectHeld(const Rig& rig)
{
  uint8_t now[8];
  rig.pump.readNow(now);
  TEST_ASSERT_TRUE(rig.port.sensorSupply);
  TEST_ASSERT_TRUE(rig.port.enable);
  TEST_ASSERT_FALSE(rig.port.warningLamp);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpPhaseHeld, now[0]);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpStateOn, rig.pump.state());
}

/**
 * Supply on, enable low, phase held, yellow off, state on.
 * The enable flag is clear. The switch flag is not part of this check.
 *
 * @param rig Pump under test.
 * @return Nothing.
 */
void expectGap(const Rig& rig)
{
  uint8_t now[8];
  rig.pump.readNow(now);
  TEST_ASSERT_TRUE(rig.port.sensorSupply);
  TEST_ASSERT_FALSE(rig.port.enable);
  TEST_ASSERT_FALSE(rig.port.warningLamp);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpPhaseHeld, now[0]);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpStateOn, rig.pump.state());
  TEST_ASSERT_EQUAL_UINT8(
      0, now[1] & module_protocol::kPumpFlagEnableHigh);
}

/**
 * Supply on, enable on, phase running, yellow off, state on.
 * The green lamp follows power-good, so soft-start can be running
 * with that lamp off.
 *
 * @param rig Pump under test.
 * @return Nothing.
 */
void expectRunning(const Rig& rig)
{
  uint8_t now[8];
  rig.pump.readNow(now);
  TEST_ASSERT_TRUE(rig.port.sensorSupply);
  TEST_ASSERT_TRUE(rig.port.enable);
  TEST_ASSERT_FALSE(rig.port.warningLamp);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpPhaseRunning, now[0]);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpStateOn, rig.pump.state());
}

/**
 * Supply off, enable low, yellow on, state fault. The green lamp
 * follows power-good.
 *
 * @param rig Pump under test.
 * @return Nothing.
 */
void expectFault(const Rig& rig)
{
  TEST_ASSERT_FALSE(rig.port.sensorSupply);
  TEST_ASSERT_FALSE(rig.port.enable);
  TEST_ASSERT_TRUE(rig.port.warningLamp);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpStateFault, rig.pump.state());
}

/**
 * Enable low, yellow on, and the given reason. Index is 0.
 *
 * @param port Port the pump drives.
 * @param pump Pump under test.
 * @param reason Fault code expected from readFault.
 * @return Nothing.
 */
void expectFaulted(const FakePumpPort& port, const Pump& pump,
                   uint8_t reason)
{
  TEST_ASSERT_FALSE(port.sensorSupply);
  TEST_ASSERT_FALSE(port.enable);
  TEST_ASSERT_TRUE(port.warningLamp);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpStateFault, pump.state());
  uint8_t fault[2];
  pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(reason, fault[0]);
  TEST_ASSERT_EQUAL_UINT8(0, fault[1]);
}

/**
 * Samples a loaded pump and arms the load-fault window at nowMs.
 * nPGD stays high. The arming sample does not fault.
 *
 * @param rig Pump under test.
 * @param nowMs Sample time. turnOn uses the same stamp.
 * @return Nothing.
 */
void armLoaded(Rig& rig, uint32_t nowMs)
{
  rig.port.currentCounts = kLoadedCounts;
  rig.port.switchHigh = true;
  rig.pump.update(nowMs);
  rig.pump.turnOn();
  rig.pump.update(nowMs);
}

/**
 * Runs at 12 V and 4000 mA with nPGD low, then drops the load and
 * raises nPGD. The sample at stopMs has the switch open and the
 * terminal down. stopMs is at least the 20 ms off debounce. A
 * stopMs at or after the restart limit leaves enable high.
 *
 * @param rig Pump under test.
 * @param stopMs Sample that completes the pressure stop.
 * @return Nothing.
 */
void runThenPressureStop(Rig& rig, uint32_t stopMs)
{
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.statusLow = true;
  rig.port.switchHigh = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);

  const uint32_t fallMs = stopMs - 20;
  rig.pump.update(fallMs);
  rig.port.currentCounts = 0;
  rig.port.voltageCounts = 0;
  rig.port.statusLow = false;
  rig.port.switchHigh = false;
  rig.pump.update(fallMs);
  rig.pump.update(stopMs);
}

/**
 * Programs one changed byte per call until a queued save can finish.
 *
 * @param pump Pump whose store is being flushed.
 * @param nowMs Stamp kept inside the command age.
 * @return Nothing.
 */
void flushStore(Pump& pump, uint32_t nowMs)
{
  for (uint8_t step = 0; step < 40; ++step)
  {
    pump.update(nowMs);
  }
}

/**
 * Reads a big-endian uint16.
 *
 * @param bytes Two bytes, high first.
 * @return Host value.
 */
uint16_t readBeU16(const uint8_t* bytes)
{
  return static_cast<uint16_t>(
      (static_cast<uint16_t>(bytes[0]) << 8) | bytes[1]);
}

/**
 * Reads a big-endian uint32.
 *
 * @param bytes Four bytes, high first.
 * @return Host value.
 */
uint32_t readBeU32(const uint8_t* bytes)
{
  return (static_cast<uint32_t>(bytes[0]) << 24) |
         (static_cast<uint32_t>(bytes[1]) << 16) |
         (static_cast<uint32_t>(bytes[2]) << 8) |
         static_cast<uint32_t>(bytes[3]);
}

/**
 * Copies the three record payloads.
 *
 * @param pump Pump to read.
 * @param nowPayload Eight-byte destination.
 * @param cyclePayload Sixteen-byte destination.
 * @param totalsPayload Sixteen-byte destination.
 * @return Nothing.
 */
void readRecords(const Pump& pump, uint8_t* nowPayload, uint8_t* cyclePayload,
                 uint8_t* totalsPayload)
{
  pump.readNow(nowPayload);
  pump.readCycle(cyclePayload);
  pump.readTotals(totalsPayload);
}

}

/**
 * Status high at boot leaves the switch off. A later high does too.
 *
 * @return Nothing.
 */
void testBootWithStatusHighStaysOff()
{
  Rig rig;

  expectIdle(rig);
  rig.pump.update(0);
  expectIdle(rig);
  rig.pump.update(100000);
  expectIdle(rig);
}

/**
 * turnOn with no current reports on and holds both lamps off.
 * The old nPGD-only limit does not fault that hold.
 *
 * @return Nothing.
 */
void testZeroCurrentStaysHeldPastTheLimit()
{
  Rig rig;
  rig.pump.update(1000);
  rig.pump.turnOn();

  expectHeld(rig);
  rig.pump.update(1000 + kLimitMs - 1);
  expectHeld(rig);
  rig.pump.update(1000 + kLimitMs + 5000);
  expectHeld(rig);
}

/**
 * A second turnOn while the load window is running does not move
 * it and does not call setEnable.
 *
 * @return Nothing.
 */
void testSecondTurnOnDoesNotRestartTheWindow()
{
  Rig rig;
  armLoaded(rig, 1000);
  const uint32_t writes = rig.port.enableWrites;

  rig.pump.turnOn();

  TEST_ASSERT_EQUAL_UINT32(writes, rig.port.enableWrites);
  rig.pump.update(1000 + kLimitMs - 1);
  expectRunning(rig);
  rig.pump.update(1000 + kLimitMs);
  expectFault(rig);
}

/**
 * Power-good during soft-start lights the green lamp. The phase
 * is already running because the switch conducts.
 *
 * @return Nothing.
 */
void testStatusLowDuringStartTurnsGreenOn()
{
  Rig rig;
  rig.port.switchHigh = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  expectRunning(rig);
  TEST_ASSERT_FALSE(rig.port.runningLamp);

  rig.port.statusLow = true;
  rig.pump.update(1);

  expectRunning(rig);
  TEST_ASSERT_TRUE(rig.port.runningLamp);
}

/**
 * Loaded current with nPGD still high at the limit latches a fault.
 * A later low stays faulted, with enable held low and the yellow
 * lamp on.
 *
 * @return Nothing.
 */
void testStatusHighThroughLimitFaults()
{
  Rig rig;
  armLoaded(rig, 0);

  rig.pump.update(kLimitMs);

  expectFault(rig);
  rig.port.statusLow = true;
  rig.pump.update(kLimitMs + 1000);
  expectFault(rig);
}

/**
 * The last millisecond before the limit is still running.
 *
 * @return Nothing.
 */
void testLimitBoundary()
{
  Rig rig;
  armLoaded(rig, 1000);

  rig.pump.update(1000 + kLimitMs - 1);
  expectRunning(rig);
  rig.pump.update(1000 + kLimitMs);
  expectFault(rig);
}

/**
 * One sample at the limit only arms the window. The next full
 * window is what faults.
 *
 * @return Nothing.
 */
void testUnarmedLimitSampleDoesNotFault()
{
  Rig rig;
  rig.pump.update(0);
  rig.port.currentCounts = kLoadedCounts;
  rig.port.switchHigh = true;
  rig.pump.turnOn();

  rig.pump.update(kLimitMs);
  expectRunning(rig);
  rig.pump.update(kLimitMs + kLimitMs);
  expectFault(rig);
}

/**
 * A conducting switch at turnOn is running. Power-good has not
 * arrived, so the green lamp stays off. A second turnOn stays.
 *
 * @return Nothing.
 */
void testSwitchHighAtTurnOnIsRunning()
{
  Rig rig;
  rig.pump.update(0);
  rig.port.switchHigh = true;

  rig.pump.turnOn();

  expectRunning(rig);
  TEST_ASSERT_FALSE(rig.port.runningLamp);
  rig.pump.turnOn();
  expectRunning(rig);
}

/**
 * A loaded high that returns low inside the run window stays on.
 * The next high window starts again, and a full window then faults.
 *
 * @return Nothing.
 */
void testStatusBlipWhileRunningStaysOn()
{
  Rig rig;
  rig.pump.update(0);
  rig.port.currentCounts = kLoadedCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.turnOn();
  rig.pump.update(0);
  expectRunning(rig);

  rig.port.statusLow = false;
  rig.pump.update(10);
  rig.pump.update(10 + kLimitMs - 1);
  expectRunning(rig);

  rig.port.statusLow = true;
  rig.pump.update(10 + kLimitMs);
  expectRunning(rig);

  rig.port.statusLow = false;
  rig.pump.update(8000);
  rig.pump.update(8000 + kLimitMs - 1);
  expectRunning(rig);
  rig.pump.update(8000 + kLimitMs);
  expectFault(rig);
}

/**
 * nPGD high for the whole run window, while current stays up,
 * latches a fault.
 *
 * @return Nothing.
 */
void testStatusHighWhileRunningFaults()
{
  Rig rig;
  rig.pump.update(0);
  rig.port.currentCounts = kLoadedCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.turnOn();
  rig.pump.update(0);

  rig.port.statusLow = false;
  rig.pump.update(10);
  rig.pump.update(10 + kLimitMs - 1);
  expectRunning(rig);
  rig.pump.update(10 + kLimitMs);
  expectFault(rig);
}

/**
 * The switch opening before the restart limit drops enable and
 * leaves held. The supply stays on. No current means no stuck-on
 * fault, so the reason stays 0, and the load window does not run.
 *
 * @return Nothing.
 */
void testSwitchOpenWithNoCurrentGoesHeld()
{
  Rig rig;
  rig.pump.update(0);
  rig.port.switchHigh = true;
  rig.pump.turnOn();
  expectRunning(rig);

  rig.port.switchHigh = false;
  rig.pump.update(10);
  expectGap(rig);
  rig.pump.update(10 + kLimitMs);
  expectGap(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kFaultNone, fault[0]);
  TEST_ASSERT_EQUAL_UINT8(0, fault[1]);
}

/**
 * turnOn and turnOff leave a fault latched and enable low.
 *
 * @return Nothing.
 */
void testCommandsWhileFaultedAreIgnored()
{
  Rig rig;
  armLoaded(rig, 0);
  rig.pump.update(kLimitMs);
  expectFault(rig);

  rig.pump.turnOn();
  expectFault(rig);
  rig.pump.turnOff();
  expectFault(rig);
}

/**
 * turnOff from held or running drops enable. A later high is idle.
 *
 * @return Nothing.
 */
void testTurnOffFromHeldAndRunning()
{
  Rig rig;
  rig.pump.update(0);
  rig.pump.turnOn();
  expectHeld(rig);

  rig.pump.turnOff();
  expectIdle(rig);
  rig.pump.update(10000);
  expectIdle(rig);

  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.turnOn();
  expectRunning(rig);
  rig.port.statusLow = false;
  rig.pump.turnOff();
  expectIdle(rig);
  rig.pump.update(20000);
  expectIdle(rig);
}

/**
 * reset from fault, running, and off returns to off. turnOn works
 * again, including while nPGD is still high.
 *
 * @return Nothing.
 */
void testResetFromFaultOnAndOff()
{
  Rig rig;
  armLoaded(rig, 0);
  rig.pump.update(kLimitMs);
  expectFault(rig);

  rig.pump.reset();
  expectIdle(rig);

  rig.port.switchHigh = false;
  rig.port.currentCounts = 0;
  rig.pump.update(5000);
  rig.pump.turnOn();
  expectHeld(rig);

  rig.port.switchHigh = true;
  rig.pump.update(5001);
  expectRunning(rig);

  rig.pump.reset();
  expectIdle(rig);

  rig.pump.reset();
  expectIdle(rig);

  rig.pump.turnOn();
  expectGap(rig);
  rig.pump.update(5001 + kRestartLimitMs);
  expectRunning(rig);
}

/**
 * The window uses unsigned subtraction across the millisecond wrap.
 *
 * @return Nothing.
 */
void testLimitUsesUnsignedWrap()
{
  constexpr uint32_t kStart = 0xFFFFFFF0;
  Rig rig;
  armLoaded(rig, kStart);

  rig.pump.update(kStart + kLimitMs - 1);
  expectRunning(rig);
  rig.pump.update(kStart + kLimitMs);
  expectFault(rig);
}

/**
 * The limit is the constructor argument, not a fixed 300 ms.
 *
 * @return Nothing.
 */
void testStatusLimitIsTheConstructorArgument()
{
  constexpr uint32_t kShortMs = 50;
  Rig rig(kShortMs);
  armLoaded(rig, 10);

  rig.pump.update(10 + kShortMs - 1);
  expectRunning(rig);
  rig.pump.update(10 + kShortMs);
  expectFault(rig);
}

/**
 * One millisecond before the on-command age the pump stays on.
 * The age instant turns it off. A later high stays off.
 *
 * @return Nothing.
 */
void testCommandAgeBoundary()
{
  Rig rig;
  rig.pump.update(0);
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.turnOn();
  expectRunning(rig);

  rig.pump.update(kCommandLimitMs - 1);
  expectRunning(rig);
  rig.pump.update(kCommandLimitMs);
  expectIdle(rig);

  rig.port.statusLow = false;
  rig.pump.update(kCommandLimitMs + 1000);
  expectIdle(rig);
}

/**
 * A later turnOn moves the age and does not rewrite enable.
 * The pump stays on until that later stamp is commandLimitMs old.
 *
 * @return Nothing.
 */
void testRepeatedOnExtendsCommandAge()
{
  Rig rig;
  rig.pump.update(0);
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.turnOn();
  const uint32_t writes = rig.port.enableWrites;

  rig.pump.update(60000);
  rig.pump.turnOn();
  rig.pump.update(120000);
  rig.pump.turnOn();

  TEST_ASSERT_EQUAL_UINT32(writes, rig.port.enableWrites);
  rig.pump.update(120000 + kCommandLimitMs - 1);
  expectRunning(rig);
  rig.pump.update(120000 + kCommandLimitMs);
  expectIdle(rig);
}

/**
 * A second turnOn while held leaves enable high and does not
 * call setEnable again.
 *
 * @return Nothing.
 */
void testRepeatedOnWhileHeldLeavesEnableHigh()
{
  Rig rig;
  rig.pump.update(1000);
  rig.pump.turnOn();
  const uint32_t writes = rig.port.enableWrites;
  expectHeld(rig);

  rig.pump.turnOn();

  TEST_ASSERT_EQUAL_UINT32(writes, rig.port.enableWrites);
  expectHeld(rig);
}

/**
 * The on-command age is the constructor argument.
 *
 * @return Nothing.
 */
void testCommandLimitIsTheConstructorArgument()
{
  constexpr uint32_t kShortMs = 1000;
  Rig rig(kLimitMs, kShortMs);
  rig.pump.update(10);
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.turnOn();

  rig.pump.update(10 + kShortMs - 1);
  expectRunning(rig);
  rig.pump.update(10 + kShortMs);
  expectIdle(rig);
}

/**
 * Held turns off when the on command ages out. No current means
 * there is no load fault to win instead.
 *
 * @return Nothing.
 */
void testCommandAgeWhileHeldTurnsOff()
{
  constexpr uint32_t kShortMs = 100;
  Rig rig(kLimitMs, kShortMs);
  rig.pump.update(0);
  rig.pump.turnOn();

  rig.pump.update(kShortMs - 1);
  expectHeld(rig);
  rig.pump.update(kShortMs);
  expectIdle(rig);
}

/**
 * nPGD falling does not move the on-command age. The age still
 * runs from the turnOn that started the pump.
 *
 * @return Nothing.
 */
void testStatusLowDoesNotRefreshCommandAge()
{
  constexpr uint32_t kShortMs = 1000;
  Rig rig(kLimitMs, kShortMs);
  rig.pump.update(0);
  rig.pump.turnOn();
  expectHeld(rig);

  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(500);
  expectRunning(rig);
  rig.pump.update(kShortMs - 1);
  expectRunning(rig);
  rig.pump.update(kShortMs);
  expectIdle(rig);
}

/**
 * When the load window and the on-command age elapse on the same
 * sample, the loaded high nPGD stays a fault.
 *
 * @return Nothing.
 */
void testStatusFaultWinsOnTheSharedInstant()
{
  constexpr uint32_t kSharedMs = 100;
  Rig rig(kSharedMs, kSharedMs);
  armLoaded(rig, 0);

  rig.pump.update(kSharedMs);

  expectFault(rig);
}

/**
 * With no current, that same instant is just the command age.
 *
 * @return Nothing.
 */
void testSharedInstantWithNoCurrentTurnsOff()
{
  constexpr uint32_t kSharedMs = 100;
  Rig rig(kSharedMs, kSharedMs);
  rig.pump.update(0);
  rig.pump.turnOn();

  rig.pump.update(kSharedMs);

  expectIdle(rig);
}

/**
 * A fault stays latched across the on-command age. turnOn is still
 * ignored until reset.
 *
 * @return Nothing.
 */
void testCommandAgeLeavesFaultLatched()
{
  Rig rig;
  armLoaded(rig, 0);
  rig.pump.update(kLimitMs);
  expectFault(rig);

  rig.pump.update(kCommandLimitMs + 1000);
  expectFault(rig);
  rig.pump.turnOn();
  expectFault(rig);
}

/**
 * The on-command age uses unsigned subtraction across the
 * millisecond wrap.
 *
 * @return Nothing.
 */
void testCommandAgeUsesUnsignedWrap()
{
  constexpr uint32_t kStart = 0xFFFFFFA0;
  constexpr uint32_t kShortMs = 100;
  Rig rig(kLimitMs, kShortMs);
  rig.pump.update(kStart);
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.turnOn();

  rig.pump.update(kStart + kShortMs - 1);
  expectRunning(rig);
  rig.pump.update(kStart + kShortMs);
  expectIdle(rig);
}

/**
 * After the on-command age turns the pump off, turnOn is accepted.
 * The restart gap still holds enable low. A later turnOn keeps the
 * command alive until the gap ends and the pump runs.
 *
 * @return Nothing.
 */
void testTurnOnAfterCommandAge()
{
  constexpr uint32_t kShortMs = 1000;
  Rig rig(kLimitMs, kShortMs);
  rig.pump.update(0);
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.turnOn();
  rig.pump.update(kShortMs);
  expectIdle(rig);

  rig.pump.turnOn();
  expectGap(rig);
  rig.pump.update(2500);
  rig.pump.turnOn();
  expectGap(rig);
  rig.pump.update(kRestartLimitMs - 1);
  expectGap(rig);
  rig.pump.update(kRestartLimitMs);
  expectRunning(rig);
}

/**
 * Held for a long time at no current still starts cleanly when
 * current arrives and nPGD then falls.
 *
 * @return Nothing.
 */
void testHeldThenCurrentRiseStartsClean()
{
  Rig rig;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(30000);
  expectHeld(rig);

  rig.port.switchHigh = true;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kRampCounts;
  rig.pump.update(30000);
  expectRunning(rig);

  rig.port.statusLow = true;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.pump.update(30010);
  expectRunning(rig);

  uint8_t cycle[16];
  rig.pump.readCycle(cycle);
  TEST_ASSERT_EQUAL_UINT16(10, readBeU16(cycle + 10));
}

/**
 * 4 A and nPGD low inside the load window is running, green on,
 * and the cycle is open.
 *
 * @return Nothing.
 */
void testLoadedCurrentAndNpgdLowRuns()
{
  Rig rig;
  rig.port.voltageCounts = kTwelveVoltCounts;
  armLoaded(rig, 0);
  expectRunning(rig);
  TEST_ASSERT_FALSE(rig.port.runningLamp);

  rig.port.statusLow = true;
  rig.pump.update(100);

  expectRunning(rig);
  uint8_t now[8];
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpPhaseRunning, now[0]);
  const uint8_t flags = static_cast<uint8_t>(
      module_protocol::kPumpFlagNpgdLow |
      module_protocol::kPumpFlagEnableHigh |
      module_protocol::kPumpFlagSwitchHigh);
  TEST_ASSERT_EQUAL_UINT8(flags, now[1]);
  TEST_ASSERT_EQUAL_UINT16(12000, readBeU16(now + 2));
  TEST_ASSERT_EQUAL_UINT16(4000, readBeU16(now + 4));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(now + 6));
}

/**
 * A current blip that ends before nPGD goes low is one failed
 * start. The switch stays closed, so the phase stays running, and
 * the completed totals stay zero.
 *
 * @return Nothing.
 */
void testCurrentBlipBeforeNpgdIsFailedStart()
{
  Rig rig;
  armLoaded(rig, 1000);
  rig.port.currentCounts = 0;
  rig.pump.update(1000);
  rig.pump.update(1020);

  expectRunning(rig);
  rig.pump.update(1000 + kLimitMs);
  expectRunning(rig);

  uint8_t totals[16];
  rig.pump.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT32(0, readBeU32(totals));
  TEST_ASSERT_EQUAL_UINT32(0, readBeU32(totals + 4));
  TEST_ASSERT_EQUAL_UINT16(1, readBeU16(totals + 12));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(totals + 14));
}

/**
 * Current falling while nPGD stays low closes the cycle and leaves
 * the green lamp on.
 *
 * @return Nothing.
 */
void testCurrentFallWithNpgdLowStaysRunning()
{
  Rig rig;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(1000);

  rig.port.currentCounts = 0;
  rig.pump.update(1000);
  expectRunning(rig);
  rig.pump.update(1020);

  expectRunning(rig);
  uint8_t totals[16];
  rig.pump.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(totals + 12));
}

/**
 * A run that reaches power-good, then loses current and nPGD,
 * returns to held with the cycle record stored.
 *
 * @return Nothing.
 */
void testRunClosesIntoHeldWithRecord()
{
  Rig rig;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.port.switchHigh = true;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kRampCounts;
  rig.pump.update(1000);

  rig.port.statusLow = true;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.pump.update(1009);

  rig.port.voltageCounts = kTenVoltCounts;
  rig.pump.update(1020);

  rig.port.currentCounts = 0;
  rig.port.statusLow = false;
  rig.pump.update(1020);
  expectRunning(rig);
  rig.port.switchHigh = false;
  rig.port.voltageCounts = 0;
  rig.pump.update(1200);

  expectGap(rig);
  uint8_t now[8];
  uint8_t cycle[16];
  uint8_t totals[16];
  readRecords(rig.pump, now, cycle, totals);

  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpPhaseHeld, now[0]);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFlagCycled, now[1]);
  TEST_ASSERT_EQUAL_UINT16(12000, readBeU16(cycle + 0));
  TEST_ASSERT_EQUAL_UINT16(10000, readBeU16(cycle + 2));
  TEST_ASSERT_EQUAL_UINT16(4000, readBeU16(cycle + 4));
  TEST_ASSERT_EQUAL_UINT16(11000, readBeU16(cycle + 6));
  TEST_ASSERT_EQUAL_UINT16(4000, readBeU16(cycle + 8));
  TEST_ASSERT_EQUAL_UINT16(9, readBeU16(cycle + 10));
  TEST_ASSERT_EQUAL_UINT16(9, readBeU16(cycle + 12));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 14));
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals));
  TEST_ASSERT_EQUAL_UINT16(12000, readBeU16(totals + 8));
  TEST_ASSERT_EQUAL_UINT16(4000, readBeU16(totals + 10));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(totals + 12));

  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kRampCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(1000 + kRestartLimitMs);
  rig.pump.readCycle(cycle);
  rig.pump.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT16(1666, readBeU16(cycle + 0));
  TEST_ASSERT_EQUAL_UINT16(12000, readBeU16(totals + 8));
}

/**
 * 720 counts is 12000 mV and 620 counts is 4000 mA.
 *
 * @return Nothing.
 */
void testScaleUsesTheProductFractions()
{
  Rig rig;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.currentCounts = kLoadedCounts;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);

  uint8_t now[8];
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT16(12000, readBeU16(now + 2));
  TEST_ASSERT_EQUAL_UINT16(4000, readBeU16(now + 4));
}

/**
 * A zero denominator reads as zero instead of dividing.
 *
 * @return Nothing.
 */
void testZeroDenominatorReadsZero()
{
  PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
  config.millivoltsDen = 0;
  config.milliampsDen = 0;
  FakePumpPort port;
  FakePumpStore store;
  Pump pump(port, store, config);
  port.voltageCounts = kTwelveVoltCounts;
  port.currentCounts = kLoadedCounts;
  pump.update(0);
  pump.turnOn();
  pump.update(0);

  uint8_t now[8];
  pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(now + 2));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(now + 4));
}

/**
 * Soft-start uses unsigned subtraction across the millisecond wrap.
 *
 * @return Nothing.
 */
void testSoftStartUsesUnsignedWrap()
{
  constexpr uint32_t kStart = 0xFFFFFFF0;
  Rig rig;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kRampCounts;
  rig.port.switchHigh = true;
  rig.pump.update(kStart);
  rig.pump.turnOn();
  rig.pump.update(kStart);

  uint8_t cycle[16];
  rig.pump.readCycle(cycle);
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 10));

  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.pump.update(kStart + 9);
  rig.pump.readCycle(cycle);
  TEST_ASSERT_EQUAL_UINT16(9, readBeU16(cycle + 10));
}

/**
 * A sample that is not fresh keeps the last reading and does not
 * fold another average.
 *
 * @return Nothing.
 */
void testStaleSampleDoesNotExtendAverage()
{
  Rig rig;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(1000);

  rig.port.senseFresh = false;
  rig.port.voltageCounts = kTenVoltCounts;
  rig.pump.update(1010);

  uint8_t cycle[16];
  rig.pump.readCycle(cycle);
  TEST_ASSERT_EQUAL_UINT16(12000, readBeU16(cycle + 6));

  rig.port.senseFresh = true;
  rig.pump.update(1020);
  rig.pump.readCycle(cycle);
  TEST_ASSERT_EQUAL_UINT16(11000, readBeU16(cycle + 6));
}

/**
 * nPGD low on a stale sample waits for the next fresh sample
 * before it stamps power-good.
 *
 * @return Nothing.
 */
void testPowerGoodWaitsForFreshSample()
{
  Rig rig;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kRampCounts;
  rig.port.switchHigh = true;
  rig.pump.update(1000);
  rig.pump.turnOn();
  rig.pump.update(1000);

  rig.port.senseFresh = false;
  rig.port.statusLow = true;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.pump.update(1009);
  expectRunning(rig);

  uint8_t cycle[16];
  rig.pump.readCycle(cycle);
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 2));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 12));

  rig.port.senseFresh = true;
  rig.pump.update(1020);
  rig.pump.readCycle(cycle);
  TEST_ASSERT_EQUAL_UINT16(12000, readBeU16(cycle + 2));
  TEST_ASSERT_EQUAL_UINT16(20, readBeU16(cycle + 10));
  TEST_ASSERT_EQUAL_UINT16(20, readBeU16(cycle + 12));
}

/**
 * A zero off debounce closes the cycle on the first low sample.
 *
 * @return Nothing.
 */
void testZeroDebounceClosesOnTheSameSample()
{
  PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
  config.offDebounceMs = 0;
  FakePumpPort port;
  FakePumpStore store;
  Pump pump(port, store, config);
  port.currentCounts = kLoadedCounts;
  port.voltageCounts = kTwelveVoltCounts;
  port.switchHigh = true;
  port.statusLow = true;
  pump.update(0);
  pump.turnOn();
  pump.update(0);

  port.currentCounts = 0;
  pump.update(50);

  uint8_t now[8];
  uint8_t totals[16];
  pump.readNow(now);
  pump.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpPhaseRunning, now[0]);
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(now + 6));
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals));
}

/**
 * The on-command age closes an open cycle and clears the cycled flag.
 *
 * @return Nothing.
 */
void testCommandAgeClosesOpenCycle()
{
  constexpr uint32_t kShortMs = 1000;
  Rig rig(kLimitMs, kShortMs);
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);

  rig.pump.update(kShortMs);

  expectIdle(rig);
  uint8_t now[8];
  uint8_t cycle[16];
  uint8_t totals[16];
  readRecords(rig.pump, now, cycle, totals);
  const uint8_t flags = static_cast<uint8_t>(
      module_protocol::kPumpFlagNpgdLow |
      module_protocol::kPumpFlagSwitchHigh);
  TEST_ASSERT_EQUAL_UINT8(flags, now[1]);
  TEST_ASSERT_EQUAL_UINT16(1, readBeU16(cycle + 14));
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals));
  TEST_ASSERT_EQUAL_UINT16(1, readBeU16(totals + 14));
}

/**
 * A repeated turnOn refreshes the command age and leaves the open
 * cycle's start time alone.
 *
 * @return Nothing.
 */
void testRepeatedTurnOnLeavesOpenCycle()
{
  Rig rig;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(5000);
  rig.pump.turnOn();
  rig.pump.update(5000);
  rig.pump.update(6000);
  const uint32_t writes = rig.port.enableWrites;

  rig.pump.turnOn();
  rig.pump.update(6500);

  TEST_ASSERT_EQUAL_UINT32(writes, rig.port.enableWrites);
  expectRunning(rig);
  uint8_t now[8];
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT16(1, readBeU16(now + 6));
}

/**
 * turnOff closes an open cycle, then clears the cycled flag.
 *
 * @return Nothing.
 */
void testTurnOffClosesCycle()
{
  Rig rig;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);
  rig.pump.update(250);

  rig.pump.turnOff();

  expectIdle(rig);
  uint8_t now[8];
  uint8_t totals[16];
  rig.pump.readNow(now);
  rig.pump.readTotals(totals);
  const uint8_t flags = static_cast<uint8_t>(
      module_protocol::kPumpFlagNpgdLow |
      module_protocol::kPumpFlagSwitchHigh);
  TEST_ASSERT_EQUAL_UINT8(flags, now[1]);
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals));
}

/**
 * reset clears a fault and keeps the totals gathered before it.
 *
 * @return Nothing.
 */
void testResetKeepsTotals()
{
  Rig rig;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);
  rig.pump.update(250);
  rig.pump.turnOff();

  rig.port.statusLow = false;
  armLoaded(rig, kRestartLimitMs);
  rig.pump.update(kRestartLimitMs + kLimitMs);
  expectFault(rig);

  rig.pump.reset();

  expectIdle(rig);
  uint8_t totals[16];
  rig.pump.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals));
  TEST_ASSERT_EQUAL_UINT16(1, readBeU16(totals + 12));
}

/**
 * A cycle of at least 200 ms is still there after a new pump loads
 * the same store. The cycle detail is not.
 *
 * @return Nothing.
 */
void testLongCyclePersists()
{
  FakePumpPort port;
  FakePumpStore store;
  const PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
  Pump pump(port, store, config);
  port.currentCounts = kLoadedCounts;
  port.voltageCounts = kTwelveVoltCounts;
  port.switchHigh = true;
  port.statusLow = true;
  pump.update(0);
  pump.turnOn();
  pump.update(0);
  port.currentCounts = 0;
  port.statusLow = false;
  pump.update(0);
  pump.update(200);
  flushStore(pump, 200);

  Pump loaded(port, store, config);
  loaded.update(1);
  uint8_t cycle[16];
  uint8_t totals[16];
  loaded.readCycle(cycle);
  loaded.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals));
  TEST_ASSERT_EQUAL_UINT16(12000, readBeU16(totals + 8));
  TEST_ASSERT_EQUAL_UINT16(4000, readBeU16(totals + 10));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 0));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 4));
}

/**
 * A cycle shorter than 200 ms stays in RAM and is gone from a new
 * pump on the same store.
 *
 * @return Nothing.
 */
void testShortCycleDoesNotPersist()
{
  FakePumpPort port;
  FakePumpStore store;
  const PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
  Pump pump(port, store, config);
  port.currentCounts = kLoadedCounts;
  port.voltageCounts = kTwelveVoltCounts;
  port.switchHigh = true;
  port.statusLow = true;
  pump.update(1000);
  pump.turnOn();
  pump.update(1000);
  port.currentCounts = 0;
  port.statusLow = false;
  pump.update(1000);
  pump.update(1100);

  uint8_t totals[16];
  pump.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals));
  flushStore(pump, 1100);

  Pump loaded(port, store, config);
  loaded.update(1);
  loaded.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT32(0, readBeU32(totals));
}

/**
 * A later long cycle's saved image includes the earlier short cycle
 * and the failed start.
 *
 * @return Nothing.
 */
void testLaterLongCyclePersistsEarlierTotals()
{
  FakePumpPort port;
  FakePumpStore store;
  const PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
  Pump pump(port, store, config);

  port.switchHigh = true;
  port.currentCounts = kLoadedCounts;
  port.voltageCounts = kTwelveVoltCounts;
  pump.update(1000);
  pump.turnOn();
  pump.update(1000);
  port.currentCounts = 0;
  pump.update(1000);
  pump.update(1100);

  port.currentCounts = kLoadedCounts;
  port.statusLow = true;
  pump.update(2000);
  port.currentCounts = 0;
  port.statusLow = false;
  pump.update(2050);
  pump.update(2100);

  port.currentCounts = kLoadedCounts;
  port.statusLow = true;
  pump.update(3000);
  port.currentCounts = 0;
  port.statusLow = false;
  pump.update(3000);
  pump.update(3200);
  flushStore(pump, 3200);

  Pump loaded(port, store, config);
  loaded.update(1);
  uint8_t totals[16];
  loaded.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT32(2, readBeU32(totals));
  TEST_ASSERT_EQUAL_UINT16(1, readBeU16(totals + 12));
  TEST_ASSERT_EQUAL_UINT16(12000, readBeU16(totals + 8));
  TEST_ASSERT_EQUAL_UINT16(4000, readBeU16(totals + 10));
}

/**
 * A save stopped after a few bytes does not load.
 *
 * @return Nothing.
 */
void testTruncatedSaveDoesNotLoad()
{
  FakePumpPort port;
  FakePumpStore store;
  const PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
  Pump pump(port, store, config);
  port.currentCounts = kLoadedCounts;
  port.voltageCounts = kTwelveVoltCounts;
  port.switchHigh = true;
  port.statusLow = true;
  pump.update(0);
  pump.turnOn();
  pump.update(0);
  port.currentCounts = 0;
  port.statusLow = false;
  pump.update(0);
  pump.update(200);
  for (uint8_t step = 0; step < 5; ++step)
  {
    pump.update(200);
  }

  Pump loaded(port, store, config);
  loaded.update(1);
  uint8_t totals[16];
  loaded.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT32(0, readBeU32(totals));
}

/**
 * A finished slot stays the one that loads when the next save is
 * abandoned after a few bytes.
 *
 * @return Nothing.
 */
void testTruncatedSaveLeavesPreviousSlot()
{
  FakePumpPort port;
  FakePumpStore store;
  const PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
  Pump pump(port, store, config);
  port.currentCounts = kLoadedCounts;
  port.voltageCounts = kTwelveVoltCounts;
  port.switchHigh = true;
  port.statusLow = true;
  pump.update(0);
  pump.turnOn();
  pump.update(0);
  port.currentCounts = 0;
  port.statusLow = false;
  pump.update(0);
  pump.update(200);
  flushStore(pump, 200);

  port.currentCounts = kLoadedCounts;
  port.statusLow = true;
  pump.update(1000);
  port.currentCounts = 0;
  port.statusLow = false;
  pump.update(1000);
  pump.update(1200);
  for (uint8_t step = 0; step < 5; ++step)
  {
    pump.update(1200);
  }

  Pump loaded(port, store, config);
  loaded.update(1);
  uint8_t totals[16];
  loaded.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals));
}

/**
 * 5000 mA for 60 ms, with the switch conducting, latches
 * overcurrent and drops enable. One millisecond earlier stays
 * running. 775 counts is 5000 mA.
 *
 * @return Nothing.
 */
void testOvercurrentAtSixtyMsFaults()
{
  constexpr uint16_t kOverCounts = 775;
  Rig rig;
  rig.port.currentCounts = kOverCounts;
  rig.port.voltageCounts = kRampCounts;
  rig.port.switchHigh = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);

  rig.pump.update(59);
  expectRunning(rig);
  rig.pump.update(60);

  expectFault(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultOvercurrent, fault[0]);
  TEST_ASSERT_EQUAL_UINT8(0, fault[1]);
}

/**
 * A high sample followed by the terminal falling, while enable stays
 * high, latches overcurrent before the 60 ms timer.
 *
 * @return Nothing.
 */
void testOvercurrentCollapseFaults()
{
  constexpr uint16_t kOverCounts = 775;
  Rig rig;
  rig.port.currentCounts = kOverCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);
  expectRunning(rig);

  rig.port.currentCounts = 0;
  rig.port.voltageCounts = 0;
  rig.pump.update(30);

  expectFault(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultOvercurrent, fault[0]);
}

/**
 * Current that falls back under 5000 mA while the terminal stays up
 * ends the overcurrent episode. A later stop is not that fault.
 *
 * @return Nothing.
 */
void testOvercurrentClearsWhenRunContinues()
{
  constexpr uint16_t kOverCounts = 775;
  Rig rig;
  rig.port.currentCounts = kOverCounts;
  rig.port.voltageCounts = kRampCounts;
  rig.port.switchHigh = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);

  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.statusLow = true;
  rig.pump.update(30);
  expectRunning(rig);

  rig.port.currentCounts = 0;
  rig.port.voltageCounts = 0;
  rig.port.statusLow = false;
  rig.pump.update(40);
  rig.pump.update(60);

  expectRunning(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kFaultNone, fault[0]);
}

/**
 * A normal run under 5000 mA can lose terminal voltage without an
 * overcurrent fault.
 *
 * @return Nothing.
 */
void testNormalStopIsNotOvercurrent()
{
  Rig rig;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.statusLow = true;
  rig.port.switchHigh = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);
  rig.pump.update(kRestartLimitMs);

  rig.port.currentCounts = 0;
  rig.port.voltageCounts = 0;
  rig.port.statusLow = false;
  rig.port.switchHigh = false;
  rig.pump.update(kRestartLimitMs);
  rig.pump.update(kRestartLimitMs + 20);

  expectHeld(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kFaultNone, fault[0]);
}

/**
 * After a settled run of at least the restart limit, a pressure
 * stop returns to held with enable still high. Inrush at or above
 * 5000 mA while the terminal is still under 10 V is a new
 * soft-start, not a collapse.
 *
 * @return Nothing.
 */
void testPressureRestartInrushIsNotOvercurrent()
{
  constexpr uint16_t kOverCounts = 775;
  Rig rig;
  runThenPressureStop(rig, kRestartLimitMs + 20);
  expectHeld(rig);

  rig.port.currentCounts = kOverCounts;
  rig.port.voltageCounts = kRampCounts;
  rig.port.switchHigh = true;
  rig.pump.update(kRestartLimitMs + 21);
  expectRunning(rig);
  rig.pump.update(kRestartLimitMs + 51);

  expectRunning(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kFaultNone, fault[0]);
}

/**
 * The 60 ms overcurrent window still applies to a pressure restart
 * once that restart is allowed. 59 ms stays running. 775 counts
 * is 5000 mA.
 *
 * @return Nothing.
 */
void testPressureRestartOvercurrentAtSixtyMsFaults()
{
  constexpr uint16_t kOverCounts = 775;
  Rig rig;
  runThenPressureStop(rig, kRestartLimitMs + 20);

  rig.port.currentCounts = kOverCounts;
  rig.port.voltageCounts = kRampCounts;
  rig.port.switchHigh = true;
  rig.pump.update(kRestartLimitMs + 30);
  rig.pump.update(kRestartLimitMs + 89);
  expectRunning(rig);
  rig.pump.update(kRestartLimitMs + 90);

  expectFault(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultOvercurrent, fault[0]);
  TEST_ASSERT_EQUAL_UINT8(0, fault[1]);
}

/**
 * Once the pressure restart has reached 10 V, a later high sample
 * followed by the terminal falling latches overcurrent.
 *
 * @return Nothing.
 */
void testPressureRestartCollapseAfterSettledFaults()
{
  constexpr uint16_t kOverCounts = 775;
  Rig rig;
  runThenPressureStop(rig, kRestartLimitMs + 20);

  rig.port.currentCounts = kOverCounts;
  rig.port.voltageCounts = kRampCounts;
  rig.port.switchHigh = true;
  rig.pump.update(kRestartLimitMs + 30);
  expectRunning(rig);

  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.statusLow = true;
  rig.pump.update(kRestartLimitMs + 40);
  expectRunning(rig);

  rig.port.currentCounts = kOverCounts;
  rig.pump.update(kRestartLimitMs + 50);
  expectRunning(rig);

  rig.port.currentCounts = 0;
  rig.port.voltageCounts = 0;
  rig.port.statusLow = false;
  rig.pump.update(kRestartLimitMs + 60);

  expectFault(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultOvercurrent, fault[0]);
}

/**
 * The overcurrent window uses unsigned subtraction across the wrap.
 *
 * @return Nothing.
 */
void testOvercurrentUsesUnsignedWrap()
{
  constexpr uint32_t kStart = 0xFFFFFFF0;
  constexpr uint16_t kOverCounts = 775;
  Rig rig;
  rig.port.currentCounts = kOverCounts;
  rig.port.switchHigh = true;
  rig.pump.update(kStart);
  rig.pump.turnOn();
  rig.pump.update(kStart);

  rig.pump.update(kStart + 59);
  expectRunning(rig);
  rig.pump.update(kStart + 60);
  expectFault(rig);
}

/**
 * Terminal voltage at 10 V with current under 300 mA for 1 s latches
 * undercurrent. One millisecond earlier stays running.
 *
 * @return Nothing.
 */
void testUndercurrentAtOneSecondFaults()
{
  Rig rig;
  rig.port.currentCounts = 0;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);

  rig.pump.update(999);
  expectRunning(rig);
  rig.pump.update(1000);

  expectFault(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultUndercurrent, fault[0]);
  TEST_ASSERT_EQUAL_UINT8(0, fault[1]);
}

/**
 * Voltage falling below 10 V restarts the undercurrent window.
 *
 * @return Nothing.
 */
void testUndercurrentResetsWhenVoltageFalls()
{
  Rig rig;
  rig.port.currentCounts = 0;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);
  rig.pump.update(500);

  rig.port.voltageCounts = 0;
  rig.pump.update(600);
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.pump.update(600);
  rig.pump.update(1599);
  expectRunning(rig);
  rig.pump.update(1600);
  expectFault(rig);
}

/**
 * 303 mA at 12 V is conducting, so the undercurrent window stays idle.
 *
 * @return Nothing.
 */
void testConductingCurrentIsNotUndercurrent()
{
  constexpr uint16_t kConductingCounts = 47;
  Rig rig;
  rig.port.currentCounts = kConductingCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);
  rig.pump.update(1000);

  expectRunning(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kFaultNone, fault[0]);
}

/**
 * Enable low with the terminal still at 10 V for 100 ms latches
 * stuck on. One millisecond earlier stays off.
 *
 * @return Nothing.
 */
void testStuckOnAtOneHundredMsFaults()
{
  Rig rig;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.pump.update(0);
  rig.pump.update(99);
  expectIdle(rig);
  rig.pump.update(100);

  expectFault(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultStuckOn, fault[0]);
}

/**
 * The terminal falling restarts the stuck-on window.
 *
 * @return Nothing.
 */
void testStuckOnResetsWhenVoltageFalls()
{
  Rig rig;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.pump.update(0);
  rig.pump.update(50);
  rig.port.voltageCounts = 0;
  rig.pump.update(50);
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.pump.update(50);
  rig.pump.update(149);
  expectIdle(rig);
  rig.pump.update(150);
  expectFault(rig);
}

/**
 * Enable low, the terminal under 10 V, and 303 mA for 100 ms
 * latches stuck on. One millisecond earlier stays off.
 *
 * @return Nothing.
 */
void testStuckOnCurrentAtOneHundredMsFaults()
{
  constexpr uint16_t kConductingCounts = 47;
  Rig rig;
  rig.port.voltageCounts = kRampCounts;
  rig.port.currentCounts = kConductingCounts;
  rig.pump.update(0);
  rig.pump.update(99);
  expectIdle(rig);
  rig.pump.update(100);

  expectFault(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultStuckOn, fault[0]);
}

/**
 * 296 mA with the terminal under 10 V stays off.
 *
 * @return Nothing.
 */
void testStuckOnIgnoresCurrentUnderOnMilliamps()
{
  Rig rig;
  rig.port.voltageCounts = kRampCounts;
  rig.port.currentCounts = 46;
  rig.pump.update(0);
  rig.pump.update(1000);
  expectIdle(rig);
}

/**
 * Current falling under 300 mA, with the terminal under 10 V,
 * restarts the stuck-on window.
 *
 * @return Nothing.
 */
void testStuckOnResetsWhenCurrentFalls()
{
  constexpr uint16_t kConductingCounts = 47;
  Rig rig;
  rig.port.voltageCounts = kRampCounts;
  rig.port.currentCounts = kConductingCounts;
  rig.pump.update(0);
  rig.pump.update(50);
  rig.port.currentCounts = 0;
  rig.pump.update(50);
  rig.port.currentCounts = kConductingCounts;
  rig.pump.update(50);
  rig.pump.update(149);
  expectIdle(rig);
  rig.pump.update(150);
  expectFault(rig);
}

/**
 * The window continues when the terminal falls and current stays
 * at 303 mA. It still faults from the original sample.
 *
 * @return Nothing.
 */
void testStuckOnKeepsWindowWhenOnlyVoltageFalls()
{
  constexpr uint16_t kConductingCounts = 47;
  Rig rig;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.pump.update(0);
  rig.port.voltageCounts = kRampCounts;
  rig.port.currentCounts = kConductingCounts;
  rig.pump.update(50);
  rig.pump.update(99);
  expectIdle(rig);
  rig.pump.update(100);
  expectFault(rig);
}

/**
 * After turnOff, 303 mA with the terminal under 10 V faults 100 ms
 * later. The sample that enters off only arms the window.
 *
 * @return Nothing.
 */
void testStuckOnCurrentAfterTurnOff()
{
  constexpr uint16_t kConductingCounts = 47;
  Rig rig;
  rig.port.currentCounts = kConductingCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);
  expectRunning(rig);

  rig.port.voltageCounts = kRampCounts;
  rig.pump.turnOff();
  expectIdle(rig);
  rig.pump.update(1000);
  rig.pump.update(1099);
  expectIdle(rig);
  rig.pump.update(1100);
  expectFault(rig);
}

/**
 * The loaded nPGD window reports slow start, and that reason stays
 * when the overcurrent sample arrives later.
 *
 * @return Nothing.
 */
void testSlowStartReasonStays()
{
  Rig rig;
  armLoaded(rig, 0);
  rig.pump.update(kLimitMs);

  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultSlowStart, fault[0]);

  rig.port.currentCounts = 775;
  rig.pump.update(kLimitMs + 60);
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultSlowStart, fault[0]);
  expectFault(rig);
}

/**
 * reset clears the reason and a later turnOn is accepted.
 *
 * @return Nothing.
 */
void testResetClearsFaultReason()
{
  Rig rig;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.pump.update(0);
  rig.pump.update(100);
  expectFault(rig);

  rig.pump.reset();
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kFaultNone, fault[0]);
  expectIdle(rig);

  rig.port.voltageCounts = 0;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.turnOn();
  expectRunning(rig);
}

/**
 * A latched slow start is stored at byte 224. A new pump on that
 * store comes back faulted, and turnOn stays faulted.
 *
 * @return Nothing.
 */
void testLatchedFaultSurvivesANewPump()
{
  FakePumpPort port;
  FakePumpStore store;
  const PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
  Pump pump(port, store, config);
  port.currentCounts = kLoadedCounts;
  port.switchHigh = true;
  pump.update(0);
  pump.turnOn();
  pump.update(0);
  pump.update(kLimitMs);

  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultSlowStart,
                          store.read(kFaultAddress));

  Pump loaded(port, store, config);
  loaded.update(1);
  expectFaulted(port, loaded, module_protocol::kPumpFaultSlowStart);
  loaded.turnOn();
  expectFaulted(port, loaded, module_protocol::kPumpFaultSlowStart);
}

/**
 * Each stored reason comes back faulted. A blank byte, a cleared
 * byte, and the old slot magic come back off.
 *
 * @return Nothing.
 */
void testStoredFaultByteReloads()
{
  const uint8_t reasons[] = {
    module_protocol::kPumpFaultSlowStart,
    module_protocol::kPumpFaultOvercurrent,
    module_protocol::kPumpFaultUndercurrent,
    module_protocol::kPumpFaultStuckOn
  };
  for (uint8_t index = 0; index < 4; ++index)
  {
    FakePumpPort port;
    FakePumpStore store;
    store.write(kFaultAddress, reasons[index]);
    const PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
    Pump pump(port, store, config);
    pump.update(0);
    expectFaulted(port, pump, reasons[index]);
  }

  const uint8_t ignored[] = {0xFF, 0x00, 0xC3};
  for (uint8_t index = 0; index < 3; ++index)
  {
    FakePumpPort port;
    FakePumpStore store;
    store.write(kFaultAddress, ignored[index]);
    const PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
    Pump pump(port, store, config);
    pump.update(0);
    TEST_ASSERT_FALSE(port.enable);
    TEST_ASSERT_FALSE(port.warningLamp);
    TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpStateOff, pump.state());
    uint8_t fault[2];
    pump.readFault(fault);
    TEST_ASSERT_EQUAL_UINT8(module_protocol::kFaultNone, fault[0]);
  }
}

/**
 * A saved totals image and a stored fault both come back.
 *
 * @return Nothing.
 */
void testStoredFaultKeepsTotals()
{
  FakePumpPort port;
  FakePumpStore store;
  const PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
  Pump pump(port, store, config);
  port.currentCounts = kLoadedCounts;
  port.voltageCounts = kTwelveVoltCounts;
  port.switchHigh = true;
  port.statusLow = true;
  pump.update(0);
  pump.turnOn();
  pump.update(0);
  port.currentCounts = 0;
  port.statusLow = false;
  pump.update(0);
  pump.update(200);
  flushStore(pump, 200);
  store.write(kFaultAddress, module_protocol::kPumpFaultOvercurrent);

  Pump loaded(port, store, config);
  loaded.update(1);
  expectFaulted(port, loaded, module_protocol::kPumpFaultOvercurrent);
  uint8_t totals[16];
  loaded.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals));
  TEST_ASSERT_EQUAL_UINT16(12000, readBeU16(totals + 8));
  TEST_ASSERT_EQUAL_UINT16(4000, readBeU16(totals + 10));
}

/**
 * The update that stores a fault does not also start a totals slot.
 * The next update does, and the reason stays.
 *
 * @return Nothing.
 */
void testFaultWriteDefersTheTotalsSlot()
{
  FakePumpPort port;
  FakePumpStore store;
  const PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
  Pump pump(port, store, config);
  port.currentCounts = kLoadedCounts;
  port.voltageCounts = kTwelveVoltCounts;
  port.switchHigh = true;
  port.statusLow = true;
  pump.update(0);
  pump.turnOn();
  pump.update(0);

  port.statusLow = false;
  pump.update(200);
  pump.update(200 + kLimitMs);

  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultSlowStart,
                          store.read(kFaultAddress));
  TEST_ASSERT_EQUAL_UINT8(0xFF, store.read(0));

  pump.update(200 + kLimitMs);
  TEST_ASSERT_EQUAL_UINT8(0x00, store.read(0));
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultSlowStart,
                          store.read(kFaultAddress));
}

/**
 * reset clears the RAM fault and leaves the stored reason. The next
 * update clears the byte. A new pump then stays off and accepts
 * turnOn. A new pump before that update is still faulted.
 *
 * @return Nothing.
 */
void testResetClearsStoredFaultOnTheNextUpdate()
{
  FakePumpPort port;
  FakePumpStore store;
  const PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
  Pump pump(port, store, config);
  port.currentCounts = kLoadedCounts;
  port.switchHigh = true;
  pump.update(0);
  pump.turnOn();
  pump.update(0);
  pump.update(kLimitMs);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultSlowStart,
                          store.read(kFaultAddress));

  pump.reset();
  uint8_t fault[2];
  pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kFaultNone, fault[0]);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpStateOff, pump.state());
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultSlowStart,
                          store.read(kFaultAddress));

  Pump survived(port, store, config);
  survived.update(1);
  expectFaulted(port, survived, module_protocol::kPumpFaultSlowStart);

  port.currentCounts = 0;
  pump.update(kLimitMs + 1);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kFaultNone,
                          store.read(kFaultAddress));

  Pump cleared(port, store, config);
  cleared.update(2);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpStateOff, cleared.state());
  uint8_t clearedFault[2];
  cleared.readFault(clearedFault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kFaultNone, clearedFault[0]);
  port.statusLow = true;
  cleared.turnOn();
  TEST_ASSERT_TRUE(port.enable);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpStateOn, cleared.state());
}

/**
 * The first stored reason stays when a later sample would have
 * been overcurrent.
 *
 * @return Nothing.
 */
void testFirstFaultReasonStaysInTheStore()
{
  FakePumpPort port;
  FakePumpStore store;
  const PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
  Pump pump(port, store, config);
  port.currentCounts = kLoadedCounts;
  port.switchHigh = true;
  pump.update(0);
  pump.turnOn();
  pump.update(0);
  pump.update(kLimitMs);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultSlowStart,
                          store.read(kFaultAddress));

  port.currentCounts = 775;
  pump.update(kLimitMs + 60);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultSlowStart,
                          store.read(kFaultAddress));
  expectFaulted(port, pump, module_protocol::kPumpFaultSlowStart);
}

/**
 * turnOn with the switch open powers the sensor and holds enable.
 * The phase is held, the state stays on, and the green lamp stays off.
 *
 * @return Nothing.
 */
void testTurnOnWithSwitchOpenStaysHeld()
{
  Rig rig;
  rig.pump.update(0);
  rig.pump.turnOn();

  expectHeld(rig);
  TEST_ASSERT_FALSE(rig.port.runningLamp);
  uint8_t now[8];
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFlagEnableHigh, now[1]);
}

/**
 * The switch closing moves held to running while nPGD is still high.
 * Power-good then lights the green lamp and leaves the phase running.
 *
 * @return Nothing.
 */
void testSwitchCloseThenPowerGood()
{
  Rig rig;
  rig.pump.update(0);
  rig.pump.turnOn();
  expectHeld(rig);

  rig.port.switchHigh = true;
  rig.pump.update(10);

  expectRunning(rig);
  TEST_ASSERT_FALSE(rig.port.runningLamp);
  uint8_t now[8];
  rig.pump.readNow(now);
  const uint8_t heldFlags = static_cast<uint8_t>(
      module_protocol::kPumpFlagEnableHigh |
      module_protocol::kPumpFlagSwitchHigh);
  TEST_ASSERT_EQUAL_UINT8(heldFlags, now[1]);

  rig.port.statusLow = true;
  rig.pump.update(20);
  expectRunning(rig);
  TEST_ASSERT_TRUE(rig.port.runningLamp);
  rig.pump.readNow(now);
  const uint8_t runFlags = static_cast<uint8_t>(
      module_protocol::kPumpFlagNpgdLow |
      module_protocol::kPumpFlagEnableHigh |
      module_protocol::kPumpFlagSwitchHigh);
  TEST_ASSERT_EQUAL_UINT8(runFlags, now[1]);
}

/**
 * About 303 mA while the switch conducts opens a cycle. Open seconds
 * become 1, then return to 0 when the shunt closes.
 *
 * @return Nothing.
 */
void testRunningCurrentOpensCycle()
{
  constexpr uint16_t kConductingCounts = 47;
  Rig rig;
  rig.port.currentCounts = kConductingCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);

  expectRunning(rig);
  uint8_t now[8];
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(now + 6));

  rig.pump.update(1000);
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT16(1, readBeU16(now + 6));

  rig.port.currentCounts = 0;
  rig.pump.update(1000);
  rig.pump.update(1020);
  expectRunning(rig);
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(now + 6));
}

/**
 * 4000 mA with the switch open does not open a cycle. The latest
 * voltage and current are still reported.
 *
 * @return Nothing.
 */
void testOpenSwitchCurrentDoesNotOpenCycle()
{
  Rig rig;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.currentCounts = kLoadedCounts;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);

  expectHeld(rig);
  uint8_t now[8];
  uint8_t cycle[16];
  uint8_t totals[16];
  readRecords(rig.pump, now, cycle, totals);
  TEST_ASSERT_EQUAL_UINT16(12000, readBeU16(now + 2));
  TEST_ASSERT_EQUAL_UINT16(4000, readBeU16(now + 4));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(now + 6));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 0));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 4));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(totals + 8));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(totals + 10));
}

/**
 * The switch opening during a short run returns to held and drops
 * enable. The supply stays on. The cycle waits for the shunt close.
 *
 * @return Nothing.
 */
void testSwitchOpenLeavesCycleUntilShuntClose()
{
  Rig rig;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);
  rig.pump.update(1000);

  rig.port.switchHigh = false;
  rig.pump.update(1000);

  expectGap(rig);
  TEST_ASSERT_TRUE(rig.port.runningLamp);
  uint8_t now[8];
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT16(1, readBeU16(now + 6));
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFlagNpgdLow, now[1]);

  rig.port.currentCounts = 0;
  rig.pump.update(1000);
  rig.pump.update(1020);
  expectGap(rig);
  TEST_ASSERT_TRUE(rig.port.sensorSupply);
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(now + 6));
}

/**
 * The switch flag follows the pin after the supply drops. The enable
 * flag follows the driven enable output.
 *
 * @return Nothing.
 */
void testSwitchFlagFollowsPinAfterSupplyDrops()
{
  Rig rig;
  rig.port.switchHigh = true;
  rig.pump.update(0);
  rig.pump.turnOn();

  expectRunning(rig);
  uint8_t now[8];
  rig.pump.readNow(now);
  const uint8_t live = static_cast<uint8_t>(
      module_protocol::kPumpFlagEnableHigh |
      module_protocol::kPumpFlagSwitchHigh);
  TEST_ASSERT_EQUAL_UINT8(live, now[1]);

  rig.pump.turnOff();
  expectIdle(rig);
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFlagSwitchHigh, now[1]);

  rig.port.switchHigh = false;
  rig.pump.update(10);
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT8(0, now[1]);
}

/**
 * An open switch with the terminal at 10 V is stuck on at 100 ms.
 * One millisecond earlier stays held. The supply and enable drop,
 * and the enable flag is clear.
 *
 * @return Nothing.
 */
void testOpenSwitchAtTenVoltsIsStuckOn()
{
  Rig rig;
  rig.port.voltageCounts = kTenVoltCounts;
  rig.port.currentCounts = 0;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);

  rig.pump.update(99);
  expectHeld(rig);
  rig.pump.update(100);

  expectFault(rig);
  uint8_t now[8];
  uint8_t fault[2];
  rig.pump.readNow(now);
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpPhaseFault, now[0]);
  TEST_ASSERT_EQUAL_UINT8(
      0, now[1] & module_protocol::kPumpFlagEnableHigh);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultStuckOn, fault[0]);
}

/**
 * A start, then the switch opening before 3 seconds, holds enable
 * low while the supply stays on. The switch closing during the gap
 * stays held. At 3 seconds that closed switch is the next start.
 *
 * @return Nothing.
 */
void testRestartGapReportsHeldWithEnableClear()
{
  Rig rig;
  rig.pump.update(0);
  rig.port.switchHigh = true;
  rig.pump.turnOn();
  expectRunning(rig);

  rig.port.switchHigh = false;
  rig.pump.update(10);
  expectGap(rig);
  uint8_t now[8];
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT8(0, now[1]);

  rig.port.switchHigh = true;
  rig.pump.update(500);
  expectGap(rig);
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFlagSwitchHigh, now[1]);

  rig.pump.update(kRestartLimitMs - 1);
  expectGap(rig);
  rig.pump.update(kRestartLimitMs);
  expectRunning(rig);
  rig.pump.readNow(now);
  const uint8_t running = static_cast<uint8_t>(
      module_protocol::kPumpFlagEnableHigh |
      module_protocol::kPumpFlagSwitchHigh);
  TEST_ASSERT_EQUAL_UINT8(running, now[1]);
}

/**
 * A run that has already lasted 3 seconds leaves enable high when
 * the switch opens. The switch closing again is a new start.
 *
 * @return Nothing.
 */
void testLongRunLeavesEnableHighWhenTheSwitchOpens()
{
  Rig rig;
  rig.port.switchHigh = true;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(kRestartLimitMs);

  rig.port.switchHigh = false;
  rig.port.voltageCounts = 0;
  rig.port.statusLow = false;
  rig.pump.update(kRestartLimitMs);
  expectHeld(rig);
  uint8_t now[8];
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFlagEnableHigh, now[1]);

  rig.port.switchHigh = true;
  rig.pump.update(kRestartLimitMs);
  expectRunning(rig);
}

/**
 * Turn-off during the gap drops the supply and enable on that call.
 *
 * @return Nothing.
 */
void testTurnOffDuringTheGapDropsTheSupply()
{
  Rig rig;
  rig.port.switchHigh = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.port.switchHigh = false;
  rig.pump.update(10);
  expectGap(rig);

  rig.pump.turnOff();
  expectIdle(rig);
}

/**
 * The command age during the gap drops the supply and enable.
 *
 * @return Nothing.
 */
void testCommandAgeDuringTheGapDropsTheSupply()
{
  constexpr uint32_t kShortMs = 100;
  Rig rig(kLimitMs, kShortMs);
  rig.port.switchHigh = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.port.switchHigh = false;
  rig.pump.update(10);
  expectGap(rig);

  rig.pump.update(kShortMs);
  expectIdle(rig);
}

/**
 * Terminal voltage still up through the gap latches stuck on and
 * drops the supply. One millisecond earlier stays in the gap.
 *
 * @return Nothing.
 */
void testStuckOnDuringTheGapDropsTheSupply()
{
  Rig rig;
  rig.port.switchHigh = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.port.switchHigh = false;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.pump.update(10);
  expectGap(rig);

  rig.pump.update(109);
  expectGap(rig);
  rig.pump.update(110);
  expectFault(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultStuckOn, fault[0]);
}

/**
 * A new turnOn before the restart limit leaves enable low. At the
 * limit the switch, already conducting, is the next start.
 *
 * @return Nothing.
 */
void testTurnOnDuringTheGapLeavesEnableLow()
{
  Rig rig;
  rig.port.switchHigh = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.turnOff();
  rig.pump.update(100);
  rig.pump.turnOn();
  expectGap(rig);

  rig.pump.update(kRestartLimitMs - 1);
  expectGap(rig);
  rig.pump.update(kRestartLimitMs);
  expectRunning(rig);
}

/**
 * reset drops the supply and keeps the last start. turnOn before
 * the limit stays in the gap. The limit allows the next start.
 *
 * @return Nothing.
 */
void testResetKeepsTheRestartGap()
{
  Rig rig;
  rig.port.switchHigh = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(100);
  rig.pump.reset();
  expectIdle(rig);

  rig.pump.turnOn();
  expectGap(rig);
  rig.pump.update(kRestartLimitMs);
  expectRunning(rig);
}

/**
 * A new pump has no remembered start, so it may run at once.
 *
 * @return Nothing.
 */
void testNewPumpMayStartImmediately()
{
  FakePumpPort port;
  FakePumpStore store;
  const PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
  Pump first(port, store, config);
  port.switchHigh = true;
  first.update(0);
  first.turnOn();
  first.turnOff();

  Pump second(port, store, config);
  second.update(10);
  second.turnOn();

  TEST_ASSERT_TRUE(port.sensorSupply);
  TEST_ASSERT_TRUE(port.enable);
  uint8_t now[8];
  second.readNow(now);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpPhaseRunning, now[0]);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpStateOn, second.state());
}

/**
 * The restart gap is the constructor argument.
 *
 * @return Nothing.
 */
void testRestartLimitIsTheConstructorArgument()
{
  constexpr uint32_t kShortMs = 50;
  Rig rig(kLimitMs, kCommandLimitMs, kShortMs);
  rig.port.switchHigh = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.port.switchHigh = false;
  rig.pump.update(10);
  expectGap(rig);

  rig.port.switchHigh = true;
  rig.pump.update(kShortMs - 1);
  expectGap(rig);
  rig.pump.update(kShortMs);
  expectRunning(rig);
}

/**
 * The restart gap uses unsigned subtraction across the wrap.
 * At the limit, with the switch still open, enable rises again.
 *
 * @return Nothing.
 */
void testRestartLimitUsesUnsignedWrap()
{
  constexpr uint32_t kStart = 0xFFFFFFF0;
  Rig rig;
  rig.port.switchHigh = true;
  rig.pump.update(kStart);
  rig.pump.turnOn();
  rig.port.switchHigh = false;
  rig.pump.update(kStart + 10);
  expectGap(rig);

  rig.pump.update(kStart + kRestartLimitMs - 1);
  expectGap(rig);
  rig.pump.update(kStart + kRestartLimitMs);
  expectHeld(rig);
}

/**
 * Time already spent in slow start is dropped when the pump stops.
 * The next start gets a full window.
 *
 * @return Nothing.
 */
void testSlowStartRestartsAfterThePumpStops()
{
  Rig rig;
  armLoaded(rig, 0);
  rig.pump.update(200);
  expectRunning(rig);

  rig.port.currentCounts = 0;
  rig.port.voltageCounts = 0;
  rig.port.switchHigh = false;
  rig.pump.update(200);
  rig.pump.update(220);
  expectGap(rig);

  rig.port.currentCounts = kLoadedCounts;
  rig.port.switchHigh = true;
  rig.pump.update(kRestartLimitMs);
  expectRunning(rig);
  rig.pump.update(kRestartLimitMs + kLimitMs - 1);
  expectRunning(rig);
  rig.pump.update(kRestartLimitMs + kLimitMs);
  expectFault(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultSlowStart, fault[0]);
}

/**
 * An overcurrent episode ends when the pump stops. The next start
 * needs its own 60 ms. 775 counts is 5000 mA.
 *
 * @return Nothing.
 */
void testOvercurrentRestartsAfterThePumpStops()
{
  constexpr uint16_t kOverCounts = 775;
  Rig rig;
  rig.port.currentCounts = kOverCounts;
  rig.port.voltageCounts = kRampCounts;
  rig.port.switchHigh = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);
  rig.pump.update(40);
  expectRunning(rig);

  rig.port.currentCounts = 0;
  rig.port.voltageCounts = 0;
  rig.port.switchHigh = false;
  rig.pump.update(40);
  rig.pump.update(60);
  expectGap(rig);

  rig.port.currentCounts = kOverCounts;
  rig.port.voltageCounts = kRampCounts;
  rig.port.switchHigh = true;
  rig.pump.update(kRestartLimitMs);
  rig.pump.update(kRestartLimitMs + 59);
  expectRunning(rig);
  rig.pump.update(kRestartLimitMs + 60);
  expectFault(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultOvercurrent, fault[0]);
}

/**
 * 12 V and no current, before nPGD has gone low, stays running.
 *
 * @return Nothing.
 */
void testUndercurrentWaitsForPowerGood()
{
  Rig rig;
  rig.port.currentCounts = 0;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.switchHigh = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);
  rig.pump.update(2000);

  expectRunning(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kFaultNone, fault[0]);
}

/**
 * Undercurrent time from the run that stopped does not carry into
 * the next start.
 *
 * @return Nothing.
 */
void testUndercurrentRestartsAfterThePumpStops()
{
  Rig rig;
  rig.port.currentCounts = 0;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);
  rig.pump.update(500);
  expectRunning(rig);

  rig.port.voltageCounts = 0;
  rig.port.switchHigh = false;
  rig.port.statusLow = false;
  rig.pump.update(500);
  expectGap(rig);

  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(kRestartLimitMs);
  rig.pump.update(kRestartLimitMs + 999);
  expectRunning(rig);
  rig.pump.update(kRestartLimitMs + 1000);
  expectFault(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultUndercurrent, fault[0]);
}

/**
 * 5000 mA with the switch open is not overcurrent. It is stuck on
 * at 100 ms. The terminal stays under 10 V.
 *
 * @return Nothing.
 */
void testOpenSwitchOvercurrentIsStuckOn()
{
  constexpr uint16_t kOverCounts = 775;
  Rig rig;
  rig.port.currentCounts = kOverCounts;
  rig.port.voltageCounts = kRampCounts;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);

  rig.pump.update(60);
  expectHeld(rig);
  rig.pump.update(99);
  expectHeld(rig);
  rig.pump.update(100);

  expectFault(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultStuckOn, fault[0]);
}

/**
 * Current still at 300 mA after the switch opens is stuck on at
 * 100 ms. One millisecond earlier stays in the gap.
 *
 * @return Nothing.
 */
void testCurrentAfterTheSwitchOpensIsStuckOn()
{
  constexpr uint16_t kConductingCounts = 47;
  Rig rig;
  rig.port.currentCounts = kConductingCounts;
  rig.port.voltageCounts = kRampCounts;
  rig.port.switchHigh = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);

  rig.port.switchHigh = false;
  rig.pump.update(10);
  expectGap(rig);
  rig.pump.update(109);
  expectGap(rig);
  rig.pump.update(110);

  expectFault(rig);
  uint8_t fault[2];
  rig.pump.readFault(fault);
  TEST_ASSERT_EQUAL_UINT8(module_protocol::kPumpFaultStuckOn, fault[0]);
}

/**
 * A start below 300 mA stays running with open seconds at 0 and
 * the green lamp off. Power-good lights the lamp and sets the
 * flag. The cycle record stays empty until current reaches
 * 300 mA, and the minimum and the averages start from that sample.
 *
 * @return Nothing.
 */
void testBelowOnCurrentThenPowerGoodStartsTheAverage()
{
  constexpr uint16_t kConductingCounts = 47;
  Rig rig;
  rig.port.switchHigh = true;
  rig.port.voltageCounts = kRampCounts;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);

  expectRunning(rig);
  TEST_ASSERT_FALSE(rig.port.runningLamp);
  uint8_t now[8];
  uint8_t cycle[16];
  rig.pump.readNow(now);
  rig.pump.readCycle(cycle);
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(now + 6));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 0));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 2));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 6));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 8));

  rig.port.statusLow = true;
  rig.pump.update(10);

  expectRunning(rig);
  TEST_ASSERT_TRUE(rig.port.runningLamp);
  rig.pump.readNow(now);
  rig.pump.readCycle(cycle);
  const uint8_t flags = static_cast<uint8_t>(
      module_protocol::kPumpFlagNpgdLow |
      module_protocol::kPumpFlagEnableHigh |
      module_protocol::kPumpFlagSwitchHigh);
  TEST_ASSERT_EQUAL_UINT8(flags, now[1]);
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(now + 6));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 0));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 2));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 6));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 8));

  rig.port.currentCounts = kConductingCounts;
  rig.port.voltageCounts = kTenVoltCounts;
  rig.pump.update(20);

  expectRunning(rig);
  rig.pump.readCycle(cycle);
  TEST_ASSERT_EQUAL_UINT16(10000, readBeU16(cycle + 2));
  TEST_ASSERT_EQUAL_UINT16(10000, readBeU16(cycle + 6));
  TEST_ASSERT_EQUAL_UINT16(303, readBeU16(cycle + 8));
}

/**
 * A run that has lasted 3 seconds keeps enable high when the
 * switch opens. The phase goes held. The current fall closes
 * the cycle and counts it.
 *
 * @return Nothing.
 */
void testLongRunSwitchOpenClosesOnTheShunt()
{
  Rig rig;
  rig.port.switchHigh = true;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);
  rig.pump.update(kRestartLimitMs);

  rig.port.switchHigh = false;
  rig.pump.update(kRestartLimitMs);

  expectHeld(rig);
  uint8_t now[8];
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT16(3, readBeU16(now + 6));
  TEST_ASSERT_EQUAL_UINT8(
      module_protocol::kPumpFlagEnableHigh,
      now[1] & module_protocol::kPumpFlagEnableHigh);

  rig.port.currentCounts = 0;
  rig.port.voltageCounts = 0;
  rig.pump.update(kRestartLimitMs);
  rig.pump.update(kRestartLimitMs + 20);

  expectHeld(rig);
  uint8_t cycle[16];
  uint8_t totals[16];
  readRecords(rig.pump, now, cycle, totals);
  const uint8_t flags = static_cast<uint8_t>(
      module_protocol::kPumpFlagNpgdLow |
      module_protocol::kPumpFlagEnableHigh |
      module_protocol::kPumpFlagCycled);
  TEST_ASSERT_EQUAL_UINT8(flags, now[1]);
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(now + 6));
  TEST_ASSERT_EQUAL_UINT16(3, readBeU16(cycle + 14));
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals));
  TEST_ASSERT_EQUAL_UINT32(3, readBeU32(totals + 4));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(totals + 12));
  TEST_ASSERT_EQUAL_UINT16(3, readBeU16(totals + 14));
}

/**
 * High current during the restart gap is reported and does not
 * open a cycle. When the gap ends, the closed switch can start one.
 *
 * @return Nothing.
 */
void testGapCurrentDoesNotOpenACycle()
{
  Rig rig;
  rig.pump.update(0);
  rig.port.switchHigh = true;
  rig.pump.turnOn();
  rig.pump.update(0);
  expectRunning(rig);

  rig.port.switchHigh = false;
  rig.pump.update(10);
  expectGap(rig);
  uint8_t now[8];
  rig.pump.readNow(now);
  TEST_ASSERT_EQUAL_UINT8(0, now[1]);

  rig.port.switchHigh = true;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.pump.update(500);

  expectGap(rig);
  uint8_t cycle[16];
  uint8_t totals[16];
  readRecords(rig.pump, now, cycle, totals);
  TEST_ASSERT_EQUAL_UINT8(
      module_protocol::kPumpFlagSwitchHigh, now[1]);
  TEST_ASSERT_EQUAL_UINT16(12000, readBeU16(now + 2));
  TEST_ASSERT_EQUAL_UINT16(4000, readBeU16(now + 4));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(now + 6));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 0));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(cycle + 4));
  TEST_ASSERT_EQUAL_UINT32(0, readBeU32(totals));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(totals + 12));

  rig.port.currentCounts = 0;
  rig.port.voltageCounts = 0;
  rig.pump.update(520);
  expectGap(rig);

  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.pump.update(kRestartLimitMs);
  expectRunning(rig);
  rig.pump.readNow(now);
  rig.pump.readCycle(cycle);
  rig.pump.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT16(4000, readBeU16(cycle + 4));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(now + 6));
  TEST_ASSERT_EQUAL_UINT32(0, readBeU32(totals));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(totals + 12));
}

/**
 * A burst that ends before power-good counts a failed start and
 * leaves the last run. A later gap that opens no burst changes
 * neither count.
 *
 * @return Nothing.
 */
void testFailedStartKeepsLastRun()
{
  Rig rig;
  rig.port.switchHigh = true;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(0);
  rig.pump.update(1000);

  rig.port.currentCounts = 0;
  rig.pump.update(1000);
  rig.pump.update(1020);

  uint8_t totals[16];
  rig.pump.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals));
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals + 4));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(totals + 12));
  TEST_ASSERT_EQUAL_UINT16(1, readBeU16(totals + 14));

  rig.port.statusLow = false;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kRampCounts;
  rig.pump.update(1100);
  rig.port.currentCounts = 0;
  rig.port.voltageCounts = 0;
  rig.pump.update(1100);
  rig.pump.update(1120);

  expectRunning(rig);
  rig.pump.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals));
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals + 4));
  TEST_ASSERT_EQUAL_UINT16(1, readBeU16(totals + 12));
  TEST_ASSERT_EQUAL_UINT16(1, readBeU16(totals + 14));

  rig.port.switchHigh = false;
  rig.pump.update(1200);
  expectGap(rig);
  rig.pump.readTotals(totals);
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals));
  TEST_ASSERT_EQUAL_UINT16(1, readBeU16(totals + 12));
  TEST_ASSERT_EQUAL_UINT16(1, readBeU16(totals + 14));

  rig.port.switchHigh = true;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.pump.update(1500);

  expectGap(rig);
  uint8_t now[8];
  uint8_t cycle[16];
  readRecords(rig.pump, now, cycle, totals);
  const uint8_t flags = static_cast<uint8_t>(
      module_protocol::kPumpFlagCycled |
      module_protocol::kPumpFlagSwitchHigh);
  TEST_ASSERT_EQUAL_UINT8(flags, now[1]);
  TEST_ASSERT_EQUAL_UINT16(12000, readBeU16(now + 2));
  TEST_ASSERT_EQUAL_UINT16(4000, readBeU16(now + 4));
  TEST_ASSERT_EQUAL_UINT16(0, readBeU16(now + 6));
  TEST_ASSERT_EQUAL_UINT16(1666, readBeU16(cycle + 0));
  TEST_ASSERT_EQUAL_UINT32(1, readBeU32(totals));
  TEST_ASSERT_EQUAL_UINT16(1, readBeU16(totals + 12));
  TEST_ASSERT_EQUAL_UINT16(1, readBeU16(totals + 14));
}

/**
 * A healthy 4000 mA, 12 V run for five minutes. The command is
 * refreshed at two and four minutes, which is inside the three
 * minute age. The switch stays closed, so this is still the
 * original start.
 *
 * @param rig Pump under test.
 * @return Nothing.
 */
void runFiveMinutes(Rig& rig)
{
  constexpr uint32_t kTwoMinutes = 2UL * 60UL * 1000UL;
  constexpr uint32_t kFourMinutes = 4UL * 60UL * 1000UL;
  rig.port.currentCounts = kLoadedCounts;
  rig.port.voltageCounts = kTwelveVoltCounts;
  rig.port.switchHigh = true;
  rig.port.statusLow = true;
  rig.pump.update(0);
  rig.pump.turnOn();
  rig.pump.update(kTwoMinutes);
  expectRunning(rig);
  rig.pump.turnOn();
  rig.pump.update(kFourMinutes);
  expectRunning(rig);
  rig.pump.turnOn();
  rig.pump.update(kFiveMinuteRunMs);
  expectRunning(rig);
}

/**
 * Byte 224 holds the reason. A new pump on that store comes back
 * faulted and ignores turnOn. RAM from the previous pump is gone.
 *
 * @param port Port the first pump drove.
 * @param store Store the first pump wrote.
 * @param reason Fault code expected after the reload.
 * @return Nothing.
 */
void expectReasonSurvivesRestart(FakePumpPort& port, FakePumpStore& store,
                                 uint8_t reason)
{
  TEST_ASSERT_EQUAL_UINT8(reason, store.read(kFaultAddress));
  const PumpConfig config = makeConfig(kLimitMs, kCommandLimitMs);
  Pump restarted(port, store, config);
  restarted.update(0);
  expectFaulted(port, restarted, reason);
  port.switchHigh = true;
  port.statusLow = true;
  restarted.turnOn();
  expectFaulted(port, restarted, reason);
}

/**
 * After five minutes at 4000 mA and 12 V, 5000 mA for 60 ms is still
 * overcurrent. 59 ms stays running. The reason is stored and a new
 * pump comes back faulted. 775 counts is 5000 mA.
 *
 * @return Nothing.
 */
void testOvercurrentAfterFiveMinutesFaults()
{
  constexpr uint16_t kOverCounts = 775;
  Rig rig;
  runFiveMinutes(rig);

  rig.port.currentCounts = kOverCounts;
  rig.pump.update(kFiveMinuteRunMs);
  rig.pump.update(kFiveMinuteRunMs + 59);
  expectRunning(rig);
  rig.pump.update(kFiveMinuteRunMs + 60);

  expectFault(rig);
  expectReasonSurvivesRestart(rig.port, rig.store,
                              module_protocol::kPumpFaultOvercurrent);
}

/**
 * After five minutes settled at 12 V, a high sample and then the
 * terminal falling is still overcurrent. The reason is stored and
 * a new pump comes back faulted.
 *
 * @return Nothing.
 */
void testOvercurrentCollapseAfterFiveMinutesFaults()
{
  constexpr uint16_t kOverCounts = 775;
  Rig rig;
  runFiveMinutes(rig);

  rig.port.currentCounts = kOverCounts;
  rig.pump.update(kFiveMinuteRunMs);
  expectRunning(rig);

  rig.port.currentCounts = 0;
  rig.port.voltageCounts = 0;
  rig.port.statusLow = false;
  rig.pump.update(kFiveMinuteRunMs + 10);

  expectFault(rig);
  expectReasonSurvivesRestart(rig.port, rig.store,
                              module_protocol::kPumpFaultOvercurrent);
}

/**
 * After five minutes with nPGD low, 12 V and no current for 1 s is
 * still undercurrent. 999 ms stays running. The reason is stored
 * and a new pump comes back faulted.
 *
 * @return Nothing.
 */
void testUndercurrentAfterFiveMinutesFaults()
{
  Rig rig;
  runFiveMinutes(rig);

  rig.port.currentCounts = 0;
  rig.pump.update(kFiveMinuteRunMs);
  rig.pump.update(kFiveMinuteRunMs + 999);
  expectRunning(rig);
  rig.pump.update(kFiveMinuteRunMs + 1000);

  expectFault(rig);
  expectReasonSurvivesRestart(rig.port, rig.store,
                              module_protocol::kPumpFaultUndercurrent);
}

/**
 * Runs the pump state-machine tests. The desktop main() calls this.
 *
 * @return Nothing.
 */
void runPumpTests()
{
  RUN_TEST(testBootWithStatusHighStaysOff);
  RUN_TEST(testZeroCurrentStaysHeldPastTheLimit);
  RUN_TEST(testSecondTurnOnDoesNotRestartTheWindow);
  RUN_TEST(testStatusLowDuringStartTurnsGreenOn);
  RUN_TEST(testStatusHighThroughLimitFaults);
  RUN_TEST(testLimitBoundary);
  RUN_TEST(testUnarmedLimitSampleDoesNotFault);
  RUN_TEST(testSwitchHighAtTurnOnIsRunning);
  RUN_TEST(testStatusBlipWhileRunningStaysOn);
  RUN_TEST(testStatusHighWhileRunningFaults);
  RUN_TEST(testSwitchOpenWithNoCurrentGoesHeld);
  RUN_TEST(testTurnOnWithSwitchOpenStaysHeld);
  RUN_TEST(testSwitchCloseThenPowerGood);
  RUN_TEST(testRunningCurrentOpensCycle);
  RUN_TEST(testOpenSwitchCurrentDoesNotOpenCycle);
  RUN_TEST(testSwitchOpenLeavesCycleUntilShuntClose);
  RUN_TEST(testSwitchFlagFollowsPinAfterSupplyDrops);
  RUN_TEST(testOpenSwitchAtTenVoltsIsStuckOn);
  RUN_TEST(testCommandsWhileFaultedAreIgnored);
  RUN_TEST(testTurnOffFromHeldAndRunning);
  RUN_TEST(testResetFromFaultOnAndOff);
  RUN_TEST(testLimitUsesUnsignedWrap);
  RUN_TEST(testStatusLimitIsTheConstructorArgument);
  RUN_TEST(testCommandAgeBoundary);
  RUN_TEST(testRepeatedOnExtendsCommandAge);
  RUN_TEST(testRepeatedOnWhileHeldLeavesEnableHigh);
  RUN_TEST(testCommandLimitIsTheConstructorArgument);
  RUN_TEST(testCommandAgeWhileHeldTurnsOff);
  RUN_TEST(testStatusLowDoesNotRefreshCommandAge);
  RUN_TEST(testStatusFaultWinsOnTheSharedInstant);
  RUN_TEST(testSharedInstantWithNoCurrentTurnsOff);
  RUN_TEST(testCommandAgeLeavesFaultLatched);
  RUN_TEST(testCommandAgeUsesUnsignedWrap);
  RUN_TEST(testTurnOnAfterCommandAge);
  RUN_TEST(testHeldThenCurrentRiseStartsClean);
  RUN_TEST(testLoadedCurrentAndNpgdLowRuns);
  RUN_TEST(testCurrentBlipBeforeNpgdIsFailedStart);
  RUN_TEST(testCurrentFallWithNpgdLowStaysRunning);
  RUN_TEST(testRunClosesIntoHeldWithRecord);
  RUN_TEST(testScaleUsesTheProductFractions);
  RUN_TEST(testZeroDenominatorReadsZero);
  RUN_TEST(testSoftStartUsesUnsignedWrap);
  RUN_TEST(testStaleSampleDoesNotExtendAverage);
  RUN_TEST(testPowerGoodWaitsForFreshSample);
  RUN_TEST(testZeroDebounceClosesOnTheSameSample);
  RUN_TEST(testCommandAgeClosesOpenCycle);
  RUN_TEST(testRepeatedTurnOnLeavesOpenCycle);
  RUN_TEST(testTurnOffClosesCycle);
  RUN_TEST(testResetKeepsTotals);
  RUN_TEST(testLongCyclePersists);
  RUN_TEST(testShortCycleDoesNotPersist);
  RUN_TEST(testLaterLongCyclePersistsEarlierTotals);
  RUN_TEST(testTruncatedSaveDoesNotLoad);
  RUN_TEST(testTruncatedSaveLeavesPreviousSlot);
  RUN_TEST(testOvercurrentAtSixtyMsFaults);
  RUN_TEST(testOvercurrentCollapseFaults);
  RUN_TEST(testOvercurrentClearsWhenRunContinues);
  RUN_TEST(testNormalStopIsNotOvercurrent);
  RUN_TEST(testPressureRestartInrushIsNotOvercurrent);
  RUN_TEST(testPressureRestartOvercurrentAtSixtyMsFaults);
  RUN_TEST(testPressureRestartCollapseAfterSettledFaults);
  RUN_TEST(testOvercurrentUsesUnsignedWrap);
  RUN_TEST(testUndercurrentAtOneSecondFaults);
  RUN_TEST(testUndercurrentResetsWhenVoltageFalls);
  RUN_TEST(testConductingCurrentIsNotUndercurrent);
  RUN_TEST(testStuckOnAtOneHundredMsFaults);
  RUN_TEST(testStuckOnResetsWhenVoltageFalls);
  RUN_TEST(testStuckOnCurrentAtOneHundredMsFaults);
  RUN_TEST(testStuckOnIgnoresCurrentUnderOnMilliamps);
  RUN_TEST(testStuckOnResetsWhenCurrentFalls);
  RUN_TEST(testStuckOnKeepsWindowWhenOnlyVoltageFalls);
  RUN_TEST(testStuckOnCurrentAfterTurnOff);
  RUN_TEST(testSlowStartReasonStays);
  RUN_TEST(testResetClearsFaultReason);
  RUN_TEST(testLatchedFaultSurvivesANewPump);
  RUN_TEST(testStoredFaultByteReloads);
  RUN_TEST(testStoredFaultKeepsTotals);
  RUN_TEST(testFaultWriteDefersTheTotalsSlot);
  RUN_TEST(testResetClearsStoredFaultOnTheNextUpdate);
  RUN_TEST(testFirstFaultReasonStaysInTheStore);
  RUN_TEST(testRestartGapReportsHeldWithEnableClear);
  RUN_TEST(testLongRunLeavesEnableHighWhenTheSwitchOpens);
  RUN_TEST(testTurnOffDuringTheGapDropsTheSupply);
  RUN_TEST(testCommandAgeDuringTheGapDropsTheSupply);
  RUN_TEST(testStuckOnDuringTheGapDropsTheSupply);
  RUN_TEST(testTurnOnDuringTheGapLeavesEnableLow);
  RUN_TEST(testResetKeepsTheRestartGap);
  RUN_TEST(testNewPumpMayStartImmediately);
  RUN_TEST(testRestartLimitIsTheConstructorArgument);
  RUN_TEST(testRestartLimitUsesUnsignedWrap);
  RUN_TEST(testSlowStartRestartsAfterThePumpStops);
  RUN_TEST(testOvercurrentRestartsAfterThePumpStops);
  RUN_TEST(testUndercurrentWaitsForPowerGood);
  RUN_TEST(testUndercurrentRestartsAfterThePumpStops);
  RUN_TEST(testOpenSwitchOvercurrentIsStuckOn);
  RUN_TEST(testCurrentAfterTheSwitchOpensIsStuckOn);
  RUN_TEST(testBelowOnCurrentThenPowerGoodStartsTheAverage);
  RUN_TEST(testLongRunSwitchOpenClosesOnTheShunt);
  RUN_TEST(testGapCurrentDoesNotOpenACycle);
  RUN_TEST(testFailedStartKeepsLastRun);
  RUN_TEST(testOvercurrentAfterFiveMinutesFaults);
  RUN_TEST(testOvercurrentCollapseAfterFiveMinutesFaults);
  RUN_TEST(testUndercurrentAfterFiveMinutesFaults);
}
