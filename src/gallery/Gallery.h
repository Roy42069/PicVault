#pragma once
#include "vault/Store.h"
#include <QCache>
#include <QListView>
#include <QThreadPool>
#include <QStyledItemDelegate>

class Gallery : public QListView {
public:
    explicit Gallery(QWidget *parent);
    ~Gallery() override;
    void resetImages(Vault::Ptr session = {});
    void preview(int row);
    void schedule();
    QImage *thumbnail(int row) { return thumbs.object(row); }
    bool failed(int row) const { return errors.contains(row); }
private:
    QCache<int,QImage> thumbs{64*1024*1024}, full{256*1024*1024};
    QSet<int> errors;
    QThreadPool workers;
    Vault::Ptr key;
    quint64 generation=0, previewId=0;
    QDialog *viewer=nullptr;
    int current=-1;
    void showPhoto(int row);
    void prefetch(int row);
    void resizeEvent(QResizeEvent *event) override;
};
