#include "SkyWidget.hh"

#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSizePolicy>
#include <QVBoxLayout>
#include <variant>

#include "PanoramaPickerDialog.hh"
#include "project/ProjectAssets.hh"
#include "scene/SceneSession.hh"

namespace sl::editor {

SkyWidget::SkyWidget(
    SceneSession& session, ProjectAssets& assets, QWidget* parent
)
    : QWidget(parent),
      m_session(session),
      m_assets(assets),
      m_source(new QLabel(this)),
      m_error(new QLabel(this)),
      m_choose(new QPushButton(QStringLiteral("Choose…"), this)),
      m_clear(new QPushButton(QStringLiteral("Clear"), this)) {
    setObjectName(QStringLiteral("skyPanel"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 4, 8, 4);
    layout->setSpacing(4);

    auto* heading = new QLabel(QStringLiteral("Skybox"), this);
    auto font = heading->font();
    font.setWeight(QFont::DemiBold);
    heading->setFont(font);
    layout->addWidget(heading);

    m_source->setObjectName(QStringLiteral("skyboxSource"));
    m_source->setTextFormat(Qt::PlainText);
    m_source->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(m_source);

    auto* actions = new QHBoxLayout;
    actions->setSpacing(4);
    m_choose->setObjectName(QStringLiteral("chooseSkybox"));
    m_clear->setObjectName(QStringLiteral("clearSkybox"));
    actions->addWidget(m_choose);
    actions->addWidget(m_clear);
    actions->addStretch();
    layout->addLayout(actions);

    m_error->setObjectName(QStringLiteral("skyboxError"));
    m_error->setProperty("editorError", true);
    m_error->setWordWrap(true);
    m_error->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_error->setTextFormat(Qt::PlainText);
    m_error->hide();
    layout->addWidget(m_error);

    if (not m_session.canSetSkybox()) {
        auto* unavailable =
            new QLabel(QStringLiteral("Skybox loading unavailable"), this);
        unavailable->setWordWrap(true);
        layout->addWidget(unavailable);
    }
    layout->addStretch();

    connect(m_choose, &QPushButton::clicked, this, &SkyWidget::choose);
    connect(m_clear, &QPushButton::clicked, this, [this] {
        report(m_session.clearSkybox());
    });
    connect(&m_session, &SceneSession::skyboxChanged, this, [this] {
        report({});
        refresh();
    });
    connect(
        &m_assets, &ProjectAssets::catalogChanged, this, &SkyWidget::refresh
    );

    refresh();
}

void SkyWidget::refresh() {
    const auto source = m_session.skyboxSource();
    QString label = QStringLiteral("None");
    if (source) {
        if (const auto* guid = std::get_if<AssetGuid>(&*source)) {
            const auto entry = m_assets.findByGuid(*guid);
            label = entry && entry->kind == AssetKind::panorama
                        ? QString::fromStdString(entry->path)
                        : QStringLiteral("Missing panorama (%1)")
                              .arg(QString::fromStdString(guid->text()));
        } else {
            label = QString::fromStdString(std::get<Str>(*source));
        }
    }

    m_source->setToolTip(label);
    m_source->setAccessibleName(label);
    elideSource();

    m_choose->setEnabled(m_session.canSetSkybox());
    m_clear->setEnabled(source.has_value());
}

void SkyWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    elideSource();
}

void SkyWidget::elideSource() {
    const auto margins = layout()->contentsMargins();
    m_source->setText(m_source->fontMetrics().elidedText(
        m_source->toolTip(), Qt::ElideMiddle,
        contentsRect().width() - margins.left() - margins.right()
    ));
}

void SkyWidget::choose() {
    const auto revision = m_session.revision();
    const auto source = m_session.skyboxSource();
    Opt<AssetGuid> selected;
    if (source) {
        if (const auto* guid = std::get_if<AssetGuid>(&*source)) {
            selected = *guid;
        }
    }

    PanoramaPickerDialog picker(m_assets, selected, this);
    if (picker.exec() == QDialog::Accepted) {
        if (const auto guid = picker.selectedSource()) {
            report(m_session.setSkybox(*guid, revision));
        }
    }
}

void SkyWidget::report(const Result<void>& result) {
    m_error->setText(
        result ? QString{} : QString::fromStdString(result.error().message())
    );
    m_error->setToolTip(m_error->text());
    m_error->setVisible(not result);
}

}  // namespace sl::editor
