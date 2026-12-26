// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <memory>
#include <string>

#ifdef __ANDROID__
#include <jni.h>
#endif

namespace Sw2Bridge::Android {

#ifdef __ANDROID__
void AttachJavaBridge(JNIEnv* env, jobject bridge_instance);
void DetachJavaBridge(JNIEnv* env);
void NotifyBleRumblePacket(uint32_t slot, const uint8_t* data, std::size_t len);
void NotifyUsbRumblePacket(uint32_t slot, const uint8_t* data, std::size_t len);
#endif

class AndroidBleTransport {
public:
    AndroidBleTransport();
    ~AndroidBleTransport();

    AndroidBleTransport(const AndroidBleTransport&) = delete;
    AndroidBleTransport& operator=(const AndroidBleTransport&) = delete;

    void Start();
    void Stop();
    void TriggerActiveScan(uint32_t duration_ms = 30000);
    void StopScan();
    void SetScanMode(uint32_t mode);
    void WakeRumbleSlot(uint32_t slot_index);
    void WakeAllRumble();
    void SleepAllControllers();
    void SleepSlot(uint32_t slot_index);
    std::string GetDiagnosticsText() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
