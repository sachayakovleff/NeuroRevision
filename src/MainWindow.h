#pragma once
#include "Database.h"
#include <QMainWindow>
#include <QStackedWidget>
#include <QTableWidget>
#include <QLabel>
#include <QPushButton>
#include <QComboBox>
#include <QList>
#include <QCheckBox>
#include <QSpinBox>
#include <QProgressBar>
#include <QScrollArea>

class CardImageView;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(Database& database, QWidget* parent = nullptr);
private:
    Database& db_;
    QStackedWidget* pages_ = nullptr;
    QTableWidget* table_ = nullptr;
    QLabel* question_ = nullptr;
    QLabel* answer_ = nullptr;
    QPushButton* reveal_ = nullptr;
    QPushButton* correct_ = nullptr;
    QPushButton* wrong_ = nullptr;
    QPushButton* partial_ = nullptr;
    CardImageView* questionImageView_ = nullptr;
    CardImageView* answerImageView_ = nullptr;
    QComboBox* revisionMode_ = nullptr;
    QComboBox* difficultyFilter_ = nullptr;
    QComboBox* categoryFilter_ = nullptr;
    QComboBox* subcategoryFilter_ = nullptr;
    QComboBox* courseFilter_ = nullptr;
    QCheckBox* quickLimitEnabled_ = nullptr;
    QSpinBox* quickLimit_ = nullptr;
    QPushButton* quickStart_ = nullptr;
    QLabel* quickPreview_ = nullptr;
    QLabel* sessionProgressText_ = nullptr;
    QProgressBar* sessionProgressBar_ = nullptr;
    QScrollArea* revisionScroll_ = nullptr;
    QList<Flashcard> session_;
    int currentIndex_ = 0;
    bool revealed_ = false;
    bool sessionStarted_ = false;

    QWidget* buildDashboard();
    QWidget* buildLibrary();
    QWidget* buildRevision();
    QWidget* buildStats();
    QWidget* makePageTitle(const QString& title, const QString& subtitle = {});
    void navigate(int index);
    void refreshLibrary();
    void refreshDashboard();
    void refreshStats();
    void startRevision();
    void startConfiguredRevision();
    void showCurrentCard();
    void refreshSessionProgress();
    void refreshQuickPreview();
    QList<Flashcard> filteredRevisionCards(const QList<Flashcard>& cards) const;
    void beginSession(QList<Flashcard> cards, int maxCards);
    void refreshRevisionFilters();
    void showError(const QString& message);
    void addCard();
    void editCard();
    void deleteCard();
    void importCsv();
    void exportCsv();
};
