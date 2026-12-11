package io.haoma.calculator.messenger.chat

import org.junit.Assert.assertEquals
import org.junit.Test


class EmojiInsertTest {

    @Test
    fun atStart() {
        val (text, cursor) = insertEmojiAtCursor("hello", 0, 0, "🙂")
        assertEquals("🙂hello", text)
        assertEquals(2, cursor)
    }

    @Test
    fun inTheMiddle() {
        val (text, cursor) = insertEmojiAtCursor("hello", 2, 2, "🙂")
        assertEquals("he🙂llo", text)
        assertEquals(4, cursor)
    }

    @Test
    fun atTheEnd() {
        val (text, cursor) = insertEmojiAtCursor("hello", 5, 5, "🙂")
        assertEquals("hello🙂", text)
        assertEquals(7, cursor)
    }

    @Test
    fun replacesASelection() {
        
        val (text, cursor) = insertEmojiAtCursor("hello", 2, 4, "🙂")
        assertEquals("he🙂o", text)
        assertEquals(4, cursor)
    }

    @Test
    fun selectionBoundsCanComeReversed() {
        val (text, cursor) = insertEmojiAtCursor("hello", 4, 2, "🙂")
        assertEquals("he🙂o", text)
        assertEquals(4, cursor)
    }
}
