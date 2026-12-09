package com.narutostorm.cm.gamepad

import android.annotation.SuppressLint
import android.bluetooth.BluetoothClass
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothManager
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Build
import com.narutostorm.cm.core.AppLog
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow

enum class BtGuess(val label: String) {
    GAMEPAD("Kemungkinan gamepad/joystick"),
    OTHER_INPUT("Perangkat input lain (keyboard/mouse)"),
    NOT_GAMEPAD("Bukan gamepad"),
    UNKNOWN("Jenis tidak diketahui"),
}

data class BtDeviceItem(val address: String, val name: String, val guess: BtGuess, val bonded: Boolean, val bonding: Boolean)

data class BtState(
    val adapterPresent: Boolean = true,
    val enabled: Boolean = false,
    val discovering: Boolean = false,
    val devices: List<BtDeviceItem> = emptyList(),
    val message: String? = null,
)

/**
 * Pencarian & pairing Bluetooth memakai API Android resmi (BLUETOOTH_SCAN/CONNECT).
 * Kelas perangkat hanya PERKIRAAN; perangkat baru dianggap gamepad setelah muncul
 * sebagai InputDevice bersumber GAMEPAD/JOYSTICK (lihat GamepadRepository).
 */
@SuppressLint("MissingPermission") // Pemanggil memastikan izin sudah diberikan (hasPermissions()).
class BluetoothPairing(private val context: Context) {
    private val adapter = context.getSystemService(BluetoothManager::class.java)?.adapter
    private val _state = MutableStateFlow(BtState(adapterPresent = adapter != null))
    val state: StateFlow<BtState> = _state
    private var registered = false
    private val found = LinkedHashMap<String, BtDeviceItem>()

    private val receiver = object : BroadcastReceiver() {
        override fun onReceive(c: Context, i: Intent) {
            when (i.action) {
                BluetoothDevice.ACTION_FOUND -> {
                    val d = i.parcelableDevice() ?: return
                    found[d.address] = item(d)
                    publish()
                }
                BluetoothDevice.ACTION_BOND_STATE_CHANGED -> {
                    val d = i.parcelableDevice() ?: return
                    found[d.address] = item(d)
                    val st = i.getIntExtra(BluetoothDevice.EXTRA_BOND_STATE, BluetoothDevice.BOND_NONE)
                    if (st == BluetoothDevice.BOND_BONDED) {
                        _state.value = _state.value.copy(message = "Terpasang: ${d.name ?: d.address}. Jika ini gamepad, ia akan muncul di daftar controller.")
                    }
                    publish()
                }
                android.bluetooth.BluetoothAdapter.ACTION_DISCOVERY_FINISHED -> publish(discovering = false)
                android.bluetooth.BluetoothAdapter.ACTION_STATE_CHANGED -> refreshBonded()
            }
        }
    }

    fun requiredPermissions(): Array<String> =
        if (Build.VERSION.SDK_INT >= 31) arrayOf(android.Manifest.permission.BLUETOOTH_SCAN, android.Manifest.permission.BLUETOOTH_CONNECT)
        else arrayOf(android.Manifest.permission.ACCESS_FINE_LOCATION)

    fun hasPermissions(): Boolean = requiredPermissions().all {
        context.checkSelfPermission(it) == android.content.pm.PackageManager.PERMISSION_GRANTED
    }

    fun attach() {
        if (registered || adapter == null) return
        val f = IntentFilter().apply {
            addAction(BluetoothDevice.ACTION_FOUND)
            addAction(BluetoothDevice.ACTION_BOND_STATE_CHANGED)
            addAction(android.bluetooth.BluetoothAdapter.ACTION_DISCOVERY_FINISHED)
            addAction(android.bluetooth.BluetoothAdapter.ACTION_STATE_CHANGED)
        }
        if (Build.VERSION.SDK_INT >= 33) context.registerReceiver(receiver, f, Context.RECEIVER_EXPORTED)
        else context.registerReceiver(receiver, f)
        registered = true
        refreshBonded()
    }

    fun detach() {
        if (!registered) return
        stopDiscovery()
        runCatching { context.unregisterReceiver(receiver) }
        registered = false
    }

    fun refreshBonded() {
        if (adapter == null) return
        if (!hasPermissions()) {
            _state.value = _state.value.copy(enabled = adapter.isEnabled, message = "Izin Bluetooth belum diberikan.")
            return
        }
        try {
            adapter.bondedDevices.orEmpty().forEach { found[it.address] = item(it) }
        } catch (e: SecurityException) {
            AppLog.w("BT", "bondedDevices ditolak", e)
        }
        publish()
    }

    fun startDiscovery(): Boolean {
        if (adapter == null || !hasPermissions()) return false
        if (!adapter.isEnabled) {
            _state.value = _state.value.copy(enabled = false, message = "Bluetooth mati. Nyalakan terlebih dahulu.")
            return false
        }
        found.entries.removeIf { !it.value.bonded }
        val ok = try {
            if (adapter.isDiscovering) adapter.cancelDiscovery()
            adapter.startDiscovery()
        } catch (e: SecurityException) {
            false
        }
        publish(discovering = ok, msg = if (ok) "Mencari perangkat… Aktifkan mode pairing pada controller." else "Pencarian gagal dimulai.")
        return ok
    }

    fun stopDiscovery() {
        try {
            if (adapter?.isDiscovering == true) adapter.cancelDiscovery()
        } catch (_: SecurityException) {
        }
        publish(discovering = false)
    }

    fun pair(address: String): Boolean {
        val d = try { adapter?.getRemoteDevice(address) } catch (_: IllegalArgumentException) { null } ?: return false
        stopDiscovery()
        val ok = try { d.createBond() } catch (e: SecurityException) { false }
        found[address] = item(d)
        publish(msg = if (ok) "Memasangkan ${d.name ?: address}… konfirmasi di dialog sistem bila muncul." else "Pairing tidak dapat dimulai.")
        return ok
    }

    private fun item(d: BluetoothDevice): BtDeviceItem {
        val name = try { d.name } catch (_: SecurityException) { null } ?: d.address
        val bond = try { d.bondState } catch (_: SecurityException) { BluetoothDevice.BOND_NONE }
        val cls = try { d.bluetoothClass } catch (_: SecurityException) { null }
        return BtDeviceItem(d.address, name, guess(cls?.majorDeviceClass, cls?.deviceClass), bond == BluetoothDevice.BOND_BONDED, bond == BluetoothDevice.BOND_BONDING)
    }

    private fun publish(discovering: Boolean = _state.value.discovering, msg: String? = _state.value.message) {
        _state.value = BtState(
            adapterPresent = adapter != null,
            enabled = adapter?.isEnabled == true,
            discovering = discovering,
            devices = found.values.sortedWith(compareBy({ it.guess != BtGuess.GAMEPAD }, { !it.bonded }, { it.name })),
            message = msg,
        )
    }

    companion object {
        /** Perkiraan dari Class of Device. Peripheral minor: 0x04 joystick, 0x08 gamepad. */
        fun guess(major: Int?, deviceClass: Int?): BtGuess {
            if (major == null || deviceClass == null) return BtGuess.UNKNOWN
            if (major == BluetoothClass.Device.Major.PERIPHERAL) {
                val minor = deviceClass and 0x3C
                return if (minor == 0x04 || minor == 0x08) BtGuess.GAMEPAD else BtGuess.OTHER_INPUT
            }
            if (major == BluetoothClass.Device.Major.UNCATEGORIZED) return BtGuess.UNKNOWN
            return BtGuess.NOT_GAMEPAD
        }
    }
}

@Suppress("DEPRECATION")
private fun Intent.parcelableDevice(): BluetoothDevice? =
    if (Build.VERSION.SDK_INT >= 33) getParcelableExtra(BluetoothDevice.EXTRA_DEVICE, BluetoothDevice::class.java)
    else getParcelableExtra(BluetoothDevice.EXTRA_DEVICE)
