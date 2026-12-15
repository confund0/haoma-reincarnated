package io.haoma.calculator.messenger

import android.graphics.Bitmap
import android.media.MediaMetadataRetriever
import android.net.Uri
import android.util.Base64
import io.haoma.calculator.core.ipc.FrameType
import io.haoma.calculator.log.Logger
import io.haoma.calculator.saf.SafBridge
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext


fun MessengerStore.attachFromUri(
    chatId: String,
    uri: Uri,
    compressed: Boolean = true,
    caption: String = "",
) {
    if (chatId.isEmpty()) return
    val ctx = appContext ?: run {
        appendStatus("attach: no app context", level = StatusLevel.WARN)
        return
    }
    val peerId = _chats.value.firstOrNull { it.chatId == chatId }?.peerId.orEmpty()
    if (peerId.isEmpty()) {
        appendStatus("attach: chat not found ($chatId)", level = StatusLevel.WARN)
        return
    }
    scope.launch {
        val c = ipc ?: run {
            appendStatus("attach: ipc not connected", level = StatusLevel.WARN)
            return@launch
        }
        val copied = try {
            withContext(Dispatchers.IO) { SafBridge.copyUriToCache(ctx, uri) }
        } catch (t: Throwable) {
            
            appendStatus("attach copy failed: ${t.javaClass.simpleName}", level = StatusLevel.WARN)
            return@launch
        }
        try {
            val mode = if (compressed) "compressed" else "original"
            val reply = c.request(
                type = FrameType.SendFile,
                payload = SendFileRequest(peerId, copied.path, mode, caption).toJson(),
                timeout = SEND_REQUEST_TIMEOUT,
            )
            if (reply.type == FrameType.Error) {
                val err = reply.payload?.let(ErrorPayload::fromJson)
                
                appendStatus("attach error: ${err?.code ?: "?"}", level = StatusLevel.WARN)
            } else {
                val resp = reply.payload?.let(SendFileResponse::fromJson)
                
                
                appendStatus(
                    "attach (${humanBytes(resp?.size ?: 0L)})",
                    level = StatusLevel.INFO,
                )
                if (resp?.envelopeId?.isNotEmpty() == true) {
                    rememberEnvelope(resp.envelopeId, chatId)
                }
            }
        } catch (t: Throwable) {
            appendStatus("attach failed: ${t.message ?: "?"}", level = StatusLevel.WARN)
        } finally {
            withContext(Dispatchers.IO) { SafBridge.deleteCacheCopy(copied.path) }
        }
    }
}


suspend fun MessengerStore.listFilesFor(chatId: String): List<FileEntry> {
    if (chatId.isEmpty()) return emptyList()
    val c = ipc ?: run {
        appendStatus("files: ipc not connected", level = StatusLevel.WARN)
        return emptyList()
    }
    return try {
        val reply = c.request(
            type = FrameType.ListFiles,
            payload = ListFilesRequest(chatId).toJson(),
        )
        if (reply.type == FrameType.Error) {
            val err = reply.payload?.let(ErrorPayload::fromJson)
            appendStatus("files error: ${err?.message ?: "?"}", level = StatusLevel.WARN)
            emptyList()
        } else {
            reply.payload?.let(FilesListResponse::fromJson)?.files.orEmpty()
        }
    } catch (t: Throwable) {
        appendStatus("files failed: ${t.message ?: "?"}", level = StatusLevel.WARN)
        emptyList()
    }
}


suspend fun MessengerStore.saveFileToUri(chatId: String, msgId: String, destUri: Uri): Boolean {
    if (chatId.isEmpty() || msgId.isEmpty()) return false
    val ctx = appContext ?: run {
        appendStatus("save: no app context", level = StatusLevel.WARN)
        return false
    }
    val c = ipc ?: run {
        appendStatus("save: ipc not connected", level = StatusLevel.WARN)
        return false
    }
    val tempDir = withContext(Dispatchers.IO) { SafBridge.saveOutDir(ctx) }
    return try {
        val reply = c.request(
            type = FrameType.SaveFile,
            payload = SaveFileRequest(chatId, msgId, tempDir.absolutePath).toJson(),
        )
        if (reply.type == FrameType.Error) {
            val err = reply.payload?.let(ErrorPayload::fromJson)
            appendStatus("save error: ${err?.message ?: "?"}", level = StatusLevel.WARN)
            return false
        }
        val resp = reply.payload?.let(SaveFileResponse::fromJson)
        val tempPath = resp?.fullPath.orEmpty()
        if (tempPath.isEmpty()) {
            appendStatus("save: empty path from daemon", level = StatusLevel.WARN)
            return false
        }
        val bytes = withContext(Dispatchers.IO) {
            SafBridge.copyDaemonOutputToUri(ctx, tempPath, destUri)
        }
        appendStatus("saved (${humanBytes(bytes)})", level = StatusLevel.INFO)
        true
    } catch (t: Throwable) {
        appendStatus("save failed: ${t.message ?: "?"}", level = StatusLevel.WARN)
        false
    }
}


suspend fun MessengerStore.openFile(chatId: String, msgId: String): OpenResult? {
    if (chatId.isEmpty() || msgId.isEmpty()) return null
    val c = ipc ?: run {
        appendStatus("open: ipc not connected", level = StatusLevel.WARN)
        return null
    }
    return try {
        val reply = c.request(
            type = FrameType.OpenFile,
            payload = OpenFileRequest(chatId, msgId).toJson(),
        )
        if (reply.type == FrameType.Error) {
            val err = reply.payload?.let(ErrorPayload::fromJson)
            appendStatus("open error: ${err?.message ?: "?"}", level = StatusLevel.WARN)
            null
        } else {
            val resp = reply.payload?.let(OpenFileReadyResponse::fromJson) ?: return null
            
            
            _openTransientMsgIds.update { it + msgId }
            OpenResult(
                path = resp.fullPath,
                sniffedMime = resp.sniffedMime,
                matches = resp.mimeMatches,
            )
        }
    } catch (t: Throwable) {
        appendStatus("open failed: ${t.message ?: "?"}", level = StatusLevel.WARN)
        null
    }
}


suspend fun MessengerStore.openImageBytes(chatId: String, msgId: String): ByteArray? {
    if (chatId.isEmpty() || msgId.isEmpty()) return null
    _imageBytesByMsgId.value[msgId]?.let { return it }
    val c = ipc ?: run {
        appendStatus("image: ipc not connected", level = StatusLevel.WARN)
        return null
    }
    return try {
        val reply = c.request(
            type = FrameType.ImageStream,
            payload = ImageStreamRequest(chatId, msgId).toJson(),
        )
        if (reply.type == FrameType.Error) {
            val err = reply.payload?.let(ErrorPayload::fromJson)
            appendStatus("image error: ${err?.message ?: "?"}", level = StatusLevel.WARN)
            null
        } else {
            val resp = reply.payload?.let(ImageStreamReadyResponse::fromJson) ?: return null
            val bytes = withContext(Dispatchers.Default) {
                Base64.decode(resp.bytesB64, Base64.DEFAULT)
            }
            if (bytes.isEmpty()) {
                appendStatus("image: empty payload", level = StatusLevel.WARN)
                null
            } else {
                _imageBytesByMsgId.update { it + (msgId to bytes) }
                bytes
            }
        }
    } catch (t: Throwable) {
        appendStatus("image failed: ${t.message ?: "?"}", level = StatusLevel.WARN)
        null
    }
}


fun MessengerStore.recordImageDims(msgId: String, width: Int, height: Int) {
    if (msgId.isEmpty() || width <= 0 || height <= 0) return
    _imageDimsByMsgId.update { it + (msgId to (width to height)) }
}


fun MessengerStore.openImageViewer(chatId: String, msgId: String, displayName: String) {
    if (chatId.isEmpty() || msgId.isEmpty()) return
    _viewerTarget.value = ViewerTarget(chatId, msgId, displayName)
}


fun MessengerStore.closeImageViewer() {
    _viewerTarget.value = null
}


fun MessengerStore.wipeAllOpenTransients() {
    val ids = _openTransientMsgIds.value
    if (ids.isEmpty()) return
    _openTransientMsgIds.value = emptySet()
    val c = ipc ?: return
    scope.launch {
        for (id in ids) {
            try {
                c.request(
                    type = FrameType.WipeOpenTransient,
                    payload = WipeOpenTransientRequest(id).toJson(),
                )
            } catch (_: Throwable) {
                
                
            }
        }
    }
}


internal fun MessengerStore.clearImageCaches() {
    _imageBytesByMsgId.update { current ->
        for (b in current.values) b.fill(0)
        emptyMap()
    }
    _imageDimsByMsgId.value = emptyMap()
    _viewerTarget.value = null
    clearVideoCaches()
    wipeAllOpenTransients()
}


internal fun MessengerStore.clearVideoCaches() {
    _videoThumbsByMsgId.update { current ->
        for (b in current.values) b?.recycle()
        emptyMap()
    }
    _videoTransientByMsgId.value = emptyMap()
    _videoViewerTarget.value = null
}


suspend fun MessengerStore.openVideoForBubble(chatId: String, msgId: String) {
    if (chatId.isEmpty() || msgId.isEmpty()) return
    if (_videoThumbsByMsgId.value.containsKey(msgId)) return
    val result = openFile(chatId, msgId) ?: return
    if (result.path.isEmpty()) return
    _videoTransientByMsgId.update { it + (msgId to result.path) }
    val bitmap = withContext(Dispatchers.IO) {
        val mmr = MediaMetadataRetriever()
        try {
            mmr.setDataSource(result.path)
            mmr.getFrameAtTime(0L, MediaMetadataRetriever.OPTION_CLOSEST_SYNC)
        } catch (t: Throwable) {
            Logger.w("video-thumb", "frame extract failed msg=$msgId err=${t.message ?: "?"}")
            null
        } finally {
            runCatching { mmr.release() }
        }
    }
    _videoThumbsByMsgId.update { it + (msgId to bitmap) }
}


fun MessengerStore.openVideoViewer(chatId: String, msgId: String, displayName: String, mime: String) {
    if (chatId.isEmpty() || msgId.isEmpty()) return
    val path = _videoTransientByMsgId.value[msgId] ?: return
    _videoViewerTarget.value = VideoViewerTarget(chatId, msgId, displayName, path, mime)
}


fun MessengerStore.closeVideoViewer() {
    _videoViewerTarget.value = null
}
