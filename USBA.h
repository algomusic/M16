/*
 * USBA.h 
 *
 * Stereo USB Audio device input and output for M16.
 * Computer playback is input; computer recording is output.
 * Configure in setup before audioStart. Use one audio owner for next/write.
 * USB transport remains owned by the board core.
 *  
 * by Andrew R. Brown 2026.
 * 
 * This file is part of the M16 audio library.
 *
 * M16 is licensed under a Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International License.
 */
 
#ifndef M16_USBA_H_
#define M16_USBA_H_

#include "M16.h"
#include <atomic>
#include <new>

#if defined(ARDUINO_ARCH_ESP32)
#include "USB.h"
#if ESP_ARDUINO_VERSION_MAJOR >= 4 && SOC_USB_OTG_SUPPORTED
#include "USBAudioCard.h"
#if SOC_USB_OTG_SUPPORTED && CONFIG_TINYUSB_AUDIO_ENABLED && !ARDUINO_USB_MODE
#define M16_USBA_ESP 1
#include "tusb.h"
#endif
#endif
#endif
#ifndef M16_USBA_ESP
#define M16_USBA_ESP 0
#endif
#if defined(__IMXRT1062__) && defined(AUDIO_INTERFACE)
#define M16_USBA_TEENSY 1
#else
#define M16_USBA_TEENSY 0
#endif

#if defined(ARDUINO_ARCH_RP2040) && defined(USE_TINYUSB)
#include <Adafruit_TinyUSB.h>
#if CFG_TUD_AUDIO
#define M16_USBA_PICO 1
#endif
#endif
#ifndef M16_USBA_PICO
#define M16_USBA_PICO 0
#endif

class USBA {
public:
    enum Error { OK, UNSUPPORTED, USB_CONFIGURATION, SAMPLE_RATE_ERROR, MEMORY_ERROR, ALREADY_STARTED };
    USBA() = default;
    USBA(const USBA&) = delete;
    USBA& operator=(const USBA&) = delete;

    /** Configuration belongs in setup, before begin and audioStart. */
    void setInput(bool enabled) { if (!started) inputEnabled = enabled; }
    void setOutput(bool enabled) { if (!started) outputEnabled = enabled; }
    void setOutputFollow(bool enabled) { if (!started) follow = enabled; }
    Error getError() const { return error; }
    uint32_t getInputOverruns() const { return input.overruns.load(std::memory_order_relaxed); }
    uint32_t getInputUnderruns() const { return input.underruns.load(std::memory_order_relaxed); }
    uint32_t getOutputUnderruns() const { return output.underruns.load(std::memory_order_relaxed); }
    uint32_t getOutputOverruns() const { return output.overruns.load(std::memory_order_relaxed); }

    /** Enumerate at the configured M16 sample rate, keeping I2S as the DSP clock.
     * ESP32 requires core 4.0 USB-OTG mode. Teensy requires a USB Audio type.
     * Unsupported configurations return false instead of creating silent dummy USB.
     */
    bool begin();
    /** Arduino-Pico USB transport service. Call frequently from loop (about 1 ms).
     * ESP32 has its own task; Teensy uses AudioStream. On those targets this is a no-op.
     */
    void update();
    bool connected() const;
    bool inputActive() const;
    bool outputActive() const;

    /** One stereo frame from the computer. Never blocks. Missing audio fades out.
     * False means silence/recovery, both references are always assigned.
     */
    bool next(int32_t& left, int32_t& right) {
        if (!started || !inputEnabled) { left = right = 0; return false; }
        return readFrame(input, inputActive(), left, right);
    }

    /** Send a frame to the computer. Call once per final frame from one owner.
     * With a separate effects worker, put this in the post-process callback.
     * Follow mode captures that final output automatically and rejects manual write.
     */
    bool write(int32_t left, int32_t right) {
        return !follow && queueOutput(left, right);
    }

private:
#if M16_USBA_PICO
    friend bool tud_audio_set_itf_cb(uint8_t, tusb_control_request_t const*);
    friend bool tud_audio_set_itf_close_ep_cb(uint8_t, tusb_control_request_t const*);
    std::atomic<bool> receiving{false}, sending{false};
    uint8_t firstInterface = 0;
    class Interface : public Adafruit_USBD_Interface {
    public:
        uint16_t getInterfaceDescriptor(uint8_t, uint8_t* buffer, uint16_t size) override {
            constexpr uint16_t length = 173;
            if (!buffer) return length;
            if (size < length) return 0;
            const uint8_t n = TinyUSBDevice.allocInterface(3);
            owner()->firstInterface = n;
            const uint8_t out = TinyUSBDevice.allocEndpoint(TUSB_DIR_OUT);
            const uint8_t in = TinyUSBDevice.allocEndpoint(TUSB_DIR_IN);
            const uint8_t descriptor[] = {
                // Group the duplex interfaces for composite-device hosts, including Windows.
                8, TUSB_DESC_INTERFACE_ASSOCIATION, n, 3, TUSB_CLASS_AUDIO, 0, AUDIO_INT_PROTOCOL_CODE_V1, 0,
                TUD_AUDIO10_DESC_STD_AC(n, 0, 0),
                TUD_AUDIO10_DESC_CS_AC(0x0100, 2 * (TUD_AUDIO10_DESC_INPUT_TERM_LEN + TUD_AUDIO10_DESC_OUTPUT_TERM_LEN), (uint8_t)(n+1), (uint8_t)(n+2)),
                TUD_AUDIO10_DESC_INPUT_TERM(1, AUDIO_TERM_TYPE_USB_STREAMING, 0, 2, 3, 0, 0),
                TUD_AUDIO10_DESC_OUTPUT_TERM(2, AUDIO_TERM_TYPE_OUT_GENERIC_SPEAKER, 0, 1, 0),
                TUD_AUDIO10_DESC_INPUT_TERM(3, AUDIO_TERM_TYPE_IN_GENERIC_MIC, 0, 2, 3, 0, 0),
                TUD_AUDIO10_DESC_OUTPUT_TERM(4, AUDIO_TERM_TYPE_USB_STREAMING, 0, 3, 0),
                TUD_AUDIO10_DESC_STD_AS_INT((uint8_t)(n+1), 0, 0, 0),
                TUD_AUDIO10_DESC_STD_AS_INT((uint8_t)(n+1), 1, 1, 0),
                TUD_AUDIO10_DESC_CS_AS_INT(1, 1, AUDIO10_DATA_FORMAT_TYPE_I_PCM),
                TUD_AUDIO10_DESC_TYPE_I_FORMAT(2, 2, 16, 48000),
                TUD_AUDIO10_DESC_STD_AS_ISO_EP(out, (uint8_t)TUSB_XFER_ISOCHRONOUS | (uint8_t)TUSB_ISO_EP_ATT_ADAPTIVE, 196, 1, 0),
                TUD_AUDIO10_DESC_CS_AS_ISO_EP(0, 0, 0),
                TUD_AUDIO10_DESC_STD_AS_INT((uint8_t)(n+2), 0, 0, 0),
                TUD_AUDIO10_DESC_STD_AS_INT((uint8_t)(n+2), 1, 1, 0),
                TUD_AUDIO10_DESC_CS_AS_INT(4, 1, AUDIO10_DATA_FORMAT_TYPE_I_PCM),
                TUD_AUDIO10_DESC_TYPE_I_FORMAT(2, 2, 16, 48000),
                TUD_AUDIO10_DESC_STD_AS_ISO_EP((uint8_t)(in | 0x80), (uint8_t)TUSB_XFER_ISOCHRONOUS | (uint8_t)TUSB_ISO_EP_ATT_SYNCHRONOUS, 196, 1, 0),
                TUD_AUDIO10_DESC_CS_AS_ISO_EP(0, 0, 0)
            };
            static_assert(sizeof(descriptor) == length, "Stereo USB descriptor size");
            memcpy(buffer, descriptor, length);
            return length;
        }
    };
    uint32_t usbTime = 0;
    int16_t usbPacket[96] = {};
    uint16_t usbBytes = 0, usbOffset = 0;
#endif
#ifndef M16_USBA_BUFFER_FRAMES
    #if M16_USBA_ESP
        #define M16_USBA_BUFFER_FRAMES 2048
    #else
        #define M16_USBA_BUFFER_FRAMES 512
    #endif
#endif
    static constexpr uint32_t capacity = M16_USBA_BUFFER_FRAMES;
    static_assert(capacity >= 512 && (capacity & (capacity - 1)) == 0, "USBA buffer must be a power of two, at least 512 frames");
    static constexpr uint32_t primeFrames = 256;
    struct Frame { int16_t left, right; };
    struct Stream {
        Frame frames[capacity];
        std::atomic<uint32_t> written{0}, read{0}, overruns{0}, underruns{0};
        float phase = 0, rate = 1;
        int32_t lastLeft = 0, lastRight = 0;
        uint16_t fade = 0;
        bool primed = false, missing = false;
    };
    Stream input, output;
    bool inputEnabled = true, outputEnabled = true, follow = false, started = false;
    Error error = OK;
    static USBA*& owner() { static USBA* instance = nullptr; return instance; }
    static int16_t bounded(int32_t x) { return x > 32767 ? 32767 : x < -32768 ? -32768 : x; }
    static uint32_t readCapture(Stream& s, int16_t* packet, uint32_t limit) {
        const uint32_t r = s.read.load(std::memory_order_relaxed);
        const uint32_t w = s.written.load(std::memory_order_acquire);
        const uint32_t frames = min(limit, w - r);
        for (uint32_t i = 0; i < frames; ++i) {
            const Frame sample = s.frames[(r + i) & (capacity - 1)];
            packet[i*2] = sample.left; packet[i*2+1] = sample.right;
        }
        s.read.store(r + frames, std::memory_order_release);
        return frames;
    }
    static bool push(Stream& s, int32_t left, int32_t right) {
        const uint32_t w = s.written.load(std::memory_order_relaxed);
        if (w - s.read.load(std::memory_order_acquire) >= capacity) {
            s.overruns.fetch_add(1, std::memory_order_relaxed); return false;
        }
        s.frames[w & (capacity - 1)] = {bounded(left), bounded(right)};
        s.written.store(w + 1, std::memory_order_release);
        return true;
    }
    // Stereo linear interpolation compensates independent USB/I2S clocks.
    // Consumer alone owns phase/read/fades. Producer never resets the consumer.
    static bool readFrame(Stream& s, bool active, int32_t& left, int32_t& right) {
        uint32_t r = s.read.load(std::memory_order_relaxed);
        const uint32_t w = s.written.load(std::memory_order_acquire);
        const uint32_t count = w - r;
        if (!active) {
            s.read.store(w, std::memory_order_release);
            s.primed = false; s.phase = 0; s.fade = 0;
        } else if (!s.primed && count >= primeFrames) {
            s.primed = true; s.phase = 0; s.fade = 0; s.rate = 1; s.missing = false;
        }
        if (!active || !s.primed || count < 3) {
            if (active && s.primed && !s.missing) s.underruns.fetch_add(1, std::memory_order_relaxed);
            s.missing = active; s.primed = false;
            s.lastLeft -= s.lastLeft / 32 + (s.lastLeft > 0 ? 1 : s.lastLeft < 0 ? -1 : 0);
            s.lastRight -= s.lastRight / 32 + (s.lastRight > 0 ? 1 : s.lastRight < 0 ? -1 : 0);
            left = s.lastLeft; right = s.lastRight; return false;
        }
        const Frame a = s.frames[r & (capacity - 1)], b = s.frames[(r + 1) & (capacity - 1)];
        // A slow occupancy servo absorbs oscillator drift and USB packet batching.
        const int errorFrames = max(-256, min(256, (int)count - (int)primeFrames));
        const float target = 1.0f + errorFrames * (0.002f / 256);
        s.rate += (target - s.rate) * (1.0f / 4096);
        left = a.left + (int32_t)((b.left - a.left) * s.phase);
        right = a.right + (int32_t)((b.right - a.right) * s.phase);
        s.phase += s.rate;
        const uint32_t advance = (uint32_t)s.phase;
        s.phase -= advance;
        s.read.store(r + advance, std::memory_order_release);
        if (s.fade < 128) {
            ++s.fade;
            left = (left * s.fade + s.lastLeft * (128 - s.fade)) / 128;
            right = (right * s.fade + s.lastRight * (128 - s.fade)) / 128;
        }
        s.lastLeft = left; s.lastRight = right; return true;
    }
    bool queueOutput(int32_t left, int32_t right) {
        return started && outputEnabled && outputActive() && push(output, left, right);
    }
    static void observe(int32_t left, int32_t right) {
        if (owner()) owner()->queueOutput(left, right);
    }
#if M16_USBA_ESP
    USBAudioCard* card = nullptr;
    std::atomic<bool> link{false}, receiving{false}, sending{false};
    static void receive(void* data, uint16_t bytes) {
        USBA* u = owner();
        if (!u || !u->inputActive()) return;
        u->card->applyVolume(data, bytes);
        const uint8_t* b = static_cast<const uint8_t*>(data);
        for (uint16_t i = 0; i + 3 < bytes; i += 4)
            push(u->input, (int16_t)(b[i] | (b[i+1] << 8)), (int16_t)(b[i+2] | (b[i+3] << 8)));
    }
    static void event(void*, esp_event_base_t base, int32_t id, void* data) {
        USBA* u = owner(); if (!u) return;
        if (base == ARDUINO_USB_EVENTS) {
            if (id == ARDUINO_USB_STARTED_EVENT || id == ARDUINO_USB_RESUME_EVENT) u->link.store(true);
            if (id == ARDUINO_USB_SUSPEND_EVENT) u->link.store(false);
            if (id == ARDUINO_USB_STOPPED_EVENT) {
                u->link.store(false); u->receiving.store(false); u->sending.store(false);
            }
        } else if (id == ARDUINO_USB_AUDIO_CARD_INTERFACE_ENABLE_EVENT) {
            auto* e = static_cast<arduino_usb_audio_card_event_data_t*>(data);
            if (e->interface_enable.interface == UAC_INTERFACE_SPK) u->receiving.store(e->interface_enable.enable);
            else u->sending.store(e->interface_enable.enable);
        }
    }
    static void worker(void* context) {
        USBA& u = *static_cast<USBA*>(context);
        int16_t packet[96];
        uint16_t bytes = 0, offset = 0;
        bool starved = false;
        for (;;) {
            if (!u.outputActive()) {
                // Consumer alone discards stale capture data when recording stops.
                u.output.read.store(u.output.written.load(std::memory_order_acquire), std::memory_order_release);
                bytes = offset = 0; starved = false;
                u.output.primed = false;
            } else {
                for (int refill = 0; refill < 8 && u.outputActive(); ++refill) {
                    tu_fifo_t* fifo = tud_audio_get_ep_in_ff();
                    if (!fifo) break;
                    const bool empty = tu_fifo_count(fifo) == 0 && u.output.primed;
                    if (empty && !starved) u.output.underruns.fetch_add(1, std::memory_order_relaxed);
                    starved = empty;
                    if (offset == bytes) {
                        const uint32_t r = u.output.read.load(std::memory_order_relaxed);
                        const uint32_t w = u.output.written.load(std::memory_order_acquire);
                        if (!u.output.primed) {
                            // The core allocates for stereo 32-bit/96 kHz. Its default
                            // half-FIFO threshold is too large for a 48 kHz/16-bit source.
                            // Use a two-ms target and prefill three ms before starting.
                            tud_audio_set_ep_in_fifo_threshold(48 * sizeof(Frame) * 2);
                            if (w - r < 48 * 3) break;
                        }
                        const uint32_t frames = min(uint32_t{48}, w - r);
                        if (!frames || tu_fifo_remaining(fifo) < frames * sizeof(Frame)) break;
                        // The native TinyUSB capture FIFO already regulates packet
                        // sizes against the I2S production clock. Preserve every sample.
                        readCapture(u.output, packet, frames);
                        u.output.primed = true;
                        bytes = frames * sizeof(Frame); offset = 0;
                    }
                    const uint16_t accepted = u.card->write(reinterpret_cast<uint8_t*>(packet) + offset, bytes - offset);
                    offset += accepted;
                    if (!accepted || offset < bytes) break;
                }
            }
            vTaskDelay(1);
        }
    }
#endif
#if M16_USBA_TEENSY
    class Bridge : public AudioStream {
    public:
        Bridge() : AudioStream(2, queue) {}
        void update() override {
            USBA* u = owner(); if (!u) return;
            audio_block_t* l = receiveReadOnly(0), *r = receiveReadOnly(1);
            if (u->inputEnabled && u->inputActive())
                for (int i = 0; i < AUDIO_BLOCK_SAMPLES; ++i)
                    push(u->input, l ? l->data[i] : 0, r ? r->data[i] : 0);
            if (l) release(l); if (r) release(r);
            if (u->outputEnabled) {
                l = allocate(); r = allocate();
                if (l && r) {
                    for (int i = 0; i < AUDIO_BLOCK_SAMPLES; ++i) {
                        int32_t left, right; readFrame(u->output, u->outputActive(), left, right);
                        l->data[i] = bounded(left); r->data[i] = bounded(right);
                    }
                    transmit(l, 0); transmit(r, 1);
                }
                if (l) release(l); if (r) release(r);
            }
        }
    private:
        audio_block_t* queue[2];
    };
#endif
};

inline bool USBA::begin() {
    if (started || owner()) { error = ALREADY_STARTED; return false; }
    if ((!inputEnabled && !outputEnabled) || (follow && !outputEnabled)) { error = USB_CONFIGURATION; return false; }
#if M16_USBA_ESP
    if (SAMPLE_RATE != 48000) { error = SAMPLE_RATE_ERROR; return false; }
    if (ARDUINO_USB_CDC_ON_BOOT) { error = USB_CONFIGURATION; return false; }
    owner() = this;
    card = new (std::nothrow) USBAudioCard(48000, UAC_BPS_16,
        inputEnabled ? UAC_SPK_STEREO : UAC_SPK_NONE,
        outputEnabled ? UAC_MIC_STEREO : UAC_MIC_NONE);
    if (!card) { owner() = nullptr; error = MEMORY_ERROR; return false; }
    card->onData(receive); card->onEvent(event); USB.onEvent(event);
    if (!card->begin()) { error = MEMORY_ERROR; return false; }
    if (!USB.begin()) { error = USB_CONFIGURATION; return false; }
    started = true;
    if (outputEnabled && xTaskCreate(worker, "M16 USB audio", 3072, this, 6, nullptr) != pdPASS) {
        started = false; error = MEMORY_ERROR; return false;
    }
    if (follow) _m16AudioOutputObserver = observe;
#elif M16_USBA_PICO
    if (SAMPLE_RATE != 48000) { error = SAMPLE_RATE_ERROR; return false; }
    owner() = this;
    static Interface interface;
    TinyUSBDevice.detach();
    if (!TinyUSBDevice.addInterface(interface)) { owner() = nullptr; error = USB_CONFIGURATION; return false; }
    started = true;
    if (follow) _m16AudioOutputObserver = observe;
    TinyUSBDevice.attach();
#elif M16_USBA_TEENSY
    if (SAMPLE_RATE != 44100) { error = SAMPLE_RATE_ERROR; return false; }
    owner() = this;
    // Construct after M16's I2S objects, so its renderer retains clock ownership.
    static AudioInputUSB source;
    static Bridge bridge;
    static AudioOutputUSB sink;
    static AudioConnection inL(source, 0, bridge, 0), inR(source, 1, bridge, 1);
    static AudioConnection outL(bridge, 0, sink, 0), outR(bridge, 1, sink, 1);
    started = true;
    if (follow) _m16AudioOutputObserver = observe;
#else
    #if defined(ARDUINO_ARCH_ESP32) && !SOC_USB_OTG_SUPPORTED
    error = UNSUPPORTED;
    #elif defined(ARDUINO_ARCH_RP2040) || defined(__IMXRT1062__) || defined(ARDUINO_ARCH_ESP32)
    error = USB_CONFIGURATION;
    #else
    error = UNSUPPORTED;
    #endif
    return false;
#endif
    error = OK; return true;
}
inline bool USBA::connected() const {
#if M16_USBA_ESP
    return started && link.load(std::memory_order_relaxed);
#elif M16_USBA_PICO
    return started && TinyUSBDevice.mounted();
#elif M16_USBA_TEENSY
    return started && usb_configuration;
#else
    return false;
#endif
}
inline bool USBA::inputActive() const {
#if M16_USBA_ESP
    return inputEnabled && connected() && receiving.load(std::memory_order_relaxed);
#elif M16_USBA_PICO
    return inputEnabled && connected() && receiving.load(std::memory_order_relaxed);
#elif M16_USBA_TEENSY
    return inputEnabled && connected() && usb_audio_receive_setting;
#else
    return false;
#endif
}
inline bool USBA::outputActive() const {
#if M16_USBA_ESP
    return outputEnabled && connected() && sending.load(std::memory_order_relaxed);
#elif M16_USBA_PICO
    return outputEnabled && connected() && sending.load(std::memory_order_relaxed);
#elif M16_USBA_TEENSY
    return outputEnabled && connected() && usb_audio_transmit_setting;
#else
    return false;
#endif
}
inline void USBA::update() {
#if M16_USBA_PICO
    if (!started) return;
    if (!connected()) { receiving.store(false); sending.store(false); }
    uint8_t data[196];
    const uint16_t bytes = tud_audio_read(data, sizeof(data));
    if (inputActive())
        for (uint16_t i = 0; i + 3 < bytes; i += 4)
            push(input, (int16_t)(data[i] | (data[i+1]<<8)), (int16_t)(data[i+2] | (data[i+3]<<8)));
    if (!outputActive()) {
        int32_t l, r; readFrame(output, false, l, r);
        usbBytes = usbOffset = 0; usbTime = micros(); return;
    }
    if (usbOffset == usbBytes) {
        if ((uint32_t)(micros() - usbTime) < 1000) return;
        usbTime += 1000;
        if ((uint32_t)(micros() - usbTime) > 2000) usbTime = micros();
        for (int i = 0; i < 48; ++i) {
            int32_t l, r; readFrame(output, true, l, r);
            usbPacket[i*2] = bounded(l); usbPacket[i*2+1] = bounded(r);
        }
        usbBytes = sizeof(usbPacket); usbOffset = 0;
    }
    usbOffset += tud_audio_write(reinterpret_cast<uint8_t*>(usbPacket) + usbOffset, usbBytes - usbOffset);
#endif
}

#if M16_USBA_PICO
// TinyUSB owns protocol handling; callbacks only publish stream state.
extern "C" bool tud_audio_set_itf_cb(uint8_t, tusb_control_request_t const* request) {
    USBA* u = USBA::owner(); if (!u) return false;
    const int itf = tu_le16toh(request->wIndex) - u->firstInterface;
    const bool active = tu_le16toh(request->wValue) != 0;
    if (itf == 1) u->receiving.store(active);
    if (itf == 2) u->sending.store(active);
    return true;
}
extern "C" bool tud_audio_set_itf_close_ep_cb(uint8_t port, tusb_control_request_t const* request) {
    return tud_audio_set_itf_cb(port, request);
}
#endif

#endif /* USBA_H_ */
