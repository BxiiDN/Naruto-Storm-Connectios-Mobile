package com.narutostorm.cm.game

import com.narutostorm.cm.Fixtures
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class ExeReadinessTest {
    private fun analyze(name: String): ExeReadiness {
        val b = Fixtures.bytes(name)
        return ExeReadinessAnalyzer.analyze(name, ByteArraySource(b), b.size.toLong())
    }

    @Test fun importsAndRuntimeCoverage() {
        val r = analyze("fixture_imports.exe")   // dibangun dari recomp/tests/guest/t_files.c
        assertTrue(r.is64Bit)
        val k32 = r.importsByDll.getValue("kernel32.dll")
        assertTrue("CreateFileA" in k32 && "HeapAlloc" in k32 && "ExitProcess" in k32)
        assertEquals(r.importCount, r.implementedImports)   // semua import uji sudah ada di runtime
        assertTrue(r.pdataFunctions > 0)
        assertTrue(r.subsystems.single().area.startsWith("Sistem"))
        assertTrue(r.protectionHints.toString() + r.sections, r.protectionHints.isEmpty())
        assertTrue(r.sections.any { it.executable && it.entropy != null })
    }

    @Test fun areasClassifyGameDlls() {
        assertEquals("Renderer Direct3D/DXGI", ExeReadinessAnalyzer.areaOf("D3D11.dll"))
        assertEquals("Input controller", ExeReadinessAnalyzer.areaOf("XINPUT1_3.dll"))
        assertEquals("Steamworks", ExeReadinessAnalyzer.areaOf("steam_api64.dll"))
        assertEquals("Audio", ExeReadinessAnalyzer.areaOf("XAudio2_9.dll"))
        assertEquals("Lainnya", ExeReadinessAnalyzer.areaOf("cri_ware_pc.dll"))
    }

    @Test fun entropyOfUniformAndConstantData() {
        val rnd = java.util.Random(7)
        val noisy = ByteArray(1 shl 20).also { rnd.nextBytes(it) }
        val flat = ByteArray(1 shl 20)
        val hNoisy = ExeReadinessAnalyzer.entropy(ByteArraySource(noisy), 1, noisy.size - 1L, noisy.size.toLong(), 16, 65536)!!
        val hFlat = ExeReadinessAnalyzer.entropy(ByteArraySource(flat), 1, flat.size - 1L, flat.size.toLong(), 16, 65536)!!
        assertTrue(hNoisy > 7.9)
        assertEquals(0.0, hFlat, 1e-9)
    }

    @Test fun noVersionFixtureHasNoImports() {
        val r = analyze("fixture_x64.exe")
        assertEquals(0, r.importCount)
    }
}

/** Daftar Kotlin IMPLEMENTED_KERNEL32 harus sama persis dengan registri shim di runtime C. */
class RuntimeShimSyncTest {
    @Test fun kotlinListMatchesCRegistry() {
        val src = listOf(File("../recomp/runtime/src/win32_kernel32.c"), File("recomp/runtime/src/win32_kernel32.c")).first { it.exists() }.readText()
        val registry = src.substringAfter("static const nscm_shim shims[] = {").substringBefore("};")
        val names = Regex("""K\((\w+)\)""").findAll(registry).map { it.groupValues[1] }.toSet()
        assertTrue(names.size > 50)
        assertEquals(names, ExeReadinessAnalyzer.IMPLEMENTED_KERNEL32)
    }
}
