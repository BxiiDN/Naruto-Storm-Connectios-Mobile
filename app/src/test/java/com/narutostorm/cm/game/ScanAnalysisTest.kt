package com.narutostorm.cm.game

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ScanAnalysisTest {
    private fun pe(gui: Boolean = true, dll: Boolean = false) =
        PeInfo("x86-64", true, if (gui) "Windows GUI" else "Windows Console", dll, 0)

    @Test fun categories() {
        assertEquals(FileCategory.EXECUTABLE, FileCategory.of("NSUNSC.EXE"))
        assertEquals(FileCategory.LIBRARY, FileCategory.of("steam_api64.dll"))
        assertEquals(FileCategory.GAME_DATA, FileCategory.of("data/stage.cpk"))
        assertEquals(FileCategory.VIDEO, FileCategory.of("movie/op.usm"))
        assertEquals(FileCategory.AUDIO, FileCategory.of("sound.awb"))
        assertEquals(FileCategory.OTHER, FileCategory.of("README"))
        assertEquals(FileCategory.OTHER, FileCategory.of("trailing."))
    }

    @Test fun helperExesAreNotMain() {
        assertTrue(ScanAnalysis.isHelperExe("_CommonRedist/vcredist_x64.exe"))
        assertTrue(ScanAnalysis.isHelperExe("unins000.exe"))
        assertFalse(ScanAnalysis.isHelperExe("NSUNSC.exe"))
        val main = ExeInfo("NSUNSC.exe", 50_000_000, pe())
        val helper = ExeInfo("UnityCrashHandler64.exe", 90_000_000, pe())
        val console = ExeInfo("tool.exe", 99_000_000, pe(gui = false))
        assertEquals(main, ScanAnalysis.pickMainExe(listOf(helper, console, main)))
    }

    @Test fun exeNameAloneIsNotEnough() {
        // File bernama .exe yang bukan PE valid tidak dihitung sebagai executable.
        val fake = ExeInfo("NSUNSC.exe", 10, pe = null, error = "Bukan file PE")
        assertNull(ScanAnalysis.pickMainExe(listOf(fake)))
        assertEquals(GameFileStatus.NO_EXECUTABLE, ScanAnalysis.status(5, listOf(fake)))
        assertEquals(GameFileStatus.FOLDER_EMPTY, ScanAnalysis.status(0, emptyList()))
        assertEquals(GameFileStatus.FILES_FOUND, ScanAnalysis.status(5, listOf(ExeInfo("a.exe", 1, pe()))))
    }

    @Test fun categorizeSums() {
        val files = listOf(
            ScanFile("a.cpk", 10, 0, FileCategory.GAME_DATA), ScanFile("b.cpk", 5, 0, FileCategory.GAME_DATA),
            ScanFile("c.exe", 7, 0, FileCategory.EXECUTABLE),
        )
        val m = ScanAnalysis.categorize(files)
        assertEquals(CategoryStat(2, 15), m[FileCategory.GAME_DATA])
        assertEquals(CategoryStat(1, 7), m[FileCategory.EXECUTABLE])
    }
}
