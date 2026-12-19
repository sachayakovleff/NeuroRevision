#include "Csv.h"
#include "ImageData.h"
#include <QFileInfo>
#include <QSaveFile>
#include <algorithm>
#include <QFile>
#include <QTextStream>

static QList<QStringList> parseCsv(const QString& text, bool* ok) {
    QList<QStringList> rows;
    QStringList row;
    QString field;
    bool quoted = false;

    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar ch = text[i];

        if (ch == '"') {
            if (quoted && i + 1 < text.size() && text[i + 1] == '"') {
                field += '"';
                ++i;
            } else {
                quoted = !quoted;
            }
        } else if (ch == ';' && !quoted) {
            row << field;
            field.clear();
        } else if ((ch == '\n' || ch == '\r') && !quoted) {
            if (ch == '\r' && i + 1 < text.size() && text[i + 1] == '\n')
                ++i;
            row << field;
            field.clear();
            if (!(row.size() == 1 && row[0].isEmpty()))
                rows << row;
            row.clear();
        } else {
            field += ch;
        }
    }

    if (quoted) {
        *ok = false;
        return {};
    }
    if (!field.isEmpty() || !row.isEmpty()) {
        row << field;
        rows << row;
    }
    *ok = true;
    return rows;
}

static QString escapeField(QString value) {
    value.replace("\"", "\"\"");
    if (value.contains(';') || value.contains('"') || value.contains('\n') || value.contains('\r'))
        return "\"" + value + "\"";
    return value;
}

bool Csv::importFile(const QString& path, QList<Flashcard>& cards, QString* error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error) *error = file.errorString();
        return false;
    }
    QTextStream in(&file);
    in.setEncoding(QStringConverter::Utf8);
    bool ok = false;
    const auto rows = parseCsv(in.readAll(), &ok);
    if (!ok) {
        if (error) *error = "Le CSV contient un champ entre guillemets qui n'est pas correctement fermé.";
        return false;
    }
    if (rows.isEmpty()) {
        if (error) *error = "Le fichier est vide.";
        return false;
    }
    const auto header = rows.first();
    const bool oldFormat = header.size() == 4 &&
        header[0].trimmed().toLower() == "question" && header[1].trimmed().toLower() == "reponse" &&
        header[2].trimmed().toLower() == "difficulte" && header[3].trimmed().toLower() == "chapitre";
    const bool imageFormat = header.size() == 8 &&
        header[6].trimmed().toLower() == "image_question" &&
        header[7].trimmed().toLower() == "image_reponse";
    const bool newFormat = (header.size() == 5 || header.size() == 6 || imageFormat) &&
        header[0].trimmed().toLower() == "question" && header[1].trimmed().toLower() == "reponse" &&
        header[2].trimmed().toLower() == "difficulte" && header[3].trimmed().toLower() == "categorie" &&
        (header[4].trimmed().toLower() == "sous_categorie" || header[4].trimmed().toLower() == "sous-categorie") &&
        (header.size() == 5 || header[5].trimmed().toLower() == "cours");
    if (!oldFormat && !newFormat) {
        if (error) *error = "En-tête attendu : question;reponse;difficulte;categorie;sous_categorie;cours (ou ces 6 colonnes suivies de image_question;image_reponse). Les anciens formats restent acceptés.";
        return false;
    }
    for (qsizetype i = 1; i < rows.size(); ++i) {
        const auto& f = rows[i];
        if (f.size() != header.size() || f[0].trimmed().isEmpty() || f[1].trimmed().isEmpty()) {
            if (error) *error = QString("Enregistrement %1 invalide : question et réponse obligatoires, et nombre de colonnes incorrect.").arg(i + 1);
            return false;
        }
        Flashcard c;
        c.question = f[0].trimmed();
        c.answer = f[1].trimmed();
        c.difficulty = difficultyFromName(f[2]);
        if (oldFormat) c.subcategory = f[3].trimmed();
        else {
            c.category = f[3].trimmed();
            c.subcategory = f[4].trimmed();
            if (header.size() >= 6) c.course = normalizedCourse(f[5]);
            if (imageFormat) {
                QString imageError;
                const QDir base = QFileInfo(path).absoluteDir();
                if (!CardImages::fromCsv(f[6], base, c.questionImage, &imageError) ||
                    !CardImages::fromCsv(f[7], base, c.answerImage, &imageError)) {
                    if (error) *error = QString("Enregistrement %1 : %2").arg(i + 1).arg(imageError);
                    return false;
                }
            }
        }
        const QString difficulty = f[2].trimmed().toLower();
        if (difficulty != "facile" && difficulty != "moyen" && difficulty != "difficile" &&
            difficulty != "spécifique" && difficulty != "specifique") {
            if (error) *error = QString("Enregistrement %1 : difficulté inconnue (« %2 »).").arg(i + 1).arg(f[2]);
            return false;
        }
        if (c.difficulty == Difficulty::Specific && c.subcategory.isEmpty()) {
            if (error) *error = QString("Enregistrement %1 : une carte spécifique doit avoir une sous-catégorie / un chapitre.").arg(i + 1);
            return false;
        }
        cards.append(c);
    }
    return true;
}

bool Csv::exportFile(const QString& path, const QList<Flashcard>& cards, QString* error) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (error) *error = file.errorString();
        return false;
    }
    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);
    const bool hasImages = std::any_of(cards.cbegin(), cards.cend(), [](const Flashcard& c) {
        return !c.questionImage.isEmpty() || !c.answerImage.isEmpty();
    });
    out << "question;reponse;difficulte;categorie;sous_categorie;cours";
    if (hasImages) out << ";image_question;image_reponse";
    out << '\n';
    for (const auto& c : cards) {
        out << escapeField(c.question) << ';' << escapeField(c.answer) << ';'
            << escapeField(difficultyName(c.difficulty)) << ';' << escapeField(c.category) << ';'
            << escapeField(c.subcategory) << ';' << escapeField(normalizedCourse(c.course));
        if (hasImages) out << ';' << CardImages::toCsv(c.questionImage) << ';' << CardImages::toCsv(c.answerImage);
        out << '\n';
    }
    out.flush();
    if (out.status() != QTextStream::Ok || !file.commit()) {
        if (error) *error = file.errorString();
        return false;
    }
    return true;
}
