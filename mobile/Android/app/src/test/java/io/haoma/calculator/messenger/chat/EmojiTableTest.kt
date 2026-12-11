package io.haoma.calculator.messenger.chat

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test


class EmojiTableTest {

    @Test
    fun categories_nineInTheDesktopOrder() {
        assertEquals(
            listOf(
                "Smileys & Emotion", "People & Body", "Animals & Nature",
                "Food & Drink", "Travel & Places", "Activities", "Objects",
                "Symbols", "Flags",
            ),
            EmojiTable.categories.map { it.name },
        )
    }

    @Test
    fun rows_total1402_noEmptyGlyphOrWords_noDuplicateGlyph() {
        val all = EmojiTable.categories.flatMap { it.rows }
        assertEquals(1402, all.size)
        for (row in all) {
            assertTrue("empty glyph: $row", row.glyph.isNotEmpty())
            assertTrue("empty words: $row", row.words.isNotEmpty())
        }
        val glyphs = all.map { it.glyph }
        assertEquals("duplicate glyph(s) found", glyphs.size, glyphs.toSet().size)
    }

    @Test
    fun search_singleWord_matchesAnyCase() {
        val lower = EmojiTable.search("heart").map { it.glyph }
        val upper = EmojiTable.search("HEART").map { it.glyph }
        assertTrue("\"heart\" should find ❤️", lower.contains("❤️"))
        assertEquals(lower, upper)
    }

    @Test
    fun search_multipleTerms_needsEveryTerm() {
        val found = EmojiTable.search("happy face").map { it.glyph }
        assertTrue(found.contains("😀"))
        
        for (glyph in found) {
            val row = EmojiTable.categories.flatMap { it.rows }.first { it.glyph == glyph }
            val haystack = (row.words + " " + row.faces).lowercase()
            assertTrue("$glyph missing 'happy'", haystack.contains("happy"))
            assertTrue("$glyph missing 'face'", haystack.contains("face"))
        }
    }

    @Test
    fun search_textFace_matchesFaceToken() {
        assertTrue(EmojiTable.search(":)").map { it.glyph }.contains("😃"))
    }

    @Test
    fun search_emptyOrBlank_isEmpty() {
        assertTrue(EmojiTable.search("").isEmpty())
        assertTrue(EmojiTable.search("   ").isEmpty())
    }

    @Test
    fun search_noMatch_isEmpty() {
        assertTrue(EmojiTable.search("zzqx").isEmpty())
    }

    @Test
    fun search_order_isTableOrder() {
        
        
        val found = EmojiTable.search("circle").map { it.glyph }
        val tableOrder = EmojiTable.categories.flatMap { it.rows }.map { it.glyph }
        val expected = tableOrder.filter { it in found }
        assertEquals(expected, found)
    }
}
