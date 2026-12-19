#include "Database.h"
#include <QDir>
#include <QStandardPaths>
#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>
#include <QPair>
#include <QSet>

namespace {
QString nonNullTrimmed(const QString& value) {
    const QString text = value.trimmed();
    return text.isEmpty() ? QStringLiteral("") : text;
}
}

Database::Database() {
    db_ = QSqlDatabase::addDatabase("QSQLITE", "neurorevision_connection");
}
Database::~Database() {
    const QString name = db_.connectionName();
    db_.close();
    db_ = QSqlDatabase();
    QSqlDatabase::removeDatabase(name);
}

bool Database::initialize(QString* error) {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (!QDir().mkpath(dir)) {
        if (error) *error = "Impossible de créer le dossier de données : " + dir;
        return false;
    }
    db_.setDatabaseName(dir + "/neurorevision.sqlite");
    if (!db_.open()) {
        if (error) *error = db_.lastError().text();
        return false;
    }
    QSqlQuery q(db_);
    if (!q.exec("PRAGMA journal_mode=WAL")) {
        if (error) *error = q.lastError().text();
        return false;
    }
    if (!q.exec(R"(
        CREATE TABLE IF NOT EXISTS flashcards (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            question TEXT NOT NULL,
            answer TEXT NOT NULL,
            difficulty INTEGER NOT NULL DEFAULT 1,
            category TEXT NOT NULL DEFAULT '',
            subcategory TEXT NOT NULL DEFAULT '',
            course TEXT NOT NULL DEFAULT '',
            mastery INTEGER NOT NULL DEFAULT 0 CHECK(mastery BETWEEN 0 AND 4),
            created_at TEXT NOT NULL,
            last_reviewed TEXT,
            next_review TEXT,
            question_image BLOB,
            answer_image BLOB
        )
    )")) {
        if (error) *error = q.lastError().text();
        return false;
    }
    // Migration douce depuis la première version qui ne stockait qu'un champ "chapter".
    auto hasColumn = [this](const QString& name) {
        QSqlQuery columns(db_);
        if (!columns.exec("PRAGMA table_info(flashcards)")) return false;
        while (columns.next()) if (columns.value(1).toString() == name) return true;
        return false;
    };
    if (!hasColumn("category")) {
        if (!q.exec("ALTER TABLE flashcards ADD COLUMN category TEXT NOT NULL DEFAULT ''")) {
            if (error) *error = q.lastError().text(); return false;
        }
    }
    if (!hasColumn("subcategory")) {
        if (!q.exec("ALTER TABLE flashcards ADD COLUMN subcategory TEXT NOT NULL DEFAULT ''")) {
            if (error) *error = q.lastError().text(); return false;
        }
        if (hasColumn("chapter")) {
            if (!q.exec("UPDATE flashcards SET subcategory = chapter WHERE chapter IS NOT NULL AND chapter <> ''")) {
                if (error) *error = q.lastError().text(); return false;
            }
        }
    }
    // Add the PDF source without changing the existing IDs or mastery levels.
    if (!hasColumn("course")) {
        if (!q.exec("ALTER TABLE flashcards ADD COLUMN course TEXT NOT NULL DEFAULT ''")) {
            if (error) *error = q.lastError().text();
            return false;
        }
    }
    // Existing cards have no schedule yet: all remain eligible until their
    // first review in v11. Their IDs, mastery and last review are untouched.
    for (const auto& column : {QStringLiteral("next_review"), QStringLiteral("question_image"),
                               QStringLiteral("answer_image")}) {
        if (!hasColumn(column)) {
            const QString type = column == "next_review" ? "TEXT" : "BLOB";
            if (!q.exec("ALTER TABLE flashcards ADD COLUMN " + column + " " + type)) {
                if (error) *error = q.lastError().text();
                return false;
            }
        }
    }
    // Also repair an already-empty library left by older versions, without
    // touching the sequence or identifiers of any nonempty library.
    if (!q.exec("DELETE FROM sqlite_sequence WHERE name='flashcards' AND NOT EXISTS (SELECT 1 FROM flashcards)")) {
        if (error) *error = q.lastError().text();
        return false;
    }
    return true;
}

QList<Flashcard> Database::all(QString* error, bool includeImages) const {
    QList<Flashcard> cards;
    QSqlQuery q(db_);
    QString sql = "SELECT id, question, answer, difficulty, category, subcategory, course, mastery, created_at, last_reviewed, next_review";
    if (includeImages) sql += ", question_image, answer_image";
    sql += " FROM flashcards ORDER BY id DESC";
    if (!q.exec(sql)) {
        if (error) *error = q.lastError().text();
        return cards;
    }
    while (q.next()) {
        Flashcard c;
        c.id = q.value(0).toInt();
        c.question = q.value(1).toString();
        c.answer = q.value(2).toString();
        c.difficulty = static_cast<Difficulty>(q.value(3).toInt());
        c.category = q.value(4).toString();
        c.subcategory = q.value(5).toString();
        c.course = q.value(6).toString();
        c.mastery = q.value(7).toInt();
        c.createdAt = QDateTime::fromString(q.value(8).toString(), Qt::ISODateWithMs);
        c.lastReviewed = QDateTime::fromString(q.value(9).toString(), Qt::ISODateWithMs);
        c.nextReview = QDateTime::fromString(q.value(10).toString(), Qt::ISODateWithMs);
        if (includeImages) {
            c.questionImage = q.value(11).toByteArray();
            c.answerImage = q.value(12).toByteArray();
        }
        cards.append(c);
    }
    return cards;
}

bool Database::loadImages(Flashcard& card, QString* error) const {
    QSqlQuery q(db_);
    q.prepare("SELECT question_image, answer_image FROM flashcards WHERE id=?");
    q.addBindValue(card.id);
    if (!q.exec()) { if (error) *error = q.lastError().text(); return false; }
    if (!q.next()) { if (error) *error = "Carte introuvable."; return false; }
    card.questionImage = q.value(0).toByteArray();
    card.answerImage = q.value(1).toByteArray();
    return true;
}

bool Database::add(const Flashcard& c, QString* error) {
    QSqlQuery q(db_);
    q.prepare("INSERT INTO flashcards(question, answer, difficulty, category, subcategory, course, mastery, created_at, question_image, answer_image) VALUES(?,?,?,?,?,?,?,?,?,?)");
    q.addBindValue(c.question.trimmed());
    q.addBindValue(c.answer.trimmed());
    q.addBindValue(static_cast<int>(c.difficulty));
    q.addBindValue(nonNullTrimmed(c.category));
    q.addBindValue(nonNullTrimmed(c.subcategory));
    q.addBindValue(normalizedCourse(c.course));
    q.addBindValue(0);
    q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    q.addBindValue(c.questionImage);
    q.addBindValue(c.answerImage);
    if (!q.exec()) { if (error) *error = q.lastError().text(); return false; }
    return true;
}

bool Database::update(const Flashcard& c, QString* error) {
    QSqlQuery q(db_);
    q.prepare("UPDATE flashcards SET question=?, answer=?, difficulty=?, category=?, subcategory=?, course=?, question_image=?, answer_image=? WHERE id=?");
    q.addBindValue(c.question.trimmed());
    q.addBindValue(c.answer.trimmed());
    q.addBindValue(static_cast<int>(c.difficulty));
    q.addBindValue(nonNullTrimmed(c.category));
    q.addBindValue(nonNullTrimmed(c.subcategory));
    q.addBindValue(normalizedCourse(c.course));
    q.addBindValue(c.questionImage);
    q.addBindValue(c.answerImage);
    q.addBindValue(c.id);
    if (!q.exec()) { if (error) *error = q.lastError().text(); return false; }
    return q.numRowsAffected() == 1;
}

// Reimport an enriched CSV without losing progress or creating exact duplicates.
// Text fields identify a matching card, unless the nonempty illustrations differ.
// Source tags and missing images can be enriched without losing progress.
// Existing images are never cleared by a legacy CSV. All changes are atomic.
bool Database::importCards(const QList<Flashcard>& cards, int& added, int& enriched,
                           int& unchanged, QString* error) {
    added = enriched = unchanged = 0;
    if (!db_.transaction()) {
        if (error) *error = db_.lastError().text();
        return false;
    }

    auto fail = [&](const QString& message) {
        db_.rollback();
        added = enriched = unchanged = 0;
        if (error) *error = message;
        return false;
    };

    struct Match { int id; QString course; QByteArray questionImage; QByteArray answerImage; };
    for (const auto& card : cards) {
        QList<Match> matches;
        {
            QSqlQuery search(db_);
            if (!search.prepare("SELECT id, course, question_image, answer_image FROM flashcards "
                                "WHERE question=? AND answer=? AND difficulty=? AND category=? AND subcategory=?"))
                return fail(search.lastError().text());
            search.addBindValue(card.question.trimmed());
            search.addBindValue(card.answer.trimmed());
            search.addBindValue(static_cast<int>(card.difficulty));
            search.addBindValue(nonNullTrimmed(card.category));
            search.addBindValue(nonNullTrimmed(card.subcategory));
            if (!search.exec()) return fail(search.lastError().text());
            while (search.next()) {
                const auto questionImage = search.value(2).toByteArray();
                const auto answerImage = search.value(3).toByteArray();
                // A differing, nonempty image is a distinct card. An import
                // without images never removes an existing card's images.
                if (!card.questionImage.isEmpty() && !questionImage.isEmpty() && card.questionImage != questionImage) continue;
                if (!card.answerImage.isEmpty() && !answerImage.isEmpty() && card.answerImage != answerImage) continue;
                matches.append(Match{search.value(0).toInt(), search.value(1).toString(), questionImage, answerImage});
            }
            const auto selectError = search.lastError();
            search.finish();
            if (selectError.isValid()) return fail(selectError.text());
        }
        if (matches.isEmpty()) {
            QString insertError;
            if (!add(card, &insertError)) return fail(insertError);
            ++added;
            continue;
        }

        bool changed = false;
        const QStringList incoming = courseNames(card.course);
        for (const auto& match : matches) {
            QStringList merged = courseNames(match.course);
            for (const auto& name : incoming)
                if (!merged.contains(name, Qt::CaseInsensitive)) merged.append(name);
            const auto questionImage = match.questionImage.isEmpty() ? card.questionImage : match.questionImage;
            const auto answerImage = match.answerImage.isEmpty() ? card.answerImage : match.answerImage;
            if (merged == courseNames(match.course) && questionImage == match.questionImage && answerImage == match.answerImage) continue;

            QSqlQuery update(db_);
            if (!update.prepare("UPDATE flashcards SET course=?, question_image=?, answer_image=? WHERE id=?"))
                return fail(update.lastError().text());
            update.addBindValue(normalizedCourse(merged.join(", ")));
            update.addBindValue(questionImage);
            update.addBindValue(answerImage);
            update.addBindValue(match.id);
            if (!update.exec()) return fail(update.lastError().text());
            changed = true;
        }
        if (changed) ++enriched;
        else ++unchanged;
    }
    if (!db_.commit()) return fail(db_.lastError().text());
    return true;
}

bool Database::remove(int id, QString* error) {
    return removeMany(QList<int>{id}, error);
}

bool Database::removeMany(const QList<int>& ids, QString* error) {
    if (ids.isEmpty()) return true;
    if (!db_.transaction()) {
        if (error) *error = db_.lastError().text();
        return false;
    }

    // One transaction: a failure cancels the entire group, not just one row.
    QString failure;
    {
        QSqlQuery query(db_);
        QSet<int> deleted;
        if (!query.prepare("DELETE FROM flashcards WHERE id=?")) {
            failure = "Impossible de préparer la suppression : " + query.lastError().text();
        } else {
            for (const int id : ids) {
                if (deleted.contains(id)) continue;
                query.bindValue(0, id);
                if (!query.exec()) {
                    failure = "Impossible de supprimer la carte : " + query.lastError().text();
                    break;
                }
                if (query.numRowsAffected() != 1) {
                    failure = "Une carte sélectionnée n'existe plus. Aucune carte du groupe n'a été supprimée.";
                    break;
                }
                deleted.insert(id);
            }
        }
        query.finish();
    }

    if (!failure.isEmpty()) {
        db_.rollback();
        if (error) *error = failure;
        return false;
    }
    // Reset only after the last card has been deleted, within the same
    // transaction. If a rollback is needed, the sequence is restored too.
    {
        QSqlQuery sequence(db_);
        if (!sequence.exec("DELETE FROM sqlite_sequence WHERE name='flashcards' AND NOT EXISTS (SELECT 1 FROM flashcards)")) {
            const QString message = sequence.lastError().text();
            sequence.finish();
            db_.rollback();
            if (error) *error = "Impossible de réinitialiser le compteur : " + message;
            return false;
        }
    }
    if (!db_.commit()) {
        const QString message = db_.lastError().text();
        db_.rollback();
        if (error) *error = "Impossible de valider la suppression : " + message;
        return false;
    }
    return true;
}

bool Database::answer(int id, ReviewResult result, QString* error) {
    // Read and update the current mastery atomically, along with both dates.
    if (!db_.transaction()) { if (error) *error = db_.lastError().text(); return false; }
    auto fail = [&](const QString& message) {
        db_.rollback();
        if (error) *error = message;
        return false;
    };
    QSqlQuery q(db_);
    q.prepare("SELECT mastery FROM flashcards WHERE id=?");
    q.addBindValue(id);
    if (!q.exec()) return fail(q.lastError().text());
    if (!q.next()) { q.finish(); return fail("Carte introuvable."); }
    const int mastery = nextMastery(q.value(0).toInt(), result);
    q.finish();
    const auto now = QDateTime::currentDateTimeUtc();
    const auto next = now.addSecs(reviewDelaySeconds(mastery, result));
    q.prepare("UPDATE flashcards SET mastery=?, last_reviewed=?, next_review=? WHERE id=?");
    q.addBindValue(mastery);
    q.addBindValue(now.toString(Qt::ISODateWithMs));
    q.addBindValue(next.toString(Qt::ISODateWithMs));
    q.addBindValue(id);
    if (!q.exec()) return fail(q.lastError().text());
    if (q.numRowsAffected() != 1) return fail("Carte introuvable.");
    q.finish();
    if (!db_.commit()) return fail(db_.lastError().text());
    return true;
}

int Database::count() const {
    QSqlQuery q(db_); return q.exec("SELECT COUNT(*) FROM flashcards") && q.next() ? q.value(0).toInt() : 0;
}
int Database::masteredCount() const {
    QSqlQuery q(db_); return q.exec("SELECT COUNT(*) FROM flashcards WHERE mastery=4") && q.next() ? q.value(0).toInt() : 0;
}
int Database::reviewedCount() const {
    QSqlQuery q(db_); return q.exec("SELECT COUNT(*) FROM flashcards WHERE last_reviewed IS NOT NULL") && q.next() ? q.value(0).toInt() : 0;
}
