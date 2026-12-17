#include "NewProjectDialog.hh"

#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <utility>

namespace sl::editor {

NewProjectDialog::NewProjectDialog(QWidget* parent)
    : QDialog(parent),
      m_name(new QLineEdit(this)),
      m_location(new QLineEdit(this)),
      m_error(new QLabel(this)) {
    setWindowTitle(QStringLiteral("New Project"));
    setMinimumWidth(460);

    m_name->setObjectName(QStringLiteral("projectName"));
    m_location->setObjectName(QStringLiteral("projectLocation"));
    m_location->setPlaceholderText(QStringLiteral("Choose a parent folder"));
    auto* browse = new QPushButton(QStringLiteral("&Browse…"), this);
    browse->setObjectName(QStringLiteral("browseProjectLocation"));
    browse->setAutoDefault(false);
    connect(
        browse, &QPushButton::clicked, this, &NewProjectDialog::chooseLocation
    );

    auto* location = new QHBoxLayout;
    location->addWidget(m_location, 1);
    location->addWidget(browse);
    auto* form = new QFormLayout;
    form->addRow(QStringLiteral("&Name"), m_name);
    auto* locationLabel = new QLabel(QStringLiteral("&Location"), this);
    locationLabel->setBuddy(m_location);
    form->addRow(locationLabel, location);

    m_error->setObjectName(QStringLiteral("createProjectError"));
    m_error->setWordWrap(true);
    m_error->setTextFormat(Qt::PlainText);
    m_error->hide();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    buttons->setObjectName(QStringLiteral("projectActions"));
    auto* create = buttons->addButton(
        QStringLiteral("&Create Project"), QDialogButtonBox::AcceptRole
    );
    create->setObjectName(QStringLiteral("createProject"));
    create->setDefault(true);
    connect(
        buttons, &QDialogButtonBox::accepted, this, &NewProjectDialog::accept
    );
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* content = new QVBoxLayout(this);
    content->setContentsMargins(16, 16, 16, 16);
    content->setSpacing(12);
    form->setSpacing(8);
    location->setSpacing(8);
    content->addLayout(form);
    content->addWidget(m_error);
    content->addWidget(buttons);
    m_name->setFocus();
}

void NewProjectDialog::chooseLocation() {
    const auto location = m_location->text();
    const auto initialDirectory =
        location.isEmpty() ? QDir::homePath() : location;
    auto* picker = new QFileDialog(
        this, QStringLiteral("Choose Project Location"), initialDirectory
    );
    picker->setAttribute(Qt::WA_DeleteOnClose);
    // Keep folder selection in a Qt window while the create form is modal.
    picker->setOption(QFileDialog::DontUseNativeDialog);
    picker->setFileMode(QFileDialog::Directory);
    picker->setOption(QFileDialog::ShowDirsOnly);
    connect(
        picker, &QFileDialog::fileSelected, m_location, &QLineEdit::setText
    );
    picker->setWindowModality(Qt::ApplicationModal);
    picker->show();
}

void NewProjectDialog::accept() {
    auto created = Project::create(m_location->text(), m_name->text());
    if (not created) {
        m_error->setText(QString::fromStdString(created.error().message()));
        m_error->show();
        return;
    }
    m_createdProject = std::move(*created);
    QDialog::accept();
}

Opt<Project> NewProjectDialog::takeCreatedProject() {
    return std::exchange(m_createdProject, std::nullopt);
}

}  // namespace sl::editor
