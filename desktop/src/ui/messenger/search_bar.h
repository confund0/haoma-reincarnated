
#pragma once

#include <QString>
#include <QWidget>

class QLabel;
class QLineEdit;
class QToolButton;

namespace haoma::desktop {

struct ChatSearch;

namespace theme {
struct Theme;
}

class SearchBar final : public QWidget {
    Q_OBJECT

   public:
    explicit SearchBar(QWidget* parent = nullptr);

    void Follow(const ChatSearch& search);
    void Clear();
    void FocusField();
    [[nodiscard]] QString CounterText() const;
    void SetTheme(const theme::Theme& theme);

   signals:
    void Searched(const QString& query, int delta);
    void Closed();
    void CopyWanted(const QString& text);

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    void Paint();

    QLineEdit* field_;
    QToolButton* older_;
    QToolButton* newer_;
    QLabel* counter_;
    QToolButton* close_;
    const theme::Theme* theme_;
    bool hasMatches_ = false;
};

}  
