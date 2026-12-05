package org.openmware.app.data

import java.io.File

/** Archives can be copied into the app library or used in place from the shared library. */
data class Game(
    val id: String,
    val name: String,
    val addedAt: Long,
    val lastPlayedAt: Long = 0L,
    val playMillis: Long = 0L,
    val sharedPath: String? = null,
) {
    /** Hue for the generated cover, stable per game. */
    val coverSeed: Int get() = (id.hashCode() and 0x7fffffff) % 360
}

enum class GameStatus { Ready, KeysMissing, Incomplete }

/** Paths and checks for a game; the repository decides where the root is. */
class GamePaths(val root: File, val gameDir: File = File(root, "game"), private val sharedKeys: List<File> = emptyList()) {
    val privateKeys = File(root, "keys.txt")
    val keysFile: File get() = (listOf(privateKeys) + sharedKeys).firstOrNull { Keys.count(it) > 0 } ?: privateKeys
    val logFile = File(root, "last-run.log")
    val dataDir = File(root, "data")
    val saveDir get() = File(dataDir, "save")

    fun archives(): List<File> = gameDir.listFiles { f -> f.isFile && f.name.endsWith(".npk", ignoreCase = true) }?.sortedBy { it.name } ?: emptyList()

    fun gameBytes(): Long = archives().sumOf { it.length() }

    fun saveBytes(): Long = dirSize(dataDir)

    fun status(): GameStatus = when {
        archives().none { it.name.equals("script.npk", ignoreCase = true) } -> GameStatus.Incomplete
        Keys.count(keysFile) == 0 -> GameStatus.KeysMissing
        else -> GameStatus.Ready
    }

    private fun dirSize(dir: File): Long = dir.walkTopDown().filter { it.isFile }.sumOf { it.length() }
}

/** The NPK keys file: one 256-bit key (64 hex digits) per line. */
object Keys {
    private val line = Regex("^[0-9a-fA-F]{64}$")

    fun parse(text: String): List<String> = text.lineSequence().map { it.trim() }.filter { line.matches(it) }.map { it.lowercase() }.toList()

    fun count(file: File): Int = runCatching { if (file.isFile) parse(file.readText()).size else 0 }.getOrDefault(0)
}


/** Shared archives may be in the library root or in one of its immediate subfolders. */
internal fun discoverSharedGames(root: File): List<File> {
    val library = runCatching { root.canonicalFile }.getOrNull() ?: return emptyList()
    val children = library.listFiles { file -> file.isDirectory && !file.name.startsWith(".") }.orEmpty()
    return (listOf(library) + children.sortedBy { it.name.lowercase() })
        .mapNotNull { runCatching { it.canonicalFile }.getOrNull() }
        .filter { it == library || it.parentFile == library }
        .distinct()
        .filter { dir -> dir.listFiles()?.any { it.isFile && it.name.equals("script.npk", ignoreCase = true) } == true }
}
