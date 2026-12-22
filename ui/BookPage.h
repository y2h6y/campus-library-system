#pragma once

#include "Page.h"
#include "library/Entities.h"

#include <QVector>

class QLineEdit;
class QTableWidget;
class QLabel;
class QCheckBox;
class QPushButton;

namespace lib { class LibraryService; }

/// 图书管理页：检索、新增、修改、删除
class BookPage : public Page
{
    Q_OBJECT
public:
    explicit BookPage(lib::LibraryService &service, QWidget *parent = nullptr);

    void refresh() override;
    /// 读者模式：隐藏新增/修改/删除（并禁用双击编辑），改为显示“借阅”“预约”
    void setReadOnly(bool readOnly);

private slots:
    void onSearch();
    void onAdd();
    void onEdit();
    void onDelete();
    void onBorrow();
    void onReserve();

private:
    qint64 selectedBookId() const;
    lib::Book currentSelection() const;
    void showResult(const lib::OperationResult &result);

    lib::LibraryService &m_service;
    QLineEdit  *m_keyword        = nullptr;
    QCheckBox  *m_onlyAvailable  = nullptr;
    QTableWidget *m_table        = nullptr;
    QLabel     *m_summary        = nullptr;
    QVector<QPushButton *> m_writeButtons;
    QPushButton *m_borrowBtn      = nullptr;
    QPushButton *m_reserveBtn     = nullptr;
    bool        m_readOnly       = false;
    QVector<lib::Book> m_books;
};
