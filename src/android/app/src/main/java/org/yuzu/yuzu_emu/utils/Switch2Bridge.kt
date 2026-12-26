// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

package org.yuzu.yuzu_emu.utils

import android.Manifest
import android.annotation.SuppressLint
import android.app.PendingIntent
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.le.BluetoothLeScanner
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.hardware.usb.UsbConstants
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbDeviceConnection
import android.hardware.usb.UsbEndpoint
import android.hardware.usb.UsbInterface
import android.hardware.usb.UsbManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.ParcelUuid
import androidx.core.content.ContextCompat
import java.util.UUID
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.atomic.AtomicBoolean

@SuppressLint("MissingPermission")
object Switch2Bridge {
    private const val TAG = "Switch2Bridge"
    private const val ACTION_USB_PERMISSION = "org.yuzu.yuzu_emu.SW2_USB_PERMISSION"

    private const val NINTENDO_VID = 0x057E
    private const val BLE_COMPANY_ID = 0x0553
    private const val PID_JOYCON2_RIGHT = 0x2066
    private const val PID_JOYCON2_LEFT = 0x2067
    private const val PID_PRO_CONTROLLER2 = 0x2069
    private const val PID_NSO_GAMECUBE = 0x2073

    private const val KIND_UNKNOWN = 0
    private const val KIND_JOYCON2_LEFT = 1
    private const val KIND_JOYCON2_RIGHT = 2
    private const val KIND_PRO_CONTROLLER2 = 3
    private const val KIND_NSO_GAMECUBE = 4
    private const val KIND_THIRD_PARTY = 5

    private val SW2_SERVICE_UUID = UUID.fromString("ab7de9be-89fe-49ad-828f-118f09df7fd0")
    private val SW2_INPUT_UUID = UUID.fromString("ab7de9be-89fe-49ad-828f-118f09df7fd2")
    private val SW2_INPUT_FALLBACK_F9 = UUID.fromString("7492866c-ec3e-4619-8258-32755ffcc0f9")
    private val SW2_INPUT_FALLBACK_F8 = UUID.fromString("7492866c-ec3e-4619-8258-32755ffcc0f8")
    private val SW2_CMD_WRITE_UUID = UUID.fromString("649d4ac9-8eb7-4e6c-af44-1ea54fe5f005")
    private val SW2_CMD_RESP_UUID = UUID.fromString("c765a961-d9d8-4d36-a20a-5315b111836a")
    private val SW2_RUMBLE_JC_L_UUID = UUID.fromString("289326cb-a471-485d-a8f4-240c14f18241")
    private val SW2_RUMBLE_JC_R_UUID = UUID.fromString("fa19b0fb-cd1f-46a7-84a1-bbb09e00c149")
    private val SW2_RUMBLE_PRO2_UUID = UUID.fromString("cc483f51-9258-427d-a939-630c31f72b05")
    private val CCCD_UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")

    private val mainHandler = Handler(Looper.getMainLooper())
    private val initialized = AtomicBoolean(false)
    private val scanning = AtomicBoolean(false)
    private val running = AtomicBoolean(false)

    @Volatile
    private var appContext: Context? = null
    private var btAdapter: BluetoothAdapter? = null
    private var bleScanner: BluetoothLeScanner? = null
    private var usbManager: UsbManager? = null

    private data class BleSession(
        val address: String,
        val deviceKey: Long,
        val vid: Int,
        val pid: Int,
        @Volatile var kind: Int,
        @Volatile var gatt: BluetoothGatt? = null,
        @Volatile var inputChar: BluetoothGattCharacteristic? = null,
        @Volatile var cmdWriteChar: BluetoothGattCharacteristic? = null,
        @Volatile var cmdRespChar: BluetoothGattCharacteristic? = null,
        @Volatile var rumbleChar: BluetoothGattCharacteristic? = null,
        @Volatile var slot: Int = -1,
        @Volatile var ready: Boolean = false
    )

    private data class UsbSession(
        val deviceName: String,
        val deviceKey: Long,
        val vid: Int,
        val pid: Int,
        val kind: Int,
        val connection: UsbDeviceConnection,
        val iface: UsbInterface,
        val epIn: UsbEndpoint,
        val epOut: UsbEndpoint?,
        @Volatile var slot: Int = -1,
        val active: AtomicBoolean = AtomicBoolean(true),
        var readerThread: Thread? = null
    )

    private val bleSessions = ConcurrentHashMap<String, BleSession>()
    private val bleBySlot = ConcurrentHashMap<Int, BleSession>()
    private val usbSessions = ConcurrentHashMap<String, UsbSession>()
    private val usbBySlot = ConcurrentHashMap<Int, UsbSession>()

    private external fun nativeAttachBridge()
    private external fun nativeDetachBridge()
    private external fun nativeRegisterBleDevice(
        deviceKey: Long,
        vid: Int,
        pid: Int,
        kind: Int,
        hasRumble: Boolean,
        name: String
    ): Int
    private external fun nativeRegisterUsbDevice(
        deviceKey: Long,
        vid: Int,
        pid: Int,
        kind: Int,
        hasRumble: Boolean,
        name: String
    ): Int
    private external fun nativeOnReport(slot: Int, reportId: Int, data: ByteArray)
    private external fun nativeUnregisterDevice(slot: Int)
    private external fun nativeMarkIntentionalSleep(slot: Int)
    private external fun nativeBuildChargingGripEnableCommand(enabled: Boolean): ByteArray
    private external fun nativeBuildSleepCommand(): ByteArray

    private fun hashKey(id: String): Long {
        var h = 1469598103934665603L
        for (c in id) {
            h = h xor c.code.toLong()
            h *= 1099511628211L
        }
        return h and 0x0000FFFFFFFFFFFFL
    }

    private fun kindFromPid(pid: Int): Int = when (pid) {
        PID_JOYCON2_LEFT -> KIND_JOYCON2_LEFT
        PID_JOYCON2_RIGHT -> KIND_JOYCON2_RIGHT
        PID_PRO_CONTROLLER2 -> KIND_PRO_CONTROLLER2
        PID_NSO_GAMECUBE -> KIND_NSO_GAMECUBE
        else -> KIND_THIRD_PARTY
    }

    private fun nameFromKind(kind: Int): String = when (kind) {
        KIND_JOYCON2_LEFT -> "Joy-Con 2 (L)"
        KIND_JOYCON2_RIGHT -> "Joy-Con 2 (R)"
        KIND_PRO_CONTROLLER2 -> "Switch 2 Pro Controller"
        KIND_NSO_GAMECUBE -> "NSO GameCube Controller"
        else -> "Switch 2 Controller"
    }

    private fun isSupportedUsbDevice(dev: UsbDevice): Boolean {
        if (dev.vendorId != NINTENDO_VID) {
            return false
        }
        return when (dev.productId) {
            PID_JOYCON2_LEFT, PID_JOYCON2_RIGHT, PID_PRO_CONTROLLER2, PID_NSO_GAMECUBE -> true
            else -> false
        }
    }

    private fun hasBleScanPermission(ctx: Context): Boolean {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            ContextCompat.checkSelfPermission(ctx, Manifest.permission.BLUETOOTH_SCAN) ==
                PackageManager.PERMISSION_GRANTED &&
                ContextCompat.checkSelfPermission(ctx, Manifest.permission.BLUETOOTH_CONNECT) ==
                PackageManager.PERMISSION_GRANTED
        } else {
            true
        }
    }

    private fun hasBleConnectPermission(ctx: Context): Boolean {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            ContextCompat.checkSelfPermission(ctx, Manifest.permission.BLUETOOTH_CONNECT) ==
                PackageManager.PERMISSION_GRANTED
        } else {
            true
        }
    }

    fun initialize(context: Context) {
        if (!initialized.compareAndSet(false, true)) {
            return
        }
        val ctx = context.applicationContext
        appContext = ctx
        val btMgr = ctx.getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager
        btAdapter = btMgr?.adapter
        bleScanner = btAdapter?.bluetoothLeScanner
        usbManager = ctx.getSystemService(Context.USB_SERVICE) as? UsbManager

        val filter = IntentFilter().apply {
            addAction(ACTION_USB_PERMISSION)
            addAction(UsbManager.ACTION_USB_DEVICE_ATTACHED)
            addAction(UsbManager.ACTION_USB_DEVICE_DETACHED)
        }
        ContextCompat.registerReceiver(ctx, usbReceiver, filter, ContextCompat.RECEIVER_NOT_EXPORTED)

        try {
            nativeAttachBridge()
        } catch (t: UnsatisfiedLinkError) {
            Log.warning("[$TAG] Native Switch 2 bridge unavailable in this build: ${t.message}")
        }
    }

    fun start() {
        running.set(true)
        scanConnectedUsbDevices()
    }

    fun stop() {
        running.set(false)
        stopScan()
        for ((_, sess) in bleSessions) {
            sess.gatt?.close()
            if (sess.slot >= 0) {
                nativeUnregisterDevice(sess.slot)
            }
        }
        bleSessions.clear()
        bleBySlot.clear()
        for ((_, sess) in usbSessions) {
            closeUsbSession(sess)
        }
        usbSessions.clear()
        usbBySlot.clear()
    }

    fun startScan(durationMs: Int) {
        val ctx = appContext ?: return
        if (!hasBleScanPermission(ctx)) {
            Log.warning("[$TAG] Missing BLUETOOTH_SCAN / BLUETOOTH_CONNECT permission")
            return
        }
        val scanner = btAdapter?.bluetoothLeScanner ?: return
        bleScanner = scanner
        if (!scanning.compareAndSet(false, true)) {
            return
        }
        val settings = ScanSettings.Builder()
            .setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY)
            .build()
        try {
            scanner.startScan(null, settings, scanCallback)
            Log.info("[$TAG] BLE scan started (${durationMs}ms)")
            if (durationMs > 0) {
                mainHandler.postDelayed({ stopScan() }, durationMs.toLong())
            }
        } catch (t: Throwable) {
            scanning.set(false)
            Log.warning("[$TAG] Failed to start BLE scan: ${t.message}")
        }
    }

    fun stopScan() {
        if (!scanning.compareAndSet(true, false)) {
            return
        }
        val ctx = appContext ?: return
        if (!hasBleScanPermission(ctx)) {
            return
        }
        try {
            bleScanner?.stopScan(scanCallback)
            Log.info("[$TAG] BLE scan stopped")
        } catch (_: Throwable) {
        }
    }

    fun sleepAll() {
        val list = bleSessions.values.toList()
        for (sess in list) {
            sendSleep(sess)
        }
    }

    fun sleepSlot(slot: Int) {
        val sess = bleBySlot[slot] ?: return
        sendSleep(sess)
    }

    private fun sendSleep(sess: BleSession) {
        if (sess.slot >= 0) {
            nativeMarkIntentionalSleep(sess.slot)
        }
        val gatt = sess.gatt ?: return
        val cmdChar = sess.cmdWriteChar
        if (cmdChar != null) {
            val sleepCmd = nativeBuildSleepCommand()
            if (sleepCmd.isNotEmpty()) {
                writeNoResponse(gatt, cmdChar, sleepCmd)
            }
            val pwrOff = ByteArray(20).apply {
                this[0] = 0x06
                this[1] = 0x91.toByte()
                this[2] = 0x01
                this[3] = 0x02
                this[5] = 12
            }
            writeNoResponse(gatt, cmdChar, pwrOff)
        }
        gatt.disconnect()
    }

    fun sendBleRumble(slot: Int, data: ByteArray) {
        val sess = bleBySlot[slot] ?: return
        val gatt = sess.gatt ?: return
        val ch = sess.rumbleChar ?: return
        writeNoResponse(gatt, ch, data)
    }

    fun sendUsbRumble(slot: Int, data: ByteArray) {
        val sess = usbBySlot[slot] ?: return
        val epOut = sess.epOut ?: return
        if (!sess.active.get()) {
            return
        }
        sess.connection.bulkTransfer(epOut, data, data.size, 8)
    }

    private fun writeNoResponse(
        gatt: BluetoothGatt,
        ch: BluetoothGattCharacteristic,
        data: ByteArray
    ) {
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                gatt.writeCharacteristic(ch, data, BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE)
            } else {
                @Suppress("DEPRECATION")
                ch.writeType = BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
                @Suppress("DEPRECATION")
                ch.value = data
                @Suppress("DEPRECATION")
                gatt.writeCharacteristic(ch)
            }
        } catch (_: Throwable) {
        }
    }

    private fun enableNotify(gatt: BluetoothGatt, ch: BluetoothGattCharacteristic) {
        try {
            gatt.setCharacteristicNotification(ch, true)
            val cccd = ch.getDescriptor(CCCD_UUID) ?: return
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                gatt.writeDescriptor(cccd, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE)
            } else {
                @Suppress("DEPRECATION")
                cccd.value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
                @Suppress("DEPRECATION")
                gatt.writeDescriptor(cccd)
            }
        } catch (_: Throwable) {
        }
    }

    private val scanCallback = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult) {
            val ctx = appContext ?: return
            if (!hasBleConnectPermission(ctx)) {
                return
            }
            val record = result.scanRecord ?: return
            var matched = false
            var vid = NINTENDO_VID
            var pid = 0

            val mfg = record.getManufacturerSpecificData(BLE_COMPANY_ID)
            if (mfg != null && mfg.size >= 7) {
                vid = (mfg[3].toInt() and 0xFF) or ((mfg[4].toInt() and 0xFF) shl 8)
                pid = (mfg[5].toInt() and 0xFF) or ((mfg[6].toInt() and 0xFF) shl 8)
                if (vid == NINTENDO_VID) {
                    matched = true
                }
            }
            if (!matched) {
                val svcUuids = record.serviceUuids
                if (svcUuids != null && svcUuids.contains(ParcelUuid(SW2_SERVICE_UUID))) {
                    matched = true
                }
            }
            if (!matched) {
                return
            }

            val dev = result.device ?: return
            val addr = dev.address ?: return
            if (bleSessions.containsKey(addr)) {
                return
            }
            val sess = BleSession(
                address = addr,
                deviceKey = hashKey(addr),
                vid = vid,
                pid = pid,
                kind = kindFromPid(pid)
            )
            bleSessions[addr] = sess
            Log.info("[$TAG] Discovered Switch 2 BLE device $addr (pid=0x${pid.toString(16)})")
            sess.gatt = dev.connectGatt(ctx, false, gattCallback, BluetoothDevice.TRANSPORT_LE)
        }
    }

    private val gattCallback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(gatt: BluetoothGatt, status: Int, newState: Int) {
            val addr = gatt.device?.address ?: return
            val sess = bleSessions[addr] ?: return
            if (newState == BluetoothProfile.STATE_CONNECTED) {
                Log.info("[$TAG] BLE connected: $addr")
                gatt.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH)
                gatt.discoverServices()
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                Log.info("[$TAG] BLE disconnected: $addr")
                bleSessions.remove(addr)
                if (sess.slot >= 0) {
                    bleBySlot.remove(sess.slot)
                    nativeUnregisterDevice(sess.slot)
                }
                gatt.close()
            }
        }

        override fun onServicesDiscovered(gatt: BluetoothGatt, status: Int) {
            if (status != BluetoothGatt.GATT_SUCCESS) {
                return
            }
            val addr = gatt.device?.address ?: return
            val sess = bleSessions[addr] ?: return
            var fallbackF9: BluetoothGattCharacteristic? = null
            var fallbackF8: BluetoothGattCharacteristic? = null

            for (svc in gatt.services) {
                for (ch in svc.characteristics) {
                    when (ch.uuid) {
                        SW2_INPUT_UUID -> sess.inputChar = ch
                        SW2_INPUT_FALLBACK_F9 -> fallbackF9 = ch
                        SW2_INPUT_FALLBACK_F8 -> fallbackF8 = ch
                        SW2_CMD_WRITE_UUID -> sess.cmdWriteChar = ch
                        SW2_CMD_RESP_UUID -> sess.cmdRespChar = ch
                        SW2_RUMBLE_JC_L_UUID -> {
                            sess.rumbleChar = ch
                            if (sess.kind == KIND_UNKNOWN || sess.kind == KIND_THIRD_PARTY) {
                                sess.kind = KIND_JOYCON2_LEFT
                            }
                        }
                        SW2_RUMBLE_JC_R_UUID -> {
                            sess.rumbleChar = ch
                            if (sess.kind == KIND_UNKNOWN || sess.kind == KIND_THIRD_PARTY) {
                                sess.kind = KIND_JOYCON2_RIGHT
                            }
                        }
                        SW2_RUMBLE_PRO2_UUID -> {
                            if (sess.kind != KIND_NSO_GAMECUBE) {
                                sess.rumbleChar = ch
                            }
                        }
                    }
                }
            }
            if (sess.inputChar == null) {
                sess.inputChar = fallbackF9 ?: fallbackF8
            }
            val inputCh = sess.inputChar ?: return
            if (sess.ready) {
                return
            }
            sess.ready = true

            sess.cmdRespChar?.let { enableNotify(gatt, it) }
            enableNotify(gatt, inputCh)

            sess.cmdWriteChar?.let { cmdCh ->
                val feat: Byte = if (sess.kind == KIND_JOYCON2_LEFT || sess.kind == KIND_JOYCON2_RIGHT) {
                    0xB7.toByte()
                } else {
                    0xA7.toByte()
                }
                val ledCmd = byteArrayOf(0x09, 0x91.toByte(), 0x01, 0x07, 0x00, 0x04, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00)
                val featSet = byteArrayOf(0x0C, 0x91.toByte(), 0x01, 0x02, 0x00, 0x04, 0x00, 0x00, feat, 0x00, 0x00, 0x00)
                val featEn = byteArrayOf(0x0C, 0x91.toByte(), 0x01, 0x04, 0x00, 0x04, 0x00, 0x00, feat, 0x00, 0x00, 0x00)
                writeNoResponse(gatt, cmdCh, ledCmd)
                writeNoResponse(gatt, cmdCh, featSet)
                writeNoResponse(gatt, cmdCh, featEn)
                if (sess.kind == KIND_JOYCON2_LEFT || sess.kind == KIND_JOYCON2_RIGHT) {
                    val gripCmd = nativeBuildChargingGripEnableCommand(true)
                    if (gripCmd.isNotEmpty()) {
                        writeNoResponse(gatt, cmdCh, gripCmd)
                    }
                }
            }

            val hasRumble = sess.rumbleChar != null && sess.kind != KIND_NSO_GAMECUBE
            val slot = nativeRegisterBleDevice(
                sess.deviceKey,
                sess.vid,
                sess.pid,
                sess.kind,
                hasRumble,
                nameFromKind(sess.kind)
            )
            if (slot >= 0) {
                sess.slot = slot
                bleBySlot[slot] = sess
                Log.info("[$TAG] Registered BLE ${nameFromKind(sess.kind)} on slot=$slot")
            }
        }

        override fun onCharacteristicChanged(
            gatt: BluetoothGatt,
            characteristic: BluetoothGattCharacteristic,
            value: ByteArray
        ) {
            handleInputReport(gatt, characteristic, value)
        }

        @Suppress("DEPRECATION")
        override fun onCharacteristicChanged(
            gatt: BluetoothGatt,
            characteristic: BluetoothGattCharacteristic
        ) {
            val value = characteristic.value ?: return
            handleInputReport(gatt, characteristic, value)
        }

        private fun handleInputReport(
            gatt: BluetoothGatt,
            ch: BluetoothGattCharacteristic,
            value: ByteArray
        ) {
            val addr = gatt.device?.address ?: return
            val sess = bleSessions[addr] ?: return
            if (sess.slot >= 0 && ch.uuid == sess.inputChar?.uuid && value.size >= 16) {
                nativeOnReport(sess.slot, 0x05, value)
            }
        }
    }

    private fun scanConnectedUsbDevices() {
        val mgr = usbManager ?: return
        val ctx = appContext ?: return
        for (dev in mgr.deviceList.values) {
            if (!isSupportedUsbDevice(dev)) {
                continue
            }
            if (mgr.hasPermission(dev)) {
                openUsbDevice(dev)
            } else {
                val pi = PendingIntent.getBroadcast(
                    ctx,
                    dev.deviceId,
                    Intent(ACTION_USB_PERMISSION).setPackage(ctx.packageName),
                    PendingIntent.FLAG_IMMUTABLE
                )
                mgr.requestPermission(dev, pi)
            }
        }
    }

    private fun openUsbDevice(dev: UsbDevice) {
        val mgr = usbManager ?: return
        if (usbSessions.containsKey(dev.deviceName)) {
            return
        }
        val conn = mgr.openDevice(dev) ?: return
        var chosenIface: UsbInterface? = null
        var epIn: UsbEndpoint? = null
        var epOut: UsbEndpoint? = null
        for (i in 0 until dev.interfaceCount) {
            val iface = dev.getInterface(i)
            var foundIn: UsbEndpoint? = null
            var foundOut: UsbEndpoint? = null
            for (j in 0 until iface.endpointCount) {
                val ep = iface.getEndpoint(j)
                if (ep.direction == UsbConstants.USB_DIR_IN &&
                    (ep.type == UsbConstants.USB_ENDPOINT_XFER_INT || ep.type == UsbConstants.USB_ENDPOINT_XFER_BULK)
                ) {
                    foundIn = ep
                } else if (ep.direction == UsbConstants.USB_DIR_OUT &&
                    (ep.type == UsbConstants.USB_ENDPOINT_XFER_INT || ep.type == UsbConstants.USB_ENDPOINT_XFER_BULK)
                ) {
                    foundOut = ep
                }
            }
            if (foundIn != null) {
                chosenIface = iface
                epIn = foundIn
                epOut = foundOut
                break
            }
        }
        if (chosenIface == null || epIn == null || !conn.claimInterface(chosenIface, true)) {
            conn.close()
            return
        }
        val kind = kindFromPid(dev.productId)
        val slot = nativeRegisterUsbDevice(
            hashKey("usb:${dev.deviceName}"),
            dev.vendorId,
            dev.productId,
            kind,
            epOut != null && kind != KIND_NSO_GAMECUBE,
            nameFromKind(kind)
        )
        if (slot < 0) {
            conn.releaseInterface(chosenIface)
            conn.close()
            return
        }
        val sess = UsbSession(
            deviceName = dev.deviceName,
            deviceKey = hashKey("usb:${dev.deviceName}"),
            vid = dev.vendorId,
            pid = dev.productId,
            kind = kind,
            connection = conn,
            iface = chosenIface,
            epIn = epIn,
            epOut = epOut,
            slot = slot
        )
        usbSessions[dev.deviceName] = sess
        usbBySlot[slot] = sess
        sess.readerThread = Thread({
            val buf = ByteArray(maxOf(epIn.maxPacketSize, 64))
            while (sess.active.get()) {
                val n = conn.bulkTransfer(epIn, buf, buf.size, 50)
                if (n >= 2) {
                    val reportId = buf[0].toInt() and 0xFF
                    val payload = buf.copyOfRange(1, n)
                    nativeOnReport(slot, reportId, payload)
                }
            }
        }, "Sw2UsbReader-$slot").apply {
            isDaemon = true
            start()
        }
        Log.info("[$TAG] Registered USB ${nameFromKind(kind)} on slot=$slot")
    }

    private fun closeUsbSession(sess: UsbSession) {
        sess.active.set(false)
        usbBySlot.remove(sess.slot)
        try {
            sess.readerThread?.join(150)
        } catch (_: InterruptedException) {
        }
        if (sess.slot >= 0) {
            nativeUnregisterDevice(sess.slot)
        }
        try {
            sess.connection.releaseInterface(sess.iface)
            sess.connection.close()
        } catch (_: Throwable) {
        }
    }

    private val usbReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            val dev: UsbDevice? = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                intent.getParcelableExtra(UsbManager.EXTRA_DEVICE, UsbDevice::class.java)
            } else {
                @Suppress("DEPRECATION")
                intent.getParcelableExtra(UsbManager.EXTRA_DEVICE)
            }
            dev ?: return
            if (!isSupportedUsbDevice(dev)) {
                return
            }
            when (intent.action) {
                UsbManager.ACTION_USB_DEVICE_ATTACHED -> scanConnectedUsbDevices()
                ACTION_USB_PERMISSION -> {
                    if (intent.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED, false)) {
                        openUsbDevice(dev)
                    }
                }
                UsbManager.ACTION_USB_DEVICE_DETACHED -> {
                    usbSessions.remove(dev.deviceName)?.let { closeUsbSession(it) }
                }
            }
        }
    }
}
