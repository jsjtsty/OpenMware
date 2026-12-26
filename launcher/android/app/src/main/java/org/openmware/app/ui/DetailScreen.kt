package org.openmware.app.ui

import android.content.ClipData
import android.content.Intent
import android.net.Uri
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.rounded.DeleteForever
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.Edit
import androidx.compose.material.icons.rounded.FileOpen
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material.icons.rounded.Folder
import androidx.compose.material.icons.rounded.Inventory2
import androidx.compose.material.icons.rounded.Key
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Save
import androidx.compose.material.icons.rounded.Schedule
import androidx.compose.material.icons.rounded.Share
import androidx.compose.material.icons.rounded.Storage
import androidx.compose.material.icons.rounded.Terminal
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.nestedscroll.nestedScroll
import androidx.compose.ui.platform.ClipEntry
import androidx.compose.ui.platform.LocalClipboard
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.FileProvider
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.launch
import org.openmware.app.GameActivity
import org.openmware.app.LauncherViewModel
import org.openmware.app.R
import org.openmware.app.data.GameStatus
import org.openmware.app.data.Keys

private enum class Confirm { None, Rename, EditKeys, ClearSaves, ImportSaves, Remove, LastRunLog }

/** One game: play, state, keys, saves, files. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun DetailScreen(vm: LauncherViewModel, id: String) {
    val games by vm.games.collectAsStateWithLifecycle()
    val game = games.firstOrNull { it.id == id }
    if (game == null) { // removed
        LaunchedEffect(Unit) { vm.back() }
        return
    }
    val context = LocalContext.current
    val repo = vm.repository
    val revision by repo.storageRevision.collectAsStateWithLifecycle()
    val scope = rememberCoroutineScope()
    var dialog by remember { mutableStateOf(Confirm.None) }
    var refresh by remember { mutableStateOf(0) } // bumps after actions that change files without changing the index
    val paths = remember(game, refresh, revision) { repo.paths(game) }
    val status = remember(game, refresh, revision) { paths.status() }
    val gameBytes = remember(game, refresh, revision) { paths.gameBytes() }
    val saveBytes = remember(game, refresh, revision) { paths.saveBytes() }
    val keyCount = remember(game, refresh, revision) { Keys.count(paths.keysFile) }
    val archiveCount = remember(game, refresh, revision) { paths.archives().size }
    var pendingImportUri by remember { mutableStateOf<Uri?>(null) }
    val runImport: (Uri) -> Unit = { uri ->
        scope.launch {
            runCatching { repo.importSaves(game, uri) }
                .onSuccess { count ->
                    refresh++
                    Toast.makeText(context, context.getString(R.string.detail_import_saves_ok, count), Toast.LENGTH_SHORT).show()
                }
                .onFailure { err ->
                    Toast.makeText(
                        context,
                        context.getString(R.string.detail_import_saves_failed, err.localizedMessage ?: err.javaClass.simpleName),
                        Toast.LENGTH_LONG,
                    ).show()
                }
        }
    }
    val pickSaveZip = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        if (saveBytes > 0) {
            pendingImportUri = uri
            dialog = Confirm.ImportSaves
        } else {
            runImport(uri)
        }
    }
    val scroll = TopAppBarDefaults.pinnedScrollBehavior()

    Scaffold(
        modifier = Modifier.nestedScroll(scroll.nestedScrollConnection),
        topBar = {
            TopAppBar(
                title = { Text(game.name, maxLines = 1, overflow = TextOverflow.Ellipsis) },
                navigationIcon = {
                    IconButton(onClick = { vm.back() }) {
                        Icon(Icons.AutoMirrored.Rounded.ArrowBack, contentDescription = stringResource(R.string.back))
                    }
                },
                actions = {
                    var menu by remember { mutableStateOf(false) }
                    IconButton(onClick = { menu = true }) {
                        Icon(Icons.Rounded.MoreVert, contentDescription = stringResource(R.string.more_options))
                    }
                    DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
                        DropdownMenuItem(
                            text = { Text(stringResource(R.string.view_last_run_log)) },
                            leadingIcon = { Icon(Icons.Rounded.Terminal, contentDescription = null) },
                            onClick = { menu = false; dialog = Confirm.LastRunLog },
                        )
                        DropdownMenuItem(
                            text = { Text(stringResource(R.string.detail_rename)) },
                            leadingIcon = { Icon(Icons.Rounded.Edit, contentDescription = null) },
                            onClick = { menu = false; dialog = Confirm.Rename },
                        )
                    }
                },
                scrollBehavior = scroll,
            )
        },
    ) { padding ->
        Box(Modifier.fillMaxSize().padding(padding).verticalScroll(rememberScrollState()), contentAlignment = Alignment.TopCenter) {
            Column(Modifier.widthIn(max = 720.dp).fillMaxWidth().padding(horizontal = 16.dp).padding(bottom = 32.dp)) {
                Cover(game, Modifier.fillMaxWidth().aspectRatio(16f / 9f), shape = RoundedCornerShape(28.dp), scrim = true) {
                    Column(Modifier.align(Alignment.BottomStart).padding(20.dp)) {
                        StatusPill(status, overCover = true)
                        Spacer(Modifier.height(10.dp))
                        Text(
                            game.name, style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.SemiBold,
                            color = Color.White, maxLines = 2, overflow = TextOverflow.Ellipsis,
                        )
                    }
                }
                Spacer(Modifier.height(16.dp))
                Button(
                    onClick = { GameActivity.start(context, game, repo) },
                    enabled = status == GameStatus.Ready,
                    modifier = Modifier.fillMaxWidth().heightIn(min = 56.dp),
                    contentPadding = ButtonDefaults.ButtonWithIconContentPadding,
                ) {
                    Icon(Icons.Rounded.PlayArrow, contentDescription = null)
                    Spacer(Modifier.width(8.dp))
                    Text(stringResource(R.string.play), fontSize = 17.sp, fontWeight = FontWeight.SemiBold)
                }
                when (status) {
                    GameStatus.KeysMissing -> HintCard(stringResource(R.string.cannot_play_keys))
                    GameStatus.Incomplete -> HintCard(stringResource(R.string.cannot_play_incomplete))
                    GameStatus.Ready -> {}
                }

                Spacer(Modifier.height(16.dp))
                Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    StatTile(
                        Icons.Rounded.Schedule, stringResource(R.string.detail_play_time),
                        if (game.playMillis > 0) formatDuration(game.playMillis) else stringResource(R.string.never_played),
                    )
                    StatTile(Icons.Rounded.Inventory2, stringResource(R.string.detail_archives), archiveCount.toString())
                    StatTile(
                        Icons.Rounded.Save, stringResource(R.string.detail_save_size),
                        if (saveBytes > 0) formatBytes(saveBytes) else stringResource(R.string.detail_no_saves),
                    )
                }

                SectionTitle(stringResource(R.string.section_keys))
                Group(listOf(
                    GroupRow(
                        stringResource(R.string.detail_keys),
                        if (keyCount > 0) stringResource(R.string.add_keys_ok, keyCount) else stringResource(R.string.add_keys_invalid),
                        icon = Icons.Rounded.Key,
                    ),
                    GroupRow(stringResource(R.string.detail_keys_edit), icon = Icons.Rounded.Edit, onClick = { dialog = Confirm.EditKeys }),
                ))

                SectionTitle(stringResource(R.string.section_saves))
                Group(listOf(
                    GroupRow(
                        stringResource(R.string.detail_save_size),
                        if (saveBytes > 0) formatBytes(saveBytes) else stringResource(R.string.detail_no_saves),
                        icon = Icons.Rounded.Save,
                    ),
                    GroupRow(stringResource(R.string.detail_import_saves), icon = Icons.Rounded.FileOpen, onClick = {
                        pickSaveZip.launch(arrayOf("*/*"))
                    }),
                    GroupRow(stringResource(R.string.detail_export_saves), icon = Icons.Rounded.Share, enabled = saveBytes > 0, onClick = {
                        scope.launch {
                            val zip = repo.exportSaves(game)
                            val uri = FileProvider.getUriForFile(context, "${context.packageName}.files", zip)
                            val send = Intent(Intent.ACTION_SEND).setType("application/zip").putExtra(Intent.EXTRA_STREAM, uri)
                                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                            context.startActivity(Intent.createChooser(send, null))
                        }
                    }),
                    GroupRow(stringResource(R.string.detail_clear_saves), icon = Icons.Rounded.DeleteOutline, destructive = true,
                        enabled = saveBytes > 0, onClick = { dialog = Confirm.ClearSaves }),
                ))

                SectionTitle(stringResource(R.string.section_game))
                Group(listOf(
                    GroupRow(stringResource(R.string.detail_size), formatBytes(gameBytes), icon = Icons.Rounded.Storage),
                    GroupRow(stringResource(R.string.detail_rename), icon = Icons.Rounded.Edit, onClick = { dialog = Confirm.Rename }),
                    if (game.sharedPath != null) GroupRow(stringResource(R.string.shared_library), game.sharedPath, icon = Icons.Rounded.Folder)
                    else GroupRow(stringResource(R.string.detail_remove), icon = Icons.Rounded.DeleteForever, destructive = true,
                        onClick = { dialog = Confirm.Remove }),
                ))
            }
        }
    }

    val dismiss = { dialog = Confirm.None }
    when (dialog) {
        Confirm.None -> {}
        Confirm.Rename -> {
            var text by remember { mutableStateOf(game.name) }
            AlertDialog(
                onDismissRequest = dismiss,
                title = { Text(stringResource(R.string.detail_rename)) },
                text = { OutlinedTextField(text, { text = it }, singleLine = true, modifier = Modifier.fillMaxWidth()) },
                confirmButton = {
                    TextButton(onClick = { repo.rename(game, text); dismiss() }, enabled = text.isNotBlank()) { Text(stringResource(R.string.save)) }
                },
                dismissButton = { TextButton(onClick = dismiss) { Text(stringResource(R.string.cancel)) } },
            )
        }
        Confirm.EditKeys -> KeysDialog(
            initial = remember { runCatching { paths.keysFile.readText().trim() }.getOrDefault("") },
            readText = { repo.readText(it) },
            onDismiss = dismiss,
            onSave = { repo.setKeys(game, it); refresh++; dismiss() },
        )
        Confirm.ClearSaves -> ConfirmDialog(stringResource(R.string.confirm_clear_saves, game.name), onNo = dismiss) {
            repo.clearSaves(game); refresh++; dismiss()
        }
        Confirm.LastRunLog -> {
            val log = remember(game.id) { repo.lastRunLog(game) }
            val clipboard = LocalClipboard.current
            AlertDialog(
                onDismissRequest = dismiss,
                title = { Text(stringResource(R.string.last_run_log)) },
                text = {
                    SelectionContainer(Modifier.fillMaxWidth().heightIn(max = 320.dp).verticalScroll(rememberScrollState())) {
                        Text(log.ifBlank { stringResource(R.string.no_last_run_log) }, fontFamily = FontFamily.Monospace)
                    }
                },
                confirmButton = { TextButton(onClick = dismiss) { Text(stringResource(R.string.log_done)) } },
                dismissButton = {
                    if (log.isNotBlank()) TextButton(onClick = {
                        scope.launch { clipboard.setClipEntry(ClipEntry(ClipData.newPlainText("log", log))) }
                    }) {
                        Text(stringResource(R.string.copy_log))
                    }
                },
            )
        }
        Confirm.ImportSaves -> ConfirmDialog(
            stringResource(R.string.confirm_import_saves, game.name),
            onNo = { pendingImportUri = null; dismiss() },
        ) {
            val uri = pendingImportUri
            pendingImportUri = null
            dismiss()
            if (uri != null) runImport(uri)
        }
        Confirm.Remove -> ConfirmDialog(stringResource(R.string.confirm_remove, game.name), onNo = dismiss) {
            dismiss(); repo.remove(game); vm.back()
        }
    }
}

/** Type, paste or import the keys (it starts with the current ones); saving replaces the game's keys.txt. */
@Composable
private fun KeysDialog(initial: String, readText: (Uri) -> String, onDismiss: () -> Unit, onSave: (String) -> Unit) {
    var text by remember { mutableStateOf(initial) }
    val clipboard = LocalClipboard.current
    val scope = rememberCoroutineScope()
    val pick = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) text = runCatching { readText(uri) }.getOrDefault("")
    }
    val count = remember(text) { Keys.parse(text).size }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.section_keys)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedTextField(
                    text, { text = it },
                    modifier = Modifier.fillMaxWidth(),
                    minLines = 5, maxLines = 8,
                    textStyle = MaterialTheme.typography.bodySmall.copy(fontFamily = FontFamily.Monospace),
                    isError = text.isNotBlank() && count == 0,
                    supportingText = {
                        Text(
                            when {
                                text.isBlank() -> stringResource(R.string.keys_editor_hint)
                                count > 0 -> stringResource(R.string.add_keys_ok, count)
                                else -> stringResource(R.string.add_keys_invalid)
                            }
                        )
                    },
                )
                Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                    TextButton(onClick = {
                        scope.launch {
                            val data = clipboard.getClipEntry()?.clipData
                            if (data != null && data.itemCount > 0) {
                                text = data.getItemAt(0).text?.toString().orEmpty()
                            }
                        }
                    }) { Text(stringResource(R.string.keys_paste_clipboard)) }
                    TextButton(onClick = { pick.launch(arrayOf("*/*")) }) { Text(stringResource(R.string.keys_import_file)) }
                }
            }
        },
        confirmButton = { TextButton(onClick = { onSave(text) }, enabled = count > 0) { Text(stringResource(R.string.save)) } },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.cancel)) } },
    )
}

@Composable
private fun ConfirmDialog(text: String, onNo: () -> Unit, onYes: () -> Unit) {
    AlertDialog(
        onDismissRequest = onNo,
        text = { Text(text) },
        confirmButton = { TextButton(onClick = onYes) { Text(stringResource(R.string.ok), color = MaterialTheme.colorScheme.error) } },
        dismissButton = { TextButton(onClick = onNo) { Text(stringResource(R.string.cancel)) } },
    )
}
