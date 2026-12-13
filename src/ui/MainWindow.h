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

// 主視窗管理保險箱的解鎖狀態、目錄導覽與批次加密。
class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
    // 以已解鎖的工作階段開啟根目錄，供解鎖、加密完成及測試共用。
    void openFolder(const QString &folder, Vault::Ptr session);
private:
    // root 是保險箱邊界，folder 是目前瀏覽的目錄，兩者可能不同。
    QString root, folder;
    Vault::Ptr key;
    Gallery *grid;
    PhotoList *photos;
    QTreeWidget *tree;
    QPushButton *choose, *encrypt, *add, *lock;
    QLabel *path, *status, *notice;
    QThreadPool jobs;
    bool busy=false;
    // epoch 用來忽略過期回覆，stop 則通知仍在執行的批次工作停止。
    quint64 epoch=0;
    std::shared_ptr<std::atomic_bool> stop;
    void controls();
    void enter(const QString &dir);
    void browse(QTreeWidgetItem *node);
    // 遞迴模式掃描整個保險箱，增量按鈕只處理目前這一層。
    void scan(bool recursive);
    void confirm(Store::Plan plan);
    void clearSession();
    void closeEvent(QCloseEvent *event) override;
    // 背景工作回傳一個更新介面的函式，由主執行緒決定是否執行。
    void run(std::function<std::function<void()>()> job);
};
