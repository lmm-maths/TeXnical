#include <QApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMimeData>
#include <QPushButton>
#include <QStyleHints>
#include <QUrl>
#include <QVBoxLayout>

#include <widgets/LtxWelcomeWidget>

LTX_NAMESPACE

/*!
    \class LtxWelcomeWidget
    \inmodule TeXnical
    \brief Displays the startup welcome card when no project is open.

    LtxWelcomeWidget provides buttons to create or open a project, adapts the
    TeXnical SVG logo to light and dark color schemes, and accepts dropped
    project folders or local files.
*/

/*!
    \fn void LtxWelcomeWidget::createProjectRequested()

    This signal is emitted when the user clicks \gui {Create New Project...}.
*/

/*!
    \fn void LtxWelcomeWidget::openProjectRequested()

    This signal is emitted when the user clicks \gui {Open Project Folder...}.
*/

/*!
    \fn void LtxWelcomeWidget::directoryDropped(const QString &dirPath)

    This signal is emitted when a local directory at \a dirPath is dropped onto
    the welcome screen.
*/

/*!
    \fn void LtxWelcomeWidget::filesDropped(const QStringList &filePaths)

    This signal is emitted when local \a filePaths are dropped onto the welcome
    screen.
*/

/*!
    Constructs an LtxWelcomeWidget with the given \a parent and enables
    drag-and-drop.
*/
LtxWelcomeWidget::LtxWelcomeWidget(QWidget *parent)
    : QFrame(parent)
{
    setAcceptDrops(true);
    setObjectName("welcomeWidget");
    setupUi();
}

void LtxWelcomeWidget::setupUi()
{
    QVBoxLayout *outerLayout = new QVBoxLayout(this);
    outerLayout->setAlignment(Qt::AlignCenter);

    m_card = new QFrame(this);
    m_card->setObjectName("welcomeCard");
    m_card->setMaximumWidth(460);
    m_card->setFrameShape(QFrame::StyledPanel);
    m_card->setStyleSheet(
        "#welcomeCard {"
        "  border: 1px solid rgba(128, 128, 128, 0.25);"
        "  border-radius: 10px;"
        "  padding: 24px;"
        "}"
    );

    QVBoxLayout *cardLayout = new QVBoxLayout(m_card);
    cardLayout->setSpacing(14);
    cardLayout->setContentsMargins(28, 28, 28, 24);

    m_titleLabel = new QLabel(m_card);
    m_titleLabel->setAlignment(Qt::AlignCenter);
    updateLogo();

    m_subtitleLabel = new QLabel(tr("Pronounced as \"Technical\""), m_card);
    m_subtitleLabel->setAlignment(Qt::AlignCenter);
    m_subtitleLabel->setStyleSheet("color: palette(placeholder-text);");

    QHBoxLayout *btnLayout = new QHBoxLayout();
    btnLayout->setSpacing(10);

    m_btnNewProject = new QPushButton(tr("Create New Project..."), m_card);
    m_btnNewProject->setMinimumHeight(36);
    m_btnNewProject->setDefault(true);

    m_btnOpenProject = new QPushButton(tr("Open Project Folder..."), m_card);
    m_btnOpenProject->setMinimumHeight(36);

    btnLayout->addWidget(m_btnNewProject);
    btnLayout->addWidget(m_btnOpenProject);

    m_hintLabel = new QLabel(
        tr("Select or drop a project folder to begin.<br>"
           "<span style='font-size: small;'>"
           "New Project: <b>Ctrl+Shift+N</b> &nbsp;&bull;&nbsp; "
           "Open Folder: <b>Ctrl+O</b>"
           "</span>"),
        m_card
    );

    m_hintLabel->setTextFormat(Qt::RichText);
    m_hintLabel->setAlignment(Qt::AlignCenter);
    m_hintLabel->setWordWrap(true);
    m_hintLabel->setStyleSheet("color: palette(placeholder-text);");

    cardLayout->addWidget(m_titleLabel);
    cardLayout->addWidget(m_subtitleLabel);
    cardLayout->addSpacing(6);
    cardLayout->addLayout(btnLayout);
    cardLayout->addSpacing(4);
    cardLayout->addWidget(m_hintLabel);

    outerLayout->addWidget(m_card);

    connect(m_btnNewProject, &QPushButton::clicked,
            this, &LtxWelcomeWidget::createProjectRequested);
    connect(m_btnOpenProject, &QPushButton::clicked,
            this, &LtxWelcomeWidget::openProjectRequested);

#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged,
            this, [this](Qt::ColorScheme) {
                updateLogo();
            });
#endif
}

/*!
    \reimp
*/
void LtxWelcomeWidget::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData() && event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

/*!
    \reimp
*/
void LtxWelcomeWidget::dropEvent(QDropEvent *event)
{
    const QMimeData *mimeData = event->mimeData();
    if (!mimeData || !mimeData->hasUrls()) {
        QFrame::dropEvent(event);
        return;
    }

    QStringList files;
    for (const QUrl &url : mimeData->urls()) {
        if (!url.isLocalFile()) {
            continue;
        }

        const QString localPath = url.toLocalFile();
        if (QFileInfo(localPath).isDir()) {
            event->acceptProposedAction();
            emit directoryDropped(localPath);
            return;
        }

        files << localPath;
    }

    if (!files.isEmpty()) {
        event->acceptProposedAction();
        emit filesDropped(files);
        return;
    }

    QFrame::dropEvent(event);
}

/*!
    \reimp
*/
void LtxWelcomeWidget::changeEvent(QEvent *event)
{
    QFrame::changeEvent(event);

    if (event->type() == QEvent::ApplicationPaletteChange
        || event->type() == QEvent::PaletteChange
        || event->type() == QEvent::ThemeChange) {
        updateLogo();
    }
}

/*!
    \reimp
*/
void LtxWelcomeWidget::updateLogo()
{
    bool isDark = false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
    if (scheme != Qt::ColorScheme::Unknown) {
        isDark = (scheme == Qt::ColorScheme::Dark);
    } else {
        isDark = (palette().color(QPalette::Window).lightness() < 128);
    }
#else
    isDark = (palette().color(QPalette::Window).lightness() < 128);
#endif

    const QString svgPath = isDark ? ":/app/dark.svg" : ":/app/light.svg";

    QFont refFont = font();
    refFont.setPointSize(22);
    const int targetHeight = QFontMetrics(refFont).height();

    // QIcon::pixmap preserves svg's natural aspect ratio within the bbox
    const QPixmap logo = QIcon(svgPath).pixmap(QSize(400, targetHeight), devicePixelRatio());
    if (!logo.isNull()) {
        m_titleLabel->setPixmap(logo);
    } else {
        // Fallback if SVG plugin is missing
        refFont.setBold(true);
        m_titleLabel->setFont(refFont);
        m_titleLabel->setText(tr("TeXnical"));
    }
}

LTX_END_NAMESPACE
