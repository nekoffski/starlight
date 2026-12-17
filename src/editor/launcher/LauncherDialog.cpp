#include "LauncherDialog.hh"

#include <QDir>
#include <QFileDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QShortcut>
#include <QStyledItemDelegate>
#include <QVBoxLayout>
#include <utility>

#include "NewProjectDialog.hh"
#include "RecentProjects.hh"

namespace sl::editor {
namespace {

void drawFolder(QPainter* painter, QPoint origin, const QColor& color) {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setBrush(Qt::NoBrush);
    painter->setPen(
        QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)
    );
    painter->translate(origin);
    painter->drawPolygon(
        QPolygon{{1, -7}, {8, -7}, {11, -4}, {21, -4}, {21, 8}, {1, 8}}
    );
    painter->drawLine(1, -2, 21, -2);
    painter->restore();
}

class RecentProjectDelegate final : public QStyledItemDelegate {
   public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(
        const QStyleOptionViewItem& option, const QModelIndex&
    ) const override {
        return {0, 2 * option.fontMetrics.height() + 20};
    }

    void paint(
        QPainter* painter, const QStyleOptionViewItem& option,
        const QModelIndex& index
    ) const override {
        auto row = option;
        initStyleOption(&row, index);
        const auto name = row.text;
        const auto path =
            QDir::toNativeSeparators(index.data(Qt::UserRole).toString());
        row.text.clear();
        row.widget->style()->drawControl(
            QStyle::CE_ItemViewItem, &row, painter, row.widget
        );

        painter->save();
        const bool selected = row.state & QStyle::State_Selected;
        const auto text = selected ? QPalette::HighlightedText : QPalette::Text;
        const auto bounds = row.rect.adjusted(12, 0, -12, 0);
        const int center = bounds.center().y();
        drawFolder(painter, {bounds.left(), center}, row.palette.color(text));
        painter->setPen(row.palette.color(text));
        auto font = row.font;
        font.setWeight(QFont::DemiBold);
        painter->setFont(font);
        const int height = row.fontMetrics.height();
        QRect line(
            bounds.left() + 34, center - height - 1, bounds.width() - 34, height
        );
        painter->drawText(
            line, Qt::AlignVCenter,
            painter->fontMetrics().elidedText(
                name, Qt::ElideRight, line.width()
            )
        );
        painter->setFont(row.font);
        if (not selected) {
            painter->setPen(row.palette.color(QPalette::PlaceholderText));
        }
        line.translate(0, height + 2);
        painter->drawText(
            line, Qt::AlignVCenter,
            row.fontMetrics.elidedText(path, Qt::ElideMiddle, line.width())
        );
        painter->restore();
    }
};

}  // namespace

LauncherDialog::LauncherDialog(RecentProjects& recentProjects)
    : m_recentProjects(recentProjects), m_error(new QLabel(this)) {
    setWindowTitle(QGuiApplication::applicationDisplayName());
    // main handles quit explicitly while the launcher is the primary window.
    setAttribute(Qt::WA_QuitOnClose, false);
    resize(640, 380);

    auto* create = new QPushButton(QStringLiteral("&New Project…"), this);
    create->setObjectName(QStringLiteral("newProject"));
    create->setAutoDefault(false);
    connect(
        create, &QPushButton::clicked, this,
        &LauncherDialog::showNewProjectDialog
    );
    auto* open = new QPushButton(QStringLiteral("&Open Project…"), this);
    open->setObjectName(QStringLiteral("openProject"));
    open->setAutoDefault(false);
    connect(
        open, &QPushButton::clicked, this, &LauncherDialog::showProjectPicker
    );

    auto* actions = new QHBoxLayout;
    auto* recentLabel = new QLabel(QStringLiteral("Recent Projects"), this);
    recentLabel->setObjectName(QStringLiteral("recentHeading"));
    actions->setSpacing(8);
    actions->addWidget(recentLabel);
    actions->addStretch();
    actions->addWidget(create);
    actions->addWidget(open);

    auto* recentList = new QListWidget(this);
    recentList->setObjectName(QStringLiteral("recentProjects"));
    recentList->setItemDelegate(new RecentProjectDelegate(recentList));
    recentList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    recentList->setAccessibleName(recentLabel->text());
    for (const auto& recent : m_recentProjects.entries()) {
        const auto display = QStringLiteral("%1\n%2").arg(
            recent.name, QDir::toNativeSeparators(recent.rootDirectory)
        );
        auto* item = new QListWidgetItem(recent.name, recentList);
        item->setData(Qt::AccessibleDescriptionRole, recent.rootDirectory);
        item->setToolTip(
            display.toHtmlEscaped().replace('\n', QStringLiteral("<br>"))
        );
        item->setData(Qt::UserRole, recent.rootDirectory);
    }
    const auto openRecent = [this](const QListWidgetItem* item) {
        if (item) {
            openProject(item->data(Qt::UserRole).toString());
        }
    };
    connect(recentList, &QListWidget::itemActivated, this, openRecent);
    auto* activateRecent = new QShortcut(recentList);
    activateRecent->setKeys(
        {QKeySequence{Qt::Key_Return}, QKeySequence{Qt::Key_Enter}}
    );
    activateRecent->setContext(Qt::WidgetShortcut);
    connect(
        activateRecent, &QShortcut::activated, this,
        [recentList, openRecent] { openRecent(recentList->currentItem()); }
    );

    m_error->setObjectName(QStringLiteral("openProjectError"));
    m_error->setWordWrap(true);
    m_error->setTextFormat(Qt::PlainText);
    m_error->hide();

    auto* content = new QVBoxLayout(this);
    content->setContentsMargins(16, 16, 16, 16);
    content->setSpacing(12);
    content->addLayout(actions);
    if (recentList->count() == 0) {
        auto* empty = new QLabel(
            QStringLiteral("Create or open a project to see it here."), this
        );
        empty->setAlignment(Qt::AlignCenter);
        empty->setObjectName(QStringLiteral("emptyProjects"));
        content->addWidget(empty, 1);
        recentList->hide();
    }
    content->addWidget(recentList, 1);
    content->addWidget(m_error);
}

void LauncherDialog::showNewProjectDialog() {
    auto* dialog = new NewProjectDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, this, [this, dialog] {
        if (auto project = dialog->takeCreatedProject()) {
            selectProject(std::move(*project));
        }
    });
    dialog->setWindowModality(Qt::ApplicationModal);
    dialog->show();
}

void LauncherDialog::showProjectPicker() {
    auto* picker = new QFileDialog(
        this, QStringLiteral("Open Project Folder"), QDir::homePath()
    );
    picker->setAttribute(Qt::WA_DeleteOnClose);
    picker->setFileMode(QFileDialog::Directory);
    picker->setOption(QFileDialog::ShowDirsOnly);
    connect(
        picker, &QFileDialog::fileSelected, this, &LauncherDialog::openProject
    );
    picker->QDialog::open();
}

void LauncherDialog::openProject(const QString& rootDirectory) {
    auto project = Project::open(rootDirectory);
    if (not project) {
        m_error->setText(QString::fromStdString(project.error().message()));
        m_error->show();
        return;
    }
    selectProject(std::move(*project));
}

void LauncherDialog::selectProject(Project project) {
    m_recentProjects.recordOpened(project);
    m_selectedProject = std::move(project);
    accept();
}

Opt<Project> LauncherDialog::takeSelectedProject() {
    return std::exchange(m_selectedProject, std::nullopt);
}

}  // namespace sl::editor
