#pragma once
#include "Flashcard.h"
#include <QList>
#include <QSqlDatabase>

class Database {
public:
    Database();
    ~Database();
    bool initialize(QString* error = nullptr);
    QList<Flashcard> all(QString* error = nullptr, bool includeImages = false) const;
    bool loadImages(Flashcard& card, QString* error = nullptr) const;
    bool add(const Flashcard& card, QString* error = nullptr);
    bool update(const Flashcard& card, QString* error = nullptr);
    bool importCards(const QList<Flashcard>& cards, int& added, int& enriched,
                     int& unchanged, QString* error = nullptr);
    bool remove(int id, QString* error = nullptr);
    bool removeMany(const QList<int>& ids, QString* error = nullptr);
    bool answer(int id, ReviewResult result, QString* error = nullptr);
    int count() const;
    int masteredCount() const;
    int reviewedCount() const;
private:
    QSqlDatabase db_;
};
