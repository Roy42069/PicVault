#pragma once
#include <QMainWindow>
#include <QThreadPool>
#include "vault/Store.h"

class Gallery;
class PhotoList;
class QTreeWidget;
class QTreeWidgetItem;
class QPushButton;
class QLabel;

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
    void openFolder(const QString &folder, Vault::Ptr session);
private:
    QString root, folder;
    Vault::Ptr key;
    Gallery *grid;
    PhotoList *photos;
    QTreeWidget *tree;
    QPushButton *choose, *encrypt, *add, *lock;
    QLabel *path, *status, *notice;
    QThreadPool jobs;
    bool busy=false;
    quint64 epoch=0;
    std::shared_ptr<std::atomic_bool> stop;
    void controls();
    void enter(const QString &dir);
    void browse(QTreeWidgetItem *node);
    void scan(bool recursive);
    void confirm(Store::Plan plan);
    void clearSession();
    void closeEvent(QCloseEvent *event) override;
    void run(std::function<std::function<void()>()> job);
};
