#include "LoginDialog.h"

#include "library/LibraryService.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

LoginDialog::LoginDialog(lib::LibraryService &service, QWidget *parent)
    : QDialog(parent)
    , m_service(service)
{
    setWindowTitle(QStringLiteral("登录 - 校园图书借阅管理系统"));
    setMinimumWidth(380);

    auto *title = new QLabel(QStringLiteral("<h3>校园图书借阅管理系统</h3>"), this);
    title->setAlignment(Qt::AlignCenter);

    m_username = new QLineEdit(this);
    m_username->setPlaceholderText(QStringLiteral("管理员账号 / 读者证号"));
    m_password = new QLineEdit(this);
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(QStringLiteral("密码"));

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("账号："), m_username);
    form->addRow(QStringLiteral("密码："), m_password);

    m_message = new QLabel(this);
    m_message->setStyleSheet(QStringLiteral("color:#c0392b;"));
    m_message->setWordWrap(true);

    auto *hint = new QLabel(
        QStringLiteral("读者账号为读者证号，初始密码 123456；登录后可在“账号”菜单修改密码。"), this);
    hint->setStyleSheet(QStringLiteral("color:#7f8c8d;"));
    hint->setWordWrap(true);

    auto *buttons = new QDialogButtonBox(this);
    auto *loginBtn = buttons->addButton(QStringLiteral("登录"), QDialogButtonBox::AcceptRole);
    buttons->addButton(QStringLiteral("退出"), QDialogButtonBox::RejectRole);
    loginBtn->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &LoginDialog::onLogin);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(title);
    layout->addLayout(form);
    layout->addWidget(m_message);
    layout->addWidget(hint);
    layout->addWidget(buttons);
}

void LoginDialog::onLogin()
{
    const lib::OperationResult r = m_service.login(m_username->text(), m_password->text());
    if (r.ok) {
        accept();
        return;
    }
    ++m_failures;
    m_message->setText(m_failures >= 5
                           ? QStringLiteral("%1（已连续失败 %2 次，请确认账号后再试）").arg(r.message).arg(m_failures)
                           : r.message);
    m_password->clear();
    m_password->setFocus();
}

bool changePasswordDialog(QWidget *parent, lib::LibraryService &service)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QStringLiteral("修改密码"));
    dlg.setMinimumWidth(340);

    auto make = [&dlg](const QString &placeholder) {
        auto *e = new QLineEdit(&dlg);
        e->setEchoMode(QLineEdit::Password);
        e->setPlaceholderText(placeholder);
        return e;
    };
    auto *oldPw = make(QStringLiteral("原密码"));
    auto *newPw = make(QStringLiteral("至少 6 位"));
    auto *again = make(QStringLiteral("再次输入新密码"));

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("原密码："), oldPw);
    form->addRow(QStringLiteral("新密码："), newPw);
    form->addRow(QStringLiteral("确认新密码："), again);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    auto *layout = new QVBoxLayout(&dlg);
    layout->addLayout(form);
    layout->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted)
        return false;
    if (newPw->text() != again->text()) {
        QMessageBox::warning(parent, QStringLiteral("操作失败"), QStringLiteral("两次输入的新密码不一致"));
        return false;
    }
    const lib::OperationResult r = service.changePassword(oldPw->text(), newPw->text());
    if (!r.ok) {
        QMessageBox::warning(parent, QStringLiteral("操作失败"), r.message);
        return false;
    }
    QMessageBox::information(parent, QStringLiteral("成功"), r.message);
    return true;
}
