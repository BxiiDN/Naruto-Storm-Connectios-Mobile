package com.narutostorm.cm.integration

import android.content.Context
import android.net.Uri
import androidx.test.core.app.ApplicationProvider
import androidx.test.ext.junit.runners.AndroidJUnit4
import com.narutostorm.cm.Fixtures
import com.narutostorm.cm.core.AppPaths
import com.narutostorm.cm.core.StorageException
import com.narutostorm.cm.core.AppJson
import com.narutostorm.cm.driver.DriverPackageValidator
import com.narutostorm.cm.driver.DriverRepository
import com.narutostorm.cm.driver.InstalledDriver
import com.narutostorm.cm.driver.IssueLevel
import com.narutostorm.cm.driver.ValidationIssue
import com.narutostorm.cm.mods.ModRepository
import com.narutostorm.cm.saves.SaveRepository
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.annotation.Config
import java.io.File
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

/** Alur data nyata (impor, backup, restore, mods, driver) dengan Android API dari Robolectric. */
@RunWith(AndroidJUnit4::class)
@Config(sdk = [34])
class RepositoriesTest {
    private lateinit var ctx: Context
    private lateinit var paths: AppPaths
    private lateinit var work: File

    @Before fun setUp() {
        ctx = ApplicationProvider.getApplicationContext()
        paths = AppPaths(ctx).also { it.ensure() }
        work = File(ctx.cacheDir, "test-input").apply { deleteRecursively(); mkdirs() }
    }

    private fun file(name: String, bytes: ByteArray) = File(work, name).apply { parentFile?.mkdirs(); writeBytes(bytes) }
    private fun zip(name: String, vararg entries: Pair<String, ByteArray>) = File(work, name).apply {
        ZipOutputStream(outputStream()).use { z -> entries.forEach { (n, b) -> z.putNextEntry(ZipEntry(n)); z.write(b); z.closeEntry() } }
    }
    private val File.uri: Uri get() = Uri.fromFile(this)

    @Test fun savesImportBacksUpBeforeReplaceAndRestores() = runBlocking {
        val repo = SaveRepository(ctx, paths)
        val id = repo.active.id
        repo.importFiles(id, listOf(file("Slot01.sav", byteArrayOf(1, 1, 1)).uri))
        assertTrue(repo.listBackups(id).isEmpty()) // tidak ada yang diganti
        val files = repo.listFiles(id)
        assertEquals(listOf("Slot01.sav"), files.map { it.path })
        assertEquals("Belum diverifikasi", files.single().status.label)

        // Mengganti file yang sama -> backup otomatis lebih dulu.
        val msg = repo.importFiles(id, listOf(file("Slot01.sav", byteArrayOf(2, 2, 2, 2)).uri))
        assertTrue(msg, msg.contains("Backup"))
        val backups = repo.listBackups(id)
        assertEquals(1, backups.size)
        assertEquals(4L, repo.listFiles(id).single().size)

        // Restore mengembalikan isi lama dan mencadangkan kondisi sekarang.
        repo.restore(backups.single())
        assertArrayEquals(byteArrayOf(1, 1, 1), File(repo.profileDir(id), "Slot01.sav").readBytes())
        assertEquals(2, repo.listBackups(id).size)

        // ZIP berbahaya ditolak tanpa mengubah isi.
        val bad = zip("bad.zip", "../escape.sav" to byteArrayOf(9))
        val r = runCatching { repo.importZip(id, bad.uri) }
        assertTrue(r.exceptionOrNull() is StorageException)
        assertArrayEquals(byteArrayOf(1, 1, 1), File(repo.profileDir(id), "Slot01.sav").readBytes())

        // Arsip bukan ZIP ditolak.
        assertTrue(runCatching { repo.importZip(id, file("x.rar", "Rar!\u001a\u0007".toByteArray()).uri) }.exceptionOrNull() is StorageException)

        // Hapus file -> backup dulu.
        val before = repo.listBackups(id).size
        repo.deleteFile(id, "Slot01.sav")
        assertTrue(repo.listFiles(id).isEmpty())
        assertEquals(before + 1, repo.listBackups(id).size)
    }

    @Test fun modsImportStoresSeparatelyAndDetectsConflicts() = runBlocking {
        val repo = ModRepository(ctx, paths)
        repo.reload()
        val a = zip("ModA.zip", "ModA/mod.json" to """{"name":"Kostum A","version":"1.0","author":"x"}""".toByteArray(),
            "ModA/data/char.xfbin" to byteArrayOf(1), "ModA/d3d11.dll" to byteArrayOf(0x4D, 0x5A))
        val msg = repo.import(a.uri)
        assertTrue(msg, msg.contains("tidak akan dijalankan"))
        repo.import(zip("ModB.zip", "data/char.xfbin" to byteArrayOf(2)).uri)
        val st = repo.state.value
        assertEquals(2, st.mods.size)
        val ma = st.mods.first { it.meta.name == "Kostum A" }
        assertEquals(listOf("d3d11.dll"), ma.meta.blockedExecutables)
        assertFalse(ma.enabled) // impor selalu nonaktif
        assertTrue(ma.dir.path.startsWith(paths.modStore.path))
        assertFalse(File(ma.dir, "files/d3d11.dll").canExecute())
        assertTrue(st.conflicts.isEmpty())

        st.mods.forEach { repo.setEnabled(it.meta.id, true) }
        val c = repo.state.value.conflicts
        assertEquals(1, c.size)
        assertEquals("data/char.xfbin", c.single().path)
        assertEquals(repo.state.value.mods.last().meta.id, c.single().winnerId)
        // Ubah urutan -> pemenang ikut berubah.
        repo.move(repo.state.value.mods.last().meta.id, -1)
        assertEquals(repo.state.value.mods.last().meta.id, repo.state.value.conflicts.single().winnerId)

        // Arsip rusak ditolak.
        assertTrue(runCatching { repo.import(file("broken.zip", byteArrayOf(0x50, 0x4B, 3, 4, 0, 0)).uri) }.exceptionOrNull() is StorageException)
        assertEquals(2, repo.state.value.mods.size)
    }

    @Test fun driverImportValidatesAndInstalls() = runBlocking {
        val repo = DriverRepository(ctx, paths)
        repo.reload()
        val meta = """{"schemaVersion":1,"name":"Turnip","description":"uji","author":"t","packageVersion":"1","vendor":"Mesa",
            "driverVersion":"24.2.0","minApi":28,"libraryName":"vulkan.ad07XX.so"}"""
        val ok = repo.import(zip("turnip.zip", "meta.json" to meta.toByteArray(), "vulkan.ad07XX.so" to Fixtures.bytes("fixture_icd_arm64.elf")).uri)
        val inst = assertNotNull(ok.installed).let { ok.installed!! }
        assertTrue(File(repo.dirOf(inst.id), "vulkan.ad07XX.so").exists())
        assertEquals(1, repo.state.value.installed.size)
        repo.setActive(inst.id)
        assertEquals(inst.id, repo.active()?.id)

        val bad = repo.import(zip("arm32.zip", "meta.json" to meta.toByteArray(), "vulkan.ad07XX.so" to Fixtures.bytes("fixture_icd_arm32.elf")).uri)
        assertNull(bad.installed)
        assertFalse(bad.validation.isValid)
        assertEquals(1, repo.state.value.installed.size)

        repo.delete(inst.id)
        assertTrue(repo.state.value.installed.isEmpty())
        assertEquals(DriverRepository.SYSTEM_ID, repo.state.value.activeId)
        assertFalse(repo.dirOf(inst.id).exists())
    }

    @Test fun driverInstalledWithOldRulesIsRevalidated() = runBlocking {
        val repo = DriverRepository(ctx, paths)
        repo.reload()
        val meta = """{"schemaVersion":1,"name":"Turnip","description":"uji","author":"t","packageVersion":"1","vendor":"Mesa",
            "driverVersion":"24.1.0","minApi":28,"libraryName":"vulkan.ad07XX.so"}"""
        val inst = repo.import(zip("t.zip", "meta.json" to meta.toByteArray(), "vulkan.ad07XX.so" to Fixtures.bytes("fixture_icd_arm64.elf")).uri).installed!!
        assertEquals(DriverPackageValidator.VERSION, inst.validatorVersion)

        // Simulasikan installed.json dari versi lama: peringatan palsu dan tanpa validatorVersion.
        val json = File(repo.dirOf(inst.id), "installed.json")
        val stale = inst.copy(
            validation = inst.validation.copy(issues = inst.validation.issues + ValidationIssue(IssueLevel.WARNING, "tidak mengekspor HAL_MODULE_INFO_SYM")),
            validatorVersion = 1,
        )
        json.setWritable(true, true)
        json.writeText(AppJson.encodeToString(InstalledDriver.serializer(), stale))
        json.setWritable(false, false)

        repo.reload()
        val now = repo.state.value.installed.single()
        assertEquals(DriverPackageValidator.VERSION, now.validatorVersion)
        assertTrue(now.validation.issues.toString(), now.validation.issues.none { "HAL_MODULE_INFO_SYM" in it.message })
        assertEquals(DriverPackageValidator.VERSION, AppJson.decodeFromString(InstalledDriver.serializer(), json.readText()).validatorVersion)
        assertFalse(json.canWrite())
    }
}
