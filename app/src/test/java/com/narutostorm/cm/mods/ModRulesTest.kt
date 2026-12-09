package com.narutostorm.cm.mods

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ModRulesTest {
    @Test fun lastEnabledModWins() {
        val c = ModRules.conflicts(listOf(
            "a" to listOf("data/Char.xfbin", "data/x.cpk"),
            "b" to listOf("DATA\\char.xfbin"),
            "c" to listOf("/data/char.xfbin", "other.txt"),
        ))
        assertEquals(1, c.size)
        assertEquals("data/char.xfbin", c[0].path)
        assertEquals(listOf("a", "b", "c"), c[0].modIds)
        assertEquals("c", c[0].winnerId)
    }

    @Test fun noConflictsForDistinctPaths() {
        assertTrue(ModRules.conflicts(listOf("a" to listOf("x"), "b" to listOf("y"))).isEmpty())
        // Duplikat di dalam satu mod bukan konflik.
        assertTrue(ModRules.conflicts(listOf("a" to listOf("x", "X"))).isEmpty())
    }

    @Test fun metadataLocation() {
        assertEquals("mod.json", ModRules.findMetadata(listOf("mod.json", "data/a.cpk")))
        assertEquals("MyMod/modinfo.json", ModRules.findMetadata(listOf("MyMod/modinfo.json", "MyMod/data/a.cpk")))
        assertNull(ModRules.findMetadata(listOf("a/b/mod.json")))
        assertNull(ModRules.findMetadata(listOf("readme.txt")))
    }

    @Test fun executablesAreBlocked() {
        assertTrue(ModRules.isBlocked("bin/d3d11.DLL"))
        assertTrue(ModRules.isBlocked("loader.exe"))
        assertTrue(ModRules.isBlocked("plugin.asi"))
        assertFalse(ModRules.isBlocked("data/char.xfbin"))
    }
}
