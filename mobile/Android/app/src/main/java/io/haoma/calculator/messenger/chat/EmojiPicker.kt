package io.haoma.calculator.messenger.chat

import android.graphics.Paint
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicText
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties


@Composable
internal fun EmojiPickerDialog(
    recent: List<String>,
    onPicked: (String) -> Unit,
    onDismiss: () -> Unit,
) {
    Dialog(
        onDismissRequest = onDismiss,
        properties = DialogProperties(usePlatformDefaultWidth = false),
    ) {
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .padding(24.dp)
                .clip(RoundedCornerShape(16.dp))
                .background(ChatPalette.Surface)
                .height(420.dp),
        ) {
            EmojiPicker(
                recent = recent,
                onPicked = onPicked,
                modifier = Modifier.fillMaxSize(),
            )
        }
    }
}


@Composable
internal fun EmojiPicker(
    recent: List<String>,
    onPicked: (String) -> Unit,
    modifier: Modifier = Modifier,
) {
    var query by rememberSaveable { mutableStateOf("") }
    var category by rememberSaveable { mutableIntStateOf(if (recent.isNotEmpty()) 0 else 1) }
    
    val drawable = remember {
        val paint = Paint()
        EmojiTable.categories.flatMap { it.rows }.map { it.glyph }.filter { paint.hasGlyph(it) }.toSet()
    }

    val glyphs: List<String> = if (query.isNotBlank()) {
        EmojiTable.search(query).map { it.glyph }
    } else if (category == 0) {
        recent
    } else {
        EmojiTable.categories.getOrNull(category - 1)?.rows?.map { it.glyph } ?: emptyList()
    }
    val shown = glyphs.filter { it in drawable }

    Column(modifier = modifier) {
        Surface(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 8.dp, vertical = 6.dp),
            shape = RoundedCornerShape(18.dp),
            color = ChatPalette.InboundBubble,
        ) {
            BasicTextField(
                value = query,
                onValueChange = { query = it },
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 12.dp, vertical = 8.dp),
                textStyle = TextStyle(color = ChatPalette.Text, fontSize = 14.sp),
                cursorBrush = SolidColor(ChatPalette.Accent),
                singleLine = true,
                decorationBox = { inner ->
                    Box(modifier = Modifier.fillMaxWidth()) {
                        if (query.isEmpty()) {
                            BasicText(
                                text = "Search emoji",
                                style = TextStyle(color = ChatPalette.TextDim, fontSize = 14.sp),
                            )
                        }
                        inner()
                    }
                },
            )
        }
        LazyRow(
            modifier = Modifier.fillMaxWidth().padding(horizontal = 4.dp),
            horizontalArrangement = Arrangement.spacedBy(2.dp),
        ) {
            item {
                CategoryButton(
                    icon = EmojiTable.RECENT_ICON,
                    selected = query.isBlank() && category == 0,
                    onClick = { query = ""; category = 0 },
                )
            }
            EmojiTable.categories.forEachIndexed { idx, cat ->
                item {
                    CategoryButton(
                        icon = cat.icon,
                        selected = query.isBlank() && category == idx + 1,
                        onClick = { query = ""; category = idx + 1 },
                    )
                }
            }
        }
        if (shown.isEmpty()) {
            Box(modifier = Modifier.fillMaxWidth().fillMaxSize(), contentAlignment = Alignment.Center) {
                Text(
                    text = if (query.isNotBlank()) "No emoji found" else "No recent emoji",
                    color = ChatPalette.TextDim,
                    fontSize = 13.sp,
                )
            }
        } else {
            LazyVerticalGrid(
                columns = GridCells.Fixed(8),
                modifier = Modifier.fillMaxWidth().fillMaxSize(),
            ) {
                items(shown) { glyph ->
                    Box(
                        modifier = Modifier
                            .aspectRatio(1f)
                            .clickable { onPicked(glyph) },
                        contentAlignment = Alignment.Center,
                    ) {
                        Text(text = glyph, fontSize = 22.sp)
                    }
                }
            }
        }
    }
}

@Composable
private fun CategoryButton(icon: String, selected: Boolean, onClick: () -> Unit) {
    Box(
        modifier = Modifier
            .size(36.dp)
            .clickable(onClick = onClick)
            .then(
                if (selected) {
                    Modifier
                        .background(ChatPalette.InboundBubble, RoundedCornerShape(8.dp))
                        .border(1.dp, ChatPalette.Accent, RoundedCornerShape(8.dp))
                } else {
                    Modifier
                },
            ),
        contentAlignment = Alignment.Center,
    ) {
        Text(text = icon, fontSize = 18.sp)
    }
}


internal val EmojiPanelHeight = 300.dp
