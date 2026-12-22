#include <stdio.h>

#include <QApplication>
#include <QDialogButtonBox>
#include <QLabel>
#include <QStyleHints>
#include <QVBoxLayout>

#include <dialogs/LtxAboutDialog>

LTX_NAMESPACE

/*!
    \class LtxAboutDialog
    \inmodule TeXnical
    \brief Creates an About dialog for the user to view.

    Normally a user may expect to see an About dialog displaying some basic
    information related to the app. Luckily TeXnical is able to have this
    feature implemented.
*/

/*!
    Constructs the dialog.
*/
LtxAboutDialog::LtxAboutDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("About"));
    resize(300, 200);
    setupUi();
}

void LtxAboutDialog::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(30, 30, 30, 30);
    root->setSpacing(10);
    setLayout(root);

    m_titleLabel = new QLabel(this);
    m_titleLabel->setAlignment(Qt::AlignCenter);
    root->addWidget(m_titleLabel);
    updateLogo();

    auto *subtitleLabel = new QLabel(this);
    subtitleLabel->setText(tr("A LaTeX IDE"));
    subtitleLabel->setAlignment(Qt::AlignCenter);
    root->addWidget(subtitleLabel);
    auto *versionLabel = new QLabel(this);
    versionLabel->setText(tr("Version %1.%2.%3").arg(LTX_VERSION_MAJOR).arg(LTX_VERSION_MINOR).arg(LTX_VERSION_PATCH));
    versionLabel->setAlignment(Qt::AlignCenter);
    root->addWidget(versionLabel);
    auto *copyrightLabel = new QLabel(this);
    copyrightLabel->setText(tr("Copyright © %1").arg(qApp->organizationName()));
    copyrightLabel->setAlignment(Qt::AlignCenter);
    root->addWidget(copyrightLabel);
    auto *buildInfoLabel = new QLabel(this);
    char *str = (char *)malloc(sizeof(char) * 256);
    sprintf(str, LTX_COMPILER_NAME, LTX_COMPILER_FORMAT);
    const QString compiler = QString::fromStdString(str);
    buildInfoLabel->setText(tr("Built on %1 at %2 on %3 on %4").arg(__DATE__, __TIME__, compiler, LTX_OS));
    buildInfoLabel->setTextInteractionFlags(Qt::TextBrowserInteraction);
    root->addWidget(buildInfoLabel);
    free(str);

    auto *closeBox = new QDialogButtonBox(QDialogButtonBox::Ok, this);
    connect(closeBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    root->addWidget(closeBox);
}

void LtxAboutDialog::updateLogo()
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

    // QIcon::pixmap preserves the SVG's natural aspect ratio within the bounding box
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
