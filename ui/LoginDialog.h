#pragma once

#include <QDialog>

class QLineEdit;
class QLabel;

namespace lib { class LibraryService; }

/// 登录对话框：校验通过后 LibraryService 进入对应角色的会话
class LoginDialog : public QDialog
{
    Q_OBJECT
public:
    explicit LoginDialog(lib::LibraryService &service, QWidget *parent = nullptr);

private slots:
    void onLogin();

private:
    lib::LibraryService &m_service;
    QLineEdit *m_username = nullptr;
    QLineEdit *m_password = nullptr;
    QLabel    *m_message  = nullptr;
    int        m_failures = 0;
};

/// 修改当前登录账号的密码；成功返回 true
bool changePasswordDialog(QWidget *parent, lib::LibraryService &service);
