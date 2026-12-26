// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <memory>

namespace Sw2Bridge::Android {

class AndroidUsbTransport {
public:
    AndroidUsbTransport();
    ~AndroidUsbTransport();

    AndroidUsbTransport(const AndroidUsbTransport&) = delete;
    AndroidUsbTransport& operator=(const AndroidUsbTransport&) = delete;

    void Start();
    void Stop();
    void WakeRumbleSlot(uint32_t slot_index);
    void WakeAllRumble();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
