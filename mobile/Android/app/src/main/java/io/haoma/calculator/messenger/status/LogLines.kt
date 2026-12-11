package io.haoma.calculator.messenger.status

import java.time.Duration
import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.time.format.DateTimeParseException
import java.util.Locale


internal enum class LogRange(val label: String, val duration: Duration?) {
    TenMinutes("10m", Duration.ofMinutes(10)),
    Day("24h", Duration.ofHours(24)),
    All("all", null),
}


internal enum class LogLevel(val letter: String) {
    Debug("D"),
    Info("I"),
    Warn("W"),
    Error("E"),
    Unknown("?"),
}


private data class LineParse(val stamp: Instant, val level: LogLevel, val rest: String)


internal data class ParsedLine(
    val raw: String,
    val stamp: Instant?,
    val level: LogLevel,
    val rest: String?,
)

private val KOTLIN_LINE = Regex("""^(\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}\.\d{3}Z) (\S+) (.*)$""")
private val SLOG_LINE = Regex("""^time=(\S+)\s+level=(\S+)\s+msg=(.*)$""")

private val DISPLAY_TIME: DateTimeFormatter = DateTimeFormatter.ofPattern("HH:mm:ss")
private val DISPLAY_DATE: DateTimeFormatter = DateTimeFormatter.ofPattern("MM-dd")

private fun levelFromWord(word: String): LogLevel = when (word.uppercase(Locale.US)) {
    "DEBUG" -> LogLevel.Debug
    "INFO" -> LogLevel.Info
    "WARN" -> LogLevel.Warn
    "ERROR" -> LogLevel.Error
    else -> LogLevel.Unknown
}

private fun parseInstant(text: String): Instant? = try {
    Instant.parse(text)
} catch (e: DateTimeParseException) {
    null
}

private fun parseOwnLine(line: String): LineParse? {
    SLOG_LINE.matchEntire(line)?.let { m ->
        val stamp = parseInstant(m.groupValues[1]) ?: return null
        return LineParse(stamp, levelFromWord(m.groupValues[2]), m.groupValues[3])
    }
    KOTLIN_LINE.matchEntire(line)?.let { m ->
        val stamp = parseInstant(m.groupValues[1]) ?: return null
        return LineParse(stamp, levelFromWord(m.groupValues[2]), m.groupValues[3])
    }
    return null
}


internal fun parseLines(lines: List<String>): List<ParsedLine> {
    var lastStamp: Instant? = null
    return lines.map { line ->
        val own = parseOwnLine(line)
        if (own != null) lastStamp = own.stamp
        ParsedLine(
            raw = line,
            stamp = own?.stamp ?: lastStamp,
            level = own?.level ?: LogLevel.Unknown,
            rest = own?.rest,
        )
    }
}


internal fun cutRange(parsed: List<ParsedLine>, range: LogRange, now: Instant): List<ParsedLine> {
    val duration = range.duration ?: return parsed
    val horizon = now.minus(duration)
    return parsed.filter { line -> line.stamp == null || !line.stamp.isBefore(horizon) }
}


internal fun applySearch(parsed: List<ParsedLine>, search: String): List<ParsedLine> {
    val needle = search.trim().lowercase(Locale.US)
    if (needle.isEmpty()) return parsed
    return parsed.filter { line -> line.raw.lowercase(Locale.US).contains(needle) }
}


internal fun filterLogLines(lines: List<String>, search: String, range: LogRange, now: Instant): List<ParsedLine> {
    return applySearch(cutRange(parseLines(lines), range, now), search)
}


internal fun displayLine(line: ParsedLine, now: Instant, zone: ZoneId): String {
    val rest = line.rest
    val stamp = line.stamp
    if (rest == null || stamp == null) return line.raw
    val zoned = stamp.atZone(zone)
    val today = now.atZone(zone).toLocalDate()
    val prefix = if (zoned.toLocalDate() != today) "${zoned.format(DISPLAY_DATE)} " else ""
    return "$prefix${zoned.format(DISPLAY_TIME)} ${line.level.letter} $rest"
}
