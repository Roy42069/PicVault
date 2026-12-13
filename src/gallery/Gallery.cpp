#include "Gallery.h"
#include <QDialog>
#include <QFileInfo>
#include <QGraphicsView>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <cmath>

class PhotoView final : public QGraphicsView {
public:
    using QGraphicsView::QGraphicsView;

    void zoom(qreal steps) {
        if(scene()->items().isEmpty()) return;
        // 以適應視窗的倍率為基準，避免連續滾動讓圖片消失或超出捲軸範圍。
        const auto bounds=sceneRect();
        const auto fit=qMin(width()/bounds.width(),height()/bounds.height());
        const auto current=transform().m11();
        const auto target=qBound(fit/16,current*std::pow(1.25,steps),fit*64);
        scale(target/current,target/current);
    }

protected:
    void wheelEvent(QWheelEvent *event) override {
        const int delta=event->angleDelta().y();
        if(!delta) {
            QGraphicsView::wheelEvent(event);
            return;
        }
        const auto pos=event->position().toPoint();
        const auto point=mapToScene(pos);
        zoom(delta/120.0);
        const auto offset=mapFromScene(point)-pos;
        horizontalScrollBar()->setValue(horizontalScrollBar()->value()+offset.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value()+offset.y());
        event->accept();
    }
};

// 繪製時只查快取和模型，避免在介面執行緒等候磁碟讀取或解密。
class Tile final : public QStyledItemDelegate {
    Gallery *grid;
public:
    explicit Tile(Gallery *owner):QStyledItemDelegate(owner),grid(owner){}
    QSize sizeHint(const QStyleOptionViewItem &,const QModelIndex &) const override {
        return {204,172};
    }
    void paint(QPainter *p,const QStyleOptionViewItem &o,const QModelIndex &i) const override {
        p->save();
        auto box=o.rect.adjusted(5,6,-5,-6);
        auto photo=box.adjusted(3,3,-3,-29);
        const bool encrypted=i.data(Qt::UserRole+1).toBool();
        p->fillRect(box,o.state.testFlag(QStyle::State_Selected) ? QColor("#cde5ff") : QColor("#f0f4fa"));
        p->setPen(encrypted?QColor("#536685"):QColor("#a44700"));
        if(auto *img=grid->thumbnail(i.row())) {
            QRect r(QPoint(),img->size().scaled(photo.size(),Qt::KeepAspectRatio));
            r.moveCenter(photo.center());
            p->setRenderHint(QPainter::SmoothPixmapTransform);
            p->drawImage(r,*img);
        } else {
            p->drawText(photo,Qt::AlignCenter,!encrypted ? "未加密" :
                grid->failed(i.row()) ? "無法讀取" : "載入中…");
        }
        p->drawText(box.adjusted(5,box.height()-29,-5,0),Qt::AlignCenter,
                    o.fontMetrics.elidedText(i.data().toString(),Qt::ElideMiddle,box.width()-12));
        p->restore();
    }
};

Gallery::Gallery(QWidget *parent):QListView(parent) {
    setObjectName("gallery");
    setViewMode(IconMode);
    setMovement(Static);
    setResizeMode(Adjust);
    setGridSize({204,172});
    setUniformItemSizes(true);
    setVerticalScrollMode(ScrollPerPixel);
    setEditTriggers(NoEditTriggers);
    setItemDelegate(new Tile(this));
    workers.setMaxThreadCount(2);
    // 捲動事件會連續觸發，短暫停頓後再依最後的位置安排縮圖。
    auto timer=new QTimer(this);
    timer->setSingleShot(true);
    connect(timer,&QTimer::timeout,this,&Gallery::schedule);
    connect(verticalScrollBar(),&QScrollBar::valueChanged,this,[timer]{timer->start(35);});
    connect(verticalScrollBar(),&QScrollBar::rangeChanged,this,[timer]{timer->start(35);});
    connect(this,&QListView::doubleClicked,this,[this](const QModelIndex &i){preview(i.row());});
}

void Gallery::resizeEvent(QResizeEvent *event) {
    QListView::resizeEvent(event);
    QTimer::singleShot(0,this,&Gallery::schedule);
}
Gallery::~Gallery() {
    resetImages();
    workers.waitForDone();
}
// 快取以列號索引，換目錄時相同列號可能指向完全不同的圖片。
void Gallery::resetImages(Vault::Ptr session) {
    ++generation;
    workers.clear();
    key=std::move(session);
    if(viewer) {
        if(auto *view=viewer->findChild<QGraphicsView*>()) view->scene()->clear();
        viewer->reject();
    }
    current=-1;
    thumbs.clear();
    full.clear();
    errors.clear();
    ++previewId;
    viewport()->update();
}

void Gallery::schedule() {
    if(viewer || !key || !model() || !model()->rowCount()) return;
    const int columns=qMax(1,viewport()->width()/gridSize().width());
    const int start=verticalScrollBar()->value()/gridSize().height()*columns;
    const int span=(viewport()->height()/gridSize().height()+2)*columns;
    // 清除尚未開始的工作，先排可見範圍，再向下和向上各預載約一頁。
    ++generation;
    workers.clear();
    auto queue=[this](int row) {
        auto index=model()->index(row,0);
        if(!index.data(Qt::UserRole+1).toBool() || thumbs.contains(row) || errors.contains(row)) return;
        const auto path=index.data(Qt::UserRole).toString();
        workers.start([this,row,path,session=key,epoch=generation]{
            QImage image;
            try { image=Store::load(path,session,true); } catch(const QString &) {}
            QMetaObject::invokeMethod(this,[this,row,image,epoch]{
                // 已開始的工作無法從佇列移除，回到介面時再排除過期結果。
                if(epoch!=generation) return;
                if(image.isNull()) errors.insert(row);
                else thumbs.insert(row,new QImage(image),image.sizeInBytes());
                update(model()->index(row,0));
            });
        });
    };
    for(int i=start;i<qMin(start+span*2,model()->rowCount());++i) queue(i);
    for(int i=start-1;i>=qMax(0,start-span);--i) queue(i);
}

void Gallery::preview(int row) {
    if(!key || !model()->index(row,0).data(Qt::UserRole+1).toBool() || viewer) return;
    QDialog dialog(this);
    viewer=&dialog;
    dialog.resize(940,650);
    dialog.setStyleSheet("QDialog,QGraphicsView{background:#18212d;color:white} QLabel{color:white}");
    QVBoxLayout layout(&dialog);
    auto view=new PhotoView(&dialog);
    view->setScene(new QGraphicsScene(view));
    view->setDragMode(QGraphicsView::ScrollHandDrag);
    view->setRenderHint(QPainter::SmoothPixmapTransform);
    layout.addWidget(view);
    auto bar=new QHBoxLayout;
    layout.addLayout(bar);
    auto button=[&](QString text, QKeySequence shortcut,auto action) {
        auto b=new QPushButton(text,&dialog);
        b->setAutoDefault(false);
        bar->addWidget(b);
        connect(b,&QPushButton::clicked,&dialog,action);
        connect(new QShortcut(shortcut,&dialog),&QShortcut::activated,&dialog,action);
    };
    button("上一張",Qt::Key_Left,[this]{showPhoto(current-1);});
    button("下一張",Qt::Key_Right,[this]{showPhoto(current+1);});
    bar->addStretch();
    button("縮小",Qt::Key_Minus,[view]{view->zoom(-1);});
    button("放大",Qt::Key_Plus,[view]{view->zoom(1);});
    button("適應視窗",Qt::Key_0,[view]{view->fitInView(view->sceneRect(),Qt::KeepAspectRatio);});
    button("全螢幕",Qt::Key_F11,[&dialog]{
        if(dialog.isFullScreen()) dialog.showNormal(); else dialog.showFullScreen();
    });
    button("立即鎖定",QKeySequence("Ctrl+L"),[this]{
        if(auto *lock=window()->findChild<QPushButton*>("lock")) lock->click();
    });
    button("關閉",Qt::Key_Escape,[&dialog]{dialog.reject();});
    // 等對話框完成初始配置後，再依實際可用空間縮放圖片。
    QTimer::singleShot(0,&dialog,[this,row]{showPhoto(row);});
    dialog.exec();
    viewer=nullptr;
    ++previewId;
    current=-1;
    schedule();
}

void Gallery::showPhoto(int row) {
    if(!viewer || !key) return;
    auto i=model()->index(row,0);
    if(!i.data(Qt::UserRole+1).toBool()) return;
    current=row;
    // 換圖時讓舊預覽和縮圖工作失效，優先處理目前選取的原圖。
    ++previewId;
    ++generation;
    workers.clear();
    setCurrentIndex(i);
    viewer->setWindowTitle(QString("%1   ·   %2 / %3").arg(i.data().toString())
        .arg(row+1).arg(model()->rowCount()));
    auto *view=viewer->findChild<QGraphicsView*>();
    view->scene()->clear();
    auto draw=[this,row,view](const QImage &image) {
        if(!viewer || current!=row || viewer->findChild<QGraphicsView*>()!=view) return;
        if(image.isNull()) { viewer->setWindowTitle("圖片驗證或解碼失敗"); return; }
        view->scene()->clear();
        view->scene()->addPixmap(QPixmap::fromImage(image));
        view->setSceneRect(view->scene()->itemsBoundingRect());
        view->fitInView(view->sceneRect(),Qt::KeepAspectRatio);
    };
    if(auto image=full.object(row)) { draw(*image); prefetch(row); return; }
    auto path=i.data(Qt::UserRole).toString();
    workers.start([this,draw,row,path,session=key,id=previewId] {
        QImage image;
        try { image=Store::load(path,session,false); } catch(const QString &) {}
        QMetaObject::invokeMethod(this,[this,row,draw,image,id] {
            // 連續切換時可能先收到舊圖，必須在存取預覽視窗前確認請求仍有效。
            if(id!=previewId || !viewer || current!=row) return;
            draw(image);
            if(!image.isNull() && image.sizeInBytes()<=full.maxCost()) {
                full.insert(row,new QImage(image),image.sizeInBytes());
                prefetch(row);
            }
        });
    },1);
}

// 相鄰圖片以低優先序載入，完成後再次確認剩餘空間，避免淘汰目前的圖片。
void Gallery::prefetch(int row) {
    for(int adjacent:{row-1,row+1}) {
        auto i=model()->index(adjacent,0);
        if(!i.data(Qt::UserRole+1).toBool() || full.contains(adjacent)
            || full.maxCost()-full.totalCost()<32*1024*1024) continue;
        auto path=i.data(Qt::UserRole).toString();
        workers.start([this,adjacent,path,session=key,id=previewId] {
            QImage image;
            try { image=Store::load(path,session,false); } catch(const QString &) { return; }
            QMetaObject::invokeMethod(this,[this,id,image,adjacent] {
                if(id==previewId && image.sizeInBytes()<=full.maxCost()-full.totalCost())
                    full.insert(adjacent,new QImage(image),image.sizeInBytes());
            });
        },-1);
    }
}
