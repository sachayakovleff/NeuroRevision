#pragma once
#include "Flashcard.h"
#include <QList>
#include <QString>

namespace Csv {
    bool importFile(const QString& path, QList<Flashcard>& cards, QString* error = nullptr);
    bool exportFile(const QString& path, const QList<Flashcard>& cards, QString* error = nullptr);
}
