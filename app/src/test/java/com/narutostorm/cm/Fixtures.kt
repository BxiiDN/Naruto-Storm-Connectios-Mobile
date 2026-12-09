package com.narutostorm.cm

object Fixtures {
    fun bytes(name: String): ByteArray =
        requireNotNull(Fixtures::class.java.getResourceAsStream("/fixtures/$name")) { "fixture $name hilang" }.use { it.readBytes() }
}
