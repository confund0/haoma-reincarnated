
#include "src/ui/landing_page.h"

#include <QCoreApplication>
#include <QLabel>
#include <QScrollArea>
#include <QVBoxLayout>

namespace haoma::desktop {
namespace {

constexpr int kColumnWidth = 640;

}  

QString LandingPage::Statement() {
    return QStringLiteral(
        "What this app hides on this computer\n"
        "\n"
        "It hides your messages from a person who uses the same login on "
        "this computer, with no admin rights and no tools.\n"
        "\n"
        "• Messages, contacts and attachments stay encrypted in the app's "
        "data folder. A file leaves the app only when you save it "
        "somewhere else.\n"
        "• A copy is marked so that clipboard history leaves it out, on "
        "the systems that read the mark. If the clipboard still holds "
        "the copy after a while, the app clears it.\n"
        "• Notifications are disguised as reminders from Notes, or turned "
        "off, as your settings say.\n"
        "• A link opens only after you see the full address. The browser "
        "keeps it in its history.\n"
        "• When you are away, the idle lock shows the notes again.\n"
        "\n"
        "What it does not hide\n"
        "\n"
        "• What a person with admin rights or a tool can see: keyloggers, "
        "monitoring software, other accounts, core dumps, swap, the memory "
        "of the running app, and the name of the data folder.\n"
        "• The notes. The notes you keep in Notes are plain files and are "
        "not private.");
}

LandingPage::LandingPage(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("landingPage"));

    auto* statement = new QLabel(Statement());
    statement->setObjectName(QStringLiteral("landingStatement"));
    statement->setWordWrap(true);
    statement->setTextFormat(Qt::PlainText);
    statement->setTextInteractionFlags(Qt::TextSelectableByMouse);
    statement->setMaximumWidth(kColumnWidth);

    auto* inner = new QWidget;
    auto* innerLayout = new QVBoxLayout(inner);
    innerLayout->addStretch(1);
    innerLayout->addWidget(statement, 0, Qt::AlignHCenter);
    innerLayout->addStretch(1);
    auto* scroll = new QScrollArea;
    scroll->setObjectName(QStringLiteral("landingScroll"));
    scroll->setWidget(inner);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    auto* name = new QLabel(QStringLiteral("haoma %1").arg(QCoreApplication::applicationVersion()));
    name->setObjectName(QStringLiteral("landingName"));
    name->setAlignment(Qt::AlignHCenter);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(scroll, 1);
    layout->addWidget(name);
}

}  
