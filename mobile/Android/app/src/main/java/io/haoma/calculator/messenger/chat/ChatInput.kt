package io.haoma.calculator.messenger.chat

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.wrapContentHeight
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicText
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.Send
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Close
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.IconButtonDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.haoma.calculator.messenger.LocalHaomaTypography
import io.haoma.calculator.messenger.TimelineEvent


@Composable
internal fun ChatInput(
    composeDraft: String,
    onComposeChange: (String) -> Unit,
    onSend: (String) -> Unit,
    editingTarget: TimelineEvent? = null,
    onSubmitEdit: (TimelineEvent, String) -> Unit = { _, _ -> },
    onCancelEdit: () -> Unit = {},
    replyTarget: TimelineEvent? = null,
    onCancelReply: () -> Unit = {},
    onAttach: () -> Unit = {},
    
    
    fromNick: String = "",
    
    
    recentEmoji: List<String> = emptyList(),
    onEmojiPicked: (String) -> Unit = {},
) {
    
    
    val type = LocalHaomaTypography.current
    var editBuffer by remember { mutableStateOf("") }
    val editing = editingTarget != null
    val visible = if (editing) editBuffer else composeDraft
    val hasText = visible.isNotBlank()

    
    var fieldValue by remember(editing) { mutableStateOf(TextFieldValue(visible)) }
    LaunchedEffect(visible) {
        if (fieldValue.text != visible) {
            fieldValue = TextFieldValue(visible, TextRange(visible.length))
        }
    }

    
    var pickerOpen by rememberSaveable { mutableStateOf(false) }
    val focusRequester = remember { FocusRequester() }
    val focusManager = LocalFocusManager.current
    val keyboard = LocalSoftwareKeyboardController.current

    BackHandler(enabled = pickerOpen) {
        pickerOpen = false
        focusRequester.requestFocus()
        keyboard?.show()
    }

    
    LaunchedEffect(editingTarget?.msgId) {
        editBuffer = editingTarget?.bodyTextOrEmpty() ?: ""
    }

    fun submit() {
        if (!hasText) return
        if (editingTarget != null) {
            onSubmitEdit(editingTarget, editBuffer)
            editBuffer = ""
        } else {
            
            
            onSend(visible)
        }
    }

    Column(modifier = Modifier.fillMaxWidth()) {
        if (editing) {
            EditingBanner(
                preview = editingTarget?.bodyTextOrEmpty().orEmpty(),
                onCancel = {
                    editBuffer = ""
                    onCancelEdit()
                },
            )
        } else if (replyTarget != null) {
            
            
            ReplyComposingBanner(
                preview = replyTarget.bodyTextOrEmpty(),
                onCancel = onCancelReply,
            )
        }
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 8.dp, vertical = 6.dp),
            
            
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            Surface(
                modifier = Modifier
                    .weight(1f)
                    .heightIn(min = InputMinHeight),
                
                
                shape = RoundedCornerShape(InputCornerRadius),
                color = ChatPalette.InboundBubble,
                border = BorderStroke(
                    width = 1.dp,
                    color = if (editing) ChatPalette.Accent else ChatPalette.TextFaint,
                ),
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    
                    
                    Box(
                        modifier = Modifier
                            .padding(start = 10.dp)
                            .size(26.dp)
                            .clickable {
                                if (pickerOpen) {
                                    pickerOpen = false
                                    focusRequester.requestFocus()
                                    keyboard?.show()
                                } else {
                                    keyboard?.hide()
                                    focusManager.clearFocus(force = true)
                                    pickerOpen = true
                                }
                            },
                        contentAlignment = Alignment.Center,
                    ) {
                        Icon(
                            imageVector = if (pickerOpen) KeyboardVector else SmileyVector,
                            contentDescription = if (pickerOpen) "Keyboard" else "Emoji",
                            tint = ChatPalette.TextDim,
                            modifier = Modifier.size(22.dp),
                        )
                    }
                    BasicTextField(
                        value = fieldValue,
                        onValueChange = { new ->
                            fieldValue = new
                            if (editing) editBuffer = new.text else onComposeChange(new.text)
                        },
                        
                        
                        modifier = Modifier
                            .weight(1f)
                            .wrapContentHeight(Alignment.CenterVertically)
                            .padding(horizontal = 10.dp, vertical = 8.dp)
                            .focusRequester(focusRequester)
                            
                            
                            .onFocusChanged { state -> if (state.isFocused && pickerOpen) pickerOpen = false },
                        textStyle = TextStyle(color = ChatPalette.Text, fontSize = type.bubbleBody),
                        cursorBrush = SolidColor(ChatPalette.Accent),
                        maxLines = 5,
                        decorationBox = { inner ->
                            
                            
                            Box(modifier = Modifier.fillMaxWidth()) {
                                if (visible.isEmpty()) {
                                    val placeholder = when {
                                        editing -> "Edit message…"
                                        fromNick.isNotEmpty() -> "From: $fromNick"
                                        else -> "Type a message"
                                    }
                                    BasicText(
                                        text = placeholder,
                                        style = TextStyle(
                                            color = ChatPalette.TextDim,
                                            fontSize = type.bubbleBody,
                                        ),
                                    )
                                }
                                inner()
                            }
                        },
                    )
                }
            }
            SendStack(
                hasText = hasText,
                editing = editing,
                onSend = ::submit,
                onAttach = onAttach,
            )
        }
        if (pickerOpen) {
            EmojiPicker(
                recent = recentEmoji,
                onPicked = { glyph ->
                    onEmojiPicked(glyph)
                    val (newText, cursor) = insertEmojiAtCursor(
                        fieldValue.text,
                        fieldValue.selection.start,
                        fieldValue.selection.end,
                        glyph,
                    )
                    fieldValue = TextFieldValue(newText, TextRange(cursor))
                    if (editing) editBuffer = newText else onComposeChange(newText)
                },
                modifier = Modifier
                    .fillMaxWidth()
                    .height(EmojiPanelHeight),
            )
        }
    }
}

@Composable
private fun ReplyComposingBanner(preview: String, onCancel: () -> Unit) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .background(ChatPalette.Surface)
            .padding(start = 16.dp, end = 4.dp, top = 4.dp, bottom = 0.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(
            text = "Reply: ${preview.take(40)}${if (preview.length > 40) "…" else ""}",
            color = ChatPalette.Accent,
            fontSize = 11.sp,
            modifier = Modifier.weight(1f, fill = false),
        )
        IconButton(
            onClick = onCancel,
            modifier = Modifier.size(28.dp),
        ) {
            Icon(
                imageVector = Icons.Filled.Close,
                contentDescription = "Cancel reply",
                tint = ChatPalette.TextDim,
            )
        }
    }
}

@Composable
private fun EditingBanner(preview: String, onCancel: () -> Unit) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .background(ChatPalette.Surface)
            .padding(start = 16.dp, end = 4.dp, top = 4.dp, bottom = 0.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(
            text = "Editing: ${preview.take(40)}${if (preview.length > 40) "…" else ""}",
            color = ChatPalette.Accent,
            fontSize = 11.sp,
            modifier = Modifier.weight(1f, fill = false),
        )
        IconButton(
            onClick = onCancel,
            modifier = Modifier.size(28.dp),
        ) {
            Icon(
                imageVector = Icons.Filled.Close,
                contentDescription = "Cancel edit",
                tint = ChatPalette.TextDim,
            )
        }
    }
}

@Composable
private fun SendStack(
    hasText: Boolean,
    editing: Boolean,
    onSend: () -> Unit,
    onAttach: () -> Unit,
) {
    Box(
        modifier = Modifier
            .size(StackSize)
            .clip(CircleShape),
        contentAlignment = Alignment.Center,
    ) {
        if (hasText) {
            IconButton(
                onClick = onSend,
                colors = IconButtonDefaults.iconButtonColors(
                    contentColor = ChatPalette.Surface,
                    
                    
                    containerColor = SendButtonContainer,
                ),
            ) {
                Icon(
                    imageVector = Icons.AutoMirrored.Filled.Send,
                    contentDescription = if (editing) "Save edit" else "Send",
                )
            }
        } else {
            
            
            IconButton(onClick = onAttach) {
                Icon(
                    imageVector = Icons.Filled.Add,
                    contentDescription = "Attach file",
                    tint = ChatPalette.TextDim,
                )
            }
        }
    }
}

private val StackSize = 40.dp
private val InputMinHeight = 46.dp
private val InputCornerRadius = 23.dp
private val SendButtonContainer = androidx.compose.ui.graphics.Color(0xFFD79921)
