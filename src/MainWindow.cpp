#include "MainWindow.h"
#include "Csv.h"
#include "ImageData.h"
#include <QPainter>
#include <QPixmap>
#include <QMouseEvent>

#include <QApplication>
#include <QFileDialog>
#include <QMessageBox>
#include <QInputDialog>
#include <QHeaderView>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QLineEdit>
#include <QTextEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFrame>
#include <QProgressBar>
#include <QListWidget>
#include <QSpinBox>
#include <QFileInfo>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QLayout>
#include <QSizePolicy>
#include <QColor>
#include <QBrush>
#include <QStyle>
#include <QVariant>
#include <QItemSelectionModel>
#include <QShortcut>
#include <QKeySequence>
#include <QSet>
#include <QTimer>
#include <QTabWidget>
#include <QFontMetrics>
#include <QSignalBlocker>
#include <QSettings>
#include <limits>
#include <utility>
#include <algorithm>

// Image content scales to the available width rather than stretching the page.
// Click the illustration to inspect it at its stored resolution.
class CardImageView final : public QWidget {
public:
    explicit CardImageView(QWidget* parent = nullptr) : QWidget(parent) {
        QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
        setCursor(Qt::PointingHandCursor);
        setToolTip("Cliquer pour agrandir l'image");
        hide();
    }
    void setData(const QByteArray& data) {
        pixmap_ = QPixmap();
        if (!data.isEmpty()) pixmap_.loadFromData(data);
        setVisible(!pixmap_.isNull());
        updateGeometry();
        update();
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override {
        if (pixmap_.isNull()) return 0;
        return qMin(420, qMax(1, static_cast<int>(static_cast<qint64>(qMin(w, pixmap_.width())) * pixmap_.height() / pixmap_.width())));
    }
    QSize sizeHint() const override {
        const int w = pixmap_.isNull() ? 0 : qMin(600, pixmap_.width());
        return QSize(w, heightForWidth(w));
    }
    QSize minimumSizeHint() const override { return QSize(0,0); }
protected:
    void paintEvent(QPaintEvent*) override {
        if (pixmap_.isNull()) return;
        const QSize target = pixmap_.size().scaled(size().boundedTo(pixmap_.size()), Qt::KeepAspectRatio);
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawPixmap(QRect(QPoint((width()-target.width())/2, (height()-target.height())/2), target), pixmap_);
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton || pixmap_.isNull()) return;
        QDialog dialog(this);
        dialog.setWindowTitle("Illustration");
        auto* layout = new QVBoxLayout(&dialog);
        auto* scroll = new QScrollArea;
        auto* image = new QLabel;
        image->setPixmap(pixmap_);
        image->resize(pixmap_.size());
        scroll->setWidget(image);
        scroll->setAlignment(Qt::AlignCenter);
        layout->addWidget(scroll);
        const auto* screen = dialog.screen();
        dialog.resize(screen ? QSize(850, 650).boundedTo(screen->availableGeometry().size()-QSize(48,72)) : QSize(850,650));
        dialog.exec();
    }
private:
    QPixmap pixmap_;
};

namespace {
// A height-for-width layout: controls keep their natural size and wrap
// onto another line instead of forcing the entire page to be wider.
class WrapLayout final : public QLayout {
public:
    explicit WrapLayout(Qt::Alignment alignment = Qt::AlignLeft, bool fill = false)
        : alignment_(alignment), fill_(fill) {
        setContentsMargins(0, 0, 0, 0);
        setSpacing(10);
    }

    ~WrapLayout() override {
        while (auto* item = takeAt(0)) delete item;
    }

    void addItem(QLayoutItem* item) override { items_.append(item); invalidate(); }
    int count() const override { return static_cast<int>(items_.size()); }
    QLayoutItem* itemAt(int i) const override { return items_.value(i, nullptr); }
    QLayoutItem* takeAt(int i) override {
        if (i < 0 || i >= items_.size()) return nullptr;
        return items_.takeAt(i);
    }

    Qt::Orientations expandingDirections() const override {
        return fill_ ? Qt::Orientations(Qt::Horizontal) : Qt::Orientations{};
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override {
        return arrange(QRect(0, 0, width, 0), true);
    }
    int minimumHeightForWidth(int width) const override { return heightForWidth(width); }

    QSize minimumSize() const override {
        QSize result(0, 0);
        for (auto* item : items_) {
            if (!item->isEmpty()) result = result.expandedTo(item->minimumSize());
        }
        const auto m = contentsMargins();
        return result + QSize(m.left()+m.right(), m.top()+m.bottom());
    }

    QSize sizeHint() const override {
        int width = 0, visible = 0;
        for (auto* item : items_) {
            if (item->isEmpty()) continue;
            width += item->sizeHint().expandedTo(item->minimumSize()).width();
            ++visible;
        }
        const auto m = contentsMargins();
        width += qMax(0, visible-1)*spacing() + m.left()+m.right();
        return QSize(width, heightForWidth(width));
    }

    void setGeometry(const QRect& rect) override {
        QLayout::setGeometry(rect);
        arrange(rect, false);
    }

private:
    QList<QLayoutItem*> items_;
    Qt::Alignment alignment_;
    bool fill_;

    int arrange(const QRect& rect, bool testOnly) const {
        const auto m = contentsMargins();
        const int available = qMax(1, rect.width()-m.left()-m.right());
        const int gap = spacing();
        QList<QLayoutItem*> row;
        QList<int> widths;
        int used = 0;
        int y = rect.y()+m.top();
        bool hadRow = false;

        auto flush = [&] {
            if (row.isEmpty()) return;
            if (hadRow) y += gap;
            hadRow = true;

            // When requested, share any spare width (metric cards and filters).
            int extra = qMax(0, available-used);
            if (fill_) {
                for (int i=0; i<row.size(); ++i) {
                    const int share = extra / (static_cast<int>(row.size())-i);
                    const int growth = qMin(share, qMax(0, row[i]->maximumSize().width()-widths[i]));
                    widths[i] += growth;
                    used += growth;
                    extra -= growth;
                }
            }

            QList<int> heights;
            int rowHeight = 0;
            for (int i=0; i<row.size(); ++i) {
                auto* item = row[i];
                int h = item->hasHeightForWidth() ? item->heightForWidth(widths[i]) : -1;
                if (h < 0) h = item->sizeHint().height();
                h = qBound(item->minimumSize().height(), h, item->maximumSize().height());
                heights.append(h);
                rowHeight = qMax(rowHeight, h);
            }
            int x = rect.x()+m.left();
            if (alignment_.testFlag(Qt::AlignHCenter)) x += qMax(0, (available-used)/2);
            else if (alignment_.testFlag(Qt::AlignRight)) x += qMax(0, available-used);
            for (int i=0; i<row.size(); ++i) {
                if (!testOnly)
                    row[i]->setGeometry(QRect(x, y+(rowHeight-heights[i])/2, widths[i], heights[i]));
                x += widths[i]+gap;
            }
            y += rowHeight;
            row.clear();
            widths.clear();
            used = 0;
        };

        for (auto* item : items_) {
            if (item->isEmpty()) continue;
            const int minWidth = item->minimumSize().width();
            const int preferred = item->sizeHint().expandedTo(item->minimumSize()).width();
            const int width = qBound(minWidth, preferred, qMax(minWidth, available));
            if (!row.isEmpty() && used+gap+width > available) flush();
            if (!row.isEmpty()) used += gap;
            row.append(item);
            widths.append(width);
            used += width;
        }
        flush();
        return y-rect.y()+m.bottom();
    }
};

QScrollArea* scrollPage(QWidget* content) {
    auto* area = new QScrollArea;
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(true);
    // Horizontal scrolling remains a fallback for exceptional content widths.
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    area->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    area->setWidget(content);
    return area;
}

void fitDialog(QDialog& dialog, int width, int height) {
    if (const auto* screen = dialog.screen()) {
        const QSize available = screen->availableGeometry().size();
        width = qMin(width, qMax(320, available.width()-48));
        height = qMin(height, qMax(240, available.height()-72));
    }
    dialog.resize(width, height);
}

QWidget* filterField(const QString& caption, QComboBox* combo) {
    auto* field = new QWidget;
    auto* layout = new QVBoxLayout(field);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(5);
    auto* label = new QLabel(caption);
    label->setWordWrap(true);
    layout->addWidget(label);
    // Long course names must not enlarge the whole revision page.
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(12);
    combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    combo->setToolTip(combo->currentText());
    QObject::connect(combo, &QComboBox::currentTextChanged, combo,
                     [combo](const QString& text) { combo->setToolTip(text); });
    layout->addWidget(combo);
    return field;
}

QStringList availableCourses(const QList<Flashcard>& cards) {
    QStringList names;
    bool hasUnassigned = false;
    for (const auto& card : cards) {
        const auto sources = courseNames(card.course);
        if (sources.isEmpty()) hasUnassigned = true;
        for (const auto& name : sources)
            if (!names.contains(name, Qt::CaseInsensitive)) names.append(name);
    }
    names.sort(Qt::CaseInsensitive);
    if (hasUnassigned) names.append(QStringLiteral(""));
    return names;
}

// A zero maximum means unlimited; the actual session size never exceeds
// the number of cards that satisfy the selected filters.
int plannedCardCount(int available, int maximum) {
    return maximum > 0 ? qMin(available, maximum) : available;
}

QWidget* sessionLimitField(QCheckBox*& enabled, QSpinBox*& maximum,
                           bool initiallyEnabled, int initialMaximum) {
    auto* field = new QWidget;
    auto* layout = new QVBoxLayout(field);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(5);
    enabled = new QCheckBox("Limiter la session à");
    enabled->setChecked(initiallyEnabled);
    maximum = new QSpinBox;
    maximum->setRange(1, (std::numeric_limits<int>::max)());
    maximum->setValue(qMax(1, initialMaximum));
    maximum->setSuffix(" cartes");
    maximum->setEnabled(initiallyEnabled);
    QObject::connect(enabled, &QCheckBox::toggled, maximum, &QSpinBox::setEnabled);
    layout->addWidget(enabled);
    layout->addWidget(maximum);
    return field;
}

QLabel* heading(const QString& text) {
    auto* l = new QLabel(text);
    l->setObjectName("heading");
    l->setWordWrap(true);
    return l;
}
QPushButton* actionButton(const QString& text, const QString& object = {}) {
    auto* b = new QPushButton(text);
    if (!object.isEmpty()) b->setObjectName(object);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

QComboBox* reviewModeCombo() {
    auto* box = new QComboBox;
    box->addItems({"À réviser maintenant", "Toutes les cartes (libre)"});
    box->setToolTip("La répétition espacée sélectionne les cartes nouvelles et arrivées à échéance. Le mode libre permet de réviser aussi les cartes prévues plus tard.");
    return box;
}

class ScheduleItem final : public QTableWidgetItem {
public:
    explicit ScheduleItem(const Flashcard& card) {
        const auto due = card.due(QDateTime::currentDateTimeUtc());
        setText(card.nextReview.isValid() ? card.nextReview.toLocalTime().toString("dd/MM/yyyy HH:mm") : QStringLiteral("À réviser"));
        setData(Qt::UserRole, card.nextReview.isValid() ? card.nextReview.toMSecsSinceEpoch() : qint64(0));
        setToolTip(due ? "Disponible pour la prochaine révision" : "Planifiée pour plus tard");
        if (due) setForeground(QBrush(QColor("#7ec9a3")));
    }
    bool operator<(const QTableWidgetItem& other) const override {
        return data(Qt::UserRole).toLongLong() < other.data(Qt::UserRole).toLongLong();
    }
};

// A local editor owns its image bytes until the enclosing form is saved.
class ImageEditor final : public QWidget {
public:
    explicit ImageEditor(const QByteArray& initial = {}, QWidget* parent = nullptr)
        : QWidget(parent), data_(initial) {
        auto* box = new QVBoxLayout(this);
        box->setContentsMargins(0,0,0,0);
        box->setSpacing(6);
        auto* buttons = new WrapLayout;
        auto* choose = actionButton("Choisir une image", "secondary");
        remove_ = actionButton("Retirer", "secondary");
        buttons->addWidget(choose);
        buttons->addWidget(remove_);
        box->addLayout(buttons);
        preview_ = new QLabel;
        preview_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        box->addWidget(preview_);
        connect(choose, &QPushButton::clicked, this, [this] {
            const QString path = QFileDialog::getOpenFileName(this, "Choisir une image", {},
                "Images (*.png *.jpg *.jpeg *.bmp *.webp);;Tous les fichiers (*)");
            if (path.isEmpty()) return;
            QByteArray image;
            QString error;
            if (!CardImages::fromFile(path, image, &error)) {
                QMessageBox::warning(this, "Image", error);
                return;
            }
            data_ = image;
            refresh();
        });
        connect(remove_, &QPushButton::clicked, this, [this] { data_.clear(); refresh(); });
        refresh();
    }
    QByteArray data() const { return data_; }
private:
    void refresh() {
        QPixmap pixmap;
        pixmap.loadFromData(data_);
        if (pixmap.isNull()) preview_->clear();
        else preview_->setPixmap(pixmap.scaled(160,105,Qt::KeepAspectRatio,Qt::SmoothTransformation));
        preview_->setVisible(!pixmap.isNull());
        remove_->setEnabled(!data_.isEmpty());
    }
    QByteArray data_;
    QLabel* preview_ = nullptr;
    QPushButton* remove_ = nullptr;
};
}

MainWindow::MainWindow(Database& database, QWidget* parent)
    : QMainWindow(parent), db_(database) {
    setWindowTitle("NeuroRevision");
    setMinimumSize(640, 380);
    QSize initialSize(1180, 760);
    if (const auto* display = screen())
        initialSize = initialSize.boundedTo(display->availableGeometry().size()-QSize(48,72));
    resize(initialSize.expandedTo(minimumSize()));

    auto* central = new QWidget;
    auto* root = new QHBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* sidebar = new QFrame;
    sidebar->setObjectName("sidebar");

    auto* side = new QVBoxLayout(sidebar);
    side->setContentsMargins(14, 24, 14, 16);
    side->setSpacing(10);
    auto* brand = new QLabel("◈  NeuroRevision");
    brand->setObjectName("brand");
    brand->setWordWrap(true);
    side->addWidget(brand);
    side->addSpacing(18);
    const QStringList labels = {"Vue d'ensemble", "Mes flashcards", "Révision", "Statistiques"};
    for (int i = 0; i < labels.size(); ++i) {
        auto* b = actionButton(labels[i], "navButton");
        side->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, i] { navigate(i); });
    }
    side->addStretch();
    auto* footer = new QLabel(QString("Version personnelle · %1").arg(QCoreApplication::applicationVersion()));
    footer->setObjectName("muted");
    footer->setWordWrap(true);
    side->addWidget(footer);

    pages_ = new QStackedWidget;
    pages_->addWidget(scrollPage(buildDashboard()));
    pages_->addWidget(scrollPage(buildLibrary()));
    pages_->addWidget(buildRevision());
    pages_->addWidget(scrollPage(buildStats()));
    auto* sidebarScroll = scrollPage(sidebar);
    sidebarScroll->setObjectName("sidebarScroll");
    sidebarScroll->setFixedWidth(220);
    root->addWidget(sidebarScroll);
    root->addWidget(pages_, 1);
    setCentralWidget(central);

    setStyleSheet(R"(
        QWidget { background:#11121a; color:#ececf4; font-family:"Segoe UI", "Arial"; font-size:14px; }
        #sidebarScroll { background:#171824; }
        #sidebar { background:#171824; border-right:1px solid #292a3a; }
        #brand { color:#b9a5ff; font-size:20px; font-weight:700; }
        #navButton { text-align:left; padding:13px 14px; border:0; border-radius:9px; color:#c6c5d2; background:transparent; }
        QPushButton#partialAnswer { background:#675533; color:#f6e5bb; }
        QPushButton#partialAnswer:hover { background:#82683c; }
        #navButton:hover { background:#28283b; color:white; }
        #heading { font-size:27px; font-weight:700; }
        #subtitle, #muted { color:#9293a7; }
        #panel { background:#1b1c29; border:1px solid #2c2d40; border-radius:14px; }
        #metric { font-size:30px; font-weight:700; color:#c2b0ff; }
        QPushButton { background:#7861d8; border:0; border-radius:8px; padding:10px 15px; font-weight:600; }
        QPushButton:hover { background:#8d78e9; }
        QPushButton#secondary { background:#2b2c3d; }
        QPushButton#danger { background:#9e465c; }
        QPushButton:disabled, QPushButton#secondary:disabled, QPushButton#danger:disabled {
            background:#292a38; color:#77788b;
        }
        QLineEdit, QTextEdit, QComboBox, QSpinBox { background:#222331; border:1px solid #3a3b50; border-radius:7px; padding:9px; selection-background-color:#7861d8; }
        QTableWidget { background:#191a26; alternate-background-color:#202130; gridline-color:#303144; border:1px solid #303144; border-radius:10px; }
        QHeaderView::section { background:#242536; color:#bfc0d0; border:0; padding:10px; font-weight:600; }
        QTableWidget::item { padding:7px; }
        QProgressBar { background:#292a3b; border:0; border-radius:5px; height:9px; text-align:center; }
        QProgressBar::chunk { background:#8c76e8; border-radius:5px; }
        QScrollBar:vertical { background:#171824; width:12px; margin:0; }
        QScrollBar:horizontal { background:#171824; height:12px; margin:0; }
        QScrollBar::handle { background:#54566f; border-radius:5px; }
        QScrollBar::handle:vertical { min-height:28px; }
        QScrollBar::handle:horizontal { min-width:28px; }
        QScrollBar::handle:hover { background:#8173bd; }
        QScrollBar::add-line, QScrollBar::sub-line { height:0; width:0; }
        QScrollBar::add-page, QScrollBar::sub-page { background:transparent; }
    )");
    refreshLibrary();
    refreshDashboard();
    refreshStats();
    auto* dueTimer = new QTimer(this);
    connect(dueTimer, &QTimer::timeout, this, [this] {
        switch (pages_->currentIndex()) {
        case 0: refreshDashboard(); break;
        case 2: refreshQuickPreview(); break;
        case 3: refreshStats(); break;
        default: break;
        }
    });
    dueTimer->start(30000);
}

QWidget* MainWindow::makePageTitle(const QString& title, const QString& subtitle) {
    auto* w = new QWidget;
    auto* l = new QVBoxLayout(w);
    l->setContentsMargins(0,0,0,15);
    l->addWidget(heading(title));
    auto* s = new QLabel(subtitle);
    s->setObjectName("subtitle");
    s->setWordWrap(true);
    l->addWidget(s);
    return w;
}

QWidget* MainWindow::buildDashboard() {
    auto* page = new QWidget;
    auto* l = new QVBoxLayout(page);
    l->setContentsMargins(22,24,22,24);
    l->addWidget(makePageTitle("Vue d'ensemble", "Reprends tes révisions là où tu en étais."));
    auto* row = new WrapLayout(Qt::AlignLeft, true);
    const QStringList names = {"Flashcards", "Maîtrisées", "Déjà révisées", "À réviser maintenant"};
    for (int i=0;i<names.size();++i) {
        auto* box = new QFrame; box->setObjectName("panel");
        auto* v = new QVBoxLayout(box);
        auto* name = new QLabel(names[i]); name->setObjectName("muted"); name->setWordWrap(true);
        auto* value = new QLabel("0"); value->setObjectName("metric");
        value->setProperty("metricIndex", i);
        v->addWidget(name); v->addWidget(value);
        row->addWidget(box);
    }
    l->addLayout(row);
    l->addSpacing(20);
    auto* panel = new QFrame; panel->setObjectName("panel");
    auto* pv = new QVBoxLayout(panel);
    pv->addWidget(new QLabel("Prêt pour une session ?"));
    auto* desc = new QLabel("Choisis un niveau de difficulté et lance une session de révision.");
    desc->setObjectName("muted"); desc->setWordWrap(true); pv->addWidget(desc);
    auto* dashboardActions = new WrapLayout;
    auto* go = actionButton("Commencer une révision");
    auto* configure = actionButton("Configurer une session", "secondary");
    connect(go, &QPushButton::clicked, this, [this] { navigate(2); startRevision(); });
    connect(configure, &QPushButton::clicked, this, [this] { startConfiguredRevision(); });
    dashboardActions->addWidget(go);
    dashboardActions->addWidget(configure);
    pv->addLayout(dashboardActions);
    l->addWidget(panel);
    l->addStretch();
    return page;
}

QWidget* MainWindow::buildLibrary() {
    auto* page = new QWidget;
    auto* l = new QVBoxLayout(page); l->setContentsMargins(22,24,22,24);
    l->addWidget(makePageTitle("Mes flashcards", "Gère tes cartes et importe tes cours préparés au format CSV."));
    auto* actions = new WrapLayout;
    auto* add = actionButton("+ Ajouter une carte");
    auto* imp = actionButton("Importer CSV", "secondary");
    auto* exp = actionButton("Exporter CSV", "secondary");
    actions->addWidget(add); actions->addWidget(imp); actions->addWidget(exp);
    l->addLayout(actions);
    connect(add,&QPushButton::clicked,this,&MainWindow::addCard);
    connect(imp,&QPushButton::clicked,this,&MainWindow::importCsv);
    connect(exp,&QPushButton::clicked,this,&MainWindow::exportCsv);

    table_ = new QTableWidget(0,8);
    table_->setHorizontalHeaderLabels({"Question","Difficulté","Catégorie","Sous-catégorie","Cours","Maîtrise","N°","Prochaine révision"});
    // Bound the starting column widths independently of the CSV contents.
    // The table keeps its own horizontal scrollbar and user-resizable columns.
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    table_->horizontalHeader()->setMinimumSectionSize(75);
    table_->setColumnWidth(0, 315);
    table_->setColumnWidth(1, 110);
    table_->setColumnWidth(2, 145);
    table_->setColumnWidth(3, 205);
    table_->setColumnWidth(4, 105);
    table_->setColumnWidth(5, 95);
    table_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    table_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    table_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    table_->setMinimumHeight(155);
    table_->setTextElideMode(Qt::ElideRight);
    table_->verticalHeader()->hide();
    table_->horizontalHeader()->moveSection(table_->horizontalHeader()->visualIndex(6),0);
    table_->setColumnWidth(6,75);
    table_->setColumnWidth(7,150);
    table_->setSortingEnabled(true);
    table_->horizontalHeader()->setSortIndicatorShown(true);
    table_->sortItems(6, Qt::AscendingOrder);
    table_->setAlternatingRowColors(true);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    // Qt's native desktop behavior: Ctrl+click toggles rows and Shift+click
    // selects a continuous range in the currently displayed sort order.
    table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    l->addWidget(table_,1);
    auto* bottom = new WrapLayout(Qt::AlignRight);
    auto* selectionCount = new QLabel("0 flashcard sélectionnée");
    selectionCount->setObjectName("muted");
    selectionCount->setWordWrap(true);
    auto* selectAll = actionButton("Tout sélectionner", "secondary");
    auto* edit = actionButton("Modifier", "secondary");
    auto* del = actionButton("Supprimer", "danger");
    selectAll->setToolTip("Sélectionner toutes les cartes (Ctrl+A sous Windows)");
    del->setToolTip("Supprimer les cartes sélectionnées (touche Suppr)");
    bottom->addWidget(selectionCount);
    bottom->addWidget(selectAll);
    bottom->addWidget(edit);
    bottom->addWidget(del);
    l->addLayout(bottom);

    const auto refreshSelection = [this, selectionCount, edit, del] {
        const int count = static_cast<int>(table_->selectionModel()->selectedRows(0).size());
        selectionCount->setText(count <= 1
            ? QString("%1 flashcard sélectionnée").arg(count)
            : QString("%1 flashcards sélectionnées").arg(count));
        edit->setEnabled(count == 1);
        del->setEnabled(count > 0);
    };
    connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this, refreshSelection);
    refreshSelection();
    connect(selectAll, &QPushButton::clicked, this, [this] {
        table_->selectAll();
        table_->setFocus(Qt::OtherFocusReason);
    });
    connect(edit,&QPushButton::clicked,this,&MainWindow::editCard);
    connect(del,&QPushButton::clicked,this,&MainWindow::deleteCard);
    // Delete works only while the table has focus, never globally in the app.
    auto* deleteShortcut = new QShortcut(QKeySequence(Qt::Key_Delete), table_);
    deleteShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(deleteShortcut, &QShortcut::activated, this, &MainWindow::deleteCard);
    return page;
}

QWidget* MainWindow::buildRevision() {
    auto* page = new QWidget;
    auto* outer = new QVBoxLayout(page);
    outer->setContentsMargins(0,0,0,0);
    outer->setSpacing(0);
    auto* content = new QWidget;
    auto* l = new QVBoxLayout(content); l->setContentsMargins(22,24,22,24);
    l->addWidget(makePageTitle("Révision", "Une question à la fois. Essaie de répondre avant de révéler la solution."));
    auto* top = new WrapLayout(Qt::AlignLeft, true);
    difficultyFilter_ = new QComboBox;
    difficultyFilter_->addItems({"Toutes les difficultés","Facile","Moyen","Difficile","Spécifique"});
    categoryFilter_ = new QComboBox;
    subcategoryFilter_ = new QComboBox;
    courseFilter_ = new QComboBox;
    revisionMode_ = reviewModeCombo();
    quickStart_ = actionButton("Lancer / recommencer");
    top->addWidget(filterField("Difficulté", difficultyFilter_));
    top->addWidget(filterField("Catégorie", categoryFilter_));
    top->addWidget(filterField("Sous-catégorie", subcategoryFilter_));
    top->addWidget(filterField("Cours / PDF", courseFilter_));
    top->addWidget(filterField("Mode de révision", revisionMode_));
    top->addWidget(sessionLimitField(quickLimitEnabled_, quickLimit_, false, 20));
    top->addWidget(quickStart_);
    l->addLayout(top);
    quickPreview_ = new QLabel;
    quickPreview_->setObjectName("muted");
    quickPreview_->setWordWrap(true);
    l->addWidget(quickPreview_);
    auto* panel = new QFrame; panel->setObjectName("panel");
    auto* pv = new QVBoxLayout(panel); pv->setContentsMargins(22,24,22,24); pv->setSpacing(18);
    question_ = new QLabel("Lance une session pour commencer.");
    question_->setWordWrap(true); question_->setAlignment(Qt::AlignCenter);
    question_->setTextFormat(Qt::PlainText);
    question_->setStyleSheet("font-size:23px;font-weight:650;");
    answer_ = new QLabel; answer_->setWordWrap(true); answer_->setAlignment(Qt::AlignCenter);
    answer_->setStyleSheet("font-size:17px;color:#c2b0ff;");
    answer_->setTextFormat(Qt::PlainText);
    reveal_ = actionButton("Révéler la réponse", "secondary");
    wrong_ = actionButton("✕ Je ne savais pas", "danger");
    partial_ = actionButton("≈ Partiellement", "partialAnswer");
    correct_ = actionButton("✓ Je savais");
    questionImageView_ = new CardImageView;
    answerImageView_ = new CardImageView;
    wrong_->setToolTip("−1 au niveau 4 ; −2 sinon (minimum 0). Nouvelle échéance dans 10 minutes.");
    partial_->setToolTip("Maîtrise inchangée. À revoir demain.");
    correct_->setToolTip("+1 point, maximum 4. Prochaine échéance selon la maîtrise.");
    reveal_->hide();
    wrong_->hide(); partial_->hide(); correct_->hide();
    auto* revealRow = new WrapLayout(Qt::AlignHCenter);
    revealRow->addWidget(reveal_);
    auto* answerRow = new WrapLayout(Qt::AlignHCenter);
    answerRow->addWidget(wrong_); answerRow->addWidget(partial_); answerRow->addWidget(correct_);
    pv->addStretch();
    pv->addWidget(question_);
    pv->addWidget(questionImageView_);
    pv->addLayout(revealRow);
    pv->addWidget(answer_);
    pv->addWidget(answerImageView_);
    pv->addLayout(answerRow);
    pv->addStretch();
    l->addWidget(panel,1);
    revisionScroll_ = scrollPage(content);
    outer->addWidget(revisionScroll_,1);

    // Keep progress outside the scroll area so it remains visible even
    // when the user scrolls a long answer or a compact window.
    auto* progressPanel = new QWidget;
    auto* progressLayout = new QVBoxLayout(progressPanel);
    progressLayout->setContentsMargins(22,8,22,18);
    progressLayout->setSpacing(6);
    sessionProgressText_ = new QLabel;
    sessionProgressText_->setWordWrap(true);
    sessionProgressText_->setAlignment(Qt::AlignCenter);
    sessionProgressText_->setStyleSheet("font-weight:600;color:#c2b0ff;");
    sessionProgressBar_ = new QProgressBar;
    sessionProgressBar_->setRange(0,1);
    sessionProgressBar_->setValue(0);
    sessionProgressBar_->setTextVisible(false);
    sessionProgressBar_->setFixedHeight(10);
    progressLayout->addWidget(sessionProgressText_);
    progressLayout->addWidget(sessionProgressBar_);
    outer->addWidget(progressPanel);

    connect(quickStart_,&QPushButton::clicked,this,&MainWindow::startRevision);
    connect(reveal_,&QPushButton::clicked,this,[this]{
        if (session_.isEmpty() || currentIndex_ >= session_.size()) return;
        revealed_=true; answer_->setText(session_[currentIndex_].answer);
        answerImageView_->setData(session_[currentIndex_].answerImage);
        reveal_->hide(); wrong_->show(); partial_->show(); correct_->show();
    });
    auto record = [this](ReviewResult result) {
        if (!revealed_ || session_.isEmpty() || currentIndex_ >= session_.size()) return;
        QString err;
        if (!db_.answer(session_[currentIndex_].id,result,&err)) { showError(err.isEmpty() ? "Impossible d’enregistrer la réponse." : err); return; }
        session_[currentIndex_].questionImage.clear();
        session_[currentIndex_].answerImage.clear();
        ++currentIndex_; showCurrentCard(); refreshLibrary(); refreshDashboard(); refreshStats(); refreshQuickPreview();
    };
    connect(wrong_,&QPushButton::clicked,this,[record]{record(ReviewResult::Wrong);});
    connect(partial_,&QPushButton::clicked,this,[record]{record(ReviewResult::Partial);});
    connect(correct_,&QPushButton::clicked,this,[record]{record(ReviewResult::Correct);});
    connect(revisionMode_, &QComboBox::currentIndexChanged, this, [this] { refreshQuickPreview(); });
    connect(categoryFilter_,&QComboBox::currentTextChanged,this,[this](const QString&) { refreshRevisionFilters(); });
    connect(difficultyFilter_, &QComboBox::currentTextChanged, this, &MainWindow::refreshQuickPreview);
    connect(subcategoryFilter_, &QComboBox::currentTextChanged, this, &MainWindow::refreshQuickPreview);
    connect(courseFilter_, &QComboBox::currentTextChanged, this, &MainWindow::refreshQuickPreview);
    connect(quickLimitEnabled_, &QCheckBox::toggled, this, &MainWindow::refreshQuickPreview);
    connect(quickLimit_, &QSpinBox::valueChanged, this, &MainWindow::refreshQuickPreview);
    refreshRevisionFilters();
    refreshSessionProgress();
    return page;
}

QWidget* MainWindow::buildStats() {
    auto* page = new QWidget;
    auto* l = new QVBoxLayout(page); l->setContentsMargins(22,24,22,24);
    l->addWidget(makePageTitle("Statistiques", "Comprends en un coup d'œil où en sont tes flashcards."));

    auto* summary = new WrapLayout(Qt::AlignLeft, true);
    const QStringList summaryTitles = {"Cartes au total", "Maîtrisées", "Niveau 0", "À réviser maintenant"};
    for (int i=0; i<summaryTitles.size(); ++i) {
        auto* box = new QFrame; box->setObjectName("panel");
        auto* boxLayout = new QVBoxLayout(box);
        auto* title = new QLabel(summaryTitles[i]); title->setObjectName("muted"); title->setWordWrap(true);
        auto* value = new QLabel("0"); value->setObjectName("metric");
        value->setProperty("statsMetric", i);
        boxLayout->addWidget(title); boxLayout->addWidget(value);
        summary->addWidget(box);
    }
    l->addLayout(summary);
    l->addSpacing(12);

    auto* panel = new QFrame; panel->setObjectName("panel");
    auto* v = new QVBoxLayout(panel); v->setContentsMargins(16,18,16,18); v->setSpacing(14);
    auto* sectionTitle = new QLabel("Répartition du niveau de maîtrise");
    sectionTitle->setStyleSheet("font-size:18px;font-weight:650;");
    sectionTitle->setWordWrap(true);
    v->addWidget(sectionTitle);
    auto* explanation = new QLabel("Chaque barre indique la part de tes cartes actuellement à ce niveau. Une bonne réponse fait monter la carte d'un niveau ; une mauvaise réponse la remet à zéro.");
    explanation->setObjectName("muted"); explanation->setWordWrap(true);
    v->addWidget(explanation);

    const QStringList masteryLabels = {
        "Niveau 0 — À revoir",
        "Niveau 1 — Découverte",
        "Niveau 2 — En cours",
        "Niveau 3 — Bien acquis",
        "Niveau 4 — Maîtrisé"
    };
    for (int i=0;i<5;++i) {
        auto* item = new QWidget;
        auto* itemLayout = new QVBoxLayout(item); itemLayout->setContentsMargins(0,2,0,2); itemLayout->setSpacing(6);
        auto* topRow = new QHBoxLayout;
        auto* label = new QLabel(masteryLabels[i]);
        label->setWordWrap(true);
        auto* value = new QLabel("0 carte · 0 %"); value->setObjectName("muted");
        value->setWordWrap(true); value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        label->setProperty("masteryIndex",i); value->setProperty("masteryValue",i);
        topRow->addWidget(label); topRow->addStretch(); topRow->addWidget(value);
        auto* bar = new QProgressBar; bar->setRange(0,100); bar->setValue(0); bar->setTextVisible(false); bar->setFixedHeight(10);
        bar->setProperty("masteryIndex",i);
        itemLayout->addLayout(topRow); itemLayout->addWidget(bar);
        v->addWidget(item);
    }
    l->addWidget(panel); l->addStretch();
    return page;
}

void MainWindow::navigate(int index) {
    pages_->setCurrentIndex(index);
    if (index==0) refreshDashboard();
    if (index==1) refreshLibrary();
    if (index==2) refreshQuickPreview();
    if (index==3) refreshStats();
}
void MainWindow::refreshLibrary() {
    if (!table_) return;
    QString err; const auto cards=db_.all(&err);
    if (!err.isEmpty()) { showError(err); return; }
    // A rebuild can change the order of the rows. Never carry a stale selection
    // onto different records after an import, edit or deletion.
    table_->selectionModel()->clear();
    table_->setSortingEnabled(false);
    table_->setRowCount(cards.size());
    for (int r=0;r<cards.size();++r) {
        const auto& c=cards[r];
        const QStringList cells = {c.question, difficultyName(c.difficulty), c.category, c.subcategory, c.course};
        for (int col=0; col<cells.size(); ++col) {
            auto* item = new QTableWidgetItem(cells[col]);
            item->setToolTip(cells[col]);
            table_->setItem(r,col,item);
        }
        auto* masteryItem = new QTableWidgetItem(QString("%1 / 4").arg(c.mastery));
        static const QColor masteryColors[] = {
            QColor("#ececf4"), QColor("#e18a92"), QColor("#eab27c"), QColor("#e8d18b"), QColor("#7ec9a3")
        };
        masteryItem->setForeground(QBrush(masteryColors[qBound(0, c.mastery, 4)]));
        table_->setItem(r,5,masteryItem);
        auto* idItem = new QTableWidgetItem;
        idItem->setData(Qt::DisplayRole, c.id); // numeric sort; never the visual row number
        idItem->setTextAlignment(Qt::AlignCenter);
        idItem->setToolTip("Identifiant permanent de la flashcard");
        table_->setItem(r,6,idItem);
        table_->setItem(r,7,new ScheduleItem(c));
    }
    table_->setSortingEnabled(true);
}
void MainWindow::refreshDashboard() {
    const auto now = QDateTime::currentDateTimeUtc();
    int due = 0;
    for (const auto& c : db_.all()) if (c.due(now)) ++due;
    auto labels=findChildren<QLabel*>();
    for (auto* l:labels) {
        const int i=l->property("metricIndex").toInt();
        if (!l->property("metricIndex").isValid()) continue;
        if (i==0) l->setText(QString::number(db_.count()));
        if (i==1) l->setText(QString::number(db_.masteredCount()));
        if (i==2) l->setText(QString::number(db_.reviewedCount()));
        if (i==3) l->setText(QString::number(due));
    }
}
void MainWindow::refreshStats() {
    const auto cards=db_.all();
    int counts[5]={0,0,0,0,0};
    int due = 0;
    const auto now = QDateTime::currentDateTimeUtc();
    for (const auto& c : cards) if (c.due(now)) ++due;
    for (const auto& c:cards) if (c.mastery>=0 && c.mastery<=4) ++counts[c.mastery];
    const int total=cards.size();
    for (auto* value:findChildren<QLabel*>()) {
        if (!value->property("statsMetric").isValid()) continue;
        const int metric=value->property("statsMetric").toInt();
        if (metric==0) value->setText(QString::number(total));
        else if (metric==1) value->setText(QString::number(counts[4]));
        else if (metric==2) value->setText(QString::number(counts[0]));
        else if (metric==3) value->setText(QString::number(due));
    }
    for (auto* bar:findChildren<QProgressBar*>()) {
        if (!bar->property("masteryIndex").isValid()) continue;
        const int i=bar->property("masteryIndex").toInt();
        bar->setValue(total ? counts[i]*100/total : 0);
    }
    for (auto* label:findChildren<QLabel*>()) {
        if (!label->property("masteryValue").isValid()) continue;
        const int i=label->property("masteryValue").toInt();
        const int percent=total ? counts[i]*100/total : 0;
        label->setText(QString("%1 carte(s) · %2 %").arg(counts[i]).arg(percent));
    }
}
void MainWindow::refreshRevisionFilters() {
    if (!categoryFilter_ || !subcategoryFilter_ || !courseFilter_) return;
    const QString previousCategory = categoryFilter_->currentText();
    const QString previousSubcategory = subcategoryFilter_->currentText();
    const int previousCourseIndex = courseFilter_->currentIndex();
    const QVariant previousCourse = courseFilter_->currentData();
    const auto cards = db_.all();
    QStringList categories;
    for (const auto& c : cards) if (!c.category.trimmed().isEmpty() && !categories.contains(c.category)) categories << c.category;
    categories.sort(Qt::CaseInsensitive);
    categoryFilter_->blockSignals(true);
    categoryFilter_->clear();
    categoryFilter_->addItem("Toutes les catégories");
    categoryFilter_->addItems(categories);
    int categoryIndex = categoryFilter_->findText(previousCategory);
    categoryFilter_->setCurrentIndex(categoryIndex >= 0 ? categoryIndex : 0);
    categoryFilter_->blockSignals(false);
    categoryFilter_->setToolTip(categoryFilter_->currentText());

    const QString selectedCategory = categoryFilter_->currentText();
    QStringList subcategories;
    for (const auto& c : cards) {
        if (selectedCategory != "Toutes les catégories" && c.category != selectedCategory) continue;
        if (!c.subcategory.trimmed().isEmpty() && !subcategories.contains(c.subcategory)) subcategories << c.subcategory;
    }
    subcategories.sort(Qt::CaseInsensitive);
    subcategoryFilter_->blockSignals(true);
    subcategoryFilter_->clear();
    subcategoryFilter_->addItem("Toutes les sous-catégories");
    subcategoryFilter_->addItems(subcategories);
    const int subIndex = subcategoryFilter_->findText(previousSubcategory);
    subcategoryFilter_->setCurrentIndex(subIndex >= 0 ? subIndex : 0);
    subcategoryFilter_->blockSignals(false);
    subcategoryFilter_->setToolTip(subcategoryFilter_->currentText());

    courseFilter_->blockSignals(true);
    courseFilter_->clear();
    courseFilter_->addItem("Tous les cours");
    for (const auto& course : availableCourses(cards))
        courseFilter_->addItem(course.isEmpty() ? QStringLiteral("(Sans cours)") : course, course);
    const int sourceIndex = previousCourseIndex > 0 ? courseFilter_->findData(previousCourse) : 0;
    courseFilter_->setCurrentIndex(sourceIndex >= 0 ? sourceIndex : 0);
    courseFilter_->blockSignals(false);
    courseFilter_->setToolTip(courseFilter_->currentText());
    refreshQuickPreview();
}

QList<Flashcard> MainWindow::filteredRevisionCards(const QList<Flashcard>& cards) const {
    QList<Flashcard> matching;
    const auto now = QDateTime::currentDateTimeUtc();
    const bool dueOnly = revisionMode_->currentIndex() == 0;
    const QString selected = difficultyFilter_->currentText();
    const QString selectedCategory = categoryFilter_->currentText();
    const QString selectedSubcategory = subcategoryFilter_->currentText();
    for (const auto& c : cards) {
        const bool difficultyOk = selected == "Toutes les difficultés" || difficultyName(c.difficulty) == selected;
        const bool categoryOk = selectedCategory == "Toutes les catégories" || c.category == selectedCategory;
        const bool subcategoryOk = selectedSubcategory == "Toutes les sous-catégories" || c.subcategory == selectedSubcategory;
        const bool courseOk = courseFilter_->currentIndex() == 0 ||
            matchesCourses(c.course, QStringList{courseFilter_->currentData().toString()});
        if (difficultyOk && categoryOk && subcategoryOk && courseOk && (!dueOnly || c.due(now))) matching.append(c);
    }
    return matching;
}

void MainWindow::refreshQuickPreview() {
    if (!quickPreview_ || !quickStart_ || !quickLimitEnabled_ || !quickLimit_) return;
    const int available = static_cast<int>(filteredRevisionCards(db_.all()).size());
    const int maximum = quickLimitEnabled_->isChecked() ? quickLimit_->value() : 0;
    const int planned = plannedCardCount(available, maximum);
    quickPreview_->setText(QString("Prochaine session : %1 cartes disponibles · %2 prévues · %3 hors session")
        .arg(available).arg(planned).arg(available-planned));
    quickStart_->setEnabled(planned > 0);
}

void MainWindow::beginSession(QList<Flashcard> cards, int maxCards) {
    if (cards.isEmpty()) {
        QMessageBox::information(this, "Aucune carte", "Aucune carte disponible avec ces critères. Si elles sont prévues plus tard, sélectionne « Toutes les cartes (libre) » pour une révision anticipée.");
        return;
    }
    // Due cards first, then low mastery and older deadlines. Apply the
    // limit after sorting and filtering.
    const auto now = QDateTime::currentDateTimeUtc();
    std::sort(cards.begin(), cards.end(), [now](const Flashcard& a, const Flashcard& b) {
        if (a.due(now) != b.due(now)) return a.due(now);
        if (a.mastery != b.mastery) return a.mastery < b.mastery;
        if (a.nextReview.isValid() != b.nextReview.isValid()) return !a.nextReview.isValid();
        if (a.nextReview != b.nextReview) return a.nextReview < b.nextReview;
        if (a.lastReviewed != b.lastReviewed) return a.lastReviewed < b.lastReviewed;
        return a.id < b.id;
    });
    cards.resize(plannedCardCount(static_cast<int>(cards.size()), maxCards));
    session_ = std::move(cards);
    currentIndex_ = 0;
    sessionStarted_ = true;
    navigate(2);
    showCurrentCard();
}

void MainWindow::startRevision() {
    refreshRevisionFilters();
    const int maximum = quickLimitEnabled_->isChecked() ? quickLimit_->value() : 0;
    beginSession(filteredRevisionCards(db_.all()), maximum);
}

void MainWindow::startConfiguredRevision() {
    const auto cards = db_.all();
    if (cards.isEmpty()) {
        QMessageBox::information(this, "Révision", "Aucune flashcard disponible. Ajoute ou importe d'abord des cartes.");
        return;
    }
    const int libraryCount = static_cast<int>(cards.size());

    QDialog dialog(this);
    dialog.setWindowTitle("Configurer une session");
    fitDialog(dialog, 900, 620);
    auto* outer = new QVBoxLayout(&dialog);
    outer->setContentsMargins(18,14,18,14);
    outer->setSpacing(10);

    // Desktop-sized dialog with no tall stack of filter lists. All filters
    // are visible as chips or accessible via one of three independent tabs.
    auto* header = new WrapLayout(Qt::AlignLeft, true);
    auto* title = new QLabel("Choisir les cartes");
    title->setStyleSheet("font-size:22px;font-weight:700;");
    title->setWordWrap(true);
    auto* reset = actionButton("Réinitialiser les filtres", "secondary");
    reset->setToolTip("Recocher tous les critères sans modifier la limite de la session.");
    header->addWidget(title);
    header->addWidget(reset);
    outer->addLayout(header);

    const QStringList difficulties = {"Facile", "Moyen", "Difficile", "Spécifique"};
    const QStringList masteryLabels = {
        "0 — À revoir", "1 — Découverte", "2 — En cours", "3 — Bien acquis", "4 — Maîtrisé"
    };
    const QStringList masteryColors = {"#ececf4", "#e18a92", "#eab27c", "#e8d18b", "#7ec9a3"};

    auto* profile = new QFrame;
    profile->setObjectName("sessionFilterPanel");
    auto* profileLayout = new QVBoxLayout(profile);
    profileLayout->setContentsMargins(12,9,12,9);
    profileLayout->setSpacing(7);

    QPushButton* toggleDifficulties = nullptr;
    QPushButton* toggleMasteries = nullptr;
    auto makeChipRow = [&](const QString& name, const QStringList& values,
                           bool mastery, QPushButton*& toggle) {
        auto* row = new WrapLayout(Qt::AlignLeft);
        row->setSpacing(6);
        auto* label = new QLabel(name);
        label->setStyleSheet("font-weight:600;color:#bfc0d0;");
        label->setMinimumWidth(78);
        row->addWidget(label);
        QList<QPushButton*> chips;
        for (int i=0; i<values.size(); ++i) {
            auto* chip = new QPushButton(mastery ? QString::number(i) : values[i]);
            chip->setCheckable(true);
            chip->setChecked(true);
            chip->setCursor(Qt::PointingHandCursor);
            chip->setObjectName("sessionChip");
            if (mastery) {
                chip->setMinimumWidth(42);
                chip->setToolTip(values[i]);
                chip->setAccessibleName(values[i]);
                // The selected mastery colors follow the library's palette.
                chip->setStyleSheet(QString("QPushButton:checked {color:%1;}").arg(masteryColors[i]));
            }
            row->addWidget(chip);
            chips.append(chip);
        }
        toggle = actionButton("Aucun", "sessionSmallButton");
        toggle->setToolTip("Décocher ou recocher tous les choix de ce groupe.");
        row->addWidget(toggle);
        profileLayout->addLayout(row);
        return chips;
    };
    const auto diffButtons = makeChipRow("Difficulté", difficulties, false, toggleDifficulties);
    const auto masteryButtons = makeChipRow("Maîtrise", masteryLabels, true, toggleMasteries);
    outer->addWidget(profile);
    auto* reviewMode = reviewModeCombo();
    auto* modeRow = new WrapLayout(Qt::AlignLeft, true);
    modeRow->addWidget(new QLabel("Mode de révision"));
    modeRow->addWidget(reviewMode);
    outer->addLayout(modeRow);

    QStringList categories, subcategories;
    for (const auto& card : cards) {
        const QString category = card.category.trimmed();
        const QString subcategory = card.subcategory.trimmed();
        if (!categories.contains(category)) categories.append(category);
        if (!subcategories.contains(subcategory)) subcategories.append(subcategory);
    }
    categories.sort(Qt::CaseInsensitive);
    subcategories.sort(Qt::CaseInsensitive);

    struct FilterTab {
        QWidget* page = nullptr;
        QLineEdit* search = nullptr;
        QListWidget* list = nullptr;
        QScrollArea* courseScroll = nullptr;
        QList<QPushButton*> courseButtons;
        QPushButton* all = nullptr;
        QPushButton* none = nullptr;
        QLabel* visibleCount = nullptr;
        QString title;
    };
    auto* tabs = new QTabWidget;
    tabs->setObjectName("sessionFilterTabs");
    tabs->setDocumentMode(true);
    tabs->setUsesScrollButtons(true);

    auto makeTab = [&](const QString& name, const QStringList& values,
                       const QString& emptyLabel, const QString& searchHint,
                       bool courseTiles = false) {
        FilterTab tab;
        tab.title = name;
        tab.page = new QWidget;
        auto* layout = new QVBoxLayout(tab.page);
        layout->setContentsMargins(10,10,10,8);
        layout->setSpacing(8);

        auto* toolbar = new QHBoxLayout;
        toolbar->setSpacing(6);
        tab.search = new QLineEdit;
        tab.search->setPlaceholderText(searchHint);
        tab.search->setClearButtonEnabled(true);
        tab.search->setMinimumWidth(90);
        tab.all = actionButton(courseTiles ? "Tout sélectionner" : "Tout cocher", "sessionSmallButton");
        tab.none = actionButton(courseTiles ? "Tout désélectionner" : "Tout décocher", "sessionSmallButton");
        tab.all->setToolTip("Sélectionner toutes les options de cet onglet, même si une recherche les masque.");
        tab.none->setToolTip("Désélectionner toutes les options de cet onglet, même si une recherche les masque.");
        toolbar->addWidget(tab.search,1);
        toolbar->addWidget(tab.all);
        toolbar->addWidget(tab.none);
        layout->addLayout(toolbar);

        if (courseTiles) {
            auto* content = new QWidget;
            content->setObjectName("sessionCourseContent");
            auto* flow = new WrapLayout(Qt::AlignLeft);
            flow->setContentsMargins(10,10,10,10);
            flow->setSpacing(8);
            content->setLayout(flow);
            for (const auto& value : values) {
                const QString label = value.isEmpty() ? emptyLabel : value;
                auto* tile = actionButton(label, "sessionCourseTile");
                tile->setCheckable(true);
                tile->setChecked(true);
                tile->setMinimumWidth(90);
                tile->setMinimumHeight(40);
                // Keep the entire name for matching, search and accessibility,
                // even when a very long custom source needs an abbreviated label.
                tile->setProperty("courseValue", value);
                tile->setProperty("courseLabel", label);
                tile->setToolTip(label);
                tile->setAccessibleName(label);
                QString buttonText = tile->fontMetrics().elidedText(label, Qt::ElideRight, 240);
                buttonText.replace("&", "&&"); // Do not interpret source names as keyboard mnemonics.
                tile->setText(buttonText);
                flow->addWidget(tile);
                tab.courseButtons.append(tile);
            }
            tab.courseScroll = scrollPage(content);
            tab.courseScroll->setObjectName("sessionCourseScroll");
            tab.courseScroll->setMinimumHeight(65);
            layout->addWidget(tab.courseScroll,1);
        } else {
            tab.list = new QListWidget;
            tab.list->setObjectName("sessionCheckList");
            tab.list->setSelectionMode(QAbstractItemView::SingleSelection);
            tab.list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
            tab.list->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            tab.list->setTextElideMode(Qt::ElideNone);
            tab.list->setAlternatingRowColors(true);
            tab.list->setMinimumHeight(65);
            for (const auto& value : values) {
                auto* item = new QListWidgetItem(value.isEmpty() ? emptyLabel : value, tab.list);
                item->setData(Qt::UserRole, value);
                item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
                item->setCheckState(Qt::Checked);
                item->setToolTip(item->text());
            }
            layout->addWidget(tab.list,1);
        }
        tab.visibleCount = new QLabel;
        tab.visibleCount->setObjectName("muted");
        tab.visibleCount->setWordWrap(true);
        layout->addWidget(tab.visibleCount);
        tabs->addTab(tab.page,name);

        // A search only hides rows visually; it never silently deselects them.
        const auto updateSearch = [tab](const QString& search) {
            const QString text = search.trimmed();
            int visible = 0;
            int total = 0;
            if (tab.courseScroll) {
                total = static_cast<int>(tab.courseButtons.size());
                for (auto* tile : tab.courseButtons) {
                    const bool matches = text.isEmpty() ||
                        tile->property("courseLabel").toString().contains(text, Qt::CaseInsensitive);
                    tile->setHidden(!matches);
                    if (matches) ++visible;
                }
                tab.courseScroll->widget()->layout()->invalidate();
                tab.courseScroll->widget()->updateGeometry();
                tab.courseScroll->verticalScrollBar()->setValue(0);
            } else {
                total = tab.list->count();
                for (int i=0; i<total; ++i) {
                    auto* item = tab.list->item(i);
                    const bool matches = text.isEmpty() || item->text().contains(text, Qt::CaseInsensitive);
                    item->setHidden(!matches);
                    if (matches) ++visible;
                }
                tab.list->scrollToTop();
            }
            tab.visibleCount->setText(text.isEmpty()
                ? QString("%1 options").arg(total)
                : QString("%1 / %2 options affichées").arg(visible).arg(total));
        };
        connect(tab.search, &QLineEdit::textChanged, &dialog, updateSearch);
        updateSearch(QString());
        return tab;
    };

    const FilterTab coursesTab = makeTab("Cours / PDF", availableCourses(cards),
        "(Sans cours)", "Rechercher un cours…", true);
    const FilterTab categoriesTab = makeTab("Catégories", categories,
        "(Sans catégorie)", "Rechercher une catégorie…");
    const FilterTab subcategoriesTab = makeTab("Sous-catégories", subcategories,
        "(Sans sous-catégorie)", "Rechercher une sous-catégorie…");
    const QList<FilterTab> filterTabs = {coursesTab, categoriesTab, subcategoriesTab};
    outer->addWidget(tabs,1);

    // The summary is anchored at the bottom, independent of list scrolling.
    auto* summary = new QFrame;
    summary->setObjectName("sessionFilterPanel");
    auto* summaryLayout = new QVBoxLayout(summary);
    summaryLayout->setContentsMargins(12,10,12,10);
    summaryLayout->setSpacing(8);
    auto* stats = new QHBoxLayout;
    stats->setSpacing(14);
    auto metric = [&](const QString& label, bool emphasized) {
        auto* box = new QWidget;
        auto* layout = new QVBoxLayout(box);
        layout->setContentsMargins(0,0,0,0);
        layout->setSpacing(2);
        auto* name = new QLabel(label);
        name->setObjectName("muted");
        name->setWordWrap(true);
        auto* value = new QLabel("0");
        value->setStyleSheet(emphasized
            ? "font-size:25px;font-weight:700;color:#c2b0ff;"
            : "font-size:21px;font-weight:650;");
        layout->addWidget(value);
        layout->addWidget(name);
        stats->addWidget(box,1);
        return value;
    };
    auto* availableLabel = metric("Disponibles / total", false);
    auto* plannedLabel = metric("Dans la session", true);
    auto* outsideLabel = metric("Hors session", false);
    summaryLayout->addLayout(stats);

    auto* controls = new WrapLayout(Qt::AlignLeft,true);
    auto* limitField = new QWidget;
    auto* limitLayout = new QHBoxLayout(limitField);
    limitLayout->setContentsMargins(0,0,0,0);
    limitLayout->setSpacing(8);
    // Store the requested maximum independently from the current library
    // size and remember the unlimited mode as well, even after a restart.
    QSettings settings;
    auto* limitEnabled = new QCheckBox("Limiter à");
    limitEnabled->setChecked(settings.value("configuredRevision/limitEnabled", true).toBool());
    auto* count = new QSpinBox;
    count->setRange(1, (std::numeric_limits<int>::max)());
    count->setValue(qMax(1, settings.value("configuredRevision/maximumCards", 20).toInt()));
    count->setSuffix(" cartes");
    count->setEnabled(limitEnabled->isChecked());
    count->setToolTip("Nombre maximal de cartes retenues après application des filtres.");
    connect(limitEnabled, &QCheckBox::toggled, count, &QSpinBox::setEnabled);
    limitLayout->addWidget(limitEnabled);
    limitLayout->addWidget(count);
    limitLayout->addStretch();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* launchButton = buttons->button(QDialogButtonBox::Ok);
    launchButton->setText("Lancer la session");
    launchButton->setMinimumWidth(146);
    buttons->button(QDialogButtonBox::Cancel)->setText("Annuler");
    controls->addWidget(limitField);
    controls->addWidget(buttons);
    summaryLayout->addLayout(controls);
    outer->addWidget(summary);

    dialog.setStyleSheet(dialog.styleSheet()+R"(
        #sessionFilterPanel { background:#1b1c29; border:1px solid #303144; border-radius:12px; }
        QPushButton#sessionChip {
            background:#232433; color:#a0a1b4; border:1px solid #3a3b50;
            border-radius:7px; padding:6px 12px; font-weight:600;
        }
        QPushButton#sessionChip:checked {
            background:#39304e; color:#e4dcff; border:1px solid #9a83ed;
        }
        QPushButton#sessionChip:hover { border:1px solid #b2a1ed; }
        QScrollArea#sessionCourseScroll, QWidget#sessionCourseContent {
            background:#191a26;
        }
        QScrollArea#sessionCourseScroll {
            border:1px solid #303144; border-radius:7px;
        }
        QPushButton#sessionCourseTile {
            background:#232433; color:#a0a1b4; border:1px solid #3a3b50;
            border-radius:8px; padding:8px 14px; font-weight:600;
        }
        QPushButton#sessionCourseTile:checked {
            background:#51416f; color:#f2ecff; border:1px solid #ab96f4;
        }
        QPushButton#sessionCourseTile:hover { border:1px solid #b2a1ed; }
        QPushButton#sessionCourseTile:focus { border:2px solid #d5c6ff; padding:7px 13px; }
        QPushButton#sessionSmallButton {
            background:#2b2c3d; border:1px solid #3a3b50;
            border-radius:6px; padding:7px 10px; font-weight:500;
        }
        QPushButton#sessionSmallButton:hover { background:#393a50; }
        QTabWidget#sessionFilterTabs::pane { border:1px solid #303144; border-radius:7px; }
        QTabBar::tab {
            color:#a6a7ba; background:#1b1c29; padding:8px 13px;
            border:1px solid #303144; margin-right:3px; border-top-left-radius:7px;
            border-top-right-radius:7px;
        }
        QTabBar::tab:selected { background:#342d4c; color:#ececf4; border-bottom-color:#9a83ed; }
        QListWidget#sessionCheckList {
            background:#191a26; alternate-background-color:#202130;
            border:1px solid #303144; border-radius:7px; outline:0;
        }
        QListWidget#sessionCheckList::item { padding:7px 9px; min-height:20px; }
        QListWidget#sessionCheckList::item:selected { background:#302b45; color:#ececf4; }
        QListWidget#sessionCheckList::item:hover { background:#292a3c; }
    )");

    const auto selectedValues = [](const FilterTab& tab) {
        QStringList selected;
        if (tab.courseScroll) {
            for (const auto* tile : tab.courseButtons)
                if (tile->isChecked()) selected.append(tile->property("courseValue").toString());
        } else {
            for (int i=0; i<tab.list->count(); ++i) {
                const auto* item = tab.list->item(i);
                if (item->checkState() == Qt::Checked)
                    selected.append(item->data(Qt::UserRole).toString());
            }
        }
        return selected;
    };

    // There is always an explicit option for an unassigned category/source.
    // Preview and launch use the same matching function; multiple PDF tags
    // still match through OR, once per card.
    const auto matchingCards = [cards, difficulties, diffButtons, masteryButtons,
                                coursesTab, categoriesTab, subcategoriesTab, selectedValues, reviewMode] {
        QStringList selectedDifficulties;
        QSet<int> selectedMasteries;
        for (int i=0; i<diffButtons.size(); ++i)
            if (diffButtons[i]->isChecked()) selectedDifficulties.append(difficulties[i]);
        for (int i=0; i<masteryButtons.size(); ++i)
            if (masteryButtons[i]->isChecked()) selectedMasteries.insert(i);
        const auto courses = selectedValues(coursesTab);
        const auto categories = selectedValues(categoriesTab);
        const auto subcategories = selectedValues(subcategoriesTab);
        QList<Flashcard> matching;
        const auto now = QDateTime::currentDateTimeUtc();
        const bool dueOnly = reviewMode->currentIndex() == 0;
        for (const auto& card : cards) {
            if ((!dueOnly || card.due(now)) && selectedDifficulties.contains(difficultyName(card.difficulty)) &&
                selectedMasteries.contains(card.mastery) &&
                categories.contains(card.category.trimmed()) &&
                subcategories.contains(card.subcategory.trimmed()) &&
                matchesCourses(card.course, courses))
                matching.append(card);
        }
        return matching;
    };

    const auto updatePreview = [matchingCards, filterTabs, selectedValues, tabs, libraryCount,
                                diffButtons, masteryButtons, toggleDifficulties, toggleMasteries,
                                limitEnabled, count, availableLabel, plannedLabel, outsideLabel, launchButton] {
        const auto anyChecked = [](const QList<QPushButton*>& chips) {
            return std::any_of(chips.cbegin(), chips.cend(), [](const QPushButton* chip) { return chip->isChecked(); });
        };
        toggleDifficulties->setText(anyChecked(diffButtons) ? "Aucun" : "Tous");
        toggleMasteries->setText(anyChecked(masteryButtons) ? "Aucun" : "Tous");
        for (int i=0; i<filterTabs.size(); ++i) {
            const auto& tab = filterTabs[i];
            const int checked = static_cast<int>(selectedValues(tab).size());
            const int total = tab.courseScroll ? static_cast<int>(tab.courseButtons.size()) : tab.list->count();
            tabs->setTabText(i, QString("%1 (%2/%3)").arg(tab.title).arg(checked).arg(total));
        }
        const int available = static_cast<int>(matchingCards().size());
        const int maximum = limitEnabled->isChecked() ? count->value() : 0;
        const int planned = plannedCardCount(available, maximum);
        availableLabel->setText(QString("%1 / %2").arg(available).arg(libraryCount));
        plannedLabel->setText(QString::number(planned));
        outsideLabel->setText(QString::number(available-planned));
        launchButton->setEnabled(planned > 0);
        launchButton->setText(planned == 0 ? QStringLiteral("Aucune carte") :
            QString("Lancer %1 carte%2").arg(planned).arg(planned==1 ? QString() : QStringLiteral("s")));
    };

    const auto setTabChecks = [](const FilterTab& tab, bool checked) {
        if (tab.courseScroll) {
            for (auto* tile : tab.courseButtons) {
                const QSignalBlocker blocked(tile);
                tile->setChecked(checked);
            }
        } else {
            const QSignalBlocker blocked(tab.list);
            for (int i=0; i<tab.list->count(); ++i)
                tab.list->item(i)->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        }
    };
    for (const auto& tab : filterTabs) {
        if (tab.courseScroll) {
            for (auto* tile : tab.courseButtons)
                connect(tile, &QPushButton::toggled, &dialog, updatePreview);
        } else {
            connect(tab.list, &QListWidget::itemChanged, &dialog, updatePreview);
        }
        connect(tab.all, &QPushButton::clicked, &dialog, [tab, setTabChecks, updatePreview] {
            setTabChecks(tab,true);
            updatePreview();
        });
        connect(tab.none, &QPushButton::clicked, &dialog, [tab, setTabChecks, updatePreview] {
            setTabChecks(tab,false);
            updatePreview();
        });
    }
    const auto toggleChips = [updatePreview](const QList<QPushButton*>& chips) {
        const bool anyChecked = std::any_of(chips.cbegin(), chips.cend(),
            [](const QPushButton* chip) { return chip->isChecked(); });
        for (auto* chip : chips) {
            const QSignalBlocker blocked(chip);
            chip->setChecked(!anyChecked);
        }
        updatePreview();
    };
    connect(toggleDifficulties, &QPushButton::clicked, &dialog,
        [toggleChips, diffButtons] { toggleChips(diffButtons); });
    connect(toggleMasteries, &QPushButton::clicked, &dialog,
        [toggleChips, masteryButtons] { toggleChips(masteryButtons); });
    for (auto* chip : diffButtons)
        connect(chip, &QPushButton::toggled, &dialog, updatePreview);
    for (auto* chip : masteryButtons)
        connect(chip, &QPushButton::toggled, &dialog, updatePreview);
    connect(limitEnabled, &QCheckBox::toggled, &dialog, updatePreview);
    connect(count, &QSpinBox::valueChanged, &dialog, updatePreview);
    connect(reviewMode, &QComboBox::currentIndexChanged, &dialog, updatePreview);
    QTimer dueRefresh(&dialog);
    connect(&dueRefresh, &QTimer::timeout, &dialog, updatePreview);
    dueRefresh.start(30000);
    connect(reset, &QPushButton::clicked, &dialog,
        [diffButtons, masteryButtons, filterTabs, setTabChecks, updatePreview] {
            for (auto* chip : diffButtons) {
                const QSignalBlocker blocked(chip);
                chip->setChecked(true);
            }
            for (auto* chip : masteryButtons) {
                const QSignalBlocker blocked(chip);
                chip->setChecked(true);
            }
            for (const auto& tab : filterTabs) {
                setTabChecks(tab,true);
                tab.search->clear();
            }
            updatePreview();
        });

    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    // Searching is live; pressing Enter in a search field should not launch
    // a session accidentally. Buttons remain clickable and keyboard-focusable.
    for (auto* button : dialog.findChildren<QPushButton*>()) {
        button->setAutoDefault(false);
        button->setDefault(false);
    }
    updatePreview();
    coursesTab.search->setFocus();

    const int result = dialog.exec();
    // Preferences are saved even when cancelling the session; cancelling
    // only cancels the launch, not the user's preferred maximum.
    settings.setValue("configuredRevision/maximumCards", count->value());
    settings.setValue("configuredRevision/limitEnabled", limitEnabled->isChecked());
    settings.sync();
    if (result != QDialog::Accepted) return;
    beginSession(matchingCards(), limitEnabled->isChecked() ? count->value() : 0);
}

void MainWindow::refreshSessionProgress() {
    if (!sessionProgressText_ || !sessionProgressBar_) return;
    const int total = static_cast<int>(session_.size());
    const int reviewed = qBound(0, currentIndex_, total);
    const int remaining = total - reviewed;
    sessionProgressBar_->setRange(0, qMax(1, total));
    sessionProgressBar_->setValue(total > 0 ? reviewed : 0);
    if (!sessionStarted_) {
        sessionProgressText_->setText("Aucune session en cours");
        return;
    }
    QString progress = QString("%1 / %2 cartes révisées · %3 restantes")
        .arg(reviewed).arg(total).arg(remaining);
    if (remaining > 0)
        progress += QString(" · Carte %1/%2 (n°%3)").arg(reviewed + 1).arg(total).arg(session_[reviewed].id);
    else
        progress += " · Session terminée";
    sessionProgressText_->setText(progress);
}

void MainWindow::showCurrentCard() {
    revealed_=false;
    questionImageView_->setData({});
    answerImageView_->setData({});
    refreshSessionProgress();
    if (revisionScroll_) {
        revisionScroll_->horizontalScrollBar()->setValue(0);
        // After the new question has been laid out, keep its beginning in
        // view instead of forcing users to scroll past the filters each time.
        QTimer::singleShot(0, this, [this] {
            if (!revisionScroll_ || !question_) return;
            const int questionTop = question_->mapTo(revisionScroll_->widget(), QPoint(0,0)).y();
            auto* scroll = revisionScroll_->verticalScrollBar();
            const int viewHeight = revisionScroll_->viewport()->height();
            const int visibleHeight = qMax(1, qMin(question_->height(), viewHeight-16));
            if (questionTop < scroll->value() ||
                questionTop + visibleHeight > scroll->value() + viewHeight)
                scroll->setValue(qMax(0, questionTop-8));
        });
    }
    if (currentIndex_>=session_.size()) {
        question_->setText(session_.isEmpty() ? "Aucune carte restante dans cette session." :
                           "Session terminée ! Bravo, tu as parcouru toutes les cartes sélectionnées.");
        answer_->clear(); reveal_->hide(); wrong_->hide(); partial_->hide(); correct_->hide();
        return;
    }
    auto& c=session_[currentIndex_];
    // Load only the current card's images, not every illustration when filtering.
    QString imageError;
    if (!db_.loadImages(c, &imageError)) {
        c.questionImage.clear();
        c.answerImage.clear();
        showError(imageError);
    }
    questionImageView_->setData(c.questionImage);
    QString path = c.category;
    if (!c.subcategory.isEmpty()) path += (path.isEmpty() ? QString() : " · ") + c.subcategory;
    if (!path.isEmpty()) path += " · ";
    path += difficultyName(c.difficulty);
    if (!c.course.isEmpty()) path += " · " + c.course;
    question_->setText(QString("%1\n\n%2").arg(c.question, path));
    answer_->clear(); reveal_->show(); reveal_->setEnabled(true); wrong_->hide(); partial_->hide(); correct_->hide();
}
void MainWindow::showError(const QString& message) {
    QMessageBox::critical(this,"NeuroRevision",message);
}
void MainWindow::addCard() {
    QDialog d(this); d.setWindowTitle("Ajouter une flashcard");
    fitDialog(d, 560, 450);
    auto* outer=new QVBoxLayout(&d);
    auto* content=new QWidget;
    auto* form=new QFormLayout(content);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto* q=new QTextEdit; q->setFixedHeight(75);
    auto* a=new QTextEdit; a->setFixedHeight(100);
    auto* diff=new QComboBox; diff->addItems({"Facile","Moyen","Difficile","Spécifique"});
    auto* category=new QLineEdit;
    auto* subcategory=new QLineEdit;
    auto* course=new QLineEdit;
    course->setPlaceholderText("Ex. CM2, TD2");
    form->addRow("Question",q); form->addRow("Réponse",a); form->addRow("Difficulté",diff);
    form->addRow("Catégorie / cours",category); form->addRow("Sous-catégorie / chapitre",subcategory);
    form->addRow("Cours / PDF",course);
    auto* questionImage = new ImageEditor;
    auto* answerImage = new ImageEditor;
    form->addRow("Image de la question", questionImage);
    form->addRow("Image de la réponse", answerImage);
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);
    outer->addWidget(scrollPage(content),1);
    outer->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&d,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    if (d.exec()!=QDialog::Accepted) return;
    if (q->toPlainText().trimmed().isEmpty() || a->toPlainText().trimmed().isEmpty()) { showError("La question et la réponse sont obligatoires."); return; }
    Flashcard c; c.question=q->toPlainText(); c.answer=a->toPlainText(); c.difficulty=difficultyFromName(diff->currentText());
    c.category=category->text(); c.subcategory=subcategory->text(); c.course=normalizedCourse(course->text());
    c.questionImage=questionImage->data(); c.answerImage=answerImage->data();
    if (c.difficulty==Difficulty::Specific && c.subcategory.trimmed().isEmpty()) { showError("Une carte spécifique doit être associée à une sous-catégorie / un chapitre."); return; }
    QString err; if (!db_.add(c,&err)) showError(err);
    refreshLibrary(); refreshDashboard(); refreshStats(); refreshRevisionFilters();
}
void MainWindow::editCard() {
    const auto selected = table_->selectionModel()->selectedRows(0);
    if (selected.size() != 1) return;
    const auto* idItem = table_->item(selected.first().row(), 6);
    if (!idItem) return;
    const int id = idItem->text().toInt();
    Flashcard card;
    for(const auto& c:db_.all()) if(c.id==id) {card=c;break;}
    if (card.id != id) { showError("Carte introuvable."); return; }
    QString imageError;
    if (!db_.loadImages(card,&imageError)) { showError(imageError); return; }
    QDialog d(this); d.setWindowTitle(QString("Modifier la flashcard n°%1").arg(id));
    fitDialog(d, 560, 450);
    auto* outer=new QVBoxLayout(&d);
    auto* content=new QWidget;
    auto* form=new QFormLayout(content);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto* q=new QTextEdit; q->setPlainText(card.question); q->setFixedHeight(75);
    auto* a=new QTextEdit; a->setPlainText(card.answer); a->setFixedHeight(100);
    auto* diff=new QComboBox; diff->addItems({"Facile","Moyen","Difficile","Spécifique"}); diff->setCurrentText(difficultyName(card.difficulty));
    auto* category=new QLineEdit(card.category);
    auto* subcategory=new QLineEdit(card.subcategory);
    auto* course=new QLineEdit(card.course);
    course->setPlaceholderText("Ex. CM2, TD2");
    form->addRow("Question",q);form->addRow("Réponse",a);form->addRow("Difficulté",diff);
    form->addRow("Catégorie / cours",category);form->addRow("Sous-catégorie / chapitre",subcategory);
    form->addRow("Cours / PDF",course);
    auto* questionImage = new ImageEditor(card.questionImage);
    auto* answerImage = new ImageEditor(card.answerImage);
    form->addRow("Image de la question", questionImage);
    form->addRow("Image de la réponse", answerImage);
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);
    outer->addWidget(scrollPage(content),1);
    outer->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&d,&QDialog::accept);connect(buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    if(d.exec()!=QDialog::Accepted)return;
    card.question=q->toPlainText();card.answer=a->toPlainText();card.difficulty=difficultyFromName(diff->currentText());
    card.category=category->text();card.subcategory=subcategory->text();card.course=normalizedCourse(course->text());
    card.questionImage=questionImage->data(); card.answerImage=answerImage->data();
    if(card.question.trimmed().isEmpty()||card.answer.trimmed().isEmpty()||(card.difficulty==Difficulty::Specific&&card.subcategory.trimmed().isEmpty())){showError("Question, réponse et sous-catégorie spécifique doivent être renseignées.");return;}
    QString err;
    if (!db_.update(card,&err)) { showError(err.isEmpty() ? "Carte introuvable." : err); return; }
    for (int i=currentIndex_; i<session_.size(); ++i) {
        if (session_[i].id == card.id) {
            session_[i] = card;
            if (i == currentIndex_) showCurrentCard();
        }
    }
    refreshLibrary(); refreshRevisionFilters();
}
void MainWindow::deleteCard() {
    // Capture database IDs, not row positions: the table can be sorted.
    const auto selected = table_->selectionModel()->selectedRows(0);
    if (selected.isEmpty()) return;
    QList<int> ids;
    QSet<int> uniqueIds;
    for (const auto& index : selected) {
        const auto* idItem = table_->item(index.row(), 6);
        bool validId = false;
        const int id = idItem ? idItem->text().toInt(&validId) : -1;
        if (!validId || id <= 0) {
            showError("Impossible d'identifier une des cartes sélectionnées.");
            return;
        }
        if (!uniqueIds.contains(id)) {
            uniqueIds.insert(id);
            ids.append(id);
        }
    }

    const int count = static_cast<int>(ids.size());
    const QString prompt = count == 1
        ? QStringLiteral("Êtes-vous sûr de vouloir supprimer 1 flashcard ?")
        : QString("Êtes-vous sûr de vouloir supprimer %1 flashcards ?").arg(count);
    if (QMessageBox::warning(this, "Confirmer la suppression",
            prompt + "\n\nCette action est irréversible.",
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;

    QString error;
    if (!db_.removeMany(ids, &error)) {
        showError(error);
        return;
    }

    if (db_.count() == 0) {
        // IDs may now be reused from 1. Do not retain references to deleted
        // cards from the old library in an in-memory revision session.
        session_.clear();
        currentIndex_ = 0;
        sessionStarted_ = false;
        showCurrentCard();
    } else {
        // Keep the historical count of already reviewed cards accurate. Delete
        // only pending session entries; completed entries are never reviewed again.
        const bool removedCurrent = currentIndex_ >= 0 && currentIndex_ < session_.size()
            && uniqueIds.contains(session_[currentIndex_].id);
        for (int i = static_cast<int>(session_.size()) - 1; i >= currentIndex_; --i) {
            if (!uniqueIds.contains(session_[i].id)) continue;
            session_.removeAt(i);
        }
        if (removedCurrent) showCurrentCard();
        else refreshSessionProgress();
    }

    refreshLibrary();
    refreshDashboard();
    refreshStats();
    refreshRevisionFilters();
}
void MainWindow::importCsv() {
    const QString path=QFileDialog::getOpenFileName(this,"Importer des flashcards",{}, "Fichiers CSV (*.csv)");
    if(path.isEmpty())return;
    QList<Flashcard> cards;QString err;
    if(!Csv::importFile(path,cards,&err)){showError(err);return;}
    int added=0, enriched=0, unchanged=0;
    if (!db_.importCards(cards, added, enriched, unchanged, &err)) { showError(err); return; }
    QMessageBox::information(this, "Import terminé",
        QString("%1 nouvelle(s) carte(s)\n%2 carte(s) enrichie(s) (cours ou image)\n%3 carte(s) déjà présente(s), inchangée(s).")
            .arg(added).arg(enriched).arg(unchanged));
    refreshLibrary();refreshDashboard();refreshStats();refreshRevisionFilters();
}
void MainWindow::exportCsv() {
    const QString path=QFileDialog::getSaveFileName(this,"Exporter les flashcards","NeuroRevision.csv","Fichiers CSV (*.csv)");
    if(path.isEmpty())return;
    QString err;
    const auto cards = db_.all(&err, true);
    if (!err.isEmpty()) { showError(err); return; }
    if(!Csv::exportFile(path,cards,&err))showError(err);
    else QMessageBox::information(this,"Export terminé","Les flashcards ont été exportées.");
}
