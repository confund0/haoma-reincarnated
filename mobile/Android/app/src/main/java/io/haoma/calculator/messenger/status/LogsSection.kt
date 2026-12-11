package io.haoma.calculator.messenger.status

import android.content.Context
import android.content.Intent
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.RadioButton
import androidx.compose.material3.RadioButtonDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.FileProvider
import io.haoma.calculator.log.Logger
import io.haoma.calculator.messenger.CtaButton
import io.haoma.calculator.messenger.HaomaDropdown
import io.haoma.calculator.messenger.HaomaPalette
import java.io.File
import java.io.FileOutputStream
import java.text.SimpleDateFormat
import java.time.Instant
import java.time.ZoneId
import java.util.Date
import java.util.Locale
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext


@Composable
fun LogsSection() {
    val zone = remember { ZoneId.systemDefault() }

    var components by remember { mutableStateOf(discoverComponents()) }
    var selected by remember { mutableStateOf(components.firstOrNull() ?: "haoma-gui") }
    var refreshKey by remember { mutableIntStateOf(0) }
    var lines by remember { mutableStateOf<List<String>>(emptyList()) }
    var loadError by remember { mutableStateOf<String?>(null) }
    var loading by remember { mutableStateOf(false) }
    var search by remember { mutableStateOf("") }
    var range by remember { mutableStateOf(LogRange.TenMinutes) }
    var nowAnchor by remember { mutableStateOf(Instant.now()) }

    LaunchedEffect(selected, refreshKey) {
        loading = true
        loadError = null
        val result = runCatching {
            withContext(Dispatchers.IO) {
                val dir = Logger.logsDir() ?: return@withContext emptyList<String>()
                val f = File(dir, "$selected.log")
                if (!f.exists()) emptyList<String>() else f.readLines(Charsets.UTF_8)
            }
        }
        lines = result.getOrDefault(emptyList())
        loadError = result.exceptionOrNull()?.message
        loading = false
    }

    val filtered = remember(lines, search, range, nowAnchor) {
        filterLogLines(lines, search, range, nowAnchor)
    }
    val displayed = remember(filtered, zone, nowAnchor) {
        filtered.map { line -> displayLine(line, nowAnchor, zone) to colorForLevel(line.level) }
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(BG_BASE)
            .padding(horizontal = 12.dp, vertical = 8.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        ActionRow(
            components = components,
            selected = selected,
            onSelect = { selected = it },
            onRefresh = {
                components = discoverComponents()
                refreshKey += 1
                nowAnchor = Instant.now()
            },
        )
        FilterRow(
            search = search,
            onSearchChange = { search = it },
            range = range,
            onRangeChange = {
                range = it
                nowAnchor = Instant.now()
            },
        )
        Box(modifier = Modifier.weight(1f).fillMaxWidth()) {
            when {
                loading -> CenterDim("loading…")
                loadError != null -> CenterDim("read failed: $loadError")
                lines.isEmpty() -> CenterDim("(no $selected.log yet)")
                displayed.isEmpty() -> CenterDim("(no matches)")
                else -> LogList(rows = displayed)
            }
        }
        Footer(total = lines.size, shown = displayed.size)
    }
}

private fun colorForLevel(level: LogLevel): Color = when (level) {
    LogLevel.Error -> C_ERROR
    LogLevel.Warn -> C_WARN
    else -> FG_LOG
}

@Composable
private fun ActionRow(
    components: List<String>,
    selected: String,
    onSelect: (String) -> Unit,
    onRefresh: () -> Unit,
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(modifier = Modifier.weight(1f)) {
            HaomaDropdown(
                label = "Service",
                value = if (components.isEmpty()) "(no log files)" else selected,
                options = if (components.isEmpty()) listOf("(no log files)") else components,
                enabled = components.isNotEmpty(),
                inline = true,
                onPick = { idx -> if (idx in components.indices) onSelect(components[idx]) },
            )
        }
        CtaButton(label = "Refresh", accent = HaomaPalette.BTN_PRIMARY, compact = true, onClick = onRefresh)
    }
}

@Composable
private fun FilterRow(
    search: String,
    onSearchChange: (String) -> Unit,
    range: LogRange,
    onRangeChange: (LogRange) -> Unit,
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        TinyField(
            value = search,
            onChange = onSearchChange,
            placeholder = "search…",
            keyboard = KeyboardType.Text,
            modifier = Modifier.weight(1f),
        )
        RangePicker(selected = range, onSelect = onRangeChange)
    }
}

@Composable
private fun RangePicker(selected: LogRange, onSelect: (LogRange) -> Unit) {
    Row(
        horizontalArrangement = Arrangement.spacedBy(10.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        LogRange.entries.forEach { candidate ->
            val isSelected = selected == candidate
            Row(
                modifier = Modifier
                    .clickable { onSelect(candidate) }
                    .padding(vertical = 2.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(4.dp),
            ) {
                RadioButton(
                    selected = isSelected,
                    onClick = { onSelect(candidate) },
                    modifier = Modifier.size(18.dp),
                    colors = RadioButtonDefaults.colors(
                        selectedColor = BORDER_CMD,
                        unselectedColor = FG_DIM,
                    ),
                )
                Text(
                    text = candidate.label,
                    color = FG_LOG,
                    fontFamily = FontFamily.Monospace,
                    fontSize = 12.sp,
                )
            }
        }
    }
}

@Composable
private fun TinyField(
    value: String,
    onChange: (String) -> Unit,
    placeholder: String,
    keyboard: KeyboardType,
    modifier: Modifier,
) {
    Surface(
        modifier = modifier.heightIn(min = 32.dp),
        shape = RoundedCornerShape(percent = 50),
        color = BG_BAR,
        border = BorderStroke(1.dp, BORDER_DIM),
    ) {
        BasicTextField(
            value = value,
            onValueChange = onChange,
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 14.dp, vertical = 8.dp),
            singleLine = true,
            textStyle = TextStyle(
                color = FG_LOG,
                fontFamily = FontFamily.Monospace,
                fontSize = 13.sp,
            ),
            cursorBrush = SolidColor(BORDER_CMD),
            keyboardOptions = KeyboardOptions(keyboardType = keyboard),
            decorationBox = { inner ->
                if (value.isEmpty()) {
                    Text(
                        text = placeholder,
                        color = FG_DIM,
                        fontFamily = FontFamily.Monospace,
                        fontSize = 13.sp,
                    )
                }
                inner()
            },
        )
    }
}

@Composable
private fun LogList(rows: List<Pair<String, Color>>) {
    val state = rememberLazyListState()
    LaunchedEffect(rows.size) {
        if (rows.isNotEmpty()) state.scrollToItem(rows.size - 1)
    }
    LazyColumn(
        state = state,
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(vertical = 4.dp),
    ) {
        items(rows) { (text, color) ->
            Text(
                text = text,
                color = color,
                fontFamily = FontFamily.Monospace,
                fontSize = 11.sp,
                modifier = Modifier.fillMaxWidth().padding(vertical = 1.dp),
            )
        }
    }
}

@Composable
private fun CenterDim(text: String) {
    Box(modifier = Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
        Text(
            text = text,
            color = FG_DIM,
            fontFamily = FontFamily.Monospace,
            fontSize = 12.sp,
        )
    }
}

@Composable
private fun Footer(total: Int, shown: Int) {
    Text(
        text = if (total == shown) "$total lines" else "$shown / $total lines",
        color = FG_DIM,
        fontFamily = FontFamily.Monospace,
        fontSize = 11.sp,
    )
}


private fun discoverComponents(): List<String> {
    val dir = Logger.logsDir() ?: return emptyList()
    val names = dir.listFiles { f -> f.isFile && f.name.endsWith(".log") }
        ?.map { it.name.removeSuffix(".log") }
        ?: emptyList()
    
    
    return names.sortedWith(compareBy({ it != "haoma-gui" }, { it }))
}


internal fun exportLogs(context: Context): String {
    val srcDir = Logger.logsDir() ?: return "export: logs dir missing"
    val files = srcDir.listFiles { f ->
        f.isFile && (f.name.endsWith(".log") || f.name.endsWith(".log.prev"))
    } ?: emptyArray()
    if (files.isEmpty()) return "export: no log files to zip"

    val outDir = File(context.cacheDir, "log-export").apply { mkdirs() }
    val stamp = SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(Date())
    val zip = File(outDir, "haoma-logs-$stamp.zip")

    ZipOutputStream(FileOutputStream(zip).buffered()).use { zos ->
        for (f in files) {
            zos.putNextEntry(ZipEntry(f.name))
            f.inputStream().use { it.copyTo(zos) }
            zos.closeEntry()
        }
    }

    val authority = context.packageName + ".fileprovider"
    val uri = FileProvider.getUriForFile(context, authority, zip)
    val send = Intent(Intent.ACTION_SEND).apply {
        type = "application/zip"
        putExtra(Intent.EXTRA_STREAM, uri)
        addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
    }
    val chooser = Intent.createChooser(send, "Share Haoma logs").apply {
        addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
    }
    context.startActivity(chooser)
    return "export: ${files.size} files → ${zip.name}"
}

private val BG_BASE = Color(0xFF1D2021)
private val BG_BAR = Color(0xFF282828)
private val FG_LOG = Color(0xFFD5C4A1)
private val FG_DIM = Color(0xFF7C6F64)
private val C_WARN = Color(0xFFFABD2F)
private val C_ERROR = Color(0xFFFB4934)
private val BORDER_CMD = Color(0xFF83A598)
private val BORDER_DIM = Color(0xFF3C3836)
