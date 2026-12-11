package io.haoma.calculator.messenger.status

import java.time.Instant
import java.time.ZoneId
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class LogLinesTest {
    private val now = Instant.parse("2026-10-18T12:15:30.000Z")

    @Test
    fun tenMinuteCutKeepsRecentDropsOld() {
        val lines = listOf(
            "2026-10-18T12:14:30.000Z INFO kept — 1 min ago",
            "2026-10-18T12:06:30.000Z INFO kept — 9 min ago",
            "2026-10-18T12:04:30.000Z INFO dropped — 11 min ago",
        )
        val shown = filterLogLines(lines, "", LogRange.TenMinutes, now).map { it.raw }
        assertEquals(listOf(lines[0], lines[1]), shown)
    }

    @Test
    fun dayCutKeepsYesterdayWithDatePrefix() {
        val yesterday = "2026-10-17T13:15:30.000Z WARN still in the 24h window"
        val lines = listOf(yesterday)
        val shown = filterLogLines(lines, "", LogRange.Day, now)
        assertEquals(1, shown.size)
        val display = displayLine(shown[0], now, ZoneId.of("UTC"))
        assertEquals("10-17 13:15:30 W still in the 24h window", display)
    }

    @Test
    fun allKeepsEverythingRegardlessOfAge() {
        val lines = listOf("2020-01-01T00:00:00.000Z INFO ancient")
        val shown = filterLogLines(lines, "", LogRange.All, now)
        assertEquals(1, shown.size)
    }

    @Test
    fun utcZoneShowsUtcHour() {
        val lines = listOf("2026-10-18T12:15:22.986Z WARN oem failed to launch Huawei/Honor — App launch (manual manage): Permission Denial")
        val shown = filterLogLines(lines, "", LogRange.TenMinutes, now)
        assertEquals(
            "12:15:22 W oem failed to launch Huawei/Honor — App launch (manual manage): Permission Denial",
            displayLine(shown[0], now, ZoneId.of("UTC")),
        )
    }

    @Test
    fun nonUtcZoneShowsLocalHour() {
        val lines = listOf("2026-10-18T12:15:22.986Z WARN oem failed")
        val shown = filterLogLines(lines, "", LogRange.TenMinutes, now)
        
        assertEquals(
            "14:15:22 W oem failed",
            displayLine(shown[0], now, ZoneId.of("Europe/Berlin")),
        )
    }

    @Test
    fun stackTraceLinesFollowParentInAndOutOfCut() {
        val lines = listOf(
            "2026-10-18T12:14:00.000Z ERROR boom: NullPointerException",
            "\tat io.haoma.calculator.Foo.bar(Foo.kt:12)",
            "\tat io.haoma.calculator.Foo.baz(Foo.kt:34)",
            "2026-10-18T12:00:00.000Z ERROR older boom",
            "\tat io.haoma.calculator.Old.trace(Old.kt:1)",
        )
        val shown10m = filterLogLines(lines, "", LogRange.TenMinutes, now).map { it.raw }
        
        
        assertEquals(lines.subList(0, 3), shown10m)
    }

    @Test
    fun noStampFileStaysWholeUnderEveryRange() {
        val lines = listOf(
            "haoma-vault: minted /data/user/0/io.haoma.calculator/files/haoma/disguise.enc",
            "haoma-vault: sealed ok",
        )
        assertEquals(2, filterLogLines(lines, "", LogRange.TenMinutes, now).size)
        assertEquals(2, filterLogLines(lines, "", LogRange.Day, now).size)
        assertEquals(2, filterLogLines(lines, "", LogRange.All, now).size)
    }

    @Test
    fun searchCombinesWithRange() {
        val lines = listOf(
            "2026-10-18T12:14:30.000Z INFO alpha — kept by range, matches search",
            "2026-10-18T12:14:40.000Z INFO beta — kept by range, no match",
            "2026-10-18T12:04:30.000Z INFO alpha — matches search, dropped by range",
        )
        val shown = filterLogLines(lines, "alpha", LogRange.TenMinutes, now).map { it.raw }
        assertEquals(listOf(lines[0]), shown)
    }

    @Test
    fun bothLineShapesRewriteAsSpecified() {
        val slog = "time=2026-10-18T12:15:25.175Z level=WARN msg=\"tor bootstrap warning\" service=haomad bootstrap=5 tag=conn warning=\"Connection refused\""
        val kotlinLine = "2026-10-18T12:15:22.986Z WARN oem failed to launch Huawei/Honor — App launch (manual manage): Permission Denial"
        val shown = filterLogLines(listOf(slog, kotlinLine), "", LogRange.TenMinutes, now)
        assertEquals(
            "12:15:25 W \"tor bootstrap warning\" service=haomad bootstrap=5 tag=conn warning=\"Connection refused\"",
            displayLine(shown[0], now, ZoneId.of("UTC")),
        )
        assertEquals(
            "12:15:22 W oem failed to launch Huawei/Honor — App launch (manual manage): Permission Denial",
            displayLine(shown[1], now, ZoneId.of("UTC")),
        )
    }

    @Test
    fun colourLevelComesFromTheLevelFieldNotContains() {
        val lines = listOf(
            "2026-10-18T12:14:30.000Z INFO this message mentions WARN and ERROR but is not one",
            "2026-10-18T12:14:35.000Z ERROR a real error",
        )
        val shown = filterLogLines(lines, "", LogRange.TenMinutes, now)
        assertEquals(LogLevel.Info, shown[0].level)
        assertEquals(LogLevel.Error, shown[1].level)
        assertTrue(shown[0].level != LogLevel.Warn)
    }
}
