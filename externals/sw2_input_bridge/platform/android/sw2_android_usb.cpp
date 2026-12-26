// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "platform/android/sw2_android_usb.h"

namespace Sw2Bridge::Android {

struct AndroidUsbTransport::Impl {
    bool started{false};
};

AndroidUsbTransport::AndroidUsbTransport() : impl_(std::make_unique<Impl>()) {}

AndroidUsbTransport::~AndroidUsbTransport() {
    Stop();
}

void AndroidUsbTransport::Start() {
    impl_->started = true;
}

void AndroidUsbTransport::Stop() {
    impl_->started = false;
}

void AndroidUsbTransport::WakeRumbleSlot(uint32_t) {}

void AndroidUsbTransport::WakeAllRumble() {}

}
