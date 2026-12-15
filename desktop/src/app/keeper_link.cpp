
#include "src/app/keeper_link.h"

#include <QLoggingCategory>
#include <QSocketNotifier>

#include <array>
#include <cerrno>
#include <cstring>
#include <span>
#include <sys/socket.h>
#include <unistd.h>

namespace haoma::desktop {

namespace {

Q_LOGGING_CATEGORY(lcKeeper, "haoma.keeper")

constexpr std::size_t kKeeperEnd = 0;
constexpr std::size_t kOurEnd = 1;
constexpr int kSendFlags = MSG_DONTWAIT | MSG_NOSIGNAL;
constexpr int kKillWaitMs = 1000;
constexpr qsizetype kHeldGrowth = 2;
constexpr int kExecFailed = 127;

void AppendHeld(QByteArray& held, QByteArrayView bytes) {
    if (held.size() + bytes.size() > held.capacity()) {
        QByteArray grown;
        grown.reserve((held.size() + bytes.size()) * kHeldGrowth);
        grown.append(held.constData(), held.size());
        if (!held.isEmpty()) {
            ::explicit_bzero(held.data(), static_cast<std::size_t>(held.size()));
        }
        held.swap(grown);
    }
    held.append(bytes);
}

}  

KeeperLink::KeeperLink(Options options, Hooks hooks)
    : options_(std::move(options)), hooks_(std::move(hooks)) {
    process_.setProcessChannelMode(options_.forwardStderr ? QProcess::ForwardedErrorChannel
                                                          : QProcess::SeparateChannels);
    connect(&process_, &QProcess::readyReadStandardOutput, this, &KeeperLink::OnStdout);
    connect(&process_, &QProcess::readyReadStandardError, this, &KeeperLink::OnStderr);
    connect(&process_, &QProcess::finished, this, &KeeperLink::OnFinished);
    connect(&process_, &QProcess::errorOccurred, this, &KeeperLink::OnError);
}

KeeperLink::~KeeperLink() {
    disconnect(&process_, nullptr, this, nullptr);
    CloseWriteEnd();
    if (process_.state() != QProcess::NotRunning) {
        process_.kill();
        process_.waitForFinished(kKillWaitMs);
    }
}

void KeeperLink::Start() {
    if (started_) {
        return;
    }
    started_ = true;
    if (options_.program.isEmpty()) {
        qCDebug(lcKeeper) << "no keeper program; starting nothing";
        return;
    }

    std::array<int, 2> fds{-1, -1};
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds.data()) != 0) {
        qCWarning(lcKeeper) << "socketpair failed:" << std::strerror(errno) << "; the keeper does not start";
        Gone();
        return;
    }
    const int readFd = fds[kKeeperEnd];
    writeFd_ = fds[kOurEnd];
    static_cast<void>(::shutdown(writeFd_, SHUT_RD));

    process_.setStandardInputFile(QProcess::nullDevice());
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("XDG_ACTIVATION_TOKEN"));
    env.remove(QStringLiteral("DESKTOP_STARTUP_ID"));
    process_.setProcessEnvironment(env);
    process_.setChildProcessModifier([readFd]() {
        if (::dup2(readFd, STDIN_FILENO) < 0) {
            ::_exit(kExecFailed);
        }
    });
    process_.start(options_.program, options_.arguments);
    ::close(readFd);

    if (writeFd_ < 0) {
        return;
    }
    writable_ = std::make_unique<QSocketNotifier>(writeFd_, QSocketNotifier::Write, this);
    writable_->setEnabled(false);
    connect(writable_.get(), &QSocketNotifier::activated, this, &KeeperLink::Flush);
}

void KeeperLink::Write(const QByteArray& line) {
    if (options_.program.isEmpty() || !started_ || stopping_ || writeFd_ < 0) {
        qCDebug(lcKeeper) << "dropping a line to the keeper, size" << line.size();
        return;
    }

    if (!pending_.isEmpty()) {
        AppendHeld(pending_, line);
        return;
    }

    const QByteArrayView bytes(line);
    qsizetype offset = 0;
    while (offset < bytes.size()) {
        const QByteArrayView rest = bytes.sliced(offset);
        const ssize_t written = ::send(writeFd_, rest.data(), static_cast<std::size_t>(rest.size()), kSendFlags);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN) {
                break;
            }
            qCDebug(lcKeeper) << "write to the keeper failed:" << std::strerror(errno);
            CloseWriteEnd();
            return;
        }
        if (written == 0) {
            break;
        }
        offset += written;
    }
    if (offset < bytes.size()) {
        AppendHeld(pending_, bytes.sliced(offset));
        writable_->setEnabled(true);
    }
}

void KeeperLink::Flush() {
    ssize_t written = 0;
    for (;;) {
        written = ::send(writeFd_, pending_.constData(), static_cast<std::size_t>(pending_.size()), kSendFlags);
        if (written < 0 && errno == EINTR) {
            continue;
        }
        break;
    }
    if (written < 0) {
        if (errno == EAGAIN) {
            return;
        }
        qCDebug(lcKeeper) << "write to the keeper failed:" << std::strerror(errno);
        CloseWriteEnd();
        return;
    }

    const auto sent = static_cast<std::size_t>(written);
    const std::span<char> held(pending_.data(), static_cast<std::size_t>(pending_.size()));
    const std::size_t remaining = held.size() - sent;
    if (remaining > 0) {
        std::memmove(held.data(), held.subspan(sent).data(), remaining);
    }
    ::explicit_bzero(held.subspan(remaining).data(), sent);
    pending_.resize(static_cast<qsizetype>(remaining));
    if (pending_.isEmpty()) {
        writable_->setEnabled(false);
    }
}

void KeeperLink::CloseInput() {
    stopping_ = true;
    closedAt_ = std::chrono::steady_clock::now();
    CloseWriteEnd();
    qCDebug(lcKeeper) << "closing the keeper's input";
}

bool KeeperLink::WaitStopped() {
    if (process_.state() == QProcess::NotRunning) {
        return true;
    }
    const auto elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - closedAt_);
    const auto remaining = options_.stopCap - elapsed;
    const int waitMs = remaining.count() > 0 ? static_cast<int>(remaining.count()) : 0;
    if (process_.waitForFinished(waitMs)) {
        return true;
    }
    process_.kill();
    process_.waitForFinished(kKillWaitMs);
    qCWarning(lcKeeper) << "the keeper did not stop in time; killed";
    return false;
}

bool KeeperLink::Running() const {
    return process_.state() != QProcess::NotRunning;
}

qsizetype KeeperLink::PendingBytesForTest() const {
    return pending_.size();
}

void KeeperLink::OnStdout() {
    process_.setReadChannel(QProcess::StandardOutput);
    while (process_.canReadLine()) {
        QByteArray line = process_.readLine();
        if (line.endsWith('\n')) {
            line.chop(1);
        }
        if (line.endsWith('\r')) {
            line.chop(1);
        }
        qCDebug(lcKeeper) << "line from the keeper, size" << line.size();
        if (hooks_.onLine) {
            hooks_.onLine(line);
        }
    }
}

void KeeperLink::OnStderr() {
    process_.setReadChannel(QProcess::StandardError);
    while (process_.canReadLine()) {
        QByteArray line = process_.readLine();
        if (line.endsWith('\n')) {
            line.chop(1);
        }
        if (line.endsWith('\r')) {
            line.chop(1);
        }
        qCDebug(lcKeeper).noquote() << QString::fromUtf8(line);
    }
}

void KeeperLink::OnFinished() {
    const int exitCode = process_.exitCode();
    const QProcess::ExitStatus status = process_.exitStatus();
    exitedCleanly_ = exitCode == 0 && status == QProcess::NormalExit;
    if (stopping_) {
        qCDebug(lcKeeper) << "the keeper exited, code" << exitCode << "status" << status;
    } else {
        qCWarning(lcKeeper) << "the keeper exited, code" << exitCode << "status" << status;
        Gone();
    }
}

void KeeperLink::OnError(QProcess::ProcessError error) {
    if (error == QProcess::FailedToStart) {
        Gone();
        return;
    }
    qCDebug(lcKeeper) << "keeper process error" << error;
}

void KeeperLink::CloseWriteEnd() {
    if (!pending_.isEmpty()) {
        ::explicit_bzero(pending_.data(), static_cast<std::size_t>(pending_.size()));
        pending_.clear();
    }
    if (writeFd_ < 0) {
        return;
    }
    writable_.reset();
    ::close(writeFd_);
    writeFd_ = -1;
}

void KeeperLink::Gone() {
    if (goneTold_ || stopping_) {
        return;
    }
    goneTold_ = true;
    CloseWriteEnd();
    if (hooks_.onGone) {
        hooks_.onGone();
    }
}

}  
