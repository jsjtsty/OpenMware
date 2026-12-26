package org.openmware.app.data

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import android.os.Environment
import androidx.core.content.ContextCompat
import android.net.Uri
import androidx.documentfile.provider.DocumentFile
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.IOException
import java.io.RandomAccessFile
import java.util.UUID
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream

/** What the user picked in the folder chooser, before anything is copied. */
class FolderScan(val uri: Uri, val displayName: String, val archives: List<DocumentFile>) {
    val totalBytes: Long get() = archives.sumOf { it.length() }
    val isGame: Boolean get() = archives.any { it.name.equals("script.npk", ignoreCase = true) }
}

class GameRepository(private val context: Context) {
    private val root = File(context.filesDir, "games").apply { mkdirs() }
    private val index = File(context.filesDir, "library.json")
    private val sharedRoot = File(Environment.getExternalStorageDirectory(), "OpenMware")
    private var entries = load()
    private var visibleSharedPaths = emptySet<String>()
    private val _games = MutableStateFlow(entries.filter { it.sharedPath == null })
    val games: StateFlow<List<Game>> = _games
    private val _storageRevision = MutableStateFlow(0)
    val storageRevision: StateFlow<Int> = _storageRevision

    fun paths(game: Game): GamePaths {
        val privateRoot = File(root, game.id)
        val sharedDir = game.sharedPath?.let(::File) ?: return GamePaths(privateRoot)
        return GamePaths(privateRoot, sharedDir, listOf(sharedDir.resolve("keys.txt"), sharedRoot.resolve("keys.txt")).distinct())
    }

    fun hasSharedLibraryAccess(): Boolean = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
        Environment.isExternalStorageManager()
    } else {
        ContextCompat.checkSelfPermission(context, Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED
    }

    // --- index ---------------------------------------------------------------------------------
    private fun load(): List<Game> = try {
        val arr = JSONArray(index.readText())
        (0 until arr.length()).map {
            val o = arr.getJSONObject(it)
            Game(o.getString("id"), o.getString("name"), o.optLong("addedAt"), o.optLong("lastPlayedAt"),
                o.optLong("playMillis"), o.optString("sharedPath").takeIf { it.isNotBlank() })
        }.filter { it.sharedPath != null || File(root, it.id).isDirectory }
    } catch (_: Exception) {
        emptyList()
    }

    private fun persist(list: List<Game>) {
        val arr = JSONArray()
        list.forEach {
            arr.put(JSONObject().put("id", it.id).put("name", it.name).put("addedAt", it.addedAt)
                .put("lastPlayedAt", it.lastPlayedAt).put("playMillis", it.playMillis).put("sharedPath", it.sharedPath))
        }
        val tmp = File(index.parentFile, "library.json.tmp")
        tmp.writeText(arr.toString())
        tmp.renameTo(index)
        publish(list)
    }

    private fun publish(list: List<Game>) {
        entries = list
        _games.value = list.filter { it.sharedPath == null || it.sharedPath in visibleSharedPaths }
    }

    private fun update(id: String, change: (Game) -> Game) = persist(entries.map { if (it.id == id) change(it) else it })

    // --- adding --------------------------------------------------------------------------------
    /** Looks into a folder chosen with the system picker (only its top level; the game keeps everything in .npk files). */
    fun scan(tree: Uri): FolderScan? {
        val dir = DocumentFile.fromTreeUri(context, tree) ?: return null
        val archives = dir.listFiles().filter { it.isFile && (it.name ?: "").endsWith(".npk", ignoreCase = true) }
        return FolderScan(tree, dir.name ?: "Game", archives)
    }

    fun freeBytes(): Long = context.filesDir.usableSpace

    /**
     * Copies the archives into a new library entry. `onProgress(done, total)` is called as bytes are copied.
     * Cancelling the calling coroutine removes the partial copy.
     */
    suspend fun add(scan: FolderScan, name: String, keysText: String, onProgress: (Long, Long) -> Unit): Game = withContext(Dispatchers.IO) {
        val id = UUID.randomUUID().toString().substring(0, 8)
        val paths = GamePaths(File(root, id))
        try {
            paths.gameDir.mkdirs()
            paths.dataDir.mkdirs()
            val total = scan.totalBytes
            var done = 0L
            val buffer = ByteArray(1 shl 20)
            for (doc in scan.archives) {
                val target = File(paths.gameDir, doc.name ?: continue)
                context.contentResolver.openInputStream(doc.uri)?.use { input ->
                    target.outputStream().use { output ->
                        while (true) {
                            currentCoroutineContext().ensureActive()
                            val n = input.read(buffer)
                            if (n < 0) break
                            output.write(buffer, 0, n)
                            done += n
                            onProgress(done, total)
                        }
                    }
                } ?: throw IOException("cannot read ${doc.name}")
            }
            val keys = Keys.parse(keysText)
            if (keys.isNotEmpty()) paths.keysFile.writeText(keys.joinToString("\n", postfix = "\n"))
            val game = Game(id, name.ifBlank { scan.displayName }, System.currentTimeMillis())
            persist(entries + game)
            game
        } catch (e: Throwable) {
            paths.root.deleteRecursively()
            throw e
        }
    }

    fun readText(uri: Uri): String = context.contentResolver.openInputStream(uri)?.bufferedReader()?.use { it.readText() } ?: ""

    // --- editing -------------------------------------------------------------------------------
    fun rename(game: Game, name: String) = update(game.id) { it.copy(name = name.ifBlank { it.name }) }

    fun setKeys(game: Game, text: String): Int {
        val keys = Keys.parse(text)
        if (keys.isNotEmpty()) {
            val path = paths(game).privateKeys
            path.parentFile?.mkdirs()
            path.writeText(keys.joinToString("\n", postfix = "\n"))
        }
        persist(entries)
        return keys.size
    }

    fun remove(game: Game) {
        if (game.sharedPath != null) return
        paths(game).root.deleteRecursively()
        persist(entries.filterNot { it.id == game.id })
    }

    fun clearSaves(game: Game) {
        paths(game).dataDir.deleteRecursively()
        paths(game).dataDir.mkdirs()
        persist(entries)
    }

    /** Zips the save folder into the cache and returns it (to be shared through the FileProvider). */
    suspend fun exportSaves(game: Game): File = withContext(Dispatchers.IO) {
        val out = File(context.cacheDir, "exports").apply { mkdirs() }.resolve("${game.name.replace(Regex("[^\\w.-]+"), "_")}-save.zip")
        val base = paths(game).dataDir
        ZipOutputStream(out.outputStream().buffered()).use { zip ->
            base.walkTopDown().filter { it.isFile }.forEach { f ->
                zip.putNextEntry(ZipEntry(f.relativeTo(base).invariantSeparatorsPath))
                f.inputStream().use { it.copyTo(zip) }
                zip.closeEntry()
            }
        }
        out
    }

    /**
     * Replaces the game's save folder with the contents of a ZIP archive.
     * Accepts archives rooted at `data/` (e.g. `data/save/...`) or directly inside it (`save/...`).
     */
    suspend fun importSaves(game: Game, uri: Uri): Int = withContext(Dispatchers.IO) {
        val staging = File(context.cacheDir, "import-saves-${UUID.randomUUID()}").apply { mkdirs() }
        try {
            val stagingRoot = staging.canonicalPath + File.separator
            var count = 0
            val stream = context.contentResolver.openInputStream(uri)
                ?: throw IOException("Cannot open selected archive")
            stream.use { input ->
                ZipInputStream(input.buffered()).use { zip ->
                    while (true) {
                        val entry = zip.nextEntry ?: break
                        try {
                            if (entry.isDirectory) continue
                            val raw = entry.name.replace('\\', '/').trimStart('/')
                            if (raw.isEmpty() || raw.startsWith("__MACOSX/") || raw.endsWith("/.DS_Store") || raw == ".DS_Store") continue
                            val normalized = if (raw.startsWith("data/")) raw.removePrefix("data/") else raw
                            if (normalized.isEmpty()) continue
                            val target = File(staging, normalized)
                            if (!target.canonicalPath.startsWith(stagingRoot)) {
                                throw IOException("Unsafe archive path: ${entry.name}")
                            }
                            target.parentFile?.mkdirs()
                            target.outputStream().buffered().use { out -> zip.copyTo(out) }
                            count++
                        } finally {
                            zip.closeEntry()
                        }
                    }
                }
            }
            if (count == 0) throw IOException("Archive contains no save files")
            val dest = paths(game).dataDir
            dest.deleteRecursively()
            dest.mkdirs()
            staging.copyRecursively(dest, overwrite = true)
            persist(entries)
            count
        } finally {
            staging.deleteRecursively()
        }
    }

    fun markPlayStarted(game: Game) = update(game.id) { it.copy(lastPlayedAt = System.currentTimeMillis()) }

    fun addPlayTime(id: String, millis: Long) = update(id) { it.copy(playMillis = it.playMillis + millis) }

    fun lastRunLog(game: Game): String = runCatching {
        RandomAccessFile(paths(game).logFile, "r").use { file ->
            val end = file.length()
            val length = minOf(end, 65_536L).toInt()
            val tail = ByteArray(length)
            file.seek(end - length)
            file.readFully(tail)
            tail.toString(Charsets.UTF_8)
        }
    }.getOrDefault("")

    /** Keep play history and saves even when a shared folder is temporarily unavailable. */
    fun refresh() {
        val saved = load()
        val found = if (hasSharedLibraryAccess()) {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) runCatching { sharedRoot.mkdirs() }
            discoverSharedGames(sharedRoot)
        } else emptyList()
        visibleSharedPaths = found.mapTo(mutableSetOf()) { it.path }
        val existing = saved.mapNotNullTo(mutableSetOf()) { it.sharedPath }
        val additions = found.filter { it.path !in existing }.map { folder ->
            val id = "shared-" + UUID.nameUUIDFromBytes(folder.path.toByteArray(Charsets.UTF_8))
            Game(id, folder.name, System.currentTimeMillis(), sharedPath = folder.path)
        }
        if (additions.isEmpty()) publish(saved) else persist(saved + additions)
        _storageRevision.value++
    }
}
