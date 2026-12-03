/*
 * MIDI16.h by Andrew R. Brown 2023
 *
 * Lightweight MIDI send/receive for M16. Supports ESP32, ESP8266, and RP2040.
 * ESP32: supports beginClockTask() which captures incoming clock timestamps in
 * a high-priority FreeRTOS task, independent of loop() scheduling jitter.
 *
 * M16 is inspired by the Mozzi 8-bit audio library (Tim Barrass, 2012).
 * Licensed under Creative Commons Attribution-NonCommercial-ShareAlike 4.0.
 */

#ifndef MIDI16_H_
#define MIDI16_H_

#include <stdint.h>

#if IS_ESP32()
#include <HardwareSerial.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

// ESP8266 exposes its full-duplex hardware UART as Serial; the other supported
// boards use Serial2 for the MIDI port.
#if IS_ESP8266()
  #define MIDI16_UART Serial
#else
  #define MIDI16_UART Serial2
#endif

/** Values accepted by MIDI16::setMidiThruMode(). */
static const uint8_t MIDI_THRU_OFF = 0;
static const uint8_t MIDI_THRU_ALL = 1;
static const uint8_t MIDI_THRU_UNUSED = 2;

class MIDI16 {

public:
  static const uint8_t noteOn              = 0x90;
  static const uint8_t noteOff             = 0x80;
  static const uint8_t polyphonicAfterTouch = 0xA0;
  static const uint8_t controlChange       = 0xB0;
  static const uint8_t programChange       = 0xC0;
  static const uint8_t channelAfterTouch   = 0xD0;
  static const uint8_t pitchBend           = 0xE0;
  static const uint8_t clock               = 0xF8;
  static const uint8_t start               = 0xFA;
  static const uint8_t cont                = 0xFB;
  static const uint8_t stop                = 0xFC;

  /** Coalesce control values on the caller's control thread. Call take()
   * regularly, including after input stops, to deliver the final value.
   * Times are unsigned milliseconds; interval zero disables rate limiting.
   */
  class LatestValue {
  public:
    void setInterval(uint32_t milliseconds) { interval = milliseconds; }
    void reset(int32_t value = 0, uint32_t now = 0) {
      latest = delivered = value; lastUpdate = now; pending = false;
    }
    void submit(int32_t value) { latest = value; pending = latest != delivered; }
    bool take(uint32_t now, int32_t &value) {
      if (!pending || (uint32_t)(now - lastUpdate) < interval) return false;
      value = delivered = latest; pending = false; lastUpdate = now;
      return true;
    }
  private:
    int32_t latest = 0, delivered = 0;
    uint32_t interval = 0, lastUpdate = 0;
    bool pending = false;
  };

  /** MIDI controller pickup with a 0..127 target and selectable tolerance.
   * A context change resets pickup, for example when editing another connector.
   */
  class ControllerPickup {
  public:
    void reset() { initialized = hasLast = pickedUp = false; }
    bool process(uint8_t value, uint8_t target, uint8_t context = 0,
                 uint8_t tolerance = 1) {
      value &= 127; target &= 127;
      if (!initialized || context != previousContext ||
          (!pickedUp && target != previousTarget)) {
        initialized = true; previousTarget = target; previousContext = context;
        hasLast = false; pickedUp = false;
      }
      if (pickedUp) return true;
      const bool crossed = hasLast &&
          ((last < target && value >= target) || (last > target && value <= target));
      const int difference = (int)value - (int)target;
      if ((difference >= -(int)tolerance && difference <= (int)tolerance) || crossed)
        pickedUp = true;
      last = value; hasLast = true;
      return pickedUp;
    }
  private:
    uint8_t previousTarget = 0, previousContext = 0, last = 0;
    bool initialized = false, hasLast = false, pickedUp = false;
  };

  /** Fixed-capacity held-note tracker. Supply a shared press order if notes
   * must be ordered alongside other inputs such as touch pads. */
  class HeldNotes {
  public:
    static const int capacity = 32;
    struct Note {
      uint8_t channel = 0, note = 0, velocity = 0, polyPressure = 0;
      uint32_t pressOrder = 0;
      bool held = false;
    };
    Note& operator[](int index) { return notes[index]; }
    const Note& operator[](int index) const { return notes[index]; }
    void reset() { for (int i = 0; i < capacity; ++i) notes[i] = Note{}; }
    int newest() const {
      int result = -1;
      for (int i = 0; i < capacity; ++i)
        if (notes[i].held && (result < 0 || notes[i].pressOrder > notes[result].pressOrder)) result = i;
      return result;
    }
    void noteOn(uint8_t channel, uint8_t pitch, uint8_t velocity, uint32_t order) {
      int freeSlot = -1, oldest = 0, slot = -1;
      for (int i = 0; i < capacity; ++i) {
        if (notes[i].held && notes[i].channel == channel && notes[i].note == pitch) { slot = i; break; }
        if (!notes[i].held && freeSlot < 0) freeSlot = i;
        if (notes[i].pressOrder < notes[oldest].pressOrder) oldest = i;
      }
      if (slot < 0) slot = freeSlot >= 0 ? freeSlot : oldest;
      notes[slot] = {channel, pitch, velocity, 0, order, true};
    }
    void noteOff(uint8_t channel, uint8_t pitch) {
      for (int i = 0; i < capacity; ++i)
        if (notes[i].held && notes[i].channel == channel && notes[i].note == pitch) notes[i].held = false;
    }
    void setPolyPressure(uint8_t channel, uint8_t pitch, uint8_t pressure) {
      for (int i = 0; i < capacity; ++i)
        if (notes[i].held && notes[i].channel == channel && notes[i].note == pitch) {
          notes[i].polyPressure = pressure; break;
        }
    }
  private:
    Note notes[capacity] = {};
  };

  /** Optional standard-MIDI pressure tracker, owned by the control thread.
   * Channel state costs 16 bytes. Applications keep one poly-pressure byte per
   * active voice, clear it on Note On, and stop updating that voice at Note Off.
   * All channels and note numbers are zero-based MIDI values.
   */
  class Aftertouch {
  public:
    void reset() { for (uint8_t &value : channels) value = 0; }
    bool process(uint8_t status, uint8_t ch, uint8_t d1, uint8_t d2 = 0) {
      if (ch >= 16 || status >= 0xf0) return false;
      status &= 0xf0;
      if (status == 0xd0) { channels[ch] = d1 & 127; return true; }
      if (status == 0xb0 && d1 == 121) { channels[ch] = 0; return true; }
      return false;
    }
    /** Feed each event to process() first, then to updateNote() for held voices.
     * Returns true when this event addresses the supplied channel/note.
     * Channel Pressure is data1; Polyphonic Key Pressure is data2.
     */
    bool updateNote(uint8_t &polyPressure, uint8_t noteChannel, uint8_t note,
                    uint8_t status, uint8_t ch, uint8_t d1, uint8_t d2 = 0) const {
      if (ch >= 16 || note >= 128 || ch != noteChannel || status >= 0xf0) return false;
      status &= 0xf0;
      if (status == 0xa0 && d1 == note) { polyPressure = d2 & 127; return true; }
      if (status == 0xb0 && d1 == 121) { polyPressure = 0; return true; }
      return status == 0xd0;
    }
    uint8_t pressure(uint8_t ch, uint8_t polyPressure = 0) const {
      if (ch >= 16) return 0;
      polyPressure &= 127;
      return channels[ch] > polyPressure ? channels[ch] : polyPressure;
    }
    float gain(uint8_t ch, uint8_t polyPressure = 0, float maxBoost = 0.3f) const {
      return 1.0f + pressure(ch, polyPressure) * (maxBoost / 127.0f);
    }
  private:
    uint8_t channels[16] = {};
  };

  /** Optional, allocation-free MPE state tracker. All channels are zero-based.
   * Feed each event returned by read() to process(), in order, on the control
   * thread. This does not allocate voices or change the MIDI parser/routing.
   * Applications own Note On/Off lifetimes and freeze member expression at Off.
   */
  class MPE {
  public:
    enum Change { None = 0, Expression = 1, Configuration = 2, Sustain = 4,
                  ResetControllers = 8 };
    MPE() { reset(); }
    void reset(bool lowerZone = true) {
      members[0] = lowerZone ? 15 : 0;
      members[1] = 0;
      for (uint8_t ch = 0; ch < 16; ++ch) resetChannel(ch);
    }
    int8_t manager(uint8_t ch) const {
      if (ch >= 16) return -1;
      if (members[0] && ch <= members[0]) return 0;
      if (members[1] && ch >= 15 - members[1]) return 15;
      return -1;
    }
    bool isManager(uint8_t ch) const { return manager(ch) == ch; }
    bool isMember(uint8_t ch) const { return manager(ch) >= 0 && !isManager(ch); }
    bool enabled() const { return members[0] || members[1]; }
    uint8_t memberCount(bool upper = false) const { return members[upper ? 1 : 0]; }
    // New zone wins any overlap; configuration resets affected channel controls.
    bool configure(uint8_t managerChannel, uint8_t count) {
      if ((managerChannel != 0 && managerChannel != 15) || count > 15) return false;
      int8_t previous[16];
      for (uint8_t ch = 0; ch < 16; ++ch) previous[ch] = manager(ch);
      uint8_t z = managerChannel == 15 ? 1 : 0;
      members[z] = count;
      if (count == 15) members[1-z] = 0;
      else if (count && members[1-z] && count + members[1-z] > 14)
        members[1-z] = 14 - count;
      for (uint8_t ch = 0; ch < 16; ++ch) {
        if (previous[ch] != manager(ch) || manager(ch) == managerChannel)
          resetChannel(ch);
      }
      return true;
    }
    uint8_t process(uint8_t status, uint8_t ch, uint8_t d1, uint8_t d2 = 0) {
      if (ch >= 16 || status >= 0xf0) return None;
      status &= 0xf0; d1 &= 127; d2 &= 127;
      if (status == 0xe0) { bend[ch] = MIDI16::value14(d1, d2); return Expression; }
      if (status == 0xd0) { pressure[ch] = d1; return Expression; }
      if (status != 0xb0) return None;
      switch (d1) {
        case 101: rpnMSB[ch] = d2; return None;
        case 100: rpnLSB[ch] = d2; return None;
        case 99: case 98: rpnMSB[ch] = rpnLSB[ch] = 127; return None;
        case 6:
          if (rpnMSB[ch] != 0) return None;
          if (rpnLSB[ch] == 6) return configure(ch, d2) ? Configuration : None;
          if (rpnLSB[ch] == 0 && d2 <= 96) {
            int8_t m = manager(ch);
            for (uint8_t c = 0; c < 16; ++c)
              if (c == ch || (isMember(ch) && isMember(c) && manager(c) == m)) range[c] = d2;
            return Expression;
          }
          return None;
        case 74: timbre[ch] = d2; return Expression;
        case 64:
          if (isManager(ch)) { sustain[ch] = d2 >= 64; return Sustain; }
          return None;
        case 121:
          // Reset performance controls, preserving zone and bend sensitivity.
          bend[ch] = 8192; pressure[ch] = 0; timbre[ch] = 64;
          sustain[ch] = false; rpnMSB[ch] = rpnLSB[ch] = 127;
          return Expression | Sustain | ResetControllers;
        default: return None;
      }
    }
    float bendSemitones(uint8_t ch) const {
      return ch < 16 ? MIDI16::pitchBendSemitones(bend[ch], range[ch]) : 0.0f;
    }
    float combinedBendSemitones(uint8_t ch) const {
      int8_t m = manager(ch);
      return bendSemitones(ch) + (m >= 0 && m != ch ? bendSemitones(m) : 0.0f);
    }
    uint8_t bendRange(uint8_t ch) const { return ch < 16 ? range[ch] : 0; }
    uint8_t combinedPressure(uint8_t ch) const {
      if (ch >= 16) return 0;
      int8_t m = manager(ch);
      return m >= 0 && pressure[m] > pressure[ch] ? pressure[m] : pressure[ch];
    }
    uint8_t combinedTimbre(uint8_t ch) const {
      if (ch >= 16) return 64;
      int8_t m = manager(ch);
      int value = timbre[ch] + (m >= 0 && m != ch ? (int)timbre[m] - 64 : 0);
      return value < 0 ? 0 : (value > 127 ? 127 : value);
    }
    bool sustainDown(uint8_t ch) const {
      int8_t m = manager(ch);
      return m >= 0 && sustain[m];
    }
  private:
    uint8_t members[2];
    uint16_t bend[16];
    uint8_t pressure[16], timbre[16], range[16], rpnMSB[16], rpnLSB[16];
    bool sustain[16];
    void resetChannel(uint8_t ch) {
      bend[ch] = 8192; pressure[ch] = 0; timbre[ch] = 64;
      range[ch] = isMember(ch) ? 48 : 2;
      rpnMSB[ch] = rpnLSB[ch] = 127; sustain[ch] = false;
    }
  };

  static uint16_t value14(uint8_t lsb, uint8_t msb) {
    return ((uint16_t)(msb & 127) << 7) | (lsb & 127);
  }
  static float pitchBendSemitones(uint16_t value, float range = 2.0f) {
    int offset = (int)(value > 16383 ? 16383 : value) - 8192;
    return offset * (range / (offset < 0 ? 8192.0f : 8191.0f));
  }

  /** Default constructor – uses sProject PCB pins (rx=37, tx=38). */
  MIDI16() : MIDI16(37, 38) {}

  /** @param rx  GPIO pin for MIDI receive
   *  @param tx  GPIO pin for MIDI transmit */
  MIDI16(int rx, int tx) : recievePin(rx), transmitPin(tx) {
    delete[] message;
    message = new uint8_t[3];
    // ESP32 UART startup is deferred until first I/O or beginClockTask().
    // A global MIDI16 can be constructed before the global HardwareSerial.
    #if IS_ESP8266()
    Serial.begin(31250);
    #endif
    #if IS_RP2040()
    Serial2.setRX(rx);
    Serial2.setTX(tx);
    MIDI16_UART.begin(31250);
    #endif
  }

  // ── Clock task (ESP32 only) ───────────────────────────────────────────────

  #if IS_ESP32()
  /** Start a high-priority FreeRTOS task that reads all incoming MIDI bytes
   *  from Serial2 and timestamps 0xF8 clock pulses the instant they arrive,
   *  independent of loop() scheduling. All MIDI receive is transparently
   *  routed through an internal ring buffer — read() behaviour is unchanged.
   *
   *  Call once in setup() after MIDI16 construction.
   *
   *  @param coreID    Core to pin the task to. Default 1 (same as loop()).
   *  @param priority  FreeRTOS priority. Default 5 (above loop() at 1).
   *                   If M16 audio tasks run on Core 1, raise to
   *                   configMAX_PRIORITIES-2 to avoid being starved. */
  void beginClockTask(int coreID = 1, int priority = 5) {
    if (_clockTaskHandle) return;
    if (!ensureUartStarted()) return;
    _clockTaskActive = true;   // switch read() to ring-buffer mode first
    BaseType_t created = xTaskCreatePinnedToCore(
        _clockTaskFn, "midi_clk", 2048,
        this, priority, &_clockTaskHandle, coreID);
    if (created != pdPASS) {
      _clockTaskHandle = NULL;
      _clockTaskActive = false;
    }
  }

  void endClockTask() {
    if (!_clockTaskHandle) return;
    vTaskDelete(_clockTaskHandle);
    _clockTaskHandle = NULL;
    _clockTaskActive = false;
    // Preserve delivery semantics when returning to direct-output mode.
    drainQueuedTxDirect();
  }

  /** Send outgoing MIDI clock at the given BPM (24 PPQN) from the clock task,
   *  decoupled from loop() scheduling jitter. Starts the clock task if not
   *  already running. Set bpm=0 or call stopClockSend() to stop. */
  void setClockSendBpm(float bpm) {
    if (bpm > 0) {
      _sendIntervalUs = (unsigned long)(60.0f / bpm * 1000000.0f / 24.0f);
      _nextSendTime   = micros() + _sendIntervalUs;
    } else {
      _sendIntervalUs = 0;
    }
    if (bpm > 0 && !_clockTaskHandle) beginClockTask();
  }

  void stopClockSend() { _sendIntervalUs = 0; }

  /** Number of ordinary channel messages dropped because their TX queue was full. */
  uint32_t getTxDroppedMessageCount() const {
    return _txDroppedMessages.load(std::memory_order_relaxed);
  }

  /** Number of explicit Real-Time messages dropped because their priority queue was full. */
  uint32_t getTxDroppedRealtimeCount() const {
    return _txDroppedRealtime.load(std::memory_order_relaxed);
  }

  /** Number of task passes where the UART lacked room for the next queued message. */
  uint32_t getTxBackpressureCount() const {
    return _txBackpressure.load(std::memory_order_relaxed);
  }
  #endif

  // ── Send ─────────────────────────────────────────────────────────────────

  void sendNoteOn(int channel, int pitch, int velocity) {
    sendChannelMessage((uint8_t)(144 + channel), (uint8_t)pitch,
                       (uint8_t)velocity, 3);
  }
  void sendNoteOff(int channel, int pitch, int velocity) {
    sendChannelMessage((uint8_t)(128 + channel), (uint8_t)pitch,
                       (uint8_t)velocity, 3);
  }
  void sendControlChange(int channel, int control, int value) {
    sendChannelMessage((uint8_t)(176 + channel), (uint8_t)control,
                       (uint8_t)value, 3);
  }
  void sendClock()    { sendRealtimeMessage(248); }
  void sendStart()    { sendRealtimeMessage(250); }
  void sendContinue() { sendRealtimeMessage(251); }
  void sendStop()     { sendRealtimeMessage(252); }

  /** Enable or disable MIDI Thru. When enabled, every received MIDI byte is
   *  copied to the MIDI output, including Real-Time, System Common and SysEx
   *  data. Disabled by default. */
  void setMidiThru(bool enabled) {
    _modeThruActive = false;
    _midiThruMode = enabled ? MIDI_THRU_ALL : MIDI_THRU_OFF;
    _midiThru = enabled;
  }

  /** Select application-aware thru. Realtime is forwarded in every mode.
   * UNUSED_DATA automatically forwards System Common and SysEx; the sketch
   * calls forwardUnhandledMessage() for each unhandled channel event.
   * MIDI Extend takes precedence while enabled. Call on the MIDI control thread.
   */
  void setMidiThruMode(uint8_t mode) {
    if (mode != MIDI_THRU_OFF && mode != MIDI_THRU_ALL &&
        mode != MIDI_THRU_UNUSED) return;
    _midiThruMode = mode;
    _modeThruActive = true;
    _midiThru = (mode == MIDI_THRU_ALL);
  }
  uint8_t getMidiThruMode() const { return _midiThruMode; }

  /** Forward the last read channel message if the application did not use it. */
  void forwardUnhandledMessage() {
    if (!_modeThruActive || _midiExtend || _midiThruMode != MIDI_THRU_UNUSED ||
        _lastWireStatus < 0x80 || _lastWireStatus >= 0xF0) return;
    const uint8_t status = _lastWireStatus;
    const uint8_t type = status & 0xF0;
    sendChannelMessage(status, message[1], message[2],
                       (type == 0xC0 || type == 0xD0) ? 2 : 3);
  }

  /** Return whether MIDI Thru is enabled. */
  bool getMidiThru() const { return _midiThru; }

  /** Enable MIDI Extend mode. Up to extendPoly simultaneous note events are
   *  delivered locally; additional notes are sent to MIDI output. Other MIDI
   *  messages are both delivered locally and passed to MIDI output. */
  void setMidiExtend(bool enabled) { _midiExtend = enabled; }

  /** Set the local polyphony limit used by MIDI Extend mode (1-127 voices). */
  void setExtendPoly(uint8_t voices) {
    _extendPoly = voices < 1 ? 1 : (voices > 127 ? 127 : voices);
  }

  /** Return the local polyphony limit used by MIDI Extend mode. */
  uint8_t getExtendPoly() const { return _extendPoly; }

  /** Restrict MIDI Extend's local note allowance to one MIDI channel (1-16).
   * Set to 0 to allow notes from all channels locally. Messages on other
   * channels are forwarded and their note-off routing is tracked separately.
   */
  void setExtendChannel(uint8_t channel) {
    if (channel == 0) _extendChannel = 0xFF;
    else if (channel <= 16) _extendChannel = channel - 1;
  }

  /** Return the MIDI Extend local channel (1-16), or 0 for all channels. */
  uint8_t getExtendChannel() const {
    return _extendChannel == 0xFF ? 0 : _extendChannel + 1;
  }

  /** Return whether MIDI Extend mode is enabled. */
  bool getMidiExtend() const { return _midiExtend; }

  /** Forward the most recent event returned by read(). Supports channel and
   *  Real-Time messages; SysEx and System Common are available through byte thru. */
  void forwardReceivedMessage() {
    uint8_t status = message[0];
    if (status >= 0xF8) {
      sendRealtimeMessage(status);
    } else if (status >= 0x80 && status < 0xF0) {
      uint8_t type = status & 0xF0;
      uint8_t length = (type == 0xC0 || type == 0xD0) ? 2 : 3;
      sendChannelMessage(status, message[1], message[2], length);
    }
  }

  // ── Receive ──────────────────────────────────────────────────────────────

  /** Read one complete MIDI event. Returns the status byte (channel stripped
   *  to 0), or 0 if no complete event is available yet. Parsing is persistent:
   *  running status, split UART arrivals, and interleaved Real-Time bytes are
   *  handled without losing the surrounding channel message. */
  uint16_t read() {
    #if IS_ESP32()
    if (!ensureUartStarted()) return 0;
    #endif
    // Drain only bytes already available. An incomplete channel message stays
    // in parser state until a later call, rather than blocking the audio/control
    // loop or discarding data bytes that have not reached the UART yet.
    for (;;) {
      while (srcAvail() && !eventQueueFull()) {
        // In selective mode, let the sketch decide about the previous channel
        // event before consuming later SysEx/System Common bytes.
        if ((_midiExtend || (_modeThruActive && _midiThruMode == MIDI_THRU_UNUSED)) &&
            _eventRead != _eventWrite) break;
        #if IS_ESP32()
        // Leave bytes in the RX ring until the worker has space to forward them.
        if (_clockTaskActive) {
          const int nextByte = srcPeek();
          if (nextByte >= 0xF8) {
            if ((_midiExtend || (_modeThruActive && !_midiThru)) &&
                !txRealtimeHasSpace()) break;
          } else if ((_midiExtend || (_modeThruActive &&
                     _midiThruMode == MIDI_THRU_UNUSED)) &&
                     !txMessageHasSpace()) break;
        }
        #endif
        int b = srcRead();
        if (b < 0) break;
        #if IS_ESP32()
        if (_midiThru && !_midiExtend && !_clockTaskActive)
          MIDI16_UART.write((uint8_t)b);
        #else
        if (_midiThru && !_midiExtend) MIDI16_UART.write((uint8_t)b);
        #endif
        parseByte((uint8_t)b);
      }

      MidiEvent event;
      if (!eventPop(event)) return 0;
      if (!routeExtendedEvent(event)) continue;
      message[0] = event.status;
      message[1] = event.data1;
      message[2] = event.data2;
      _lastWireStatus = event.wireStatus;
      return (message[0] < 240)
        ? (uint8_t)(message[0] & 0xF0)
        : message[0];
    }
  }

  uint8_t getStatus()  { return message[0] - (message[0] & 0x0F); }
  uint8_t getChannel() { return message[0] & 0x0F; }
  uint8_t getData1()   { return message[1]; }
  uint8_t getData2()   { return message[2]; }

  /** Returns the last BPM computed by clockToBpm() without side effects.
   *  Use this to read BPM outside of the clock handler. */
  int16_t getBpm() { return _lastBPM; }

  // ── Clock timing ─────────────────────────────────────────────────────────

  /** Returns BPM derived from incoming 24-PPQN MIDI clock.
   *  With beginClockTask() active, uses timestamps captured at hardware
   *  read time for accuracy independent of loop() blocking.
   *  Without it, falls back to micros() at call time with a 3ms guard. */
  int16_t clockToBpm() {
    unsigned long ts;
    #if IS_ESP32()
    if (_clockTaskActive) {
      if (!tsPop(ts)) return _lastBPM;  // no new pulse captured yet
    } else {
      ts = micros();
      if (ts - _prevClockTime < 3000) return _lastBPM;
    }
    #else
    ts = micros();
    if (ts - _prevClockTime < 3000) return _lastBPM;
    #endif

    unsigned long delta = ts - _prevClockTime;
    if (delta < 3000) return _lastBPM;   // <3ms → drain-loop burst artefact, discard

    // Gap >1 second means clock was stopped. Zero the history so the next
    // pulse triggers a fresh-start pre-fill rather than a stale average.
    if (delta > 1000000UL) {
      for (int i = 0; i < 7; i++) _clockDeltas[i] = 0.0f;
      _prevClockTime = ts;
      return _lastBPM;
    }
    _prevClockTime = ts;

    // On fresh start (history is zeroed), pre-fill with the current delta so
    // the very first reading is accurate rather than 8x too high.
    if (_clockDeltas[0] == 0.0f)
      for (int i = 0; i < 7; i++) _clockDeltas[i] = (float)delta;

    // 8-sample rolling average: shift history, accumulate sum, compute BPM.
    // BPM = 2,500,000 * 8 / sum  →  20,000,000 / sum
    float sum = (float)delta;
    for (int i = 6; i >= 0; i--) {
      sum += _clockDeltas[i];
      if (i > 0) _clockDeltas[i] = _clockDeltas[i - 1];
      else       _clockDeltas[0] = (float)delta;
    }
    float newBpm = 20000000.0f / sum;
    if (fabsf(newBpm - (float)_lastBPM) > 0.75f)
      _lastBPM = (int16_t)round(newBpm);
    return _lastBPM;
  }

  /** Microseconds between MIDI clock pulses at the given BPM (24 PPQN). */
  int calcTempoDelta(float bpm) {
    return (bpm > 0) ? (int)(60.0f / bpm * 1000000 / 24.0f) : 20833;
  }

private:
  #if IS_ESP32()
  bool _uartStarted = false;

  // Call from setup()/loop() before starting a worker that owns UART I/O.
  // Failed initialization remains retryable on the next operation.
  bool ensureUartStarted() {
    if (!_uartStarted) {
      MIDI16_UART.begin(31250, SERIAL_8N1, recievePin, transmitPin);
      _uartStarted = (bool)MIDI16_UART;
    }
    return _uartStarted;
  }
  #endif
  struct MidiEvent {
    uint8_t status;
    uint8_t data1;
    uint8_t data2;
    uint8_t wireStatus;
  };

  int      recievePin;
  int      transmitPin;
  volatile bool _midiThru = false;
  volatile bool _modeThruActive = false;
  volatile uint8_t _midiThruMode = MIDI_THRU_OFF;
  uint8_t _lastWireStatus = 0;
  volatile bool _midiExtend = false;
  uint8_t _extendPoly = 8;
  uint8_t _extendChannel = 0xFF; // 0xFF means all MIDI channels.
  uint8_t _localActiveNotes = 0;
  // Positive entries count locally owned notes; negative entries count
  // notes owned by the thru destination. Same-pitch retriggers stay on the
  // original path so their note-offs cannot be misrouted.
  int8_t _noteRoute[16][128] = {};
  uint8_t *message        = nullptr;
  unsigned long _prevClockTime = 0;
  float    _clockDeltas[7]     = {};  // 8-sample window (current + 7 stored)
  int16_t  _lastBPM            = 0;

  // Persistent receive parser. MIDI running status remains valid until a
  // System Common status arrives; Real-Time messages never disturb it.
  uint8_t _runningStatus = 0;
  uint8_t _parseStatus = 0;
  uint8_t _parseData[2] = {};
  uint8_t _parseDataCount = 0;
  uint8_t _parseDataNeeded = 0;
  uint8_t _systemDataRemaining = 0;
  bool _insideSysEx = false;

  // Completed events are separated from byte parsing so read() can consume a
  // whole UART burst safely while still returning one public event at a time.
  enum { EVENT_QUEUE_SIZE = 64 };
  MidiEvent _eventQueue[EVENT_QUEUE_SIZE] = {};
  uint8_t _eventRead = 0;
  uint8_t _eventWrite = 0;

  bool eventQueueFull() const {
    return (uint8_t)((_eventWrite + 1) & (EVENT_QUEUE_SIZE - 1)) == _eventRead;
  }

  bool eventPop(MidiEvent &event) {
    if (_eventRead == _eventWrite) return false;
    event = _eventQueue[_eventRead];
    _eventRead = (uint8_t)((_eventRead + 1) & (EVENT_QUEUE_SIZE - 1));
    return true;
  }

  void eventPush(uint8_t status, uint8_t data1 = 0, uint8_t data2 = 0,
                 uint8_t wireStatus = 0) {
    // Collapse consecutive updates for the same controller, retaining the
    // existing MIDI16 sweep-coalescing optimization with running status too.
    if (!(_modeThruActive && _midiThruMode == MIDI_THRU_UNUSED) &&
        (status & 0xF0) == 0xB0 && _eventRead != _eventWrite) {
      uint8_t previous = (uint8_t)((_eventWrite - 1) & (EVENT_QUEUE_SIZE - 1));
      MidiEvent &last = _eventQueue[previous];
      if (last.status == status && last.data1 == data1) {
        last.data2 = data2;
        return;
      }
    }
    if (eventQueueFull()) return;
    _eventQueue[_eventWrite] = {status, data1, data2, wireStatus ? wireStatus : status};
    _eventWrite = (uint8_t)((_eventWrite + 1) & (EVENT_QUEUE_SIZE - 1));
  }

  static uint8_t eventLength(uint8_t status) {
    if (status >= 0xF8) return 1;
    uint8_t type = status & 0xF0;
    return (type == 0xC0 || type == 0xD0) ? 2 : 3;
  }

  bool routeExtendedEvent(const MidiEvent &event) {
    const uint8_t type = event.status & 0xF0;
    const bool noteOn = type == 0x90 && event.data2 > 0;
    const bool noteOff = type == 0x80 || (type == 0x90 && event.data2 == 0);
    const bool extending = _midiExtend;
    const bool byteThru = _midiThru && !extending;

    if (event.status >= 0xF8) {
      if (extending) sendRealtimeMessage(event.status);
      return true;
    }

    if (noteOn) {
      const uint8_t channel = event.status & 0x0F;
      int8_t &route = _noteRoute[channel][event.data1 & 0x7F];
      bool toLocal;
      if (route > 0) toLocal = true;
      else if (route < 0) toLocal = false;
      else toLocal = !extending ||
          ((_extendChannel == 0xFF || channel == _extendChannel) &&
           _localActiveNotes < _extendPoly);

      if (toLocal) {
        if (extending || route > 0) {
          if (route < 127) ++route;
          if (_localActiveNotes < 127) ++_localActiveNotes;
        }
        return true;
      }
      if (route > -127) --route;
      if (!byteThru)
        sendChannelMessage(event.status, event.data1, event.data2, 3);
      return false;
    }

    if (noteOff) {
      const uint8_t channel = event.status & 0x0F;
      int8_t &route = _noteRoute[channel][event.data1 & 0x7F];
      if (route > 0) {
        --route;
        if (_localActiveNotes > 0) --_localActiveNotes;
        return true;
      }
      if (route < 0) {
        ++route;
        if (!byteThru)
          sendChannelMessage(event.status, event.data1, event.data2, 3);
        return false;
      }
      if (!extending) return true;
      sendChannelMessage(event.status, event.data1, event.data2, 3);
      return false;
    }

    if (type == 0xB0 && (event.data1 == 120 || event.data1 == 123)) {
      const uint8_t channel = event.status & 0x0F;
      bool hasLocalNotes = false;
      bool hasThruNotes = false;
      for (uint8_t note = 0; note < 128; ++note) {
        int8_t &route = _noteRoute[channel][note];
        if (route > 0) {
          _localActiveNotes -= (uint8_t)route;
          hasLocalNotes = true;
        } else if (route < 0) {
          hasThruNotes = true;
        }
        route = 0;
      }
      if (!byteThru &&
          (hasThruNotes || (extending && !hasLocalNotes)))
        sendChannelMessage(event.status, event.data1, event.data2, 3);
      return extending ? hasLocalNotes : (hasLocalNotes || !hasThruNotes);
    }

    if (extending) {
      sendChannelMessage(event.status, event.data1, event.data2,
                         eventLength(event.status));
    }
    return true;
  }

  void beginChannelMessage(uint8_t status) {
    _runningStatus = status;
    _parseStatus = status;
    _parseDataCount = 0;
    uint8_t type = status & 0xF0;
    _parseDataNeeded = (type == 0xC0 || type == 0xD0) ? 1 : 2;
  }

  void parseByte(uint8_t value) {
    // MIDI Real-Time bytes may appear anywhere, including between a status and
    // its data. Report them without changing any parser or running-status state.
    if (value >= 0xF8) {
      if (_modeThruActive && !_midiThru && !_midiExtend)
        sendRealtimeMessage(value);
      eventPush(value);
      return;
    }

    // MIDI Extend passes System Common and SysEx bytes unchanged. Channel
    // messages are forwarded as complete events by routeExtendedEvent().
    const bool forwardSystem = _midiExtend ||
        (_modeThruActive && _midiThruMode == MIDI_THRU_UNUSED);
    if (forwardSystem && _insideSysEx && (value < 0x80 || value == 0xF7)) {
      sendChannelMessage(value, 0, 0, 1);
      if (value == 0xF7) {
        _insideSysEx = false;
        _systemDataRemaining = 0;
      }
      return;
    }

    if (value & 0x80) {
      if (value < 0xF0) {
        _insideSysEx = false;
        _systemDataRemaining = 0;
        beginChannelMessage(value);
        return;
      }

      // System Common cancels running status. MIDI16 does not expose these
      // message types, but consuming their known data lengths keeps subsequent
      // channel messages aligned.
      if (forwardSystem) sendChannelMessage(value, 0, 0, 1);
      _runningStatus = 0;
      _parseStatus = 0;
      _parseDataCount = 0;
      _parseDataNeeded = 0;
      if (value == 0xF0) {
        _insideSysEx = true;
        _systemDataRemaining = 0;
      } else if (value == 0xF7) {
        _insideSysEx = false;
        _systemDataRemaining = 0;
      } else {
        _insideSysEx = false;
        _systemDataRemaining = (value == 0xF2) ? 2 :
                               ((value == 0xF1 || value == 0xF3) ? 1 : 0);
      }
      return;
    }

    if (_insideSysEx) return;
    if (_systemDataRemaining > 0) {
      if (forwardSystem) sendChannelMessage(value, 0, 0, 1);
      --_systemDataRemaining;
      return;
    }

    if (_parseStatus == 0) {
      if (_runningStatus == 0) return;  // stray data byte
      beginChannelMessage(_runningStatus);
    }

    _parseData[_parseDataCount++] = value;
    if (_parseDataCount < _parseDataNeeded) return;

    uint8_t status = _parseStatus;
    uint8_t data1 = _parseData[0];
    uint8_t data2 = (_parseDataNeeded == 2) ? _parseData[1] : 0;
    if ((status & 0xF0) == 0x90 && data2 == 0)
      status = (uint8_t)(0x80 | (status & 0x0F));
    eventPush(status, data1, data2, _parseStatus);

    // Prepare for the next running-status message without requiring another
    // status byte. A new explicit status will simply replace this state.
    _parseStatus = _runningStatus;
    _parseDataCount = 0;
  }

  // ── Clock task internals (ESP32 only) ────────────────────────────────────

  #if IS_ESP32()
  // Two lock-free SPSC rings: clock task is sole writer, loop() is sole reader.
  // Both rings live on Core 1 so volatile write indices are sufficient —
  // no cross-core memory barrier needed.
  enum { RX_SIZE = 64, TS_SIZE = 32 };

  // RX ring: every incoming byte forwarded here from the clock task
  uint8_t      _rxBuf[RX_SIZE]  = {};
  volatile int _rxW              = 0;
  int          _rxR              = 0;

  // Timestamp ring: one entry per 0xF8 byte, captured at read time
  volatile unsigned long _tsBuf[TS_SIZE] = {};
  volatile int _tsW                       = 0;
  int          _tsR                       = 0;

  volatile bool          _clockTaskActive  = false;
  TaskHandle_t           _clockTaskHandle  = NULL;
  volatile unsigned long _sendIntervalUs   = 0;   // 0 = send disabled
  volatile unsigned long _nextSendTime     = 0;

  // Outgoing queues are SPSC rings: sketch/control code is the producer and
  // the MIDI clock task is the sole UART consumer. Complete channel messages
  // are kept together, while MIDI Real-Time bytes have a separate priority
  // queue and may legally be transmitted between channel messages.
  struct TxMessage {
    uint8_t data[3];
    uint8_t length;
  };
  enum { TX_MESSAGE_SIZE = 64, TX_REALTIME_SIZE = 16 };
  TxMessage _txMessages[TX_MESSAGE_SIZE] = {};
  uint8_t _txRealtime[TX_REALTIME_SIZE] = {};
  std::atomic<uint8_t> _txMessageW{0};
  std::atomic<uint8_t> _txMessageR{0};
  std::atomic<uint8_t> _txRealtimeW{0};
  std::atomic<uint8_t> _txRealtimeR{0};
  std::atomic<uint32_t> _txDroppedMessages{0};
  std::atomic<uint32_t> _txDroppedRealtime{0};
  std::atomic<uint32_t> _txBackpressure{0};

  bool txMessageHasSpace() const {
    return ((_txMessageW.load(std::memory_order_relaxed) + 1) & (TX_MESSAGE_SIZE - 1)) !=
           _txMessageR.load(std::memory_order_acquire);
  }
  bool txRealtimeHasSpace() const {
    return ((_txRealtimeW.load(std::memory_order_relaxed) + 1) & (TX_REALTIME_SIZE - 1)) !=
           _txRealtimeR.load(std::memory_order_acquire);
  }

  bool txMessagePush(uint8_t status, uint8_t data1, uint8_t data2,
                     uint8_t length) {
    uint8_t w = _txMessageW.load(std::memory_order_relaxed);
    uint8_t next = (uint8_t)((w + 1) & (TX_MESSAGE_SIZE - 1));
    if (next == _txMessageR.load(std::memory_order_acquire)) {
      _txDroppedMessages.fetch_add(1, std::memory_order_relaxed);
      return false;
    }
    _txMessages[w].data[0] = status;
    _txMessages[w].data[1] = data1;
    _txMessages[w].data[2] = data2;
    _txMessages[w].length = length;
    _txMessageW.store(next, std::memory_order_release);
    return true;
  }

  bool txRealtimePush(uint8_t value) {
    uint8_t w = _txRealtimeW.load(std::memory_order_relaxed);
    uint8_t next = (uint8_t)((w + 1) & (TX_REALTIME_SIZE - 1));
    if (next == _txRealtimeR.load(std::memory_order_acquire)) {
      _txDroppedRealtime.fetch_add(1, std::memory_order_relaxed);
      return false;
    }
    _txRealtime[w] = value;
    _txRealtimeW.store(next, std::memory_order_release);
    return true;
  }

  bool txPending() const {
    return _txRealtimeR.load(std::memory_order_relaxed) !=
               _txRealtimeW.load(std::memory_order_acquire) ||
           _txMessageR.load(std::memory_order_relaxed) !=
               _txMessageW.load(std::memory_order_acquire);
  }

  // Send all available Real-Time bytes first, then at most one ordinary
  // channel message. Limiting ordinary work prevents the UART FIFO from being
  // filled with notes immediately before a clock deadline.
  void serviceQueuedTx() {
    uint8_t rtBudget = 4;
    while (rtBudget-- > 0) {
      uint8_t r = _txRealtimeR.load(std::memory_order_relaxed);
      if (r == _txRealtimeW.load(std::memory_order_acquire)) break;
      if (Serial2.availableForWrite() < 1) {
        _txBackpressure.fetch_add(1, std::memory_order_relaxed);
        return;
      }
      Serial2.write(_txRealtime[r]);
      _txRealtimeR.store((uint8_t)((r + 1) & (TX_REALTIME_SIZE - 1)),
                         std::memory_order_release);
    }

    // Drain up to four single-byte System Common/SysEx entries per pass so
    // their sustained throughput can match the incoming 31250-baud stream.
    // Ordinary complete channel messages retain the one-message budget.
    for (uint8_t budget = 0; budget < 4; ++budget) {
      uint8_t r = _txMessageR.load(std::memory_order_relaxed);
      if (r == _txMessageW.load(std::memory_order_acquire)) return;
      TxMessage &message = _txMessages[r];
      if (Serial2.availableForWrite() < message.length) {
        _txBackpressure.fetch_add(1, std::memory_order_relaxed);
        return;
      }
      const bool singleByte = message.length == 1;
      Serial2.write(message.data, message.length);
      _txMessageR.store((uint8_t)((r + 1) & (TX_MESSAGE_SIZE - 1)),
                        std::memory_order_release);
      if (!singleByte) break;
    }
  }

  void drainQueuedTxDirect() {
    uint8_t r;
    while ((r = _txRealtimeR.load(std::memory_order_relaxed)) !=
           _txRealtimeW.load(std::memory_order_acquire)) {
      Serial2.write(_txRealtime[r]);
      _txRealtimeR.store((uint8_t)((r + 1) & (TX_REALTIME_SIZE - 1)),
                         std::memory_order_release);
    }
    while ((r = _txMessageR.load(std::memory_order_relaxed)) !=
           _txMessageW.load(std::memory_order_acquire)) {
      TxMessage &queued = _txMessages[r];
      Serial2.write(queued.data, queued.length);
      _txMessageR.store((uint8_t)((r + 1) & (TX_MESSAGE_SIZE - 1)),
                        std::memory_order_release);
    }
  }

  // RX ring helpers
  void rxPush(uint8_t b) {
    int n = (_rxW + 1) % RX_SIZE;
    if (n != _rxR) { _rxBuf[_rxW] = b; _rxW = n; }  // drop silently on overflow
  }
  int  rxPop()   { if (_rxR == _rxW) return -1; uint8_t b = _rxBuf[_rxR]; _rxR = (_rxR + 1) % RX_SIZE; return b; }
  bool rxAvail() { return _rxR != _rxW; }
  int  rxCount() { return (_rxW - _rxR + RX_SIZE) % RX_SIZE; }
  int  rxPeek()  { return rxAvail() ? _rxBuf[_rxR] : -1; }

  // Timestamp ring helpers
  void tsPush(unsigned long ts) { _tsBuf[_tsW] = ts; _tsW = (_tsW + 1) % TS_SIZE; }
  bool tsPop(unsigned long &ts) {
    if (_tsR == (int)_tsW) return false;
    ts = _tsBuf[_tsR]; _tsR = (_tsR + 1) % TS_SIZE; return true;
  }

  // The worker owns UART input and byte-thru in all-data mode.
  void receiveClockTaskByte(uint8_t b) {
    if (b == 0xF8) tsPush(micros());
    if (_midiThru && !_midiExtend) Serial2.write(b);
    rxPush(b);
  }

  // Clock task: sole owner of Serial2 reads when active.
  // Timestamps 0xF8 immediately, then forwards all bytes to the RX ring.
  // tsPush before rxPush ensures the timestamp is always available by the
  // time read() returns 0xF8 and the sketch calls clockToBpm().
  static void _clockTaskFn(void *p) {
    MIDI16 *self = (MIDI16 *)p;
    while (true) {
      unsigned long now = micros();

      // Outgoing clock send — checked every tick for low jitter
      if (self->_sendIntervalUs > 0 && (long)(now - self->_nextSendTime) >= 0) {
        Serial2.write(0xF8);
        self->_nextSendTime += self->_sendIntervalUs;  // advance by fixed interval, no drift
      }

      // Explicit Clock/Start/Continue/Stop messages take precedence over the
      // ordinary-message queue. Generated clock above remains deadline-first.
      self->serviceQueuedTx();

      // Incoming: drain Serial2 into RX ring, timestamp clock bytes immediately
      while (Serial2.available()) {
        uint8_t b = (uint8_t)Serial2.read();
        self->receiveClockTaskByte(b);
      }

      // Adaptive sleep: when sending clock, sleep until 1ms before the next
      // send deadline, then busy-wait the final millisecond for ~50µs accuracy.
      // Without clock send, yield one tick to avoid starving other tasks.
      if (self->txPending()) {
        // Keep queued-note latency bounded and let the UART drain, without
        // monopolising this core when audio or system work is pending.
        vTaskDelay(1);
      } else if (self->_sendIntervalUs > 0) {
        long usToNext = (long)(self->_nextSendTime - micros());
        if (usToNext > 1000)
          vTaskDelay(pdMS_TO_TICKS((usToNext - 1000) / 1000));
        // else: busy-wait the final ≤1ms — tight loop, exits at top of while(true)
      } else {
        vTaskDelay(1);
      }
    }
  }
  #endif  // IS_ESP32()

  // ── Serial source abstraction ─────────────────────────────────────────────
  // Uniform interface over Serial2 (no clock task) or RX ring (clock task active).

  bool srcAvail() {
    #if IS_ESP32()
    if (_clockTaskActive) return rxAvail();
    #endif
    return MIDI16_UART.available() > 0;
  }

  int srcRead() {
    #if IS_ESP32()
    if (_clockTaskActive) return rxPop();
    #endif
    return MIDI16_UART.read();
  }

  int srcPeek() {
    #if IS_ESP32()
    if (_clockTaskActive) return rxPeek();
    #endif
    return MIDI16_UART.peek();
  }

  int srcCount() {
    #if IS_ESP32()
    if (_clockTaskActive) return rxCount();
    #endif
    return MIDI16_UART.available();
  }

  void sendChannelMessage(uint8_t status, uint8_t data1, uint8_t data2,
                          uint8_t length) {
    #if IS_ESP32()
    if (!ensureUartStarted()) return;
    if (_clockTaskActive) {
      txMessagePush(status, data1, data2, length);
      return;
    }
    #endif
    MIDI16_UART.write(status);
    if (length > 1) MIDI16_UART.write(data1);
    if (length > 2) MIDI16_UART.write(data2);
  }

  void sendRealtimeMessage(uint8_t value) {
    #if IS_ESP32()
    if (!ensureUartStarted()) return;
    if (_clockTaskActive) {
      txRealtimePush(value);
      return;
    }
    #endif
    MIDI16_UART.write(value);
  }

  void writeByte(uint8_t v) { MIDI16_UART.write(v); }

};

#undef MIDI16_UART

#endif /* MIDI16_H_ */
