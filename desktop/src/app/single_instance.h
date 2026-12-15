
#pragma once

#include <QByteArray>
#include <QHash>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QObject>
#include <QString>

#include <chrono>
#include <memory>

namespace haoma::desktop {

[[nodiscard]] QString InstanceName(const QString& dataDir);

class SingleInstance : public QObject {
    Q_OBJECT

   public:
    struct Options {
        QString dir;   
        QString name;  
        std::chrono::milliseconds lockWait{30000};
        std::chrono::milliseconds connectWait{1000};
    };

    enum class Role { First, Second, Failed };

    explicit SingleInstance(Options options, QObject* parent = nullptr);

    Role Start(const QByteArray& token);

    void StopListening();

   signals:
    void ShowAsked(const QByteArray& token);

   private:
    void Listen(const QString& sockPath);
    void OnNewConnection();
    void ReadLine(QLocalSocket* socket);

    Options options_;
    std::unique_ptr<QLockFile> lock_;
    std::unique_ptr<QLocalServer> server_;
    QHash<QLocalSocket*, QByteArray> buffers_;
};

}  
