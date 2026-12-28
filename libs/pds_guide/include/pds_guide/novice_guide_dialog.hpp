#pragma once

#include "pds_guide/guide_export.hpp"
#include <QDialog>
#include <QString>

class QLabel;
class QLineEdit;
class QListWidget;
class QTextBrowser;
class QPushButton;

namespace pds::guide {

class PDS_GUIDE_API NoviceGuideDialog : public QDialog {
    Q_OBJECT
public:
    explicit NoviceGuideDialog(QWidget* parent = nullptr);

    void openSection(int index);
    void searchAndHighlight(const QString& query);
    int chapterCount() const;

signals:
    void tryToolRequested(const QString& toolKey);
    void loadSampleRequested(int sampleIndex);

private:
    void buildUi();
    void populateChapters();
    void showChapter(int idx);
    void applySearch(const QString& text);

    QLineEdit* searchEdit_ = nullptr;
    QListWidget* chapterList_ = nullptr;
    QTextBrowser* contentBrowser_ = nullptr;
    QPushButton* tryToolBtn_ = nullptr;
    QString currentToolKey_;
};

class PDS_GUIDE_API OnboardingTourDialog : public QDialog {
    Q_OBJECT
public:
    explicit OnboardingTourDialog(QWidget* parent = nullptr);
    int stepCount() const { return 5; }

signals:
    void loadSampleRequested(int sampleIndex);
    void openNestingRequested();
    void openGuideRequested();

private:
    void updateStepUi();
    int step_ = 0;
    QWidget* card_ = nullptr;
    QLabel* titleLabel_ = nullptr;
    QLabel* stepBadge_ = nullptr;
    QLabel* bodyLabel_ = nullptr;
    QPushButton* prevBtn_ = nullptr;
    QPushButton* nextBtn_ = nullptr;
    QPushButton* actionBtn_ = nullptr;
};

} // namespace pds::guide
