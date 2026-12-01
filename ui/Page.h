#pragma once

#include <QWidget>

namespace lib { class LibraryService; }

/// 各功能页的统一接口：切换标签页时刷新数据
class Page : public QWidget
{
    Q_OBJECT
public:
    explicit Page(QWidget *parent = nullptr) : QWidget(parent) {}
    virtual void refresh() = 0;
};
