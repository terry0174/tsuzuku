#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

class QWidget;

namespace tsuzuku {

class Toast;

// The hints at the bottom-right of the content (docs/milestones/
// M9.5-keyboard.md, 提示): toasts over the bottom-right corner of an anchor
// widget, in its parent widget, moving nothing; they follow it when it is
// resized or moved. Several stack up, the newest at the bottom, at most
// kMaxCount: the oldest timed one goes (not a notice waiting to be read). A
// text shown already is not shown again: that one stays in its place, its
// time starts over, and it keeps the longer lifetime of the two. They take
// the mouse: a click removes one, and the ones above move down.
class ToastStack : public QObject {
    Q_OBJECT

public:
    // From the shortest.
    enum class Lifetime {
        Timed,         // a few seconds, then it fades out
        UntilRemoved,  // until Remove(): while what it tells goes on
        UntilClicked,  // a notice to read
    };

    static constexpr int kTimedMs = 3000;
    static constexpr int kMaxCount = 5;

    explicit ToastStack(QWidget* anchor, QObject* parent = nullptr);
    ~ToastStack() override;

    void Show(const QString& text, Lifetime lifetime = Lifetime::Timed);
    // Nothing when it is not shown.
    void Remove(const QString& text);
    // The hints of a location left: the timed ones. The others are removed by
    // what showed them, a notice by a click.
    void ClearHints();
    // Over the other widgets in their parent again, once one is raised over
    // the content (the page slider's thumbnails).
    void Raise();

    // Shown (fading out too), the oldest first.
    QStringList GetTexts() const;
    QList<QWidget*> GetToasts() const;
    // Of a timed one, until it starts fading out; -1 for the others.
    int GetRemainingMs(const QString& text) const;
    // How long a timed one stays: kTimedMs, shorter in the tests.
    void SetTimedMs(int ms) { timed_ms_ = ms; }
    // Room kept on the left of the content, beside the toasts: the loading
    // indicator's corner (docs/milestones/M16.5-loading-and-reading-animation.md).
    void SetLeftRoom(int pixels);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    Toast* Find(const QString& text) const;
    // Gone from the stack at once; deleted later (it may be in its event).
    void Drop(Toast* toast);
    void Layout();

    QPointer<QWidget> anchor_;
    QList<Toast*> toasts_;  // the oldest first
    int timed_ms_ = kTimedMs;
    int left_room_ = 0;
};

}  // namespace tsuzuku
