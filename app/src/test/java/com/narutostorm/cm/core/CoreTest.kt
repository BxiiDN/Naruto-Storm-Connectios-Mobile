package com.narutostorm.cm.core

import kotlinx.serialization.Serializable
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.ByteArrayInputStream
import java.io.File
import java.util.zip.ZipEntry
import java.util.zip.ZipException
import java.util.zip.ZipOutputStream

class CoreTest {
    @get:Rule val tmp = TemporaryFolder()

    @Test fun safePaths() {
        assertEquals("a/b.txt", ZipUtil.safePath("a\\b.txt"))
        assertEquals("a/b.txt", ZipUtil.safePath("./a//b.txt"))
        assertNull(ZipUtil.safePath("../evil"))
        assertNull(ZipUtil.safePath("a/../../evil"))
        assertNull(ZipUtil.safePath("/etc/passwd"))
        assertNull(ZipUtil.safePath("C:/Windows/x.dll"))
        assertNull(ZipUtil.safePath("a\u0000b"))
        assertNull(ZipUtil.safePath(""))
    }

    @Test fun archiveTypes() {
        assertEquals(ArchiveType.ZIP, ZipUtil.detectType(byteArrayOf(0x50, 0x4B, 0x03, 0x04)))
        assertEquals(ArchiveType.SEVEN_ZIP, ZipUtil.detectType(byteArrayOf(0x37, 0x7A, 0xBC.toByte(), 0xAF.toByte(), 0x27, 0x1C)))
        assertEquals(ArchiveType.RAR, ZipUtil.detectType("Rar!".toByteArray()))
        assertEquals(ArchiveType.GZIP, ZipUtil.detectType(byteArrayOf(0x1F, 0x8B.toByte())))
        assertEquals(ArchiveType.UNKNOWN, ZipUtil.detectType(byteArrayOf()))
    }

    private fun zip(vararg entries: Pair<String, ByteArray>): File {
        val f = tmp.newFile()
        ZipOutputStream(f.outputStream()).use { z -> entries.forEach { (n, b) -> z.putNextEntry(ZipEntry(n)); z.write(b); z.closeEntry() } }
        return f
    }

    @Test fun inspectFlagsUnsafeEntries() {
        val z = zip("ok/a.txt" to "a".toByteArray(), "../evil.txt" to "x".toByteArray())
        val i = ZipUtil.inspect(z)
        assertEquals(listOf("../evil.txt"), i.unsafePaths)
        assertEquals(1, i.items.count { !it.isDirectory })
    }

    @Test fun extractSkipsTraversalAndKeepsContent() {
        val z = zip("ok/a.txt" to "hello".toByteArray(), "../evil.txt" to "x".toByteArray())
        val dest = tmp.newFolder("out")
        ZipUtil.extract(z, dest, { it })
        assertEquals("hello", File(dest, "ok/a.txt").readText())
        assertTrue(!File(dest.parentFile, "evil.txt").exists())
    }

    @Test(expected = ZipException::class) fun corruptArchiveFails() {
        val z = zip("a.bin" to ByteArray(4096) { it.toByte() })
        val b = z.readBytes()
        // Rusak data terkompresi (setelah header lokal 30 + nama 5 byte).
        for (i in 40 until 80) b[i] = (b[i].toInt() xor 0x5A).toByte()
        z.writeBytes(b)
        ZipUtil.extract(z, tmp.newFolder("bad"), { it })
    }

    @Test fun zipDirectoryRoundTrip() {
        val src = tmp.newFolder("src")
        File(src, "x/y.sav").apply { parentFile.mkdirs(); writeBytes(byteArrayOf(1, 2, 3)) }
        val out = tmp.newFile("o.zip")
        val n = out.outputStream().use { ZipUtil.zipDirectory(src, it) }
        assertEquals(1, n)
        assertArrayEquals(byteArrayOf(1, 2, 3), ZipUtil.readEntry(out, "x/y.sav"))
    }

    @Test fun readLimitedStopsAtLimit() {
        assertEquals(10, readLimited(ByteArrayInputStream(ByteArray(100)), 10).size)
        assertEquals(5, readLimited(ByteArrayInputStream(ByteArray(5)), 10).size)
    }

    @Test fun fileNames() {
        assertEquals("Save_01.sav", safeFileName("Save_01.sav"))
        assertTrue(!safeFileName("../../a/b.sav").contains('/'))
    }

    @Serializable data class Cfg(val a: Int = 1, val b: String = "x")

    @Test fun jsonStoreRecoversFromCorruptFile() {
        val f = File(tmp.root, "cfg/c.json")
        val store = JsonStore(f, Cfg.serializer()) { Cfg() }
        assertEquals(Cfg(), store.load())
        store.save(Cfg(5, "y"))
        assertEquals(Cfg(5, "y"), JsonStore(f, Cfg.serializer()) { Cfg() }.load())
        f.writeText("{ rusak")
        val s2 = JsonStore(f, Cfg.serializer()) { Cfg() }
        assertEquals(Cfg(), s2.load())
        assertNotNull(s2.lastLoadError)
        assertTrue(f.parentFile!!.listFiles()!!.any { it.name.startsWith("c.json.corrupt") })
    }
}
