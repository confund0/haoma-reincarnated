
#include "src/app/clipboard_owner.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QMimeData>

#include <memory>
#include <utility>

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcClipboardOwner, "haoma.clipboard")

constexpr const char* kSerialProperty = "haomaCopySerial";

}  

ClipboardOwner::ClipboardOwner(std::chrono::milliseconds clearAfter, std::function<void()> timerRan)
    : timerRan_(std::move(timerRan)) {
    timer_.setSingleShot(true);
    timer_.setInterval(clearAfter);
    connect(&timer_, &QTimer::timeout, this, [this] {
        qCDebug(lcClipboardOwner) << "the copy's time ran out";
        timerRan_();
    });
}

void ClipboardOwner::Put(const clipboard::Copy& copy) {
    auto data = std::make_unique<QMimeData>();
    if (!copy.text.isEmpty()) {
        data->setText(copy.text);
    }
    if (!copy.html.isEmpty()) {
        data->setHtml(copy.html);
    }
    if (!copy.image.isNull()) {
        data->setImageData(copy.image);
    }
    MarkHidden(*data);
    data->setProperty(kSerialProperty, static_cast<qulonglong>(++serial_));
    put_ = data.get();
    QGuiApplication::clipboard()->setMimeData(data.release(), QClipboard::Clipboard);
    timer_.start();
    qCDebug(lcClipboardOwner) << "copy put on the clipboard, marked; cleared in" << timer_.interval() << "ms";
}

void ClipboardOwner::Clear() {
    timer_.stop();
    if (put_ == nullptr) {
        return;
    }
    QClipboard* clipboard = QGuiApplication::clipboard();
    const QMimeData* now = clipboard->mimeData(QClipboard::Clipboard);
    if (now == put_ && now != nullptr && now->property(kSerialProperty).toULongLong() == serial_) {
        clipboard->clear(QClipboard::Clipboard);
        qCDebug(lcClipboardOwner) << "decided: the clipboard held the client's copy; cleared";
    } else {
        qCDebug(lcClipboardOwner) << "decided: the clipboard holds another copy since; kept";
    }
    put_ = nullptr;
}

void ClipboardOwner::ClearSelection() {
    QClipboard* clipboard = QGuiApplication::clipboard();
    if (clipboard->supportsSelection() && clipboard->ownsSelection()) {
        clipboard->clear(QClipboard::Selection);
        qCDebug(lcClipboardOwner) << "decided: the primary selection was the client's; cleared";
    }
}

}  
