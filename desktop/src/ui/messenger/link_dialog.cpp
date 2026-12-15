
#include "src/ui/messenger/link_dialog.h"

#include <QCloseEvent>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "src/core/events_map.h"

namespace haoma::desktop {
namespace {

QString Word(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

struct LabelText {
    QString text;
    QString name;
};

QLabel* PlainLabel(const LabelText& label, QWidget* parent) {
    auto* made = new QLabel(parent);
    made->setTextFormat(Qt::PlainText);
    made->setText(label.text);
    made->setWordWrap(true);
    made->setObjectName(label.name);
    return made;
}

}  

LinkDialog::LinkDialog(const QString& url, bool torBrowser, QWidget* parent) : QDialog(parent), url_(url) {
    setObjectName(QStringLiteral("linkDialog"));
    setWindowTitle(QStringLiteral("Open link"));
    setWindowModality(Qt::WindowModal);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(PlainLabel(
        {.text = QStringLiteral("This link opens outside Haoma:"), .name = QStringLiteral("linkQuestion")}, this));
    QLabel* address = PlainLabel({.text = url, .name = QStringLiteral("linkAddress")}, this);
    address->setTextInteractionFlags(Qt::NoTextInteraction);
    layout->addWidget(address);
    layout->addWidget(PlainLabel({.text = torBrowser ? QStringLiteral("Tor Browser keeps no history. Your other "
                                                                      "browser keeps this address in its history.")
                                                     : QStringLiteral("Your browser keeps this address in its history."),
                                  .name = QStringLiteral("linkWarning")},
                                 this));

    auto* buttons = new QDialogButtonBox(this);
    QPushButton* copy = buttons->addButton(QStringLiteral("Copy"), QDialogButtonBox::ActionRole);
    copy->setObjectName(QStringLiteral("linkCopy"));
    if (torBrowser) {
        QPushButton* tor = buttons->addButton(QStringLiteral("Open in Tor Browser"), QDialogButtonBox::AcceptRole);
        tor->setObjectName(QStringLiteral("linkOpenTor"));
        connect(tor, &QPushButton::clicked, this,
                [this] { emit OpenWanted(url_, Word(person_actions::kBrowserTor)); });
    }
    QPushButton* open = buttons->addButton(QStringLiteral("Open in browser"), QDialogButtonBox::AcceptRole);
    open->setObjectName(QStringLiteral("linkOpenDefault"));
    QPushButton* cancel = buttons->addButton(QDialogButtonBox::Cancel);
    cancel->setObjectName(QStringLiteral("linkCancel"));
    cancel->setDefault(true);
    cancel->setFocus();
    connect(copy, &QPushButton::clicked, this, [this] { emit CopyWanted(url_); });
    connect(open, &QPushButton::clicked, this,
            [this] { emit OpenWanted(url_, Word(person_actions::kBrowserDefault)); });
    connect(cancel, &QPushButton::clicked, this, [this] { emit CloseWanted(url_); });
    layout->addWidget(buttons);
}

void LinkDialog::reject() { emit CloseWanted(url_); }

void LinkDialog::closeEvent(QCloseEvent* event) {
    event->ignore();
    emit CloseWanted(url_);
}

}  
