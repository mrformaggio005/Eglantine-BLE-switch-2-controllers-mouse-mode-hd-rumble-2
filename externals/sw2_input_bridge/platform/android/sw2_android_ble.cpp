// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "platform/android/sw2_android_ble.h"

#ifdef __ANDROID__

#include <android/log.h>

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#include "sw2_input_bridge.h"

namespace Sw2Bridge::Android {

namespace {

std::mutex g_jni_mutex;
JavaVM* g_jvm = nullptr;
jobject g_bridge_obj = nullptr;
jmethodID g_mid_start = nullptr;
jmethodID g_mid_stop = nullptr;
jmethodID g_mid_start_scan = nullptr;
jmethodID g_mid_stop_scan = nullptr;
jmethodID g_mid_sleep_all = nullptr;
jmethodID g_mid_sleep_slot = nullptr;
jmethodID g_mid_send_ble_rumble = nullptr;
jmethodID g_mid_send_usb_rumble = nullptr;

uint64_t SteadyNowUs() noexcept {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

struct ScopedJniEnv {
    JNIEnv* env{nullptr};
    bool attached{false};

    explicit ScopedJniEnv(JavaVM* vm) {
        if (vm == nullptr) {
            return;
        }
        const jint res = vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
        if (res == JNI_EDETACHED) {
            if (vm->AttachCurrentThread(&env, nullptr) == JNI_OK) {
                attached = true;
            }
        }
    }

    ~ScopedJniEnv() {
        if (attached && g_jvm != nullptr) {
            g_jvm->DetachCurrentThread();
        }
    }
};

void CallVoidMethodNoArgs(jmethodID mid) {
    JavaVM* vm = nullptr;
    jobject obj = nullptr;
    {
        std::scoped_lock lk{g_jni_mutex};
        vm = g_jvm;
        obj = g_bridge_obj;
    }
    if (vm == nullptr || obj == nullptr || mid == nullptr) {
        return;
    }
    ScopedJniEnv scoped(vm);
    if (scoped.env != nullptr) {
        scoped.env->CallVoidMethod(obj, mid);
        if (scoped.env->ExceptionCheck()) {
            scoped.env->ExceptionClear();
        }
    }
}

void CallVoidMethodIntArg(jmethodID mid, jint arg) {
    JavaVM* vm = nullptr;
    jobject obj = nullptr;
    {
        std::scoped_lock lk{g_jni_mutex};
        vm = g_jvm;
        obj = g_bridge_obj;
    }
    if (vm == nullptr || obj == nullptr || mid == nullptr) {
        return;
    }
    ScopedJniEnv scoped(vm);
    if (scoped.env != nullptr) {
        scoped.env->CallVoidMethod(obj, mid, arg);
        if (scoped.env->ExceptionCheck()) {
            scoped.env->ExceptionClear();
        }
    }
}

void SendRumbleViaJni(jmethodID mid, uint32_t slot, const uint8_t* data, std::size_t len) {
    if (data == nullptr || len == 0) {
        return;
    }
    JavaVM* vm = nullptr;
    jobject obj = nullptr;
    {
        std::scoped_lock lk{g_jni_mutex};
        vm = g_jvm;
        obj = g_bridge_obj;
    }
    if (vm == nullptr || obj == nullptr || mid == nullptr) {
        return;
    }
    ScopedJniEnv scoped(vm);
    if (scoped.env == nullptr) {
        return;
    }
    jbyteArray arr = scoped.env->NewByteArray(static_cast<jsize>(len));
    if (arr == nullptr) {
        return;
    }
    scoped.env->SetByteArrayRegion(arr, 0, static_cast<jsize>(len),
                                   reinterpret_cast<const jbyte*>(data));
    scoped.env->CallVoidMethod(obj, mid, static_cast<jint>(slot), arr);
    if (scoped.env->ExceptionCheck()) {
        scoped.env->ExceptionClear();
    }
    scoped.env->DeleteLocalRef(arr);
}

}

void AttachJavaBridge(JNIEnv* env, jobject bridge_instance) {
    if (env == nullptr || bridge_instance == nullptr) {
        return;
    }
    std::scoped_lock lk{g_jni_mutex};
    if (g_bridge_obj != nullptr) {
        env->DeleteGlobalRef(g_bridge_obj);
        g_bridge_obj = nullptr;
    }
    env->GetJavaVM(&g_jvm);
    g_bridge_obj = env->NewGlobalRef(bridge_instance);
    jclass cls = env->GetObjectClass(bridge_instance);
    if (cls == nullptr) {
        return;
    }
    g_mid_start = env->GetMethodID(cls, "start", "()V");
    g_mid_stop = env->GetMethodID(cls, "stop", "()V");
    g_mid_start_scan = env->GetMethodID(cls, "startScan", "(I)V");
    g_mid_stop_scan = env->GetMethodID(cls, "stopScan", "()V");
    g_mid_sleep_all = env->GetMethodID(cls, "sleepAll", "()V");
    g_mid_sleep_slot = env->GetMethodID(cls, "sleepSlot", "(I)V");
    g_mid_send_ble_rumble = env->GetMethodID(cls, "sendBleRumble", "(I[B)V");
    g_mid_send_usb_rumble = env->GetMethodID(cls, "sendUsbRumble", "(I[B)V");
    env->DeleteLocalRef(cls);
    __android_log_print(ANDROID_LOG_INFO, "SW2Bridge", "Android Kotlin BLE/USB bridge attached");
}

void DetachJavaBridge(JNIEnv* env) {
    std::scoped_lock lk{g_jni_mutex};
    if (env != nullptr && g_bridge_obj != nullptr) {
        env->DeleteGlobalRef(g_bridge_obj);
    }
    g_bridge_obj = nullptr;
    g_mid_start = nullptr;
    g_mid_stop = nullptr;
    g_mid_start_scan = nullptr;
    g_mid_stop_scan = nullptr;
    g_mid_sleep_all = nullptr;
    g_mid_sleep_slot = nullptr;
    g_mid_send_ble_rumble = nullptr;
    g_mid_send_usb_rumble = nullptr;
}

void NotifyBleRumblePacket(uint32_t slot, const uint8_t* data, std::size_t len) {
    jmethodID mid = nullptr;
    {
        std::scoped_lock lk{g_jni_mutex};
        mid = g_mid_send_ble_rumble;
    }
    SendRumbleViaJni(mid, slot, data, len);
}

void NotifyUsbRumblePacket(uint32_t slot, const uint8_t* data, std::size_t len) {
    jmethodID mid = nullptr;
    {
        std::scoped_lock lk{g_jni_mutex};
        mid = g_mid_send_usb_rumble;
    }
    SendRumbleViaJni(mid, slot, data, len);
}

struct AndroidBleTransport::Impl {
    std::atomic<bool> running{false};
    std::mutex wake_mutex;
    std::condition_variable wake_cv;
    bool wake_flag{false};
    std::thread worker;

    void RumbleAndScanLoop() {
        while (running.load(std::memory_order_acquire)) {
            const uint64_t now_us = SteadyNowUs();
            const bool want_scan = sw2_bridge_poll_scan_wanted(now_us);
            if (!want_scan && sw2_is_scanning()) {
                CallVoidMethodNoArgs(g_mid_stop_scan);
            }

            std::array<uint8_t, SW2_USB_PRO2_RUMBLE_SIZE> pkt{};
            for (uint32_t slot = 0; slot < SW2_MAX_SLOTS; ++slot) {
                Sw2ControllerSnapshot snap{};
                if (!sw2_bridge_read_snapshot(slot, &snap)) {
                    continue;
                }
                if (snap.kind == SW2_KIND_NSO_GAMECUBE) {
                    continue;
                }
                bool active = false;
                bool neutral = false;
                const std::size_t len =
                    sw2_bridge_build_rumble_packet(slot, now_us, pkt.data(), pkt.size(), &active,
                                                   &neutral);
                if (len == 0) {
                    continue;
                }
                if (snap.transport == SW2_TRANSPORT_USB) {
                    NotifyUsbRumblePacket(slot, pkt.data(), len);
                } else {
                    NotifyBleRumblePacket(slot, pkt.data(), len);
                }
                sw2_bridge_record_rumble_tx(slot, true, 0, pkt.data(), len, neutral);
            }

            std::unique_lock lk{wake_mutex};
            wake_cv.wait_for(lk, std::chrono::milliseconds(15), [this] {
                return wake_flag || !running.load(std::memory_order_acquire);
            });
            wake_flag = false;
        }
    }
};

AndroidBleTransport::AndroidBleTransport() : impl_(std::make_unique<Impl>()) {}

AndroidBleTransport::~AndroidBleTransport() {
    Stop();
}

void AndroidBleTransport::Start() {
    if (impl_->running.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    sw2_bridge_notify_scan_startup(SteadyNowUs());
    CallVoidMethodNoArgs(g_mid_start);
    impl_->worker = std::thread([this] { impl_->RumbleAndScanLoop(); });
}

void AndroidBleTransport::Stop() {
    if (!impl_->running.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    {
        std::scoped_lock lk{impl_->wake_mutex};
        impl_->wake_flag = true;
    }
    impl_->wake_cv.notify_all();
    if (impl_->worker.joinable()) {
        impl_->worker.join();
    }
    CallVoidMethodNoArgs(g_mid_stop);
}

void AndroidBleTransport::TriggerActiveScan(uint32_t duration_ms) {
    sw2_bridge_trigger_active_scan(SteadyNowUs(), duration_ms);
    CallVoidMethodIntArg(g_mid_start_scan, static_cast<jint>(duration_ms));
}

void AndroidBleTransport::StopScan() {
    sw2_stop_scan();
    CallVoidMethodNoArgs(g_mid_stop_scan);
}

void AndroidBleTransport::SetScanMode(uint32_t mode) {
    sw2_set_scan_mode(mode);
}

void AndroidBleTransport::WakeRumbleSlot(uint32_t) {
    {
        std::scoped_lock lk{impl_->wake_mutex};
        impl_->wake_flag = true;
    }
    impl_->wake_cv.notify_all();
}

void AndroidBleTransport::WakeAllRumble() {
    WakeRumbleSlot(0);
}

void AndroidBleTransport::SleepAllControllers() {
    CallVoidMethodNoArgs(g_mid_sleep_all);
}

void AndroidBleTransport::SleepSlot(uint32_t slot_index) {
    CallVoidMethodIntArg(g_mid_sleep_slot, static_cast<jint>(slot_index));
}

std::string AndroidBleTransport::GetDiagnosticsText() const {
    return impl_->running.load(std::memory_order_acquire)
               ? "Android BluetoothLe + UsbManager bridge active"
               : "Android BluetoothLe + UsbManager bridge idle";
}

}

#else

namespace Sw2Bridge::Android {

struct AndroidBleTransport::Impl {};

AndroidBleTransport::AndroidBleTransport() : impl_(std::make_unique<Impl>()) {}
AndroidBleTransport::~AndroidBleTransport() = default;
void AndroidBleTransport::Start() {}
void AndroidBleTransport::Stop() {}
void AndroidBleTransport::TriggerActiveScan(uint32_t) {}
void AndroidBleTransport::StopScan() {}
void AndroidBleTransport::SetScanMode(uint32_t) {}
void AndroidBleTransport::WakeRumbleSlot(uint32_t) {}
void AndroidBleTransport::WakeAllRumble() {}
void AndroidBleTransport::SleepAllControllers() {}
void AndroidBleTransport::SleepSlot(uint32_t) {}
std::string AndroidBleTransport::GetDiagnosticsText() const {
    return "Android bridge unavailable on this platform";
}

}

#endif
