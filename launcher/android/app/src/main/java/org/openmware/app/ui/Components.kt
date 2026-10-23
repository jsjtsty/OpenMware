package org.openmware.app.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.KeyboardArrowRight
import androidx.compose.material.icons.rounded.WarningAmber
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import org.openmware.app.R
import org.openmware.app.data.GameStatus

@Composable
fun statusColor(status: GameStatus): Color = when (status) {
    GameStatus.Ready -> StatusColors.ready()
    GameStatus.KeysMissing -> StatusColors.warning()
    GameStatus.Incomplete -> StatusColors.error()
}

@Composable
fun statusLabel(status: GameStatus): String = stringResource(
    when (status) {
        GameStatus.Ready -> R.string.status_ready
        GameStatus.KeysMissing -> R.string.status_keys_missing
        GameStatus.Incomplete -> R.string.status_incomplete
    }
)

/** The state of a game as a small pill: tinted on a page, frosted dark when laid over a cover. */
@Composable
fun StatusPill(status: GameStatus, modifier: Modifier = Modifier, overCover: Boolean = false) {
    val color = statusColor(status)
    Row(
        modifier
            .background(if (overCover) Color.Black.copy(alpha = 0.38f) else color.copy(alpha = 0.14f), CircleShape)
            .padding(start = 8.dp, end = 10.dp, top = 4.dp, bottom = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        val dot = if (overCover) when (status) {
            GameStatus.Ready -> Color(0xFF7DDB8F)
            GameStatus.KeysMissing -> Color(0xFFFFB866)
            GameStatus.Incomplete -> Color(0xFFFF8A80)
        } else color
        Box(Modifier.size(7.dp).background(dot, CircleShape))
        Spacer(Modifier.width(6.dp))
        Text(
            statusLabel(status), style = MaterialTheme.typography.labelMedium, fontWeight = FontWeight.SemiBold,
            color = if (overCover) Color.White else color,
        )
    }
}

@Composable
fun SectionTitle(text: String, modifier: Modifier = Modifier) {
    Text(
        text, style = MaterialTheme.typography.titleSmall, color = MaterialTheme.colorScheme.primary,
        modifier = modifier.padding(start = 16.dp, top = 24.dp, bottom = 8.dp),
    )
}

@Composable
fun Note(text: String, modifier: Modifier = Modifier) {
    Text(
        text, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
        modifier = modifier.padding(start = 16.dp, end = 16.dp, top = 8.dp),
    )
}

/** One row of a [Group]. */
data class GroupRow(
    val title: String,
    val supporting: String? = null,
    val icon: ImageVector? = null,
    val destructive: Boolean = false,
    val enabled: Boolean = true,
    val chevron: Boolean = false,
    val onClick: (() -> Unit)? = null,
)

/**
 * Rows as one rounded group, each row its own tile (large outer corners, small inner ones), the way Android's own
 * settings lay out lists.
 */
@Composable
fun Group(rows: List<GroupRow>, modifier: Modifier = Modifier) {
    Column(modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(2.dp)) {
        rows.forEachIndexed { index, row ->
            val big = 20.dp
            val small = 4.dp
            val shape = RoundedCornerShape(
                topStart = if (index == 0) big else small, topEnd = if (index == 0) big else small,
                bottomStart = if (index == rows.lastIndex) big else small, bottomEnd = if (index == rows.lastIndex) big else small,
            )
            Surface(shape = shape, color = MaterialTheme.colorScheme.surfaceContainer, modifier = Modifier.fillMaxWidth()) {
                GroupRowContent(row)
            }
        }
    }
}

@Composable
private fun GroupRowContent(row: GroupRow) {
    val accent = if (row.destructive) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurface
    Row(
        Modifier
            .then(if (row.onClick != null && row.enabled) Modifier.clickable(onClick = row.onClick) else Modifier)
            .alpha(if (row.enabled) 1f else 0.45f)
            .padding(horizontal = 16.dp, vertical = 14.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (row.icon != null) {
            Box(
                Modifier.size(40.dp).background(
                    if (row.destructive) MaterialTheme.colorScheme.errorContainer else MaterialTheme.colorScheme.secondaryContainer,
                    CircleShape,
                ),
                contentAlignment = Alignment.Center,
            ) {
                Icon(
                    row.icon, contentDescription = null, modifier = Modifier.size(20.dp),
                    tint = if (row.destructive) MaterialTheme.colorScheme.onErrorContainer else MaterialTheme.colorScheme.onSecondaryContainer,
                )
            }
            Spacer(Modifier.width(16.dp))
        }
        Column(Modifier.weight(1f)) {
            Text(row.title, style = MaterialTheme.typography.bodyLarge, color = accent)
            if (row.supporting != null) {
                Text(
                    row.supporting, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant,
                    maxLines = 3, overflow = TextOverflow.Ellipsis,
                )
            }
        }
        if (row.chevron) {
            Icon(Icons.AutoMirrored.Rounded.KeyboardArrowRight, contentDescription = null, tint = MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }
}

/** A small tile with one number about the game (play time, archives, save data). */
@Composable
fun StatTile(icon: ImageVector, label: String, value: String) {
    Surface(shape = RoundedCornerShape(20.dp), color = MaterialTheme.colorScheme.surfaceContainer) {
        Column(Modifier.widthIn(min = 120.dp).padding(horizontal = 16.dp, vertical = 14.dp)) {
            Icon(icon, contentDescription = null, tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(20.dp))
            Spacer(Modifier.size(10.dp))
            Text(value, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
            Text(label, style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }
}

@Composable
fun HintCard(text: String, modifier: Modifier = Modifier) {
    Surface(
        shape = RoundedCornerShape(20.dp),
        color = MaterialTheme.colorScheme.errorContainer,
        contentColor = MaterialTheme.colorScheme.onErrorContainer,
        modifier = modifier.fillMaxWidth().padding(top = 12.dp),
    ) {
        Row(Modifier.padding(16.dp)) {
            Icon(Icons.Rounded.WarningAmber, contentDescription = null, modifier = Modifier.size(20.dp))
            Spacer(Modifier.width(12.dp))
            Text(text, style = MaterialTheme.typography.bodyMedium)
        }
    }
}
