#include "ui/SettingsDialog.h"

#include "core/AppSettings.h"
#include "core/ConnectionStore.h"
#include "ui/Theme.h"
#include "ui/Translations.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>

namespace {

QLabel *hint(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setProperty("role", "hint");
    label->setWordWrap(true);
    return label;
}

int indexOf(SecretLocation location)
{
    return location == SecretLocation::CredentialStore ? 1 : 0;
}

}  // namespace

SettingsDialog::SettingsDialog(ConnectionStore *store, Hooks hooks, QWidget *parent)
    : QDialog(parent), m_store(store), m_hooks(std::move(hooks))
{
    setWindowTitle(tr("設定"));
    auto *grid = new QGridLayout(this);
    grid->setContentsMargins(24, 22, 24, 16);
    grid->setHorizontalSpacing(16);
    grid->setVerticalSpacing(6);
    grid->setColumnStretch(1, 1);
    grid->setColumnMinimumWidth(1, 320);

    int row = 0;
    const auto addRow = [&](const QString &title, QWidget *field, QWidget *below) {
        auto *label = new QLabel(title, this);
        label->setBuddy(field);
        grid->addWidget(label, row, 0, Qt::AlignRight | Qt::AlignVCenter);
        grid->addWidget(field, row, 1);
        ++row;
        if (below)
            grid->addWidget(below, row++, 1);
        grid->setRowMinimumHeight(row++, 10);
    };

    m_language = new QComboBox(this);
    m_language->setObjectName(QStringLiteral("languageCombo"));
    m_language->addItem(tr("システムに合わせる"), QString());
    for (const Translations::Language &language : Translations::languages())
        m_language->addItem(language.nativeName, language.code);
    m_language->setCurrentIndex(qMax(0, m_language->findData(AppSettings::language())));
    auto *restartRow = new QWidget(this);
    auto *restartLayout = new QHBoxLayout(restartRow);
    restartLayout->setContentsMargins(0, 0, 0, 0);
    m_restartHint = hint(QString(), restartRow);
    m_restartHint->setObjectName(QStringLiteral("restartHint"));
    m_restart = new QPushButton(tr("今すぐ再起動"), restartRow);
    m_restart->setObjectName(QStringLiteral("restartButton"));
    restartLayout->addWidget(m_restartHint, 1);
    restartLayout->addWidget(m_restart);
    addRow(tr("言語"), m_language, restartRow);

    m_theme = new QComboBox(this);
    m_theme->setObjectName(QStringLiteral("themeCombo"));
    m_theme->addItem(tr("ライト"), int(Theme::Mode::Light));
    m_theme->addItem(tr("ダーク"), int(Theme::Mode::Dark));
    addRow(tr("テーマ"), m_theme, nullptr);

    m_rowLimit = new QSpinBox(this);
    m_rowLimit->setObjectName(QStringLiteral("rowLimitSpin"));
    m_rowLimit->setRange(AppSettings::kMinResultRowLimit, AppSettings::kMaxResultRowLimit);
    m_rowLimit->setSingleStep(1000);
    m_rowLimit->setGroupSeparatorShown(true);
    m_rowLimit->setSuffix(tr(" 行"));
    m_rowLimit->setValue(AppSettings::resultRowLimit());
    addRow(tr("クエリ結果の最大行数"), m_rowLimit,
           hint(tr("クエリタブは、これを超える行を読み込みません。"), this));

    m_secrets = new QComboBox(this);
    m_secrets->setObjectName(QStringLiteral("secretsCombo"));
    m_secrets->addItem(tr("connections.json（既定）"));
    m_secrets->addItem(tr("OS の資格情報ストア"));
    m_secrets->setCurrentIndex(indexOf(m_store->secretLocation()));
    addRow(tr("パスワードの保存先"), m_secrets,
           hint(tr("connections.json には平文で保存します（読み書きできるのは所有者だけです）。"
                   "資格情報ストアは macOS のキーチェーン、Windows の資格情報マネージャー、Linux の Secret Service です。"
                   "切り替えると、保存済みのパスワードをすべて移します。"
                   "署名のないビルドでは、macOS がキーチェーンへのアクセス許可を求めることがあります。"),
                this));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    grid->addWidget(buttons, row, 0, 1, 2);

    connect(m_language, &QComboBox::currentIndexChanged, this, [this] {
        AppSettings::setLanguage(m_language->currentData().toString());
        updateRestartRow();
    });
    connect(m_restart, &QPushButton::clicked, this, [this] {
        const QString blocker = m_hooks.restartBlocker ? m_hooks.restartBlocker() : QString();
        if (!blocker.isEmpty())
            QMessageBox::information(this, tr("再起動できません"), blocker);
        else if (m_hooks.restart)
            m_hooks.restart();
    });

    const auto showTheme = [this] {
        const QSignalBlocker blocker(m_theme);
        m_theme->setCurrentIndex(m_theme->findData(int(Theme::instance().mode())));
    };
    showTheme();
    connect(&Theme::instance(), &Theme::changed, this, showTheme);
    connect(m_theme, &QComboBox::currentIndexChanged, this,
            [this] { Theme::instance().apply(Theme::Mode(m_theme->currentData().toInt())); });

    connect(m_rowLimit, &QSpinBox::valueChanged, this, [](int rows) { AppSettings::setResultRowLimit(rows); });
    connect(m_secrets, &QComboBox::currentIndexChanged, this, &SettingsDialog::moveSecrets);

    updateRestartRow();
    grid->setSizeConstraint(QLayout::SetFixedSize);
}

void SettingsDialog::updateRestartRow()
{
    const bool pending = AppSettings::language() != m_hooks.startupLanguage;
    m_restartHint->setText(pending ? tr("言語の変更は再起動後に反映されます。") : tr("言語は再起動後に切り替わります。"));
    m_restart->setVisible(pending);
}

void SettingsDialog::moveSecrets(int index)
{
    const SecretLocation target = index == 1 ? SecretLocation::CredentialStore : SecretLocation::File;
    if (target == m_store->secretLocation())
        return;
    QString error;
    const bool clean = m_store->moveSecrets(
        target, [target] { AppSettings::setUseKeychain(target == SecretLocation::CredentialStore); }, &error);
    if (m_store->secretLocation() != target) {
        const QSignalBlocker blocker(m_secrets);
        m_secrets->setCurrentIndex(indexOf(m_store->secretLocation()));
        QMessageBox::warning(this, tr("保存先を変更できません"),
                             tr("パスワードはこれまでの場所に残したままです。保存先は変更していません。\n\n%1").arg(error));
    } else if (!clean) {
        QMessageBox::warning(this, tr("パスワードの保存先"),
                             tr("保存先は変更しましたが、古い場所のパスワードを消せませんでした。\n\n%1").arg(error));
    }
}
