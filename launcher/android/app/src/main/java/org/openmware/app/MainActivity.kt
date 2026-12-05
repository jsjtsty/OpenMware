package org.openmware.app

import android.Manifest
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.viewModels
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.togetherWith
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.ui.Modifier
import org.openmware.app.ui.AboutScreen
import org.openmware.app.ui.AddGameScreen
import org.openmware.app.ui.DetailScreen
import org.openmware.app.ui.LibraryScreen
import org.openmware.app.ui.OpenMwareTheme

class MainActivity : ComponentActivity() {
    private val vm: LauncherViewModel by viewModels()
    private val sharedStoragePermission = registerForActivityResult(ActivityResultContracts.RequestPermission()) {
        vm.repository.refresh()
    }

    private fun openSharedLibrary() {
        if (vm.repository.hasSharedLibraryAccess()) {
            vm.repository.refresh()
        } else if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            val perApp = Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:$packageName"))
            runCatching { startActivity(perApp) }.onFailure {
                startActivity(Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION))
            }
        } else {
            sharedStoragePermission.launch(Manifest.permission.READ_EXTERNAL_STORAGE)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        setContent {
            OpenMwareTheme {
                Surface(Modifier, color = MaterialTheme.colorScheme.background) {
                    BackHandler(enabled = vm.screen != Screen.Library) { vm.back() }
                    AnimatedContent(
                        targetState = vm.screen,
                        transitionSpec = { fadeIn() togetherWith fadeOut() },
                        label = "screen",
                    ) { screen ->
                        when (screen) {
                            Screen.Library -> LibraryScreen(vm, ::openSharedLibrary)
                            Screen.Add -> AddGameScreen(vm)
                            Screen.About -> AboutScreen(vm)
                            is Screen.Detail -> DetailScreen(vm, screen.id)
                        }
                    }
                }
            }
        }
    }

    override fun onResume() {
        super.onResume()
        vm.repository.refresh() // play time was added by the game activity
    }
}
