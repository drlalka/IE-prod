#pragma once
#include <QWidget>
#include <QTextEdit>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QFileDialog>

class ChatWidget : public QWidget {
    Q_OBJECT
public:
    explicit ChatWidget(QWidget* parent = nullptr);

    void addMessage(const QString& sender, const QString& text, bool outgoing);
    void addMessage(const QString& sender, const QString& text, bool outgoing,
                    const QDateTime& timestamp);
    void addSystemMessage(const QString& text);
    void addSystemMessage(const QString& text, const QDateTime& timestamp);
    void setFileProgress(int percent);
    void showFileOffer(const QString& id, const QString& name, uint64_t size);
    void clearChat();
    void setConnected(bool connected, const QString& peerName = "");
    void setCallActive(bool active); // переключает callBtn_/hangupBtn_
    void setVideoActive(bool active);
    void setVideoWidgets(QLabel* localPreview, QLabel* remoteDisplay);

signals:
    void messageSendRequested(const QString& text);
    void fileDropped(const QString& path);
    void fileSendRequested(const QString& path); // новый: из кнопки 📎
    void fileAccepted(const QString& id);
    void fileRejected(const QString& id);
    void callRequested();
    void callAccepted(const QString& id);
    void callRejected(const QString& id);
    void hangupRequested();
    void videoCallRequested();
    void videoStopRequested();

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    QTextEdit*    chatLog_;
    QLineEdit*    inputLine_;
    QPushButton*  sendBtn_;
    QPushButton*  fileBtn_;
    QPushButton*  callBtn_;
    QPushButton*  hangupBtn_;
    QPushButton*  videoBtn_;
    QPushButton*  videoStopBtn_;
    QWidget*      videoContainer_;
    QLabel*       statusLabel_;
    QProgressBar* fileProgress_;
    QWidget*      fileOfferBar_;
    QPushButton*  acceptFileBtn_;
    QPushButton*  rejectFileBtn_;
    QLabel*       fileOfferLabel_;
    QString       pendingFileId_;

    void buildUi();
    void onSend();
    void onFileBtn();
};