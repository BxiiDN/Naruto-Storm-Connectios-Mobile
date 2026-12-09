package com.narutostorm.cm.game

import com.narutostorm.cm.Fixtures
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class PeParserTest {
    private fun parse(name: String): PeInfo { val b = Fixtures.bytes(name); return PeParser.parse(ByteArraySource(b), b.size.toLong()) }

    @Test fun readsVersionInfoFromRealPe() {
        val pe = parse("fixture_x64.exe")
        assertEquals("x86-64", pe.machine)
        assertTrue(pe.is64Bit)
        assertEquals("Windows GUI", pe.subsystem)
        assertFalse(pe.isDll)
        assertEquals("1.0.3.7", pe.fileVersion)
        assertEquals("1.0.3.0", pe.productVersion)
        assertEquals("Fixture Game", pe.productName)
        assertEquals("NSCM Test Fixture", pe.strings["CompanyName"])
        assertEquals("1.03", pe.bestVersion)
    }

    @Test fun peWithoutResourcesHasNoVersion() {
        val pe = parse("fixture_x86_noversion.exe")
        assertEquals("x86 (32-bit)", pe.machine)
        assertFalse(pe.is64Bit)
        assertEquals("Windows Console", pe.subsystem)
        assertNull(pe.bestVersion)
        assertTrue(pe.strings.isEmpty())
    }

    @Test(expected = PeFormatException::class) fun rejectsNonPe() {
        val b = "hello, not an exe".toByteArray().copyOf(128)
        PeParser.parse(ByteArraySource(b), b.size.toLong())
    }

    @Test(expected = PeFormatException::class) fun rejectsTruncatedPe() {
        val full = Fixtures.bytes("fixture_x64.exe")
        val b = full.copyOf(0x50)
        PeParser.parse(ByteArraySource(b), b.size.toLong())
    }

    @Test fun corruptResourceDoesNotCrash() {
        val b = Fixtures.bytes("fixture_x64.exe")
        // Rusak seluruh bagian setelah header: parser tetap mengembalikan info header tanpa versi atau melempar PeFormatException.
        for (i in 0x400 until b.size) b[i] = 0xFF.toByte()
        val r = runCatching { PeParser.parse(ByteArraySource(b), b.size.toLong()) }
        assertTrue(r.isSuccess || r.exceptionOrNull() is PeFormatException)
    }

    @Test fun versionInfoGarbageIsIgnored() {
        val (f, p, s) = PeParser.parseVersionInfo(ByteArray(40) { 7 })
        assertNull(f); assertNull(p); assertTrue(s.isEmpty())
    }
}
