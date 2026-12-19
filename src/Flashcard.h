#pragma once
#include <QString>
#include <QStringList>
#include <QDateTime>
#include <QByteArray>
#include "ReviewSchedule.h"

enum class Difficulty : int { Easy = 1, Medium = 2, Hard = 3, Specific = 4 };

struct Flashcard {
    int id = -1;
    QString question;
    QString answer;
    Difficulty difficulty = Difficulty::Easy;
    QString category;
    QString subcategory;
    QString course; // PDF source identifiers, separated by commas.
    int mastery = 0;
    QDateTime createdAt;
    QDateTime lastReviewed;
    QDateTime nextReview; // Invalid for new / not-yet-scheduled cards.
    QByteArray questionImage;
    QByteArray answerImage;
    bool due(const QDateTime& now) const { return !nextReview.isValid() || nextReview <= now; }
};

inline QString difficultyName(Difficulty d) {
    switch (d) {
    case Difficulty::Easy: return "Facile";
    case Difficulty::Medium: return "Moyen";
    case Difficulty::Hard: return "Difficile";
    case Difficulty::Specific: return "Spécifique";
    }
    return "Facile";
}

inline Difficulty difficultyFromName(const QString& name) {
    const auto n = name.trimmed().toLower();
    if (n == "moyen") return Difficulty::Medium;
    if (n == "difficile") return Difficulty::Hard;
    if (n == "spécifique" || n == "specifique") return Difficulty::Specific;
    return Difficulty::Easy;
}

// The CSV stores one field, but sessions filter the individual PDF names.
inline QStringList courseNames(const QString& value) {
    QStringList names;
    for (const auto& part : value.split(',', Qt::SkipEmptyParts)) {
        const QString name = part.trimmed();
        if (!name.isEmpty() && !names.contains(name, Qt::CaseInsensitive))
            names.append(name);
    }
    return names;
}

inline QString normalizedCourse(const QString& value) {
    const auto names = courseNames(value);
    return names.isEmpty() ? QStringLiteral("") : names.join(", ");
}

inline bool matchesCourses(const QString& value, const QStringList& selected) {
    const auto names = courseNames(value);
    if (names.isEmpty()) return selected.contains(QStringLiteral(""));
    for (const auto& name : names)
        if (selected.contains(name, Qt::CaseInsensitive)) return true;
    return false;
}
