package io.haoma.calculator.messenger.chat


internal fun insertEmojiAtCursor(
    text: String,
    selectionStart: Int,
    selectionEnd: Int,
    emoji: String,
): Pair<String, Int> {
    val start = minOf(selectionStart, selectionEnd).coerceIn(0, text.length)
    val end = maxOf(selectionStart, selectionEnd).coerceIn(0, text.length)
    val newText = text.substring(0, start) + emoji + text.substring(end)
    return newText to (start + emoji.length)
}
