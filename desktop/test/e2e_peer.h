
#pragma once

#include <QByteArray>
#include <QSocketNotifier>
#include <QString>
#include <QtTest/QtTest>

#include <fcntl.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <memory>
#include <optional>

namespace e2e_peer {

inline void KeepFromChildren() {
    const QByteArray value = qgetenv("HAOMA_E2E_PEER_FDS");
    for (const QByteArray& part : value.split(',')) {
        bool ok = false;
        const int fd = part.toInt(&ok);
        if (ok && fd > 2) {
            const int flags = fcntl(fd, F_GETFD);
            if (flags >= 0) {
                fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
            }
        }
    }
}

class PeerLink {
   public:
    PeerLink() = default;
    PeerLink(const PeerLink&) = delete;
    PeerLink& operator=(const PeerLink&) = delete;
    PeerLink(PeerLink&&) = delete;
    PeerLink& operator=(PeerLink&&) = delete;
    ~PeerLink() = default;

    bool Open(QString& why) {
        const QByteArray value = qgetenv("HAOMA_E2E_PEER_FDS");
        if (value.isEmpty()) {
            why = QStringLiteral("no peer driver");
            return false;
        }
        const QList<QByteArray> parts = value.split(',');
        bool askOk = false;
        bool answerOk = false;
        if (parts.size() == 2) {
            askFd_ = parts.at(0).toInt(&askOk);
            answerFd_ = parts.at(1).toInt(&answerOk);
        }
        if (!askOk || !answerOk || askFd_ < 0 || answerFd_ < 0) {
            why = QStringLiteral("HAOMA_E2E_PEER_FDS is not <ask fd>,<answer fd>");
            return false;
        }
        const int flags = fcntl(answerFd_, F_GETFL);
        if (flags < 0 || fcntl(answerFd_, F_SETFL, flags | O_NONBLOCK) < 0) {
            why = QStringLiteral("the answer fd is not open");
            return false;
        }
        notifier_ = std::make_unique<QSocketNotifier>(answerFd_, QSocketNotifier::Read);
        QObject::connect(notifier_.get(), &QSocketNotifier::activated, notifier_.get(), [this] { Read(); });
        return true;
    }

    std::optional<QString> Ask(const QString& ask, int timeoutMs, QString& why) {
        const QString verb = ask.section(QLatin1Char(' '), 0, 0);
        if (lost_) {
            why = verb + QStringLiteral(": an earlier ask got no answer in time");
            return std::nullopt;
        }
        const QByteArray line = ask.toUtf8() + '\n';
        qsizetype written = 0;
        while (written < line.size()) {
            const ssize_t n = write(askFd_, line.constData() + written, static_cast<size_t>(line.size() - written));
            if (n < 0 && errno == EINTR) {
                continue;
            }
            if (n <= 0) {
                why = verb + QStringLiteral(": the ask pipe is closed");
                return std::nullopt;
            }
            written += n;
        }
        const bool answered = QTest::qWaitFor([this] { return closed_ || buffer_.contains('\n'); }, timeoutMs);
        if (!buffer_.contains('\n')) {
            lost_ = !answered;
            why = verb + (answered ? QStringLiteral(": the answer pipe closed") : QStringLiteral(": no answer in time"));
            return std::nullopt;
        }
        const qsizetype end = buffer_.indexOf('\n');
        const QString answer = QString::fromUtf8(buffer_.left(end));
        buffer_.remove(0, end + 1);
        if (answer.startsWith(QLatin1StringView("fail"))) {
            why = verb + QStringLiteral(": ") + answer;
            return std::nullopt;
        }
        return answer;
    }

   private:
    void Read() {
        std::array<char, 4096> chunk{};
        for (;;) {
            const ssize_t n = read(answerFd_, chunk.data(), chunk.size());
            if (n > 0) {
                buffer_.append(chunk.data(), n);
                continue;
            }
            if (n < 0 && errno == EINTR) {
                continue;
            }
            if (n == 0) {
                closed_ = true;
                notifier_->setEnabled(false);
            }
            return;
        }
    }

    int askFd_ = -1;
    int answerFd_ = -1;
    std::unique_ptr<QSocketNotifier> notifier_;
    QByteArray buffer_;
    bool closed_ = false;
    bool lost_ = false;
};

}  
