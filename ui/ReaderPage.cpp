#include "ReaderPage.h"

#include "library/LibraryService.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

namespace {

bool editReaderDialog(QWidget *parent, lib::Reader &reader, bool isNew)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(isNew ? QStringLiteral("登记读者") : QStringLiteral("修改读者"));

    auto *no   = new QLineEdit(reader.readerNo, &dlg);
    auto *name = new QLineEdit(reader.name, &dlg);
    auto *type = new QComboBox(&dlg);
    type->addItems({QStringLiteral("学生"), QStringLiteral("教师")});
    type->setCurrentText(reader.type.isEmpty() ? QStringLiteral("学生") : reader.type);
    auto *dept = new QLineEdit(reader.department, &dlg);
    auto *status = new QComboBox(&dlg);
    status->addItem(QStringLiteral("正常"), lib::Reader::statusActive());
    status->addItem(QStringLiteral("冻结"), lib::Reader::statusFrozen());
    status->setCurrentIndex(reader.status == lib::Reader::statusFrozen() ? 1 : 0);

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("读者证号 *"), no);
    form->addRow(QStringLiteral("姓名 *"), name);
    form->addRow(QStringLiteral("类型"), type);
    form->addRow(QStringLiteral("院系"), dept);
    form->addRow(QStringLiteral("状态"), status);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    auto *layout = new QVBoxLayout(&dlg);
    layout->addLayout(form);
    layout->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted)
        return false;

    reader.readerNo   = no->text().trimmed();
    reader.name       = name->text().trimmed();
    reader.type       = type->currentText();
    reader.department = dept->text().trimmed();
    reader.status     = status->currentData().toString();
    return true;
}

} // namespace

ReaderPage::ReaderPage(lib::LibraryService &service, QWidget *parent)
    : Page(parent)
    , m_service(service)
{
    auto *toolbar = new QHBoxLayout;
    m_keyword = new QLineEdit(this);
    m_keyword->setPlaceholderText(QStringLiteral("读者证号 / 姓名 / 院系"));

    auto *searchBtn = new QPushButton(QStringLiteral("查询"), this);
    auto *addBtn    = new QPushButton(QStringLiteral("登记"), this);
    auto *editBtn   = new QPushButton(QStringLiteral("修改"), this);
    auto *delBtn    = new QPushButton(QStringLiteral("删除"), this);
    auto *resetBtn  = new QPushButton(QStringLiteral("重置密码"), this);

    toolbar->addWidget(new QLabel(QStringLiteral("检索："), this));
    toolbar->addWidget(m_keyword, 1);
    toolbar->addWidget(searchBtn);
    toolbar->addSpacing(12);
    toolbar->addWidget(addBtn);
    toolbar->addWidget(editBtn);
    toolbar->addWidget(delBtn);
    toolbar->addWidget(resetBtn);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(6);
    m_table->setHorizontalHeaderLabels({QStringLiteral("ID"), QStringLiteral("读者证号"),
                                        QStringLiteral("姓名"), QStringLiteral("类型"),
                                        QStringLiteral("院系"), QStringLiteral("状态")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);

    m_summary = new QLabel(this);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(toolbar);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_summary);

    connect(searchBtn, &QPushButton::clicked, this, &ReaderPage::onSearch);
    connect(m_keyword, &QLineEdit::returnPressed, this, &ReaderPage::onSearch);
    connect(addBtn,  &QPushButton::clicked, this, &ReaderPage::onAdd);
    connect(editBtn, &QPushButton::clicked, this, &ReaderPage::onEdit);
    connect(delBtn,  &QPushButton::clicked, this, &ReaderPage::onDelete);
    connect(resetBtn, &QPushButton::clicked, this, &ReaderPage::onResetPassword);
    connect(m_table, &QTableWidget::doubleClicked, this, &ReaderPage::onEdit);
}

void ReaderPage::refresh()
{
    onSearch();
}

void ReaderPage::onSearch()
{
    qint64 total = 0;
    m_readers = m_service.searchReaders(m_keyword->text(), 0, 500, &total);

    m_table->setRowCount(m_readers.size());
    for (int row = 0; row < m_readers.size(); ++row) {
        const lib::Reader &r = m_readers.at(row);
        const QStringList cells = {
            QString::number(r.id), r.readerNo, r.name, r.type, r.department,
            r.status == lib::Reader::statusActive() ? QStringLiteral("正常") : QStringLiteral("冻结")};
        for (int col = 0; col < cells.size(); ++col)
            m_table->setItem(row, col, new QTableWidgetItem(cells.at(col)));
    }
    m_summary->setText(QStringLiteral("共 %1 位读者（当前显示 %2 位）").arg(total).arg(m_readers.size()));
}

qint64 ReaderPage::selectedReaderId() const
{
    const QList<QTableWidgetItem *> items = m_table->selectedItems();
    if (items.isEmpty())
        return 0;
    return m_table->item(items.first()->row(), 0)->text().toLongLong();
}

lib::Reader ReaderPage::currentSelection() const
{
    const qint64 id = selectedReaderId();
    for (const lib::Reader &r : m_readers) {
        if (r.id == id)
            return r;
    }
    return {};
}

void ReaderPage::onAdd()
{
    lib::Reader reader;
    if (!editReaderDialog(this, reader, true))
        return;
    showResult(m_service.addReader(reader));
    refresh();
}

void ReaderPage::onEdit()
{
    lib::Reader reader = currentSelection();
    if (reader.id <= 0) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先选择一位读者"));
        return;
    }
    if (!editReaderDialog(this, reader, false))
        return;
    showResult(m_service.updateReader(reader));
    refresh();
}

void ReaderPage::onDelete()
{
    const qint64 id = selectedReaderId();
    if (id <= 0) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先选择一位读者"));
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("确认删除"),
                              QStringLiteral("确定要删除所选读者吗？\n有未归还图书的读者将被拒绝删除。"))
            != QMessageBox::Yes)
        return;
    showResult(m_service.removeReader(id));
    refresh();
}

void ReaderPage::onResetPassword()
{
    const lib::Reader reader = currentSelection();
    if (reader.id <= 0) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先选择一位读者"));
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("重置密码"),
                              QStringLiteral("确定把 %1（%2）的登录密码重置为初始密码吗？")
                                  .arg(reader.name, reader.readerNo))
            != QMessageBox::Yes)
        return;
    showResult(m_service.resetReaderPassword(reader.id));
}

void ReaderPage::showResult(const lib::OperationResult &result)
{
    if (result.ok)
        QMessageBox::information(this, QStringLiteral("成功"), result.message);
    else
        QMessageBox::warning(this, QStringLiteral("操作失败"), result.message);
}
