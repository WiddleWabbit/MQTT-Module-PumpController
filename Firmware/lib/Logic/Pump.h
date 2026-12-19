#pragma once

#include <stdint.h>

#include "IPumpPort.h"
#include "IPumpStore.h"

/**
 * Product settings for one pump. The sketch owns the values.
 * The scale turns 10-bit counts into millivolts and milliamps:
 * result = counts * num / den.
 */
struct PumpConfig
{
  uint32_t statusLimitMs;
  uint32_t commandLimitMs;
  uint16_t onMilliamps;
  uint16_t offMilliamps;
  uint32_t offDebounceMs;
  uint16_t settledMillivolts;
  uint32_t cycleMinMs;
  uint16_t millivoltsNum;
  uint16_t millivoltsDen;
  uint16_t milliampsNum;
  uint16_t milliampsDen;
  uint16_t overcurrentMilliamps;
  uint32_t overcurrentLimitMs;
  uint16_t undercurrentMilliamps;
  uint32_t undercurrentLimitMs;
  uint32_t stuckOnLimitMs;
  uint32_t restartLimitMs;
};

/**
 * One pump on the LM5060. Enable is the MCU side of the pressure
 * AND gate. While the on command is inside its age and no fault is
 * latched, the sensor supply stays on. A start is the moment enable
 * is on and the switch conducts. The next start waits until
 * restartLimitMs after that moment. The moment stays in RAM and
 * survives turn-off, the command age, and reset(). A chip reset
 * forgets it, so the first start after boot may be immediate.
 * If the switch opens before the limit, enable goes low until it
 * has passed and the supply stays on. A run that has already lasted
 * the limit leaves enable high when the switch opens. Turn-off, the
 * command age, and a fault drop the supply and enable on that pass.
 * Running is that start. Held is the command still on otherwise,
 * including the gap, where the enable flag is clear.
 * A fault latches the first reason. Slow start, overcurrent, and
 * undercurrent run only during a start, and each one begins again
 * from zero after the pump stops. Slow start is current at or above
 * onMilliamps while nPGD stays high for statusLimitMs. Overcurrent
 * is current at or above overcurrentMilliamps for overcurrentLimitMs,
 * or that current after this start has reached settledMillivolts
 * followed by the terminal falling below it. Undercurrent is current
 * below undercurrentMilliamps while the terminal stays settled for
 * undercurrentLimitMs, once nPGD has been low on this start. Stuck
 * on is the switch open or enable low, with the terminal still
 * settled or current still at or above onMilliamps, for
 * stuckOnLimitMs.
 * The green lamp follows nPGD. The yellow lamp follows fault.
 * Held and running are both reported as on.
 *
 * A cycle opens when the pump is running and current rises through
 * onMilliamps. It does not open while the switch is open. It closes
 * when current falls through offMilliamps for offDebounceMs. Totals
 * for a cycle at least cycleMinMs long are written to the store. The
 * latched fault reason is also kept in the store, so a chip reset
 * comes back faulted until the update after reset().
 *
 * turnOn, turnOff, reset, state, readFault, and the three record
 * reads may run from the TWI interrupt. update runs from the main
 * loop with interrupts off. No Arduino types.
 */
class Pump
{
public:
  /**
   * Binds the port and the store. The phase starts off and the
   * constructor does not touch the pins or the store, because
   * globals run before the chip is ready. The first update loads
   * the store.
   *
   * @param port Enable, the switch, nPGD, the lamps, and the sense pair.
   * @param store Totals and the fault reason, kept across reset.
   * @param config Limits and the sense scale. Copied.
   */
  Pump(IPumpPort& port, IPumpStore& store, const PumpConfig& config);

  /**
   * Loads the store on the first call. Samples the switch, nPGD, and
   * the sense pair when a new one is ready, decides whether a start
   * is underway, then the fault watches, then the phase, then the
   * on-command age. Writes at most one changed store byte, either
   * the fault reason or one totals byte. The caller must not run
   * this concurrently with turnOn, turnOff, reset, or the record
   * reads.
   *
   * @param nowMs Milliseconds from the same clock as the last call.
   *        Unsigned wrap is valid.
   * @return Nothing.
   */
  void update(uint32_t nowMs);

  /**
   * Wire state: off, on, or fault. Held and running are on.
   *
   * @return module_protocol pump state byte.
   */
  uint8_t state() const;

  /**
   * Writes the GET_PUMP_NOW payload. dest holds 8 bytes.
   *
   * @param dest Destination. Not retained.
   * @return Nothing.
   */
  void readNow(uint8_t* dest) const;

  /**
   * Writes the GET_PUMP_CYCLE payload. dest holds 16 bytes.
   * This is the open cycle, or the last one that closed.
   *
   * @param dest Destination. Not retained.
   * @return Nothing.
   */
  void readCycle(uint8_t* dest) const;

  /**
   * Writes the GET_PUMP_TOTALS payload. dest holds 16 bytes.
   *
   * @param dest Destination. Not retained.
   * @return Nothing.
   */
  void readTotals(uint8_t* dest) const;

  /**
   * Writes the GET_FAULT payload. dest holds 2 bytes: reason, then
   * index. The pump index is 0. Reason 0 is no fault.
   *
   * @param dest Destination. Not retained.
   * @return Nothing.
   */
  void readFault(uint8_t* dest) const;

  /**
   * Powers the sensor from off. The phase is running when the switch
   * already conducts and a start is allowed, and held otherwise.
   * While held or running, records the command time and leaves the
   * open cycle alone. A start still inside restartLimitMs keeps
   * enable low. Ignored while faulted.
   *
   * @return Nothing.
   */
  void turnOn();

  /**
   * Turns the pump off from held or running, drops the sensor
   * supply and enable, and closes an open cycle. Ignored while
   * faulted, so only reset() clears a fault.
   *
   * @return Nothing.
   */
  void turnOff();

  /**
   * Clears a fault and turns the switch off. Enable low is the
   * LM5060 reset. The RAM fault clears now. The stored reason
   * clears on the next update(). Totals are kept. The last start
   * time is kept, so a turnOn() inside the restart limit stays in
   * the gap. A later turnOn() is accepted.
   *
   * @return Nothing.
   */
  void reset();

private:
  enum class Phase : uint8_t
  {
    Off,
    Held,
    Running,
    Fault
  };

  // Seven slots leave address 224 free. That one byte is the fault
  // reason, so a latch is a single program and a totals save cannot
  // overwrite it. 0xFF, 0, and any other unknown value are no fault.
  static constexpr uint8_t kSlotBytes = 32;
  static constexpr uint8_t kSlotCount = 7;
  static constexpr uint16_t kFaultAddress =
      static_cast<uint16_t>(kSlotCount * kSlotBytes);
  static constexpr uint8_t kMagic = 0xC3;

  /**
   * Records the on command at the last update time.
   *
   * @return Nothing.
   */
  void _noteOn();

  /**
   * Turns the switch off when the on command is older than the
   * command limit. Off and fault are left as they are. An open
   * cycle is closed first.
   *
   * @return Nothing.
   */
  void _applyCommandAge();

  /**
   * Reads the switch and nPGD into the live flags.
   *
   * @return Nothing.
   */
  void _samplePins();

  /**
   * Drives the sensor supply when the level has changed.
   *
   * @param on True to power the switch.
   * @return Nothing.
   */
  void _driveSupply(bool on);

  /**
   * Reads the switch and nPGD and, when a new pair is ready, the
   * sense scale. The cycle is noted after the start decision.
   *
   * @return Nothing.
   */
  void _takeSense();

  /**
   * Decides whether this pass is a start, and whether enable is
   * wanted. A start that has just ended clears the run-fault timers.
   * The last start time is left as it is.
   *
   * @return Nothing.
   */
  void _decideMotorRun();

  /**
   * Clears the slow-start, overcurrent, and undercurrent timers,
   * including the settled-terminal and power-good memories.
   *
   * @return Nothing.
   */
  void _clearRunTimers();

  /**
   * Opens, updates, or closes a cycle from the latest sample.
   *
   * @return Nothing.
   */
  void _noteSample();

  /**
   * Latches slow start while a start is underway, current stays at
   * or above onMilliamps, and nPGD stays high.
   *
   * @return Nothing.
   */
  void _watchSlowStart();

  /**
   * Moves between held and running from the start decision.
   *
   * @return Nothing.
   */
  void _applyRunPhase();

  /**
   * Latches overcurrent during a start, from a sustained high
   * sample or from a high sample followed by the terminal falling.
   *
   * @return Nothing.
   */
  void _watchOvercurrent();

  /**
   * Latches undercurrent during a start, once nPGD has been low,
   * when the terminal stays settled and the current stays below
   * the floor.
   *
   * @return Nothing.
   */
  void _watchUndercurrent();

  /**
   * Latches a stuck output when the pump should be off and either
   * the terminal stays settled or current stays at or above
   * onMilliamps. Idle during a start.
   *
   * @return Nothing.
   */
  void _watchStuckOn();

  /**
   * Clears the fault reason and the fault-watch timers.
   *
   * @return Nothing.
   */
  void _clearFaultWatch();

  /**
   * Records power-good time, the running minimum, and the average.
   *
   * @return Nothing.
   */
  void _notePowerGood();

  /**
   * Moves to off. Drops the sensor supply and enable. Closes an
   * open cycle. The green lamp follows nPGD.
   *
   * @return Nothing.
   */
  void _enterOff();

  /**
   * Moves to held. The supply stays on. Enable follows the start
   * decision. Clears the run-fault timers so the next start is new.
   *
   * @return Nothing.
   */
  void _enterHeld();

  /**
   * Moves to running. Supply and enable stay on. The green lamp
   * follows nPGD.
   *
   * @return Nothing.
   */
  void _enterRunning();

  /**
   * Latches fault with the first reason. A later call keeps that
   * reason. Closes an open cycle. Supply and enable go low. Yellow
   * comes on.
   *
   * @param reason Pump fault code. Not zero.
   * @return Nothing.
   */
  void _enterFault(uint8_t reason);

  /**
   * Drives the supply from the phase and enable from the start
   * decision. The green lamp follows nPGD. The yellow lamp follows
   * fault. A level that is already driven is left alone.
   *
   * @return Nothing.
   */
  void _applyOutputs();

  /**
   * Starts a cycle at the current sample.
   *
   * @return Nothing.
   */
  void _openCycle();

  /**
   * Closes the open cycle and updates the totals.
   *
   * @return Nothing.
   */
  void _closeCycle();

  /**
   * Raises the cycle and lifetime peaks from the current sample.
   *
   * @return Nothing.
   */
  void _notePeaks();

  /**
   * Records soft-start when the terminal voltage has reached the
   * settled level.
   *
   * @return Nothing.
   */
  void _noteSettled();

  /**
   * Loads the newest valid totals slot. An empty store stays zero.
   * A known reason at the fault address comes back faulted.
   *
   * @return Nothing.
   */
  void _loadStore();

  /**
   * True when the byte is one of the four pump fault reasons.
   *
   * @param reason Stored byte.
   * @return True for slow start, overcurrent, undercurrent, or stuck on.
   */
  static bool _isStoredFault(uint8_t reason);

  /**
   * Queues the current totals. A save already in progress restarts.
   *
   * @return Nothing.
   */
  void _armSave();

  /**
   * Writes at most one changed byte. A pending fault clear takes
   * that byte. Otherwise one byte of the queued totals slot.
   *
   * @return Nothing.
   */
  void _serviceStore();

  /**
   * Fills one save image from the RAM totals.
   *
   * @param image 32-byte destination.
   * @param sequence Sequence stored in the slot.
   * @return Nothing.
   */
  void _fillImage(uint8_t* image, uint32_t sequence) const;

  /**
   * Scales one conversion. A zero denominator returns 0.
   *
   * @param counts ADC counts.
   * @param num Scale numerator.
   * @param den Scale denominator.
   * @return Scaled value, truncated.
   */
  static uint16_t _scale(uint16_t counts, uint16_t num, uint16_t den);

  /**
   * Writes a big-endian uint16.
   *
   * @param dest Two-byte destination.
   * @param value Value to write.
   * @return Nothing.
   */
  static void _writeU16(uint8_t* dest, uint16_t value);

  /**
   * Writes a big-endian uint32.
   *
   * @param dest Four-byte destination.
   * @param value Value to write.
   * @return Nothing.
   */
  static void _writeU32(uint8_t* dest, uint32_t value);

  /**
   * Caps a millisecond span at the uint16 wire field.
   *
   * @param elapsedMs Elapsed milliseconds.
   * @return Elapsed, or 65535 when it does not fit.
   */
  static uint16_t _capMs(uint32_t elapsedMs);

  /**
   * Run seconds for the open cycle, or the closed cycle.
   *
   * @return Seconds, capped at 65535.
   */
  uint16_t _cycleSeconds() const;

  /**
   * Average millivolts for the cycle payload.
   *
   * @return Truncated mean, or 0 when no power-good sample exists.
   */
  uint16_t _averageMv() const;

  /**
   * Average milliamps for the cycle payload.
   *
   * @return Truncated mean, or 0 when no power-good sample exists.
   */
  uint16_t _averageMa() const;

  IPumpPort& _port;
  IPumpStore& _store;
  PumpConfig _config;
  volatile uint32_t _nowMs;
  volatile uint32_t _windowStartedAt;
  volatile uint32_t _lastOnMs;
  volatile Phase _phase;
  volatile bool _windowArmed;
  volatile bool _npgdLow;
  volatile bool _switchHigh;
  volatile bool _enableHigh;
  bool _enableDriven;
  bool _supplyOn;
  bool _supplyDriven;
  bool _greenOn;
  bool _greenDriven;
  bool _yellowOn;
  bool _yellowDriven;
  volatile uint8_t _faultReason;
  bool _outputWasSettled;
  bool _overcurrentSeen;
  bool _overcurrentArmed;
  bool _underArmed;
  bool _stuckArmed;
  uint32_t _overcurrentSinceMs;
  uint32_t _underSinceMs;
  uint32_t _stuckSinceMs;
  bool _startSeen;
  uint32_t _startMs;
  bool _inStart;
  bool _enableWanted;
  bool _runPowerGood;

  bool _storeLoaded;
  bool _senseFresh;
  bool _cycleOpen;
  bool _powerGoodSeen;
  bool _softReached;
  bool _minValid;
  bool _belowArmed;
  bool _fallen;
  bool _cycledSinceOn;
  bool _saveActive;
  volatile bool _faultClearPending;
  bool _storeProgrammed;
  uint16_t _voltageMv;
  uint16_t _currentMa;
  uint16_t _peakMv;
  uint16_t _peakMa;
  uint16_t _minMv;
  uint16_t _lifePeakMv;
  uint16_t _lifePeakMa;
  uint16_t _softMs;
  uint16_t _powerGoodMs;
  uint16_t _closedSeconds;
  uint16_t _lastRunSeconds;
  uint16_t _failedStarts;
  uint32_t _cycleStartMs;
  uint32_t _belowSinceMs;
  uint32_t _sumMv;
  uint32_t _sumMa;
  uint32_t _avgCount;
  uint32_t _completedCycles;
  uint32_t _totalSeconds;
  uint32_t _nextSequence;
  uint32_t _saveSequence;
  uint8_t _saveSlot;
  uint8_t _saveStep;
  uint8_t _saveImage[kSlotBytes];
};
