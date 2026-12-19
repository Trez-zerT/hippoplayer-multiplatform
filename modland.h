#pragma once
#include <QNetworkAccessManager>
#include <QPointer>
#include <QNetworkReply>

class Modland : public QObject {
    QNetworkAccessManager network;
    QPointer<QNetworkReply> reply;
    int generation = 0;
    void request(QString url, QString destination, std::function<void(QString)> done);

  public:
    static inline const QString base = "https://modland.com/pub/modules/";
    QString status;
    void cancel();
    void search(QString query, std::function<void(QStringList)> done);
    void fetch(QString url, std::function<void(QString)> done);
};
