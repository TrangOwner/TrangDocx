#pragma once
#include "editor.h"

class MainWindow;

// Màn hình Home phủ lên cửa sổ
class Home : public QWidget {
    Q_OBJECT
public:
    explicit Home(MainWindow *w);
    void showPage(int i);
protected:
    void showEvent(QShowEvent *e) override;
    void hideEvent(QHideEvent *e) override;
private:
    MainWindow *win;
    QStackedWidget *pages;
    QToolButton *nav[3];
    QTreeWidget *recent, *opened;
    QLineEdit *filter;
    QLabel *empty;
    int pinnedTab = 0;
    void fill();
    void useTemplate(int i);
};

#include "mathtex.h"

class MainWindow : public QMainWindow {
    Q_OBJECT
    friend class Home;
    friend class T;  // kiểm thử
public:
    MainWindow();
    ~MainWindow() override;
    bool openFile(const QString &path, bool quiet = false);
    Editor *editor() { return ed; }
    QTabWidget *tabs() { return ribbon; }
    static void applySavedLanguage();
    void setLanguage(const QString &code);
    void retranslate();
    void focusMode(bool on);
    void showHome(int page = 0);
    Theme defaultDocTheme() const;
    void newFrom(const Doc &d);
    void openRecent(const QString &file);
    void openBackups();
    void passwordDialog();

protected:
    void closeEvent(QCloseEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    Editor *ed;
    Home *home = nullptr;
    void remember(const QString &file);
    QTabWidget *ribbon;
    QFontComboBox *fontBox;
    QComboBox *sizeBox;
    QLabel *status;
    QSlider *zoomSlider;
    QLabel *fileName;
    QDoubleSpinBox *spLeft, *spRight, *spBefore, *spAfter;
    int tableTab = -1;
    QToolButton *bB, *bI, *bU, *bS, *bSub, *bSup, *bBul, *bNum, *bAl[4], *bStyle[StyleCount], *bMarks, *bBrush;
    QColor hlColor{255, 255, 0}, fontColor{192, 0, 0}, shadeColor{217, 217, 217};
    QString path;      // tệp đang mở
    bool foreign = false;  // tệp do chương trình khác tạo: không ghi đè
    bool brush = false;
    CharFmt brushFmt;
    QDialog *findDlg = nullptr;
    QLineEdit *findEdit = nullptr, *replEdit = nullptr;

    QWidget *titleBar = nullptr;
    QLineEdit *search = nullptr;
    QDockWidget *navDock = nullptr;
    QListWidget *navList = nullptr;
    bool focused = false, wasMaximized = false;

    void buildUi();
    QWidget *fileTab();
    QWidget *referencesTab();
    QWidget *mailingsTab();
    QWidget *reviewTab();
    QWidget *viewTab();
    QWidget *helpTab();
    void settingsDialog();
    void marginsDialog();
    void fontDialog();
    void paragraphDialog();
    void wordCountDialog();
    void commentStep(int dir);
    void deleteComment();
    void showNavigation(bool on);
    void fillNavigation();
    void fitPage(bool width);
    void shortcutsDialog();
    void about();
    QWidget *homeTab();
    QWidget *insertTab();
    QWidget *designTab();
    QWidget *layoutTab();
    QWidget *tableToolsTab();
    void sync();
    bool maybeSave();
    bool save();
    bool saveAs();
    void newDoc();
    void openDialog();
    void print();
    void exportPdfDialog();
    void findDialog(bool replace);
    void headerFooter();
    void insertPicture();
    void insertShape(int kind);
    void editPage(std::function<void(PageSetup &)> fn);
    void editTheme(std::function<void(Theme &)> fn);
    void insertLink();
    void insertBookmark();
    void cover(int design);
    void editShapeText();
    void insertTextShape(int kind);
    void insertIcon(uint code);
    void insertChart();
    void screenshot();
    void addComment();
    void listComments();
    void crossReference();
    void footnoteDialog(int id = -1, bool endnote = false);
    void captionDialog();
    void otherListDialog();
    void pageNumberDialog();
    void listObjects();
    void fillQuickParts(QMenu *m);
    QWidget *arrangeGroup(class QHBoxLayout *h);
    QList<QToolButton *> arrange;
    QStringList mergeFields;
    QVector<QStringList> mergeRows;
    QProcess *speech = nullptr;
    bool reading = false, wasReadOnly = false, autoSave = false;
    void insertRuns(const QVector<QPair<QString, CharFmt>> &runs);
    void spellingDialog();
    void fillLanguageMenu(QMenu *m);
    void thesaurusDialog();
    void readAloud();
    void openWeb(int where);
    void offerToRemoveBackups();
    void sourcesDialog();
    // đọc tệp .docx, hỏi mật khẩu nếu tệp bị mã hoá; false nếu lỗi (err rỗng: người dùng bấm Huỷ)
    bool loadAsking(Doc &d, const QString &file, QStringList *notes, bool *ours, QString *err, bool quiet = false);
    void fillCiteMenu(QMenu *m);
    void insertCitation(const QString &key);
    void insertBibliography();
    bool buildBibliography(int style, bool create);
    void setCiteStyle(int style);
    void insertEquation(const QString &latex);
    void fillEquationMenu(QMenu *m);
    void symbolDialog();
    void dateDialog();
    void signatureDialog();
    void screenshotRegion(bool region);
    void noteStep(int dir, bool endnote);
    void showNotes();
    void accessibilityDialog();
    class QDockWidget *makeDock(bool revisions);
    void refreshDocks();
    void showComments(bool on);
    void showRevisions(bool on);
    void syncDockButtons();
    void setViewMode(int mode);
    void syncViewButtons();
    void hyphenate(bool on);
    void markCitation();
    void insertCallout(bool sidebar);
    void buildStatusButtons();
    bool buildAuthorities(bool create);
    void insertAuthorities(bool create);
    QDockWidget *commentDock = nullptr, *revisionDock = nullptr;
    void markEntry();
    void insertIndex();
    void loadRecipients();
    void editRecipients();
    void insertField(const QString &text);
    void fillFieldMenu(QMenu *m, int kind);
    void mergePreview();
    void mergeFinish();
    void envelopeDialog();
    void labelsDialog();
    void smartArtDialog();
    void equationDialog();
    void editEquationDialog();
    void editChartDialog();
    void editSmartArtDialog();
    void editNestedDialog(Editor *host);
    // đăng ký biểu đồ mới, trả về mã quan hệ để ghi vào đoạn XML
    QString addChart(const QByteArray &xml, const QString &source, const QSizeF &sizePt);
    void videoLink();
    void textFromFile();
    void compareDialog();
    bool protectedByPassword() const;
    void restrictEditing(bool on);
    void readMode(bool on);
    QToolButton *bMulti = nullptr, *bTrack = nullptr, *bLock = nullptr;
};
