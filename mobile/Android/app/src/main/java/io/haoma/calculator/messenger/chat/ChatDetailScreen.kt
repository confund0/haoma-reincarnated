package io.haoma.calculator.messenger.chat

import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.KeyboardArrowDown
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.haoma.calculator.HaomaApp
import io.haoma.calculator.log.Logger
import io.haoma.calculator.messenger.*
import io.haoma.calculator.messenger.calls.InCallBar
import io.haoma.calculator.messenger.EventKind
import io.haoma.calculator.messenger.FileEventBody
import io.haoma.calculator.messenger.MessengerStore
import io.haoma.calculator.messenger.Reaction
import io.haoma.calculator.messenger.TimelineEvent
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.drop
import kotlinx.coroutines.flow.filter
import kotlinx.coroutines.launch


@Composable
fun ChatDetailScreen(
    store: MessengerStore,
    chatId: String,
    onBack: () -> Unit,
) {
    val health by store.health.collectAsStateWithLifecycle()
    val typography = remember(health.chatFontScale) { HaomaTypography(health.chatFontScale) }
    val cache by remember(chatId) { store.timelineFor(chatId) }.collectAsStateWithLifecycle()
    val chats by store.chats.collectAsStateWithLifecycle()
    val activeCalls by store.activeCalls.collectAsStateWithLifecycle()
    val recordAudio by store.recordAudioGranted.collectAsStateWithLifecycle()
    val cameraGranted by store.cameraGranted.collectAsStateWithLifecycle()
    val drafts by store.drafts.collectAsStateWithLifecycle()
    val composeDraft = drafts[chatId] ?: ""
    val replyTargets by store.replyTargets.collectAsStateWithLifecycle()
    val replyTarget = replyTargets[chatId]
    val pendingTexts by store.pendingTexts.collectAsStateWithLifecycle()
    val pendingAnchors by store.pendingAnchors.collectAsStateWithLifecycle()
    val anchor = pendingAnchors[chatId]
    val chatSearch by store.chatSearch.collectAsStateWithLifecycle()
    val searchState = chatSearch?.takeIf { it.chatId == chatId }
    val chat = chats.firstOrNull { it.chatId == chatId }
    
    
    val systemLine = chatSystemLine(chat)
    val pendingHere = pendingTexts[chatId].orEmpty().filter { p ->
        p.msgId.isEmpty() || cache.events.none { it.msgId == p.msgId }
    }
    
    
    val presence = chat?.let { chatPresence(it) }
    
    
    val callHere = activeCalls.values
        .filter { it.chatId == chatId && !it.isTerminal }
        .maxByOrNull { it.startedAt }
    val callElsewhere = activeCalls.values.any {
        it.chatId != chatId && !it.isTerminal
    }
    var actionTarget by remember { mutableStateOf<TimelineEvent?>(null) }
    var reactPickerTarget by remember { mutableStateOf<TimelineEvent?>(null) }
    var editingTarget by remember { mutableStateOf<TimelineEvent?>(null) }
    var deleteConfirmTarget by remember { mutableStateOf<TimelineEvent?>(null) }
    var infoTarget by remember { mutableStateOf<TimelineEvent?>(null) }
    var filesPickerOpen by remember { mutableStateOf(false) }
    var fileActionTarget by remember { mutableStateOf<FileActionTarget?>(null) }
    var imageSaveTarget by remember { mutableStateOf<TimelineEvent?>(null) }
    var videoSaveTarget by remember { mutableStateOf<TimelineEvent?>(null) }
    
    
    var fullReplyTarget by remember { mutableStateOf<ReplyToSnapshot?>(null) }
    val clipboard = LocalClipboardManager.current
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    
    
    val saveImageLauncher = rememberLauncherForActivityResult(
        contract = remember { ActivityResultContracts.CreateDocument("image/*") },
    ) { uri ->
        val tgt = imageSaveTarget
        imageSaveTarget = null
        if (uri != null && tgt != null) {
            scope.launch { store.saveFileToUri(chatId, tgt.msgId, uri) }
        }
    }
    LaunchedEffect(imageSaveTarget) {
        val tgt = imageSaveTarget ?: return@LaunchedEffect
        val body = FileEventBody.fromJson(tgt.body)
        val name = body.name.ifEmpty { "image" }
        saveImageLauncher.launch(name)
    }
    
    
    val saveVideoLauncher = rememberLauncherForActivityResult(
        contract = remember { ActivityResultContracts.CreateDocument("video/*") },
    ) { uri ->
        val tgt = videoSaveTarget
        videoSaveTarget = null
        if (uri != null && tgt != null) {
            scope.launch { store.saveFileToUri(chatId, tgt.msgId, uri) }
        }
    }
    LaunchedEffect(videoSaveTarget) {
        val tgt = videoSaveTarget ?: return@LaunchedEffect
        val body = FileEventBody.fromJson(tgt.body)
        val name = body.name.ifEmpty { "video" }
        saveVideoLauncher.launch(name)
    }
    
    
    var pendingAttachUri by remember { mutableStateOf<Uri?>(null) }
    var showAttachSource by remember { mutableStateOf(false) }
    
    
    val attachLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument(),
    ) { uri ->
        pendingAttachUri = uri
    }
    
    
    val photoLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.PickVisualMedia(),
    ) { uri ->
        if (uri != null) pendingAttachUri = uri
    }

    
    val hostApp = context.applicationContext as HaomaApp
    val shareAttach by hostApp.pendingShareAttach.collectAsStateWithLifecycle()
    LaunchedEffect(shareAttach, chatId) {
        val sa = shareAttach
        if (sa != null && sa.chatId == chatId) {
            pendingAttachUri = sa.uri
            hostApp.pendingShareAttach.value = null
        }
    }

    LaunchedEffect(chatId) {
        store.loadTimeline(chatId)
        
        
        store.markRead(chatId)
        store.setClientFocus(chatId, 0)
    }
    DisposableEffect(chatId) {
        onDispose {
            store.setClientFocus("", 0)
            
            
            store.wipeAllOpenTransients()
            
            
            store.closeChatSearch()
        }
    }

    val viewerTarget by store.viewerTarget.collectAsStateWithLifecycle()
    val videoViewerTarget by store.videoViewerTarget.collectAsStateWithLifecycle()

    CompositionLocalProvider(LocalHaomaTypography provides typography) {
    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(ChatPalette.Surface),
    ) {
        ChatTitleBar(
            chat = chat,
            chatId = chatId,
            presence = presence,
            inCall = callHere != null,
            otherChatInCall = callElsewhere,
            canCall = recordAudio,
            cameraGranted = cameraGranted,
            onBack = onBack,
            onPlaceCall = { store.startCall(chatId) },
            onPlaceVideoCall = {
                store.startCall(chatId, listOf(CallModality.Audio, CallModality.Video))
            },
            onRequestCamera = {
                
                
                (context as? io.haoma.calculator.MainActivity)?.requestCameraIfNeeded()
            },
            onHangup = { store.hangupCallInChat(chatId) },
            onRotateTor = { store.rotateTorForChat(chatId) },
            onNewTorCircuit = { store.newTorCircuitForChat(chatId) },
            onToggleMute = {
                val nextMuted = chat?.notificationsMuted != true
                store.setChatMute(chatId, nextMuted)
            },
            onOpenSettings = { store.openChatSettings(chatId) },
            onViewFiles = { filesPickerOpen = true },
            onOpenSearch = { store.openChatSearch(chatId) },
            onOpenCallHistory = { store.openChatCallHistory(chatId) },
        )
        searchState?.let { s ->
            SearchBar(
                state = s,
                onQueryChange = { text -> store.setChatSearchQuery(text) },
                onSubmit = { q -> store.runChatSearch(chatId, q) },
                onStepOlder = { store.stepChatSearch(+1) },
                onStepNewer = { store.stepChatSearch(-1) },
                onClose = { store.closeChatSearch() },
            )
        }
        callHere?.let { call ->
            
            
            if (CallModality.Video in call.modalities) {
                Box(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clickable {
                            Logger.i(
                                "call",
                                "callwindow reopen from in-call-bar call=${call.callId.take(8)}",
                            )
                            store._callWindowOpen.value = true
                        },
                ) {
                    InCallBar(call = call, store = store)
                }
            } else {
                InCallBar(call = call, store = store)
            }
        }
        Box(modifier = Modifier.weight(1f).fillMaxWidth()) {
            if (cache.events.isEmpty() && pendingHere.isEmpty()) {
                EmptyChatHint(loading = cache.loading, systemLine = systemLine)
            } else {
                MessageList(
                    chatId = chatId,
                    events = cache.events,
                    pending = pendingHere,
                    systemLine = systemLine,
                    reactionsByTarget = cache.reactionsByTarget,
                    anchor = anchor,
                    onAnchorConsumed = { seq -> store.consumeAnchor(chatId, seq) },
                    onLongPress = { actionTarget = it },
                    onTapReaction = { ev, emoji -> store.toggleReaction(chatId, ev.msgId, emoji) },
                    onTapImage = { ev ->
                        
                        
                        val name = FileEventBody.fromJson(ev.body).name
                        store.openImageViewer(chatId, ev.msgId, name)
                    },
                    onTapVideo = { ev ->
                        
                        
                        val body = FileEventBody.fromJson(ev.body)
                        store.openVideoViewer(chatId, ev.msgId, body.name, body.mime)
                    },
                    onTapReplyChip = { snapshot ->
                        
                        
                        store.scrollToMsgId(chatId, snapshot.msgId) {
                            fullReplyTarget = snapshot
                        }
                    },
                    onScrolledToBottom = {
                        
                        
                        store.markRead(chatId)
                        store.setClientFocus(chatId, 0)
                    },
                )
            }
        }
        val health by store.health.collectAsStateWithLifecycle()
        
        
        val effectiveNick = chat?.nickOverride?.takeIf { it.isNotEmpty() }
            ?: health.selfNick.takeIf { it.isNotEmpty() }
            ?: "mynick"
        
        
        key(chatId) { ChatInput(
            composeDraft = composeDraft,
            onComposeChange = { text -> store.setDraft(chatId, text) },
            onSend = { text -> store.sendText(chatId, text) },
            editingTarget = editingTarget,
            onSubmitEdit = { target, text ->
                store.sendEdit(chatId, target.msgId, text)
                editingTarget = null
            },
            onCancelEdit = { editingTarget = null },
            replyTarget = replyTarget,
            onCancelReply = { store.clearReplyTarget(chatId) },
            
            
            onAttach = { showAttachSource = true },
            fromNick = effectiveNick,
            recentEmoji = store.recentEmoji.collectAsStateWithLifecycle().value,
            onEmojiPicked = { emoji -> store.recordEmojiPick(emoji) },
        ) }
    }

    if (showAttachSource) {
        AttachSourceSheet(
            onDismiss = { showAttachSource = false },
            onGallery = {
                showAttachSource = false
                photoLauncher.launch(
                    PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.ImageAndVideo),
                )
            },
            onFiles = {
                showAttachSource = false
                attachLauncher.launch(arrayOf("*/*"))
            },
        )
    }

    
    pendingAttachUri?.let { uri ->
        val peerLabel = chat?.peerId?.let { store.peerLabelFor(it) } ?: ""
        AttachPreviewScreen(
            uri = uri,
            peerLabel = peerLabel,
            onClose = { pendingAttachUri = null },
            onSend = { compressed, caption ->
                store.attachFromUri(chatId, uri, compressed, caption)
                pendingAttachUri = null
            },
        )
    }
    viewerTarget?.let { target ->
        if (target.chatId == chatId) FullScreenImageViewer(store, target)
    }
    videoViewerTarget?.let { target ->
        if (target.chatId == chatId) FullScreenVideoViewer(store, target)
    }

    actionTarget?.let { target ->
        MessageActionSheet(
            target = target,
            onDismiss = { actionTarget = null },
            onReact = {
                reactPickerTarget = target
                actionTarget = null
            },
            onReply = {
                
                
                editingTarget = null
                store.setReplyTarget(chatId, target)
                actionTarget = null
            },
            onEdit = {
                
                store.clearReplyTarget(chatId)
                editingTarget = target
                actionTarget = null
            },
            onDelete = {
                deleteConfirmTarget = target
                actionTarget = null
            },
            onInfo = {
                infoTarget = target
                actionTarget = null
            },
            onCopy = {
                val text = target.bodyTextOrEmpty()
                if (text.isNotEmpty()) {
                    clipboard.setText(AnnotatedString(text))
                }
                actionTarget = null
            },
            onViewAttachment = {
                fileActionTarget = target.toFileActionTarget()
                actionTarget = null
            },
            onSaveImage = {
                imageSaveTarget = target
                actionTarget = null
            },
            onCopyImage = {
                scope.launch {
                    val res = store.openFile(chatId, target.msgId) ?: return@launch
                    copyImageToClipboard(context, res.path)
                }
                actionTarget = null
            },
            onSaveVideo = {
                videoSaveTarget = target
                actionTarget = null
            },
            onViewMedia = {
                val mime = FileEventBody.fromJson(target.body).mime
                scope.launch {
                    val res = store.openFile(chatId, target.msgId) ?: return@launch
                    launchView(context, res.path, mime)
                }
                actionTarget = null
            },
            onShareAttachment = {
                val mime = FileEventBody.fromJson(target.body).mime
                scope.launch {
                    val res = store.openFile(chatId, target.msgId) ?: return@launch
                    launchShare(context, res.path, mime)
                }
                actionTarget = null
            },
            onRetryDownload = {
                store.retryFailedFiles()
                actionTarget = null
            },
        )
    }
    reactPickerTarget?.let { target ->
        val recentEmoji by store.recentEmoji.collectAsStateWithLifecycle()
        EmojiPickerDialog(
            recent = recentEmoji,
            onPicked = { emoji ->
                store.recordEmojiPick(emoji)
                store.toggleReaction(chatId, target.msgId, emoji)
                reactPickerTarget = null
            },
            onDismiss = { reactPickerTarget = null },
        )
    }
    deleteConfirmTarget?.let { target ->
        DeleteMessageDialog(
            preview = target.bodyTextOrEmpty(),
            onConfirm = {
                store.sendDelete(chatId, target.msgId)
                deleteConfirmTarget = null
            },
            onDismiss = { deleteConfirmTarget = null },
        )
    }
    infoTarget?.let { target ->
        MessageInfoSheet(
            target = target,
            chat = chat,
            reactions = cache.reactionsByTarget[target.msgId].orEmpty(),
            onDismiss = { infoTarget = null },
        )
    }
    if (filesPickerOpen) {
        FilesPickerDialog(
            chatId = chatId,
            store = store,
            onDismiss = { filesPickerOpen = false },
        )
    }
    fileActionTarget?.let { target ->
        FileActionDialog(
            chatId = chatId,
            target = target,
            store = store,
            onDismiss = { fileActionTarget = null },
        )
    }
    fullReplyTarget?.let { snapshot ->
        FullReplyOverlay(snapshot = snapshot, onDismiss = { fullReplyTarget = null })
    }
    }
}

@Composable
private fun DeleteMessageDialog(
    preview: String,
    onConfirm: () -> Unit,
    onDismiss: () -> Unit,
) {
    val short = if (preview.length > 80) preview.take(80) + "…" else preview
    MaterialTheme(
        colorScheme = darkColorScheme(
            surface = ChatPalette.InboundBubble,
            onSurface = ChatPalette.Text,
            background = ChatPalette.InboundBubble,
            onBackground = ChatPalette.Text,
        ),
    ) {
        AlertDialog(
            onDismissRequest = onDismiss,
            title = { Text("Delete message?", color = ChatPalette.Text) },
            text = {
                Text(
                    text = if (short.isEmpty())
                        "This removes the message for both ends. This can't be undone."
                    else
                        "“$short”\n\nThis removes the message for both ends. This can't be undone.",
                    color = ChatPalette.TextDim,
                )
            },
            confirmButton = {
                TextButton(onClick = onConfirm) {
                    Text("Delete", color = ChatPalette.Bad, fontWeight = FontWeight.SemiBold)
                }
            },
            dismissButton = {
                TextButton(onClick = onDismiss) {
                    Text("Cancel", color = ChatPalette.Text)
                }
            },
            containerColor = ChatPalette.InboundBubble,
        )
    }
}

@Composable
private fun MessageList(
    chatId: String,
    events: List<TimelineEvent>,
    pending: List<PendingText>,
    systemLine: String?,
    reactionsByTarget: Map<String, Map<String, Reaction>>,
    anchor: AnchorState?,
    onAnchorConsumed: (Long) -> Unit,
    onLongPress: (TimelineEvent) -> Unit,
    onTapReaction: (TimelineEvent, String) -> Unit,
    onTapImage: (TimelineEvent) -> Unit,
    onTapVideo: (TimelineEvent) -> Unit,
    onTapReplyChip: (ReplyToSnapshot) -> Unit,
    onScrolledToBottom: () -> Unit,
) {
    val state = rememberLazyListState()
    
    
    val newestFirst = remember(events) {
        events.asReversed().filter { it.kind != EventKind.REACTION }
    }
    
    
    LaunchedEffect(events.size, pending.size) {
        if ((events.isNotEmpty() || pending.isNotEmpty()) && anchor == null) state.scrollToItem(0)
    }
    
    
    val pulseEvents = remember(chatId) { MutableSharedFlow<String>(replay = 0) }
    
    
    val scrolledSeq = remember(chatId) { mutableStateOf(0L) }
    LaunchedEffect(anchor?.seq, events.size) {
        val a = anchor ?: return@LaunchedEffect
        if (a.seq == scrolledSeq.value) {
            onAnchorConsumed(a.seq)
            return@LaunchedEffect
        }
        val idx = newestFirst.indexOfFirst { it.msgId == a.msgId }
        if (idx >= 0) {
            scrolledSeq.value = a.seq
            
            
            state.animateScrollToItem(idx + pending.size)
            
            
            pulseEvents.emit(a.msgId)
            onAnchorConsumed(a.seq)
        }
    }
    
    
    LaunchedEffect(state) {
        snapshotFlow { state.firstVisibleItemIndex }
            .distinctUntilChanged()
            .drop(1)
            .filter { it == 0 }
            .collect { onScrolledToBottom() }
    }
    
    
    val showJumpToBottom by remember(state) {
        derivedStateOf {
            state.firstVisibleItemIndex > 0 || state.firstVisibleItemScrollOffset > 24
        }
    }
    val coroutineScope = rememberCoroutineScope()
    Box(modifier = Modifier.fillMaxSize()) {
        LazyColumn(
            state = state,
            modifier = Modifier.fillMaxSize(),
            reverseLayout = true,
            contentPadding = PaddingValues(vertical = 8.dp),
        ) {
            
            
            items(items = pending.asReversed(), key = { "pending:${it.localId}" }) { p ->
                PendingTextBubble(p)
            }
            items(items = newestFirst, key = { rowKey(it) }) { ev ->
                when (ev.kind) {
                    EventKind.TEXT, EventKind.FILE -> MessageBubble(
                        event = ev,
                        reactions = reactionsByTarget[ev.msgId].orEmpty(),
                        pulseEvents = pulseEvents,
                        onLongPress = onLongPress,
                        onTapReaction = onTapReaction,
                        onTapImage = onTapImage,
                        onTapVideo = onTapVideo,
                        onTapReplyChip = onTapReplyChip,
                    )
                    else -> SystemBreadcrumb(event = ev)
                }
            }
            
            if (systemLine != null) {
                item(key = "system-line") { ChatSystemLineRow(systemLine) }
            }
        }
        AnimatedVisibility(
            visible = showJumpToBottom,
            modifier = Modifier
                .align(Alignment.BottomEnd)
                .padding(end = 12.dp, bottom = 12.dp),
            enter = fadeIn(),
            exit = fadeOut(),
        ) {
            Surface(
                onClick = {
                    coroutineScope.launch { state.animateScrollToItem(0) }
                },
                shape = CircleShape,
                color = ChatPalette.InboundBubble,
                contentColor = ChatPalette.Accent,
                shadowElevation = 4.dp,
                modifier = Modifier.size(40.dp),
            ) {
                Box(contentAlignment = Alignment.Center) {
                    Icon(
                        imageVector = Icons.Filled.KeyboardArrowDown,
                        contentDescription = "Jump to latest",
                    )
                }
            }
        }
    }
}

private fun rowKey(ev: TimelineEvent): String =
    if (ev.msgId.isNotEmpty()) "msg:${ev.msgId}" else "seq:${ev.recvSeq}"


private fun TimelineEvent.toFileActionTarget(): FileActionTarget {
    val body = FileEventBody.fromJson(this.body)
    val nowSec = System.currentTimeMillis() / 1000L
    val withinWindow = nowSec - this.senderTs < 86_400L
    return FileActionTarget(
        msgId = this.msgId,
        displayName = body.name,
        mime = body.mime,
        state = body.state,
        isOutbound = this.isOutbound,
        deletable = this.isOutbound && !this.isTombstoned && withinWindow,
    )
}


@Composable
private fun EmptyChatHint(loading: Boolean, systemLine: String?) {
    Box(
        modifier = Modifier.fillMaxSize().padding(24.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(
            text = when {
                loading -> "Loading history…"
                systemLine != null -> systemLine
                else -> "No messages yet — say hi."
            },
            color = ChatPalette.TextDim,
            fontSize = 14.sp,
        )
    }
}


@Composable
private fun ChatSystemLineRow(line: String) {
    Box(
        modifier = Modifier.fillMaxWidth().padding(horizontal = 24.dp, vertical = 8.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(
            text = line,
            color = ChatPalette.TextFaint,
            fontFamily = FontFamily.Monospace,
            fontSize = LocalHaomaTypography.current.breadcrumb,
        )
    }
}


@Composable
private fun PendingTextBubble(p: PendingText) {
    Column(horizontalAlignment = Alignment.End, modifier = Modifier.fillMaxWidth()) {
        MessageBubble(event = p.asTimelineEvent())
        if (p.isFailed) {
            Text(
                text = "Failed: ${p.failedReason}",
                color = ChatPalette.Bad,
                fontSize = LocalHaomaTypography.current.bubbleSmall,
                modifier = Modifier.padding(horizontal = 12.dp, vertical = 2.dp),
            )
        }
    }
}
