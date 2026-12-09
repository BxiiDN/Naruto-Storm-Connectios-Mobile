package com.narutostorm.cm.gamepad

import android.Manifest
import android.annotation.SuppressLint
import android.bluetooth.BluetoothManager
import android.content.Context
import android.content.pm.PackageManager
import android.hardware.input.InputManager
import android.hardware.usb.UsbManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import com.narutostorm.cm.controls.VirtualInput
import com.narutostorm.cm.core.AppLog
import com.narutostorm.cm.core.AppPaths
import com.narutostorm.cm.core.JsonStore
import com.narutostorm.cm.core.StorageErrors
import com.narutostorm.cm.core.UiMessages
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import java.io.File

/**
 * Deteksi gamepad USB/Bluetooth melalui InputManager. Hanya perangkat dengan sumber
 * GAMEPAD/JOYSTICK yang dianggap gamepad (keyboard/mouse/headset Bluetooth diabaikan).
 */
class GamepadRepository(private val context: Context, paths: AppPaths, private val messages: UiMessages) :
    InputManager.InputDeviceListener {

    private val im = context.getSystemService(InputManager::class.java)
    private val store = JsonStore(File(paths.config, "gamepads.json"), GamepadConfig.serializer()) { GamepadConfig() }
    private val _profiles = MutableStateFlow(store.load())
    val profiles: StateFlow<GamepadConfig> = _profiles

    private val _devices = MutableStateFlow<List<GamepadInfo>>(emptyList())
    val devices: StateFlow<List<GamepadInfo>> = _devices
    private val _live = MutableStateFlow<Map<Int, LiveInput>>(emptyMap())
    val live: StateFlow<Map<Int, LiveInput>> = _live
    private val _keyEvents = MutableSharedFlow<Pair<Int, Int>>(extraBufferCapacity = 8) // deviceId, keyCode (ACTION_DOWN)
    val keyDowns: SharedFlow<Pair<Int, Int>> = _keyEvents

    /** Saat true (halaman tes/remap terbuka), event gamepad dikonsumsi agar tidak memicu navigasi. */
    @Volatile var captureMode: Boolean = false

    /** Ringkasan sesi tes untuk diagnostik. */
    val sessionLog = InputSessionLog()

    fun start() {
        im.registerInputDeviceListener(this, Handler(Looper.getMainLooper()))
        refreshAll()
    }

    fun refreshAll() {
        val now = System.currentTimeMillis()
        val current = im.inputDeviceIds.toList().mapNotNull { id: Int -> im.getInputDevice(id)?.takeIf { d -> isGamepad(d) }?.let { d -> describe(d, now) } }
        val ids = current.map { it.descriptor }.toSet()
        val gone = _devices.value.filter { it.descriptor !in ids }.map { it.copy(connected = false) }
        _devices.value = current + gone
        current.forEach { d -> sessionLog.deviceSeen(d) }
    }

    override fun onInputDeviceAdded(deviceId: Int) {
        im.getInputDevice(deviceId)?.takeIf { d -> isGamepad(d) }?.let { AppLog.i("Gamepad", "Terhubung: ${it.name}") }
        refreshAll()
    }

    override fun onInputDeviceRemoved(deviceId: Int) {
        _live.value = _live.value - deviceId
        refreshAll()
    }

    override fun onInputDeviceChanged(deviceId: Int) = refreshAll()

    private fun isGamepad(d: InputDevice): Boolean {
        if (d.isVirtual) return false
        val s = d.sources
        val gamepad = s and InputDevice.SOURCE_GAMEPAD == InputDevice.SOURCE_GAMEPAD
        val joystick = s and InputDevice.SOURCE_JOYSTICK == InputDevice.SOURCE_JOYSTICK
        return gamepad || (joystick && d.motionRanges.isNotEmpty())
    }

    private fun describe(d: InputDevice, now: Long): GamepadInfo {
        val axes = d.motionRanges.filter { it.source and InputDevice.SOURCE_CLASS_JOYSTICK != 0 }.map { it.axis }.distinct()
        val probe = ControllerProfile.DEFAULT_KEYMAP.keys.toIntArray()
        val has = d.hasKeys(*probe)
        val supported = probe.filterIndexed { i, _ -> has.getOrElse(i) { false } }
        return GamepadInfo(
            deviceId = d.id,
            name = d.name ?: "Gamepad",
            descriptor = d.descriptor ?: "dev-${d.id}",
            vendorId = d.vendorId,
            productId = d.productId,
            connection = connectionOf(d),
            connected = true,
            hasVibrator = runCatching { d.vibrator.hasVibrator() }.getOrDefault(false),
            axes = axes,
            supportedButtons = supported,
            lastSeen = now,
        )
    }

    // Izin BLUETOOTH_CONNECT diperiksa lewat hasBtConnect() dan SecurityException ditangani.
    @SuppressLint("MissingPermission")
    private fun connectionOf(d: InputDevice): ConnectionKind {
        val usb = context.getSystemService(UsbManager::class.java)
        if (usb?.deviceList?.values?.any { it.vendorId == d.vendorId && it.productId == d.productId } == true) return ConnectionKind.USB
        if (hasBtConnect()) {
            val bonded = try {
                context.getSystemService(BluetoothManager::class.java)?.adapter?.bondedDevices.orEmpty()
            } catch (_: SecurityException) {
                emptySet()
            }
            if (bonded.any { runCatching { it.name }.getOrNull()?.equals(d.name, ignoreCase = true) == true }) return ConnectionKind.BLUETOOTH
        }
        val external = runCatching { InputDevice::class.java.getMethod("isExternal").invoke(d) as Boolean }.getOrDefault(true)
        return if (external) ConnectionKind.EXTERNAL_UNKNOWN else ConnectionKind.BUILT_IN
    }

    fun hasBtConnect(): Boolean = Build.VERSION.SDK_INT < 31 ||
        context.checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) == PackageManager.PERMISSION_GRANTED

    // ---------------------------------------------------------------- event input
    private fun isGamepadEvent(source: Int) =
        source and InputDevice.SOURCE_GAMEPAD == InputDevice.SOURCE_GAMEPAD ||
            source and InputDevice.SOURCE_JOYSTICK == InputDevice.SOURCE_JOYSTICK ||
            source and InputDevice.SOURCE_DPAD == InputDevice.SOURCE_DPAD

    /** Dipanggil dari Activity.dispatchKeyEvent. Mengembalikan true jika event dikonsumsi. */
    fun onKeyEvent(e: KeyEvent): Boolean {
        if (!isGamepadEvent(e.source) || e.device?.let(::isGamepad) != true) return false
        val cur = _live.value[e.deviceId] ?: LiveInput()
        val pressed = when (e.action) {
            KeyEvent.ACTION_DOWN -> cur.pressedKeys + e.keyCode
            KeyEvent.ACTION_UP -> cur.pressedKeys - e.keyCode
            else -> cur.pressedKeys
        }
        _live.value = _live.value + (e.deviceId to cur.copy(pressedKeys = pressed, lastKey = KeyEvent.keyCodeToString(e.keyCode), eventCount = cur.eventCount + 1))
        if (e.action == KeyEvent.ACTION_DOWN && e.repeatCount == 0) {
            _keyEvents.tryEmit(e.deviceId to e.keyCode)
            val desc = e.device?.descriptor
            val mapped = desc?.let { profileFor(it, e.device?.name ?: "").inputFor(e.keyCode) }
            sessionLog.keyPressed(e.device?.name ?: "?", KeyEvent.keyCodeToString(e.keyCode), mapped)
        }
        return captureMode
    }

    /** Dipanggil dari Activity.dispatchGenericMotionEvent. */
    fun onMotionEvent(e: MotionEvent): Boolean {
        if (e.action != MotionEvent.ACTION_MOVE || !isGamepadEvent(e.source)) return false
        val dev = e.device ?: return false
        if (!isGamepad(dev)) return false
        val cur = _live.value[e.deviceId] ?: LiveInput()
        val axes = HashMap<Int, Float>()
        for (r in dev.motionRanges) {
            if (r.source and InputDevice.SOURCE_CLASS_JOYSTICK == 0) continue
            axes[r.axis] = e.getAxisValue(r.axis)
        }
        _live.value = _live.value + (e.deviceId to cur.copy(axes = axes, eventCount = cur.eventCount + 1))
        sessionLog.axisMoved(dev.name ?: "?", axes)
        return captureMode
    }

    // ---------------------------------------------------------------- profil
    fun profileFor(descriptor: String, name: String): ControllerProfile =
        _profiles.value.profiles.firstOrNull { it.descriptor == descriptor } ?: ControllerProfile(descriptor, name)

    fun saveProfile(p: ControllerProfile) {
        val others = _profiles.value.profiles.filterNot { it.descriptor == p.descriptor }
        persist(GamepadConfig(others + p))
    }

    fun resetProfile(descriptor: String) = persist(GamepadConfig(_profiles.value.profiles.filterNot { it.descriptor == descriptor }))

    fun mapped(deviceId: Int, descriptor: String, name: String): Set<VirtualInput> {
        val p = profileFor(descriptor, name)
        return _live.value[deviceId]?.pressedKeys.orEmpty().mapNotNull(p::inputFor).toSet()
    }

    private fun persist(c: GamepadConfig) {
        _profiles.value = c
        try {
            store.save(c)
        } catch (e: Exception) {
            messages.post("Profil controller gagal disimpan: ${StorageErrors.friendly(e)}")
        }
    }
}
