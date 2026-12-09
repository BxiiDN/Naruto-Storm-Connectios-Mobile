package com.narutostorm.cm.driver

import com.narutostorm.cm.Fixtures
import com.narutostorm.cm.game.ByteArraySource
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test

class DriverValidationTest {
    private val arm64 = Fixtures.bytes("fixture_icd_arm64.elf")
    private val arm32 = Fixtures.bytes("fixture_icd_arm32.elf")
    private val arm64NoHal = Fixtures.bytes("fixture_icd_arm64_nohmi.elf")

    private class MapPackage(val data: Map<String, ByteArray>) : PackageContents {
        override val files: Map<String, Long> get() = data.mapValues { it.value.size.toLong() }
        override fun read(path: String, maxBytes: Int) = data.getValue(path)
    }

    private fun meta(lib: String = "vulkan.turnip.so", minApi: Int = 28, vendor: String = "Mesa", ver: String = "24.1.0") = """
        {"schemaVersion":1,"name":"Turnip uji","description":"fixture","author":"test","packageVersion":"1",
         "vendor":"$vendor","driverVersion":"$ver","minApi":$minApi,"libraryName":"$lib"}
    """.trimIndent().toByteArray()

    private fun errors(v: DriverValidation) = v.issues.filter { it.level == IssueLevel.ERROR }

    @Test fun elfArm64() {
        val e = ElfInspector.inspect(ByteArraySource(arm64), arm64.size.toLong())
        assertTrue(e.is64Bit); assertTrue(e.isAarch64); assertTrue(e.isSharedObject)
        assertEquals("vulkan.fixture.so", e.soname)
        assertTrue("libc.so" in e.needed)
        val ex = assertNotNull(e.exportsFound).let { e.exportsFound!! }
        assertTrue("vk_icdGetInstanceProcAddr" in ex)
        assertTrue("HMI" in ex)
        assertFalse("HAL_MODULE_INFO_SYM" in ex)
        assertTrue(e.maxLoadAlign >= 16384)
    }

    @Test fun elfArm32IsNotArm64() {
        val e = ElfInspector.inspect(ByteArraySource(arm32), arm32.size.toLong())
        assertFalse(e.is64Bit); assertFalse(e.isAarch64)
    }

    @Test(expected = ElfFormatException::class) fun notElf() {
        ElfInspector.inspect(ByteArraySource(ByteArray(64)), 64)
    }

    @Test fun validPackageInSubfolder() {
        val v = DriverPackageValidator.validate(MapPackage(mapOf("turnip/meta.json" to meta(), "turnip/vulkan.turnip.so" to arm64)), 34)
        assertTrue(errors(v).toString(), v.isValid)
        assertEquals("turnip/", v.rootPrefix)
        assertEquals("Mesa", v.meta?.vendor)
        assertEquals(1, v.libraries.size)
    }

    private fun warnings(v: DriverValidation) = v.issues.filter { it.level == IssueLevel.WARNING }

    @Test fun halSymbolPresentGivesNoExportWarning() {
        val v = DriverPackageValidator.validate(MapPackage(mapOf("meta.json" to meta(), "vulkan.turnip.so" to arm64)), 34)
        assertTrue(errors(v).toString(), v.isValid)
        assertTrue(warnings(v).toString(), warnings(v).none { "HMI" in it.message || "ProcAddr" in it.message })
    }

    @Test fun missingHalSymbolWarns() {
        val v = DriverPackageValidator.validate(MapPackage(mapOf("meta.json" to meta(), "vulkan.turnip.so" to arm64NoHal)), 34)
        assertTrue(errors(v).toString(), v.isValid)
        assertTrue(warnings(v).toString(), warnings(v).any { "\"HMI\"" in it.message })
    }

    @Test fun missingMeta() {
        val v = DriverPackageValidator.validate(MapPackage(mapOf("vulkan.turnip.so" to arm64)), 34)
        assertFalse(v.isValid)
    }

    @Test fun invalidJson() {
        val v = DriverPackageValidator.validate(MapPackage(mapOf("meta.json" to "{nope".toByteArray(), "vulkan.turnip.so" to arm64)), 34)
        assertFalse(v.isValid)
    }

    @Test fun rejects32BitLibrary() {
        val v = DriverPackageValidator.validate(MapPackage(mapOf("meta.json" to meta(), "vulkan.turnip.so" to arm32)), 34)
        assertFalse(v.isValid)
        assertTrue(errors(v).any { "ARM64" in it.message })
    }

    @Test fun rejectsTooNewMinApi() {
        val v = DriverPackageValidator.validate(MapPackage(mapOf("meta.json" to meta(minApi = 35), "vulkan.turnip.so" to arm64)), 34)
        assertFalse(v.isValid)
        assertTrue(errors(v).any { "API 35" in it.message })
    }

    @Test fun rejectsMissingMainLibrary() {
        val v = DriverPackageValidator.validate(MapPackage(mapOf("meta.json" to meta(lib = "vulkan.other.so"), "vulkan.turnip.so" to arm64)), 34)
        assertFalse(v.isValid)
    }

    @Test fun rejectsPathInLibraryName() {
        val v = DriverPackageValidator.validate(MapPackage(mapOf("meta.json" to meta(lib = "../evil.so"), "vulkan.turnip.so" to arm64)), 34)
        assertFalse(v.isValid)
    }

    @Test fun unknownVendorIsWarningOnly() {
        val v = DriverPackageValidator.validate(MapPackage(mapOf("meta.json" to meta(vendor = "Other", ver = "abc"), "vulkan.turnip.so" to arm64)), 34)
        assertTrue(v.isValid)
        assertEquals(2, v.issues.count { it.level == IssueLevel.WARNING })
    }

    @Test fun garbageSoIsError() {
        val v = DriverPackageValidator.validate(MapPackage(mapOf("meta.json" to meta(), "vulkan.turnip.so" to ByteArray(100))), 34)
        assertFalse(v.isValid)
    }
}
