#include <QApplication>
#include <QStyle>
#include "MainWindow.h"
#include "gallery/Gallery.h"
#include <QCloseEvent>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QAbstractListModel>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

// 切換目錄時一次重設清單模型，避免為每張照片建立獨立的介面元件。
class PhotoList final : public QAbstractListModel {
    QStringList files;
    int protectedCount=0;
public:
    using QAbstractListModel::QAbstractListModel;
    void replace(QStringList encrypted, const QStringList &plain) {
        beginResetModel();
        // 密文排在前段，讓圖庫能以列號判斷是否可預覽。
        protectedCount=int(encrypted.size());
        files=std::move(encrypted);
        files+=plain;
        endResetModel();
    }
    void clear() { replace({},{}); }
    int rowCount(const QModelIndex &parent={}) const override {
        return parent.isValid()?0:int(files.size());
    }
    QVariant data(const QModelIndex &index,int role) const override {
        int row=index.row();
        if(row<0 || row>=files.size()) return {};
        // 圖庫透過 UserRole 取得完整路徑，UserRole + 1 則表示是否已加密。
        if(role==Qt::UserRole+1) return row<protectedCount;
        if(role==Qt::UserRole) return files[row];
        if(role!=Qt::DisplayRole) return {};
        auto name=files[row].section('/',-1);
        if(row<protectedCount) name.chop(5);
        return name;
    }
};

namespace {
QString askPassword(QWidget *parent, QString prompt) {
    return QInputDialog::getText(parent,"圖片保險箱",prompt,QLineEdit::Password);
}
QTreeWidgetItem *branch(QString dir) {
    auto item=new QTreeWidgetItem(QStringList{QFileInfo(dir).fileName()});
    item->setData(0,Qt::UserRole,dir);
    item->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
    item->setIcon(0,QApplication::style()->standardIcon(QStyle::SP_DirIcon));
    return item;
}
}

MainWindow::MainWindow(QWidget *parent):QMainWindow(parent) {
    setWindowTitle("圖片保險箱");
    resize(1150,740);
    jobs.setMaxThreadCount(1);
    setStyleSheet(R"(
        QMainWindow, QWidget#panel {background:#f7f9fc;}
        QWidget {font: 15px "Microsoft JhengHei UI"; color:#182c48;}
        QPushButton {padding:8px 15px; background:white; border:1px solid #c6d2e2; border-radius:6px;}
        QPushButton:hover {background:#e2efff;}
        QPushButton#chooseFolder {background:#1464d9; color:white; border:1px solid #1464d9;}
        QPushButton:disabled {color:#8594a8; background:#edf1f6;}
        QTreeWidget,QListView {background:white; border:1px solid #d9e2ef; border-radius:6px; padding:5px;}
        QTreeWidget::item {height:35px;}
        QTreeWidget::item:selected {background:#d9eaff;color:#123d80;}
    )");
    auto panel=new QWidget(this);
    panel->setObjectName("panel");
    setCentralWidget(panel);
    auto layout=new QVBoxLayout(panel);
    layout->setContentsMargins(18,16,18,12);
    layout->setSpacing(12);
    auto bar=new QHBoxLayout;
    layout->addLayout(bar);
    auto button=[bar](QString name,QString label) {
        auto b=new QPushButton(label);
        b->setObjectName(name);
        bar->addWidget(b);
        return b;
    };
    choose=button("chooseFolder","選擇資料夾");
    encrypt=button("encryptImages","加密圖片");
    add=button("add","加密本層新增圖片");
    bar->addStretch();
    status=new QLabel;
    bar->addWidget(status);
    lock=button("lock","立即鎖定");
    lock->setShortcut(QKeySequence("Ctrl+L"));
    path=new QLabel;
    path->setTextFormat(Qt::RichText);
    connect(path,&QLabel::linkActivated,this,[this](const QString &steps){
        if(!key || busy) return;
        auto node=tree->currentItem();
        for(int n=steps.toInt();node && n>0;--n) node=node->parent();
        if(node) tree->setCurrentItem(node);
    });
    path->setWordWrap(true);
    layout->addWidget(path);
    auto split=new QSplitter;
    tree=new QTreeWidget;
    tree->setHeaderHidden(true);
    grid=new Gallery(this);
    photos=new PhotoList(grid);
    grid->setModel(photos);
    split->addWidget(tree);
    split->addWidget(grid);
    split->setSizes({220,885});
    split->setStretchFactor(1,1);
    layout->addWidget(split,1);
    notice=new QLabel;
    notice->setTextFormat(Qt::PlainText);
    layout->addWidget(notice);
    connect(choose,&QPushButton::clicked,this,[this]{
        auto dir=QFileDialog::getExistingDirectory(this,"選擇保險箱根資料夾");
        if(!dir.isEmpty()) enter(dir);
    });
    connect(lock,&QPushButton::clicked,this,[this]{
        if(key || busy) clearSession(); else enter(root);
    });
    connect(encrypt,&QPushButton::clicked,this,[this]{scan(true);});
    connect(add,&QPushButton::clicked,this,[this]{scan(false);});
    connect(tree,&QTreeWidget::currentItemChanged,this,[this](auto *node){if(node) browse(node);});
    // 展開時才讀取子目錄，避免初次開啟就走訪整棵目錄樹。
    connect(tree,&QTreeWidget::itemExpanded,this,[this](auto *node){
        if(tree->currentItem()!=node) tree->setCurrentItem(node);
        else if(!node->childCount()) browse(node);
    });
    clearSession();
}

MainWindow::~MainWindow() {
    if(stop) *stop=true;
    jobs.waitForDone();
}
void MainWindow::closeEvent(QCloseEvent *event) {
    clearSession();
    jobs.waitForDone();
    event->accept();
}

void MainWindow::controls() {
    choose->setEnabled(!busy);
    encrypt->setEnabled(!busy && !root.isEmpty() && (key || !QFileInfo::exists(Store::marker(root))));
    encrypt->setText(key ? "掃描未加密圖片" : "加密圖片");
    add->setVisible(bool(key));
    add->setEnabled(!busy && key);
    tree->setEnabled(!busy);
    grid->setEnabled(!busy);
    lock->setEnabled(!root.isEmpty() && (busy || key || QFileInfo::exists(Store::marker(root))));
    lock->setText(key || busy ? "立即鎖定" : "解鎖");
    status->setText(key ? "已解鎖" : "尚未解鎖");
}

void MainWindow::clearSession() {
    // 先讓舊回覆失效，再清空介面，防止鎖定後又顯示上一個保險箱的內容。
    ++epoch;
    if(stop) *stop=true;
    jobs.clear();
    busy=false;
    key.reset();
    grid->resetImages();
    photos->clear();
    tree->clear();
    folder.clear();
    path->setToolTip({});
    path->setText(root.isEmpty() ? "選擇資料夾以建立或開啟保險箱" : root.toHtmlEscaped());
    notice->setText("圖片只在解鎖後顯示。未加密的原圖仍可從檔案總管開啟。");
    controls();
}

// 背景工作只計算結果，回傳的函式留給介面執行緒執行。
void MainWindow::run(std::function<std::function<void()>()> job) {
    busy=true;
    controls();
    jobs.start([this,job=std::move(job),id=++epoch]{
        std::function<void()> done;
        QString error;
        try { done=job(); }
        catch(const QString &why) { error=why; }
        catch(...) { error="無法完成操作，請檢查檔案與記憶體"; }
        QMetaObject::invokeMethod(this,[this,id,error,done]{
            // 鎖定或切換工作後，舊回覆連忙碌狀態也不能改動。
            if(epoch!=id) return;
            busy=false;
            controls();
            if(!error.isEmpty()) {
                notice->setText(error);
                QMessageBox::warning(this,"無法完成",error);
            } else if(done) done();
        });
    });
}

void MainWindow::enter(const QString &dir) {
    root=QDir::cleanPath(dir);
    clearSession();
    if(!Store::regular(root,true) || QDir(root).isRoot()) {
        root.clear();
        clearSession();
        notice->setText("請選擇一般資料夾，不能使用磁碟根目錄或連結。");
        return;
    }
    auto id=Store::marker(root);
    bool recover=!QFileInfo::exists(id);
    // 識別檔遺失時由使用者選擇建立或復原，避免自動產生另一把主金鑰。
    if(recover) {
        QMessageBox box(QMessageBox::Question,"找不到保險箱識別檔",
            "若這是新資料夾，請建立保險箱。若識別檔遺失，可選取原有的加密圖片復原。",
            QMessageBox::Cancel,this);
        auto create=box.addButton("建立保險箱",QMessageBox::AcceptRole);
        auto restore=box.addButton("選取 .pice 復原",QMessageBox::ActionRole);
        box.exec();
        if(box.clickedButton()==create) {scan(true);return;}
        if(box.clickedButton()!=restore) {root.clear();clearSession();return;}
        id=QFileDialog::getOpenFileName(this,"選取本保險箱的加密圖片",root,"圖片 (*.pice)");
        if(!QFileInfo(id).canonicalFilePath().startsWith(root+"/",Qt::CaseInsensitive)) return;
    }
    auto pw=askPassword(this,"輸入保險箱密碼");
    if(pw.isEmpty()) return;
    notice->setText("正在驗證密碼…");
    run([this,id,dir=root,pw=std::move(pw),recover]() mutable {
        auto password=pw.toUtf8();
        pw.fill(QChar(0));
        auto session=Store::unlock(id,std::move(password));
        if(recover) {
            // 先驗證選取檔案的縮圖能正常解密和解碼，再重建識別檔。
            Store::load(id,session,true);
            Store::initialize(dir,session);
        }
        return [this,dir,session]{openFolder(dir,session);};
    });
}

void MainWindow::openFolder(const QString &dir,Vault::Ptr session) {
    root=dir;
    clearSession();
    key=std::move(session);
    controls();
    auto top=branch(root);
    tree->addTopLevelItem(top);
    tree->setCurrentItem(top);
}
void MainWindow::browse(QTreeWidgetItem *node) {
    if(!key) return;
    folder=node->data(0,Qt::UserRole).toString();
    grid->resetImages(key);
    photos->clear();
    QStringList crumbs;
    for(auto part=node;part;part=part->parent()) {
        auto name=part->text(0).toHtmlEscaped();
        crumbs.prepend(part==node ? name : QString("<a href='%1'>%2</a>").arg(crumbs.size()).arg(name));
    }
    path->setText(crumbs.join("　›　"));
    path->setToolTip(QDir::toNativeSeparators(folder));
    notice->setText("讀取資料夾…");
    // 在背景列出本層檔案，樹狀節點與模型只在回到介面後更新。
    run([this,node,dir=folder]{
        return [this,node,listing=Store::list(dir)]{
            const auto &[dirs,encrypted,plain]=listing;
            if(!node->childCount()) for(auto &dir:dirs) node->addChild(branch(dir));
            node->setChildIndicatorPolicy(QTreeWidgetItem::DontShowIndicatorWhenChildless);
            if(node->childCount()) node->setExpanded(true);
            photos->replace(encrypted,plain);
            notice->setText(encrypted.isEmpty() && plain.isEmpty() ? "此資料夾沒有加密圖片" :
                            QString("本層已加密 %1 張   ·   未加密 %2 張   ·   雙擊加密圖片可查看大圖")
                            .arg(encrypted.size()).arg(plain.size()));
            grid->scrollToTop();
            QTimer::singleShot(0,grid,&Gallery::schedule);
        };
    });
}

void MainWindow::scan(bool recursive) {
    if(root.isEmpty() || busy) return;
    auto dir=recursive ? root : folder;
    if (!recursive && dir!=root && QFileInfo::exists(Store::marker(dir))) {
        notice->setText("獨立保險箱，請重新選擇資料夾。");
        return;
    }
    stop=std::make_shared<std::atomic_bool>(false);
    notice->setText("正在掃描圖片…");
    run([this,dir,recursive,session=key,cancel=stop]{
        auto plan=Store::scan(dir,recursive,session,cancel.get());
        return [this,plan]{confirm(plan);};
    });
}

void MainWindow::confirm(Store::Plan plan) {
    QStringList list;
    for(auto &f:plan.items) list<<QDir(root).relativeFilePath(f.filePath());
    // 建立新保險箱前，只要掃描到未知密文，就阻止整批寫入。
    bool blocked=plan.items.isEmpty() || (!key && plan.unknown);
    auto message=blocked ? QString("沒有可處理的圖片，或包含未識別的保險箱。") :
        QString("將加密 %1 張圖片。每張驗證成功後會刪除原圖。\n忘記密碼將無法復原，請確認已有備份。").arg(list.size());
    QMessageBox box(blocked?QMessageBox::Information:QMessageBox::Warning,
        "確認圖片清單",message,blocked ? QMessageBox::Ok : QMessageBox::Cancel,this);
    box.setTextFormat(Qt::PlainText);
    box.setInformativeText(root+QString("\n略過或異常 %1 項，展開詳細資料可查看清單。").arg(plan.issues.size()));
    box.setDetailedText((list+plan.issues).join('\n'));
    auto accept=blocked ? nullptr : box.addButton("確認加密並刪除已驗證原圖",QMessageBox::DestructiveRole);
    if(!blocked) box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    notice->setText("未變更檔案");
    // 只有明確按下確認才繼續，關閉對話框也視為取消。
    if(blocked || box.clickedButton()!=accept) return;
    QString password;
    if(!key) {
        password=askPassword(this,"設定保險箱密碼");
        if(password.isEmpty()) return;
        if(password!=askPassword(this,"再次輸入相同密碼")) {
            notice->setText("密碼不一致，未變更檔案");
            return;
        }
    }
    notice->setText("準備加密…");
    run([this,dir=root,session=key,password=std::move(password),plan,cancel=stop]() mutable {
        if(!session) {
            session=Vault::create(password.toUtf8());
            password.fill(QChar(0));
            if(!cancel->load()) Store::initialize(dir,session);
        }
        QElapsedTimer timer;
        timer.start();
        auto progress=[this,cancel=cancel,total=plan.items.size(),&timer](int processed) {
            if(processed%10!=0 && processed!=1) return;
            const double rate=processed*1000.0/qMax<qint64>(1,timer.elapsed());
            QMetaObject::invokeMethod(this,[this,cancel=cancel,processed,total=total,rate]{
                if(!cancel->load()) notice->setText(QString("加密與驗證中  %1 / %2  ·  %3 張/秒")
                    .arg(processed).arg(total).arg(rate,0,'f',1));
            });
        };
        auto result=Store::protectBatch(dir,plan.items,session,*cancel,progress);
        const double seconds=timer.nsecsElapsed()/1e9;
        auto summary=QString("成功 %1 張，略過 %2 項，失敗 %3 張\n批次耗時 %4 秒")
            .arg(result.done).arg(plan.issues.size()).arg(result.errors.size()).arg(seconds,0,'f',1);
        if(result.done && seconds>0) {
            auto ms=[&](qint64 ns){return QString::number(ns/1e6/result.done,'f',1);};
            summary+=QString("，平均成功 %1 張/秒\n\n每張成功圖片平均耗時（毫秒）"
                             "\n讀取 %2　縮圖與加密 %3\n寫入與同步 %4　回讀驗證與刪除 %5"
                             "\n不同圖片的階段可同時執行，耗時不能直接相加。")
                .arg(result.done/seconds,0,'f',2).arg(ms(result.readNs),ms(result.encodeNs),
                    ms(result.writeNs),ms(result.verifyNs));
        }
        return [this,dir,session,summary,errors=result.errors]{
            openFolder(dir,session);
            QMessageBox report(QMessageBox::Information,"處理結果",summary,QMessageBox::Ok,this);
            report.setDetailedText(errors.join('\n'));
            report.exec();
        };
    });
}
