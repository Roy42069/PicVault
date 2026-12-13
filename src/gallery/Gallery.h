#pragma once
#include "vault/Store.h"
#include <QCache>
#include <QListView>
#include <QThreadPool>
#include <QStyledItemDelegate>

// 圖庫按需解密圖片，縮圖與原圖分開快取，避免預覽大圖擠掉整頁縮圖。
class Gallery : public QListView {
public:
    explicit Gallery(QWidget *parent);
    ~Gallery() override;
    // 切換目錄時傳入目前的金鑰，鎖定時省略參數以清空圖庫。
    void resetImages(Vault::Ptr session = {});
    void preview(int row);
    void schedule();
    // 傳回快取持有的圖片，只供當次繪製使用，快取淘汰後指標即失效。
    QImage *thumbnail(int row) { return thumbs.object(row); }
    bool failed(int row) const { return errors.contains(row); }
private:
    // 快取成本以解碼後的位元組數計算，與磁碟上的壓縮大小不同。
    QCache<int,QImage> thumbs{64*1024*1024}, full{256*1024*1024};
    QSet<int> errors;
    QThreadPool workers;
    Vault::Ptr key;
    // generation 辨識縮圖批次，previewId 辨識使用者最近一次選取的原圖。
    quint64 generation=0, previewId=0;
    QDialog *viewer=nullptr;
    int current=-1;
    void showPhoto(int row);
    void prefetch(int row);
    void resizeEvent(QResizeEvent *event) override;
};
