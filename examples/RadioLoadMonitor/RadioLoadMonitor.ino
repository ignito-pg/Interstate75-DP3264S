// SPDX-License-Identifier: GPL-3.0-only
#include <BluetoothHCI.h>
#include <Interstate75DP3264S.h>
#include <WiFi.h>

#include <atomic>

Interstate75DP3264S panel;
BluetoothHCI bluetooth;

enum class RadioPhase : uint8_t {
    WiFi,
    Ble,
};

struct Metrics {
    uint32_t sequence;
    uint32_t scanMs;
    uint32_t workKops;
    uint32_t freeHeapKb;
    uint32_t panelLastRowIrqs;
    uint32_t panelMinimumRowIrqs;
    uint32_t panelUploadUs;
    uint32_t panelMuxWraps;
    uint32_t panelRowCorrections;
    int16_t wifiRssi;
    int16_t bleRssi;
    uint8_t wifiDevices;
    uint8_t bleDevices;
    uint8_t panelVsyncCycle;
    RadioPhase phase;
    bool scanning;
};

class MetricsMailbox {
public:
    bool push(const Metrics &metrics)
    {
        const uint32_t head = head_.load(std::memory_order_relaxed);
        if (head - tail_.load(std::memory_order_acquire) >= Slots) return false;
        slots_[head % Slots] = metrics;
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    bool popNewest(Metrics &metrics)
    {
        uint32_t tail = tail_.load(std::memory_order_relaxed);
        const uint32_t head = head_.load(std::memory_order_acquire);
        if (tail == head) return false;
        while (tail != head) metrics = slots_[tail++ % Slots];
        tail_.store(tail, std::memory_order_release);
        return true;
    }

private:
    static constexpr uint32_t Slots = 8;
    Metrics slots_[Slots] = {};
    std::atomic<uint32_t> head_{0};
    std::atomic<uint32_t> tail_{0};
};

MetricsMailbox displayMailbox;
MetricsMailbox serialMailbox;
uint32_t workState = 0x6d2b79f5;
uint32_t workIterations = 0;
uint32_t workWindowMs = 0;
uint8_t lastWifiDevices = 0;
uint8_t lastBleDevices = 0;
int16_t lastWifiRssi = -127;
int16_t lastBleRssi = -127;

// Deliberately flash-resident. This exercises the shared XIP path while the
// panel interrupt and upload functions execute from SRAM on core 1.
__attribute__((noinline)) uint32_t mixWork(uint32_t value)
{
    value ^= value >> 16;
    value *= 0x7feb352d;
    value ^= value >> 15;
    value *= 0x846ca68b;
    return value ^ (value >> 16);
}

void runWork(uint32_t durationMs)
{
    const uint32_t started = millis();
    do {
        for (uint32_t i = 0; i < 4096; ++i) {
            workState = mixWork(workState + i);
        }
        workIterations += 4096;
        yield();
    } while (millis() - started < durationMs);
    workWindowMs += millis() - started;
}

uint32_t workRateKops()
{
    if (workWindowMs == 0) return 0;
    const uint32_t rate = workIterations / workWindowMs;
    workIterations = 0;
    workWindowMs = 0;
    return rate;
}

void publishMetrics(RadioPhase phase, bool scanning, uint32_t scanStarted)
{
    static uint32_t sequence = 0;
    Metrics metrics = {
        sequence++,
        millis() - scanStarted,
        workRateKops(),
        static_cast<uint32_t>(rp2040.getFreeHeap() / 1024),
        0,
        0,
        0,
        0,
        0,
        lastWifiRssi,
        lastBleRssi,
        lastWifiDevices,
        lastBleDevices,
        0,
        phase,
        scanning,
    };
    displayMailbox.push(metrics);

    Metrics rendered;
    if (serialMailbox.popNewest(rendered)) {
        Serial.printf(
            "phase=%s scan=%s scan_ms=%lu wifi=%u/%d ble=%u/%d "
            "work_kops=%lu heap_kb=%lu panel_irqs=%lu/%lu "
            "vsync=%u corrections=%lu wraps=%lu upload_us=%lu\n",
            rendered.phase == RadioPhase::WiFi ? "wifi" : "ble",
            rendered.scanning ? "active" : "done",
            static_cast<unsigned long>(rendered.scanMs), rendered.wifiDevices,
            rendered.wifiRssi, rendered.bleDevices, rendered.bleRssi,
            static_cast<unsigned long>(rendered.workKops),
            static_cast<unsigned long>(rendered.freeHeapKb),
            static_cast<unsigned long>(rendered.panelLastRowIrqs),
            static_cast<unsigned long>(rendered.panelMinimumRowIrqs),
            rendered.panelVsyncCycle,
            static_cast<unsigned long>(rendered.panelRowCorrections),
            static_cast<unsigned long>(rendered.panelMuxWraps),
            static_cast<unsigned long>(rendered.panelUploadUs));
    }
}

void initializeBluetooth()
{
    l2cap_init();
    gatt_client_init();
    sm_init();
    sm_set_io_capabilities(IO_CAPABILITY_NO_INPUT_NO_OUTPUT);
    bluetooth.setBLEName("I75 Radio Monitor");
    bluetooth.install();
    bluetooth.begin();
}

void scanWiFi()
{
    WiFi.scanDelete();
    const uint32_t scanStarted = millis();
    WiFi.scanNetworks(true);

    int networks = -1;
    while ((networks = WiFi.scanComplete()) < 0) {
        runWork(250);
        publishMetrics(RadioPhase::WiFi, true, scanStarted);
    }

    lastWifiDevices = static_cast<uint8_t>(max(0, networks));
    lastWifiRssi = -127;
    for (int i = 0; i < networks; ++i) {
        lastWifiRssi = max(lastWifiRssi,
                           static_cast<int16_t>(WiFi.RSSI(i)));
    }
    runWork(250);
    publishMetrics(RadioPhase::WiFi, false, scanStarted);
}

struct BleIdleState {
    uint32_t scanStarted;
    uint32_t lastPublishMs;
};

void bleScanIdle(void *context)
{
    BleIdleState *state = static_cast<BleIdleState *>(context);
    runWork(20);
    const uint32_t now = millis();
    if (now - state->lastPublishMs >= 250) {
        state->lastPublishMs = now;
        publishMetrics(RadioPhase::Ble, true, state->scanStarted);
    }
}

void scanBle()
{
    BleIdleState state = {millis(), 0};
    std::vector<BTDeviceInfo> devices = bluetooth.scanBLE(
        BluetoothHCI::any_cod, 3, bleScanIdle, &state);

    lastBleDevices = static_cast<uint8_t>(devices.size());
    lastBleRssi = -127;
    for (BTDeviceInfo &device : devices) {
        lastBleRssi = max(lastBleRssi,
                          static_cast<int16_t>(device.rssi()));
    }
    runWork(250);
    publishMetrics(RadioPhase::Ble, false, state.scanStarted);
    bluetooth.scanFree();
}

void setup()
{
    Serial.begin(115200);
    while (!panel.isReady()) delay(1);
    WiFi.mode(WIFI_STA);
    initializeBluetooth();
}

void loop()
{
    scanWiFi();
    delay(250);
    scanBle();
    delay(250);
}

void drawText(int y, const char *text, uint16_t color, uint16_t black)
{
    panel.fillRect(0, y, 128, 8, black);
    panel.setCursor(2, y);
    panel.setTextColor(color, black);
    panel.print(text);
}

void renderMetrics(const Metrics &metrics)
{
    static uint16_t history[64] = {};
    static uint32_t scaleMax = 1;

    const uint16_t black = panel.Color888(0, 0, 0);
    const uint16_t white = panel.Color888(220, 225, 230);
    const uint16_t cyan = panel.Color888(80, 205, 255);
    const uint16_t green = panel.Color888(100, 235, 130);
    const uint16_t amber = panel.Color888(255, 180, 60);

    panel.fillScreen(black);
    drawText(1, "RADIO / CORE MON", cyan, black);
    panel.fillRect(119, 1, 7, 7, metrics.scanning ? amber : green);

    char line[24];
    snprintf(line, sizeof(line), "WiFi %u  %ddB", metrics.wifiDevices,
             metrics.wifiRssi);
    drawText(10, line,
             metrics.phase == RadioPhase::WiFi ? amber : white, black);

    snprintf(line, sizeof(line), "BLE  %u  %ddB", metrics.bleDevices,
             metrics.bleRssi);
    drawText(19, line,
             metrics.phase == RadioPhase::Ble ? amber : white, black);

    snprintf(line, sizeof(line), "%s %s %lu.%lus",
             metrics.phase == RadioPhase::WiFi ? "WiFi" : "BLE",
             metrics.scanning ? "scan" : "done",
             static_cast<unsigned long>(metrics.scanMs / 1000),
             static_cast<unsigned long>((metrics.scanMs / 100) % 10));
    drawText(28, line, metrics.scanning ? amber : green, black);

    snprintf(line, sizeof(line), "CPU %luk op/s",
             static_cast<unsigned long>(metrics.workKops));
    drawText(37, line, cyan, black);

    snprintf(line, sizeof(line), "Heap %luk",
             static_cast<unsigned long>(metrics.freeHeapKb));
    drawText(46, line, green, black);

    for (int i = 0; i < 63; ++i) history[i] = history[i + 1];
    history[63] = static_cast<uint16_t>(min(metrics.workKops, 65535UL));
    scaleMax = max(scaleMax, metrics.workKops);
    for (int i = 0; i < 64; ++i) {
        const int height = static_cast<int>((history[i] * 8UL) / scaleMax);
        if (height > 0) panel.drawFastVLine(i * 2, 64 - height, height, cyan);
    }

    panel.show();
    const auto diagnostics = panel.readDiagnostics(false);
    Metrics rendered = metrics;
    rendered.panelLastRowIrqs = diagnostics.lastRowIrqs;
    rendered.panelMinimumRowIrqs = diagnostics.minimumRowIrqs;
    rendered.panelUploadUs = diagnostics.uploadUs;
    rendered.panelMuxWraps = diagnostics.muxWraps;
    rendered.panelRowCorrections = diagnostics.rowCorrections;
    rendered.panelVsyncCycle = diagnostics.vsyncCycle;
    serialMailbox.push(rendered);
}

void setup1()
{
    if (!panel.begin()) while (true) delay(1000);
    panel.setTextWrap(false);
}

void loop1()
{
    Metrics metrics;
    if (displayMailbox.popNewest(metrics)) renderMetrics(metrics);
    delay(1);
}
